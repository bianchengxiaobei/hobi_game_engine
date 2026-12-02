#include <hbn/session/runtime.hpp>

#include <hbn/app/frame_loop.hpp>
#include <hbn/asset/asset.hpp>
#include <hbn/asset/render_assets.hpp>
#include <hbn/core/ids.hpp>
#include <hbn/physics/physics.hpp>
#include <hbn/render/render_device.hpp>
#include <hbn/render/transform.hpp>
#include <hbn/scene/animator.hpp>
#include <hbn/scene/camera_pipeline.hpp>
#include <hbn/scene/render_sync.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_resolve.hpp>
#include <hbn/script_csharp/script_service.hpp>
#include <hbn/script_csharp/script_system.hpp>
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
    hbn::asset::RenderAssetRegistry renderAssets;
    std::unique_ptr<hbn::physics::PhysicsWorld> physics;
    std::unique_ptr<hbn::scene::AnimatorSystem> animator;
    std::unique_ptr<hbn::scene::SceneResolveSystem> resolver;
    std::unique_ptr<hbn::scene::CameraPipeline> camera;
    std::unique_ptr<hbn::scene::LightSyncSystem> lightSync;
    std::unique_ptr<hbn::script::ScriptService> scripts;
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
        removeSystems();
        if (animator != nullptr) {
            animator->reset();
            animator.reset();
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

    void updateAnimation(hbn::World& target, float deltaSeconds) {
        if (animator == nullptr) {
            return;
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
        renderConfig.backend = hbn::render::RenderBackend::Auto;
        renderConfig.vsync = false;

        auto created = std::make_unique<hbn::render::RenderDevice>();
        std::string renderError;
        if (!created->initialize(renderConfig, *renderAssets.scene(), &renderError)) {
            setError(error, renderError);
            return false;
        }
        ownedDevice = std::move(created);
        device = ownedDevice.get();
        return true;
    }

    bool present(float time, std::string* error) {
        if (device == nullptr || renderAssets.scene() == nullptr) {
            setError(error, "render device is not attached");
            return false;
        }
        std::string renderError;
        if (!device->render(*renderAssets.scene(), static_cast<std::uint16_t>(config.width),
                            static_cast<std::uint16_t>(config.height), time, &renderError)) {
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
        for (int attempt = 0; attempt < 300; ++attempt) {
            if (std::filesystem::is_regular_file(target)) {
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
    impl_->lastError.clear();
    impl_->sceneLoaded = false;
    impl_->renderAssets.clear();

    if (assets != nullptr) {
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

    const std::uint64_t transformSystem = world.scheduler().add(
        hbn::FramePhase::PreTransform, "hbn.session.transforms", {}, 0,
        [impl = impl_.get()](hbn::World& target, float) { impl->updateTransforms(target); });
    impl_->systemIds.push_back(transformSystem);

    if (hasRenderer()) {
        impl_->resolver = std::make_unique<hbn::scene::SceneResolveSystem>();
        impl_->camera = std::make_unique<hbn::scene::CameraPipeline>();
        impl_->lightSync = std::make_unique<hbn::scene::LightSyncSystem>();
        const std::uint64_t sceneSystem =
            world.scheduler().add(hbn::FramePhase::PostTransform, "hbn.session.scene", {}, 0,
                                  [impl = impl_.get()](hbn::World& target, float deltaSeconds) {
                                      impl->updateScene(target, deltaSeconds);
                                  });
        impl_->systemIds.push_back(sceneSystem);
    }

    if (config.enableScripts && !config.scriptAssembly.empty()) {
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
    if (impl_->scriptSystem != nullptr) {
        result.scriptsActive = impl_->scriptSystem->activeCount();
        if (!impl_->scriptSystem->lastError().empty()) {
            result.lastError = impl_->scriptSystem->lastError();
        }
    }
    if (impl_->scripts != nullptr) {
        result.scriptsFailed = impl_->scripts->stats().exceptionCount;
    }
    if (impl_->resolver != nullptr) {
        result.renderObjects = impl_->resolver->stats().resolved;
    }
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
