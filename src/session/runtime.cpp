#include <hbn/session/runtime.hpp>

#include <hbn/app/frame_loop.hpp>
#include <hbn/asset/asset.hpp>
#include <hbn/asset/render_assets.hpp>
#if defined(HBN_SESSION_HAS_AI)
#include <hbn/ai/ai.hpp>
#endif
#if defined(HBN_SESSION_HAS_AUDIO)
#include <hbn/audio/audio.hpp>
#endif
#if defined(HBN_SESSION_HAS_NAV)
#include <hbn/nav/nav.hpp>
#include <hbn/scene/ai_components.hpp>
#endif
#if defined(HBN_SESSION_HAS_STREAMING)
#include <hbn/streaming/world_runtime.hpp>
#endif
#if defined(HBN_SESSION_HAS_TIMELINE)
#include <hbn/timeline/timeline.hpp>
#endif
#if defined(HBN_SESSION_HAS_UI)
#include <hbn/ui/ui_service.hpp>
#endif
#if defined(HBN_SESSION_HAS_VFX)
#include <hbn/vfx/vfx.hpp>
#endif
#include <hbn/core/ids.hpp>
#include <hbn/physics/physics.hpp>
#if defined(HBN_SESSION_HAS_PHYSICS2D)
#include <hbn/physics2d/physics2d.hpp>
#endif
#include <hbn/render/ecs_bridge.hpp>
#include <hbn/render/render_device.hpp>
#include <hbn/render/render_submit.hpp>
#include <hbn/render/transform.hpp>
#include <hbn/scene/animator.hpp>
#include <hbn/scene/camera_pipeline.hpp>
#include <hbn/scene/planar_light_resolve.hpp>
#include <hbn/scene/render_sync.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_resolve.hpp>
#include <hbn/scene/sprite_resolve.hpp>
#include <hbn/script_csharp/script_service.hpp>
#include <hbn/script_csharp/script_system.hpp>
#include <hbn/session/script_runtime_bindings.hpp>
#include <hbn/world/world.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <span>
#include <thread>
#include <utility>
#include <vector>

namespace hbn::session {
namespace {

void setError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

bool screenshotComplete(const std::filesystem::path& path) {
    std::error_code error;
    const std::uintmax_t size = std::filesystem::file_size(path, error);
    if (error || size == 0) {
        return false;
    }
    if (path.extension() != ".png" || size < 12) {
        return true;
    }

    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return false;
    }
    stream.seekg(-12, std::ios::end);
    char tail[12] = {};
    stream.read(tail, sizeof(tail));
    if (stream.gcount() != static_cast<std::streamsize>(sizeof(tail))) {
        return false;
    }
    for (std::size_t index = 0; index + 4 <= sizeof(tail); ++index) {
        if (tail[index] == 'I' && tail[index + 1] == 'E' && tail[index + 2] == 'N' &&
            tail[index + 3] == 'D') {
            return true;
        }
    }
    return false;
}

void clearError(std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
}

std::filesystem::path resolvePath(const std::string& root, const std::string& value) {
    std::filesystem::path path(value);
    if (path.is_relative() && !root.empty()) {
        path = std::filesystem::path(root) / path;
    }
    return path;
}

bool readFile(const std::filesystem::path& path, std::vector<std::byte>& out, std::string* error) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        setError(error, "failed to open file: " + path.string());
        return false;
    }

    const std::streamoff size = file.tellg();
    if (size < 0) {
        setError(error, "failed to read file size: " + path.string());
        return false;
    }
    out.resize(static_cast<std::size_t>(size));
    file.seekg(0, std::ios::beg);
    if (!out.empty()) {
        file.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
        if (!file) {
            setError(error, "failed to read file: " + path.string());
            return false;
        }
    }
    return true;
}

bool hasRenderer() noexcept {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    return true;
#else
    return false;
#endif
}

} // namespace

struct RuntimeSystems::Impl {
    struct PendingAsset {
        hbn::asset::AssetHandle handle{};
        hbn::asset::AssetKind kind = hbn::asset::AssetKind::Raw;
        bool submitted = false;
    };

    RuntimeConfig config;
    hbn::World* world = nullptr;
    hbn::asset::AssetService* assets = nullptr;
    hbn::render::RenderDevice* device = nullptr;
    std::unique_ptr<hbn::render::RenderDevice> ownedDevice;
    std::unique_ptr<hbn::render::EcsBridge> renderBridge;
    std::unique_ptr<hbn::render::RenderSubmitSystem> renderSubmit;
    hbn::asset::RenderAssetRegistry renderAssets;
#if defined(HBN_SESSION_HAS_AUDIO)
    std::unique_ptr<hbn::audio::AudioService> audioService;
    std::unique_ptr<hbn::audio::AudioSystem> audioSystem;
#endif
#if defined(HBN_SESSION_HAS_TIMELINE)
    std::unique_ptr<hbn::timeline::TimelineService> timelineService;
    std::unique_ptr<hbn::timeline::TimelineSystem> timelineSystem;
#endif
#if defined(HBN_SESSION_HAS_UI)
    std::unique_ptr<hbn::ui::UiService> uiService;
#endif
#if defined(HBN_SESSION_HAS_VFX)
    std::unique_ptr<hbn::vfx::VfxSystem> vfxSystem;
#endif
#if defined(HBN_SESSION_HAS_NAV)
    std::unique_ptr<hbn::nav::NavMeshService> navMesh;
    std::unique_ptr<hbn::nav::NavAgentSystem> navAgents;
#endif
#if defined(HBN_SESSION_HAS_AI)
    std::unique_ptr<hbn::ai::BehaviorTreeService> behaviorTrees;
#endif
#if defined(HBN_SESSION_HAS_STREAMING)
    std::unique_ptr<hbn::streaming::WorldRuntime> worldRuntime;
#endif
    std::unique_ptr<hbn::physics::PhysicsWorld> physics;
#if defined(HBN_SESSION_HAS_PHYSICS2D)
    std::unique_ptr<hbn::physics2d::Physics2DWorld> physics2d;
#endif
    std::unique_ptr<hbn::scene::AnimatorSystem> animator;
    std::unique_ptr<hbn::scene::SceneResolveSystem> resolver;
    std::unique_ptr<hbn::scene::SpriteResolveSystem> spriteResolver;
    std::unique_ptr<hbn::scene::PlanarLightResolveSystem> planarLightResolver;
    std::unique_ptr<hbn::scene::CameraPipeline> camera;
    std::unique_ptr<hbn::scene::LightSyncSystem> lightSync;
    std::unique_ptr<hbn::script::ScriptService> scripts;
    hbn::script::ScriptService* externalScripts = nullptr;
    std::unique_ptr<hbn::script::ScriptUpdateSystem> scriptSystem;
    hbn::script::ScriptSystemHandles scriptHandles;
    std::vector<PendingAsset> pendingAssets;
    std::vector<hbn::asset::AssetGuid> materialGuids;
    std::vector<std::uint64_t> systemIds;
    std::string lastError;
    bool attached = false;
    bool sceneLoaded = false;
    bool assetsQueued = false;

    void removeSystems() {
        if (world == nullptr) {
            systemIds.clear();
            return;
        }
        for (const std::uint64_t id : systemIds) {
            if (id != 0) {
                world->scheduler().remove(id);
            }
        }
        systemIds.clear();
    }

    void shutdown() {
        if (world != nullptr && scriptSystem != nullptr) {
            hbn::script::detachScriptSystems(*world, scriptHandles);
        }
        scriptHandles = {};
        scriptSystem.reset();
        if (scripts != nullptr) {
            scripts->shutdown();
            scripts.reset();
        }
        externalScripts = nullptr;
        removeSystems();
#if defined(HBN_SESSION_HAS_VEGETATION)
        if (vegetation != nullptr && world != nullptr) {
            vegetation->shutdown(*world);
            vegetation.reset();
        }
#endif
#if defined(HBN_SESSION_HAS_STREAMING)
        if (worldRuntime != nullptr) {
            if (world != nullptr) {
                std::string streamingError;
                worldRuntime->shutdown(*world, &streamingError);
            }
            worldRuntime.reset();
        }
#endif
#if defined(HBN_SESSION_HAS_AI)
        if (behaviorTrees != nullptr) {
            behaviorTrees->shutdown();
            behaviorTrees.reset();
        }
#endif
#if defined(HBN_SESSION_HAS_NAV)
        if (navAgents != nullptr) {
            navAgents->reset();
            navAgents.reset();
        }
        navMesh.reset();
#endif
#if defined(HBN_SESSION_HAS_VFX)
        if (vfxSystem != nullptr) {
            vfxSystem->reset();
            vfxSystem.reset();
        }
#endif
#if defined(HBN_SESSION_HAS_UI)
        if (uiService != nullptr) {
            uiService->detachRenderDevice();
            uiService->shutdown();
            uiService.reset();
        }
#endif
#if defined(HBN_SESSION_HAS_AUDIO)
        if (audioSystem != nullptr) {
            audioSystem->reset();
            audioSystem.reset();
        }
        if (audioService != nullptr) {
            audioService->shutdown();
            audioService.reset();
        }
#endif
#if defined(HBN_SESSION_HAS_TIMELINE)
        timelineSystem.reset();
        if (timelineService != nullptr) {
            timelineService->reset();
            timelineService.reset();
        }
#endif
        if (animator != nullptr) {
            animator->reset();
            animator.reset();
        }
        if (planarLightResolver != nullptr) {
            planarLightResolver->reset();
            planarLightResolver.reset();
        }
        if (spriteResolver != nullptr) {
            spriteResolver->reset();
            spriteResolver.reset();
        }
        if (resolver != nullptr) {
            resolver->reset();
            resolver.reset();
        }
        if (camera != nullptr) {
            camera->reset();
            camera.reset();
        }
        if (lightSync != nullptr) {
            lightSync->reset();
            lightSync.reset();
        }
        if (physics != nullptr) {
            physics->shutdown();
            physics.reset();
        }
#if defined(HBN_SESSION_HAS_PHYSICS2D)
        if (physics2d != nullptr) {
            physics2d->shutdown();
            physics2d.reset();
        }
#endif
        renderSubmit.reset();
        if (ownedDevice != nullptr) {
            ownedDevice->setDrawSource(nullptr);
        }
        if (renderBridge != nullptr) {
            renderBridge->shutdown();
            renderBridge.reset();
        }
        if (ownedDevice != nullptr) {
            ownedDevice->shutdown();
            ownedDevice.reset();
        }
        if (assets != nullptr) {
            for (const PendingAsset& pending : pendingAssets) {
                if (pending.handle.valid()) {
                    assets->release(pending.handle);
                }
            }
        }
        device = nullptr;
        assets = nullptr;
        world = nullptr;
        pendingAssets.clear();
        materialGuids.clear();
        renderAssets.clear();
        lastError.clear();
        attached = false;
        sceneLoaded = false;
        assetsQueued = false;
    }

    void queueAssets() {
        if (assetsQueued || assets == nullptr || !hasRenderer() ||
            renderAssets.scene() == nullptr) {
            return;
        }
        assetsQueued = true;
        for (const hbn::asset::AssetInfo& info : assets->assets()) {
            hbn::asset::AssetKind kind = hbn::asset::AssetKind::Raw;
            if (info.type == "MaterialAsset") {
                kind = hbn::asset::AssetKind::Material;
            } else if (info.type == "MeshAsset") {
                kind = hbn::asset::AssetKind::Mesh;
            } else {
                continue;
            }
            const hbn::asset::AssetHandle handle = assets->load(info.address, kind);
            if (!handle.valid()) {
                lastError = "failed to queue asset: " + info.address;
                continue;
            }
            pendingAssets.push_back(PendingAsset{handle, kind, false});
        }
    }

    void updateAssets() {
        if (assets == nullptr) {
            return;
        }
        assets->update(2.0);
        if (!hasRenderer() || renderAssets.scene() == nullptr) {
            return;
        }

        std::string assetError;
        if (!renderAssets.update(&assetError)) {
            lastError = assetError;
            return;
        }

        bool materialsComplete = true;
        for (PendingAsset& pending : pendingAssets) {
            if (pending.kind != hbn::asset::AssetKind::Material || pending.submitted) {
                continue;
            }
            const hbn::asset::AssetState state = assets->state(pending.handle);
            if (state == hbn::asset::AssetState::Ready) {
                if (renderAssets.addMaterialAsync(*assets, pending.handle, 0, &assetError)) {
                    materialGuids.push_back(pending.handle.guid);
                } else {
                    lastError = assetError;
                }
                pending.submitted = true;
            } else if (state == hbn::asset::AssetState::Failed ||
                       state == hbn::asset::AssetState::Invalid) {
                lastError = "material asset failed to load";
                pending.submitted = true;
            }
            materialsComplete = materialsComplete && pending.submitted;
        }

        if (!materialsComplete || renderAssets.pendingCount() != 0) {
            return;
        }

        for (PendingAsset& pending : pendingAssets) {
            if (pending.kind != hbn::asset::AssetKind::Mesh || pending.submitted) {
                continue;
            }
            const hbn::asset::AssetState state = assets->state(pending.handle);
            if (state == hbn::asset::AssetState::Ready) {
                if (!renderAssets.addMesh(*assets, pending.handle,
                                          std::span<const hbn::asset::AssetGuid>(materialGuids),
                                          &assetError)) {
                    lastError = assetError;
                }
                pending.submitted = true;
            } else if (state == hbn::asset::AssetState::Failed ||
                       state == hbn::asset::AssetState::Invalid) {
                lastError = "mesh asset failed to load";
                pending.submitted = true;
            }
        }
    }

    void updatePhysics(hbn::World& target, float deltaSeconds) {
        if (physics == nullptr) {
            return;
        }
        std::string physicsError;
        if (!physics->step(target, deltaSeconds, &physicsError) && !physicsError.empty()) {
            lastError = physicsError;
        }
    }

    void updatePhysics2D(hbn::World& target, float deltaSeconds) {
#if defined(HBN_SESSION_HAS_PHYSICS2D)
        if (physics2d == nullptr) {
            return;
        }
        std::string physics2DError;
        if (!physics2d->step(target, deltaSeconds, &physics2DError) && !physics2DError.empty()) {
            lastError = physics2DError;
        }
#else
        (void)target;
        (void)deltaSeconds;
#endif
    }

    void updateAnimation(hbn::World& target, float deltaSeconds) {
        if (animator == nullptr) {
            return;
        }
        if (camera != nullptr) {
            const hbn::camera::CameraFrame& frame = camera->cameraService().frame();
            if (frame.hasCamera) {
                animator->setViewPosition(frame.position);
            }
        }
        std::string animationError;
        if (!animator->update(target, deltaSeconds, &animationError) && !animationError.empty()) {
            lastError = animationError;
        }
    }

    void updateTransforms(hbn::World& target) {
        std::string transformError;
        if (!hbn::render::updateLocalToWorld(target.registry(), &transformError) &&
            !transformError.empty()) {
            lastError = transformError;
        }
    }

    void updateScene(hbn::World& target, float deltaSeconds) {
        hbg::render::RenderScene* renderScene = renderAssets.scene();
        if (renderScene == nullptr) {
            return;
        }

        std::string sceneError;
        if (resolver != nullptr && !resolver->update(target, renderAssets, &sceneError) &&
            !sceneError.empty()) {
            lastError = sceneError;
        }
        if (assets != nullptr && spriteResolver != nullptr) {
            sceneError.clear();
            if (!spriteResolver->update(target, *assets, renderAssets, &sceneError) &&
                !sceneError.empty()) {
                lastError = sceneError;
            }
        }
        if (assets != nullptr && planarLightResolver != nullptr) {
            sceneError.clear();
            if (!planarLightResolver->update(target, *assets, renderAssets, &sceneError) &&
                !sceneError.empty()) {
                lastError = sceneError;
            }
        }
        if (lightSync != nullptr) {
            lightSync->setAssetRegistry(&renderAssets);
            sceneError.clear();
            if (!lightSync->update(target, *renderScene, &sceneError) && !sceneError.empty()) {
                lastError = sceneError;
            }
        }
        if (camera != nullptr) {
            sceneError.clear();
            if (!camera->update(target, *renderScene, deltaSeconds, &sceneError) &&
                !sceneError.empty()) {
                lastError = sceneError;
            }
        }
    }

    void updateTimeline(hbn::World& target, float deltaSeconds) {
#if defined(HBN_SESSION_HAS_TIMELINE)
        if (timelineSystem == nullptr) {
            return;
        }
        std::string timelineError;
        if (!timelineSystem->update(target, deltaSeconds, &timelineError) &&
            !timelineError.empty()) {
            lastError = timelineError;
        }
#if defined(HBN_SESSION_HAS_AUDIO)
        if (audioService != nullptr) {
            for (const hbn::timeline::TimelineAudioEvent& event : timelineService->audioEvents()) {
                audioService->consumeTimelineEvent(event, target);
            }
        }
#endif
#else
        (void)target;
        (void)deltaSeconds;
#endif
    }

    void updateAudio(hbn::World& target, float deltaSeconds) {
#if defined(HBN_SESSION_HAS_AUDIO)
        if (audioService == nullptr) {
            return;
        }
        if (camera != nullptr) {
            const hbn::camera::CameraFrame& frame = camera->cameraService().frame();
            if (frame.hasCamera) {
                audioService->setListener(frame.position, frame.rotation);
            }
        }
        if (audioSystem != nullptr) {
            std::string audioError;
            if (!audioSystem->update(target, deltaSeconds, &audioError) && !audioError.empty()) {
                lastError = audioError;
            }
        }
#else
        (void)target;
        (void)deltaSeconds;
#endif
    }

    void updateUi(float deltaSeconds) {
#if defined(HBN_SESSION_HAS_UI)
        if (uiService != nullptr) {
            uiService->update(deltaSeconds);
        }
#else
        (void)deltaSeconds;
#endif
    }

    void updateVfx(hbn::World& target, float deltaSeconds) {
#if defined(HBN_SESSION_HAS_VFX)
        if (vfxSystem == nullptr || renderAssets.scene() == nullptr) {
            return;
        }
        std::string vfxError;
        const bool updated =
            device != nullptr
                ? vfxSystem->update(target, renderAssets, device, deltaSeconds, &vfxError)
                : vfxSystem->update(target, renderAssets, deltaSeconds, &vfxError);
        if (!updated && !vfxError.empty()) {
            lastError = vfxError;
        }
#else
        (void)target;
        (void)deltaSeconds;
#endif
    }

#if defined(HBN_SESSION_HAS_NAV)
    void onNavigationTraversal(const hbn::nav::NavTraversalEvent& event) {
        if (world == nullptr || event.kind != hbn::nav::NavTraversalKind::Door) {
            return;
        }
        const entt::entity entity = world->lookup(event.entity);
        if (entity == entt::null) {
            return;
        }
        const auto* player = world->registry().try_get<hbn::AnimationPlayer>(entity);
        if (player == nullptr || player->clips.empty()) {
            return;
        }
        const std::size_t clipIndex = std::min<std::size_t>(
            static_cast<std::size_t>(std::max(player->clipIndex, 0)), player->clips.size() - 1);
        world->events().enqueue(hbn::scene::AnimationEvent{
            entity, player->clips[clipIndex], hbn::fnv1a64("Door"), 0.0f, player->time});
    }
#endif

    void updateNav(hbn::World& target, float deltaSeconds) {
#if defined(HBN_SESSION_HAS_NAV)
        if (navAgents != nullptr) {
            navAgents->update(target, deltaSeconds);
        }
#else
        (void)target;
        (void)deltaSeconds;
#endif
    }

    void updateAi(hbn::World& target, float deltaSeconds) {
#if defined(HBN_SESSION_HAS_AI)
        if (behaviorTrees != nullptr) {
            behaviorTrees->update(target, deltaSeconds);
        }
#else
        (void)target;
        (void)deltaSeconds;
#endif
    }

    void updateStreaming(hbn::World& target) {
#if defined(HBN_SESSION_HAS_STREAMING)
        if (worldRuntime == nullptr) {
            return;
        }
        std::string streamingError;
        if (!worldRuntime->update(target, hbn::Vec3{}, &streamingError) &&
            !streamingError.empty()) {
            lastError = streamingError;
        }
#else
        (void)target;
#endif
    }

    void updateVegetation(hbn::World& target) {
#if defined(HBN_SESSION_HAS_VEGETATION)
        if (vegetation == nullptr) {
            return;
        }
        hbn::Vec3 cameraPosition{};
        if (camera != nullptr) {
            const hbn::camera::CameraFrame& frame = camera->cameraService().frame();
            if (frame.hasCamera) {
                cameraPosition = frame.position;
            }
        }
        std::string vegetationError;
        if (!vegetation->update(target, cameraPosition, &vegetationError) &&
            !vegetationError.empty()) {
            lastError = vegetationError;
        }
#else
        (void)target;
#endif
    }
    bool createRenderDevice(void* nativeWindow, std::string* error) {
        if (device != nullptr) {
            setError(error, "render device is already attached");
            return false;
        }
        if (nativeWindow == nullptr) {
            setError(error, "render device requires a native window handle");
            return false;
        }
        if (!hasRenderer() || renderAssets.scene() == nullptr) {
            setError(error, "renderer is unavailable");
            return false;
        }

        hbn::render::RenderDeviceConfig renderConfig;
        renderConfig.nativeWindow = nativeWindow;
        renderConfig.width = static_cast<std::uint16_t>(config.width);
        renderConfig.height = static_cast<std::uint16_t>(config.height);
#if defined(HBN_PLATFORM_WINDOWS)
        renderConfig.backend = hbn::render::RenderBackend::Direct3D11;
#else
        renderConfig.backend = hbn::render::RenderBackend::Auto;
#endif
        renderConfig.vsync = false;

        auto created = std::make_unique<hbn::render::RenderDevice>();
        std::string renderError;
        if (!created->initialize(renderConfig, *renderAssets.scene(), &renderError)) {
            setError(error, renderError);
            return false;
        }
        ownedDevice = std::move(created);
        device = ownedDevice.get();
#if defined(HBN_HAS_HBG)
        hbn::render::EcsBridgeConfig bridgeConfig;
        bridgeConfig.maxEntitiesPerBatch = 64;
        bridgeConfig.allocatorBytes = 1u << 20;
        bridgeConfig.initialInstanceBytes = 16u << 10;
        bridgeConfig.maxInstanceBytes = 1u << 20;
        bridgeConfig.copyChunkBytes = 4u << 10;
        renderBridge = std::make_unique<hbn::render::EcsBridge>();
        if (!renderBridge->initializeWithResources(ownedDevice->resources(), bridgeConfig,
                                                   &renderError)) {
            renderBridge.reset();
            ownedDevice->shutdown();
            ownedDevice.reset();
            device = nullptr;
            setError(error, renderError);
            return false;
        }
        renderSubmit =
            std::make_unique<hbn::render::RenderSubmitSystem>(*ownedDevice, *renderBridge);
#endif
#if defined(HBN_SESSION_HAS_UI)
        if (uiService != nullptr && !uiService->attachRenderDevice(*ownedDevice, &renderError)) {
            uiService->shutdown();
            uiService.reset();
        }
#endif
        return true;
    }

    bool present(float time, std::string* error) {
        if (device == nullptr || renderAssets.scene() == nullptr) {
            setError(error, "render device is not attached");
            return false;
        }
        std::string renderError;
        const std::uint16_t width = static_cast<std::uint16_t>(config.width);
        const std::uint16_t height = static_cast<std::uint16_t>(config.height);
        const bool submitted =
            renderSubmit != nullptr
                ? renderSubmit->submit(*world, *renderAssets.scene(), width, height, time,
                                       &renderError)
                : device->render(*renderAssets.scene(), width, height, time, &renderError);
        if (!submitted) {
            setError(error, renderError);
            return false;
        }
        return true;
    }

    bool screenshot(std::string_view path, float time, std::string* error) {
        if (path.empty()) {
            setError(error, "screenshot path is empty");
            return false;
        }
        if (device == nullptr) {
            setError(error, "render device is not attached");
            return false;
        }

        const std::string target(path);
        std::error_code removeError;
        std::filesystem::remove(target, removeError);
        std::string screenshotError;
        if (!device->requestScreenshot(target, &screenshotError)) {
            setError(error, screenshotError);
            return false;
        }
        if (!present(time, error)) {
            return false;
        }
        for (int attempt = 0; attempt < 1000; ++attempt) {
            if (screenshotComplete(target)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        setError(error, "screenshot was not written: " + target);
        return false;
    }
};

RuntimeSystems::RuntimeSystems() : impl_(std::make_unique<Impl>()) {}

RuntimeSystems::~RuntimeSystems() {
    if (impl_) {
        impl_->shutdown();
    }
}

bool RuntimeSystems::attach(hbn::World& world, const RuntimeConfig& config,
                            hbn::asset::AssetService* assets, hbn::render::RenderDevice* device,
                            std::string* error) {
    return attachImpl(world, config, assets, device, nullptr, error);
}

bool RuntimeSystems::attachWithScripts(hbn::World& world, const RuntimeConfig& config,
                                       hbn::asset::AssetService* assets,
                                       hbn::render::RenderDevice* device,
                                       hbn::script::ScriptService& scripts, std::string* error) {
    return attachImpl(world, config, assets, device, &scripts, error);
}

bool RuntimeSystems::attachImpl(hbn::World& world, const RuntimeConfig& config,
                                hbn::asset::AssetService* assets, hbn::render::RenderDevice* device,
                                hbn::script::ScriptService* externalScripts, std::string* error) {
    clearError(error);
    if (!impl_) {
        setError(error, "runtime systems have been moved from");
        return false;
    }
    if (impl_->attached) {
        setError(error, "runtime systems are already attached");
        return false;
    }

    impl_->config = config;
    impl_->world = &world;
    impl_->assets = assets;
    impl_->device = device;
    impl_->externalScripts = externalScripts;
    impl_->lastError.clear();
    impl_->sceneLoaded = false;
    impl_->renderAssets.clear();

    if (assets != nullptr && config.enableRender) {
        const std::uint64_t assetSystem = world.scheduler().add(
            hbn::FramePhase::BeginFrame, "hbn.session.assets", {}, 0,
            [impl = impl_.get()](hbn::World&, float) { impl->updateAssets(); });
        impl_->systemIds.push_back(assetSystem);
        impl_->queueAssets();
    }

    if (config.enablePhysics) {
        impl_->physics = std::make_unique<hbn::physics::PhysicsWorld>();
        hbn::physics::PhysicsConfig physicsConfig;
        physicsConfig.workerThreads = 1;
        std::string physicsError;
        if (!impl_->physics->initialize(physicsConfig, &physicsError)) {
            impl_->shutdown();
            setError(error, physicsError);
            return false;
        }
        const std::uint64_t physicsSystem =
            world.scheduler().add(hbn::FramePhase::FixedUpdate, "hbn.session.physics", {}, 0,
                                  [impl = impl_.get()](hbn::World& target, float deltaSeconds) {
                                      impl->updatePhysics(target, deltaSeconds);
                                  });
        impl_->systemIds.push_back(physicsSystem);
    }

#if defined(HBN_SESSION_HAS_PHYSICS2D)
    if (config.enablePhysics2D) {
        impl_->physics2d = std::make_unique<hbn::physics2d::Physics2DWorld>();
        std::string physics2DError;
        if (!impl_->physics2d->initialize(hbn::physics2d::Physics2DConfig{}, &physics2DError)) {
            impl_->shutdown();
            setError(error, physics2DError);
            return false;
        }
        const std::uint64_t physics2DSystem =
            world.scheduler().add(hbn::FramePhase::FixedUpdate, "hbn.session.physics2d", {}, 10,
                                  [impl = impl_.get()](hbn::World& target, float deltaSeconds) {
                                      impl->updatePhysics2D(target, deltaSeconds);
                                  });
        impl_->systemIds.push_back(physics2DSystem);
    }
#endif

    if (config.enableAnimation) {
        impl_->animator = std::make_unique<hbn::scene::AnimatorSystem>();
        impl_->animator->setAssetService(assets);
        const std::uint64_t animationSystem =
            world.scheduler().add(hbn::FramePhase::Update, "hbn.session.animation", {}, 10,
                                  [impl = impl_.get()](hbn::World& target, float deltaSeconds) {
                                      impl->updateAnimation(target, deltaSeconds);
                                  });
        impl_->systemIds.push_back(animationSystem);
    }

#if defined(HBN_SESSION_HAS_TIMELINE)
    if (config.enableTimeline && hbn::timeline::timelineRuntimeAvailable()) {
        impl_->timelineService = std::make_unique<hbn::timeline::TimelineService>();
        impl_->timelineSystem =
            std::make_unique<hbn::timeline::TimelineSystem>(*impl_->timelineService);
        const std::uint64_t timelineSystem =
            world.scheduler().add(hbn::FramePhase::Update, "hbn.session.timeline", {}, -100,
                                  [impl = impl_.get()](hbn::World& target, float deltaSeconds) {
                                      impl->updateTimeline(target, deltaSeconds);
                                  });
        impl_->systemIds.push_back(timelineSystem);
    }
#endif

#if defined(HBN_SESSION_HAS_AUDIO)
    if (config.enableAudio) {
        impl_->audioService = std::make_unique<hbn::audio::AudioService>();
        hbn::audio::AudioDeviceConfig audioConfig;
        audioConfig.openDevice = !config.headless && config.realtime;
        std::string audioError;
        if (impl_->audioService->initialize(audioConfig, &audioError)) {
            impl_->audioSystem = std::make_unique<hbn::audio::AudioSystem>(*impl_->audioService);
            impl_->audioSystem->setAssetService(assets);
            const std::uint64_t audioSystem =
                world.scheduler().add(hbn::FramePhase::Update, "hbn.session.audio", {}, 50,
                                      [impl = impl_.get()](hbn::World& target, float deltaSeconds) {
                                          impl->updateAudio(target, deltaSeconds);
                                      });
            impl_->systemIds.push_back(audioSystem);
        } else {
            impl_->audioService->shutdown();
            impl_->audioService.reset();
        }
    }
#endif

#if defined(HBN_SESSION_HAS_UI)
    if (config.enableUi) {
        impl_->uiService = std::make_unique<hbn::ui::UiService>();
        hbn::ui::UiConfig uiConfig;
        uiConfig.root = config.projectRoot.empty() ? config.assetsRoot : config.projectRoot;
        uiConfig.width = static_cast<std::uint16_t>(config.width);
        uiConfig.height = static_cast<std::uint16_t>(config.height);
        std::string uiError;
        if (impl_->uiService->initialize(uiConfig, &uiError)) {
            const std::uint64_t uiSystem =
                world.scheduler().add(hbn::FramePhase::LateUpdate, "hbn.session.ui", {}, 0,
                                      [impl = impl_.get()](hbn::World&, float deltaSeconds) {
                                          impl->updateUi(deltaSeconds);
                                      });
            impl_->systemIds.push_back(uiSystem);
        } else {
            impl_->uiService->shutdown();
            impl_->uiService.reset();
        }
    }
#endif

#if defined(HBN_SESSION_HAS_VFX)
    if (config.enableVfx) {
        impl_->vfxSystem = std::make_unique<hbn::vfx::VfxSystem>();
        if (!config.assetsRoot.empty()) {
            impl_->vfxSystem->setAssetRoot(config.assetsRoot);
        }
        const std::uint64_t vfxSystem =
            world.scheduler().add(hbn::FramePhase::PostTransform, "hbn.session.vfx", {}, 100,
                                  [impl = impl_.get()](hbn::World& target, float deltaSeconds) {
                                      impl->updateVfx(target, deltaSeconds);
                                  });
        impl_->systemIds.push_back(vfxSystem);
    }
#endif

#if defined(HBN_SESSION_HAS_NAV)
    if (config.enableNav) {
        impl_->navMesh = std::make_unique<hbn::nav::NavMeshService>();
        impl_->navAgents = std::make_unique<hbn::nav::NavAgentSystem>(*impl_->navMesh);
        impl_->navAgents->setTraversalCallback(
            [impl = impl_.get()](const hbn::PersistentId id, const hbn::nav::NavTraversalKind kind,
                                 const hbn::Vec3 from, const hbn::Vec3 to) {
                impl->onNavigationTraversal(hbn::nav::NavTraversalEvent{id, kind, from, to});
            });
        const std::uint64_t navSystem =
            world.scheduler().add(hbn::FramePhase::Update, "hbn.session.nav", {}, 40,
                                  [impl = impl_.get()](hbn::World& target, float deltaSeconds) {
                                      impl->updateNav(target, deltaSeconds);
                                  });
        impl_->systemIds.push_back(navSystem);
    }
#endif

#if defined(HBN_SESSION_HAS_AI)
    if (config.enableAi) {
        impl_->behaviorTrees = std::make_unique<hbn::ai::BehaviorTreeService>();
        std::string aiError;
        if (impl_->behaviorTrees->initialize(world, assets, &aiError)) {
            const std::uint64_t aiSystem =
                world.scheduler().add(hbn::FramePhase::FixedUpdate, "hbn.session.ai", {}, -50,
                                      [impl = impl_.get()](hbn::World& target, float deltaSeconds) {
                                          impl->updateAi(target, deltaSeconds);
                                      });
            impl_->systemIds.push_back(aiSystem);
        } else {
            impl_->behaviorTrees->shutdown();
            impl_->behaviorTrees.reset();
        }
    }
#endif

#if defined(HBN_SESSION_HAS_STREAMING)
    if (config.enableStreaming && !config.worldManifest.empty()) {
        impl_->worldRuntime = std::make_unique<hbn::streaming::WorldRuntime>();
        const std::string root =
            config.projectRoot.empty() ? config.assetsRoot : config.projectRoot;
        std::string streamingError;
        if (impl_->worldRuntime->initialize(resolvePath(root, config.worldManifest), assets,
                                            &streamingError)) {
            const std::uint64_t streamingSystem = world.scheduler().add(
                hbn::FramePhase::Update, "hbn.session.streaming", {}, -50,
                [impl = impl_.get()](hbn::World& target, float) { impl->updateStreaming(target); });
            impl_->systemIds.push_back(streamingSystem);
        } else {
            impl_->worldRuntime.reset();
        }
    }
#endif

#if defined(HBN_SESSION_HAS_VEGETATION)
    if (config.enableVegetation && impl_->worldRuntime != nullptr && assets != nullptr) {
        impl_->vegetation = std::make_unique<hbn::vegetation::VegetationRuntime>();
        hbn::vegetation::VegetationRuntimeConfig vegetationConfig;
        vegetationConfig.densityWidth = 1024;
        vegetationConfig.densityHeight = 1024;
        vegetationConfig.render.maxVisibleInstances = 100'000;
        std::string vegetationError;
        if (impl_->vegetation->initialize(
                world, *assets, impl_->renderAssets, impl_->worldRuntime->service(),
                [](float, float) { return 0.0f; }, vegetationConfig, &vegetationError)) {
            const std::uint64_t vegetationSystem =
                world.scheduler().add(hbn::FramePhase::PostTransform, "hbn.session.vegetation", {},
                                      20, [impl = impl_.get()](hbn::World& target, float) {
                                          impl->updateVegetation(target);
                                      });
            impl_->systemIds.push_back(vegetationSystem);
        } else {
            impl_->vegetation.reset();
            impl_->lastError = vegetationError;
        }
    }
#endif
    const std::uint64_t transformSystem = world.scheduler().add(
        hbn::FramePhase::PreTransform, "hbn.session.transforms", {}, 0,
        [impl = impl_.get()](hbn::World& target, float) { impl->updateTransforms(target); });
    impl_->systemIds.push_back(transformSystem);

    if (hasRenderer() && config.enableRender) {
        impl_->resolver = std::make_unique<hbn::scene::SceneResolveSystem>();
        impl_->spriteResolver = std::make_unique<hbn::scene::SpriteResolveSystem>();
        impl_->planarLightResolver = std::make_unique<hbn::scene::PlanarLightResolveSystem>();
        impl_->camera = std::make_unique<hbn::scene::CameraPipeline>();
        impl_->lightSync = std::make_unique<hbn::scene::LightSyncSystem>();
        const std::uint64_t sceneSystem =
            world.scheduler().add(hbn::FramePhase::PostTransform, "hbn.session.scene", {}, 0,
                                  [impl = impl_.get()](hbn::World& target, float deltaSeconds) {
                                      impl->updateScene(target, deltaSeconds);
                                  });
        impl_->systemIds.push_back(sceneSystem);
    }

    if (config.enableScripts && externalScripts != nullptr) {
        impl_->scriptSystem = std::make_unique<hbn::script::ScriptUpdateSystem>(*externalScripts);
        impl_->scriptHandles = hbn::script::attachScriptSystems(world, *impl_->scriptSystem);
    } else if (config.enableScripts && !config.scriptAssembly.empty()) {
        impl_->scripts = std::make_unique<hbn::script::ScriptService>();
        const std::string scriptRoot =
            config.projectRoot.empty() ? config.assetsRoot : config.projectRoot;
        hbn::script::ScriptServiceConfig scriptConfig;
        scriptConfig.runtimeConfigPath =
            resolvePath(scriptRoot, config.scriptRuntimeConfig).string();
        scriptConfig.bootstrapAssemblyPath =
            resolvePath(scriptRoot, config.scriptBootstrap).string();

        std::vector<std::byte> assembly;
        std::string scriptError;
        if (!readFile(resolvePath(scriptRoot, config.scriptAssembly), assembly, &scriptError) ||
            assembly.empty()) {
            impl_->shutdown();
            setError(error, scriptError.empty() ? "script assembly is empty" : scriptError);
            return false;
        }
        if (!impl_->scripts->initialize(scriptConfig, &scriptError)) {
            impl_->scripts->shutdown();
            impl_->scripts.reset();
            impl_->shutdown();
            setError(error, scriptError);
            return false;
        }
        if (!impl_->scripts->loadProject(assembly, &scriptError)) {
            impl_->scripts->shutdown();
            impl_->scripts.reset();
            impl_->shutdown();
            setError(error, scriptError);
            return false;
        }
        hbn::session::ScriptRuntimeServices scriptServices;
        scriptServices.world = &world;
        scriptServices.assets = impl_->assets;
#if defined(HBN_SESSION_HAS_AUDIO)
        scriptServices.audio = impl_->audioService.get();
#endif
#if defined(HBN_SESSION_HAS_NAV)
        scriptServices.navMesh = impl_->navMesh.get();
        scriptServices.navAgents = impl_->navAgents.get();
#endif
#if defined(HBN_SESSION_HAS_AI)
        scriptServices.behaviorTrees = impl_->behaviorTrees.get();
#endif
#if defined(HBN_SESSION_HAS_UI)
        scriptServices.ui = impl_->uiService.get();
#endif
        scriptServices.loadScene = [this](const std::string_view path, std::string* sceneError) {
            if (impl_ == nullptr || impl_->world == nullptr) {
                if (sceneError != nullptr) {
                    *sceneError = "runtime systems are not attached";
                }
                return false;
            }
            return loadScene(*impl_->world, path, sceneError);
        };
        hbn::session::makeScriptRuntimeBindings(scriptServices).apply(*impl_->scripts);
        impl_->scriptSystem = std::make_unique<hbn::script::ScriptUpdateSystem>(*impl_->scripts);
        impl_->scriptHandles = hbn::script::attachScriptSystems(world, *impl_->scriptSystem);
    }

    impl_->attached = true;
    return true;
}

void RuntimeSystems::detach(hbn::World&) {
    if (!impl_ || !impl_->attached) {
        return;
    }
    impl_->shutdown();
}

hbn::physics::PhysicsWorld* RuntimeSystems::physics() noexcept {
    return impl_ ? impl_->physics.get() : nullptr;
}

const hbn::physics::PhysicsWorld* RuntimeSystems::physics() const noexcept {
    return impl_ ? impl_->physics.get() : nullptr;
}

hbn::physics2d::Physics2DWorld* RuntimeSystems::physics2D() noexcept {
#if defined(HBN_SESSION_HAS_PHYSICS2D)
    return impl_ ? impl_->physics2d.get() : nullptr;
#else
    return nullptr;
#endif
}

const hbn::physics2d::Physics2DWorld* RuntimeSystems::physics2D() const noexcept {
#if defined(HBN_SESSION_HAS_PHYSICS2D)
    return impl_ ? impl_->physics2d.get() : nullptr;
#else
    return nullptr;
#endif
}

hbn::script::ScriptService* RuntimeSystems::scriptService() noexcept {
    if (!impl_) {
        return nullptr;
    }
    return impl_->scripts != nullptr ? impl_->scripts.get() : impl_->externalScripts;
}

const hbn::script::ScriptService* RuntimeSystems::scriptService() const noexcept {
    if (!impl_) {
        return nullptr;
    }
    return impl_->scripts != nullptr ? impl_->scripts.get() : impl_->externalScripts;
}

hbn::script::ScriptUpdateSystem* RuntimeSystems::scriptSystem() noexcept {
    return impl_ ? impl_->scriptSystem.get() : nullptr;
}

const hbn::script::ScriptUpdateSystem* RuntimeSystems::scriptSystem() const noexcept {
    return impl_ ? impl_->scriptSystem.get() : nullptr;
}

std::string RuntimeSystems::lastError() const {
    if (!impl_) {
        return {};
    }
    if (impl_->scriptSystem != nullptr && !impl_->scriptSystem->lastError().empty()) {
        return impl_->scriptSystem->lastError();
    }
    if (impl_->scripts != nullptr && !impl_->scripts->lastError().empty()) {
        return impl_->scripts->lastError();
    }
    return impl_->lastError;
}

bool RuntimeSystems::loadScene(hbn::World& world, std::string_view path, std::string* error) {
    clearError(error);
    if (!impl_ || !impl_->attached) {
        setError(error, "runtime systems are not attached");
        return false;
    }
    if (impl_->world != &world) {
        setError(error, "runtime systems are attached to a different world");
        return false;
    }
    if (impl_->sceneLoaded) {
        setError(error, "runtime systems already loaded a scene");
        return false;
    }

    std::string scenePath(path);
    if (scenePath.empty()) {
        scenePath = impl_->config.scene;
    }
    if (scenePath.empty()) {
        setError(error, "scene path is empty");
        return false;
    }

    const std::string sceneRoot =
        impl_->config.projectRoot.empty() ? impl_->config.assetsRoot : impl_->config.projectRoot;
    const std::filesystem::path resolved = resolvePath(sceneRoot, scenePath);
    std::vector<std::byte> bytes;
    std::string fileError;
    if (!readFile(resolved, bytes, &fileError)) {
        setError(error, fileError);
        return false;
    }

    hbn::scene::SceneData scene;
    std::string sceneError;
    if (!hbn::scene::SceneLoader::decode(bytes, scene, &sceneError)) {
        setError(error, sceneError);
        return false;
    }

    hbn::scene::SceneLoader loader;
    if (!loader.instantiate(scene, world, &sceneError)) {
        setError(error, sceneError);
        return false;
    }
    if (world.registry().view<hbn::Camera>().empty()) {
        world.commands().create({}, [&world](const entt::entity entity) {
            hbn::Camera camera;
            camera.aspect = 16.0F / 9.0F;
            camera.clearColor = hbn::Vec4{0.02F, 0.02F, 0.08F, 1.0F};
            world.registry().emplace<hbn::Camera>(entity, camera);
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{0.0F, 0.0F, 3.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    }
    world.endFrame(0.0F);
    impl_->sceneLoaded = true;
    return true;
}

RuntimeStats RuntimeSystems::stats(const hbn::World& world) const {
    RuntimeStats result;
    if (!impl_) {
        return result;
    }

    result.entities = world.registry().view<const hbn::PersistentId>().size();
    if (impl_->physics != nullptr) {
        result.physicsBodies = impl_->physics->stats().bodies;
    }
#if defined(HBN_SESSION_HAS_PHYSICS2D)
    if (impl_->physics2d != nullptr) {
        result.physics2DBodies = impl_->physics2d->stats().bodies;
    }
#endif
    if (impl_->scriptSystem != nullptr) {
        result.scriptsActive = impl_->scriptSystem->activeCount();
        if (!impl_->scriptSystem->lastError().empty()) {
            result.lastError = impl_->scriptSystem->lastError();
        }
    }
    if (impl_->scripts != nullptr) {
        result.scriptsFailed = impl_->scripts->stats().exceptionCount;
    } else if (impl_->externalScripts != nullptr) {
        result.scriptsFailed = impl_->externalScripts->stats().exceptionCount;
    }
    const hbn::script::ScriptService* scriptService =
        impl_->scripts != nullptr ? impl_->scripts.get() : impl_->externalScripts;
    if (result.lastError.empty() && scriptService != nullptr) {
        result.lastError = scriptService->lastError();
    }
    if (impl_->resolver != nullptr) {
        result.renderObjects = impl_->resolver->stats().resolved;
    }
    if (impl_->spriteResolver != nullptr) {
        result.spritesResolved = impl_->spriteResolver->stats().resolved;
    }
    if (impl_->planarLightResolver != nullptr) {
        const hbn::scene::PlanarLightStats& planar = impl_->planarLightResolver->stats();
        result.planarLights = planar.resolvedLights;
        result.planarShadowCasters = planar.resolvedShadowCasters;
    }
#if defined(HBN_SESSION_HAS_AUDIO)
    if (impl_->audioService != nullptr) {
        const hbn::audio::AudioStats audio = impl_->audioService->stats();
        result.features.audio = true;
        result.audioVoices = audio.voices;
        result.audioPlaying = audio.playing;
    }
#endif
#if defined(HBN_SESSION_HAS_TIMELINE)
    if (impl_->timelineService != nullptr) {
        result.features.timeline = true;
        result.timelinePlayers = impl_->timelineService->stats().players;
    }
#endif
#if defined(HBN_SESSION_HAS_UI)
    result.features.ui = impl_->uiService != nullptr;
#endif
#if defined(HBN_SESSION_HAS_VFX)
    if (impl_->vfxSystem != nullptr) {
        result.features.vfx = true;
        result.vfxParticles = impl_->vfxSystem->activeParticles();
    }
#endif
#if defined(HBN_SESSION_HAS_NAV)
    if (impl_->navMesh != nullptr) {
        result.features.nav = true;
        result.navAgents = world.registry().view<const hbn::NavAgent>().size();
    }
#endif
#if defined(HBN_SESSION_HAS_AI)
    if (impl_->behaviorTrees != nullptr) {
        result.features.ai = true;
        result.behaviorTrees = impl_->behaviorTrees->stats().instances;
    }
#endif
#if defined(HBN_SESSION_HAS_STREAMING)
    if (impl_->worldRuntime != nullptr) {
        result.features.streaming = true;
        result.streamingCells = impl_->worldRuntime->service().stats().activeCells;
    }
#endif
#if defined(HBN_SESSION_HAS_VEGETATION)
    if (impl_->vegetation != nullptr) {
        result.features.vegetation = true;
    }
#endif
    if (result.lastError.empty()) {
        result.lastError = impl_->lastError;
    }
    return result;
}

bool RuntimeSystems::createRenderDevice(void* nativeWindow, std::string* error) {
    clearError(error);
    if (!impl_ || !impl_->attached) {
        setError(error, "runtime systems are not attached");
        return false;
    }
    return impl_->createRenderDevice(nativeWindow, error);
}

bool RuntimeSystems::present(float time, std::string* error) {
    clearError(error);
    if (!impl_ || !impl_->attached) {
        setError(error, "runtime systems are not attached");
        return false;
    }
    return impl_->present(time, error);
}

bool RuntimeSystems::screenshot(std::string_view path, float time, std::string* error) {
    clearError(error);
    if (!impl_ || !impl_->attached) {
        setError(error, "runtime systems are not attached");
        return false;
    }
    return impl_->screenshot(path, time, error);
}

struct RuntimeSession::Impl {
    hbn::World world;
    RuntimeSystems systems;
    RuntimeConfig config;
    RuntimeStats stats;
    std::unique_ptr<hbn::asset::AssetService> assets;
    std::unique_ptr<hbn::app::FrameLoop> loop;
    std::string renderError;
    double time = 0.0;
    bool initialized = false;
};

RuntimeSession::RuntimeSession() : impl_(std::make_unique<Impl>()) {}

RuntimeSession::~RuntimeSession() { shutdown(); }

bool RuntimeSession::initialize(const RuntimeConfig& config, std::string* error) {
    clearError(error);
    if (!impl_) {
        setError(error, "runtime session has been moved from");
        return false;
    }
    if (impl_->initialized) {
        setError(error, "runtime session is already initialized");
        return false;
    }

    impl_->config = config;
    impl_->stats = {};
    impl_->renderError.clear();
    impl_->time = 0.0;

    if (!config.assetsRoot.empty()) {
        hbn::asset::AssetConfig assetConfig;
        assetConfig.root = config.assetsRoot;
        assetConfig.packageName = config.package;
        assetConfig.workerThreads = 1;
        assetConfig.frameBudgetMs = 2.0;
        impl_->assets = std::make_unique<hbn::asset::AssetService>();
        std::string assetError;
        if (!impl_->assets->initialize(assetConfig, &assetError)) {
            impl_->assets->shutdown();
            impl_->assets.reset();
            setError(error, assetError);
            return false;
        }
    }

    if (!config.headless) {
        impl_->loop = std::make_unique<hbn::app::FrameLoop>(impl_->world);
        hbn::app::FrameLoopConfig loopConfig;
        loopConfig.headless = false;
        loopConfig.realtime = config.realtime;
        loopConfig.requireInput = false;
        loopConfig.maxFrames = 0;
        loopConfig.fixedDeltaTime = config.fixedDelta;
        loopConfig.window.width = config.width;
        loopConfig.window.height = config.height;
        loopConfig.window.title = "hobi_new";
        std::string loopError;
        if (!impl_->loop->initialize(loopConfig, &loopError)) {
            impl_->loop.reset();
            if (impl_->assets != nullptr) {
                impl_->assets->shutdown();
                impl_->assets.reset();
            }
            setError(error, loopError);
            return false;
        }
    }

    std::string attachError;
    if (!impl_->systems.attach(impl_->world, config, impl_->assets.get(), nullptr, &attachError)) {
        if (impl_->loop != nullptr) {
            impl_->loop->shutdown();
            impl_->loop.reset();
        }
        if (impl_->assets != nullptr) {
            impl_->assets->shutdown();
            impl_->assets.reset();
        }
        setError(error, attachError);
        return false;
    }

    if (impl_->loop != nullptr) {
        std::string renderError;
        if (!impl_->systems.createRenderDevice(impl_->loop->nativeWindowHandle(), &renderError)) {
            impl_->systems.detach(impl_->world);
            impl_->loop->shutdown();
            impl_->loop.reset();
            if (impl_->assets != nullptr) {
                impl_->assets->shutdown();
                impl_->assets.reset();
            }
            setError(error, renderError);
            return false;
        }
        impl_->loop->setPresentCallback([impl = impl_.get()]() {
            std::string error;
            if (!impl->systems.present(static_cast<float>(impl->loop->time().time()), &error)) {
                impl->renderError = std::move(error);
            }
        });
    }

    impl_->initialized = true;
    return true;
}

bool RuntimeSession::loadScene(std::string_view path, std::string* error) {
    clearError(error);
    if (!impl_ || !impl_->initialized) {
        setError(error, "runtime session is not initialized");
        return false;
    }
    return impl_->systems.loadScene(impl_->world, path, error);
}

bool RuntimeSession::step(float dt, std::string* error) {
    clearError(error);
    if (!impl_ || !impl_->initialized) {
        setError(error, "runtime session is not initialized");
        return false;
    }

    const auto start = std::chrono::steady_clock::now();
    if (impl_->loop != nullptr) {
        impl_->renderError.clear();
        if (!impl_->loop->step(dt)) {
            setError(error, "frame loop stopped");
            return false;
        }
        if (!impl_->renderError.empty()) {
            setError(error, impl_->renderError);
            return false;
        }
    } else {
        impl_->world.runFrame(dt);
    }

    impl_->time += dt;
    ++impl_->stats.frame;
    impl_->stats.frameMs =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return true;
}

bool RuntimeSession::runFrames(std::uint64_t count, std::string* error) {
    clearError(error);
    if (!impl_ || !impl_->initialized) {
        setError(error, "runtime session is not initialized");
        return false;
    }

    const float dt = static_cast<float>(impl_->config.fixedDelta);
    for (std::uint64_t frame = 0; frame < count; ++frame) {
        if (!step(dt, error)) {
            return false;
        }
    }
    return true;
}

bool RuntimeSession::screenshot(std::string_view path, std::string* error) {
    clearError(error);
    if (!impl_ || !impl_->initialized) {
        setError(error, "runtime session is not initialized");
        return false;
    }
    return impl_->systems.screenshot(path, static_cast<float>(impl_->time), error);
}

hbn::World& RuntimeSession::world() { return impl_->world; }

const hbn::World& RuntimeSession::world() const { return impl_->world; }

RuntimeStats RuntimeSession::stats() const {
    if (!impl_) {
        return {};
    }
    RuntimeStats result = impl_->systems.stats(impl_->world);
    result.frame = impl_->stats.frame;
    result.frameMs = impl_->stats.frameMs;
    if (!impl_->renderError.empty()) {
        result.lastError = impl_->renderError;
    }
    return result;
}

void RuntimeSession::shutdown() {
    if (!impl_) {
        return;
    }
    if (impl_->loop != nullptr) {
        impl_->loop->setPresentCallback({});
    }
    if (impl_->initialized) {
        impl_->systems.detach(impl_->world);
    }
    if (impl_->loop != nullptr) {
        impl_->loop->shutdown();
        impl_->loop.reset();
    }
    if (impl_->assets != nullptr) {
        impl_->assets->shutdown();
        impl_->assets.reset();
    }
    impl_->stats = {};
    impl_->config = {};
    impl_->renderError.clear();
    impl_->time = 0.0;
    impl_->initialized = false;
}

} // namespace hbn::session
