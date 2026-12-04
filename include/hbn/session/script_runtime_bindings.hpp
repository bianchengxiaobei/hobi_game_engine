#pragma once

#include <hbn/script_csharp/script_service.hpp>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace hbn {

class World;
struct InputService;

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

namespace l10n {
class LocalizationService;
}

namespace app {
class LocalizationRuntime;
}

namespace scene {
class AnimatorSystem;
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
    hbn::script::ScriptSceneRequestCallback sceneRequest;
    hbn::script::ScriptSceneStatusCallback sceneStatus;
    hbn::script::ScriptInputQueryCallback inputQuery;
    hbn::script::ScriptDebugDrawCallback debugDraw;
    std::function<bool(std::string_view)> assetExists;
    hbn::script::ScriptPrefabExistsCallback prefabExists;
    hbn::script::ScriptPrefabInstantiateCallback prefabInstantiate;
    std::function<bool(std::string_view, bool)> audioPlay;
    hbn::script::ScriptAudioPlayExCallback audioPlayEx;
    hbn::script::ScriptAudioVoiceOpCallback audioVoiceOp;
    hbn::script::ScriptAudioBusGainCallback audioBusGain;
    hbn::script::ScriptAudioListenerCallback audioListener;
    hbn::script::ScriptVideoStatusCallback videoStatus;
    std::function<bool(std::string_view, std::string_view)> uiSetText;
    std::function<bool(std::string_view, bool)> uiSetVisible;
    hbn::script::ScriptUiDocumentCallbacks uiDocuments;
    hbn::script::ScriptPhysicsRaycastCallback physicsRaycast;
    hbn::script::ScriptPhysicsApplyCallback physicsApply;
    hbn::script::ScriptPhysicsVelocityCallback physicsVelocity;
    hbn::script::ScriptPhysics2DRaycastCallback physics2DRaycast;
    hbn::script::ScriptPhysics2DOverlapCallback physics2DOverlap;
    hbn::script::ScriptPhysics2DApplyCallback physics2DApply;
    hbn::script::ScriptPhysics2DApplyV2Callback physics2DApplyV2;
    hbn::script::ScriptPhysics2DVelocityCallback physics2DVelocity;
    hbn::script::ScriptPhysics2DAngularVelocityCallback physics2DAngularVelocity;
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
    hbn::script::ScriptAnimatorParameterCallback animatorParameter;
    hbn::script::ScriptAnimatorLayerStateCallback animatorLayerState;
    hbn::script::ScriptAnimatorGetStateCallback animatorGetState;
    hbn::script::ScriptAnimatorOpCallback animatorOp;
    hbn::script::ScriptAnimatorClipCountCallback animatorClipCount;
    hbn::script::ScriptAnimatorGetClipCallback animatorGetClip;
    hbn::script::ScriptAnimatorClipDurationCallback animatorClipDuration;
    hbn::script::ScriptAnimatorMorphCallback animatorMorph;
    hbn::script::ScriptAnimatorIKCallback animatorIK;
    hbn::script::ScriptAssetOpCallback assetOp;
    hbn::script::ScriptL10nCallback l10n;
    hbn::script::ScriptSceneSaveCallback sceneSave;

    void apply(hbn::script::ScriptService& service) const;
    /// Applies only the frame-bound runtime callbacks (input query and scene
    /// request/status) without clearing callbacks owned by an embedding host.
    void applyInputAndScene(hbn::script::ScriptService& service) const;
    /// Applies callbacks backed by engine services (asset/audio/UI/nav/animator).
    /// Host-owned debug/video/physics callbacks are left untouched.
    void applyServices(hbn::script::ScriptService& service) const;
};

/// Native services owned by the runtime composition layer.
///
/// Pointers are optional and must outlive the ScriptService that receives the
/// callbacks. Modules that are disabled at build time simply leave the matching
/// pointer null.
struct ScriptRuntimeServices {
    hbn::World* world = nullptr;
    hbn::asset::AssetService* assets = nullptr;
    hbn::InputService* input = nullptr;
    hbn::audio::AudioService* audio = nullptr;
    hbn::nav::NavMeshService* navMesh = nullptr;
    hbn::nav::NavAgentSystem* navAgents = nullptr;
    hbn::ai::BehaviorTreeService* behaviorTrees = nullptr;
    hbn::scene::AnimatorSystem* animators = nullptr;
    hbn::ui::UiService* ui = nullptr;
    hbn::l10n::LocalizationService* localization = nullptr;
    hbn::app::LocalizationRuntime* localizationRuntime = nullptr;
    /// 0 targets UiService::latestDocument() for the legacy element-id API.
    std::uint32_t uiDocument = 0;
    std::function<bool(std::string_view, std::string*)> loadScene;
    hbn::script::ScriptSceneSaveCallback sceneSave;
    hbn::script::ScriptSceneRequestCallback sceneRequest;
    hbn::script::ScriptSceneStatusCallback sceneStatus;
};

/// Builds the subset of bindings supported by the supplied services.
ScriptRuntimeBindings makeScriptRuntimeBindings(const ScriptRuntimeServices& services);

/// Adapts InputService to the C# input query ABI. ui may be null; when supplied,
/// PointerOverUi reflects the current UI hover state.
hbn::script::ScriptInputQueryCallback
makeScriptInputQueryCallback(hbn::InputService& input, hbn::ui::UiService* ui = nullptr);

} // namespace hbn::session
