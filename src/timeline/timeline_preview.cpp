#include <hbn/timeline/timeline_preview.hpp>

#include <hbn/camera/camera.hpp>
#include <hbn/scene/animatable_properties.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/scene/timeline_config.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

namespace hbn::timeline {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

} // namespace

struct TimelinePreviewSession::Impl {
    std::unique_ptr<World> world;
    std::unique_ptr<AnimatablePropertyRegistry> registry;
    std::unique_ptr<TimelineService> service;
    asset::AssetService* assets = nullptr;
    asset::AssetGuid asset{};
    PersistentId player{};
    bool initialized = false;
    bool runtimeBuilt = false;

    TimelinePlayer* component() {
        if (world == nullptr || !player.valid()) {
            return nullptr;
        }
        return world->registry().try_get<TimelinePlayer>(world->lookup(player));
    }

    const TimelinePlayer* component() const {
        if (world == nullptr || !player.valid()) {
            return nullptr;
        }
        return world->registry().try_get<TimelinePlayer>(world->lookup(player));
    }

    void reset() {
        service.reset();
        registry.reset();
        world.reset();
        player = PersistentId{};
        asset = asset::AssetGuid{};
        initialized = false;
        runtimeBuilt = false;
    }
};

TimelinePreviewSession::TimelinePreviewSession() : impl_(std::make_unique<Impl>()) {}

TimelinePreviewSession::~TimelinePreviewSession() { shutdown(); }

void TimelinePreviewSession::setAssetService(asset::AssetService* assets) noexcept {
    if (!impl_) {
        return;
    }
    impl_->assets = assets;
    if (impl_->service != nullptr) {
        impl_->service->setAssetService(assets);
    }
}

bool TimelinePreviewSession::initialize(const World& source, const TimelinePreviewConfig& config,
                                        const std::span<const std::byte> timelineJson,
                                        std::string* error) {
    if (!impl_) {
        return fail(error, "timeline preview session has been moved from");
    }
    if (impl_->initialized) {
        return fail(error, "timeline preview session is already initialized");
    }
    if (!config.asset.valid()) {
        return fail(error, "timeline preview asset is invalid");
    }
    if (!std::isfinite(config.startTime)) {
        return fail(error, "timeline preview start time is not finite");
    }
    if (!std::isfinite(config.speed)) {
        return fail(error, "timeline preview speed is not finite");
    }
    if (!timelineRuntimeAvailable()) {
        return fail(error, "TimelineCpp is unavailable");
    }

    impl_->reset();
    impl_->asset = config.asset;
    impl_->world = std::make_unique<World>();

    scene::SceneData scene;
    std::string sceneError;
    if (!scene::SceneWriter::write(source, {}, scene, &sceneError)) {
        impl_->reset();
        return fail(error, sceneError.empty() ? "timeline preview clone failed" : sceneError);
    }
    scene::SceneLoader loader;
    if (!loader.instantiate(scene, *impl_->world, &sceneError)) {
        impl_->reset();
        return fail(error, sceneError.empty() ? "timeline preview load failed" : sceneError);
    }
    impl_->world->endFrame(0.0F);

    for (const auto [entity, rig] : source.registry().view<const camera::CameraRig>().each()) {
        const entt::entity clone = impl_->world->lookup(source.persistentId(entity));
        if (clone != entt::null) {
            impl_->world->registry().emplace_or_replace<camera::CameraRig>(clone, rig);
        }
    }
    for (const auto [entity, group] :
         source.registry().view<const camera::CameraTargetGroup>().each()) {
        const entt::entity clone = impl_->world->lookup(source.persistentId(entity));
        if (clone != entt::null) {
            impl_->world->registry().emplace_or_replace<camera::CameraTargetGroup>(clone, group);
        }
    }

    impl_->registry = std::make_unique<AnimatablePropertyRegistry>();
    impl_->registry->registerBuiltins();
    impl_->service = std::make_unique<TimelineService>();
    impl_->service->setAssetService(impl_->assets);
    impl_->service->setMuteAudioScrubbing(!config.audioScrubbing);
    impl_->service->setSourceRoot(config.sourceRoot);
    impl_->service->setPropertyRegistry(impl_->registry.get());
    if (!impl_->service->loadAsset(config.asset, timelineJson, &sceneError)) {
        impl_->reset();
        return fail(error, sceneError.empty() ? "timeline preview asset load failed" : sceneError);
    }

    impl_->world->registry().clear<TimelinePlayerConfig>();
    impl_->world->registry().clear<TimelinePlayer>();
    impl_->player = impl_->world->commands().create({}, [this, &config](const entt::entity entity) {
        TimelinePlayer component;
        component.asset = config.asset;
        component.loop = config.loop;
        component.speed = config.speed;
        component.bindings = config.bindings;
        component.time = std::max(0.0, config.startTime);
        impl_->world->registry().emplace<TimelinePlayer>(entity, std::move(component));
    });
    impl_->world->commands().flush(impl_->world->registry());
    impl_->initialized = true;
    return true;
}

bool TimelinePreviewSession::reload(const std::span<const std::byte> timelineJson,
                                    std::string* error) {
    if (!impl_ || !impl_->initialized || impl_->service == nullptr) {
        return fail(error, "timeline preview session is not initialized");
    }
    std::string loadError;
    if (!impl_->service->loadAsset(impl_->asset, timelineJson, &loadError)) {
        return fail(error, loadError.empty() ? "timeline preview asset reload failed" : loadError);
    }
    if (!impl_->runtimeBuilt) {
        return true;
    }
    if (!impl_->service->update(*impl_->world, 0.0F, &loadError)) {
        return fail(error, loadError.empty() ? "timeline preview update failed" : loadError);
    }
    return true;
}

bool TimelinePreviewSession::play(std::string* error) {
    if (!impl_ || !impl_->initialized || impl_->service == nullptr ||
        impl_->component() == nullptr) {
        return fail(error, "timeline preview session is not initialized");
    }
    if (!impl_->service->play(*impl_->world, impl_->player)) {
        return fail(error, "timeline preview player is missing");
    }
    return step(0.0F, error);
}

bool TimelinePreviewSession::pause(std::string* error) {
    if (!impl_ || !impl_->initialized || impl_->service == nullptr ||
        impl_->component() == nullptr) {
        return fail(error, "timeline preview session is not initialized");
    }
    if (!impl_->service->pause(*impl_->world, impl_->player)) {
        return fail(error, "timeline preview player is missing");
    }
    return step(0.0F, error);
}

bool TimelinePreviewSession::setTime(const double time, std::string* error) {
    if (!impl_ || !impl_->initialized || impl_->service == nullptr ||
        impl_->component() == nullptr) {
        return fail(error, "timeline preview session is not initialized");
    }
    if (!std::isfinite(time)) {
        return fail(error, "timeline preview time is not finite");
    }
    if (!impl_->service->setTime(*impl_->world, impl_->player, std::max(time, 0.0))) {
        return fail(error, "timeline preview player is missing");
    }
    if (!impl_->service->pause(*impl_->world, impl_->player)) {
        return fail(error, "timeline preview player is missing");
    }
    return step(0.0F, error);
}

bool TimelinePreviewSession::step(const float deltaSeconds, std::string* error) {
    if (!impl_ || !impl_->initialized || impl_->service == nullptr) {
        return fail(error, "timeline preview session is not initialized");
    }
    const float delta = std::isfinite(deltaSeconds) && deltaSeconds > 0.0F ? deltaSeconds : 0.0F;
    std::string updateError;
    if (!impl_->service->update(*impl_->world, delta, &updateError)) {
        return fail(error, updateError.empty() ? "timeline preview update failed" : updateError);
    }
    impl_->runtimeBuilt = true;
    return true;
}

World& TimelinePreviewSession::world() noexcept { return *impl_->world; }

const World& TimelinePreviewSession::world() const noexcept { return *impl_->world; }

TimelineService& TimelinePreviewSession::service() noexcept { return *impl_->service; }

const TimelineService& TimelinePreviewSession::service() const noexcept { return *impl_->service; }

PersistentId TimelinePreviewSession::player() const noexcept {
    return impl_ != nullptr ? impl_->player : PersistentId{};
}

double TimelinePreviewSession::time() const noexcept {
    const TimelinePlayer* component = impl_ != nullptr ? impl_->component() : nullptr;
    return component != nullptr ? component->time : 0.0;
}

TimelinePlaybackState TimelinePreviewSession::state() const noexcept {
    const TimelinePlayer* component = impl_ != nullptr ? impl_->component() : nullptr;
    return component != nullptr ? component->state : TimelinePlaybackState::Stopped;
}

bool TimelinePreviewSession::initialized() const noexcept {
    return impl_ != nullptr && impl_->initialized;
}

void TimelinePreviewSession::shutdown() noexcept {
    if (impl_ != nullptr) {
        impl_->reset();
    }
}

} // namespace hbn::timeline
