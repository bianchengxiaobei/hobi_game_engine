#include "hbn/plugin/plugin_host.hpp"

#include <algorithm>
#include <string>
#include <utility>

#include <hbn/core/log.hpp>
#include <hbn/platform/dynamic_library.hpp>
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

} // namespace

PluginHost::PluginHost(World& world) : world_(&world) {}

PluginHost::~PluginHost() { unload(); }

Result<void> PluginHost::load(std::string_view path) {
    if (loaded() || library_ != nullptr || desc_ != nullptr) {
        return Result<void>::failure("a plugin is already loaded");
    }

    std::unique_ptr<platform::IDynamicLibrary> library = platform::createDynamicLibrary();
    if (!library) {
        return Result<void>::failure("dynamic library loading is unavailable");
    }

    std::string error;
    if (!library->load(path, &error)) {
        return Result<void>::failure(error.empty() ? "failed to load plugin library" : error);
    }

    using DescriptorFn = const HbnPluginDescV1* (*)();
    const auto descriptorFn = reinterpret_cast<DescriptorFn>(library->symbol("hbn_plugin_desc_v1"));
    if (descriptorFn == nullptr) {
        library->unload();
        return Result<void>::failure("plugin does not export hbn_plugin_desc_v1");
    }

    const HbnPluginDescV1* desc = descriptorFn();
    if (desc == nullptr) {
        library->unload();
        return Result<void>::failure("plugin descriptor is null");
    }
    if (desc->struct_size < sizeof(HbnPluginDescV1)) {
        library->unload();
        return Result<void>::failure("plugin descriptor is too small");
    }
    const std::uint32_t pluginApiVersion = desc->api_version;
    if (pluginApiVersion != HBN_PLUGIN_ABI_VERSION) {
        library->unload();
        return Result<void>::failure("plugin API version " + std::to_string(pluginApiVersion) +
                                     " does not match " + std::to_string(HBN_PLUGIN_ABI_VERSION));
    }
    if (desc->name == nullptr || *desc->name == '\0' || desc->version == nullptr ||
        *desc->version == '\0') {
        library->unload();
        return Result<void>::failure("plugin has no name or version");
    }
    if (desc->attach == nullptr || desc->detach == nullptr) {
        library->unload();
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

    api_ = api;
    const std::int32_t attachResult = desc->attach(this, &api_);
    if (attachResult != 0) {
        cleanupRegistrations();
        api_ = {};
        library->unload();
        return Result<void>::failure("plugin attach failed with code " +
                                     std::to_string(attachResult));
    }

    library_ = std::move(library);
    desc_ = desc;
    return Result<void>::success();
}

void PluginHost::unload() {
    if (desc_ != nullptr && desc_->detach != nullptr) {
        desc_->detach(this);
    }
    cleanupRegistrations();
    if (library_) {
        library_->unload();
        library_.reset();
    }
    desc_ = nullptr;
    api_ = {};
}

bool PluginHost::loaded() const noexcept {
    return library_ != nullptr && library_->loaded() && desc_ != nullptr;
}

const HbnPluginDescV1* PluginHost::descriptor() const noexcept { return desc_; }

ForeignComponentStore& PluginHost::components() noexcept { return components_; }

const ForeignComponentStore& PluginHost::components() const noexcept { return components_; }

const std::vector<HbnEntity>& PluginHost::createdEntities() const noexcept { return entities_; }

std::size_t PluginHost::assetTypeCount() const noexcept { return assetTypes_.size(); }

std::uint64_t PluginHost::registerComponentTypeCallback(void* host, const HbnComponentDesc* desc) {
    PluginHost* self = asHost(host);
    if (self == nullptr || desc == nullptr || desc->struct_size < sizeof(HbnComponentDesc) ||
        desc->name == nullptr || *desc->name == '\0') {
        return 0;
    }

    ForeignComponentType type;
    type.id = desc->type_id;
    type.name = desc->name;
    type.size = desc->size;
    type.alignment = desc->alignment;
    type.version = desc->version;
    type.flags = desc->flags;

    if (!self->components_.registerType(type)) {
        return 0;
    }
    self->componentTypes_.push_back(type.id);
    return type.id;
}

HbnEntity PluginHost::createEntityCallback(void* host) {
    PluginHost* self = asHost(host);
    if (self == nullptr || self->world_ == nullptr) {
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
    if (self == nullptr || self->world_ == nullptr) {
        return;
    }

    self->world_->commands().destroy(PersistentId{entity});
    self->components_.removeEntity(entity);
    self->entities_.erase(std::remove(self->entities_.begin(), self->entities_.end(), entity),
                          self->entities_.end());
}

void* PluginHost::getComponentCallback(void* host, HbnEntity entity, std::uint64_t typeId) {
    PluginHost* self = asHost(host);
    return self == nullptr ? nullptr : self->components_.get(entity, typeId);
}

std::int32_t PluginHost::addComponentCallback(void* host, HbnEntity entity, std::uint64_t typeId,
                                              const void* data) {
    PluginHost* self = asHost(host);
    return self != nullptr && self->components_.add(entity, typeId, data) ? 0 : 1;
}

void PluginHost::removeComponentCallback(void* host, HbnEntity entity, std::uint64_t typeId) {
    PluginHost* self = asHost(host);
    if (self != nullptr) {
        self->components_.remove(entity, typeId);
    }
}

void PluginHost::registerSystemCallback(void* host, const HbnSystemDesc* desc) {
    PluginHost* self = asHost(host);
    if (self == nullptr || self->world_ == nullptr || desc == nullptr ||
        desc->struct_size < sizeof(HbnSystemDesc) || desc->update == nullptr || desc->phase < 0 ||
        desc->phase >= static_cast<std::int32_t>(kFramePhaseCount)) {
        return;
    }

    const std::string name = desc->name != nullptr ? desc->name : "plugin.system";
    const HbnSystemUpdateFn update = desc->update;
    void* userData = desc->user_data;
    const std::uint64_t id = self->world_->scheduler().add(
        static_cast<FramePhase>(desc->phase), name, {}, desc->priority,
        [update, userData](World&, float dt) { update(userData, dt); });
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
    if (self == nullptr || guid == nullptr || *guid == '\0') {
        return 0;
    }

    const HbnAsset asset = self->nextAsset_++;
    self->assets_.emplace(asset, guid);
    return asset;
}

void PluginHost::releaseAssetCallback(void* host, HbnAsset asset) {
    PluginHost* self = asHost(host);
    if (self != nullptr) {
        self->assets_.erase(asset);
    }
}

std::uint64_t PluginHost::registerAssetTypeCallback(void* host, const HbnAssetTypeDesc* desc) {
    PluginHost* self = asHost(host);
    if (self == nullptr || desc == nullptr || desc->struct_size < sizeof(HbnAssetTypeDesc) ||
        desc->name == nullptr || *desc->name == '\0') {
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
    componentTypes_.clear();
    assets_.clear();
    assetTypes_.clear();
    nextAsset_ = 1;
}

} // namespace hbn::plugin
