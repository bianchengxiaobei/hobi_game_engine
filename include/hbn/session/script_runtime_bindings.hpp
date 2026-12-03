#pragma once

#include <hbn/script_csharp/script_service.hpp>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace hbn {

class World;

namespace asset {
class AssetService;
}

namespace audio {
class AudioService;
}

namespace nav {
class NavMeshService;
class NavAgentSystem;
} // namespace nav

namespace ai {
class BehaviorTreeService;
}

namespace ui {
class UiService;
}

} // namespace hbn

namespace hbn::session {

/// Callback table installed into ScriptService by each composition root.
///
/// Empty callbacks mean the service is unavailable; scripts then observe the
/// documented fallback (usually false). apply() always installs the complete
/// table so a reused ScriptService cannot keep stale callbacks.
struct ScriptRuntimeBindings {
    std::function<bool(std::string_view, std::string*)> loadScene;
    std::function<bool(std::string_view)> assetExists;
    std::function<bool(std::string_view, bool)> audioPlay;
    hbn::script::ScriptVideoStatusCallback videoStatus;
    std::function<bool(std::string_view, std::string_view)> uiSetText;
    std::function<bool(std::string_view, bool)> uiSetVisible;
    hbn::script::ScriptPhysicsRaycastCallback physicsRaycast;
    hbn::script::ScriptPhysicsApplyCallback physicsApply;
    hbn::script::ScriptPhysicsVelocityCallback physicsVelocity;
    hbn::script::ScriptPhysics2DRaycastCallback physics2DRaycast;
    hbn::script::ScriptPhysics2DApplyCallback physics2DApply;
    hbn::script::ScriptPhysics2DVelocityCallback physics2DVelocity;
    hbn::script::ScriptPhysics2DLayerCollisionCallback physics2DLayerCollision;
    hbn::script::ScriptPhysics2DLayerCollisionQueryCallback physics2DLayerCollisionQuery;
    hbn::script::ScriptPhysics2DJointCallback physics2DJoint;
    hbn::script::ScriptPhysics2DContactCountCallback physics2DContactCount;
    hbn::script::ScriptPhysics2DContactCallback physics2DContact;
    hbn::script::ScriptPhysics2DContactEventCountCallback physics2DContactEventCount;
    hbn::script::ScriptPhysics2DContactEventCallback physics2DContactEvent;
    hbn::script::ScriptPhysics2DCharacterCallback physics2DCharacter;
    hbn::script::ScriptPhysics2DVehicleCallback physics2DVehicle;
    hbn::script::ScriptJointCallback joint;
    hbn::script::ScriptRagdollCallback ragdoll;
    hbn::script::ScriptVehicleCallback vehicle;
    hbn::script::ScriptCharacterCallback character;
    hbn::script::ScriptNavCallbacks nav;
    hbn::script::ScriptBehaviorTreeCallbacks behaviorTree;

    void apply(hbn::script::ScriptService& service) const;
};

/// Native services owned by the runtime composition layer.
///
/// Pointers are optional and must outlive the ScriptService that receives the
/// callbacks. Modules that are disabled at build time simply leave the matching
/// pointer null.
struct ScriptRuntimeServices {
    hbn::World* world = nullptr;
    hbn::asset::AssetService* assets = nullptr;
    hbn::audio::AudioService* audio = nullptr;
    hbn::nav::NavMeshService* navMesh = nullptr;
    hbn::nav::NavAgentSystem* navAgents = nullptr;
    hbn::ai::BehaviorTreeService* behaviorTrees = nullptr;
    hbn::ui::UiService* ui = nullptr;
    /// 0 targets UiService::latestDocument() for the legacy element-id API.
    std::uint32_t uiDocument = 0;
    std::function<bool(std::string_view, std::string*)> loadScene;
};

/// Builds the subset of bindings supported by the supplied services.
ScriptRuntimeBindings makeScriptRuntimeBindings(const ScriptRuntimeServices& services);

} // namespace hbn::session
