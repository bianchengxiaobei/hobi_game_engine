#include <hbn/session/script_runtime_bindings.hpp>

#include <hbn/app/localization_runtime.hpp>
#include <hbn/asset/asset.hpp>
#include <hbn/input/input.hpp>
#include <hbn/l10n/localization.hpp>
#include <hbn/scene/animator.hpp>
#include <hbn/scene/prefab.hpp>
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

#include <algorithm>
#include <cmath>
#include <deque>
#include <memory>
#include <unordered_map>
#include <vector>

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

void ScriptRuntimeBindings::applyInputAndScene(hbn::script::ScriptService& service) const {
    service.setInputQueryCallback(inputQuery);
    service.setSceneRequestCallback(sceneRequest);
    service.setSceneStatusCallback(sceneStatus);
}

void ScriptRuntimeBindings::applyServices(hbn::script::ScriptService& service) const {
    service.setSceneLoadCallback(loadScene);
    service.setAssetExistsCallback(assetExists);
    service.setPrefabExistsCallback(prefabExists);
    service.setPrefabInstantiateCallback(prefabInstantiate);
    service.setAudioPlayCallback(audioPlay);
    service.setAudioPlayExCallback(audioPlayEx);
    service.setAudioVoiceOpCallback(audioVoiceOp);
    service.setAudioBusGainCallback(audioBusGain);
    service.setAudioListenerCallback(audioListener);
    service.setUiSetTextCallback(uiSetText);
    service.setUiSetVisibleCallback(uiSetVisible);
    service.setUiDocumentCallbacks(uiDocuments);
    service.setNavCallbacks(nav);
    service.setBehaviorTreeCallbacks(behaviorTree);
    service.setAnimatorParameterCallback(animatorParameter);
    service.setAnimatorLayerStateCallback(animatorLayerState);
    service.setAnimatorGetStateCallback(animatorGetState);
    service.setAnimatorOpCallback(animatorOp);
    service.setAnimatorClipCountCallback(animatorClipCount);
    service.setAnimatorGetClipCallback(animatorGetClip);
    service.setAnimatorClipDurationCallback(animatorClipDuration);
    service.setAnimatorMorphCallback(animatorMorph);
    service.setAnimatorIKCallback(animatorIK);
    service.setAssetOpCallback(assetOp);
    service.setL10nCallback(l10n);
    service.setSceneSaveCallback(sceneSave);
}

void ScriptRuntimeBindings::apply(hbn::script::ScriptService& service) const {
    applyInputAndScene(service);
    service.setDebugDrawCallback(debugDraw);
    service.setVideoStatusCallback(videoStatus);
    service.setPhysicsRaycastCallback(physicsRaycast);
    service.setPhysicsApplyCallback(physicsApply);
    service.setPhysicsVelocityCallback(physicsVelocity);
    service.setPhysics2DRaycastCallback(physics2DRaycast);
    service.setPhysics2DOverlapCallback(physics2DOverlap);
    service.setPhysics2DApplyCallback(physics2DApply);
    service.setPhysics2DApplyV2Callback(physics2DApplyV2);
    service.setPhysics2DVelocityCallback(physics2DVelocity);
    service.setPhysics2DAngularVelocityCallback(physics2DAngularVelocity);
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
    applyServices(service);
}

ScriptRuntimeBindings makeScriptRuntimeBindings(const ScriptRuntimeServices& services) {
    ScriptRuntimeBindings bindings;

    if (services.assets != nullptr) {
        bindings.assetExists = [assets = services.assets](const std::string_view address) {
            return assets->find(address).has_value();
        };
        bindings.prefabExists = [assets = services.assets](const std::string_view address) {
            return assets->find(address).has_value();
        };
        if (services.world != nullptr) {
            const auto prefabCache = std::make_shared<
                std::unordered_map<std::string, std::shared_ptr<hbn::scene::Prefab>>>();
            bindings.prefabInstantiate =
                [assets = services.assets, world = services.world,
                 prefabCache](const std::string_view address, const hbn::PersistentId parent,
                              const hbn::Vec3 position, const hbn::Quat rotation,
                              const hbn::Vec3 scale, hbn::PersistentId& root) {
                    std::string error;
                    const std::unique_ptr<hbn::asset::RawAssetReader> reader =
                        assets->openRaw(address, &error);
                    if (!reader || !reader->valid() || reader->size() == 0) {
                        return false;
                    }
                    std::vector<std::byte> bytes(static_cast<std::size_t>(reader->size()));
                    if (!reader->read(0, bytes, &error)) {
                        return false;
                    }
                    const auto [iterator, inserted] =
                        prefabCache->try_emplace(std::string(address));
                    if (inserted) {
                        iterator->second = std::make_shared<hbn::scene::Prefab>();
                        if (!hbn::scene::Prefab::decode(bytes, *iterator->second, &error) ||
                            !iterator->second->valid()) {
                            prefabCache->erase(iterator);
                            return false;
                        }
                    }
                    const std::shared_ptr<hbn::scene::Prefab>& prefab = iterator->second;
                    hbn::LocalTransform transform;
                    transform.position = position;
                    transform.rotation = rotation;
                    transform.scale = scale;
                    const hbn::PersistentId effectiveParent =
                        parent.valid() && world->lookup(parent) != entt::null ? parent
                                                                              : hbn::PersistentId{};
                    return prefab->instantiateDeferred(*world, world->commands(), effectiveParent,
                                                       transform, &error, nullptr, &root);
                };
        }
    }

    if (services.assets != nullptr) {
        const auto handles = std::make_shared<
            std::unordered_map<std::string, hbn::asset::AssetHandle>>();
        bindings.assetOp = [assets = services.assets,
                            handles](const hbn::script::ScriptAssetOperation operation,
                                     const std::string_view address, hbn::asset::AssetGuid& guid,
                                     int& state) {
            const auto info = assets->find(address);
            if (!info.has_value()) {
                return false;
            }
            guid = info->guid;
            if (operation == hbn::script::ScriptAssetOperation::Resolve) {
                state = 0;
                return true;
            }
            const std::string key(address);
            auto found = handles->find(key);
            if (operation == hbn::script::ScriptAssetOperation::Preload &&
                found == handles->end()) {
                const hbn::asset::AssetHandle handle = assets->loadAsync(address);
                if (!handle.valid()) {
                    return false;
                }
                found = handles->emplace(key, handle).first;
            }
            if (found == handles->end()) {
                return false;
            }
            state = static_cast<int>(assets->state(found->second));
            return true;
        };
    }

#if defined(HBN_SESSION_HAS_LOCALIZATION)
    if (services.localization != nullptr) {
        bindings.l10n = [text = services.localization, runtime = services.localizationRuntime,
                         ui = services.ui](const hbn::script::ScriptL10nOperation operation,
                                           const std::string_view input, std::string& output) {
            switch (operation) {
            case hbn::script::ScriptL10nOperation::Locale:
                output = std::string(text->locale());
                return true;
            case hbn::script::ScriptL10nOperation::SetLocale: {
                std::string error;
                const bool applied = runtime != nullptr ? runtime->setLocale(input, &error)
                                                        : text->setLocale(input, &error);
                if (!applied) {
                    return false;
                }
                if (runtime == nullptr && ui != nullptr) {
                    ui->refreshLocalization();
                }
                output = std::string(text->locale());
                return true;
            }
            case hbn::script::ScriptL10nOperation::Translate:
                output = text->translate(input);
                return true;
            default:
                return false;
            }
        };
    }
#else
    (void)services.localization;
    (void)services.localizationRuntime;
#endif

#if defined(HBN_SESSION_HAS_AUDIO)
    if (services.audio != nullptr) {
        auto clipFor = [audio = services.audio, assets = services.assets](
                           const std::string_view clip) -> hbn::audio::AudioClipId {
            const hbn::audio::AudioClipId existing = audio->findClip(clip);
            if (existing != 0 || assets == nullptr) {
                return existing;
            }
            std::string error;
            return audio->loadWav(*assets, clip, &error);
        };
        bindings.audioPlay = [audio = services.audio, clipFor](const std::string_view clip,
                                                              const bool loop) {
            const hbn::audio::AudioClipId clipId = clipFor(clip);
            if (clipId == 0) {
                return false;
            }
            hbn::audio::AudioPlayRequest request;
            request.clip = clipId;
            request.loop = loop;
            request.spatial = false;
            return audio->play(request) != 0;
        };
        bindings.audioPlayEx = [audio = services.audio, clipFor](
                                   const hbn::script::ScriptAudioPlayExRequest& request) {
            const hbn::audio::AudioClipId clipId = clipFor(request.clip);
            if (clipId == 0) {
                return std::uint32_t{0};
            }
            hbn::audio::AudioPlayRequest play;
            play.clip = clipId;
            play.loop = request.loop;
            play.spatial = request.spatial;
            play.volume = request.volume;
            play.position = request.position;
            return static_cast<std::uint32_t>(audio->play(play));
        };
        bindings.audioVoiceOp = [audio = services.audio](const std::uint32_t voice,
                                                         const std::uint32_t operation,
                                                         const float a, const float b,
                                                         const float c) {
            switch (operation) {
            case 0:
                audio->stop(voice, std::max(0.0F, a));
                return true;
            case 3:
                audio->setVoiceVolume(voice, a);
                return true;
            case 4:
                audio->setVoicePitch(voice, a);
                return true;
            case 5:
                audio->setVoicePosition(voice, hbn::Vec3{a, b, c});
                return true;
            case 6:
                audio->setVoiceSpatial(voice, a != 0.0F);
                return true;
            default:
                return false;
            }
        };
        bindings.audioBusGain = [audio = services.audio](const std::uint32_t bus,
                                                         const float gain) {
            if (bus > static_cast<std::uint32_t>(hbn::AudioBus::Voice)) {
                return false;
            }
            audio->setBusGain(static_cast<hbn::AudioBus>(bus), gain);
            return true;
        };
        bindings.audioListener = [audio = services.audio](const hbn::Vec3 position,
                                                           const hbn::Quat rotation) {
            audio->setListener(position, rotation);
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
        hbn::script::ScriptUiDocumentCallbacks& uiDocuments = bindings.uiDocuments;
        uiDocuments.loadDocument = [ui = services.ui](const std::string_view path, const bool show,
                                                      std::uint32_t& document) {
            std::string error;
            document = ui->loadDocument(path, show, &error);
            return document != 0;
        };
        uiDocuments.loadDocumentFromMemory =
            [ui = services.ui](const std::string_view rml, const std::string_view source,
                               const bool show, std::uint32_t& document) {
                std::string error;
                document = ui->loadDocumentFromMemory(rml, source, show, &error);
                return document != 0;
            };
        uiDocuments.unloadDocument = [ui = services.ui](const std::uint32_t document) {
            ui->unloadDocument(document);
        };
        uiDocuments.findDocument = [ui = services.ui](const std::string_view path,
                                                      std::uint32_t& document) {
            document = ui->findDocument(path);
            return document != 0;
        };
        uiDocuments.documentCount = [ui = services.ui] { return ui->documentCount(); };
        uiDocuments.documentAt = [ui = services.ui](const std::size_t index,
                                                    std::uint32_t& document) {
            document = ui->documentAt(index);
            return document != 0;
        };
        uiDocuments.elementExists = [ui = services.ui](const std::uint32_t document,
                                                       const std::string_view elementId) {
            return ui->elementExists(document, elementId);
        };
        uiDocuments.getText = [ui = services.ui](const std::uint32_t document,
                                                 const std::string_view elementId,
                                                 std::string& text) {
            if (!ui->elementExists(document, elementId)) {
                return false;
            }
            text = ui->text(document, elementId);
            return true;
        };
        uiDocuments.setValue = [ui = services.ui](const std::uint32_t document,
                                                  const std::string_view elementId,
                                                  const std::string_view value) {
            return ui->setValue(document, elementId, value);
        };
        uiDocuments.getValue = [ui = services.ui](const std::uint32_t document,
                                                  const std::string_view elementId,
                                                  std::string& value) {
            if (!ui->elementExists(document, elementId)) {
                return false;
            }
            value = ui->value(document, elementId);
            return true;
        };
        uiDocuments.setStyle =
            [ui = services.ui](const std::uint32_t document, const std::string_view elementId,
                               const std::string_view property, const std::string_view value) {
                return ui->setStyle(document, elementId, property, value);
            };
        uiDocuments.bindData = [ui = services.ui](const std::string_view name,
                                                  const std::string_view value) {
            return ui->bindData(name, std::string(value));
        };
        uiDocuments.setData = [ui = services.ui](const std::string_view name,
                                                 const std::string_view value) {
            return ui->setData(name, std::string(value));
        };
        uiDocuments.getData = [ui = services.ui](const std::string_view name, std::string& value) {
            value = ui->data(name);
            return true;
        };
        uiDocuments.captureState = [ui = services.ui](const int query, int& value) {
            switch (query) {
            case 0:
                value = ui->capturesPointer() ? 1 : 0;
                return true;
            case 1:
                value = ui->capturesKeyboard() ? 1 : 0;
                return true;
            case 2:
                value = ui->capturesText() ? 1 : 0;
                return true;
            case 3:
                value = ui->pointerOverUi() ? 1 : 0;
                return true;
            default:
                return false;
            }
        };
        uiDocuments.documentValid = [ui = services.ui](const std::uint32_t document) {
            return ui->documentExists(document);
        };
        uiDocuments.documentVisible = [ui = services.ui](const std::uint32_t document,
                                                         bool& visible) {
            return ui->documentVisible(document, visible);
        };
        uiDocuments.documentSetText = [ui = services.ui](const std::uint32_t document,
                                                         const std::string_view elementId,
                                                         const std::string_view text) {
            if (!ui->elementExists(document, elementId)) {
                return false;
            }
            ui->setText(document, elementId, text);
            return true;
        };
        uiDocuments.documentSetVisible = [ui = services.ui](const std::uint32_t document,
                                                            const bool visible) {
            if (!ui->documentExists(document)) {
                return false;
            }
            ui->setVisible(document, visible);
            return true;
        };
        auto uiEvents = std::make_shared<std::deque<hbn::script::ScriptUiEvent>>();
        uiDocuments.subscribe = [ui = services.ui, uiEvents](
                                    const std::uint32_t document, const std::string_view elementId,
                                    const int kind, const int subscriptionId) {
            return ui->subscribeEvent(
                document, elementId, kind, subscriptionId,
                [uiEvents, subscriptionId](std::string element, std::string value) {
                    uiEvents->push_back({subscriptionId, std::move(element), std::move(value)});
                });
        };
        uiDocuments.unsubscribe = [ui = services.ui](const std::uint32_t document,
                                                     const int subscriptionId) {
            return ui->unsubscribeEvent(document, subscriptionId);
        };
        uiDocuments.pollEvent = [uiEvents](hbn::script::ScriptUiEvent& event) {
            if (uiEvents->empty()) {
                return false;
            }
            event = std::move(uiEvents->front());
            uiEvents->pop_front();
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

    if (services.world != nullptr && services.animators != nullptr) {
        bindings.animatorParameter =
            [world = services.world, animators = services.animators](
                const hbn::PersistentId entity,
                const hbn::script::ScriptAnimatorParameterOperation operation,
                const std::string_view name, const float value, float& result) {
                switch (operation) {
                case hbn::script::ScriptAnimatorParameterOperation::SetFloat:
                    return animators->setParameterFloat(*world, entity, name, value);
                case hbn::script::ScriptAnimatorParameterOperation::SetBool:
                    return animators->setParameterBool(*world, entity, name, value > 0.5F);
                case hbn::script::ScriptAnimatorParameterOperation::SetTrigger:
                    return animators->setTrigger(*world, entity, name);
                case hbn::script::ScriptAnimatorParameterOperation::ResetTrigger:
                    return animators->resetTrigger(*world, entity, name);
                case hbn::script::ScriptAnimatorParameterOperation::GetFloat:
                    return animators->tryGetParameterFloat(*world, entity, name, result);
                case hbn::script::ScriptAnimatorParameterOperation::GetBool: {
                    bool boolValue = false;
                    if (!animators->tryGetParameterBool(*world, entity, name, boolValue)) {
                        return false;
                    }
                    result = boolValue ? 1.0F : 0.0F;
                    return true;
                }
                }
                return false;
            };
    }

    if (services.world != nullptr && services.animators != nullptr) {
        bindings.animatorLayerState = [world = services.world, animators = services.animators](
                                          const hbn::PersistentId entity, const int layer,
                                          hbn::script::ScriptAnimatorLayerState& state) {
            hbn::scene::AnimatorLayerState value;
            if (!animators->tryGetLayerState(*world, entity, layer, value)) {
                return false;
            }
            state.clipIndex = value.clipIndex;
            state.time = value.time;
            state.speed = value.speed;
            state.weight = value.weight;
            state.targetWeight = value.targetWeight;
            state.additive = value.additive;
            return true;
        };
    }

    if (services.world != nullptr) {
        hbn::World* world = services.world;
        hbn::scene::AnimatorSystem* animators = services.animators;
        hbn::asset::AssetService* assets = services.assets;
        auto playerFor = [world](const hbn::PersistentId entity) -> hbn::AnimationPlayer* {
            const entt::entity handle = world->lookup(entity);
            return handle != entt::null ? world->registry().try_get<hbn::AnimationPlayer>(handle)
                                        : nullptr;
        };
        auto durationFor = [animators](const hbn::AnimationPlayer& player, const int index) {
            if (animators == nullptr || index < 0 ||
                static_cast<std::size_t>(index) >= player.clips.size()) {
                return 0.0F;
            }
            float duration = 0.0F;
            return animators->tryGetClipDuration(player.clips[static_cast<std::size_t>(index)],
                                                 duration)
                       ? duration
                       : 0.0F;
        };
        auto layerFor = [](hbn::AnimationPlayer& player, const int layer) -> hbn::AnimationLayer* {
            if (layer <= 0 || static_cast<std::size_t>(layer - 1) >= player.layers.size()) {
                return nullptr;
            }
            return &player.layers[static_cast<std::size_t>(layer - 1)];
        };

        bindings.animatorGetState = [world, playerFor, durationFor,
                                     animators](const hbn::PersistentId entity,
                                                hbn::script::ScriptAnimatorState& state) {
            hbn::AnimationPlayer* player = playerFor(entity);
            if (player == nullptr) {
                return false;
            }
            const entt::entity handle = world->lookup(entity);
            state.clipIndex = player->clipIndex;
            state.time = player->time;
            state.speed = player->speed;
            state.playing = player->playing;
            state.applyRootMotion = player->applyRootMotion;
            state.layerCount = 1 + static_cast<int>(player->layers.size());
            const float duration = durationFor(*player, player->clipIndex);
            state.normalizedTime = duration > 0.0F ? player->time / duration : 0.0F;
            if (const auto* machine = world->registry().try_get<hbn::AnimationStateMachine>(handle);
                machine != nullptr) {
                state.stateMachineState = machine->state;
                state.stateMachineEnabled = machine->enabled;
            }
            if (const auto* tree = world->registry().try_get<hbn::AnimationBlendTree>(handle);
                tree != nullptr) {
                state.blendTreeEnabled = tree->enabled;
                state.blendTreeX = tree->parameterX;
                state.blendTreeY = tree->parameterY;
            }
            if (const auto* controller =
                    world->registry().try_get<hbn::CharacterController>(handle);
                controller != nullptr) {
                state.rootMotionTranslation = controller->rootMotionTranslation;
                state.rootMotionRotation = controller->rootMotionRotation;
                state.rootMotionValid = controller->hasRootMotion;
            }
            if (animators != nullptr) {
                state.lastIKIssue = static_cast<int>(animators->stats().lastIKIssue);
            }
            return true;
        };

        bindings.animatorOp = [world, playerFor, durationFor, layerFor,
                               assets](const hbn::PersistentId entity,
                                       const hbn::script::ScriptAnimatorOperation operation,
                                       const float a, const float b, const std::string_view text) {
            hbn::AnimationPlayer* player = playerFor(entity);
            if (player == nullptr) {
                return false;
            }
            auto playIndex = [player, &durationFor](const int index, const float fade,
                                                    const bool resetTime) {
                if (index < 0 || static_cast<std::size_t>(index) >= player->clips.size()) {
                    return false;
                }
                player->clipIndex = index;
                if (resetTime) {
                    player->time = 0.0F;
                } else if (const float duration = durationFor(*player, index); duration > 0.0F) {
                    player->time = std::min(player->time, duration);
                }
                player->playing = true;
                player->fadeDuration = std::max(0.0F, fade);
                player->fadeMode = hbn::AnimationFadeMode::FixedSpeed;
                player->fadeCurve = nullptr;
                return true;
            };
            switch (operation) {
            case hbn::script::ScriptAnimatorOperation::PlayIndex:
                return playIndex(static_cast<int>(a), b, true);
            case hbn::script::ScriptAnimatorOperation::CrossFadeIndex:
                return playIndex(static_cast<int>(a), b, false);
            case hbn::script::ScriptAnimatorOperation::Stop:
                player->playing = false;
                player->time = 0.0F;
                return true;
            case hbn::script::ScriptAnimatorOperation::Pause:
                player->playing = false;
                return true;
            case hbn::script::ScriptAnimatorOperation::Resume:
                player->playing = true;
                return true;
            case hbn::script::ScriptAnimatorOperation::SetTime: {
                float duration = durationFor(*player, player->clipIndex);
                player->time = duration > 0.0F ? std::clamp(a, 0.0F, duration) : std::max(0.0F, a);
                return true;
            }
            case hbn::script::ScriptAnimatorOperation::SetSpeed:
                if (!std::isfinite(a)) {
                    return false;
                }
                player->speed = a;
                return true;
            case hbn::script::ScriptAnimatorOperation::SetApplyRootMotion:
                player->applyRootMotion = a != 0.0F;
                return true;
            case hbn::script::ScriptAnimatorOperation::SetPlaying:
                player->playing = a != 0.0F;
                return true;
            case hbn::script::ScriptAnimatorOperation::SetLayerWeight: {
                hbn::AnimationLayer* layer = layerFor(*player, static_cast<int>(a));
                if (layer == nullptr) {
                    return false;
                }
                layer->weight = std::clamp(b, 0.0F, 1.0F);
                return true;
            }
            case hbn::script::ScriptAnimatorOperation::SetLayerTargetWeight: {
                hbn::AnimationLayer* layer = layerFor(*player, static_cast<int>(a));
                if (layer == nullptr) {
                    return false;
                }
                layer->targetWeight = std::clamp(b, 0.0F, 1.0F);
                return true;
            }
            case hbn::script::ScriptAnimatorOperation::SetLayerSpeed: {
                if (!std::isfinite(b)) {
                    return false;
                }
                if (static_cast<int>(a) == 0) {
                    player->speed = b;
                    return true;
                }
                hbn::AnimationLayer* layer = layerFor(*player, static_cast<int>(a));
                if (layer == nullptr) {
                    return false;
                }
                layer->speed = b;
                return true;
            }
            case hbn::script::ScriptAnimatorOperation::SetLayerClip: {
                const int index = static_cast<int>(b);
                if (index < 0 || static_cast<std::size_t>(index) >= player->clips.size()) {
                    return false;
                }
                if (static_cast<int>(a) == 0) {
                    player->clipIndex = index;
                    return true;
                }
                hbn::AnimationLayer* layer = layerFor(*player, static_cast<int>(a));
                if (layer == nullptr) {
                    return false;
                }
                layer->clipIndex = index;
                return true;
            }
            case hbn::script::ScriptAnimatorOperation::SetLayerTime: {
                if (static_cast<int>(a) == 0) {
                    const float duration = durationFor(*player, player->clipIndex);
                    player->time =
                        duration > 0.0F ? std::clamp(b, 0.0F, duration) : std::max(0.0F, b);
                    return true;
                }
                hbn::AnimationLayer* layer = layerFor(*player, static_cast<int>(a));
                if (layer == nullptr) {
                    return false;
                }
                const float duration = durationFor(*player, layer->clipIndex);
                layer->time = duration > 0.0F ? std::clamp(b, 0.0F, duration) : std::max(0.0F, b);
                return true;
            }
            case hbn::script::ScriptAnimatorOperation::SetStateMachineState: {
                const int stateIndex = static_cast<int>(a);
                const entt::entity handle = world->lookup(entity);
                auto* machine = handle != entt::null
                                    ? world->registry().try_get<hbn::AnimationStateMachine>(handle)
                                    : nullptr;
                if (machine == nullptr || stateIndex < 0) {
                    return false;
                }
                bool known = stateIndex == 0;
                for (const hbn::AnimationStateTransition& transition : machine->transitions) {
                    known = known || transition.from == stateIndex || transition.to == stateIndex;
                }
                if (!known) {
                    return false;
                }
                machine->state = stateIndex;
                player->time = 0.0F;
                player->playing = true;
                return true;
            }
            case hbn::script::ScriptAnimatorOperation::SetStateMachineEnabled: {
                const entt::entity handle = world->lookup(entity);
                auto* machine = handle != entt::null
                                    ? world->registry().try_get<hbn::AnimationStateMachine>(handle)
                                    : nullptr;
                if (machine == nullptr) {
                    return false;
                }
                machine->enabled = a != 0.0F;
                return true;
            }
            case hbn::script::ScriptAnimatorOperation::SetBlendTreeParameterX:
            case hbn::script::ScriptAnimatorOperation::SetBlendTreeParameterY: {
                if (!std::isfinite(a)) {
                    return false;
                }
                const entt::entity handle = world->lookup(entity);
                auto* tree = handle != entt::null
                                 ? world->registry().try_get<hbn::AnimationBlendTree>(handle)
                                 : nullptr;
                if (tree == nullptr) {
                    return false;
                }
                if (operation == hbn::script::ScriptAnimatorOperation::SetBlendTreeParameterX) {
                    tree->parameterX = a;
                } else {
                    tree->parameterY = a;
                }
                return true;
            }
            case hbn::script::ScriptAnimatorOperation::SetBlendTreeEnabled: {
                const entt::entity handle = world->lookup(entity);
                auto* tree = handle != entt::null
                                 ? world->registry().try_get<hbn::AnimationBlendTree>(handle)
                                 : nullptr;
                if (tree == nullptr) {
                    return false;
                }
                tree->enabled = a != 0.0F;
                return true;
            }
            case hbn::script::ScriptAnimatorOperation::PlayAddress: {
                if (assets == nullptr || text.empty()) {
                    return false;
                }
                const auto info = assets->find(text);
                if (!info.has_value()) {
                    return false;
                }
                for (std::size_t index = 0; index < player->clips.size(); ++index) {
                    if (player->clips[index] == info->guid) {
                        return playIndex(static_cast<int>(index), b, true);
                    }
                }
                return false;
            }
            }
            return false;
        };

        bindings.animatorClipCount = [playerFor](const hbn::PersistentId entity) {
            const hbn::AnimationPlayer* player = playerFor(entity);
            return player != nullptr ? player->clips.size() : std::size_t{0};
        };
        bindings.animatorGetClip = [playerFor](const hbn::PersistentId entity, const int index,
                                               hbn::script::ScriptAnimatorClipGuid& clip) {
            const hbn::AnimationPlayer* player = playerFor(entity);
            if (player == nullptr || index < 0 ||
                static_cast<std::size_t>(index) >= player->clips.size()) {
                return false;
            }
            std::copy(player->clips[static_cast<std::size_t>(index)].bytes.begin(),
                      player->clips[static_cast<std::size_t>(index)].bytes.end(), clip.bytes);
            return true;
        };
        bindings.animatorClipDuration = [playerFor, durationFor](const hbn::PersistentId entity,
                                                                 const int index, float& seconds) {
            const hbn::AnimationPlayer* player = playerFor(entity);
            if (player == nullptr || index < 0 ||
                static_cast<std::size_t>(index) >= player->clips.size()) {
                return false;
            }
            const float duration = durationFor(*player, index);
            seconds = duration;
            return duration > 0.0F;
        };

        bindings.animatorMorph = [world](const hbn::PersistentId entity,
                                          const hbn::script::ScriptAnimatorMorphOperation operation,
                                          const int index, const float value, float& result) {
            const entt::entity handle = world->lookup(entity);
            auto* morph = handle != entt::null ? world->registry().try_get<hbn::MorphWeights>(handle)
                                               : nullptr;
            if (morph == nullptr) {
                return false;
            }
            if (operation == hbn::script::ScriptAnimatorMorphOperation::Count) {
                result = static_cast<float>(morph->weights.size());
                return true;
            }
            if (index < 0 || static_cast<std::size_t>(index) >= morph->weights.size()) {
                return false;
            }
            if (operation == hbn::script::ScriptAnimatorMorphOperation::Get) {
                result = morph->weights[static_cast<std::size_t>(index)];
                return true;
            }
            if (operation == hbn::script::ScriptAnimatorMorphOperation::Set) {
                if (!std::isfinite(value)) {
                    return false;
                }
                morph->weights[static_cast<std::size_t>(index)] = value;
                result = value;
                return true;
            }
            return false;
        };

        bindings.animatorIK = [world](const hbn::PersistentId entity,
                                       const hbn::script::ScriptAnimatorIK& target) {
            const entt::entity handle = world->lookup(entity);
            if (handle == entt::null) {
                return false;
            }
            auto applyTarget = [&target](hbn::AnimationIKTarget& output) {
                output.space = target.space == 0 ? hbn::AnimationIKSpace::World
                                                 : hbn::AnimationIKSpace::Entity;
                output.entity = target.target;
                output.position = target.position;
                output.rotation = target.rotation;
                output.positionWeight = std::clamp(target.positionWeight, 0.0F, 1.0F);
                output.rotationWeight = std::clamp(target.rotationWeight, 0.0F, 1.0F);
            };
            if (target.kind == 0) {
                auto* foot = world->registry().try_get<hbn::AnimationFootIK>(handle);
                if (foot == nullptr) {
                    return false;
                }
                foot->enabled = target.enabled;
                foot->weight = std::clamp(target.weight, 0.0F, 1.0F);
                applyTarget(target.side == 0 ? foot->left : foot->right);
                return true;
            }
            if (target.kind == 1) {
                auto* hand = world->registry().try_get<hbn::AnimationHandIK>(handle);
                if (hand == nullptr) {
                    return false;
                }
                hand->enabled = target.enabled;
                hand->weight = std::clamp(target.weight, 0.0F, 1.0F);
                applyTarget(target.side == 0 ? hand->left : hand->right);
                return true;
            }
            if (target.kind == 2) {
                auto* lookAt = world->registry().try_get<hbn::AnimationLookAtIK>(handle);
                if (lookAt == nullptr) {
                    return false;
                }
                lookAt->enabled = target.enabled;
                applyTarget(lookAt->target);
                return true;
            }
            return false;
        };
    }

    bindings.loadScene = services.loadScene;
    bindings.sceneSave = services.sceneSave;
    bindings.sceneRequest = services.sceneRequest;
    bindings.sceneStatus = services.sceneStatus;
    if (services.input != nullptr) {
        bindings.inputQuery = makeScriptInputQueryCallback(*services.input, services.ui);
    }
    return bindings;
}

hbn::script::ScriptInputQueryCallback makeScriptInputQueryCallback(hbn::InputService& input,
                                                                   hbn::ui::UiService* ui) {
    return [&input, ui](const hbn::script::ScriptInputQueryOperation operation,
                        const std::string_view name, const std::uint32_t index,
                        hbn::script::ScriptInputQueryResult& result) {
        result = {};
        switch (operation) {
        case hbn::script::ScriptInputQueryOperation::Action: {
            const hbn::InputActionHandle handle = input.findAction(name);
            if (!handle) {
                return false;
            }
            const hbn::InputActionState state = input.action(handle);
            result.available = state.available;
            result.pressed = state.pressed;
            result.held = state.held;
            result.released = state.released;
            result.value = state.value;
            result.axis = {state.axis.x, state.axis.y};
            return true;
        }
        case hbn::script::ScriptInputQueryOperation::Mouse: {
            const hbn::InputMouseState state = input.mouse();
            result.available = state.available;
            result.position = {state.position.x, state.position.y};
            result.delta = {state.delta.x, state.delta.y};
            result.wheel = state.wheelY;
            return true;
        }
        case hbn::script::ScriptInputQueryOperation::MouseButton: {
            if (index >= hbn::kInputMouseButtonCount) {
                return false;
            }
            const hbn::InputMouseState state = input.mouse();
            result.available = state.available;
            result.held = state.down[index];
            result.pressed = state.pressed[index];
            result.released = state.released[index];
            return true;
        }
        case hbn::script::ScriptInputQueryOperation::Key: {
            if (index >= static_cast<std::uint32_t>(hbn::InputKey::Count)) {
                return false;
            }
            const auto key = static_cast<hbn::InputKey>(index);
            result.available = input.keyboard().available;
            result.held = input.keyDown(key);
            result.pressed = input.keyPressed(key);
            result.released = input.keyReleased(key);
            return true;
        }
        case hbn::script::ScriptInputQueryOperation::GamepadAxis: {
            if (index >= hbn::kInputGamepadAxisCount) {
                return false;
            }
            const hbn::InputGamepadState state = input.gamepad();
            result.available = state.available;
            result.value = state.axes[index];
            return true;
        }
        case hbn::script::ScriptInputQueryOperation::GamepadButton: {
            if (index >= hbn::kInputGamepadButtonCount) {
                return false;
            }
            const hbn::InputGamepadState state = input.gamepad();
            result.available = state.available;
            result.held = state.down[index];
            result.pressed = state.pressed[index];
            result.released = state.released[index];
            return true;
        }
        case hbn::script::ScriptInputQueryOperation::UiCapture:
            result.uiCapturesPointer = input.uiCapturesPointer();
            result.uiCapturesKeyboard = input.uiCapturesKeyboard();
            result.uiCapturesText = input.uiCapturesText();
            result.focused = input.focused();
#if defined(HBN_SESSION_HAS_UI)
            result.pointerOverUi = ui != nullptr && ui->pointerOverUi();
#else
            (void)ui;
#endif
            return true;
        }
        return false;
    };
}

} // namespace hbn::session
