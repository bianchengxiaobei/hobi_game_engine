#include <hbn/script_csharp/script_service.hpp>

#include "script_host.hpp"

#include <hbn/core/ids.hpp>
#include <hbn/core/log.hpp>
#include <hbn/script_csharp/property_bag.hpp>
#include <hbn/script_csharp/script_component.hpp>

#include <deque>
#include <utility>

namespace hbn::script {

struct ScriptService::Impl {
    detail::ManagedFunctions functions;
    bool initialized = false;
    std::uint64_t revision = 0;
    std::string lastError;
    std::string sceneLoadError;
    ScriptUiDocumentCallbacks uiCallbacks;
    std::deque<ScriptAnimationEvent> animationEvents;

    std::string queryError() const {
#if defined(HBN_HAS_DOTNET)
        if (functions.getLastError == nullptr) {
            return lastError;
        }
        const int length = functions.getLastError(nullptr, 0);
        if (length <= 0) {
            return lastError;
        }
        std::string value(static_cast<std::size_t>(length), '\0');
        functions.getLastError(reinterpret_cast<std::uint8_t*>(value.data()), length);
        return value;
#else
        return lastError;
#endif
    }

    void captureError(const char* fallback) {
        std::string message = queryError();
        if (message.empty()) {
            message = fallback;
        }
        lastError = std::move(message);
    }
};

ScriptService::ScriptService() : impl_(std::make_unique<Impl>()) {}

ScriptService::~ScriptService() { shutdown(); }

bool ScriptService::initialize(const ScriptServiceConfig& config, std::string* error) {
    shutdown();
#if defined(HBN_HAS_DOTNET)
    if (!detail::initializeManagedHost(config, impl_->functions, error)) {
        if (error != nullptr && error->empty()) {
            *error = "managed scripting host initialization failed";
        }
        return false;
    }
    impl_->initialized = true;
    ++impl_->revision;
    impl_->lastError.clear();
    return true;
#else
    (void)config;
    if (error != nullptr) {
        *error = "C# scripting host is unavailable on this platform";
    }
    return false;
#endif
}

void ScriptService::setWorld(hbn::World* world) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedWorld(world);
#else
    (void)world;
#endif
}

void ScriptService::setDebugDrawCallback(ScriptDebugDrawCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedDebugDraw(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setInputState(const ScriptInputState& input) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedInput(input);
#else
    (void)input;
#endif
}

void ScriptService::setInputQueryCallback(ScriptInputQueryCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedInputQuery(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setSceneRequestCallback(ScriptSceneRequestCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedSceneRequest(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setSceneStatusCallback(ScriptSceneStatusCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedSceneStatus(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setAnimatorParameterCallback(ScriptAnimatorParameterCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedAnimatorParameter(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setAnimatorLayerStateCallback(ScriptAnimatorLayerStateCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedAnimatorLayerState(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setAnimatorGetStateCallback(ScriptAnimatorGetStateCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedAnimatorGetState(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setAnimatorOpCallback(ScriptAnimatorOpCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedAnimatorOp(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setAnimatorClipCountCallback(ScriptAnimatorClipCountCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedAnimatorClipCount(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setAnimatorGetClipCallback(ScriptAnimatorGetClipCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedAnimatorGetClip(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setAnimatorClipDurationCallback(ScriptAnimatorClipDurationCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedAnimatorClipDuration(std::move(callback));
#else
    (void)callback;
#endif
}
void ScriptService::setAnimatorMorphCallback(ScriptAnimatorMorphCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedAnimatorMorph(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setAnimatorIKCallback(ScriptAnimatorIKCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedAnimatorIK(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setAudioPlayExCallback(ScriptAudioPlayExCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedAudioPlayEx(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setAudioVoiceOpCallback(ScriptAudioVoiceOpCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedAudioVoiceOp(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setAudioBusGainCallback(ScriptAudioBusGainCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedAudioBusGain(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setAudioListenerCallback(ScriptAudioListenerCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedAudioListener(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setAssetOpCallback(ScriptAssetOpCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedAssetOp(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setL10nCallback(ScriptL10nCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedL10n(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setSceneSaveCallback(ScriptSceneSaveCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedSceneSave(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setSceneLoadCallback(
    std::function<bool(std::string_view, std::string*)> callback) {
#if defined(HBN_HAS_DOTNET)
    impl_->sceneLoadError.clear();
    if (!callback) {
        detail::setManagedSceneLoader({});
        return;
    }
    detail::setManagedSceneLoader(
        [this, callback = std::move(callback)](const std::string_view path, std::string* error) {
            std::string loadError;
            const bool loaded = callback(path, &loadError);
            impl_->sceneLoadError = loaded ? std::string{} : loadError;
            if (error != nullptr) {
                *error = loadError;
            }
            return loaded;
        });
#else
    (void)callback;
#endif
}
void ScriptService::setAssetExistsCallback(std::function<bool(std::string_view)> callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedAssetExists(std::move(callback));
#else
    (void)callback;
#endif
}
void ScriptService::setAudioPlayCallback(std::function<bool(std::string_view, bool)> callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedAudioPlay(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setEntityCreateCallback(ScriptEntityCreateCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedEntityCreate(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setComponentAddCallback(ScriptComponentAddCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedComponentAdd(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setComponentRemoveCallback(ScriptComponentRemoveCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedComponentRemove(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setEntityNameGetCallback(ScriptEntityNameGetCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedEntityNameGet(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setEntityNameSetCallback(ScriptEntityNameSetCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedEntityNameSet(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setEntityFindByNameCallback(ScriptEntityFindByNameCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedEntityFindByName(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setComponentCountCallback(ScriptComponentCountCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedComponentCount(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setComponentQueryCallback(ScriptComponentQueryCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedComponentQuery(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setEntityParentGetCallback(ScriptEntityParentGetCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedEntityParentGet(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setEntityParentSetCallback(ScriptEntityParentSetCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedEntityParentSet(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setEntityChildrenGetCallback(ScriptEntityChildrenGetCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedEntityChildrenGet(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setScriptAttachCallback(ScriptAttachCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedScriptAttach(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setScriptDetachCallback(ScriptDetachCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedScriptDetach(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setPrefabExistsCallback(ScriptPrefabExistsCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedPrefabExists(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setPrefabInstantiateCallback(ScriptPrefabInstantiateCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedPrefabInstantiate(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setAssetVariantCallbacks(ScriptAssetVariantCallbacks callbacks) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedAssetVariantCallbacks(std::move(callbacks));
#else
    (void)callbacks;
#endif
}

void ScriptService::setVideoStatusCallback(ScriptVideoStatusCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedVideoStatus(std::move(callback));
#else
    (void)callback;
#endif
}
void ScriptService::setUiSetTextCallback(
    std::function<bool(std::string_view, std::string_view)> callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedUiSetText(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setUiSetVisibleCallback(std::function<bool(std::string_view, bool)> callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedUiSetVisible(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setUiDocumentCallbacks(ScriptUiDocumentCallbacks callbacks) {
#if defined(HBN_HAS_DOTNET)
    impl_->uiCallbacks = callbacks;
    detail::setManagedUiDocumentCallbacks(std::move(callbacks));
#else
    (void)callbacks;
#endif
}

void ScriptService::enqueueAnimationEvent(const ScriptAnimationEvent& event) {
    impl_->animationEvents.push_back(event);
}

void ScriptService::dispatchAnimationEvents() {
#if defined(HBN_HAS_DOTNET)
    while (!impl_->animationEvents.empty()) {
        ScriptAnimationEvent event = impl_->animationEvents.front();
        impl_->animationEvents.pop_front();
        if (impl_->functions.dispatchAnimationEvent == nullptr) {
            continue;
        }
        impl_->functions.dispatchAnimationEvent(event.entity, event.clip, event.nameHash,
                                                event.normalizedTime, event.time, event.kind);
    }
#endif
}

void ScriptService::dispatchUiEvents() {
#if defined(HBN_HAS_DOTNET)
    while (impl_->uiCallbacks.pollEvent) {
        ScriptUiEvent event;
        if (!impl_->uiCallbacks.pollEvent(event)) {
            break;
        }
        if (impl_->functions.dispatchUiEvent == nullptr) {
            continue;
        }
        const auto* element = reinterpret_cast<const std::uint8_t*>(event.elementId.data());
        const auto* value = reinterpret_cast<const std::uint8_t*>(event.value.data());
        impl_->functions.dispatchUiEvent(event.subscriptionId, element,
                                         static_cast<int>(event.elementId.size()), value,
                                         static_cast<int>(event.value.size()));
    }
#endif
}

void ScriptService::setPhysicsRaycastCallback(ScriptPhysicsRaycastCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedPhysicsRaycast(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setPhysicsApplyCallback(ScriptPhysicsApplyCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedPhysicsApply(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setPhysicsVelocityCallback(ScriptPhysicsVelocityCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedPhysicsVelocity(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setPhysics2DRaycastCallback(ScriptPhysics2DRaycastCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedPhysics2DRaycast(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setPhysics2DApplyCallback(ScriptPhysics2DApplyCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedPhysics2DApply(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setPhysics2DApplyV2Callback(ScriptPhysics2DApplyV2Callback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedPhysics2DApplyV2(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setPhysics2DOverlapCallback(ScriptPhysics2DOverlapCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedPhysics2DOverlap(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setPhysics2DVelocityCallback(ScriptPhysics2DVelocityCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedPhysics2DVelocity(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setPhysics2DAngularVelocityCallback(
    ScriptPhysics2DAngularVelocityCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedPhysics2DAngularVelocity(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setPhysics2DLayerCollisionCallback(
    ScriptPhysics2DLayerCollisionCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedPhysics2DLayerCollision(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setPhysics2DLayerCollisionQueryCallback(
    ScriptPhysics2DLayerCollisionQueryCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedPhysics2DLayerCollisionQuery(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setPhysics2DJointCallback(ScriptPhysics2DJointCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedPhysics2DJoint(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setPhysics2DContactCountCallback(ScriptPhysics2DContactCountCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedPhysics2DContactCount(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setPhysics2DContactCallback(ScriptPhysics2DContactCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedPhysics2DContact(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setPhysics2DContactEventCountCallback(
    ScriptPhysics2DContactEventCountCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedPhysics2DContactEventCount(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setPhysics2DContactEventCallback(ScriptPhysics2DContactEventCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedPhysics2DContactEvent(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setPhysics2DCharacterCallback(ScriptPhysics2DCharacterCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedPhysics2DCharacter(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setPhysics2DVehicleCallback(ScriptPhysics2DVehicleCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedPhysics2DVehicle(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setJointCallback(ScriptJointCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedJoint(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setRagdollCallback(ScriptRagdollCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedRagdoll(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setVehicleCallback(ScriptVehicleCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedVehicle(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setCharacterCallback(ScriptCharacterCallback callback) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedCharacter(std::move(callback));
#else
    (void)callback;
#endif
}

void ScriptService::setNavCallbacks(ScriptNavCallbacks callbacks) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedNav(std::move(callbacks));
#else
    (void)callbacks;
#endif
}

void ScriptService::setBehaviorTreeCallbacks(ScriptBehaviorTreeCallbacks callbacks) {
#if defined(HBN_HAS_DOTNET)
    detail::setManagedBehaviorTree(std::move(callbacks));
#else
    (void)callbacks;
#endif
}

int ScriptService::invokeBehaviorTreeNode(const PersistentId entity,
                                          const std::string_view nodeName) const {
#if defined(HBN_HAS_DOTNET)
    if (!impl_->initialized || impl_->functions.runBehaviorTreeNode == nullptr || !entity.valid() ||
        nodeName.empty()) {
        return 2;
    }
    return impl_->functions.runBehaviorTreeNode(
        entity.value, reinterpret_cast<const std::uint8_t*>(nodeName.data()),
        static_cast<int>(nodeName.size()));
#else
    (void)entity;
    (void)nodeName;
    return 2;
#endif
}

void ScriptService::shutdown() {
#if defined(HBN_HAS_DOTNET)
    if (impl_->initialized && impl_->functions.shutdownHost != nullptr) {
        impl_->functions.shutdownHost();
    }
    if (impl_->initialized) {
        detail::setManagedWorld(nullptr);
        detail::shutdownManagedHost();
    }
    impl_->functions = {};
#endif
    if (impl_) {
        impl_->initialized = false;
        ++impl_->revision;
        impl_->lastError.clear();
        impl_->sceneLoadError.clear();
    }
}

bool ScriptService::loadProject(const std::span<const std::byte> assembly, std::string* error) {
#if defined(HBN_HAS_DOTNET)
    if (!impl_->initialized || impl_->functions.loadProject == nullptr) {
        if (error != nullptr)
            *error = "script host is not initialized";
        return false;
    }
    if (assembly.empty()) {
        if (error != nullptr)
            *error = "script assembly is empty";
        return false;
    }
    const int result = impl_->functions.loadProject(
        reinterpret_cast<const std::uint8_t*>(assembly.data()), static_cast<int>(assembly.size()));
    if (result < 0) {
        impl_->captureError("script project load failed");
        if (error != nullptr)
            *error = impl_->lastError;
        return false;
    }
    ++impl_->revision;
    return true;
#else
    (void)assembly;
    if (error != nullptr)
        *error = "C# scripting host is unavailable";
    return false;
#endif
}

bool ScriptService::reloadProject(const std::span<const std::byte> assembly, std::string* error) {
#if defined(HBN_HAS_DOTNET)
    if (!impl_->initialized || impl_->functions.reloadProject == nullptr) {
        if (error != nullptr)
            *error = "script host is not initialized";
        return false;
    }
    if (assembly.empty()) {
        if (error != nullptr)
            *error = "script assembly is empty";
        return false;
    }
    const int result = impl_->functions.reloadProject(
        reinterpret_cast<const std::uint8_t*>(assembly.data()), static_cast<int>(assembly.size()));
    if (result < 0) {
        impl_->captureError("script project reload failed");
        if (error != nullptr)
            *error = impl_->lastError;
        return false;
    }
    ++impl_->revision;
    return true;
#else
    (void)assembly;
    if (error != nullptr)
        *error = "C# scripting host is unavailable";
    return false;
#endif
}

int ScriptService::createInstance(const std::string_view typeName, const std::uint64_t entity,
                                  std::string* error) {
#if defined(HBN_HAS_DOTNET)
    if (!impl_->initialized || impl_->functions.createInstance == nullptr) {
        if (error != nullptr)
            *error = "script host is not initialized";
        return -1;
    }
    const int result =
        impl_->functions.createInstance(reinterpret_cast<const std::uint8_t*>(typeName.data()),
                                        static_cast<int>(typeName.size()), entity);
    if (result < 0) {
        impl_->captureError("script instance creation failed");
        if (error != nullptr)
            *error = impl_->lastError;
        return -1;
    }
    return result;
#else
    (void)typeName;
    (void)entity;
    if (error != nullptr)
        *error = "C# scripting host is unavailable";
    return -1;
#endif
}

void ScriptService::destroyInstance(const int handle) {
#if defined(HBN_HAS_DOTNET)
    if (impl_->initialized && impl_->functions.destroyInstance != nullptr) {
        impl_->functions.destroyInstance(handle);
    }
#else
    (void)handle;
#endif
}

bool ScriptService::update(const float deltaSeconds, const std::uint64_t frame, const bool late,
                           std::string* error) {
#if defined(HBN_HAS_DOTNET)
    if (!impl_->initialized || impl_->functions.update == nullptr) {
        if (error != nullptr)
            *error = "script host is not initialized";
        return false;
    }
    dispatchAnimationEvents();
    dispatchUiEvents();
    const int result = impl_->functions.update(deltaSeconds, frame, late ? 1 : 0);
    if (result < 0) {
        impl_->captureError("script update failed");
        if (error != nullptr)
            *error = impl_->lastError;
        return false;
    }
    return true;
#else
    (void)deltaSeconds;
    (void)frame;
    (void)late;
    if (error != nullptr)
        *error = "C# scripting host is unavailable";
    return false;
#endif
}

bool ScriptService::updateInstance(const int handle, const float deltaSeconds,
                                   const std::uint64_t frame, const bool late, std::string* error) {
#if defined(HBN_HAS_DOTNET)
    if (!impl_->initialized || impl_->functions.updateOne == nullptr) {
        if (error != nullptr)
            *error = "script host is not initialized";
        return false;
    }
    if (handle <= 0) {
        if (error != nullptr)
            *error = "script instance handle is invalid";
        return false;
    }
    dispatchAnimationEvents();
    dispatchUiEvents();
    const int result = impl_->functions.updateOne(handle, deltaSeconds, frame, late ? 1 : 0);
    if (result < 0) {
        impl_->captureError("script instance update failed");
        if (error != nullptr)
            *error = impl_->lastError;
        return false;
    }
    return true;
#else
    (void)handle;
    (void)deltaSeconds;
    (void)frame;
    (void)late;
    if (error != nullptr)
        *error = "C# scripting host is unavailable";
    return false;
#endif
}

bool ScriptService::restoreState(const int handle, const PropertyBag& state) {
#if defined(HBN_HAS_DOTNET)
    if (!impl_->initialized || impl_->functions.restoreStateInt == nullptr ||
        impl_->functions.restoreStateFloat == nullptr ||
        impl_->functions.restoreStateBool == nullptr ||
        impl_->functions.restoreStateString == nullptr ||
        impl_->functions.restoreStateVec3 == nullptr ||
        impl_->functions.restoreStateVec2 == nullptr ||
        impl_->functions.restoreStateVec4 == nullptr ||
        impl_->functions.restoreStateEntity == nullptr) {
        return false;
    }

    for (const auto& [name, entry] : state.entries()) {
        const auto* key = reinterpret_cast<const std::uint8_t*>(name.data());
        const int keyLength = static_cast<int>(name.size());
        switch (entry.type) {
        case PropertyType::Int:
            if (const auto* number = std::get_if<std::int64_t>(&entry.value)) {
                impl_->functions.restoreStateInt(handle, key, keyLength, *number);
            }
            break;
        case PropertyType::Float:
            if (const auto* number = std::get_if<double>(&entry.value)) {
                impl_->functions.restoreStateFloat(handle, key, keyLength, *number);
            }
            break;
        case PropertyType::Bool:
            if (const auto* flag = std::get_if<bool>(&entry.value)) {
                impl_->functions.restoreStateBool(handle, key, keyLength, *flag ? 1 : 0);
            }
            break;
        case PropertyType::String:
        case PropertyType::Asset:
            if (const auto* text = std::get_if<std::string>(&entry.value)) {
                impl_->functions.restoreStateString(
                    handle, key, keyLength, reinterpret_cast<const std::uint8_t*>(text->data()),
                    static_cast<int>(text->size()));
            }
            break;
        case PropertyType::Vec3:
            if (const auto* vector = std::get_if<PropertyVec3>(&entry.value)) {
                impl_->functions.restoreStateVec3(handle, key, keyLength, vector->x, vector->y,
                                                  vector->z);
            }
            break;
        case PropertyType::Vec2:
            if (const auto* vector = std::get_if<PropertyVec2>(&entry.value)) {
                impl_->functions.restoreStateVec2(handle, key, keyLength, vector->x, vector->y);
            }
            break;
        case PropertyType::Vec4:
            if (const auto* vector = std::get_if<PropertyVec4>(&entry.value)) {
                impl_->functions.restoreStateVec4(handle, key, keyLength, vector->x, vector->y,
                                                  vector->z, vector->w);
            }
            break;
        case PropertyType::Entity:
            if (const auto* id = std::get_if<PersistentId>(&entry.value)) {
                impl_->functions.restoreStateEntity(handle, key, keyLength, id->value);
            }
            break;
        }
    }
    return true;
#else
    (void)handle;
    (void)state;
    return false;
#endif
}

bool ScriptService::getStateInt(const int handle, const std::string_view name, int& value) const {
#if defined(HBN_HAS_DOTNET)
    if (impl_->functions.getStateInt == nullptr) {
        return false;
    }
    value = impl_->functions.getStateInt(handle, reinterpret_cast<const std::uint8_t*>(name.data()),
                                         static_cast<int>(name.size()));
    return true;
#else
    (void)handle;
    (void)name;
    (void)value;
    return false;
#endif
}

bool ScriptService::setStateInt(const int handle, const std::string_view name, const int value) {
#if defined(HBN_HAS_DOTNET)
    if (impl_->functions.setStateInt == nullptr) {
        return false;
    }
    impl_->functions.setStateInt(handle, reinterpret_cast<const std::uint8_t*>(name.data()),
                                 static_cast<int>(name.size()), value);
    return true;
#else
    (void)handle;
    (void)name;
    (void)value;
    return false;
#endif
}

std::size_t ScriptService::typeCount() const {
#if defined(HBN_HAS_DOTNET)
    return impl_->functions.getTypeCount != nullptr
               ? static_cast<std::size_t>(impl_->functions.getTypeCount())
               : 0;
#else
    return 0;
#endif
}

std::string ScriptService::typeName(const std::size_t index) const {
#if defined(HBN_HAS_DOTNET)
    if (impl_->functions.getTypeName == nullptr) {
        return {};
    }
    const int length = impl_->functions.getTypeName(static_cast<int>(index), nullptr, 0);
    if (length <= 0) {
        return {};
    }
    std::string name(static_cast<std::size_t>(length), '\0');
    impl_->functions.getTypeName(static_cast<int>(index),
                                 reinterpret_cast<std::uint8_t*>(name.data()), length);
    return name;
#else
    (void)index;
    return {};
#endif
}

std::uint64_t ScriptService::typeId(const std::size_t index) const {
    const std::string name = typeName(index);
    return name.empty() ? 0 : scriptTypeId(name);
}

std::vector<ScriptTypeInfo> ScriptService::types() const {
    std::vector<ScriptTypeInfo> result;
    result.reserve(typeCount());
    for (std::size_t index = 0; index < typeCount(); ++index) {
        ScriptTypeInfo info;
        info.name = typeName(index);
        info.id = info.name.empty() ? 0 : scriptTypeId(info.name);
#if defined(HBN_HAS_DOTNET)
        if (impl_->functions.getTypeFieldCount != nullptr &&
            impl_->functions.getTypeFieldName != nullptr &&
            impl_->functions.getTypeFieldType != nullptr) {
            const int fieldCount = impl_->functions.getTypeFieldCount(static_cast<int>(index));
            for (int field = 0; field < fieldCount; ++field) {
                const int length =
                    impl_->functions.getTypeFieldName(static_cast<int>(index), field, nullptr, 0);
                if (length <= 0) {
                    continue;
                }
                std::string fieldName(static_cast<std::size_t>(length), '\0');
                impl_->functions.getTypeFieldName(static_cast<int>(index), field,
                                                  reinterpret_cast<std::uint8_t*>(fieldName.data()),
                                                  length);
                const int fieldType =
                    impl_->functions.getTypeFieldType(static_cast<int>(index), field);
                if (fieldType < 0 || fieldType > 7) {
                    continue;
                }
                info.fields.push_back(
                    ScriptFieldInfo{std::move(fieldName), static_cast<ScriptFieldType>(fieldType)});
            }
        }
#endif
        result.push_back(std::move(info));
    }
    return result;
}
std::uint64_t ScriptService::revision() const noexcept { return impl_->revision; }

std::string ScriptService::typeNameForId(const std::uint64_t typeId) const {
    for (std::size_t index = 0; index < typeCount(); ++index) {
        const std::string name = typeName(index);
        if (!name.empty() && fnv1a64(name) == typeId) {
            return name;
        }
    }
    return {};
}

std::string ScriptService::lastError() const {
    const std::string managedError = impl_->queryError();
    if (!managedError.empty()) {
        return managedError;
    }
    return impl_->sceneLoadError;
}

ScriptServiceStats ScriptService::stats() const {
    ScriptServiceStats result;
#if defined(HBN_HAS_DOTNET)
    if (impl_->initialized) {
        result.typeCount = typeCount();
        result.instanceCount = impl_->functions.getInstanceCount != nullptr
                                   ? static_cast<std::size_t>(impl_->functions.getInstanceCount())
                                   : 0;
        result.disabledCount = impl_->functions.getDisabledCount != nullptr
                                   ? static_cast<std::size_t>(impl_->functions.getDisabledCount())
                                   : 0;
        result.exceptionCount = impl_->functions.getExceptionCount != nullptr
                                    ? static_cast<std::size_t>(impl_->functions.getExceptionCount())
                                    : 0;
    }
#endif
    return result;
}

} // namespace hbn::script
