#include <hbn/editor/editor_pie.hpp>

#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_EDITOR_HAS_SESSION)
#include <hbn/script_csharp/script_system.hpp>
#include <hbn/session/runtime.hpp>
#endif

#include <utility>

namespace hbn::editor {
namespace {

void setError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

} // namespace

struct EditorPieSession::Impl {
    std::unique_ptr<hbn::World> playWorld;
#if defined(HBN_EDITOR_HAS_SESSION)
    std::unique_ptr<hbn::session::RuntimeSystems> runtime;
#endif
};

EditorPieSession::EditorPieSession() : impl_(std::make_unique<Impl>()) {}

EditorPieSession::~EditorPieSession() { stop(); }

bool EditorPieSession::start(const hbn::World& editWorld, std::string* error) {
    return start(editWorld, EditorPieConfig{}, error);
}

bool EditorPieSession::start(const hbn::World& editWorld, const EditorPieConfig& config,
                             std::string* error) {
    stop();
    if (error != nullptr) {
        error->clear();
    }

    hbn::scene::SceneData scene;
    std::string message;
    if (!hbn::scene::SceneWriter::write(editWorld, {}, scene, &message)) {
        setError(error, std::move(message));
        return false;
    }

    auto world = std::make_unique<hbn::World>();
    hbn::scene::SceneLoader loader;
    if (!loader.instantiate(scene, *world, &message)) {
        setError(error, std::move(message));
        return false;
    }

#if defined(HBN_EDITOR_HAS_SESSION)
    auto runtime = std::make_unique<hbn::session::RuntimeSystems>();
    hbn::session::RuntimeConfig runtimeConfig;
    runtimeConfig.projectRoot = config.projectRoot;
    runtimeConfig.assetsRoot = config.assetsRoot;
    runtimeConfig.headless = config.headless;
    runtimeConfig.realtime = config.realtime;
    runtimeConfig.enablePhysics = config.enablePhysics;
    runtimeConfig.enablePhysics2D = config.enablePhysics2D;
    runtimeConfig.enableAnimation = config.enableAnimation;
    runtimeConfig.enableAudio = config.enableAudio;
    runtimeConfig.enableTimeline = config.enableTimeline;
    runtimeConfig.enableUi = config.enableUi;
    runtimeConfig.enableScripts = config.scripts != nullptr;
    runtimeConfig.enableVfx = false;
    runtimeConfig.enableNav = false;
    runtimeConfig.enableAi = false;
    runtimeConfig.enableStreaming = false;
    runtimeConfig.enablePlugins = false;
    runtimeConfig.enableRender = false;
    runtimeConfig.width = config.width;
    runtimeConfig.height = config.height;

    const bool attached =
        config.scripts != nullptr
            ? runtime->attachWithScripts(*world, runtimeConfig, config.assets, nullptr,
                                         *config.scripts, &message)
            : runtime->attach(*world, runtimeConfig, config.assets, nullptr, &message);
    if (!attached) {
        setError(error, std::move(message));
        return false;
    }
    impl_->runtime = std::move(runtime);
#else
    (void)config;
#endif

    impl_->playWorld = std::move(world);
    return true;
}

bool EditorPieSession::initializeScripts(std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (!active()) {
        setError(error, "PIE is not active");
        return false;
    }
#if defined(HBN_EDITOR_HAS_SESSION)
    if (impl_->runtime != nullptr) {
        hbn::script::ScriptUpdateSystem* scripts = impl_->runtime->scriptSystem();
        if (scripts == nullptr) {
            return true;
        }
        return scripts->update(*impl_->playWorld, 0.0F, 0, false, error);
    }
#endif
    return true;
}

bool EditorPieSession::step(float deltaSeconds, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (!active()) {
        setError(error, "PIE is not active");
        return false;
    }
    impl_->playWorld->runFrame(deltaSeconds);
    return true;
}

void EditorPieSession::stop() {
#if defined(HBN_EDITOR_HAS_SESSION)
    if (impl_ != nullptr && impl_->runtime != nullptr) {
        if (impl_->playWorld != nullptr) {
            impl_->runtime->detach(*impl_->playWorld);
        }
        impl_->runtime.reset();
    }
#endif
    if (impl_ != nullptr) {
        impl_->playWorld.reset();
    }
}

bool EditorPieSession::active() const noexcept { return impl_->playWorld != nullptr; }

hbn::World* EditorPieSession::playWorld() noexcept { return impl_->playWorld.get(); }

const hbn::World* EditorPieSession::playWorld() const noexcept { return impl_->playWorld.get(); }

bool EditorPieSession::sessionBacked() const noexcept {
#if defined(HBN_EDITOR_HAS_SESSION)
    return impl_->runtime != nullptr;
#else
    return false;
#endif
}

std::size_t EditorPieSession::activeScriptCount() const noexcept {
#if defined(HBN_EDITOR_HAS_SESSION)
    if (impl_->runtime != nullptr && impl_->runtime->scriptSystem() != nullptr) {
        return impl_->runtime->scriptSystem()->activeCount();
    }
#endif
    return 0;
}

std::size_t EditorPieSession::physicsBodies() const noexcept {
#if defined(HBN_EDITOR_HAS_SESSION)
    if (impl_->runtime != nullptr && impl_->playWorld != nullptr) {
        return impl_->runtime->stats(*impl_->playWorld).physicsBodies;
    }
#endif
    return 0;
}

std::string EditorPieSession::lastError() const {
#if defined(HBN_EDITOR_HAS_SESSION)
    if (impl_->runtime != nullptr) {
        return impl_->runtime->lastError();
    }
#endif
    return {};
}

hbn::physics::PhysicsWorld* EditorPieSession::physics() noexcept {
#if defined(HBN_EDITOR_HAS_SESSION)
    return impl_->runtime != nullptr ? impl_->runtime->physics() : nullptr;
#else
    return nullptr;
#endif
}

const hbn::physics::PhysicsWorld* EditorPieSession::physics() const noexcept {
#if defined(HBN_EDITOR_HAS_SESSION)
    return impl_->runtime != nullptr ? impl_->runtime->physics() : nullptr;
#else
    return nullptr;
#endif
}

hbn::physics2d::Physics2DWorld* EditorPieSession::physics2D() noexcept {
#if defined(HBN_EDITOR_HAS_SESSION)
    return impl_->runtime != nullptr ? impl_->runtime->physics2D() : nullptr;
#else
    return nullptr;
#endif
}

const hbn::physics2d::Physics2DWorld* EditorPieSession::physics2D() const noexcept {
#if defined(HBN_EDITOR_HAS_SESSION)
    return impl_->runtime != nullptr ? impl_->runtime->physics2D() : nullptr;
#else
    return nullptr;
#endif
}

hbn::script::ScriptUpdateSystem* EditorPieSession::scriptSystem() noexcept {
#if defined(HBN_EDITOR_HAS_SESSION)
    return impl_->runtime != nullptr ? impl_->runtime->scriptSystem() : nullptr;
#else
    return nullptr;
#endif
}

const hbn::script::ScriptUpdateSystem* EditorPieSession::scriptSystem() const noexcept {
#if defined(HBN_EDITOR_HAS_SESSION)
    return impl_->runtime != nullptr ? impl_->runtime->scriptSystem() : nullptr;
#else
    return nullptr;
#endif
}

} // namespace hbn::editor
