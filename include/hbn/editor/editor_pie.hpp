#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace hbn {
class World;
struct InputService;

namespace asset {
class AssetService;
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

namespace nav {
class NavMeshService;
class NavAgentSystem;
} // namespace nav

} // namespace hbn

namespace hbn::editor {

struct EditorPieConfig {
    std::string projectRoot;
    std::string assetsRoot;
    std::string scene;
    hbn::asset::AssetService* assets = nullptr;
    hbn::InputService* input = nullptr;
    hbn::script::ScriptService* scripts = nullptr;
    hbn::nav::NavMeshService* navMesh = nullptr;
    hbn::nav::NavAgentSystem* navAgents = nullptr;
    bool headless = true;
    bool realtime = false;
    bool enablePhysics = true;
    bool enablePhysics2D = true;
    bool enableAnimation = true;
    bool enableAudio = true;
    bool enableTimeline = true;
    bool enableUi = true;
    std::uint32_t width = 640;
    std::uint32_t height = 360;
};

class EditorPieSession {
  public:
    EditorPieSession();
    ~EditorPieSession();

    EditorPieSession(const EditorPieSession&) = delete;
    EditorPieSession& operator=(const EditorPieSession&) = delete;

    bool start(const hbn::World& editWorld, std::string* error = nullptr);
    bool start(const hbn::World& editWorld, const EditorPieConfig& config,
               std::string* error = nullptr);
    bool initializeScripts(std::string* error = nullptr);
    bool step(float deltaSeconds, std::string* error = nullptr);
    void stop();

    bool requestSceneLoad(std::string_view path, std::string* error = nullptr);
    bool requestSceneReload(std::string* error = nullptr);
    bool requestSceneUnload(std::string* error = nullptr);
    bool sceneLoaded() const noexcept;

    bool active() const noexcept;
    hbn::World* playWorld() noexcept;
    const hbn::World* playWorld() const noexcept;

    bool sessionBacked() const noexcept;
    std::size_t activeScriptCount() const noexcept;
    std::size_t physicsBodies() const noexcept;
    std::string lastError() const;

    hbn::physics::PhysicsWorld* physics() noexcept;
    const hbn::physics::PhysicsWorld* physics() const noexcept;
    hbn::physics2d::Physics2DWorld* physics2D() noexcept;
    const hbn::physics2d::Physics2DWorld* physics2D() const noexcept;
    hbn::script::ScriptUpdateSystem* scriptSystem() noexcept;
    const hbn::script::ScriptUpdateSystem* scriptSystem() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::editor
