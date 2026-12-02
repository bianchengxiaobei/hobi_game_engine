#include "hbn/plugin/plugin_host.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#if defined(_MSC_VER)
#include <excpt.h>
#endif

#include <hbn/core/log.hpp>
#include <hbn/world/world.hpp>

namespace hbn::plugin {
namespace {

PluginHost* asHost(void* host) { return static_cast<PluginHost*>(host); }

LogLevel toLogLevel(std::int32_t level) noexcept {
    switch (level) {
    case 0:
        return LogLevel::Trace;
    case 1:
        return LogLevel::Debug;
    case 2:
        return LogLevel::Info;
    case 3:
        return LogLevel::Warn;
    case 4:
        return LogLevel::Error;
    case 5:
        return LogLevel::Fatal;
    default:
        return LogLevel::Info;
    }
}

#if defined(_MSC_VER)
constexpr unsigned long kCppExceptionCode = 0xE06D7363ul;

int callAttachSeh(const HbnPluginDescV1* desc, void* host, const HbnHostApiV1* api,
                  std::int32_t* result) {
    __try {
        *result = desc->attach(host, api);
        return 0;
    } __except (GetExceptionCode() == kCppExceptionCode ? EXCEPTION_CONTINUE_SEARCH
                                                        : EXCEPTION_EXECUTE_HANDLER) {
        return 1;
    }
}

int callDetachSeh(const HbnPluginDescV1* desc, void* host) {
    __try {
        desc->detach(host);
        return 0;
    } __except (GetExceptionCode() == kCppExceptionCode ? EXCEPTION_CONTINUE_SEARCH
                                                        : EXCEPTION_EXECUTE_HANDLER) {
        return 1;
    }
}

int callSystemSeh(HbnSystemUpdateFn update, void* userData, float dt) {
    __try {
        update(userData, dt);
        return 0;
    } __except (GetExceptionCode() == kCppExceptionCode ? EXCEPTION_CONTINUE_SEARCH
                                                        : EXCEPTION_EXECUTE_HANDLER) {
        return 1;
    }
}
#endif

} // namespace

PluginHost::PluginHost(World& world) : world_(&world), ownerThread_(std::this_thread::get_id()) {}

PluginHost::~PluginHost() { unload(); }

Result<void> PluginHost::load(std::string_view path) {
    Result<std::shared_ptr<PluginLibrary>> acquired = PluginLibraryCache::instance().acquire(path);
    if (!acquired) {
        return Result<void>::failure(acquired.error());
    }
    return attach(std::move(acquired.value()));
}

Result<void> PluginHost::attach(std::shared_ptr<PluginLibrary> library) {
    if (loaded() || desc_ != nullptr) {
        return Result<void>::failure("a plugin is already loaded");
    }
    if (!library) {
        return Result<void>::failure("plugin library is null");
    }
    if (failed_.load()) {
        return Result<void>::failure("plugin host is failed: " + lastError());
    }

    const HbnPluginDescV1* desc = library->descriptor();
    if (desc == nullptr) {
        return Result<void>::failure("plugin descriptor is null");
    }
    if (desc->struct_size < sizeof(HbnPluginDescV1)) {
        return Result<void>::failure("plugin descriptor is too small");
    }
    const std::uint32_t pluginApiVersion = desc->api_version;
    if (pluginApiVersion != HBN_PLUGIN_ABI_VERSION) {
        return Result<void>::failure("plugin API version " + std::to_string(pluginApiVersion) +
                                     " does not match " + std::to_string(HBN_PLUGIN_ABI_VERSION));
    }
    if (desc->name == nullptr || *desc->name == '\0' || desc->version == nullptr ||
        *desc->version == '\0') {
        return Result<void>::failure("plugin has no name or version");
    }
    if (desc->attach == nullptr || desc->detach == nullptr) {
        return Result<void>::failure("plugin has no attach/detach callback");
    }

    HbnHostApiV1 api{};
    api.struct_size = sizeof(HbnHostApiV1);
    api.abi_version = HBN_HOST_API_VERSION;
    api.register_component_type = &PluginHost::registerComponentTypeCallback;
    api.create_entity = &PluginHost::createEntityCallback;
    api.destroy_entity = &PluginHost::destroyEntityCallback;
    api.get_component = &PluginHost::getComponentCallback;
    api.add_component = &PluginHost::addComponentCallback;
    api.remove_component = &PluginHost::removeComponentCallback;
    api.register_system = &PluginHost::registerSystemCallback;
    api.log = &PluginHost::logCallback;
    api.load_asset = &PluginHost::loadAssetCallback;
    api.release_asset = &PluginHost::releaseAssetCallback;
    api.register_asset_type = &PluginHost::registerAssetTypeCallback;

    library_ = std::move(library);
    desc_ = desc;
    api_ = api;
    detachFailed_.store(false);

    std::int32_t attachResult = 0;
    const CallRescue rescue = callAttach(desc, this, &api_, &attachResult);
    if (rescue != CallRescue::Ok) {
        const std::string reason = rescue == CallRescue::Seh
                                       ? "plugin attach raised a structured exception"
                                       : "plugin attach raised an exception";
        cleanupRegistrations();
        desc_ = nullptr;
        api_ = {};
        library_.reset();
        fail(reason);
        return Result<void>::failure(reason);
    }
    if (attachResult != 0) {
        cleanupRegistrations();
        desc_ = nullptr;
        api_ = {};
        library_.reset();
        return Result<void>::failure("plugin attach failed with code " +
                                     std::to_string(attachResult));
    }
    if (failed_.load()) {
        const std::string reason = lastError();
        cleanupRegistrations();
        desc_ = nullptr;
        api_ = {};
        library_.reset();
        return Result<void>::failure(reason);
    }

    library_->acquireHostRef();
    return Result<void>::success();
}

Result<void> PluginHost::suspend() {
    if (desc_ == nullptr && !library_) {
        return Result<void>::success();
    }
    if (desc_ == nullptr) {
        return Result<void>::failure("plugin is not attached");
    }
    detach(true);
    if (detachFailed_.load()) {
        return Result<void>::failure(lastError());
    }
    return Result<void>::success();
}

Result<void> PluginHost::resume() {
    if (desc_ != nullptr) {
        return Result<void>::failure("a plugin is already attached");
    }
    if (!library_) {
        return Result<void>::failure("plugin library is not retained");
    }
    std::shared_ptr<PluginLibrary> library = library_;
    library_.reset();
    return attach(std::move(library));
}

void PluginHost::unload() { detach(false); }

bool PluginHost::loaded() const noexcept {
    return library_ != nullptr && library_->descriptor() != nullptr && desc_ != nullptr;
}

const HbnPluginDescV1* PluginHost::descriptor() const noexcept { return desc_; }

const std::shared_ptr<PluginLibrary>& PluginHost::library() const noexcept { return library_; }

ForeignComponentStore& PluginHost::components() noexcept { return components_; }

const ForeignComponentStore& PluginHost::components() const noexcept { return components_; }

const std::vector<HbnEntity>& PluginHost::createdEntities() const noexcept { return entities_; }

std::size_t PluginHost::assetTypeCount() const noexcept { return assetTypes_.size(); }

PluginStats PluginHost::stats() const noexcept {
    PluginStats stats;
    stats.entities = entities_.size();
    stats.componentTypes = components_.typeCount();
    stats.componentBytes = components_.allocatedBytes();
    stats.systems = systems_.size();
    stats.assets = assets_.size();
    stats.assetTypes = assetTypes_.size();
    return stats;
}

std::vector<std::uint64_t> PluginHost::componentTypeIds() const { return componentTypes_; }

std::vector<std::string> PluginHost::assetTypeNames() const { return assetTypes_; }

std::vector<ForeignComponentAllocation> PluginHost::componentAllocations() const {
    return components_.allocations();
}

void PluginHost::setComponentTypeValidator(ComponentTypeValidator validator) {
    componentTypeValidator_ = std::move(validator);
}

void PluginHost::setAssetTypeValidator(AssetTypeValidator validator) {
    assetTypeValidator_ = std::move(validator);
}

void PluginHost::setLimits(const PluginLimits& limits) noexcept { limits_ = limits; }

const PluginLimits& PluginHost::limits() const noexcept { return limits_; }

bool PluginHost::failed() const noexcept { return failed_.load(); }

std::string PluginHost::lastError() const {
    std::lock_guard<std::mutex> lock(failureMutex_);
    return lastError_;
}

bool PluginHost::detachFailed() const noexcept { return detachFailed_.load(); }

void PluginHost::stopSystems() noexcept {
    if (world_ != nullptr) {
        for (const std::uint64_t system : systems_) {
            world_->scheduler().remove(system);
        }
    }
    systems_.clear();
}

bool PluginHost::checkOwnerThread(std::string_view operation) {
    if (std::this_thread::get_id() == ownerThread_) {
        return true;
    }
    fail("plugin called HostApi from a non-owner thread: " + std::string(operation));
    return false;
}

void PluginHost::fail(std::string message) {
    bool expected = false;
    if (!failed_.compare_exchange_strong(expected, true)) {
        return;
    }
    std::lock_guard<std::mutex> lock(failureMutex_);
    lastError_ = std::move(message);
}

PluginHost::CallRescue PluginHost::callAttach(const HbnPluginDescV1* desc, void* host,
                                              const HbnHostApiV1* api, std::int32_t* result) {
#if defined(_MSC_VER)
    try {
        return callAttachSeh(desc, host, api, result) == 0 ? CallRescue::Ok : CallRescue::Seh;
    } catch (...) {
        return CallRescue::Exception;
    }
#else
    try {
        *result = desc->attach(host, api);
        return CallRescue::Ok;
    } catch (...) {
        return CallRescue::Exception;
    }
#endif
}

PluginHost::CallRescue PluginHost::callDetach(const HbnPluginDescV1* desc, void* host) {
#if defined(_MSC_VER)
    try {
        return callDetachSeh(desc, host) == 0 ? CallRescue::Ok : CallRescue::Seh;
    } catch (...) {
        return CallRescue::Exception;
    }
#else
    try {
        desc->detach(host);
        return CallRescue::Ok;
    } catch (...) {
        return CallRescue::Exception;
    }
#endif
}

PluginHost::CallRescue PluginHost::callSystem(const HbnSystemUpdateFn update, void* userData,
                                              float dt) {
#if defined(_MSC_VER)
    try {
        return callSystemSeh(update, userData, dt) == 0 ? CallRescue::Ok : CallRescue::Seh;
    } catch (...) {
        return CallRescue::Exception;
    }
#else
    try {
        update(userData, dt);
        return CallRescue::Ok;
    } catch (...) {
        return CallRescue::Exception;
    }
#endif
}

void PluginHost::invokeSystem(PluginHost* self, HbnSystemUpdateFn update, void* userData,
                              float dt) {
    if (self == nullptr || self->failed_.load()) {
        return;
    }
    if (!self->checkOwnerThread("system callback")) {
        return;
    }

    const auto start = std::chrono::steady_clock::now();
    const CallRescue rescue = callSystem(update, userData, dt);
    const double elapsedMs =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    if (rescue != CallRescue::Ok) {
        self->fail(rescue == CallRescue::Seh ? "plugin system raised a structured exception"
                                             : "plugin system raised an exception");
        return;
    }

    if (self->limits_.maxSystemUpdateMs > 0.0 && elapsedMs > self->limits_.maxSystemUpdateMs) {
        ++self->overBudgetCount_;
        if (self->limits_.maxConsecutiveOverBudget > 0 &&
            self->overBudgetCount_ >= self->limits_.maxConsecutiveOverBudget) {
            self->fail("plugin system exceeded the frame budget");
        }
    } else {
        self->overBudgetCount_ = 0;
    }
}

std::uint64_t PluginHost::registerComponentTypeCallback(void* host, const HbnComponentDesc* desc) {
    PluginHost* self = asHost(host);
    if (self == nullptr || self->desc_ == nullptr || self->failed_.load() || desc == nullptr ||
        desc->struct_size < sizeof(HbnComponentDesc) || desc->name == nullptr ||
        *desc->name == '\0') {
        return 0;
    }
    if (!self->checkOwnerThread("register_component_type")) {
        return 0;
    }
    if (self->componentTypes_.size() >= self->limits_.maxComponentTypes) {
        self->fail("plugin component type quota exceeded");
        return 0;
    }

    ForeignComponentType type;
    type.id = desc->type_id;
    type.name = desc->name;
    type.size = desc->size;
    type.alignment = desc->alignment;
    type.version = desc->version;
    type.flags = desc->flags;

    if (self->componentTypeValidator_ && !self->componentTypeValidator_(type.id, type.name)) {
        return 0;
    }
    if (!self->components_.registerType(type)) {
        return 0;
    }
    self->componentTypes_.push_back(type.id);
    return type.id;
}

HbnEntity PluginHost::createEntityCallback(void* host) {
    PluginHost* self = asHost(host);
    if (self == nullptr || self->world_ == nullptr || self->desc_ == nullptr ||
        self->failed_.load()) {
        return 0;
    }
    if (!self->checkOwnerThread("create_entity")) {
        return 0;
    }
    if (self->entities_.size() >= self->limits_.maxEntities) {
        self->fail("plugin entity quota exceeded");
        return 0;
    }

    const PersistentId id = self->world_->commands().create();
    if (!id.valid()) {
        return 0;
    }
    self->entities_.push_back(id.value);
    return id.value;
}

void PluginHost::destroyEntityCallback(void* host, HbnEntity entity) {
    PluginHost* self = asHost(host);
    if (self == nullptr || self->world_ == nullptr || self->desc_ == nullptr ||
        self->failed_.load()) {
        return;
    }
    if (!self->checkOwnerThread("destroy_entity")) {
        return;
    }

    self->world_->commands().destroy(PersistentId{entity});
    self->components_.removeEntity(entity);
    self->entities_.erase(std::remove(self->entities_.begin(), self->entities_.end(), entity),
                          self->entities_.end());
}

void* PluginHost::getComponentCallback(void* host, HbnEntity entity, std::uint64_t typeId) {
    PluginHost* self = asHost(host);
    if (self == nullptr || self->desc_ == nullptr || self->failed_.load() ||
        !self->checkOwnerThread("get_component")) {
        return nullptr;
    }
    return self->components_.get(entity, typeId);
}

std::int32_t PluginHost::addComponentCallback(void* host, HbnEntity entity, std::uint64_t typeId,
                                              const void* data) {
    PluginHost* self = asHost(host);
    if (self == nullptr || self->desc_ == nullptr || self->failed_.load() ||
        !self->checkOwnerThread("add_component")) {
        return 1;
    }
    const ForeignComponentType* type = self->components_.type(typeId);
    if (type == nullptr) {
        return 1;
    }
    const bool exists = self->components_.get(entity, typeId) != nullptr;
    if (!exists) {
        const std::size_t limit = self->limits_.maxComponentBytes;
        const std::size_t allocated = self->components_.allocatedBytes();
        if (type->size > limit || allocated > limit - type->size) {
            self->fail("plugin component byte quota exceeded");
            return 1;
        }
    }
    return self->components_.add(entity, typeId, data) ? 0 : 1;
}

void PluginHost::removeComponentCallback(void* host, HbnEntity entity, std::uint64_t typeId) {
    PluginHost* self = asHost(host);
    if (self != nullptr && self->desc_ != nullptr && !self->failed_.load() &&
        self->checkOwnerThread("remove_component")) {
        self->components_.remove(entity, typeId);
    }
}

void PluginHost::registerSystemCallback(void* host, const HbnSystemDesc* desc) {
    PluginHost* self = asHost(host);
    if (self == nullptr || self->world_ == nullptr || self->desc_ == nullptr ||
        self->failed_.load() || desc == nullptr || desc->struct_size < sizeof(HbnSystemDesc) ||
        desc->update == nullptr || desc->phase < 0 ||
        desc->phase >= static_cast<std::int32_t>(kFramePhaseCount)) {
        return;
    }
    if (!self->checkOwnerThread("register_system")) {
        return;
    }
    if (self->systems_.size() >= self->limits_.maxSystems) {
        self->fail("plugin system quota exceeded");
        return;
    }

    const std::string name = desc->name != nullptr ? desc->name : "plugin.system";
    const HbnSystemUpdateFn update = desc->update;
    void* userData = desc->user_data;
    const std::uint64_t id = self->world_->scheduler().add(
        static_cast<FramePhase>(desc->phase), name, {}, desc->priority,
        [self, update, userData](World&, float dt) { invokeSystem(self, update, userData, dt); });
    if (id != SystemScheduler::kInvalidSystemId) {
        self->systems_.push_back(id);
    }
}

void PluginHost::logCallback(std::int32_t level, const char* category, const char* message) {
    const std::string_view categoryView = category != nullptr ? category : "plugin";
    const std::string_view messageView = message != nullptr ? message : "";
    log::write(toLogLevel(level), categoryView, messageView);
}

HbnAsset PluginHost::loadAssetCallback(void* host, const char* guid) {
    PluginHost* self = asHost(host);
    if (self == nullptr || self->desc_ == nullptr || self->failed_.load() || guid == nullptr ||
        *guid == '\0') {
        return 0;
    }
    if (!self->checkOwnerThread("load_asset")) {
        return 0;
    }
    if (self->assets_.size() >= self->limits_.maxAssets) {
        self->fail("plugin asset quota exceeded");
        return 0;
    }

    const HbnAsset asset = self->nextAsset_++;
    self->assets_.emplace(asset, guid);
    return asset;
}

void PluginHost::releaseAssetCallback(void* host, HbnAsset asset) {
    PluginHost* self = asHost(host);
    if (self != nullptr && !self->failed_.load() && self->checkOwnerThread("release_asset")) {
        self->assets_.erase(asset);
    }
}

std::uint64_t PluginHost::registerAssetTypeCallback(void* host, const HbnAssetTypeDesc* desc) {
    PluginHost* self = asHost(host);
    if (self == nullptr || self->desc_ == nullptr || self->failed_.load() || desc == nullptr ||
        desc->struct_size < sizeof(HbnAssetTypeDesc) || desc->name == nullptr ||
        *desc->name == '\0') {
        return 0;
    }
    if (!self->checkOwnerThread("register_asset_type")) {
        return 0;
    }
    if (self->assetTypes_.size() >= self->limits_.maxAssets) {
        self->fail("plugin asset type quota exceeded");
        return 0;
    }

    if (self->assetTypeValidator_ && !self->assetTypeValidator_(desc->name)) {
        return 0;
    }
    self->assetTypes_.emplace_back(desc->name);
    return self->assetTypes_.size();
}

void PluginHost::cleanupRegistrations() {
    if (world_ != nullptr) {
        for (const std::uint64_t system : systems_) {
            world_->scheduler().remove(system);
        }
        for (const HbnEntity entity : entities_) {
            world_->commands().destroy(PersistentId{entity});
        }
    }
    systems_.clear();
    entities_.clear();
    for (const std::uint64_t type : componentTypes_) {
        components_.unregisterType(type);
    }
    components_.clear();
    componentTypes_.clear();
    assets_.clear();
    assetTypes_.clear();
    nextAsset_ = 1;
}

void PluginHost::detach(bool keepLibrary) {
    const bool wasAttached = desc_ != nullptr;
    bool detachCrashed = false;
    if (desc_ != nullptr && desc_->detach != nullptr) {
        const CallRescue rescue = callDetach(desc_, this);
        if (rescue != CallRescue::Ok) {
            detachCrashed = true;
            detachFailed_.store(true);
            fail(rescue == CallRescue::Seh ? "plugin detach raised a structured exception"
                                           : "plugin detach raised an exception");
            stopSystems();
        }
    }
    if (!detachCrashed) {
        cleanupRegistrations();
        if (world_ != nullptr) {
            world_->flushStructural();
        }
    }
    if (library_) {
        if (keepLibrary || detachCrashed) {
            library_->setSticky(true);
        } else if (wasAttached) {
            library_->setSticky(false);
        }
        if (wasAttached) {
            library_->releaseHostRef();
        }
    }
    desc_ = nullptr;
    api_ = {};
    overBudgetCount_ = 0;
    if (!keepLibrary && !detachFailed_.load()) {
        library_.reset();
    }
}

} // namespace hbn::plugin
