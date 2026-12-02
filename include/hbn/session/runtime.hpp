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

    bool headless = true;
    bool realtime = false;
    bool enablePhysics = true;
    bool enableScripts = true;
    bool enableAnimation = true;
    bool enableAudio = true;
    bool enableTimeline = true;
    bool enableUi = true;
    bool enableVfx = true;
    bool enableNav = false;
    bool enableAi = false;
    bool enableStreaming = false;
    bool enablePlugins = true;

    std::uint32_t width = 640;
    std::uint32_t height = 360;
    double fixedDelta = 1.0 / 60.0;
};

struct RuntimeStats {
    std::uint64_t frame = 0;
    std::size_t entities = 0;
    std::size_t scriptsActive = 0;
    std::size_t scriptsFailed = 0;
    std::size_t physicsBodies = 0;
    std::size_t renderObjects = 0;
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
    void detach(hbn::World& world);
    bool loadScene(hbn::World& world, std::string_view path, std::string* error = nullptr);
    RuntimeStats stats(const hbn::World& world) const;

  private:
    friend class RuntimeSession;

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
