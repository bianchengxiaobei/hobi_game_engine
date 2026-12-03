#include <hbn/session/script_runtime_bindings.hpp>

#include <hbn/asset/asset.hpp>
#if defined(HBN_SESSION_HAS_AI)
#include <hbn/ai/ai.hpp>
#endif
#if defined(HBN_SESSION_HAS_AUDIO)
#include <hbn/audio/audio.hpp>
#endif
#if defined(HBN_SESSION_HAS_NAV)
#include <hbn/nav/nav.hpp>
#endif
#if defined(HBN_SESSION_HAS_UI)
#include <hbn/ui/ui_service.hpp>
#endif
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

namespace hbn::session {
namespace {

#if defined(HBN_SESSION_HAS_AI)
hbn::BlackboardValue toBlackboardValue(const hbn::script::ScriptBlackboardValue& value) {
    hbn::BlackboardValue result;
    result.type = static_cast<hbn::BlackboardValueType>(value.type);
    result.boolValue = value.boolValue;
    result.intValue = value.intValue;
    result.floatValue = value.floatValue;
    result.stringValue = value.stringValue;
    result.vec3Value = value.vec3Value;
    return result;
}

hbn::script::ScriptBlackboardValue toScriptBlackboardValue(const hbn::BlackboardValue& value) {
    hbn::script::ScriptBlackboardValue result;
    result.type = static_cast<hbn::script::ScriptBlackboardType>(value.type);
    result.boolValue = value.boolValue;
    result.intValue = value.intValue;
    result.floatValue = value.floatValue;
    result.stringValue = value.stringValue;
    result.vec3Value = value.vec3Value;
    return result;
}
#endif

} // namespace

void ScriptRuntimeBindings::apply(hbn::script::ScriptService& service) const {
    service.setSceneLoadCallback(loadScene);
    service.setAssetExistsCallback(assetExists);
    service.setAudioPlayCallback(audioPlay);
    service.setVideoStatusCallback(videoStatus);
    service.setUiSetTextCallback(uiSetText);
    service.setUiSetVisibleCallback(uiSetVisible);
    service.setPhysicsRaycastCallback(physicsRaycast);
    service.setPhysicsApplyCallback(physicsApply);
    service.setPhysicsVelocityCallback(physicsVelocity);
    service.setPhysics2DRaycastCallback(physics2DRaycast);
    service.setPhysics2DApplyCallback(physics2DApply);
    service.setPhysics2DVelocityCallback(physics2DVelocity);
    service.setPhysics2DLayerCollisionCallback(physics2DLayerCollision);
    service.setPhysics2DLayerCollisionQueryCallback(physics2DLayerCollisionQuery);
    service.setPhysics2DJointCallback(physics2DJoint);
    service.setPhysics2DContactCountCallback(physics2DContactCount);
    service.setPhysics2DContactCallback(physics2DContact);
    service.setPhysics2DContactEventCountCallback(physics2DContactEventCount);
    service.setPhysics2DContactEventCallback(physics2DContactEvent);
    service.setPhysics2DCharacterCallback(physics2DCharacter);
    service.setPhysics2DVehicleCallback(physics2DVehicle);
    service.setJointCallback(joint);
    service.setRagdollCallback(ragdoll);
    service.setVehicleCallback(vehicle);
    service.setCharacterCallback(character);
    service.setNavCallbacks(nav);
    service.setBehaviorTreeCallbacks(behaviorTree);
}

ScriptRuntimeBindings makeScriptRuntimeBindings(const ScriptRuntimeServices& services) {
    ScriptRuntimeBindings bindings;

    if (services.assets != nullptr) {
        bindings.assetExists = [assets = services.assets](const std::string_view address) {
            return assets->find(address).has_value();
        };
    }

#if defined(HBN_SESSION_HAS_AUDIO)
    if (services.audio != nullptr) {
        bindings.audioPlay = [audio = services.audio](const std::string_view clip,
                                                      const bool loop) {
            const hbn::audio::AudioClipId clipId = audio->findClip(clip);
            if (clipId == 0) {
                return false;
            }
            hbn::audio::AudioPlayRequest request;
            request.clip = clipId;
            request.loop = loop;
            request.spatial = false;
            return audio->play(request) != 0;
        };
    }
#else
    (void)services.audio;
#endif

#if defined(HBN_SESSION_HAS_UI)
    if (services.ui != nullptr) {
        const auto fixedDocument = services.uiDocument;
        bindings.uiSetText = [ui = services.ui, fixedDocument](const std::string_view element,
                                                               const std::string_view text) {
            const hbn::ui::UiDocumentHandle document =
                fixedDocument != 0 ? fixedDocument : ui->latestDocument();
            if (document == 0) {
                return false;
            }
            ui->setText(document, element, text);
            return true;
        };
        bindings.uiSetVisible = [ui = services.ui, fixedDocument](std::string_view,
                                                                  const bool visible) {
            const hbn::ui::UiDocumentHandle document =
                fixedDocument != 0 ? fixedDocument : ui->latestDocument();
            if (document == 0) {
                return false;
            }
            ui->setVisible(document, visible);
            return true;
        };
    }
#else
    (void)services.ui;
    (void)services.uiDocument;
#endif

#if defined(HBN_SESSION_HAS_NAV)
    if (services.navMesh != nullptr) {
        bindings.nav.samplePosition = [navMesh = services.navMesh](const hbn::Vec3 position,
                                                                   const float maxDistance,
                                                                   hbn::Vec3& out) {
            return navMesh->samplePosition(position, maxDistance, out);
        };
    }
    if (services.navAgents != nullptr) {
        bindings.nav.isPathPending = [navAgents =
                                          services.navAgents](const hbn::PersistentId agent) {
            hbn::nav::NavAgentRuntimeState state;
            return navAgents->state(agent, state) &&
                   state.status == hbn::nav::NavAgentStatus::PathPending;
        };
        if (services.world != nullptr) {
            bindings.nav.warp = [navAgents = services.navAgents, world = services.world](
                                    const hbn::PersistentId agent, const hbn::Vec3 position) {
                const entt::entity entity = world->lookup(agent);
                if (entity == entt::null) {
                    return false;
                }
                auto* transform = world->registry().try_get<hbn::LocalTransform>(entity);
                if (transform == nullptr) {
                    return false;
                }
                transform->position = position;
                navAgents->cancelPath(agent);
                return true;
            };
        }
    }
#else
    (void)services.navMesh;
    (void)services.navAgents;
#endif

#if defined(HBN_SESSION_HAS_AI)
    if (services.behaviorTrees != nullptr) {
        bindings.behaviorTree.setBlackboard = [behaviorTrees = services.behaviorTrees](
                                                  const hbn::PersistentId entity,
                                                  const std::string_view key,
                                                  const hbn::script::ScriptBlackboardValue& value) {
            return behaviorTrees->setBlackboard(entity, key, toBlackboardValue(value));
        };
        bindings.behaviorTree.getBlackboard =
            [behaviorTrees = services.behaviorTrees](const hbn::PersistentId entity,
                                                     const std::string_view key,
                                                     hbn::script::ScriptBlackboardValue& out) {
                hbn::BlackboardValue value;
                if (!behaviorTrees->getBlackboard(entity, key, value)) {
                    return false;
                }
                out = toScriptBlackboardValue(value);
                return true;
            };
        bindings.behaviorTree.restart =
            [behaviorTrees = services.behaviorTrees](const hbn::PersistentId entity) {
                return behaviorTrees->restartTree(entity);
            };
        bindings.behaviorTree.halt = [behaviorTrees =
                                          services.behaviorTrees](const hbn::PersistentId entity) {
            return behaviorTrees->haltTree(entity);
        };
        bindings.behaviorTree.status =
            [behaviorTrees = services.behaviorTrees](const hbn::PersistentId entity) {
                return static_cast<int>(behaviorTrees->status(entity));
            };
    }
#else
    (void)services.behaviorTrees;
#endif

    bindings.loadScene = services.loadScene;
    return bindings;
}

} // namespace hbn::session
