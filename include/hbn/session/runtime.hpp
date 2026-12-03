#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace hbn {

class World;

namespace asset {
class AssetService;
}

namespace render {
class RenderDevice;
}

namespace physics {
class PhysicsWorld;
}

namespace physics2d {
class Physics2DWorld;
}

namespace script {
class ScriptService;
class ScriptUpdateSystem;
} // namespace script

} // namespace hbn

namespace hbn::session {

struct RuntimeConfig {
    std::string projectRoot;
    std::string scene;
    std::string assetsRoot;
    std::string package = "game";
    std::string scriptAssembly;
    std::string scriptRuntimeConfig;
    std::string scriptBootstrap;
    std::string worldManifest;

    bool headless = true;
    bool realtime = false;
    bool enablePhysics = true;
    bool enablePhysics2D = false;
    bool enableScripts = true;
    bool enableRender = true;
    bool enableAnimation = true;
    bool enableAudio = true;
    bool enableTimeline = true;
    bool enableUi = true;
    bool enableVfx = true;
    bool enableNav = false;
    bool enableAi = false;
    bool enableStreaming = false;
    bool enableVegetation = true;
    bool enablePlugins = true;

    std::uint32_t width = 640;
    std::uint32_t height = 360;
    double fixedDelta = 1.0 / 60.0;
};

struct RuntimeFeatures {
    bool audio = false;
    bool timeline = false;
    bool ui = false;
    bool vfx = false;
    bool nav = false;
    bool ai = false;
    bool streaming = false;
};

struct RuntimeStats {
    std::uint64_t frame = 0;
    std::size_t entities = 0;
    std::size_t scriptsActive = 0;
    std::size_t scriptsFailed = 0;
    std::size_t physicsBodies = 0;
    std::size_t physics2DBodies = 0;
    std::size_t renderObjects = 0;
    std::size_t spritesResolved = 0;
    std::size_t planarLights = 0;
    std::size_t planarShadowCasters = 0;
    std::size_t audioVoices = 0;
    std::size_t audioPlaying = 0;
    std::size_t timelinePlayers = 0;
    std::size_t vfxParticles = 0;
    std::size_t navAgents = 0;
    std::size_t behaviorTrees = 0;
    std::size_t streamingCells = 0;
    RuntimeFeatures features;
    double frameMs = 0.0;
    std::string lastError;
};

class RuntimeSystems {
  public:
    RuntimeSystems();
    ~RuntimeSystems();

    RuntimeSystems(const RuntimeSystems&) = delete;
    RuntimeSystems& operator=(const RuntimeSystems&) = delete;
    RuntimeSystems(RuntimeSystems&&) = delete;
    RuntimeSystems& operator=(RuntimeSystems&&) = delete;

    bool attach(hbn::World& world, const RuntimeConfig& config, hbn::asset::AssetService* assets,
                hbn::render::RenderDevice* device, std::string* error = nullptr);
    bool attachWithScripts(hbn::World& world, const RuntimeConfig& config,
                           hbn::asset::AssetService* assets, hbn::render::RenderDevice* device,
                           hbn::script::ScriptService& scripts, std::string* error = nullptr);
    void detach(hbn::World& world);
    bool loadScene(hbn::World& world, std::string_view path, std::string* error = nullptr);
    RuntimeStats stats(const hbn::World& world) const;

    hbn::physics::PhysicsWorld* physics() noexcept;
    const hbn::physics::PhysicsWorld* physics() const noexcept;
    hbn::physics2d::Physics2DWorld* physics2D() noexcept;
    const hbn::physics2d::Physics2DWorld* physics2D() const noexcept;
    hbn::script::ScriptService* scriptService() noexcept;
    const hbn::script::ScriptService* scriptService() const noexcept;
    hbn::script::ScriptUpdateSystem* scriptSystem() noexcept;
    const hbn::script::ScriptUpdateSystem* scriptSystem() const noexcept;
    std::string lastError() const;

  private:
    friend class RuntimeSession;

    bool attachImpl(hbn::World& world, const RuntimeConfig& config,
                    hbn::asset::AssetService* assets, hbn::render::RenderDevice* device,
                    hbn::script::ScriptService* externalScripts, std::string* error);
    bool createRenderDevice(void* nativeWindow, std::string* error);
    bool present(float time, std::string* error);
    bool screenshot(std::string_view path, float time, std::string* error);

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

class RuntimeSession {
  public:
    RuntimeSession();
    ~RuntimeSession();

    RuntimeSession(const RuntimeSession&) = delete;
    RuntimeSession& operator=(const RuntimeSession&) = delete;
    RuntimeSession(RuntimeSession&&) = delete;
    RuntimeSession& operator=(RuntimeSession&&) = delete;

    bool initialize(const RuntimeConfig& config, std::string* error = nullptr);
    bool loadScene(std::string_view path, std::string* error = nullptr);
    bool step(float dt, std::string* error = nullptr);
    bool runFrames(std::uint64_t count, std::string* error = nullptr);
    bool screenshot(std::string_view path, std::string* error = nullptr);
    hbn::World& world();
    const hbn::World& world() const;
    RuntimeStats stats() const;
    void shutdown();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::session
