#include <hbn/ai/ai.hpp>

#include <hbn/scene/components.hpp>
#include <hbn/world/system_scheduler.hpp>
#include <hbn/world/world.hpp>

#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4702)
#endif
#include <behaviortree_cpp/bt_factory.h>
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

#if defined(HBN_AI_HAS_PARCEL)
#include <parcel/assets/json.hpp>
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <exception>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace hbn::ai {
namespace {

struct BehaviorContext {
    World* world = nullptr;
    PersistentId entity{};
    float deltaSeconds = 0.0f;
    std::vector<NavRequest>* navRequests = nullptr;
    std::vector<AiCommand>* commands = nullptr;
    const ScriptNodeCallback* scriptNode = nullptr;
};

BehaviorTreeStatus fromBtStatus(const BT::NodeStatus status) {
    switch (status) {
    case BT::NodeStatus::SUCCESS:
        return BehaviorTreeStatus::Success;
    case BT::NodeStatus::FAILURE:
        return BehaviorTreeStatus::Failure;
    case BT::NodeStatus::RUNNING:
        return BehaviorTreeStatus::Running;
    case BT::NodeStatus::IDLE:
    case BT::NodeStatus::SKIPPED:
        return BehaviorTreeStatus::Idle;
    }
    return BehaviorTreeStatus::Idle;
}

BT::NodeStatus toBtStatus(const BehaviorTreeStatus status) {
    switch (status) {
    case BehaviorTreeStatus::Success:
        return BT::NodeStatus::SUCCESS;
    case BehaviorTreeStatus::Failure:
        return BT::NodeStatus::FAILURE;
    case BehaviorTreeStatus::Running:
        return BT::NodeStatus::RUNNING;
    case BehaviorTreeStatus::Idle:
    case BehaviorTreeStatus::FailedToLoad:
        return BT::NodeStatus::IDLE;
    }
    return BT::NodeStatus::IDLE;
}

std::string_view statusName(const BT::NodeStatus status) {
    switch (status) {
    case BT::NodeStatus::SUCCESS:
        return "SUCCESS";
    case BT::NodeStatus::FAILURE:
        return "FAILURE";
    case BT::NodeStatus::RUNNING:
        return "RUNNING";
    case BT::NodeStatus::IDLE:
        return "IDLE";
    case BT::NodeStatus::SKIPPED:
        return "SKIPPED";
    }
    return "UNKNOWN";
}

class SetBlackboardNode final : public BT::SyncActionNode {
  public:
    SetBlackboardNode(const std::string& name, const BT::NodeConfig& config)
        : BT::SyncActionNode(name, config) {}

    static BT::PortsList providedPorts() {
        return {BT::InputPort<std::string>("key"), BT::InputPort<std::string>("value")};
    }

    BT::NodeStatus tick() override {
        const auto key = getInput<std::string>("key");
        const auto value = getInput<std::string>("value");
        if (!key || !value) {
            return BT::NodeStatus::FAILURE;
        }
        config().blackboard->set(*key, *value);
        return BT::NodeStatus::SUCCESS;
    }
};

class ScriptActionNode final : public BT::SyncActionNode {
  public:
    ScriptActionNode(const std::string& name, const BT::NodeConfig& config,
                     BehaviorContext* context)
        : BT::SyncActionNode(name, config), context_(context) {}

    static BT::PortsList providedPorts() {
        return {BT::InputPort<std::string>("script", "", "C# BehaviorTree node method")};
    }

    BT::NodeStatus tick() override {
        if (context_ == nullptr || context_->scriptNode == nullptr || !*context_->scriptNode) {
            return BT::NodeStatus::SUCCESS;
        }
        std::string scriptName;
        if (const auto input = getInput<std::string>("script"); input) {
            scriptName = *input;
        }
        if (scriptName.empty()) {
            scriptName = name();
        }
        return toBtStatus((*context_->scriptNode)(context_->entity, scriptName));
    }

  private:
    BehaviorContext* context_ = nullptr;
};
class BlackboardConditionNode final : public BT::ConditionNode {
  public:
    BlackboardConditionNode(const std::string& name, const BT::NodeConfig& config)
        : BT::ConditionNode(name, config) {}

    static BT::PortsList providedPorts() {
        return {BT::InputPort<std::string>("key"), BT::InputPort<std::string>("expected")};
    }

    BT::NodeStatus tick() override {
        const auto key = getInput<std::string>("key");
        const auto expected = getInput<std::string>("expected");
        if (!key || !expected) {
            return BT::NodeStatus::FAILURE;
        }
        std::string current;
        if (!config().blackboard->get<std::string>(*key, current)) {
            return BT::NodeStatus::FAILURE;
        }
        return current == *expected ? BT::NodeStatus::SUCCESS : BT::NodeStatus::FAILURE;
    }
};

class WaitNode final : public BT::StatefulActionNode {
  public:
    WaitNode(const std::string& name, const BT::NodeConfig& config, BehaviorContext* context)
        : BT::StatefulActionNode(name, config), context_(context) {}

    static BT::PortsList providedPorts() {
        return {BT::InputPort<double>("seconds", 0.0, "seconds")};
    }

    BT::NodeStatus onStart() override {
        const auto seconds = getInput<double>("seconds");
        if (!seconds) {
            return BT::NodeStatus::FAILURE;
        }
        const float delta = context_ != nullptr ? std::max(context_->deltaSeconds, 0.0f) : 0.0f;
        remaining_ = static_cast<float>(*seconds) - delta;
        return remaining_ <= 0.0f ? BT::NodeStatus::SUCCESS : BT::NodeStatus::RUNNING;
    }

    BT::NodeStatus onRunning() override {
        const float delta = context_ != nullptr ? std::max(context_->deltaSeconds, 0.0f) : 0.0f;
        remaining_ -= delta;
        return remaining_ <= 0.0f ? BT::NodeStatus::SUCCESS : BT::NodeStatus::RUNNING;
    }

    void onHalted() override { remaining_ = 0.0f; }

  private:
    BehaviorContext* context_ = nullptr;
    float remaining_ = 0.0f;
};

class LogNode final : public BT::SyncActionNode {
  public:
    LogNode(const std::string& name, const BT::NodeConfig& config)
        : BT::SyncActionNode(name, config) {}

    static BT::PortsList providedPorts() { return {BT::InputPort<std::string>("message")}; }

    BT::NodeStatus tick() override {
        const auto message = getInput<std::string>("message");
        if (!message) {
            return BT::NodeStatus::FAILURE;
        }
        std::printf("[ai] %s\n", message->c_str());
        return BT::NodeStatus::SUCCESS;
    }
};

class NavMoveToNode final : public BT::SyncActionNode {
  public:
    NavMoveToNode(const std::string& name, const BT::NodeConfig& config, BehaviorContext* context)
        : BT::SyncActionNode(name, config), context_(context) {}

    static BT::PortsList providedPorts() {
        return {BT::InputPort<std::string>("target"), BT::InputPort<double>("speed", 3.5, "speed")};
    }

    BT::NodeStatus tick() override {
        const auto targetKey = getInput<std::string>("target");
        const auto speed = getInput<double>("speed");
        if (!targetKey || !speed || context_ == nullptr || context_->navRequests == nullptr) {
            return BT::NodeStatus::FAILURE;
        }
        Vec3 destination{};
        if (!config().blackboard->get<Vec3>(*targetKey, destination)) {
            return BT::NodeStatus::FAILURE;
        }
        context_->navRequests->push_back(
            NavRequest{context_->entity, destination, static_cast<float>(*speed), false});
        return BT::NodeStatus::SUCCESS;
    }

  private:
    BehaviorContext* context_ = nullptr;
};

class NavStopNode final : public BT::SyncActionNode {
  public:
    NavStopNode(const std::string& name, const BT::NodeConfig& config, BehaviorContext* context)
        : BT::SyncActionNode(name, config), context_(context) {}

    static BT::PortsList providedPorts() { return {}; }

    BT::NodeStatus tick() override {
        if (context_ == nullptr || context_->navRequests == nullptr) {
            return BT::NodeStatus::FAILURE;
        }
        context_->navRequests->push_back(NavRequest{context_->entity, Vec3{}, 0.0f, true});
        return BT::NodeStatus::SUCCESS;
    }

  private:
    BehaviorContext* context_ = nullptr;
};

class FaceTargetNode final : public BT::SyncActionNode {
  public:
    FaceTargetNode(const std::string& name, const BT::NodeConfig& config, BehaviorContext* context)
        : BT::SyncActionNode(name, config), context_(context) {}

    static BT::PortsList providedPorts() { return {BT::InputPort<std::string>("target")}; }

    BT::NodeStatus tick() override {
        const auto targetKey = getInput<std::string>("target");
        if (!targetKey || context_ == nullptr || context_->commands == nullptr) {
            return BT::NodeStatus::FAILURE;
        }
        Vec3 direction{};
        if (!config().blackboard->get<Vec3>(*targetKey, direction)) {
            return BT::NodeStatus::FAILURE;
        }
        AiCommand command;
        command.entity = context_->entity;
        command.kind = AiCommandKind::FaceTarget;
        command.direction = direction;
        context_->commands->push_back(std::move(command));
        return BT::NodeStatus::SUCCESS;
    }

  private:
    BehaviorContext* context_ = nullptr;
};

class EmitCommandNode final : public BT::SyncActionNode {
  public:
    EmitCommandNode(const std::string& name, const BT::NodeConfig& config, BehaviorContext* context,
                    AiCommandKind kind)
        : BT::SyncActionNode(name, config), context_(context), kind_(kind) {}

    static BT::PortsList providedPorts() { return {BT::InputPort<std::string>("value")}; }

    BT::NodeStatus tick() override {
        const auto value = getInput<std::string>("value");
        if (!value || context_ == nullptr || context_->commands == nullptr) {
            return BT::NodeStatus::FAILURE;
        }
        AiCommand command;
        command.entity = context_->entity;
        command.kind = kind_;
        command.value = *value;
        context_->commands->push_back(std::move(command));
        return BT::NodeStatus::SUCCESS;
    }

  private:
    BehaviorContext* context_ = nullptr;
    AiCommandKind kind_ = AiCommandKind::Signal;
};

#if defined(HBN_AI_HAS_PARCEL)
std::string xmlEscape(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (const char character : text) {
        switch (character) {
        case '&':
            result += "&amp;";
            break;
        case '<':
            result += "&lt;";
            break;
        case '>':
            result += "&gt;";
            break;
        case '"':
            result += "&quot;";
            break;
        case '\'':
            result += "&apos;";
            break;
        default:
            result.push_back(character);
            break;
        }
    }
    return result;
}

bool appendJsonNode(const parcel::assets::JsonValue& value, std::string& xml, std::string* error) {
    if (!value.IsObject()) {
        if (error != nullptr) {
            *error = "behavior tree JSON node must be an object";
        }
        return false;
    }
    const parcel::assets::JsonValue* type = value.Find("type");
    if (type == nullptr || !type->IsString()) {
        if (error != nullptr) {
            *error = "behavior tree JSON node needs a string type";
        }
        return false;
    }
    if (type->string_value.empty()) {
        if (error != nullptr) {
            *error = "behavior tree JSON node type is empty";
        }
        return false;
    }
    xml += '<';
    xml += type->string_value;
    for (const auto& [key, entry] : value.object_value) {
        if (key == "type" || key == "children" || key == "id") {
            continue;
        }
        if (entry.IsString()) {
            xml += ' ';
            xml += key;
            xml += "=\"";
            xml += xmlEscape(entry.string_value);
            xml += '"';
        } else if (entry.IsNumber() || entry.IsBool()) {
            xml += ' ';
            xml += key;
            xml += "=\"";
            xml += entry.IsBool() ? (entry.bool_value ? "true" : "false")
                                  : std::to_string(entry.number_value);
            xml += '"';
        } else {
            if (error != nullptr) {
                *error = "behavior tree JSON port must be a string, number, or bool";
            }
            return false;
        }
    }

    const parcel::assets::JsonValue* children = value.Find("children");
    if (children == nullptr) {
        xml += "/>";
        return true;
    }
    if (!children->IsArray()) {
        if (error != nullptr) {
            *error = "behavior tree JSON children must be an array";
        }
        return false;
    }
    xml += '>';
    for (const parcel::assets::JsonValue& child : children->array_value) {
        if (!appendJsonNode(child, xml, error)) {
            return false;
        }
    }
    xml += "</";
    xml += type->string_value;
    xml += '>';
    return true;
}

bool jsonToXml(const std::string_view text, std::string& xml, std::string* error) {
    const auto parsed = parcel::assets::ParseJson(text);
    if (!parsed) {
        if (error != nullptr) {
            *error = parsed.GetError().ToString();
        }
        return false;
    }
    const parcel::assets::JsonValue& root = parsed.Value();
    if (!root.IsObject()) {
        if (error != nullptr) {
            *error = "behavior tree JSON root must be an object";
        }
        return false;
    }
    const parcel::assets::JsonValue* tree = root.Find("tree");
    if (tree == nullptr || !tree->IsObject()) {
        if (error != nullptr) {
            *error = "behavior tree JSON needs a tree object";
        }
        return false;
    }
    std::string treeId = "MainTree";
    if (const parcel::assets::JsonValue* id = tree->Find("id"); id != nullptr && id->IsString()) {
        treeId = id->string_value;
    }
    xml = "<root BTCPP_format=\"4\"><BehaviorTree ID=\"";
    xml += xmlEscape(treeId);
    xml += "\">";
    if (!appendJsonNode(*tree, xml, error)) {
        return false;
    }
    xml += "</BehaviorTree></root>";
    return true;
}
#else
bool jsonToXml(const std::string_view, std::string&, std::string* error) {
    if (error != nullptr) {
        *error = "behavior tree JSON support requires Parcel JSON";
    }
    return false;
}
#endif

bool isJsonText(const std::string_view text) {
    for (const char character : text) {
        if (character == ' ' || character == '\t' || character == '\r' || character == '\n') {
            continue;
        }
        return character == '{';
    }
    return false;
}

bool setBlackboardValue(BT::Blackboard& blackboard, const BlackboardValue& value) {
    switch (value.type) {
    case BlackboardValueType::Bool:
        blackboard.set(value.name, value.boolValue);
        return true;
    case BlackboardValueType::Int:
        blackboard.set(value.name, value.intValue);
        return true;
    case BlackboardValueType::Float:
        blackboard.set(value.name, value.floatValue);
        return true;
    case BlackboardValueType::String:
        blackboard.set(value.name, value.stringValue);
        return true;
    case BlackboardValueType::Vec3:
        blackboard.set(value.name, value.vec3Value);
        return true;
    }
    return false;
}

bool getBlackboardValue(const BT::Blackboard& blackboard, const std::string_view key,
                        const BlackboardValueType type, BlackboardValue& out) {
    out = {};
    out.name = std::string(key);
    out.type = type;
    try {
        switch (type) {
        case BlackboardValueType::Bool:
            return blackboard.get<bool>(out.name, out.boolValue);
        case BlackboardValueType::Int:
            return blackboard.get<std::int64_t>(out.name, out.intValue);
        case BlackboardValueType::Float:
            return blackboard.get<float>(out.name, out.floatValue);
        case BlackboardValueType::String:
            return blackboard.get<std::string>(out.name, out.stringValue);
        case BlackboardValueType::Vec3:
            return blackboard.get<Vec3>(out.name, out.vec3Value);
        }
    } catch (...) {
        return false;
    }
    return false;
}

} // namespace

struct BehaviorTreeService::Impl {
    struct Instance {
        std::unique_ptr<BT::Tree> tree;
        PersistentId entity{};
        asset::AssetGuid asset{};
        std::string sourceText;
        float tickInterval = 0.1f;
        float accumulator = 0.0f;
        BehaviorTreeStatus status = BehaviorTreeStatus::Idle;
    };

    World* world_ = nullptr;
    asset::AssetService* assets_ = nullptr;
    BT::BehaviorTreeFactory factory;
    BehaviorContext context;
    std::unordered_map<std::uint64_t, Instance> instances;
    BehaviorTreeStats stats;
    std::vector<NavRequest> navRequests;
    std::vector<AiCommand> commands;
    ScriptNodeCallback scriptNodeCallback;

    bool initialize(World& world, asset::AssetService* assets, std::string* error) {
        if (world_ != nullptr) {
            return fail(error, "behavior tree service is already initialized");
        }
        world_ = &world;
        assets_ = assets;
        context.world = &world;
        context.navRequests = &navRequests;
        context.commands = &commands;
        context.scriptNode = &scriptNodeCallback;
        factory.registerNodeType<SetBlackboardNode>("SetBlackboardValue");
        factory.registerNodeType<BlackboardConditionNode>("BlackboardCondition");
        factory.registerNodeType<ScriptActionNode>("ScriptAction", &context);
        factory.registerNodeType<WaitNode>("Wait", &context);
        factory.registerNodeType<LogNode>("Log");
        factory.registerNodeType<NavMoveToNode>("NavMoveTo", &context);
        factory.registerNodeType<NavStopNode>("NavStop", &context);
        factory.registerNodeType<FaceTargetNode>("FaceTarget", &context);
        factory.registerNodeType<EmitCommandNode>("PlayAnimation", &context,
                                                  AiCommandKind::PlayAnimation);
        factory.registerNodeType<EmitCommandNode>("Signal", &context, AiCommandKind::Signal);
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }

    bool fail(std::string* error, std::string message) const {
        if (error != nullptr) {
            *error = std::move(message);
        }
        return false;
    }

    void shutdown() {
        instances.clear();
        navRequests.clear();
        commands.clear();
        world_ = nullptr;
        assets_ = nullptr;
        stats = {};
    }

    bool applyComponentBlackboard(const BehaviorTreeAgent& component, BT::Blackboard& blackboard) {
        for (const BlackboardValue& value : component.blackboard) {
            if (!setBlackboardValue(blackboard, value)) {
                return false;
            }
        }
        return true;
    }

    bool loadText(const PersistentId entity, const std::string_view text,
                  const asset::AssetGuid sourceAsset, std::string* error) {
        if (world_ == nullptr) {
            (void)fail(error, "behavior tree service is not initialized");
            ++stats.loadFailures;
            return false;
        }
        std::string xml(text);
        if (isJsonText(text)) {
            if (!jsonToXml(text, xml, error)) {
                ++stats.loadFailures;
                return false;
            }
        }
        try {
            BT::Tree tree = factory.createTreeFromText(xml);
            const entt::entity native = world_->lookup(entity);
            const BehaviorTreeAgent* component =
                native != entt::null ? world_->registry().try_get<BehaviorTreeAgent>(native)
                                     : nullptr;
            float interval = component != nullptr ? component->tickInterval : 0.1f;
            if (component != nullptr &&
                !applyComponentBlackboard(*component, *tree.rootBlackboard())) {
                (void)fail(error, "behavior tree component blackboard is invalid");
                ++stats.loadFailures;
                return false;
            }
            Instance instance;
            instance.tree = std::make_unique<BT::Tree>(std::move(tree));
            instance.entity = entity;
            instance.asset = sourceAsset;
            instance.sourceText.assign(text);
            instance.tickInterval = interval;
            instance.status = BehaviorTreeStatus::Idle;
            instances[entity.value] = std::move(instance);
            if (error != nullptr) {
                error->clear();
            }
            return true;
        } catch (const std::exception& exception) {
            (void)fail(error, std::string("behavior tree load failed: ") + exception.what());
            ++stats.loadFailures;
            return false;
        }
    }

    bool loadTree(const PersistentId entity, const asset::AssetGuid asset, std::string* error) {
        if (assets_ == nullptr) {
            (void)fail(error, "asset service is not available");
            ++stats.loadFailures;
            return false;
        }
        const auto info = assets_->findByGuid(asset);
        if (!info) {
            (void)fail(error, "behavior tree asset guid was not found");
            ++stats.loadFailures;
            return false;
        }
        auto reader = assets_->openRaw(info->address, error);
        if (!reader || !reader->valid()) {
            ++stats.loadFailures;
            return false;
        }
        std::vector<std::byte> bytes(static_cast<std::size_t>(reader->size()));
        if (!bytes.empty() && !reader->read(0, bytes, error)) {
            ++stats.loadFailures;
            return false;
        }
        const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        return loadText(entity, text, asset, error);
    }

    void update(World& world, const float deltaSeconds) {
        if (!std::isfinite(deltaSeconds) || deltaSeconds < 0.0f) {
            return;
        }
        std::vector<std::uint64_t> invalid;
        for (auto& [key, instance] : instances) {
            (void)key;
            const entt::entity entity = world.lookup(instance.entity);
            if (entity == entt::null) {
                invalid.push_back(instance.entity.value);
                continue;
            }
            const BehaviorTreeAgent* component =
                world.registry().try_get<BehaviorTreeAgent>(entity);
            if (component == nullptr || !component->enabled) {
                instance.status = BehaviorTreeStatus::Idle;
                continue;
            }
            instance.tickInterval = component->tickInterval;
            instance.accumulator += deltaSeconds;
            if (instance.tickInterval > 0.0f && instance.accumulator < instance.tickInterval) {
                continue;
            }
            const float tickSeconds =
                instance.tickInterval > 0.0f ? instance.accumulator : deltaSeconds;
            instance.accumulator = 0.0f;
            context.entity = instance.entity;
            context.deltaSeconds = tickSeconds;
            const auto started = std::chrono::steady_clock::now();
            try {
                const BT::NodeStatus status = instance.tree->tickOnce();
                instance.status = fromBtStatus(status);
                ++stats.ticks;
            } catch (const std::exception& exception) {
                instance.status = BehaviorTreeStatus::Failure;
                ++stats.tickFailures;
                std::printf("[ai] behavior tree tick failed: %s\n", exception.what());
            }
            const double elapsed = std::chrono::duration<double, std::milli>(
                                       std::chrono::steady_clock::now() - started)
                                       .count();
            stats.lastTickMs = elapsed;
            stats.maxTickMs = std::max(stats.maxTickMs, elapsed);
        }
        for (const std::uint64_t key : invalid) {
            instances.erase(key);
        }
        stats.instances = static_cast<std::uint32_t>(instances.size());
    }

    Instance* find(const PersistentId entity) {
        const auto found = instances.find(entity.value);
        return found == instances.end() ? nullptr : &found->second;
    }

    const Instance* find(const PersistentId entity) const {
        const auto found = instances.find(entity.value);
        return found == instances.end() ? nullptr : &found->second;
    }
};

BehaviorTreeService::BehaviorTreeService() : impl_(std::make_unique<Impl>()) {}

BehaviorTreeService::~BehaviorTreeService() = default;

bool BehaviorTreeService::initialize(World& world, asset::AssetService* assets,
                                     std::string* error) {
    return impl_->initialize(world, assets, error);
}

void BehaviorTreeService::shutdown() { impl_->shutdown(); }

bool BehaviorTreeService::loadTree(const PersistentId entity, const asset::AssetGuid asset,
                                   std::string* error) {
    return impl_->loadTree(entity, asset, error);
}

bool BehaviorTreeService::loadTreeFromText(const PersistentId entity, const std::string_view text,
                                           std::string* error) {
    return impl_->loadText(entity, text, {}, error);
}

bool BehaviorTreeService::reloadTree(const PersistentId entity, std::string* error) {
    Impl::Instance* instance = impl_->find(entity);
    if (instance == nullptr) {
        return impl_->fail(error, "behavior tree instance was not found");
    }
    if (instance->asset.valid()) {
        return impl_->loadTree(entity, instance->asset, error);
    }
    return impl_->loadText(entity, instance->sourceText, instance->asset, error);
}

bool BehaviorTreeService::haltTree(const PersistentId entity) {
    Impl::Instance* instance = impl_->find(entity);
    if (instance == nullptr) {
        return false;
    }
    try {
        instance->tree->haltTree();
    } catch (const std::exception&) {
    }
    impl_->instances.erase(entity.value);
    return true;
}

bool BehaviorTreeService::restartTree(const PersistentId entity) {
    Impl::Instance* instance = impl_->find(entity);
    if (instance == nullptr) {
        return false;
    }
    try {
        instance->tree->haltTree();
    } catch (const std::exception&) {
    }
    instance->accumulator = 0.0f;
    instance->status = BehaviorTreeStatus::Idle;
    return true;
}

bool BehaviorTreeService::setBlackboard(const PersistentId entity, const std::string_view key,
                                        const BlackboardValue& value) {
    Impl::Instance* instance = impl_->find(entity);
    if (instance == nullptr || key.empty()) {
        return false;
    }
    BlackboardValue copy = value;
    copy.name = std::string(key);
    return setBlackboardValue(*instance->tree->rootBlackboard(), copy);
}

bool BehaviorTreeService::getBlackboard(const PersistentId entity, const std::string_view key,
                                        BlackboardValue& out) const {
    const Impl::Instance* instance = impl_->find(entity);
    if (instance == nullptr || key.empty()) {
        return false;
    }
    const BT::Blackboard& blackboard = *instance->tree->rootBlackboard();
    for (const BlackboardValueType type :
         {BlackboardValueType::Bool, BlackboardValueType::Int, BlackboardValueType::Float,
          BlackboardValueType::String, BlackboardValueType::Vec3}) {
        if (getBlackboardValue(blackboard, key, type, out)) {
            return true;
        }
    }
    return false;
}

void BehaviorTreeService::setScriptNodeCallback(ScriptNodeCallback callback) {
    impl_->scriptNodeCallback = std::move(callback);
}

void BehaviorTreeService::update(World& world, const float deltaSeconds) {
    impl_->update(world, deltaSeconds);
}

BehaviorTreeStatus BehaviorTreeService::status(const PersistentId entity) const {
    const Impl::Instance* instance = impl_->find(entity);
    return instance != nullptr ? instance->status : BehaviorTreeStatus::Idle;
}

const BehaviorTreeStats& BehaviorTreeService::stats() const noexcept { return impl_->stats; }

bool BehaviorTreeService::debugSnapshot(const PersistentId entity,
                                        std::vector<BehaviorTreeDebugNode>& out) const {
    const Impl::Instance* instance = impl_->find(entity);
    if (instance == nullptr) {
        return false;
    }
    out.clear();
    instance->tree->applyVisitor([&out](const BT::TreeNode* node) {
        BehaviorTreeDebugNode debug;
        debug.name = node->name();
        debug.type = node->registrationName();
        debug.status = std::string(statusName(node->status()));
        out.push_back(std::move(debug));
    });
    return true;
}

std::span<const NavRequest> BehaviorTreeService::navRequests() const noexcept {
    return impl_->navRequests;
}

std::span<const AiCommand> BehaviorTreeService::commands() const noexcept {
    return impl_->commands;
}

void BehaviorTreeService::clearOutputs() noexcept {
    impl_->navRequests.clear();
    impl_->commands.clear();
}

void registerBehaviorTreeSystems(World& world, BehaviorTreeService& service) {
    world.scheduler().add(FramePhase::FixedUpdate, "ai.behavior_tree", {}, -50,
                          [&service](World& currentWorld, const float deltaSeconds) {
                              service.update(currentWorld, deltaSeconds);
                          });
}

} // namespace hbn::ai
