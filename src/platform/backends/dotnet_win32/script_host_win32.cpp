#include "generated_components.hpp"
#include "script_host.hpp"

#include <hbn/core/log.hpp>
#include <hbn/scene/ai_components.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/vfx_c_api.hpp>
#include <hbn/scene/vfx_components.hpp>
#include <hbn/scene/video_c_api.hpp>
#include <hbn/scene/video_components.hpp>
#include <hbn/script_csharp/property_bag.hpp>
#include <hbn/script_csharp/script_component.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#define NETHOST_USE_AS_STATIC 1
#include <coreclr_delegates.h>
#include <hostfxr.h>
#include <nethost.h>

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace hbn::script::detail {
namespace {

constexpr char kScriptBootstrapType[] = "Hobi.Scripting.Bootstrap, Hobi.Scripting";

HMODULE g_hostfxr = nullptr;
hbn::World* g_world = nullptr;
hbn::script::PropertyBag g_stateBag;
hbn::script::ScriptInputState g_input;
hbn::script::ScriptInputQueryCallback g_inputQuery;
std::function<bool(std::string_view, std::string*)> g_sceneLoader;
hbn::script::ScriptSceneRequestCallback g_sceneRequest;
hbn::script::ScriptSceneStatusCallback g_sceneStatus;
hbn::script::ScriptAnimatorParameterCallback g_animatorParameter;
hbn::script::ScriptAnimatorLayerStateCallback g_animatorLayerState;
hbn::script::ScriptAnimatorGetStateCallback g_animatorGetState;
hbn::script::ScriptAnimatorOpCallback g_animatorOp;
hbn::script::ScriptAnimatorClipCountCallback g_animatorClipCount;
hbn::script::ScriptAnimatorGetClipCallback g_animatorGetClip;
hbn::script::ScriptAnimatorClipDurationCallback g_animatorClipDuration;
hbn::script::ScriptAnimatorMorphCallback g_animatorMorph;
hbn::script::ScriptAnimatorIKCallback g_animatorIK;
std::function<bool(std::string_view)> g_assetExists;
hbn::script::ScriptAssetVariantCallbacks g_assetVariants;
std::function<bool(std::string_view, bool)> g_audioPlay;
hbn::script::ScriptAudioPlayExCallback g_audioPlayEx;
hbn::script::ScriptAudioVoiceOpCallback g_audioVoiceOp;
hbn::script::ScriptAudioBusGainCallback g_audioBusGain;
hbn::script::ScriptAudioListenerCallback g_audioListener;
hbn::script::ScriptAssetOpCallback g_assetOp;
hbn::script::ScriptL10nCallback g_l10n;
std::function<bool(std::string_view)> g_sceneSave;
ScriptEntityCreateCallback g_entityCreate;
ScriptComponentAddCallback g_componentAdd;
ScriptComponentRemoveCallback g_componentRemove;
ScriptEntityNameGetCallback g_entityNameGet;
ScriptEntityNameSetCallback g_entityNameSet;
ScriptEntityFindByNameCallback g_entityFindByName;
ScriptComponentCountCallback g_componentCount;
ScriptComponentQueryCallback g_componentQuery;
ScriptEntityParentGetCallback g_entityParentGet;
ScriptEntityParentSetCallback g_entityParentSet;
ScriptEntityChildrenGetCallback g_entityChildrenGet;
ScriptAttachCallback g_scriptAttach;
ScriptDetachCallback g_scriptDetach;
ScriptPrefabExistsCallback g_prefabExists;
ScriptPrefabInstantiateCallback g_prefabInstantiate;
hbn::script::ScriptVideoStatusCallback g_videoStatus;
std::function<bool(std::string_view, std::string_view)> g_uiSetText;
std::function<bool(std::string_view, bool)> g_uiSetVisible;
hbn::script::ScriptUiDocumentCallbacks g_uiDocuments;
hbn::script::ScriptPhysicsRaycastCallback g_physicsRaycast;
hbn::script::ScriptPhysicsApplyCallback g_physicsApply;
hbn::script::ScriptPhysicsVelocityCallback g_physicsVelocity;
hbn::script::ScriptPhysics2DRaycastCallback g_physics2DRaycast;
hbn::script::ScriptPhysics2DApplyCallback g_physics2DApply;
hbn::script::ScriptPhysics2DApplyV2Callback g_physics2DApplyV2;
hbn::script::ScriptPhysics2DOverlapCallback g_physics2DOverlap;
hbn::script::ScriptPhysics2DVelocityCallback g_physics2DVelocity;
hbn::script::ScriptPhysics2DAngularVelocityCallback g_physics2DAngularVelocity;
hbn::script::ScriptPhysics2DLayerCollisionCallback g_physics2DLayerCollision;
hbn::script::ScriptPhysics2DLayerCollisionQueryCallback g_physics2DLayerCollisionQuery;
hbn::script::ScriptPhysics2DVehicleCallback g_physics2DVehicle;
hbn::script::ScriptPhysics2DJointCallback g_physics2DJoint;
hbn::script::ScriptPhysics2DContactCountCallback g_physics2DContactCount;
hbn::script::ScriptPhysics2DContactCallback g_physics2DContact;
hbn::script::ScriptPhysics2DContactEventCountCallback g_physics2DContactEventCount;
hbn::script::ScriptPhysics2DContactEventCallback g_physics2DContactEvent;
hbn::script::ScriptPhysics2DCharacterCallback g_physics2DCharacter;
hbn::script::ScriptJointCallback g_joint;
hbn::script::ScriptCharacterCallback g_character;
hbn::script::ScriptRagdollCallback g_ragdoll;
hbn::script::ScriptVehicleCallback g_vehicle;
hbn::script::ScriptBehaviorTreeCallbacks g_behaviorTree;
hbn::script::ScriptNavCallbacks g_nav;
hbn::script::ScriptDebugDrawCallback g_debugDraw;
std::uint64_t g_stateEntity = 0;

int getTransformBridge(const std::uint64_t entity, float* position, float* rotation, float* scale) {
    if (g_world == nullptr || position == nullptr || rotation == nullptr || scale == nullptr) {
        return 0;
    }
    const entt::entity handle = g_world->lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return 0;
    }
    const auto* transform = g_world->registry().try_get<hbn::LocalTransform>(handle);
    if (transform == nullptr) {
        return 0;
    }
    position[0] = transform->position.x;
    position[1] = transform->position.y;
    position[2] = transform->position.z;
    rotation[0] = transform->rotation.x;
    rotation[1] = transform->rotation.y;
    rotation[2] = transform->rotation.z;
    rotation[3] = transform->rotation.w;
    scale[0] = transform->scale.x;
    scale[1] = transform->scale.y;
    scale[2] = transform->scale.z;
    return 1;
}

int setTransformBridge(const std::uint64_t entity, const float* position, const float* rotation,
                       const float* scale) {
    if (g_world == nullptr || position == nullptr || rotation == nullptr || scale == nullptr) {
        return 0;
    }
    const entt::entity handle = g_world->lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return 0;
    }
    auto* transform = g_world->registry().try_get<hbn::LocalTransform>(handle);
    if (transform == nullptr) {
        return 0;
    }
    transform->position = hbn::Vec3{position[0], position[1], position[2]};
    transform->rotation = hbn::Quat{rotation[0], rotation[1], rotation[2], rotation[3]};
    transform->scale = hbn::Vec3{scale[0], scale[1], scale[2]};
    return 1;
}

int entityAliveBridge(const std::uint64_t entity) {
    if (g_world == nullptr) {
        return 0;
    }
    const entt::entity handle = g_world->lookup(hbn::PersistentId(entity));
    return handle != entt::null && g_world->registry().valid(handle) ? 1 : 0;
}

int destroyEntityBridge(const std::uint64_t entity) {
    if (g_world == nullptr || !entityAliveBridge(entity)) {
        return 0;
    }
    g_world->commands().destroy(hbn::PersistentId(entity));
    return 1;
}

int createEntityBridge(const std::uint8_t* name, const int nameLength, const std::uint64_t parent,
                       const float* position, const float* rotation, const float* scale,
                       std::uint64_t* outEntity) {
    if (g_world == nullptr || outEntity == nullptr || position == nullptr || rotation == nullptr ||
        scale == nullptr || nameLength < 0 || (nameLength > 0 && name == nullptr)) {
        return 0;
    }
    std::string entityName;
    if (nameLength > 0) {
        entityName.assign(reinterpret_cast<const char*>(name),
                          static_cast<std::size_t>(nameLength));
    }
    hbn::LocalTransform transform;
    transform.position = hbn::Vec3{position[0], position[1], position[2]};
    transform.rotation = hbn::Quat{rotation[0], rotation[1], rotation[2], rotation[3]};
    transform.scale = hbn::Vec3{scale[0], scale[1], scale[2]};
    const hbn::PersistentId id = g_world->commands().create(
        hbn::PersistentId(parent),
        [world = g_world, entityName = std::move(entityName), transform](entt::entity entity) {
            if (!entityName.empty()) {
                world->registry().emplace<hbn::Name>(entity, hbn::Name{entityName});
            }
            world->registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    *outEntity = id.value;
    return 1;
}

int componentHasBridge(const std::uint64_t entity, const std::uint32_t type) {
    if (g_world == nullptr) {
        return 0;
    }
    return hbn::script::generated::componentHas(
        *g_world, entity, static_cast<hbn::script::generated::ComponentType>(type));
}

int componentGetBridge(const std::uint64_t entity, const std::uint32_t type, std::uint8_t* data,
                       const int capacity) {
    if (g_world == nullptr || capacity < 0) {
        return 0;
    }
    return hbn::script::generated::componentGet(
        *g_world, entity, static_cast<hbn::script::generated::ComponentType>(type), data,
        static_cast<std::size_t>(capacity));
}

int componentSetBridge(const std::uint64_t entity, const std::uint32_t type,
                       const std::uint8_t* data, const int capacity) {
    if (g_world == nullptr || capacity < 0) {
        return 0;
    }
    return hbn::script::generated::componentSet(
        *g_world, entity, static_cast<hbn::script::generated::ComponentType>(type), data,
        static_cast<std::size_t>(capacity));
}

int componentAddBridge(const std::uint64_t entity, const std::uint32_t type,
                       const std::uint8_t* data, const int capacity) {
    if (g_world == nullptr || capacity < 0) {
        return 0;
    }
    return hbn::script::generated::componentAdd(
        *g_world, entity, static_cast<hbn::script::generated::ComponentType>(type), data,
        static_cast<std::size_t>(capacity));
}

int componentRemoveBridge(const std::uint64_t entity, const std::uint32_t type) {
    if (g_world == nullptr) {
        return 0;
    }
    return hbn::script::generated::componentRemove(
        *g_world, entity, static_cast<hbn::script::generated::ComponentType>(type));
}

int findEntityByNameBridge(const std::uint8_t* name, const int nameLength,
                           std::uint64_t* outEntity) {
    if (g_world == nullptr || outEntity == nullptr || nameLength < 0 ||
        (nameLength > 0 && name == nullptr)) {
        return 0;
    }
    const std::string_view target(reinterpret_cast<const char*>(name),
                                  static_cast<std::size_t>(nameLength));
    const auto view = g_world->registry().view<const hbn::Name>();
    for (const entt::entity handle : view) {
        const auto& entityName = view.get<hbn::Name>(handle);
        if (entityName.value != target) {
            continue;
        }
        const auto* id = g_world->registry().try_get<hbn::PersistentId>(handle);
        if (id != nullptr) {
            *outEntity = id->value;
            return 1;
        }
    }
    return 0;
}

int getEntityNameBridge(const std::uint64_t entity, std::uint8_t* buffer, const int capacity) {
    if (g_world == nullptr || capacity < 0) {
        return 0;
    }
    const entt::entity handle = g_world->lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return 0;
    }
    const auto* name = g_world->registry().try_get<hbn::Name>(handle);
    if (name == nullptr || name->value.empty()) {
        return 0;
    }
    const int length = static_cast<int>(name->value.size());
    if (buffer == nullptr || capacity == 0) {
        return length;
    }
    const std::size_t count =
        std::min<std::size_t>(name->value.size(), static_cast<std::size_t>(capacity));
    std::memcpy(buffer, name->value.data(), count);
    return length;
}

int setEntityNameBridge(const std::uint64_t entity, const std::uint8_t* name, const int length) {
    if (g_world == nullptr || length < 0 || (length > 0 && name == nullptr)) {
        return 0;
    }
    const entt::entity handle = g_world->lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return 0;
    }
    if (length == 0) {
        g_world->registry().remove<hbn::Name>(handle);
        return 1;
    }
    const std::string_view value(reinterpret_cast<const char*>(name),
                                 static_cast<std::size_t>(length));
    auto& component = g_world->registry().get_or_emplace<hbn::Name>(handle);
    component.value.assign(value);
    return 1;
}

int componentCountBridge(const std::uint32_t type) {
    if (g_world == nullptr) {
        return 0;
    }
    return static_cast<int>(hbn::script::generated::componentCount(
        *g_world, static_cast<hbn::script::generated::ComponentType>(type)));
}
int queryComponentBridge(const std::uint32_t type, std::uint64_t* outEntities, const int capacity) {
    if (g_world == nullptr || capacity < 0 || (capacity > 0 && outEntities == nullptr)) {
        return 0;
    }
    return static_cast<int>(hbn::script::generated::componentQuery(
        *g_world, static_cast<hbn::script::generated::ComponentType>(type), outEntities,
        static_cast<std::size_t>(capacity)));
}

hbn::Quat multiplyQuat(const hbn::Quat lhs, const hbn::Quat rhs) {
    hbn::Quat result;
    result.w = lhs.w * rhs.w - lhs.x * rhs.x - lhs.y * rhs.y - lhs.z * rhs.z;
    result.x = lhs.w * rhs.x + lhs.x * rhs.w + lhs.y * rhs.z - lhs.z * rhs.y;
    result.y = lhs.w * rhs.y - lhs.x * rhs.z + lhs.y * rhs.w + lhs.z * rhs.x;
    result.z = lhs.w * rhs.z + lhs.x * rhs.y - lhs.y * rhs.x + lhs.z * rhs.w;
    return result;
}

hbn::Quat conjugateQuat(const hbn::Quat value) {
    return hbn::Quat{-value.x, -value.y, -value.z, value.w};
}

hbn::Quat normalizeQuat(const hbn::Quat value) {
    const float length =
        std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z + value.w * value.w);
    if (length <= 1.0e-6F) {
        return hbn::Quat::identity();
    }
    return hbn::Quat{value.x / length, value.y / length, value.z / length, value.w / length};
}

hbn::Vec3 rotateVector(const hbn::Quat rotation, const hbn::Vec3 value) {
    const hbn::Vec3 axis{rotation.x, rotation.y, rotation.z};
    const hbn::Vec3 cross{
        axis.y * value.z - axis.z * value.y,
        axis.z * value.x - axis.x * value.z,
        axis.x * value.y - axis.y * value.x,
    };
    const hbn::Vec3 axisCross{
        axis.y * cross.z - axis.z * cross.y,
        axis.z * cross.x - axis.x * cross.z,
        axis.x * cross.y - axis.y * cross.x,
    };
    return hbn::Vec3{
        value.x + 2.0F * (rotation.w * cross.x + axisCross.x),
        value.y + 2.0F * (rotation.w * cross.y + axisCross.y),
        value.z + 2.0F * (rotation.w * cross.z + axisCross.z),
    };
}

struct WorldPose {
    hbn::Vec3 position{};
    hbn::Quat rotation = hbn::Quat::identity();
    hbn::Vec3 scale{1.0F, 1.0F, 1.0F};
};

bool resolveWorldPose(entt::registry& registry, const entt::entity entity, WorldPose& pose) {
    std::array<entt::entity, 128> chain{};
    std::size_t depth = 0;
    for (entt::entity cursor = entity; cursor != entt::null;) {
        if (!registry.valid(cursor) || depth >= chain.size()) {
            return false;
        }
        chain[depth++] = cursor;
        const auto* parent = registry.try_get<hbn::Parent>(cursor);
        cursor = parent != nullptr ? parent->value : entt::null;
    }
    pose = WorldPose{};
    for (std::size_t index = depth; index > 0; --index) {
        const auto* local = registry.try_get<hbn::LocalTransform>(chain[index - 1]);
        if (local == nullptr) {
            continue;
        }
        const hbn::Vec3 scaled{
            local->position.x * pose.scale.x,
            local->position.y * pose.scale.y,
            local->position.z * pose.scale.z,
        };
        const hbn::Vec3 offset = rotateVector(pose.rotation, scaled);
        pose.position = hbn::Vec3{
            pose.position.x + offset.x,
            pose.position.y + offset.y,
            pose.position.z + offset.z,
        };
        pose.rotation = normalizeQuat(multiplyQuat(pose.rotation, local->rotation));
        pose.scale = hbn::Vec3{
            pose.scale.x * local->scale.x,
            pose.scale.y * local->scale.y,
            pose.scale.z * local->scale.z,
        };
    }
    return true;
}

void preserveWorldTransform(entt::registry& registry, const entt::entity child,
                            const entt::entity parent) {
    auto* local = registry.try_get<hbn::LocalTransform>(child);
    if (local == nullptr) {
        return;
    }
    WorldPose childPose;
    WorldPose parentPose;
    if (!resolveWorldPose(registry, child, childPose)) {
        return;
    }
    if (parent != entt::null && !resolveWorldPose(registry, parent, parentPose)) {
        return;
    }
    const hbn::Quat inverseParent = conjugateQuat(parentPose.rotation);
    const hbn::Vec3 delta{
        childPose.position.x - parentPose.position.x,
        childPose.position.y - parentPose.position.y,
        childPose.position.z - parentPose.position.z,
    };
    hbn::Vec3 position = rotateVector(inverseParent, delta);
    const auto divide = [](const float value, const float scale) {
        return std::abs(scale) > 1.0e-6F ? value / scale : value;
    };
    position = hbn::Vec3{
        divide(position.x, parentPose.scale.x),
        divide(position.y, parentPose.scale.y),
        divide(position.z, parentPose.scale.z),
    };
    local->position = position;
    local->rotation = normalizeQuat(multiplyQuat(inverseParent, childPose.rotation));
    local->scale = hbn::Vec3{
        divide(childPose.scale.x, parentPose.scale.x),
        divide(childPose.scale.y, parentPose.scale.y),
        divide(childPose.scale.z, parentPose.scale.z),
    };
}

bool wouldCreateCycle(entt::registry& registry, const entt::entity child,
                      const entt::entity parent) {
    std::array<entt::entity, 128> visited{};
    std::size_t count = 0;
    for (entt::entity cursor = parent; cursor != entt::null;) {
        if (cursor == child || count >= visited.size()) {
            return true;
        }
        for (std::size_t index = 0; index < count; ++index) {
            if (visited[index] == cursor) {
                return true;
            }
        }
        visited[count++] = cursor;
        if (!registry.valid(cursor)) {
            return false;
        }
        const auto* previous = registry.try_get<hbn::Parent>(cursor);
        cursor = previous != nullptr ? previous->value : entt::null;
    }
    return false;
}

void removeChild(entt::registry& registry, const entt::entity parent, const entt::entity child) {
    if (parent == entt::null || !registry.valid(parent)) {
        return;
    }
    auto* children = registry.try_get<hbn::Children>(parent);
    if (children == nullptr) {
        return;
    }
    children->value.erase(std::remove(children->value.begin(), children->value.end(), child),
                          children->value.end());
}

void addChild(entt::registry& registry, const entt::entity parent, const entt::entity child) {
    auto& children = registry.get_or_emplace<hbn::Children>(parent);
    if (std::find(children.value.begin(), children.value.end(), child) == children.value.end()) {
        children.value.push_back(child);
    }
}

int setParentBridge(const std::uint64_t childId, const std::uint64_t parentId,
                    const int keepWorld) {
    if (g_world == nullptr || !hbn::PersistentId(childId).valid() || childId == parentId) {
        return 0;
    }
    const hbn::PersistentId child(childId);
    const hbn::PersistentId parent(parentId);
    const entt::entity childEntity = g_world->lookup(child);
    const entt::entity parentEntity = parent.valid() ? g_world->lookup(parent) : entt::null;
    if (childEntity != entt::null && parentEntity != entt::null &&
        wouldCreateCycle(g_world->registry(), childEntity, parentEntity)) {
        return 0;
    }
    hbn::World* world = g_world;
    world->commands().withComponent(
        child,
        [world, child, parent, keepWorld](entt::registry& registry, const entt::entity target) {
            if (!registry.valid(target)) {
                return;
            }
            entt::entity parentEntity = entt::null;
            if (parent.valid()) {
                parentEntity = world->lookup(parent);
                if (parentEntity == entt::null) {
                    return;
                }
            }
            if (wouldCreateCycle(registry, target, parentEntity)) {
                return;
            }
            const auto* previous = registry.try_get<hbn::Parent>(target);
            const entt::entity oldParent = previous != nullptr ? previous->value : entt::null;
            if (oldParent == parentEntity) {
                if (parentEntity != entt::null) {
                    addChild(registry, parentEntity, target);
                }
                return;
            }
            if (keepWorld != 0) {
                preserveWorldTransform(registry, target, parentEntity);
            }
            removeChild(registry, oldParent, target);
            if (parentEntity != entt::null) {
                registry.emplace_or_replace<hbn::Parent>(target, hbn::Parent{parentEntity});
                addChild(registry, parentEntity, target);
            } else {
                registry.remove<hbn::Parent>(target);
            }
        });
    return 1;
}

int getParentBridge(const std::uint64_t entity, std::uint64_t* outParent) {
    if (g_world == nullptr || outParent == nullptr || !hbn::PersistentId(entity).valid()) {
        return 0;
    }
    const entt::entity handle = g_world->lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return 0;
    }
    const auto* parent = g_world->registry().try_get<hbn::Parent>(handle);
    if (parent == nullptr || parent->value == entt::null) {
        return 0;
    }
    const auto* id = g_world->registry().try_get<hbn::PersistentId>(parent->value);
    if (id == nullptr || !id->valid()) {
        return 0;
    }
    *outParent = id->value;
    return 1;
}

int getChildrenBridge(const std::uint64_t entity, std::uint64_t* outChildren, const int capacity) {
    if (g_world == nullptr || capacity < 0 || (capacity > 0 && outChildren == nullptr)) {
        return 0;
    }
    const entt::entity handle = g_world->lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return 0;
    }
    const auto* children = g_world->registry().try_get<hbn::Children>(handle);
    if (children == nullptr) {
        return 0;
    }
    int total = 0;
    int written = 0;
    for (const entt::entity child : children->value) {
        if (!g_world->registry().valid(child)) {
            continue;
        }
        const auto* id = g_world->registry().try_get<hbn::PersistentId>(child);
        if (id == nullptr || !id->valid()) {
            continue;
        }
        if (written < capacity) {
            outChildren[written++] = id->value;
        }
        ++total;
    }
    return total;
}

int attachScriptBridge(const std::uint64_t entity, const std::uint8_t* className,
                       const int length) {
    if (g_world == nullptr || !hbn::PersistentId(entity).valid() || length <= 0 ||
        className == nullptr) {
        return 0;
    }
    const std::string classValue(reinterpret_cast<const char*>(className),
                                 static_cast<std::size_t>(length));
    hbn::World* world = g_world;
    world->commands().withComponent(
        hbn::PersistentId(entity),
        [classValue = std::move(classValue)](entt::registry& registry, const entt::entity target) {
            if (!registry.valid(target)) {
                return;
            }
            auto& script = registry.get_or_emplace<hbn::Script>(target);
            script.language = hbn::ScriptLanguage::CSharp;
            script.className = classValue;
            script.enabled = true;
        });
    return 1;
}

int detachScriptBridge(const std::uint64_t entity) {
    if (g_world == nullptr || !hbn::PersistentId(entity).valid()) {
        return 0;
    }
    g_world->commands().withComponent(hbn::PersistentId(entity),
                                      [](entt::registry& registry, const entt::entity target) {
                                          if (registry.valid(target)) {
                                              registry.remove<hbn::Script>(target);
                                          }
                                      });
    return 1;
}

int hasScriptBridge(const std::uint64_t entity) {
    if (g_world == nullptr || !hbn::PersistentId(entity).valid()) {
        return 0;
    }
    const entt::entity handle = g_world->lookup(hbn::PersistentId(entity));
    return handle != entt::null && g_world->registry().try_get<hbn::Script>(handle) != nullptr ? 1
                                                                                               : 0;
}

int prefabExistsBridge(const std::uint8_t* address, const int length) {
    if (length <= 0 || address == nullptr || !g_prefabExists) {
        return 0;
    }
    return g_prefabExists(std::string_view(reinterpret_cast<const char*>(address),
                                           static_cast<std::size_t>(length)))
               ? 1
               : 0;
}

int prefabInstantiateBridge(const std::uint8_t* address, const int length,
                            const std::uint64_t parent, const float* position,
                            const float* rotation, const float* scale, std::uint64_t* outRoot) {
    if (length <= 0 || address == nullptr || position == nullptr || rotation == nullptr ||
        scale == nullptr || outRoot == nullptr || !g_prefabInstantiate) {
        return 0;
    }
    hbn::LocalTransform transform;
    transform.position = hbn::Vec3{position[0], position[1], position[2]};
    transform.rotation = hbn::Quat{rotation[0], rotation[1], rotation[2], rotation[3]};
    transform.scale = hbn::Vec3{scale[0], scale[1], scale[2]};
    hbn::PersistentId root;
    if (!g_prefabInstantiate(std::string_view(reinterpret_cast<const char*>(address),
                                              static_cast<std::size_t>(length)),
                             hbn::PersistentId(parent), transform.position, transform.rotation,
                             transform.scale, root) ||
        !root.valid()) {
        return 0;
    }
    *outRoot = root.value;
    return 1;
}

hbn::BehaviorTreeAgent* findBehaviorTreeAgent(const std::uint64_t entity) {
    if (g_world == nullptr) {
        return nullptr;
    }
    const entt::entity handle = g_world->lookup(hbn::PersistentId(entity));
    return handle != entt::null ? g_world->registry().try_get<hbn::BehaviorTreeAgent>(handle)
                                : nullptr;
}

hbn::script::ScriptBlackboardValue blackboardFromNative(const HbnBlackboardValueV1& value) {
    hbn::script::ScriptBlackboardValue result;
    result.type = static_cast<hbn::script::ScriptBlackboardType>(value.type);
    result.boolValue = value.boolValue != 0;
    result.intValue = value.intValue;
    result.floatValue = value.floatValue;
    result.vec3Value = {value.vec3Value[0], value.vec3Value[1], value.vec3Value[2]};
    if (value.string != nullptr && value.stringLength > 0) {
        result.stringValue.assign(reinterpret_cast<const char*>(value.string),
                                  static_cast<std::size_t>(value.stringLength));
    }
    return result;
}

int copyBlackboardToNative(const hbn::script::ScriptBlackboardValue& value,
                           HbnBlackboardValueV1* out, std::uint8_t* stringBuffer,
                           const int stringCapacity) {
    if (out == nullptr) {
        return 0;
    }
    out->type = static_cast<std::uint32_t>(value.type);
    out->boolValue = value.boolValue ? 1 : 0;
    out->intValue = value.intValue;
    out->floatValue = value.floatValue;
    out->vec3Value[0] = value.vec3Value.x;
    out->vec3Value[1] = value.vec3Value.y;
    out->vec3Value[2] = value.vec3Value.z;
    out->string = nullptr;
    out->stringLength = 0;
    if (value.type == hbn::script::ScriptBlackboardType::String) {
        if (stringCapacity < 0 ||
            static_cast<std::size_t>(stringCapacity) < value.stringValue.size()) {
            return 0;
        }
        if (!value.stringValue.empty()) {
            std::memcpy(stringBuffer, value.stringValue.data(), value.stringValue.size());
        }
        out->string = stringBuffer;
        out->stringLength = static_cast<std::int32_t>(value.stringValue.size());
    }
    return 1;
}

int behaviorTreeSetBridge(const std::uint64_t entity, const std::uint8_t* key, const int keyLength,
                          const HbnBlackboardValueV1* value) {
    if (value == nullptr || key == nullptr || keyLength <= 0) {
        return 0;
    }
    const std::string_view keyText(reinterpret_cast<const char*>(key),
                                   static_cast<std::size_t>(keyLength));
    const hbn::script::ScriptBlackboardValue converted = blackboardFromNative(*value);
    if (g_behaviorTree.setBlackboard &&
        g_behaviorTree.setBlackboard(hbn::PersistentId(entity), keyText, converted)) {
        return 1;
    }
    hbn::BehaviorTreeAgent* agent = findBehaviorTreeAgent(entity);
    if (agent == nullptr) {
        return 0;
    }
    for (hbn::BlackboardValue& entry : agent->blackboard) {
        if (entry.name == keyText) {
            entry.type = static_cast<hbn::BlackboardValueType>(converted.type);
            entry.boolValue = converted.boolValue;
            entry.intValue = converted.intValue;
            entry.floatValue = converted.floatValue;
            entry.stringValue = converted.stringValue;
            entry.vec3Value = converted.vec3Value;
            return 1;
        }
    }
    hbn::BlackboardValue entry;
    entry.name = std::string(keyText);
    entry.type = static_cast<hbn::BlackboardValueType>(converted.type);
    entry.boolValue = converted.boolValue;
    entry.intValue = converted.intValue;
    entry.floatValue = converted.floatValue;
    entry.stringValue = converted.stringValue;
    entry.vec3Value = converted.vec3Value;
    agent->blackboard.push_back(std::move(entry));
    return 1;
}

int behaviorTreeGetBridge(const std::uint64_t entity, const std::uint8_t* key, const int keyLength,
                          HbnBlackboardValueV1* value, std::uint8_t* stringBuffer,
                          const int stringCapacity) {
    if (value == nullptr || key == nullptr || keyLength <= 0) {
        return 0;
    }
    const std::string_view keyText(reinterpret_cast<const char*>(key),
                                   static_cast<std::size_t>(keyLength));
    if (g_behaviorTree.getBlackboard) {
        hbn::script::ScriptBlackboardValue converted;
        if (g_behaviorTree.getBlackboard(hbn::PersistentId(entity), keyText, converted)) {
            return copyBlackboardToNative(converted, value, stringBuffer, stringCapacity);
        }
    }
    const hbn::BehaviorTreeAgent* agent = findBehaviorTreeAgent(entity);
    if (agent == nullptr) {
        return 0;
    }
    for (const hbn::BlackboardValue& entry : agent->blackboard) {
        if (entry.name != keyText) {
            continue;
        }
        hbn::script::ScriptBlackboardValue converted;
        converted.type = static_cast<hbn::script::ScriptBlackboardType>(entry.type);
        converted.boolValue = entry.boolValue;
        converted.intValue = entry.intValue;
        converted.floatValue = entry.floatValue;
        converted.stringValue = entry.stringValue;
        converted.vec3Value = entry.vec3Value;
        return copyBlackboardToNative(converted, value, stringBuffer, stringCapacity);
    }
    return 0;
}

int behaviorTreeControlBridge(const std::uint64_t entity, const std::uint32_t operation,
                              const int value) {
    if (operation == 0 && g_behaviorTree.restart) {
        return g_behaviorTree.restart(hbn::PersistentId(entity)) ? 1 : 0;
    }
    if (operation == 1 && g_behaviorTree.halt) {
        return g_behaviorTree.halt(hbn::PersistentId(entity)) ? 1 : 0;
    }
    if (operation == 2) {
        if (g_behaviorTree.setEnabled) {
            return g_behaviorTree.setEnabled(hbn::PersistentId(entity), value != 0) ? 1 : 0;
        }
        hbn::BehaviorTreeAgent* agent = findBehaviorTreeAgent(entity);
        if (agent != nullptr) {
            agent->enabled = value != 0;
            return 1;
        }
    }
    return 0;
}

int behaviorTreeEnabledBridge(const std::uint64_t entity) {
    if (g_behaviorTree.getEnabled) {
        bool enabled = false;
        if (g_behaviorTree.getEnabled(hbn::PersistentId(entity), enabled)) {
            return enabled ? 1 : 0;
        }
    }
    const hbn::BehaviorTreeAgent* agent = findBehaviorTreeAgent(entity);
    return agent != nullptr && agent->enabled ? 1 : 0;
}

int behaviorTreeStatusBridge(const std::uint64_t entity) {
    return g_behaviorTree.status ? g_behaviorTree.status(hbn::PersistentId(entity)) : 0;
}

int navSamplePositionBridge(const float x, const float y, const float z, const float maxDistance,
                            float* out) {
    if (out == nullptr || !g_nav.samplePosition) {
        return 0;
    }
    hbn::Vec3 sampled{};
    if (!g_nav.samplePosition(hbn::Vec3{x, y, z}, maxDistance, sampled)) {
        return 0;
    }
    out[0] = sampled.x;
    out[1] = sampled.y;
    out[2] = sampled.z;
    return 1;
}

int navPathPendingBridge(const std::uint64_t entity) {
    return g_nav.isPathPending && g_nav.isPathPending(hbn::PersistentId(entity)) ? 1 : 0;
}

int navWarpBridge(const std::uint64_t entity, const float x, const float y, const float z) {
    if (g_nav.warp) {
        return g_nav.warp(hbn::PersistentId(entity), hbn::Vec3{x, y, z}) ? 1 : 0;
    }
    if (g_world == nullptr) {
        return 0;
    }
    const entt::entity handle = g_world->lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return 0;
    }
    auto* transform = g_world->registry().try_get<hbn::LocalTransform>(handle);
    if (transform == nullptr) {
        return 0;
    }
    transform->position = {x, y, z};
    return 1;
}
void assignText(char* destination, const std::size_t capacity, const std::string& source) {
    if (destination == nullptr || capacity == 0) {
        return;
    }
    const std::size_t length = source.size() < capacity - 1 ? source.size() : capacity - 1;
    std::memcpy(destination, source.data(), length);
    destination[length] = '\0';
}

std::string readText(const char* source, const std::size_t capacity) {
    if (source == nullptr) {
        return {};
    }
    std::size_t length = 0;
    while (length < capacity && source[length] != '\0') {
        ++length;
    }
    return std::string(source, length);
}

hbn::vfx::VfxEmitter emitterFromBridge(const hbn::HbnVfxEmitterV1& data) {
    hbn::vfx::VfxEmitter emitter;
    emitter.effect.name = readText(data.effectName, sizeof(data.effectName));
    emitter.assetPath = readText(data.assetPath, sizeof(data.assetPath));
    emitter.effect.emissionRate = data.emissionRate;
    emitter.effect.lifetime = data.lifetime;
    emitter.effect.startSpeed = data.startSpeed;
    emitter.effect.gravity = hbn::Vec3{data.gravity[0], data.gravity[1], data.gravity[2]};
    emitter.effect.size = data.size;
    emitter.effect.duration = data.duration;
    emitter.effect.maxParticles = data.maxParticles;
    emitter.effect.seed = data.seed;
    const hbn::Vec4 colorStart{data.colorStart[0], data.colorStart[1], data.colorStart[2],
                               data.colorStart[3]};
    const hbn::Vec4 colorEnd{data.colorEnd[0], data.colorEnd[1], data.colorEnd[2],
                             data.colorEnd[3]};
    emitter.effect.color = colorStart;
    emitter.effect.colorOverLife.setEndpoints(colorStart, colorEnd);
    emitter.effect.sizeOverLife.setEndpoints(data.sizeStart, data.sizeEnd);
    emitter.effect.alphaOverLife.setEndpoints(data.alphaStart, data.alphaEnd);
    emitter.effect.emissionOverLife.setEndpoints(data.emissionStart, data.emissionEnd);
    emitter.effect.looping = data.looping != 0;
    emitter.effect.softParticles = data.softParticles != 0;
    emitter.effect.softDistance = data.softDistance > 0.0f ? data.softDistance : 0.0f;
    emitter.effect.unlit = data.unlit != 0;
    emitter.playing = data.playing != 0;
    emitter.playOnAwake = data.playOnAwake != 0;
    emitter.playRate = data.playRate;
    emitter.gpuUseEffectDesc = data.gpuUseEffectDesc != 0;
    emitter.sortingLayer = data.sortingLayer;
    emitter.sortingOrder = data.sortingOrder;
    emitter.rendererPriority = data.rendererPriority;
    return emitter;
}

void writeCurveEndpoints(const hbn::vfx::VfxFloatCurve& curve, float& start, float& end,
                         const float fallback) {
    start = curve.empty() ? fallback : curve.keys[0].value;
    end = curve.empty() ? fallback : curve.keys[curve.count - 1].value;
}

int vfxGetBridge(const std::uint64_t entity, hbn::HbnVfxEmitterV1* data, const int capacity) {
    if (g_world == nullptr || data == nullptr ||
        capacity < static_cast<int>(sizeof(hbn::HbnVfxEmitterV1))) {
        return 0;
    }
    const entt::entity handle = g_world->lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return 0;
    }
    const auto* component = g_world->registry().try_get<hbn::vfx::VfxEmitter>(handle);
    if (component == nullptr) {
        return 0;
    }
    hbn::HbnVfxEmitterV1 result{};
    result.structSize = sizeof(hbn::HbnVfxEmitterV1);
    result.version = 2;
    assignText(result.effectName, sizeof(result.effectName), component->effect.name);
    assignText(result.assetPath, sizeof(result.assetPath), component->assetPath);
    result.emissionRate = component->effect.emissionRate;
    result.lifetime = component->effect.lifetime;
    result.startSpeed = component->effect.startSpeed;
    result.gravity[0] = component->effect.gravity.x;
    result.gravity[1] = component->effect.gravity.y;
    result.gravity[2] = component->effect.gravity.z;
    result.duration = component->effect.duration;
    const hbn::Vec4 colorStart = component->effect.colorOverLife.empty()
                                     ? component->effect.color
                                     : component->effect.colorOverLife.keys[0].color;
    const hbn::Vec4 colorEnd =
        component->effect.colorOverLife.empty()
            ? component->effect.color
            : component->effect.colorOverLife.keys[component->effect.colorOverLife.count - 1].color;
    result.colorStart[0] = colorStart.x;
    result.colorStart[1] = colorStart.y;
    result.colorStart[2] = colorStart.z;
    result.colorStart[3] = colorStart.w;
    result.colorEnd[0] = colorEnd.x;
    result.colorEnd[1] = colorEnd.y;
    result.colorEnd[2] = colorEnd.z;
    result.colorEnd[3] = colorEnd.w;
    writeCurveEndpoints(component->effect.sizeOverLife, result.sizeStart, result.sizeEnd, 1.0f);
    writeCurveEndpoints(component->effect.alphaOverLife, result.alphaStart, result.alphaEnd, 1.0f);
    writeCurveEndpoints(component->effect.emissionOverLife, result.emissionStart,
                        result.emissionEnd, 1.0f);
    result.maxParticles = component->effect.maxParticles;
    result.seed = component->effect.seed;
    result.looping = component->effect.looping ? 1 : 0;
    result.softParticles = component->effect.softParticles ? 1 : 0;
    result.softDistance = component->effect.softDistance;
    result.unlit = component->effect.unlit ? 1 : 0;
    result.playing = component->playing ? 1 : 0;
    result.playOnAwake = component->playOnAwake ? 1 : 0;
    result.playRate = component->playRate;
    result.gpuUseEffectDesc = component->gpuUseEffectDesc ? 1 : 0;
    result.sortingLayer = component->sortingLayer;
    result.sortingOrder = component->sortingOrder;
    result.rendererPriority = component->rendererPriority;
    *data = result;
    return 1;
}

int vfxSetBridge(const std::uint64_t entity, const hbn::HbnVfxEmitterV1* data, const int capacity) {
    if (g_world == nullptr || data == nullptr ||
        capacity < static_cast<int>(sizeof(hbn::HbnVfxEmitterV1))) {
        return 0;
    }
    const entt::entity handle = g_world->lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return 0;
    }
    auto* component = g_world->registry().try_get<hbn::vfx::VfxEmitter>(handle);
    if (component == nullptr) {
        return 0;
    }
    hbn::vfx::VfxEmitter updated = emitterFromBridge(*data);
    updated.properties = component->properties;
    *component = std::move(updated);
    return 1;
}

int vfxAddBridge(const std::uint64_t entity) {
    if (g_world == nullptr) {
        return 0;
    }
    const entt::entity handle = g_world->lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return 0;
    }
    if (g_world->registry().try_get<hbn::vfx::VfxEmitter>(handle) != nullptr) {
        return 0;
    }
    g_world->commands().addComponent<hbn::vfx::VfxEmitter>(handle);
    return 1;
}

int vfxRemoveBridge(const std::uint64_t entity) {
    if (g_world == nullptr) {
        return 0;
    }
    const entt::entity handle = g_world->lookup(hbn::PersistentId(entity));
    if (handle == entt::null ||
        g_world->registry().try_get<hbn::vfx::VfxEmitter>(handle) == nullptr) {
        return 0;
    }
    g_world->commands().removeComponent<hbn::vfx::VfxEmitter>(handle);
    return 1;
}

int vfxOpBridge(const std::uint64_t entity, const std::uint32_t operation, const float value) {
    if (g_world == nullptr) {
        return 0;
    }
    const entt::entity handle = g_world->lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return 0;
    }
    auto* component = g_world->registry().try_get<hbn::vfx::VfxEmitter>(handle);
    if (component == nullptr) {
        return 0;
    }
    switch (static_cast<hbn::HbnVfxOp>(operation)) {
    case hbn::HbnVfxOp::Play:
        component->playing = true;
        break;
    case hbn::HbnVfxOp::Pause:
        component->playing = false;
        break;
    case hbn::HbnVfxOp::Restart:
        component->restartRequested = true;
        component->playing = true;
        break;
    case hbn::HbnVfxOp::Step:
        component->stepRequested = true;
        break;
    case hbn::HbnVfxOp::SetPlayRate:
        if (!std::isfinite(value)) {
            return 0;
        }
        component->playRate = std::clamp(value, 0.0f, 100.0f);
        break;
    default:
        return 0;
    }
    return 1;
}

int videoGetBridge(const std::uint64_t entity, hbn::HbnVideoPlayerV1* data, const int capacity) {
    if (g_world == nullptr || data == nullptr ||
        capacity < static_cast<int>(sizeof(hbn::HbnVideoPlayerV1))) {
        return 0;
    }
    const entt::entity handle = g_world->lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return 0;
    }
    const auto* component = g_world->registry().try_get<hbn::VideoPlayer>(handle);
    if (component == nullptr) {
        return 0;
    }
    hbn::HbnVideoPlayerV1 result{};
    result.structSize = sizeof(hbn::HbnVideoPlayerV1);
    result.version = 1;
    assignText(result.assetPath, sizeof(result.assetPath), component->assetPath);
    assignText(result.subtitlePath, sizeof(result.subtitlePath), component->subtitlePath);
    result.renderMode = static_cast<std::uint32_t>(component->renderMode);
    result.aspectMode = static_cast<std::uint32_t>(component->aspectMode);
    result.surfaceWidth = component->surfaceSize.x;
    result.surfaceHeight = component->surfaceSize.y;
    result.volume = component->volume;
    result.playbackSpeed = component->playbackSpeed;
    result.sortingLayer = component->sortingLayer;
    result.sortingOrder = component->sortingOrder;
    result.rendererPriority = component->rendererPriority;
    result.playOnAwake = component->playOnAwake ? 1 : 0;
    result.paused = component->paused ? 1 : 0;
    result.loop = component->loop ? 1 : 0;
    result.muted = component->muted ? 1 : 0;
    result.muteEmbeddedAudio = component->muteEmbeddedAudio ? 1 : 0;
    result.doubleSided = component->doubleSided ? 1 : 0;
    result.receiveScenePostProcess = component->receiveScenePostProcess ? 1 : 0;
    result.subtitlesEnabled = component->subtitlesEnabled ? 1 : 0;
    *data = result;
    return 1;
}

int videoSetBridge(const std::uint64_t entity, const hbn::HbnVideoPlayerV1* data,
                   const int capacity) {
    if (g_world == nullptr || data == nullptr ||
        capacity < static_cast<int>(sizeof(hbn::HbnVideoPlayerV1))) {
        return 0;
    }
    if (!std::isfinite(data->surfaceWidth) || !std::isfinite(data->surfaceHeight) ||
        !std::isfinite(data->volume) || !std::isfinite(data->playbackSpeed) ||
        data->surfaceWidth <= 0.0f || data->surfaceHeight <= 0.0f || data->volume < 0.0f ||
        data->playbackSpeed <= 0.0f ||
        data->renderMode > static_cast<std::uint32_t>(hbn::VideoRenderMode::Surface) ||
        data->aspectMode > static_cast<std::uint32_t>(hbn::VideoAspectMode::Stretch)) {
        return 0;
    }
    const entt::entity handle = g_world->lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return 0;
    }
    auto* component = g_world->registry().try_get<hbn::VideoPlayer>(handle);
    if (component == nullptr) {
        return 0;
    }
    hbn::VideoPlayer updated = *component;
    updated.assetPath = readText(data->assetPath, sizeof(data->assetPath));
    updated.subtitlePath = readText(data->subtitlePath, sizeof(data->subtitlePath));
    updated.renderMode = static_cast<hbn::VideoRenderMode>(data->renderMode);
    updated.aspectMode = static_cast<hbn::VideoAspectMode>(data->aspectMode);
    updated.surfaceSize = hbn::Vec2{data->surfaceWidth, data->surfaceHeight};
    updated.volume = data->volume;
    updated.playbackSpeed = data->playbackSpeed;
    updated.sortingLayer = data->sortingLayer;
    updated.sortingOrder = data->sortingOrder;
    updated.rendererPriority = data->rendererPriority;
    updated.playOnAwake = data->playOnAwake != 0;
    updated.paused = data->paused != 0;
    updated.loop = data->loop != 0;
    updated.muted = data->muted != 0;
    updated.muteEmbeddedAudio = data->muteEmbeddedAudio != 0;
    updated.doubleSided = data->doubleSided != 0;
    updated.receiveScenePostProcess = data->receiveScenePostProcess != 0;
    updated.subtitlesEnabled = data->subtitlesEnabled != 0;
    *component = std::move(updated);
    return 1;
}

int videoAddBridge(const std::uint64_t entity) {
    if (g_world == nullptr) {
        return 0;
    }
    const entt::entity handle = g_world->lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return 0;
    }
    if (g_world->registry().try_get<hbn::VideoPlayer>(handle) != nullptr) {
        return 0;
    }
    g_world->commands().addComponent<hbn::VideoPlayer>(handle);
    return 1;
}

int videoRemoveBridge(const std::uint64_t entity) {
    if (g_world == nullptr) {
        return 0;
    }
    const entt::entity handle = g_world->lookup(hbn::PersistentId(entity));
    if (handle == entt::null || g_world->registry().try_get<hbn::VideoPlayer>(handle) == nullptr) {
        return 0;
    }
    g_world->commands().removeComponent<hbn::VideoPlayer>(handle);
    return 1;
}

int videoOpBridge(const std::uint64_t entity, const std::uint32_t operation, const float value) {
    if (g_world == nullptr) {
        return 0;
    }
    const entt::entity handle = g_world->lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return 0;
    }
    auto* component = g_world->registry().try_get<hbn::VideoPlayer>(handle);
    if (component == nullptr) {
        return 0;
    }
    switch (static_cast<hbn::HbnVideoOp>(operation)) {
    case hbn::HbnVideoOp::Play:
        component->paused = false;
        break;
    case hbn::HbnVideoOp::Pause:
        component->paused = true;
        break;
    case hbn::HbnVideoOp::Stop:
        component->paused = true;
        component->restartRequested = true;
        break;
    case hbn::HbnVideoOp::Restart:
        component->paused = false;
        component->restartRequested = true;
        break;
    case hbn::HbnVideoOp::Seek:
        if (!std::isfinite(value) || value < 0.0f) {
            return 0;
        }
        component->seekRequested = true;
        component->seekTime = value;
        break;
    default:
        return 0;
    }
    return 1;
}

int videoStatusBridge(const std::uint64_t entity, double* time, double* duration,
                      std::uint32_t* state) {
    if (!g_videoStatus || time == nullptr || duration == nullptr || state == nullptr) {
        return 0;
    }
    hbn::script::ScriptVideoStatus status;
    if (!g_videoStatus(hbn::PersistentId(entity), status)) {
        return 0;
    }
    *time = status.time;
    *duration = status.duration;
    *state = (status.playing ? 1U : 0U) | (status.paused ? 2U : 0U) | (status.ended ? 4U : 0U);
    return 1;
}

void getInputBridge(int* available, float* moveX, float* moveY, int* jumpPressed, int* jumpHeld,
                    int* jumpReleased, int* firePressed, int* fireHeld, int* fireReleased,
                    std::uint64_t* frame) {
    if (available != nullptr) {
        *available = g_input.available ? 1 : 0;
    }
    if (moveX != nullptr) {
        *moveX = g_input.moveX;
    }
    if (moveY != nullptr) {
        *moveY = g_input.moveY;
    }
    if (jumpPressed != nullptr) {
        *jumpPressed = g_input.jumpPressed ? 1 : 0;
    }
    if (jumpHeld != nullptr) {
        *jumpHeld = g_input.jumpHeld ? 1 : 0;
    }
    if (jumpReleased != nullptr) {
        *jumpReleased = g_input.jumpReleased ? 1 : 0;
    }
    if (firePressed != nullptr) {
        *firePressed = g_input.firePressed ? 1 : 0;
    }
    if (fireHeld != nullptr) {
        *fireHeld = g_input.fireHeld ? 1 : 0;
    }
    if (fireReleased != nullptr) {
        *fireReleased = g_input.fireReleased ? 1 : 0;
    }
    if (frame != nullptr) {
        *frame = g_input.frame;
    }
}
int inputQueryBridge(const std::uint32_t operation, const std::uint8_t* name, const int nameLength,
                     const std::uint32_t index, int* flags, float* values) {
    if (!g_inputQuery) {
        return 0;
    }
    const auto query = static_cast<hbn::script::ScriptInputQueryOperation>(operation);
    std::string_view actionName;
    if (name != nullptr && nameLength > 0) {
        actionName = std::string_view(reinterpret_cast<const char*>(name),
                                      static_cast<std::size_t>(nameLength));
    }
    if (flags != nullptr) {
        for (int slot = 0; slot < 5; ++slot) {
            flags[slot] = 0;
        }
    }
    if (values != nullptr) {
        for (int slot = 0; slot < 8; ++slot) {
            values[slot] = 0.0F;
        }
    }
    hbn::script::ScriptInputQueryResult result;
    if (!g_inputQuery(query, actionName, index, result)) {
        return 0;
    }
    switch (query) {
    case hbn::script::ScriptInputQueryOperation::Action:
        if (flags != nullptr) {
            flags[0] = result.available ? 1 : 0;
            flags[1] = result.held ? 1 : 0;
            flags[2] = result.pressed ? 1 : 0;
            flags[3] = result.released ? 1 : 0;
        }
        if (values != nullptr) {
            values[0] = result.value;
            values[1] = result.axis.x;
            values[2] = result.axis.y;
        }
        break;
    case hbn::script::ScriptInputQueryOperation::Mouse:
        if (flags != nullptr) {
            flags[0] = result.available ? 1 : 0;
        }
        if (values != nullptr) {
            values[0] = result.position.x;
            values[1] = result.position.y;
            values[2] = result.delta.x;
            values[3] = result.delta.y;
            values[4] = result.wheel;
        }
        break;
    case hbn::script::ScriptInputQueryOperation::MouseButton:
    case hbn::script::ScriptInputQueryOperation::Key:
    case hbn::script::ScriptInputQueryOperation::GamepadButton:
        if (flags != nullptr) {
            flags[0] = result.available ? 1 : 0;
            flags[1] = result.held ? 1 : 0;
            flags[2] = result.pressed ? 1 : 0;
            flags[3] = result.released ? 1 : 0;
        }
        break;
    case hbn::script::ScriptInputQueryOperation::GamepadAxis:
        if (flags != nullptr) {
            flags[0] = result.available ? 1 : 0;
        }
        if (values != nullptr) {
            values[0] = result.value;
        }
        break;
    case hbn::script::ScriptInputQueryOperation::UiCapture:
        if (flags != nullptr) {
            flags[0] = result.uiCapturesPointer ? 1 : 0;
            flags[1] = result.uiCapturesKeyboard ? 1 : 0;
            flags[2] = result.uiCapturesText ? 1 : 0;
            flags[3] = result.focused ? 1 : 0;
            flags[4] = result.pointerOverUi ? 1 : 0;
        }
        break;
    default:
        return 0;
    }
    return 1;
}

int loadSceneBridge(const std::uint8_t* path, const int length) {
    if (!g_sceneLoader || path == nullptr || length <= 0) {
        return 0;
    }
    const std::string value(reinterpret_cast<const char*>(path), static_cast<std::size_t>(length));
    std::string error;
    return g_sceneLoader(value, &error) ? 1 : 0;
}

int sceneRequestBridge(const std::uint32_t operation, const std::uint8_t* path, const int length) {
    if (!g_sceneRequest) {
        return 0;
    }
    if (operation > static_cast<std::uint32_t>(hbn::script::ScriptSceneOperation::Unload)) {
        return -1;
    }
    const std::string_view value = path != nullptr && length > 0
                                       ? std::string_view(reinterpret_cast<const char*>(path),
                                                          static_cast<std::size_t>(length))
                                       : std::string_view{};
    std::string error;
    return g_sceneRequest(static_cast<hbn::script::ScriptSceneOperation>(operation), value, &error)
               ? 1
               : -1;
}

void copyStringToBuffer(const std::string_view value, std::uint8_t* buffer, const int capacity) {
    if (buffer == nullptr || capacity <= 0) {
        return;
    }
    const std::size_t capacitySize = static_cast<std::size_t>(capacity - 1);
    const std::size_t count = value.size() < capacitySize ? value.size() : capacitySize;
    if (count > 0) {
        std::memcpy(buffer, value.data(), count);
    }
    buffer[count] = 0;
}

int sceneStatusBridge(int* loaded, int* loading, std::uint8_t* path, const int pathCapacity,
                      std::uint8_t* error, const int errorCapacity) {
    if (!g_sceneStatus) {
        return 0;
    }
    const hbn::script::ScriptSceneStatus status = g_sceneStatus();
    if (loaded != nullptr) {
        *loaded = status.loaded ? 1 : 0;
    }
    if (loading != nullptr) {
        *loading = status.loading ? 1 : 0;
    }
    copyStringToBuffer(status.currentPath, path, pathCapacity);
    copyStringToBuffer(status.lastError, error, errorCapacity);
    return 1;
}

int animatorGetStateBridge(const std::uint64_t entity, HbnAnimatorStateV1* state) {
    if (!g_animatorGetState || state == nullptr) {
        return 0;
    }
    hbn::script::ScriptAnimatorState value;
    if (!g_animatorGetState(static_cast<hbn::PersistentId>(entity), value)) {
        return 0;
    }
    state->clipIndex = value.clipIndex;
    state->time = value.time;
    state->normalizedTime = value.normalizedTime;
    state->speed = value.speed;
    state->playing = value.playing ? 1 : 0;
    state->applyRootMotion = value.applyRootMotion ? 1 : 0;
    state->layerCount = value.layerCount;
    state->stateMachineState = value.stateMachineState;
    state->stateMachineEnabled = value.stateMachineEnabled ? 1 : 0;
    state->blendTreeEnabled = value.blendTreeEnabled ? 1 : 0;
    state->blendTreeX = value.blendTreeX;
    state->blendTreeY = value.blendTreeY;
    state->rootMotionTranslation[0] = value.rootMotionTranslation.x;
    state->rootMotionTranslation[1] = value.rootMotionTranslation.y;
    state->rootMotionTranslation[2] = value.rootMotionTranslation.z;
    state->rootMotionRotation[0] = value.rootMotionRotation.x;
    state->rootMotionRotation[1] = value.rootMotionRotation.y;
    state->rootMotionRotation[2] = value.rootMotionRotation.z;
    state->rootMotionRotation[3] = value.rootMotionRotation.w;
    state->rootMotionValid = value.rootMotionValid ? 1 : 0;
    state->lastIKIssue = static_cast<std::uint8_t>(value.lastIKIssue);
    return 1;
}

int animatorOpBridge(const std::uint64_t entity, const std::uint32_t operation, const float a,
                     const float b, const std::uint64_t c, const std::uint8_t* text,
                     const int textLength) {
    (void)c;
    if (!g_animatorOp) {
        return 0;
    }
    if (operation >
        static_cast<std::uint32_t>(hbn::script::ScriptAnimatorOperation::SetBlendTreeEnabled)) {
        return 0;
    }
    const std::string_view value = text != nullptr && textLength > 0
                                       ? std::string_view(reinterpret_cast<const char*>(text),
                                                          static_cast<std::size_t>(textLength))
                                       : std::string_view{};
    return g_animatorOp(static_cast<hbn::PersistentId>(entity),
                        static_cast<hbn::script::ScriptAnimatorOperation>(operation), a, b, value)
               ? 1
               : 0;
}

int animatorClipCountBridge(const std::uint64_t entity) {
    return g_animatorClipCount
               ? static_cast<int>(g_animatorClipCount(static_cast<hbn::PersistentId>(entity)))
               : 0;
}

int animatorGetClipBridge(const std::uint64_t entity, const int index, std::uint8_t* outGuid) {
    if (!g_animatorGetClip || outGuid == nullptr) {
        return 0;
    }
    hbn::script::ScriptAnimatorClipGuid clip;
    if (!g_animatorGetClip(static_cast<hbn::PersistentId>(entity), index, clip)) {
        return 0;
    }
    std::memcpy(outGuid, clip.bytes, sizeof(clip.bytes));
    return 1;
}

int animatorClipDurationBridge(const std::uint64_t entity, const int index, float* outSeconds) {
    if (!g_animatorClipDuration || outSeconds == nullptr) {
        return 0;
    }
    return g_animatorClipDuration(static_cast<hbn::PersistentId>(entity), index, *outSeconds) ? 1
                                                                                              : 0;
}

int animatorMorphBridge(const std::uint64_t entity, const std::uint32_t operation, const int index,
                        const float value, float* result) {
    if (!g_animatorMorph || result == nullptr) {
        return 0;
    }
    float output = 0.0F;
    if (!g_animatorMorph(static_cast<hbn::PersistentId>(entity),
                         static_cast<hbn::script::ScriptAnimatorMorphOperation>(operation), index,
                         value, output)) {
        return 0;
    }
    *result = output;
    return 1;
}

int animatorIKBridge(const std::uint64_t entity, const HbnAnimatorIKV1* target) {
    if (!g_animatorIK || target == nullptr) {
        return 0;
    }
    hbn::script::ScriptAnimatorIK value;
    value.kind = target->kind;
    value.side = target->side;
    value.space = target->space;
    value.target = static_cast<hbn::PersistentId>(target->target);
    value.position = hbn::Vec3{target->position[0], target->position[1], target->position[2]};
    value.rotation = hbn::Quat{target->rotation[0], target->rotation[1], target->rotation[2],
                               target->rotation[3]};
    value.positionWeight = target->positionWeight;
    value.rotationWeight = target->rotationWeight;
    value.weight = target->weight;
    value.enabled = target->enabled != 0;
    return g_animatorIK(static_cast<hbn::PersistentId>(entity), value) ? 1 : 0;
}

int animatorParameterBridge(const std::uint64_t entity, const std::uint32_t operation,
                            const std::uint8_t* name, const int nameLength, const float value,
                            float* result) {
    if (!g_animatorParameter ||
        operation >
            static_cast<std::uint32_t>(hbn::script::ScriptAnimatorParameterOperation::GetBool)) {
        return 0;
    }
    const std::string_view parameterName =
        name != nullptr && nameLength > 0 ? std::string_view(reinterpret_cast<const char*>(name),
                                                             static_cast<std::size_t>(nameLength))
                                          : std::string_view{};
    float output = 0.0F;
    if (!g_animatorParameter(static_cast<hbn::PersistentId>(entity),
                             static_cast<hbn::script::ScriptAnimatorParameterOperation>(operation),
                             parameterName, value, output)) {
        return 0;
    }
    if (result != nullptr) {
        *result = output;
    }
    return 1;
}

int animatorLayerStateBridge(const std::uint64_t entity, const int layer,
                             hbn::script::detail::HbnAnimatorLayerStateV1* state) {
    if (!g_animatorLayerState || state == nullptr) {
        return 0;
    }
    hbn::script::ScriptAnimatorLayerState value;
    if (!g_animatorLayerState(static_cast<hbn::PersistentId>(entity), layer, value)) {
        return 0;
    }
    state->clipIndex = value.clipIndex;
    state->time = value.time;
    state->speed = value.speed;
    state->weight = value.weight;
    state->targetWeight = value.targetWeight;
    state->additive = value.additive ? 1 : 0;
    state->valid = 1;
    return 1;
}

int assetExistsBridge(const std::uint8_t* address, const int length) {
    if (!g_assetExists || address == nullptr || length <= 0) {
        return 0;
    }
    const std::string_view value(reinterpret_cast<const char*>(address),
                                 static_cast<std::size_t>(length));
    return g_assetExists(value) ? 1 : 0;
}

int assetVariantSetBridge(const std::uint8_t* logicalGuid, const int guidLength,
                          const std::uint8_t* variant, const int variantLength) {
    if (!g_assetVariants.setVariant || logicalGuid == nullptr || guidLength <= 0) {
        return 0;
    }
    const std::string_view guid(reinterpret_cast<const char*>(logicalGuid),
                                static_cast<std::size_t>(guidLength));
    const std::string_view value = variant != nullptr && variantLength > 0
                                       ? std::string_view(reinterpret_cast<const char*>(variant),
                                                          static_cast<std::size_t>(variantLength))
                                       : std::string_view{};
    std::string error;
    return g_assetVariants.setVariant(guid, value, &error) ? 1 : 0;
}

int assetVariantSetGroupBridge(const std::uint8_t* group, const int groupLength,
                               const std::uint8_t* variant, const int variantLength) {
    if (!g_assetVariants.setGroupVariant || group == nullptr || groupLength <= 0) {
        return 0;
    }
    const std::string_view groupName(reinterpret_cast<const char*>(group),
                                     static_cast<std::size_t>(groupLength));
    const std::string_view value = variant != nullptr && variantLength > 0
                                       ? std::string_view(reinterpret_cast<const char*>(variant),
                                                          static_cast<std::size_t>(variantLength))
                                       : std::string_view{};
    std::string error;
    return g_assetVariants.setGroupVariant(groupName, value, &error) ? 1 : 0;
}

int assetVariantActiveBridge(const std::uint8_t* logicalGuid, const int guidLength,
                             std::uint8_t* buffer, const int capacity) {
    if (!g_assetVariants.activeVariant || logicalGuid == nullptr || guidLength <= 0) {
        return 0;
    }
    const std::string_view guid(reinterpret_cast<const char*>(logicalGuid),
                                static_cast<std::size_t>(guidLength));
    std::string variant;
    if (!g_assetVariants.activeVariant(guid, variant)) {
        return 0;
    }
    const int needed = static_cast<int>(variant.size());
    if (buffer == nullptr) {
        return needed;
    }
    if (capacity < needed) {
        return 0;
    }
    if (needed > 0) {
        std::memcpy(buffer, variant.data(), static_cast<std::size_t>(needed));
    }
    return needed;
}

int assetVariantStatusBridge(const std::uint8_t* logicalGuid, const int guidLength,
                             std::uint8_t* variant, const int variantCapacity, int* state,
                             std::uint8_t* error, const int errorCapacity) {
    if (!g_assetVariants.status || logicalGuid == nullptr || guidLength <= 0) {
        return 0;
    }
    const std::string_view guid(reinterpret_cast<const char*>(logicalGuid),
                                static_cast<std::size_t>(guidLength));
    hbn::script::ScriptAssetVariantStatus value;
    if (!g_assetVariants.status(guid, value)) {
        return 0;
    }
    copyStringToBuffer(value.variant, variant, variantCapacity);
    copyStringToBuffer(value.error, error, errorCapacity);
    if (state != nullptr) {
        *state = static_cast<int>(value.state);
    }
    return 1;
}

int audioPlayBridge(const std::uint8_t* clip, const int length, const int loop) {
    if (!g_audioPlay || clip == nullptr || length <= 0) {
        return 0;
    }
    const std::string_view value(reinterpret_cast<const char*>(clip),
                                 static_cast<std::size_t>(length));
    return g_audioPlay(value, loop != 0) ? 1 : 0;
}

std::uint32_t audioPlayExBridge(const std::uint8_t* clip, const int length, const int loop,
                                const int spatial, const float volume, const float x, const float y,
                                const float z) {
    if (!g_audioPlayEx || clip == nullptr || length <= 0) {
        return 0;
    }
    hbn::script::ScriptAudioPlayExRequest request;
    request.clip =
        std::string_view(reinterpret_cast<const char*>(clip), static_cast<std::size_t>(length));
    request.loop = loop != 0;
    request.spatial = spatial != 0;
    request.volume = volume;
    request.position = hbn::Vec3{x, y, z};
    return g_audioPlayEx(request);
}

int audioVoiceOpBridge(const std::uint32_t voice, const std::uint32_t operation, const float a,
                       const float b, const float c) {
    return g_audioVoiceOp && g_audioVoiceOp(voice, operation, a, b, c) ? 1 : 0;
}

int audioBusGainBridge(const std::uint32_t bus, const float gain) {
    return g_audioBusGain && g_audioBusGain(bus, gain) ? 1 : 0;
}

int audioListenerBridge(const float px, const float py, const float pz, const float qx,
                        const float qy, const float qz, const float qw) {
    if (!g_audioListener) {
        return 0;
    }
    g_audioListener(hbn::Vec3{px, py, pz}, hbn::Quat{qx, qy, qz, qw});
    return 1;
}

int assetOpBridge(const std::uint32_t operation, const std::uint8_t* address, const int length,
                  std::uint8_t* outGuid, int* outState) {
    if (!g_assetOp || address == nullptr || length <= 0) {
        return 0;
    }
    hbn::asset::AssetGuid guid;
    int state = 0;
    if (!g_assetOp(static_cast<hbn::script::ScriptAssetOperation>(operation),
                   std::string_view(reinterpret_cast<const char*>(address),
                                    static_cast<std::size_t>(length)),
                   guid, state)) {
        return 0;
    }
    if (outGuid != nullptr) {
        std::memcpy(outGuid, guid.bytes.data(), guid.bytes.size());
    }
    if (outState != nullptr) {
        *outState = state;
    }
    return 1;
}

int l10nOpBridge(const std::uint32_t operation, const std::uint8_t* text, const int length,
                 std::uint8_t* out, const int capacity) {
    if (!g_l10n) {
        return 0;
    }
    const std::string_view input = text != nullptr && length > 0
                                       ? std::string_view(reinterpret_cast<const char*>(text),
                                                          static_cast<std::size_t>(length))
                                       : std::string_view{};
    std::string output;
    if (!g_l10n(static_cast<hbn::script::ScriptL10nOperation>(operation), input, output)) {
        return 0;
    }
    if (out == nullptr || capacity <= 0) {
        return static_cast<int>(output.size());
    }
    const int copied = static_cast<int>(std::min<std::size_t>(output.size(), capacity - 1));
    std::memcpy(out, output.data(), static_cast<std::size_t>(copied));
    out[copied] = 0;
    return copied;
}

int sceneSaveBridge(const std::uint8_t* path, const int length) {
    if (!g_sceneSave) {
        return 0;
    }
    const std::string_view value = path != nullptr && length > 0
                                       ? std::string_view(reinterpret_cast<const char*>(path),
                                                          static_cast<std::size_t>(length))
                                       : std::string_view{};
    return g_sceneSave(value) ? 1 : 0;
}
int uiSetTextBridge(const std::uint8_t* id, const int idLength, const std::uint8_t* text,
                    const int textLength) {
    if (!g_uiSetText || id == nullptr || idLength <= 0) {
        return 0;
    }
    const std::string_view element(reinterpret_cast<const char*>(id),
                                   static_cast<std::size_t>(idLength));
    const std::string_view value = text != nullptr && textLength > 0
                                       ? std::string_view(reinterpret_cast<const char*>(text),
                                                          static_cast<std::size_t>(textLength))
                                       : std::string_view{};
    return g_uiSetText(element, value) ? 1 : 0;
}

int uiSetVisibleBridge(const std::uint8_t* id, const int idLength, const int visible) {
    if (!g_uiSetVisible || id == nullptr || idLength <= 0) {
        return 0;
    }
    const std::string_view element(reinterpret_cast<const char*>(id),
                                   static_cast<std::size_t>(idLength));
    return g_uiSetVisible(element, visible != 0) ? 1 : 0;
}

namespace {

int copyUiString(const std::string& value, std::uint8_t* buffer, const int capacity) {
    const int needed = static_cast<int>(value.size());
    if (buffer == nullptr) {
        return needed;
    }
    if (capacity < needed) {
        return 0;
    }
    if (needed > 0) {
        std::memcpy(buffer, value.data(), static_cast<std::size_t>(needed));
    }
    return needed;
}

std::string_view uiString(const std::uint8_t* data, const int length) {
    return data != nullptr && length > 0 ? std::string_view(reinterpret_cast<const char*>(data),
                                                            static_cast<std::size_t>(length))
                                         : std::string_view{};
}

int uiLoadDocumentBridge(const std::uint8_t* path, const int length, const int show,
                         std::uint32_t* outDocument) {
    if (!g_uiDocuments.loadDocument || outDocument == nullptr || path == nullptr || length <= 0) {
        return 0;
    }
    std::uint32_t document = 0;
    if (!g_uiDocuments.loadDocument(uiString(path, length), show != 0, document)) {
        return 0;
    }
    *outDocument = document;
    return 1;
}

int uiLoadDocumentFromMemoryBridge(const std::uint8_t* rml, const int rmlLength,
                                   const std::uint8_t* source, const int sourceLength,
                                   const int show, std::uint32_t* outDocument) {
    if (!g_uiDocuments.loadDocumentFromMemory || outDocument == nullptr || rml == nullptr) {
        return 0;
    }
    std::uint32_t document = 0;
    if (!g_uiDocuments.loadDocumentFromMemory(
            uiString(rml, rmlLength), uiString(source, sourceLength), show != 0, document)) {
        return 0;
    }
    *outDocument = document;
    return 1;
}

void uiUnloadDocumentBridge(const std::uint32_t document) {
    if (g_uiDocuments.unloadDocument) {
        g_uiDocuments.unloadDocument(document);
    }
}

int uiFindDocumentBridge(const std::uint8_t* path, const int length, std::uint32_t* outDocument) {
    if (!g_uiDocuments.findDocument || outDocument == nullptr || path == nullptr || length <= 0) {
        return 0;
    }
    std::uint32_t document = 0;
    if (!g_uiDocuments.findDocument(uiString(path, length), document)) {
        return 0;
    }
    *outDocument = document;
    return 1;
}

int uiDocumentCountBridge() {
    return g_uiDocuments.documentCount ? static_cast<int>(g_uiDocuments.documentCount()) : 0;
}

int uiDocumentAtBridge(const int index, std::uint32_t* outDocument) {
    if (!g_uiDocuments.documentAt || outDocument == nullptr || index < 0) {
        return 0;
    }
    std::uint32_t document = 0;
    if (!g_uiDocuments.documentAt(static_cast<std::size_t>(index), document)) {
        return 0;
    }
    *outDocument = document;
    return 1;
}

int uiElementExistsBridge(const std::uint32_t document, const std::uint8_t* id, const int length) {
    return g_uiDocuments.elementExists && id != nullptr && length > 0 &&
                   g_uiDocuments.elementExists(document, uiString(id, length))
               ? 1
               : 0;
}

int uiGetTextBridge(const std::uint32_t document, const std::uint8_t* id, const int idLength,
                    std::uint8_t* buffer, const int capacity) {
    if (!g_uiDocuments.getText || id == nullptr || idLength <= 0) {
        return 0;
    }
    std::string text;
    if (!g_uiDocuments.getText(document, uiString(id, idLength), text)) {
        return 0;
    }
    return copyUiString(text, buffer, capacity);
}

int uiSetValueBridge(const std::uint32_t document, const std::uint8_t* id, const int idLength,
                     const std::uint8_t* value, const int valueLength) {
    return g_uiDocuments.setValue && id != nullptr && idLength > 0 &&
                   g_uiDocuments.setValue(document, uiString(id, idLength),
                                          uiString(value, valueLength))
               ? 1
               : 0;
}

int uiGetValueBridge(const std::uint32_t document, const std::uint8_t* id, const int idLength,
                     std::uint8_t* buffer, const int capacity) {
    if (!g_uiDocuments.getValue || id == nullptr || idLength <= 0) {
        return 0;
    }
    std::string value;
    if (!g_uiDocuments.getValue(document, uiString(id, idLength), value)) {
        return 0;
    }
    return copyUiString(value, buffer, capacity);
}

int uiSetStyleBridge(const std::uint32_t document, const std::uint8_t* id, const int idLength,
                     const std::uint8_t* property, const int propertyLength,
                     const std::uint8_t* value, const int valueLength) {
    return g_uiDocuments.setStyle && id != nullptr && idLength > 0 && property != nullptr &&
                   propertyLength > 0 &&
                   g_uiDocuments.setStyle(document, uiString(id, idLength),
                                          uiString(property, propertyLength),
                                          uiString(value, valueLength))
               ? 1
               : 0;
}

int uiBindDataBridge(const std::uint8_t* name, const int nameLength, const std::uint8_t* value,
                     const int valueLength) {
    return g_uiDocuments.bindData && name != nullptr && nameLength > 0 &&
                   g_uiDocuments.bindData(uiString(name, nameLength), uiString(value, valueLength))
               ? 1
               : 0;
}

int uiSetDataBridge(const std::uint8_t* name, const int nameLength, const std::uint8_t* value,
                    const int valueLength) {
    return g_uiDocuments.setData && name != nullptr && nameLength > 0 &&
                   g_uiDocuments.setData(uiString(name, nameLength), uiString(value, valueLength))
               ? 1
               : 0;
}

int uiGetDataBridge(const std::uint8_t* name, const int nameLength, std::uint8_t* buffer,
                    const int capacity) {
    if (!g_uiDocuments.getData || name == nullptr || nameLength <= 0) {
        return 0;
    }
    std::string value;
    if (!g_uiDocuments.getData(uiString(name, nameLength), value)) {
        return 0;
    }
    return copyUiString(value, buffer, capacity);
}

int uiSubscribeBridge(const std::uint32_t document, const std::uint8_t* elementId,
                      const int elementIdLength, const int kind, const int subscriptionId) {
    return g_uiDocuments.subscribe && elementId != nullptr && elementIdLength > 0 &&
                   g_uiDocuments.subscribe(document, uiString(elementId, elementIdLength), kind,
                                           subscriptionId)
               ? 1
               : 0;
}

int uiUnsubscribeBridge(const std::uint32_t document, const int subscriptionId) {
    return g_uiDocuments.unsubscribe && g_uiDocuments.unsubscribe(document, subscriptionId) ? 1 : 0;
}

int uiCaptureStateBridge(const int query, int* value) {
    if (!g_uiDocuments.captureState || value == nullptr) {
        return 0;
    }
    int current = 0;
    if (!g_uiDocuments.captureState(query, current)) {
        return 0;
    }
    *value = current;
    return 1;
}

int uiDocumentValidBridge(const std::uint32_t document) {
    return g_uiDocuments.documentValid && g_uiDocuments.documentValid(document) ? 1 : 0;
}

int uiDocumentVisibleBridge(const std::uint32_t document, int* visible) {
    if (!g_uiDocuments.documentVisible || visible == nullptr) {
        return 0;
    }
    bool current = false;
    if (!g_uiDocuments.documentVisible(document, current)) {
        return 0;
    }
    *visible = current ? 1 : 0;
    return 1;
}

int uiDocumentSetTextBridge(const std::uint32_t document, const std::uint8_t* id,
                            const int idLength, const std::uint8_t* text, const int textLength) {
    return g_uiDocuments.documentSetText && id != nullptr && idLength > 0 &&
                   g_uiDocuments.documentSetText(document, uiString(id, idLength),
                                                 uiString(text, textLength))
               ? 1
               : 0;
}

int uiDocumentSetVisibleBridge(const std::uint32_t document, const int visible) {
    return g_uiDocuments.documentSetVisible &&
                   g_uiDocuments.documentSetVisible(document, visible != 0)
               ? 1
               : 0;
}

} // namespace

int physicsRaycastBridge(const float originX, const float originY, const float originZ,
                         const float directionX, const float directionY, const float directionZ,
                         const float maxDistance, const std::uint32_t layerMask,
                         const std::uint64_t ignore, float* point, float* normal, float* distance,
                         std::uint64_t* target) {
    if (!g_physicsRaycast || point == nullptr || normal == nullptr || distance == nullptr ||
        target == nullptr) {
        return 0;
    }
    hbn::script::ScriptPhysicsRaycastHit hit;
    if (!g_physicsRaycast(hbn::Vec3{originX, originY, originZ},
                          hbn::Vec3{directionX, directionY, directionZ}, maxDistance, layerMask,
                          hbn::PersistentId(ignore), hit)) {
        return 0;
    }
    point[0] = hit.point.x;
    point[1] = hit.point.y;
    point[2] = hit.point.z;
    normal[0] = hit.normal.x;
    normal[1] = hit.normal.y;
    normal[2] = hit.normal.z;
    *distance = hit.distance;
    *target = hit.target.value;
    return 1;
}

int physicsApplyBridge(const std::uint64_t entity, const std::uint32_t operation, const float x,
                       const float y, const float z, const int hasPoint, const float pointX,
                       const float pointY, const float pointZ) {
    if (!g_physicsApply) {
        return 0;
    }
    return g_physicsApply(hbn::PersistentId(entity),
                          static_cast<hbn::script::ScriptPhysicsOperation>(operation),
                          hbn::Vec3{x, y, z}, hasPoint != 0, hbn::Vec3{pointX, pointY, pointZ})
               ? 1
               : 0;
}

int physicsVelocityBridge(const std::uint64_t entity, const std::uint32_t operation,
                          float* values) {
    if (!g_physicsVelocity || values == nullptr) {
        return 0;
    }
    hbn::Vec3 velocity;
    if (!g_physicsVelocity(hbn::PersistentId(entity),
                           static_cast<hbn::script::ScriptPhysicsRead>(operation), velocity)) {
        return 0;
    }
    values[0] = velocity.x;
    values[1] = velocity.y;
    values[2] = velocity.z;
    return 1;
}

int physics2DRaycastBridge(const float originX, const float originY, const float directionX,
                           const float directionY, const float maxDistance,
                           const std::uint32_t layerMask, const std::uint64_t ignore, float* point,
                           float* normal, float* distance, std::uint64_t* target) {
    if (!g_physics2DRaycast || point == nullptr || normal == nullptr || distance == nullptr ||
        target == nullptr) {
        return 0;
    }
    hbn::script::ScriptPhysics2DRaycastHit hit;
    if (!g_physics2DRaycast(hbn::Vec2{originX, originY}, hbn::Vec2{directionX, directionY},
                            maxDistance, layerMask, hbn::PersistentId(ignore), hit)) {
        return 0;
    }
    point[0] = hit.point.x;
    point[1] = hit.point.y;
    normal[0] = hit.normal.x;
    normal[1] = hit.normal.y;
    *distance = hit.distance;
    *target = hit.target.value;
    return 1;
}

int physics2DApplyBridge(const std::uint64_t entity, const std::uint32_t operation, const float x,
                         const float y) {
    if (!g_physics2DApply) {
        return 0;
    }
    return g_physics2DApply(hbn::PersistentId(entity),
                            static_cast<hbn::script::ScriptPhysics2DOperation>(operation),
                            hbn::Vec2{x, y})
               ? 1
               : 0;
}

int physics2DLayerCollisionBridge(const std::uint32_t layerA, const std::uint32_t layerB,
                                  const int enabled) {
    if (!g_physics2DLayerCollision) {
        return 0;
    }
    return g_physics2DLayerCollision(layerA, layerB, enabled != 0) ? 1 : 0;
}

int physics2DLayerCollisionQueryBridge(const std::uint32_t layerA, const std::uint32_t layerB) {
    if (!g_physics2DLayerCollisionQuery) {
        return 0;
    }
    return g_physics2DLayerCollisionQuery(layerA, layerB) ? 1 : 0;
}

int physics2DVehicleBridge(const std::uint64_t vehicle, const std::uint64_t chassis,
                           const HostApiV1::Physics2DVehicleWheelV1* wheels, const int count,
                           const std::uint32_t operation, const float motorSpeed,
                           const float maxMotorTorque) {
    if (!g_physics2DVehicle || count < 0 || count > 64 || (count > 0 && wheels == nullptr)) {
        return 0;
    }
    std::vector<hbn::script::ScriptPhysics2DVehicleWheel> config;
    config.reserve(static_cast<std::size_t>(count));
    for (int index = 0; index < count; ++index) {
        const HostApiV1::Physics2DVehicleWheelV1& source = wheels[index];
        hbn::script::ScriptPhysics2DVehicleWheel wheel;
        wheel.wheel = hbn::PersistentId(source.wheel);
        wheel.anchorA = hbn::Vec2{source.anchorAX, source.anchorAY};
        wheel.anchorB = hbn::Vec2{source.anchorBX, source.anchorBY};
        wheel.axis = hbn::Vec2{source.axisX, source.axisY};
        wheel.frequency = source.frequency;
        wheel.damping = source.damping;
        wheel.enableLimit = source.enableLimit != 0;
        wheel.minLimit = source.minLimit;
        wheel.maxLimit = source.maxLimit;
        wheel.enableMotor = source.enableMotor != 0;
        wheel.maxMotorTorque = source.maxMotorTorque;
        wheel.drive = source.drive != 0;
        config.push_back(wheel);
    }
    return g_physics2DVehicle(hbn::PersistentId(vehicle), hbn::PersistentId(chassis), config,
                              motorSpeed, maxMotorTorque,
                              static_cast<hbn::script::ScriptPhysics2DVehicleOperation>(operation))
               ? 1
               : 0;
}

int physics2DVelocityBridge(const std::uint64_t entity, float* values) {
    if (!g_physics2DVelocity || values == nullptr) {
        return 0;
    }
    hbn::Vec2 velocity;
    if (!g_physics2DVelocity(hbn::PersistentId(entity), velocity)) {
        return 0;
    }
    values[0] = velocity.x;
    values[1] = velocity.y;
    return 1;
}

int physics2DApplyV2Bridge(const std::uint64_t entity, const std::uint32_t operation, const float x,
                           const float y, const int hasPoint, const float pointX,
                           const float pointY) {
    if (!g_physics2DApplyV2) {
        return 0;
    }
    return g_physics2DApplyV2(hbn::PersistentId(entity),
                              static_cast<hbn::script::ScriptPhysics2DOperation>(operation),
                              hbn::Vec2{x, y}, hasPoint != 0, hbn::Vec2{pointX, pointY})
               ? 1
               : 0;
}

int physics2DOverlapBridge(const float centerX, const float centerY, const float radius,
                           const std::uint32_t layerMask, const std::uint64_t ignore,
                           std::uint64_t* results, const int capacity) {
    if (!g_physics2DOverlap || results == nullptr || capacity <= 0) {
        return 0;
    }
    std::vector<hbn::PersistentId> targets;
    if (!g_physics2DOverlap(hbn::Vec2{centerX, centerY}, radius, layerMask,
                            hbn::PersistentId(ignore), targets,
                            static_cast<std::size_t>(capacity))) {
        return 0;
    }
    const int count = (std::min)(static_cast<int>(targets.size()), capacity);
    for (int index = 0; index < count; ++index) {
        results[index] = targets[static_cast<std::size_t>(index)].value;
    }
    return count;
}

int physics2DAngularVelocityBridge(const std::uint64_t entity, float* value) {
    if (!g_physics2DAngularVelocity || value == nullptr) {
        return 0;
    }
    return g_physics2DAngularVelocity(hbn::PersistentId(entity), *value) ? 1 : 0;
}

int debugLineBridge(const float ax, const float ay, const float az, const float bx, const float by,
                    const float bz, const float r, const float g, const float b, const float a,
                    const int depthTest, const float duration) {
    if (!g_debugDraw) {
        return 0;
    }
    hbn::script::ScriptDebugDrawRequest request;
    request.shape = hbn::script::ScriptDebugDrawShape::Line;
    request.from = hbn::Vec3{ax, ay, az};
    request.to = hbn::Vec3{bx, by, bz};
    request.color = hbn::Vec4{r, g, b, a};
    request.depthTest = depthTest != 0;
    request.duration = duration;
    return g_debugDraw(request) ? 1 : 0;
}

int debugSphereBridge(const float cx, const float cy, const float cz, const float radius,
                      const float r, const float g, const float b, const float a,
                      const int depthTest, const int segments, const float duration) {
    if (!g_debugDraw) {
        return 0;
    }
    hbn::script::ScriptDebugDrawRequest request;
    request.shape = hbn::script::ScriptDebugDrawShape::Sphere;
    request.center = hbn::Vec3{cx, cy, cz};
    request.radius = radius;
    request.color = hbn::Vec4{r, g, b, a};
    request.depthTest = depthTest != 0;
    request.segments = segments;
    request.duration = duration;
    return g_debugDraw(request) ? 1 : 0;
}

int physics2DJointBridge(const std::uint64_t joint, const std::uint64_t first,
                         const std::uint64_t second, const std::uint32_t operation,
                         const std::uint32_t type, const float anchorAX, const float anchorAY,
                         const float anchorBX, const float anchorBY, const float axisX,
                         const float axisY, const float length, const int enableLimit,
                         const float minLimit, const float maxLimit, const int enableMotor,
                         const float motorSpeed, const float maxMotorForce, const float frequency,
                         const float damping, const int collideConnected) {
    if (!g_physics2DJoint) {
        return 0;
    }
    hbn::script::ScriptPhysics2DJointSettings settings;
    switch (static_cast<hbn::script::ScriptPhysics2DJointType>(type)) {
    case hbn::script::ScriptPhysics2DJointType::Distance:
    case hbn::script::ScriptPhysics2DJointType::Revolute:
    case hbn::script::ScriptPhysics2DJointType::Prismatic:
    case hbn::script::ScriptPhysics2DJointType::Weld:
    case hbn::script::ScriptPhysics2DJointType::Wheel:
        settings.type = static_cast<hbn::script::ScriptPhysics2DJointType>(type);
        break;
    default:
        return 0;
    }
    settings.anchorA = hbn::Vec2{anchorAX, anchorAY};
    settings.anchorB = hbn::Vec2{anchorBX, anchorBY};
    settings.axis = hbn::Vec2{axisX, axisY};
    settings.length = length;
    settings.enableLimit = enableLimit != 0;
    settings.minLimit = minLimit;
    settings.maxLimit = maxLimit;
    settings.enableMotor = enableMotor != 0;
    settings.motorSpeed = motorSpeed;
    settings.maxMotorForce = maxMotorForce;
    settings.frequency = frequency;
    settings.damping = damping;
    settings.collideConnected = collideConnected != 0;
    return g_physics2DJoint(
               hbn::PersistentId(joint), hbn::PersistentId(first), hbn::PersistentId(second),
               static_cast<hbn::script::ScriptPhysics2DJointOperation>(operation), settings)
               ? 1
               : 0;
}

int physics2DContactCountBridge() {
    if (!g_physics2DContactCount) {
        return 0;
    }
    return static_cast<int>(std::min<std::size_t>(g_physics2DContactCount(), 2147483647U));
}

int physics2DContactBridge(const int index, std::uint64_t* first, std::uint64_t* second,
                           float* point, float* normal, float* penetration, int* sensor) {
    if (!g_physics2DContact || index < 0 || first == nullptr || second == nullptr ||
        point == nullptr || normal == nullptr || penetration == nullptr || sensor == nullptr) {
        return 0;
    }
    hbn::script::ScriptPhysics2DContact contact;
    if (!g_physics2DContact(static_cast<std::size_t>(index), contact)) {
        return 0;
    }
    *first = contact.first.value;
    *second = contact.second.value;
    point[0] = contact.point.x;
    point[1] = contact.point.y;
    normal[0] = contact.normal.x;
    normal[1] = contact.normal.y;
    *penetration = contact.penetration;
    *sensor = contact.sensor ? 1 : 0;
    return 1;
}

int physics2DContactV2Bridge(const int index, std::uint64_t* first, std::uint64_t* second,
                             float* point, float* normal, float* penetration, float* normalImpulse,
                             int* sensor) {
    if (!g_physics2DContact || index < 0 || first == nullptr || second == nullptr ||
        point == nullptr || normal == nullptr || penetration == nullptr ||
        normalImpulse == nullptr || sensor == nullptr) {
        return 0;
    }
    hbn::script::ScriptPhysics2DContact contact;
    if (!g_physics2DContact(static_cast<std::size_t>(index), contact)) {
        return 0;
    }
    *first = contact.first.value;
    *second = contact.second.value;
    point[0] = contact.point.x;
    point[1] = contact.point.y;
    normal[0] = contact.normal.x;
    normal[1] = contact.normal.y;
    *penetration = contact.penetration;
    *normalImpulse = contact.normalImpulse;
    *sensor = contact.sensor ? 1 : 0;
    return 1;
}

int physics2DContactEventCountBridge() {
    if (!g_physics2DContactEventCount) {
        return 0;
    }
    return static_cast<int>(std::min<std::size_t>(g_physics2DContactEventCount(), 2147483647U));
}

int physics2DContactEventBridge(const int index, std::uint64_t* first, std::uint64_t* second,
                                float* point, float* normal, float* penetration, int* sensor,
                                int* phase) {
    if (!g_physics2DContactEvent || index < 0 || first == nullptr || second == nullptr ||
        point == nullptr || normal == nullptr || penetration == nullptr || sensor == nullptr ||
        phase == nullptr) {
        return 0;
    }
    hbn::script::ScriptPhysics2DContactEvent event;
    if (!g_physics2DContactEvent(static_cast<std::size_t>(index), event)) {
        return 0;
    }
    *first = event.contact.first.value;
    *second = event.contact.second.value;
    point[0] = event.contact.point.x;
    point[1] = event.contact.point.y;
    normal[0] = event.contact.normal.x;
    normal[1] = event.contact.normal.y;
    *penetration = event.contact.penetration;
    *sensor = event.contact.sensor ? 1 : 0;
    *phase = static_cast<int>(event.phase);
    return 1;
}

int physics2DContactEventV2Bridge(const int index, std::uint64_t* first, std::uint64_t* second,
                                  float* point, float* normal, float* penetration,
                                  float* normalImpulse, int* sensor, int* phase) {
    if (!g_physics2DContactEvent || index < 0 || first == nullptr || second == nullptr ||
        point == nullptr || normal == nullptr || penetration == nullptr ||
        normalImpulse == nullptr || sensor == nullptr || phase == nullptr) {
        return 0;
    }
    hbn::script::ScriptPhysics2DContactEvent event;
    if (!g_physics2DContactEvent(static_cast<std::size_t>(index), event)) {
        return 0;
    }
    *first = event.contact.first.value;
    *second = event.contact.second.value;
    point[0] = event.contact.point.x;
    point[1] = event.contact.point.y;
    normal[0] = event.contact.normal.x;
    normal[1] = event.contact.normal.y;
    *penetration = event.contact.penetration;
    *normalImpulse = event.contact.normalImpulse;
    *sensor = event.contact.sensor ? 1 : 0;
    *phase = static_cast<int>(event.phase);
    return 1;
}

int physics2DCharacterBridge(const std::uint64_t entity, const std::uint32_t operation,
                             const float valueX, const float valueY, const float deltaSeconds,
                             const float radius, const float height, const float maxSlopeAngle,
                             const std::uint32_t mask, const int useGravity, float* position,
                             float* velocity, float* groundNormal, float* groundVelocity,
                             int* grounded, int* steepGround) {
    if (!g_physics2DCharacter || position == nullptr || velocity == nullptr ||
        groundNormal == nullptr || groundVelocity == nullptr || grounded == nullptr ||
        steepGround == nullptr) {
        return 0;
    }
    hbn::script::ScriptPhysics2DCharacterSettings settings;
    settings.radius = radius;
    settings.height = height;
    settings.maxSlopeAngle = maxSlopeAngle;
    settings.mask = mask;
    settings.useGravity = useGravity != 0;
    hbn::script::ScriptPhysics2DCharacterState state;
    if (!g_physics2DCharacter(
            hbn::PersistentId(entity),
            static_cast<hbn::script::ScriptPhysics2DCharacterOperation>(operation),
            hbn::Vec2{valueX, valueY}, deltaSeconds, settings, state)) {
        return 0;
    }
    position[0] = state.position.x;
    position[1] = state.position.y;
    velocity[0] = state.velocity.x;
    velocity[1] = state.velocity.y;
    groundNormal[0] = state.groundNormal.x;
    groundNormal[1] = state.groundNormal.y;
    groundVelocity[0] = state.groundVelocity.x;
    groundVelocity[1] = state.groundVelocity.y;
    *grounded = state.grounded ? 1 : 0;
    *steepGround = state.steepGround ? 1 : 0;
    return 1;
}

int jointBridge(const std::uint64_t joint, const std::uint64_t first, const std::uint64_t second,
                const std::uint32_t operation, const std::uint32_t type, const float anchorAX,
                const float anchorAY, const float anchorAZ, const float anchorBX,
                const float anchorBY, const float anchorBZ, const float axisX, const float axisY,
                const float axisZ, const float minDistance, const float maxDistance,
                const float minAngle, const float maxAngle) {
    if (!g_joint) {
        return 0;
    }
    hbn::script::ScriptJointSettings settings;
    switch (static_cast<hbn::script::ScriptJointType>(type)) {
    case hbn::script::ScriptJointType::Fixed:
    case hbn::script::ScriptJointType::Hinge:
    case hbn::script::ScriptJointType::Distance:
        settings.type = static_cast<hbn::script::ScriptJointType>(type);
        break;
    default:
        return 0;
    }
    settings.anchorA = {anchorAX, anchorAY, anchorAZ};
    settings.anchorB = {anchorBX, anchorBY, anchorBZ};
    settings.axis = {axisX, axisY, axisZ};
    settings.minDistance = minDistance;
    settings.maxDistance = maxDistance;
    settings.minAngle = minAngle;
    settings.maxAngle = maxAngle;
    return g_joint(hbn::PersistentId(joint), hbn::PersistentId(first), hbn::PersistentId(second),
                   static_cast<hbn::script::ScriptJointOperation>(operation), settings)
               ? 1
               : 0;
}

int ragdollBridge(const std::uint8_t* data, const int count, const std::uint32_t layer,
                  const std::uint32_t mask, const int useGravity, const int destroy) {
    if (!g_ragdoll || data == nullptr || count <= 0) {
        return 0;
    }
    const auto* bones = reinterpret_cast<const hbn::script::ScriptRagdollBone*>(data);
    hbn::script::ScriptRagdollConfig config;
    config.bones.assign(bones, bones + count);
    config.layer = layer;
    config.mask = mask;
    config.useGravity = useGravity != 0;
    return g_ragdoll(config, destroy != 0) ? 1 : 0;
}

int vehicleBridge(const std::uint64_t vehicle, const std::uint64_t chassis,
                  const std::uint8_t* wheels, const int count, const std::uint32_t operation,
                  const float forwardInput, const float rightInput, const float brakeInput,
                  const int handbrake, const float upX, const float upY, const float upZ,
                  const float forwardX, const float forwardY, const float forwardZ,
                  const float maxPitchRollAngle, const float maxEngineTorque,
                  const std::uint8_t* torqueCurve, const int torqueCount, const float engineIdleRPM,
                  const float engineMaxRPM, const float differentialTorqueSplit,
                  const float antiRollBarStiffness) {
    if (!g_vehicle) {
        return 0;
    }
    hbn::script::ScriptVehicleConfig config;
    if (count > 0) {
        if (wheels == nullptr) {
            return 0;
        }
        const auto* source = reinterpret_cast<const hbn::script::ScriptVehicleWheel*>(wheels);
        config.wheels.assign(source, source + count);
    }
    if (torqueCount > 0) {
        if (torqueCurve == nullptr) {
            return 0;
        }
        const auto* source =
            reinterpret_cast<const hbn::script::ScriptVehicleTorquePoint*>(torqueCurve);
        config.engineTorqueCurve.assign(source, source + torqueCount);
    }
    config.up = {upX, upY, upZ};
    config.forward = {forwardX, forwardY, forwardZ};
    config.maxPitchRollAngle = maxPitchRollAngle;
    config.maxEngineTorque = maxEngineTorque;
    config.engineIdleRPM = engineIdleRPM;
    config.engineMaxRPM = engineMaxRPM;
    config.differentialTorqueSplit = differentialTorqueSplit;
    config.antiRollBarStiffness = antiRollBarStiffness;
    return g_vehicle(hbn::PersistentId(vehicle), hbn::PersistentId(chassis),
                     static_cast<hbn::script::ScriptVehicleOperation>(operation), config,
                     forwardInput, rightInput, brakeInput, handbrake != 0)
               ? 1
               : 0;
}

int characterBridge(const std::uint64_t entity, const std::uint32_t operation, const float valueX,
                    const float valueY, const float valueZ, const float rotationX,
                    const float rotationY, const float rotationZ, const float rotationW,
                    const float deltaSeconds, const float radius, const float height,
                    const float mass, const float maxStrength, const float maxSlopeAngle,
                    const std::uint32_t mask, const int useGravity, float* outPosition,
                    float* outRotation, float* outVelocity, float* outGroundNormal,
                    float* outGroundVelocity, int* outGrounded, int* outSteepGround) {
    if (!g_character || outPosition == nullptr || outRotation == nullptr ||
        outVelocity == nullptr || outGroundNormal == nullptr || outGroundVelocity == nullptr ||
        outGrounded == nullptr || outSteepGround == nullptr) {
        return 0;
    }
    hbn::script::ScriptCharacterSettings settings;
    settings.radius = radius;
    settings.height = height;
    settings.mass = mass;
    settings.maxStrength = maxStrength;
    settings.maxSlopeAngle = maxSlopeAngle;
    settings.mask = mask;
    settings.useGravity = useGravity != 0;
    hbn::script::ScriptCharacterState state;
    if (!g_character(hbn::PersistentId(entity),
                     static_cast<hbn::script::ScriptCharacterOperation>(operation),
                     hbn::Vec3{valueX, valueY, valueZ},
                     hbn::Quat{rotationX, rotationY, rotationZ, rotationW}, deltaSeconds, settings,
                     state)) {
        return 0;
    }
    outPosition[0] = state.position.x;
    outPosition[1] = state.position.y;
    outPosition[2] = state.position.z;
    outRotation[0] = state.rotation.x;
    outRotation[1] = state.rotation.y;
    outRotation[2] = state.rotation.z;
    outRotation[3] = state.rotation.w;
    outVelocity[0] = state.velocity.x;
    outVelocity[1] = state.velocity.y;
    outVelocity[2] = state.velocity.z;
    outGroundNormal[0] = state.groundNormal.x;
    outGroundNormal[1] = state.groundNormal.y;
    outGroundNormal[2] = state.groundNormal.z;
    outGroundVelocity[0] = state.groundVelocity.x;
    outGroundVelocity[1] = state.groundVelocity.y;
    outGroundVelocity[2] = state.groundVelocity.z;
    *outGrounded = state.grounded ? 1 : 0;
    *outSteepGround = state.steepGround ? 1 : 0;
    return 1;
}
const hbn::ScriptProperty* findScriptProperty(const std::uint64_t entity, const int index) {
    if (g_world == nullptr || index < 0) {
        return nullptr;
    }
    const entt::entity handle = g_world->lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return nullptr;
    }
    const auto* script = g_world->registry().try_get<hbn::Script>(handle);
    if (script == nullptr || static_cast<std::size_t>(index) >= script->properties.size()) {
        return nullptr;
    }
    return &script->properties[static_cast<std::size_t>(index)];
}

int copyUtf8(const std::string& text, std::uint8_t* buffer, const int capacity) {
    const int length = static_cast<int>(text.size());
    if (buffer != nullptr && capacity > 0) {
        const int copyLength = length < capacity ? length : capacity;
        std::memcpy(buffer, text.data(), static_cast<std::size_t>(copyLength));
    }
    return length;
}

int propertyCountBridge(const std::uint64_t entity) {
    if (g_world == nullptr) {
        return 0;
    }
    const entt::entity handle = g_world->lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return 0;
    }
    const auto* script = g_world->registry().try_get<hbn::Script>(handle);
    return script != nullptr ? static_cast<int>(script->properties.size()) : 0;
}

int propertyNameBridge(const std::uint64_t entity, const int index, std::uint8_t* buffer,
                       const int capacity) {
    const hbn::ScriptProperty* property = findScriptProperty(entity, index);
    return property != nullptr ? copyUtf8(property->name, buffer, capacity) : 0;
}

int propertyTypeBridge(const std::uint64_t entity, const int index) {
    const hbn::ScriptProperty* property = findScriptProperty(entity, index);
    return property != nullptr ? static_cast<int>(property->type) : -1;
}

int propertyBoolBridge(const std::uint64_t entity, const int index) {
    const hbn::ScriptProperty* property = findScriptProperty(entity, index);
    return property != nullptr && property->type == hbn::ScriptPropertyType::Bool
               ? (property->boolValue ? 1 : 0)
               : 0;
}

std::int64_t propertyIntBridge(const std::uint64_t entity, const int index) {
    const hbn::ScriptProperty* property = findScriptProperty(entity, index);
    return property != nullptr && property->type == hbn::ScriptPropertyType::Int
               ? property->intValue
               : 0;
}

float propertyFloatBridge(const std::uint64_t entity, const int index) {
    const hbn::ScriptProperty* property = findScriptProperty(entity, index);
    return property != nullptr && property->type == hbn::ScriptPropertyType::Float
               ? property->floatValue
               : 0.0F;
}

int propertyStringBridge(const std::uint64_t entity, const int index, std::uint8_t* buffer,
                         const int capacity) {
    const hbn::ScriptProperty* property = findScriptProperty(entity, index);
    if (property == nullptr) {
        return 0;
    }
    if (property->type == hbn::ScriptPropertyType::String) {
        return copyUtf8(property->stringValue, buffer, capacity);
    }
    if (property->type == hbn::ScriptPropertyType::Guid) {
        return copyUtf8(property->guidValue.toHex(), buffer, capacity);
    }
    return 0;
}

int propertyVec4Bridge(const std::uint64_t entity, const int index, float* values) {
    if (values == nullptr) {
        return 0;
    }
    const hbn::ScriptProperty* property = findScriptProperty(entity, index);
    if (property == nullptr) {
        return 0;
    }
    values[0] = 0.0F;
    values[1] = 0.0F;
    values[2] = 0.0F;
    values[3] = 0.0F;
    switch (property->type) {
    case hbn::ScriptPropertyType::Vec2:
        values[0] = property->vec2Value.x;
        values[1] = property->vec2Value.y;
        break;
    case hbn::ScriptPropertyType::Vec3:
        values[0] = property->vec3Value.x;
        values[1] = property->vec3Value.y;
        values[2] = property->vec3Value.z;
        break;
    case hbn::ScriptPropertyType::Vec4:
        values[0] = property->vec4Value.x;
        values[1] = property->vec4Value.y;
        values[2] = property->vec4Value.z;
        values[3] = property->vec4Value.w;
        break;
    default:
        return 0;
    }
    return 1;
}

hbn::script::ScriptState* findStateComponent(const std::uint64_t entity) {
    if (g_world == nullptr) {
        return nullptr;
    }
    const entt::entity handle = g_world->lookup(hbn::PersistentId(entity));
    if (handle == entt::null) {
        return nullptr;
    }
    return g_world->registry().try_get<hbn::script::ScriptState>(handle);
}

void stateBeginBridge(const std::uint64_t entity) {
    if (findStateComponent(entity) == nullptr) {
        g_stateEntity = 0;
        return;
    }
    g_stateBag.clear();
    g_stateEntity = entity;
}

void stateSetIntBridge(const std::uint64_t entity, const std::uint8_t* key, const int keyLength,
                       const std::int64_t value) {
    if (entity != g_stateEntity || key == nullptr || keyLength <= 0) {
        return;
    }
    g_stateBag.setInt(
        std::string(reinterpret_cast<const char*>(key), static_cast<std::size_t>(keyLength)),
        value);
}

void stateSetFloatBridge(const std::uint64_t entity, const std::uint8_t* key, const int keyLength,
                         const double value) {
    if (entity != g_stateEntity || key == nullptr || keyLength <= 0) {
        return;
    }
    g_stateBag.setFloat(
        std::string(reinterpret_cast<const char*>(key), static_cast<std::size_t>(keyLength)),
        value);
}

void stateSetBoolBridge(const std::uint64_t entity, const std::uint8_t* key, const int keyLength,
                        const int value) {
    if (entity != g_stateEntity || key == nullptr || keyLength <= 0) {
        return;
    }
    g_stateBag.setBool(
        std::string(reinterpret_cast<const char*>(key), static_cast<std::size_t>(keyLength)),
        value != 0);
}

void stateSetStringBridge(const std::uint64_t entity, const std::uint8_t* key, const int keyLength,
                          const std::uint8_t* value, const int valueLength) {
    if (entity != g_stateEntity || key == nullptr || keyLength <= 0) {
        return;
    }
    g_stateBag.setString(
        std::string(reinterpret_cast<const char*>(key), static_cast<std::size_t>(keyLength)),
        value != nullptr && valueLength > 0 ? std::string(reinterpret_cast<const char*>(value),
                                                          static_cast<std::size_t>(valueLength))
                                            : std::string());
}

void stateSetVec3Bridge(const std::uint64_t entity, const std::uint8_t* key, const int keyLength,
                        const float x, const float y, const float z) {
    if (entity != g_stateEntity || key == nullptr || keyLength <= 0) {
        return;
    }
    g_stateBag.setVec3(
        std::string(reinterpret_cast<const char*>(key), static_cast<std::size_t>(keyLength)),
        hbn::script::PropertyVec3{x, y, z});
}

void stateSetVec2Bridge(const std::uint64_t entity, const std::uint8_t* key, const int keyLength,
                        const float x, const float y) {
    if (entity != g_stateEntity || key == nullptr || keyLength <= 0) {
        return;
    }
    g_stateBag.setVec2(
        std::string(reinterpret_cast<const char*>(key), static_cast<std::size_t>(keyLength)),
        hbn::script::PropertyVec2{x, y});
}

void stateSetVec4Bridge(const std::uint64_t entity, const std::uint8_t* key, const int keyLength,
                        const float x, const float y, const float z, const float w) {
    if (entity != g_stateEntity || key == nullptr || keyLength <= 0) {
        return;
    }
    g_stateBag.setVec4(
        std::string(reinterpret_cast<const char*>(key), static_cast<std::size_t>(keyLength)),
        hbn::script::PropertyVec4{x, y, z, w});
}

void stateSetEntityBridge(const std::uint64_t entity, const std::uint8_t* key, const int keyLength,
                          const std::uint64_t value) {
    if (entity != g_stateEntity || key == nullptr || keyLength <= 0) {
        return;
    }
    g_stateBag.setEntity(
        std::string(reinterpret_cast<const char*>(key), static_cast<std::size_t>(keyLength)),
        hbn::PersistentId(value));
}
void stateEndBridge(const std::uint64_t entity) {
    if (entity != g_stateEntity) {
        return;
    }
    if (hbn::script::ScriptState* state = findStateComponent(entity)) {
        state->blob = g_stateBag.serialize();
    }
    g_stateEntity = 0;
    g_stateBag.clear();
}

void logBridge(const int level, const char* message, void*) {
    if (message == nullptr) {
        return;
    }
    if (level >= 2) {
        HBN_LOG_ERROR("script") << message;
    } else if (level == 1) {
        HBN_LOG_WARN("script") << message;
    } else {
        HBN_LOG_INFO("script") << message;
    }
}

std::wstring widen(const std::string& text) {
    if (text.empty()) {
        return {};
    }
    const int length =
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) {
        return {};
    }
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(),
                        length);
    return result;
}

bool fail(std::string message, std::string* error) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

} // namespace

bool initializeManagedHost(const ScriptServiceConfig& config, ManagedFunctions& functions,
                           std::string* error) {
    if (config.runtimeConfigPath.empty() || config.bootstrapAssemblyPath.empty()) {
        return fail("script runtime config and bootstrap assembly paths are required", error);
    }

    std::array<wchar_t, 32768> hostfxrPath{};
    std::size_t hostfxrPathSize = hostfxrPath.size();
    if (get_hostfxr_path(hostfxrPath.data(), &hostfxrPathSize, nullptr) != 0) {
        return fail("nethost could not locate hostfxr", error);
    }

    g_hostfxr = LoadLibraryW(hostfxrPath.data());
    if (g_hostfxr == nullptr) {
        return fail("failed to load hostfxr", error);
    }

    auto getInit = reinterpret_cast<hostfxr_initialize_for_runtime_config_fn>(
        GetProcAddress(g_hostfxr, "hostfxr_initialize_for_runtime_config"));
    auto getDelegate = reinterpret_cast<hostfxr_get_runtime_delegate_fn>(
        GetProcAddress(g_hostfxr, "hostfxr_get_runtime_delegate"));
    auto close = reinterpret_cast<hostfxr_close_fn>(GetProcAddress(g_hostfxr, "hostfxr_close"));
    if (getInit == nullptr || getDelegate == nullptr || close == nullptr) {
        return fail("hostfxr entry points are incomplete", error);
    }

    const std::wstring runtimeConfig = widen(config.runtimeConfigPath);
    hostfxr_handle context = nullptr;
    const int initResult = getInit(runtimeConfig.c_str(), nullptr, &context);
    if (initResult < 0 || context == nullptr) {
        return fail("hostfxr initialization failed: " + std::to_string(initResult), error);
    }

    void* delegate = nullptr;
    const int delegateResult =
        getDelegate(context, hdt_load_assembly_and_get_function_pointer, &delegate);
    close(context);
    auto loadAssembly = reinterpret_cast<load_assembly_and_get_function_pointer_fn>(delegate);
    if (delegateResult < 0 || loadAssembly == nullptr) {
        return fail("hostfxr did not provide the assembly loader delegate", error);
    }

    const std::wstring bootstrapPath = widen(config.bootstrapAssemblyPath);
    const std::wstring bootstrapType = widen(kScriptBootstrapType);
    auto acquire = [&](const wchar_t* method, void** out) {
        *out = nullptr;
        void* pointer = nullptr;
        const int result = loadAssembly(bootstrapPath.c_str(), bootstrapType.c_str(), method,
                                        UNMANAGEDCALLERSONLY_METHOD, nullptr, &pointer);
        if (result < 0 || pointer == nullptr) {
            return false;
        }
        *out = pointer;
        return true;
    };

    if (!acquire(L"Initialize", reinterpret_cast<void**>(&functions.initialize)) ||
        !acquire(L"LoadProject", reinterpret_cast<void**>(&functions.loadProject)) ||
        !acquire(L"ReloadProject", reinterpret_cast<void**>(&functions.reloadProject)) ||
        !acquire(L"CreateInstance", reinterpret_cast<void**>(&functions.createInstance)) ||
        !acquire(L"DestroyInstance", reinterpret_cast<void**>(&functions.destroyInstance)) ||
        !acquire(L"GetAbiVersion", reinterpret_cast<void**>(&functions.getAbiVersion)) ||
        !acquire(L"Update", reinterpret_cast<void**>(&functions.update)) ||
        !acquire(L"UpdateOne", reinterpret_cast<void**>(&functions.updateOne)) ||
        !acquire(L"RestoreStateInt", reinterpret_cast<void**>(&functions.restoreStateInt)) ||
        !acquire(L"RestoreStateFloat", reinterpret_cast<void**>(&functions.restoreStateFloat)) ||
        !acquire(L"RestoreStateBool", reinterpret_cast<void**>(&functions.restoreStateBool)) ||
        !acquire(L"RestoreStateString", reinterpret_cast<void**>(&functions.restoreStateString)) ||
        !acquire(L"RestoreStateVec3", reinterpret_cast<void**>(&functions.restoreStateVec3)) ||
        !acquire(L"RestoreStateVec2", reinterpret_cast<void**>(&functions.restoreStateVec2)) ||
        !acquire(L"RestoreStateVec4", reinterpret_cast<void**>(&functions.restoreStateVec4)) ||
        !acquire(L"RestoreStateEntity", reinterpret_cast<void**>(&functions.restoreStateEntity)) ||
        !acquire(L"GetStateInt", reinterpret_cast<void**>(&functions.getStateInt)) ||
        !acquire(L"SetStateInt", reinterpret_cast<void**>(&functions.setStateInt)) ||
        !acquire(L"GetTypeCount", reinterpret_cast<void**>(&functions.getTypeCount)) ||
        !acquire(L"GetInstanceCount", reinterpret_cast<void**>(&functions.getInstanceCount)) ||
        !acquire(L"GetDisabledCount", reinterpret_cast<void**>(&functions.getDisabledCount)) ||
        !acquire(L"GetExceptionCount", reinterpret_cast<void**>(&functions.getExceptionCount)) ||
        !acquire(L"GetTypeName", reinterpret_cast<void**>(&functions.getTypeName)) ||
        !acquire(L"GetTypeFieldCount", reinterpret_cast<void**>(&functions.getTypeFieldCount)) ||
        !acquire(L"GetTypeFieldName", reinterpret_cast<void**>(&functions.getTypeFieldName)) ||
        !acquire(L"GetTypeFieldType", reinterpret_cast<void**>(&functions.getTypeFieldType)) ||
        !acquire(L"GetLastError", reinterpret_cast<void**>(&functions.getLastError)) ||
        !acquire(L"Shutdown", reinterpret_cast<void**>(&functions.shutdownHost)) ||
        !acquire(L"RunBehaviorTreeNode",
                 reinterpret_cast<void**>(&functions.runBehaviorTreeNode)) ||
        !acquire(L"DispatchUiEvent", reinterpret_cast<void**>(&functions.dispatchUiEvent)) ||
        !acquire(L"DispatchAnimationEvent",
                 reinterpret_cast<void**>(&functions.dispatchAnimationEvent))) {
        return fail("managed bootstrap entry points are incomplete", error);
    }
    if (!isManagedScriptHostAbiCompatible(functions)) {
        return fail("managed script ABI version does not match native host", error);
    }

    HostApiV1 api;
    api.abiVersion = kScriptHostAbiVersion;
    api.log = &logBridge;
    api.getTransform = &getTransformBridge;
    api.setTransform = &setTransformBridge;
    api.entityAlive = &entityAliveBridge;
    api.destroyEntity = &destroyEntityBridge;
    api.createEntity = &createEntityBridge;
    api.propertyCount = &propertyCountBridge;
    api.propertyName = &propertyNameBridge;
    api.propertyType = &propertyTypeBridge;
    api.propertyBool = &propertyBoolBridge;
    api.propertyInt = &propertyIntBridge;
    api.propertyFloat = &propertyFloatBridge;
    api.propertyString = &propertyStringBridge;
    api.propertyVec4 = &propertyVec4Bridge;
    api.stateBegin = &stateBeginBridge;
    api.stateSetInt = &stateSetIntBridge;
    api.stateSetFloat = &stateSetFloatBridge;
    api.stateSetBool = &stateSetBoolBridge;
    api.stateSetString = &stateSetStringBridge;
    api.stateSetVec3 = &stateSetVec3Bridge;
    api.stateSetVec2 = &stateSetVec2Bridge;
    api.stateSetVec4 = &stateSetVec4Bridge;
    api.stateSetEntity = &stateSetEntityBridge;
    api.stateEnd = &stateEndBridge;
    api.componentHas = &componentHasBridge;
    api.componentGet = &componentGetBridge;
    api.componentSet = &componentSetBridge;
    api.addComponent = &componentAddBridge;
    api.removeComponent = &componentRemoveBridge;
    api.getEntityName = &getEntityNameBridge;
    api.setEntityName = &setEntityNameBridge;
    api.findEntityByName = &findEntityByNameBridge;
    api.componentCount = &componentCountBridge;
    api.queryComponent = &queryComponentBridge;
    api.getParent = &getParentBridge;
    api.setParent = &setParentBridge;
    api.getChildren = &getChildrenBridge;
    api.attachScript = &attachScriptBridge;
    api.detachScript = &detachScriptBridge;
    api.getInput = &getInputBridge;
    api.loadScene = &loadSceneBridge;
    api.assetExists = &assetExistsBridge;
    api.assetVariantSet = &assetVariantSetBridge;
    api.assetVariantSetGroup = &assetVariantSetGroupBridge;
    api.assetVariantActive = &assetVariantActiveBridge;
    api.assetVariantStatus = &assetVariantStatusBridge;
    api.audioPlay = &audioPlayBridge;
    api.uiSetText = &uiSetTextBridge;
    api.uiSetVisible = &uiSetVisibleBridge;
    api.uiLoadDocument = &uiLoadDocumentBridge;
    api.uiLoadDocumentFromMemory = &uiLoadDocumentFromMemoryBridge;
    api.uiUnloadDocument = &uiUnloadDocumentBridge;
    api.uiFindDocument = &uiFindDocumentBridge;
    api.uiDocumentCount = &uiDocumentCountBridge;
    api.uiDocumentAt = &uiDocumentAtBridge;
    api.uiElementExists = &uiElementExistsBridge;
    api.uiGetText = &uiGetTextBridge;
    api.uiSetValue = &uiSetValueBridge;
    api.uiGetValue = &uiGetValueBridge;
    api.uiSetStyle = &uiSetStyleBridge;
    api.uiBindData = &uiBindDataBridge;
    api.uiSetData = &uiSetDataBridge;
    api.uiGetData = &uiGetDataBridge;
    api.uiSubscribe = &uiSubscribeBridge;
    api.uiUnsubscribe = &uiUnsubscribeBridge;
    api.uiCaptureState = &uiCaptureStateBridge;
    api.uiDocumentValid = &uiDocumentValidBridge;
    api.uiDocumentVisible = &uiDocumentVisibleBridge;
    api.uiDocumentSetText = &uiDocumentSetTextBridge;
    api.uiDocumentSetVisible = &uiDocumentSetVisibleBridge;
    api.physicsRaycast = &physicsRaycastBridge;
    api.physicsApply = &physicsApplyBridge;
    api.physicsVelocity = &physicsVelocityBridge;
    api.joint = &jointBridge;
    api.character = &characterBridge;
    api.ragdoll = &ragdollBridge;
    api.vehicle = &vehicleBridge;
    api.vfxGet = &vfxGetBridge;
    api.vfxSet = &vfxSetBridge;
    api.vfxAdd = &vfxAddBridge;
    api.vfxRemove = &vfxRemoveBridge;
    api.vfxOp = &vfxOpBridge;
    api.behaviorTreeSet = &behaviorTreeSetBridge;
    api.behaviorTreeGet = &behaviorTreeGetBridge;
    api.behaviorTreeControl = &behaviorTreeControlBridge;
    api.behaviorTreeEnabled = &behaviorTreeEnabledBridge;
    api.behaviorTreeStatus = &behaviorTreeStatusBridge;
    api.navSamplePosition = &navSamplePositionBridge;
    api.navPathPending = &navPathPendingBridge;
    api.navWarp = &navWarpBridge;
    api.physics2DRaycast = &physics2DRaycastBridge;
    api.physics2DApply = &physics2DApplyBridge;
    api.physics2DVelocity = &physics2DVelocityBridge;
    api.physics2DLayerCollision = &physics2DLayerCollisionBridge;
    api.physics2DLayerCollisionQuery = &physics2DLayerCollisionQueryBridge;
    api.physics2DVehicle = &physics2DVehicleBridge;
    api.physics2DJoint = &physics2DJointBridge;
    api.physics2DContactCount = &physics2DContactCountBridge;
    api.physics2DContact = &physics2DContactBridge;
    api.physics2DContactEventCount = &physics2DContactEventCountBridge;
    api.physics2DContactEvent = &physics2DContactEventBridge;
    api.physics2DContactV2 = &physics2DContactV2Bridge;
    api.physics2DContactEventV2 = &physics2DContactEventV2Bridge;
    api.physics2DCharacter = &physics2DCharacterBridge;
    api.videoGet = &videoGetBridge;
    api.videoSet = &videoSetBridge;
    api.videoAdd = &videoAddBridge;
    api.videoRemove = &videoRemoveBridge;
    api.videoOp = &videoOpBridge;
    api.videoStatus = &videoStatusBridge;
    api.hasScript = &hasScriptBridge;
    api.prefabExists = &prefabExistsBridge;
    api.prefabInstantiate = &prefabInstantiateBridge;
    api.physics2DAngularVelocity = &physics2DAngularVelocityBridge;
    api.physics2DApplyV2 = &physics2DApplyV2Bridge;
    api.physics2DOverlap = &physics2DOverlapBridge;
    api.inputQuery = &inputQueryBridge;
    api.sceneRequest = &sceneRequestBridge;
    api.sceneStatus = &sceneStatusBridge;
    api.animatorParameter = &animatorParameterBridge;
    api.animatorLayerState = &animatorLayerStateBridge;
    api.animatorGetState = &animatorGetStateBridge;
    api.animatorOp = &animatorOpBridge;
    api.animatorClipCount = &animatorClipCountBridge;
    api.animatorGetClip = &animatorGetClipBridge;
    api.animatorClipDuration = &animatorClipDurationBridge;
    api.animatorMorph = &animatorMorphBridge;
    api.animatorIK = &animatorIKBridge;
    api.audioPlayEx = &audioPlayExBridge;
    api.audioVoiceOp = &audioVoiceOpBridge;
    api.audioBusGain = &audioBusGainBridge;
    api.audioListener = &audioListenerBridge;
    api.assetOp = &assetOpBridge;
    api.l10nOp = &l10nOpBridge;
    api.sceneSave = &sceneSaveBridge;
    api.debugLine = &debugLineBridge;
    api.debugSphere = &debugSphereBridge;
    const int result = functions.initialize(&api);
    if (result != 0) {
        return fail("managed script bootstrap initialization failed: " + std::to_string(result),
                    error);
    }
    return true;
}

void shutdownManagedHost() {
    g_world = nullptr;
    g_sceneLoader = {};
    g_assetExists = {};
    g_assetVariants = {};
    g_audioPlay = {};
    g_audioPlayEx = {};
    g_audioVoiceOp = {};
    g_audioBusGain = {};
    g_audioListener = {};
    g_assetOp = {};
    g_l10n = {};
    g_sceneSave = {};
    g_entityCreate = {};
    g_componentAdd = {};
    g_componentRemove = {};
    g_entityNameGet = {};
    g_entityNameSet = {};
    g_entityFindByName = {};
    g_componentCount = {};
    g_componentQuery = {};
    g_entityParentGet = {};
    g_entityParentSet = {};
    g_entityChildrenGet = {};
    g_scriptAttach = {};
    g_scriptDetach = {};
    g_prefabExists = {};
    g_prefabInstantiate = {};
    g_videoStatus = {};
    g_uiSetText = {};
    g_uiSetVisible = {};
    g_uiDocuments = {};
    g_physicsRaycast = {};
    g_physicsApply = {};
    g_physicsVelocity = {};
    g_physics2DRaycast = {};
    g_physics2DApply = {};
    g_physics2DApplyV2 = {};
    g_physics2DOverlap = {};
    g_physics2DVelocity = {};
    g_physics2DLayerCollision = {};
    g_physics2DLayerCollisionQuery = {};
    g_physics2DVehicle = {};
    g_physics2DAngularVelocity = {};
    g_physics2DJoint = {};
    g_physics2DContactCount = {};
    g_physics2DContact = {};
    g_physics2DContactEventCount = {};
    g_physics2DContactEvent = {};
    g_physics2DCharacter = {};
    g_joint = {};
    g_character = {};
    g_ragdoll = {};
    g_vehicle = {};
    g_behaviorTree = {};
    g_nav = {};
    g_debugDraw = {};
    g_inputQuery = {};
    g_sceneRequest = {};
    g_sceneStatus = {};
    g_animatorParameter = {};
    g_animatorLayerState = {};
    g_animatorGetState = {};
    g_animatorOp = {};
    g_animatorClipCount = {};
    g_animatorGetClip = {};
    g_animatorClipDuration = {};
}

void setManagedWorld(hbn::World* world) { g_world = world; }

void setManagedDebugDraw(ScriptDebugDrawCallback handler) { g_debugDraw = std::move(handler); }

void setManagedInput(const ScriptInputState& input) { g_input = input; }

void setManagedInputQuery(ScriptInputQueryCallback callback) { g_inputQuery = std::move(callback); }

void setManagedSceneRequest(ScriptSceneRequestCallback callback) {
    g_sceneRequest = std::move(callback);
}

void setManagedSceneStatus(ScriptSceneStatusCallback callback) {
    g_sceneStatus = std::move(callback);
}

void setManagedAnimatorParameter(ScriptAnimatorParameterCallback callback) {
    g_animatorParameter = std::move(callback);
}

void setManagedAnimatorLayerState(ScriptAnimatorLayerStateCallback callback) {
    g_animatorLayerState = std::move(callback);
}

void setManagedAnimatorGetState(ScriptAnimatorGetStateCallback callback) {
    g_animatorGetState = std::move(callback);
}

void setManagedAnimatorOp(ScriptAnimatorOpCallback callback) { g_animatorOp = std::move(callback); }

void setManagedAnimatorClipCount(ScriptAnimatorClipCountCallback callback) {
    g_animatorClipCount = std::move(callback);
}

void setManagedAnimatorGetClip(ScriptAnimatorGetClipCallback callback) {
    g_animatorGetClip = std::move(callback);
}

void setManagedAnimatorClipDuration(ScriptAnimatorClipDurationCallback callback) {
    g_animatorClipDuration = std::move(callback);
}

void setManagedAnimatorMorph(ScriptAnimatorMorphCallback callback) {
    g_animatorMorph = std::move(callback);
}

void setManagedAnimatorIK(ScriptAnimatorIKCallback callback) { g_animatorIK = std::move(callback); }

void setManagedAudioPlayEx(ScriptAudioPlayExCallback callback) {
    g_audioPlayEx = std::move(callback);
}

void setManagedAudioVoiceOp(ScriptAudioVoiceOpCallback callback) {
    g_audioVoiceOp = std::move(callback);
}

void setManagedAudioBusGain(ScriptAudioBusGainCallback callback) {
    g_audioBusGain = std::move(callback);
}

void setManagedAudioListener(ScriptAudioListenerCallback callback) {
    g_audioListener = std::move(callback);
}

void setManagedAssetOp(ScriptAssetOpCallback callback) { g_assetOp = std::move(callback); }

void setManagedL10n(ScriptL10nCallback callback) { g_l10n = std::move(callback); }

void setManagedSceneSave(std::function<bool(std::string_view)> handler) {
    g_sceneSave = std::move(handler);
}

void setManagedSceneLoader(std::function<bool(std::string_view, std::string*)> handler) {
    g_sceneLoader = std::move(handler);
}

void setManagedAssetExists(std::function<bool(std::string_view)> handler) {
    g_assetExists = std::move(handler);
}

void setManagedAssetVariantCallbacks(hbn::script::ScriptAssetVariantCallbacks callbacks) {
    g_assetVariants = std::move(callbacks);
}

void setManagedAudioPlay(std::function<bool(std::string_view, bool)> handler) {
    g_audioPlay = std::move(handler);
}

void setManagedEntityCreate(ScriptEntityCreateCallback handler) {
    g_entityCreate = std::move(handler);
}

void setManagedComponentAdd(ScriptComponentAddCallback handler) {
    g_componentAdd = std::move(handler);
}

void setManagedComponentRemove(ScriptComponentRemoveCallback handler) {
    g_componentRemove = std::move(handler);
}

void setManagedEntityNameGet(ScriptEntityNameGetCallback handler) {
    g_entityNameGet = std::move(handler);
}

void setManagedEntityNameSet(ScriptEntityNameSetCallback handler) {
    g_entityNameSet = std::move(handler);
}

void setManagedEntityFindByName(ScriptEntityFindByNameCallback handler) {
    g_entityFindByName = std::move(handler);
}

void setManagedComponentCount(ScriptComponentCountCallback handler) {
    g_componentCount = std::move(handler);
}

void setManagedComponentQuery(ScriptComponentQueryCallback handler) {
    g_componentQuery = std::move(handler);
}

void setManagedEntityParentGet(ScriptEntityParentGetCallback handler) {
    g_entityParentGet = std::move(handler);
}

void setManagedEntityParentSet(ScriptEntityParentSetCallback handler) {
    g_entityParentSet = std::move(handler);
}

void setManagedEntityChildrenGet(ScriptEntityChildrenGetCallback handler) {
    g_entityChildrenGet = std::move(handler);
}

void setManagedScriptAttach(ScriptAttachCallback handler) { g_scriptAttach = std::move(handler); }

void setManagedScriptDetach(ScriptDetachCallback handler) { g_scriptDetach = std::move(handler); }

void setManagedPrefabExists(ScriptPrefabExistsCallback handler) {
    g_prefabExists = std::move(handler);
}

void setManagedPrefabInstantiate(ScriptPrefabInstantiateCallback handler) {
    g_prefabInstantiate = std::move(handler);
}

void setManagedVideoStatus(ScriptVideoStatusCallback handler) {
    g_videoStatus = std::move(handler);
}

void setManagedUiSetText(std::function<bool(std::string_view, std::string_view)> handler) {
    g_uiSetText = std::move(handler);
}

void setManagedUiSetVisible(std::function<bool(std::string_view, bool)> handler) {
    g_uiSetVisible = std::move(handler);
}

void setManagedUiDocumentCallbacks(ScriptUiDocumentCallbacks callbacks) {
    g_uiDocuments = std::move(callbacks);
}

void setManagedPhysicsRaycast(ScriptPhysicsRaycastCallback handler) {
    g_physicsRaycast = std::move(handler);
}

void setManagedPhysicsApply(ScriptPhysicsApplyCallback handler) {
    g_physicsApply = std::move(handler);
}

void setManagedPhysicsVelocity(ScriptPhysicsVelocityCallback handler) {
    g_physicsVelocity = std::move(handler);
}

void setManagedNav(ScriptNavCallbacks callbacks) { g_nav = std::move(callbacks); }

void setManagedPhysics2DRaycast(ScriptPhysics2DRaycastCallback handler) {
    g_physics2DRaycast = std::move(handler);
}

void setManagedPhysics2DApply(ScriptPhysics2DApplyCallback handler) {
    g_physics2DApply = std::move(handler);
}

void setManagedPhysics2DApplyV2(ScriptPhysics2DApplyV2Callback handler) {
    g_physics2DApplyV2 = std::move(handler);
}

void setManagedPhysics2DOverlap(ScriptPhysics2DOverlapCallback handler) {
    g_physics2DOverlap = std::move(handler);
}

void setManagedPhysics2DVelocity(ScriptPhysics2DVelocityCallback handler) {
    g_physics2DVelocity = std::move(handler);
}

void setManagedPhysics2DAngularVelocity(ScriptPhysics2DAngularVelocityCallback handler) {
    g_physics2DAngularVelocity = std::move(handler);
}

void setManagedPhysics2DLayerCollision(ScriptPhysics2DLayerCollisionCallback handler) {
    g_physics2DLayerCollision = std::move(handler);
}

void setManagedPhysics2DLayerCollisionQuery(ScriptPhysics2DLayerCollisionQueryCallback handler) {
    g_physics2DLayerCollisionQuery = std::move(handler);
}

void setManagedPhysics2DVehicle(ScriptPhysics2DVehicleCallback handler) {
    g_physics2DVehicle = std::move(handler);
}

void setManagedPhysics2DJoint(ScriptPhysics2DJointCallback handler) {
    g_physics2DJoint = std::move(handler);
}

void setManagedPhysics2DContactCount(ScriptPhysics2DContactCountCallback handler) {
    g_physics2DContactCount = std::move(handler);
}

void setManagedPhysics2DContact(ScriptPhysics2DContactCallback handler) {
    g_physics2DContact = std::move(handler);
}

void setManagedPhysics2DContactEventCount(ScriptPhysics2DContactEventCountCallback handler) {
    g_physics2DContactEventCount = std::move(handler);
}

void setManagedPhysics2DContactEvent(ScriptPhysics2DContactEventCallback handler) {
    g_physics2DContactEvent = std::move(handler);
}

void setManagedPhysics2DCharacter(ScriptPhysics2DCharacterCallback handler) {
    g_physics2DCharacter = std::move(handler);
}

void setManagedJoint(ScriptJointCallback handler) { g_joint = std::move(handler); }

void setManagedRagdoll(ScriptRagdollCallback handler) { g_ragdoll = std::move(handler); }

void setManagedVehicle(ScriptVehicleCallback handler) { g_vehicle = std::move(handler); }

void setManagedCharacter(ScriptCharacterCallback handler) { g_character = std::move(handler); }

void setManagedBehaviorTree(ScriptBehaviorTreeCallbacks callbacks) {
    g_behaviorTree = std::move(callbacks);
}

} // namespace hbn::script::detail
