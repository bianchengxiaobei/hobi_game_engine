#include <hbn/scene/prefab.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/world/command_buffer.hpp>

#include <hbn/world/persistent_id_index.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <limits>
#include <span>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(HBN_HAS_PARCEL)
#include <parcel/scene/component_codec.hpp>
#include <parcel/scene/scene_data.hpp>
#endif

namespace hbn::scene {

struct Prefab::Impl {
    std::unique_ptr<World> staging;
    PersistentId root{};
    asset::AssetGuid guid{};
    std::size_t entities = 0;
};

namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

#if defined(HBN_HAS_PARCEL)

bool buildSubset(const parcel::scene::SceneData& source, PersistentId root,
                 parcel::scene::SceneData& subset, std::string* error) {
    if (!root.valid()) {
        return fail(error, "prefab root id is invalid");
    }
    if (source.FindEntity(parcel::scene::SceneEntityId{root.value}) == nullptr) {
        return fail(error, "prefab root is not present in the scene");
    }

    std::unordered_map<std::uint64_t, std::uint64_t> parents;
    parents.reserve(source.entities.size());
    for (const parcel::scene::SceneEntityRecord& record : source.entities) {
        parents.emplace(record.id.value, record.parent.value);
    }

    std::unordered_set<std::uint64_t> included{root.value};
    bool changed = true;
    while (changed) {
        changed = false;
        for (const parcel::scene::SceneEntityRecord& record : source.entities) {
            if (included.contains(record.id.value)) {
                continue;
            }
            const auto parent = parents.find(record.id.value);
            if (parent != parents.end() && included.contains(parent->second)) {
                included.insert(record.id.value);
                changed = true;
            }
        }
    }

    subset.pipeline_settings = source.pipeline_settings;
    subset.frame_settings = source.frame_settings;
    subset.post_process_profile = source.post_process_profile;
    subset.shadow_settings = source.shadow_settings;
    subset.volumetric_fog_profile = source.volumetric_fog_profile;
    subset.entities.reserve(included.size());
    for (const parcel::scene::SceneEntityRecord& record : source.entities) {
        if (!included.contains(record.id.value)) {
            continue;
        }
        parcel::scene::SceneEntityRecord copy = record;
        if (record.id.value == root.value) {
            copy.parent = parcel::scene::SceneEntityId{0};
        }
        subset.entities.push_back(std::move(copy));
    }

    for (const parcel::scene::ComponentChunk& chunk : source.components) {
        if (chunk.owners.size() != chunk.payloads.size()) {
            return fail(error, "prefab component chunk is malformed");
        }
        if (chunk.type == parcel::scene::kTransformComponentType) {
            for (std::size_t index = 0; index < chunk.owners.size(); ++index) {
                const std::uint64_t owner = chunk.owners[index].value;
                if (!included.contains(owner)) {
                    continue;
                }
                auto decoded =
                    parcel::scene::ComponentCodec<parcel::scene::TransformComponent>::Decode(
                        std::span<const std::byte>(chunk.payloads[index]));
                if (!decoded) {
                    return fail(error, decoded.GetError().ToString());
                }
                parcel::scene::SceneEntityRecord* record =
                    subset.FindEntity(parcel::scene::SceneEntityId{owner});
                if (record == nullptr) {
                    return fail(error, "prefab transform owner is missing");
                }
                record->transform.position = decoded.Value().position;
                record->transform.rotation = decoded.Value().rotation;
                record->transform.scale = decoded.Value().scale;
            }
            continue;
        }

        parcel::scene::ComponentChunk filtered;
        filtered.type = chunk.type;
        filtered.schema_version = chunk.schema_version;
        for (std::size_t index = 0; index < chunk.owners.size(); ++index) {
            if (!included.contains(chunk.owners[index].value)) {
                continue;
            }
            filtered.owners.push_back(chunk.owners[index]);
            filtered.payloads.push_back(chunk.payloads[index]);
        }
        if (!filtered.owners.empty()) {
            subset.components.push_back(std::move(filtered));
        }
    }
    return true;
}

#endif

template <typename T>
void copyComponent(const entt::registry& source, entt::registry& target, entt::entity sourceEntity,
                   entt::entity targetEntity, PrefabInstanceStats& stats) {
    if (const T* component = source.try_get<T>(sourceEntity)) {
        target.emplace<T>(targetEntity, *component);
        ++stats.components;
    }
}

struct SourceEntry {
    entt::entity entity = entt::null;
    PersistentId id{};
};

template <typename T>
void copyExistingComponent(const entt::registry& source, entt::registry& target,
                           const entt::entity sourceEntity, const entt::entity targetEntity,
                           PrefabOverrideStats& stats) {
    const T* sourceValue = source.try_get<T>(sourceEntity);
    if (sourceValue == nullptr) {
        return;
    }
    T* targetValue = target.try_get<T>(targetEntity);
    if (targetValue == nullptr) {
        return;
    }
    *targetValue = *sourceValue;
    ++stats.components;
}

template <typename T>
void syncComponentPresence(const entt::registry& source, entt::registry& target,
                           CommandBuffer& commands, const entt::entity sourceEntity,
                           const entt::entity targetEntity, PrefabOverrideStats& stats) {
    const T* sourceValue = source.try_get<T>(sourceEntity);
    const T* targetValue = target.try_get<T>(targetEntity);
    if (sourceValue != nullptr && targetValue == nullptr) {
        commands.addComponent<T>(targetEntity, *sourceValue);
        ++stats.addedComponents;
    } else if (sourceValue == nullptr && targetValue != nullptr) {
        commands.removeComponent<T>(targetEntity);
        ++stats.removedComponents;
    }
}

void copyOverrideComponents(const entt::registry& source, entt::registry& target,
                            CommandBuffer& commands, const entt::entity sourceEntity,
                            const entt::entity targetEntity, const bool copyTransform,
                            PrefabOverrideStats& stats) {
    const auto copy = [&](const auto& tag) {
        using T = std::decay_t<decltype(tag)>;
        copyExistingComponent<T>(source, target, sourceEntity, targetEntity, stats);
        syncComponentPresence<T>(source, target, commands, sourceEntity, targetEntity, stats);
    };
    copy(Name{});
    if (copyTransform) {
        copy(LocalTransform{});
    }
    copy(Layer{});
    copy(Disabled{});
    copy(Camera{});
    copy(Light{});
    copy(MeshRenderer{});
    copy(SpriteRenderer{});
    copy(SpriteMask{});
    copy(MaterialPropertyBlock{});
    copy(PlanarLight{});
    copy(PlanarShadowCaster{});
    copy(PlanarLightSettings{});
    copy(Decal{});
    copy(ReflectionProbe{});
    copy(LocalFogVolume{});
    copy(AudioSource{});
    copy(AudioListener{});
    copy(AudioReverbZone{});
    copy(RigidBody{});
    copy(Collider{});
    copy(RigidBody2D{});
    copy(Collider2D{});
    copy(MeshCollisionSettings{});
    copy(CompoundCollider{});
    copy(CharacterController{});
    copy(Destructible{});
    copy(Script{});
    copy(AnimationPlayer{});
    copy(AnimationBlendTree{});
    copy(AnimationGraph{});
    copy(AnimatorController{});
    copy(AnimationLOD{});
    copy(AnimationRig{});
    copy(SoftBody{});
    copy(MorphWeights{});
    copy(VideoPlayer{});
    copy(TimelinePlayerConfig{});
    copy(vfx::VfxEmitter{});

    const auto remapJoint = [&](const Joint& joint) {
        Joint result = joint;
        if (!joint.connected.valid()) {
            return result;
        }
        entt::entity sourceConnected = entt::null;
        for (const auto [entity, id] : source.view<const PersistentId>().each()) {
            if (id == joint.connected) {
                sourceConnected = entity;
                break;
            }
        }
        if (sourceConnected == entt::null) {
            result.connected = PersistentId::invalid();
            return result;
        }
        PersistentId sourceKey = joint.connected;
        if (const PrefabSource* entry = source.try_get<PrefabSource>(sourceConnected);
            entry != nullptr && entry->sourceId.valid()) {
            sourceKey = entry->sourceId;
        }
        entt::entity targetConnected = entt::null;
        for (const auto [entity, id] : target.view<const PersistentId>().each()) {
            if (id == sourceKey) {
                targetConnected = entity;
                break;
            }
            const PrefabSource* entry = target.try_get<PrefabSource>(entity);
            if (entry != nullptr && entry->sourceId == sourceKey) {
                targetConnected = entity;
                break;
            }
        }
        result.connected = targetConnected != entt::null ? target.get<PersistentId>(targetConnected)
                                                         : PersistentId::invalid();
        return result;
    };
    if (const Joint* sourceJoint = source.try_get<Joint>(sourceEntity)) {
        const Joint remapped = remapJoint(*sourceJoint);
        if (Joint* targetJoint = target.try_get<Joint>(targetEntity)) {
            *targetJoint = remapped;
            ++stats.components;
        } else {
            commands.addComponent<Joint>(targetEntity, remapped);
            ++stats.addedComponents;
        }
    } else if (target.try_get<Joint>(targetEntity) != nullptr) {
        commands.removeComponent<Joint>(targetEntity);
        ++stats.removedComponents;
    }

    const auto remapJoint2D = [&](const Joint2D& joint) {
        Joint2D result = joint;
        if (!joint.connected.valid()) {
            return result;
        }
        entt::entity sourceConnected = entt::null;
        for (const auto [entity, id] : source.view<const PersistentId>().each()) {
            if (id == joint.connected) {
                sourceConnected = entity;
                break;
            }
        }
        if (sourceConnected == entt::null) {
            result.connected = PersistentId::invalid();
            return result;
        }
        PersistentId sourceKey = joint.connected;
        if (const PrefabSource* entry = source.try_get<PrefabSource>(sourceConnected);
            entry != nullptr && entry->sourceId.valid()) {
            sourceKey = entry->sourceId;
        }
        entt::entity targetConnected = entt::null;
        for (const auto [entity, id] : target.view<const PersistentId>().each()) {
            if (id == sourceKey) {
                targetConnected = entity;
                break;
            }
            const PrefabSource* entry = target.try_get<PrefabSource>(entity);
            if (entry != nullptr && entry->sourceId == sourceKey) {
                targetConnected = entity;
                break;
            }
        }
        result.connected = targetConnected != entt::null ? target.get<PersistentId>(targetConnected)
                                                         : PersistentId::invalid();
        return result;
    };
    if (const Joint2D* sourceJoint = source.try_get<Joint2D>(sourceEntity)) {
        const Joint2D remapped = remapJoint2D(*sourceJoint);
        if (Joint2D* targetJoint = target.try_get<Joint2D>(targetEntity)) {
            *targetJoint = remapped;
            ++stats.components;
        } else {
            commands.addComponent<Joint2D>(targetEntity, remapped);
            ++stats.addedComponents;
        }
    } else if (target.try_get<Joint2D>(targetEntity) != nullptr) {
        commands.removeComponent<Joint2D>(targetEntity);
        ++stats.removedComponents;
    }

    const auto remapIKTarget = [&](AnimationIKTarget& ikTarget) {
        if (ikTarget.space != AnimationIKSpace::Entity || !ikTarget.entity.valid()) {
            return;
        }
        entt::entity sourceTarget = entt::null;
        for (const auto [entity, id] : source.view<const PersistentId>().each()) {
            if (id == ikTarget.entity) {
                sourceTarget = entity;
                break;
            }
        }
        if (sourceTarget == entt::null) {
            ikTarget.entity = PersistentId::invalid();
            return;
        }
        PersistentId sourceKey = ikTarget.entity;
        if (const PrefabSource* entry = source.try_get<PrefabSource>(sourceTarget);
            entry != nullptr && entry->sourceId.valid()) {
            sourceKey = entry->sourceId;
        }
        entt::entity targetTarget = entt::null;
        for (const auto [entity, id] : target.view<const PersistentId>().each()) {
            if (id == sourceKey) {
                targetTarget = entity;
                break;
            }
            const PrefabSource* entry = target.try_get<PrefabSource>(entity);
            if (entry != nullptr && entry->sourceId == sourceKey) {
                targetTarget = entity;
                break;
            }
        }
        if (targetTarget != entt::null) {
            ikTarget.entity = target.get<PersistentId>(targetTarget);
        } else {
            ikTarget.entity = PersistentId::invalid();
        }
    };
    const auto copyIK = [&](const auto& sourceValue) {
        using T = std::decay_t<decltype(sourceValue)>;
        T remapped = sourceValue;
        if constexpr (std::is_same_v<T, AnimationFootIK>) {
            remapIKTarget(remapped.left);
            remapIKTarget(remapped.right);
        } else if constexpr (std::is_same_v<T, AnimationHandIK>) {
            remapIKTarget(remapped.left);
            remapIKTarget(remapped.right);
        } else if constexpr (std::is_same_v<T, AnimationLookAtIK>) {
            remapIKTarget(remapped.target);
        }
        if (T* targetValue = target.try_get<T>(targetEntity)) {
            *targetValue = remapped;
            ++stats.components;
        } else {
            commands.addComponent<T>(targetEntity, remapped);
            ++stats.addedComponents;
        }
    };
    if (const AnimationFootIK* sourceValue = source.try_get<AnimationFootIK>(sourceEntity)) {
        copyIK(*sourceValue);
    } else if (target.try_get<AnimationFootIK>(targetEntity) != nullptr) {
        commands.removeComponent<AnimationFootIK>(targetEntity);
        ++stats.removedComponents;
    }
    if (const AnimationHandIK* sourceValue = source.try_get<AnimationHandIK>(sourceEntity)) {
        copyIK(*sourceValue);
    } else if (target.try_get<AnimationHandIK>(targetEntity) != nullptr) {
        commands.removeComponent<AnimationHandIK>(targetEntity);
        ++stats.removedComponents;
    }
    if (const AnimationLookAtIK* sourceValue = source.try_get<AnimationLookAtIK>(sourceEntity)) {
        copyIK(*sourceValue);
    } else if (target.try_get<AnimationLookAtIK>(targetEntity) != nullptr) {
        commands.removeComponent<AnimationLookAtIK>(targetEntity);
        ++stats.removedComponents;
    }

    const auto remapVehicle = [&](const WheeledVehicle& vehicle) {
        WheeledVehicle result = vehicle;
        if (!vehicle.chassis.valid()) {
            return result;
        }
        entt::entity sourceChassis = entt::null;
        for (const auto [entity, id] : source.view<const PersistentId>().each()) {
            if (id == vehicle.chassis) {
                sourceChassis = entity;
                break;
            }
        }
        if (sourceChassis == entt::null) {
            result.chassis = PersistentId::invalid();
            return result;
        }
        PersistentId sourceKey = vehicle.chassis;
        if (const PrefabSource* entry = source.try_get<PrefabSource>(sourceChassis);
            entry != nullptr && entry->sourceId.valid()) {
            sourceKey = entry->sourceId;
        }
        entt::entity targetChassis = entt::null;
        for (const auto [entity, id] : target.view<const PersistentId>().each()) {
            if (id == sourceKey) {
                targetChassis = entity;
                break;
            }
            const PrefabSource* entry = target.try_get<PrefabSource>(entity);
            if (entry != nullptr && entry->sourceId == sourceKey) {
                targetChassis = entity;
                break;
            }
        }
        result.chassis = targetChassis != entt::null ? target.get<PersistentId>(targetChassis)
                                                     : PersistentId::invalid();
        return result;
    };
    if (const WheeledVehicle* sourceVehicle = source.try_get<WheeledVehicle>(sourceEntity)) {
        const WheeledVehicle remapped = remapVehicle(*sourceVehicle);
        if (WheeledVehicle* targetVehicle = target.try_get<WheeledVehicle>(targetEntity)) {
            *targetVehicle = remapped;
            ++stats.components;
        } else {
            commands.addComponent<WheeledVehicle>(targetEntity, remapped);
            ++stats.addedComponents;
        }
    } else if (target.try_get<WheeledVehicle>(targetEntity) != nullptr) {
        commands.removeComponent<WheeledVehicle>(targetEntity);
        ++stats.removedComponents;
    }

    const auto remapVehicle2D = [&](const WheeledVehicle2D& vehicle) {
        WheeledVehicle2D result = vehicle;
        for (WheeledVehicle2DWheel& wheel : result.wheels) {
            if (!wheel.wheel.valid()) {
                continue;
            }
            entt::entity sourceWheelEntity = entt::null;
            for (const auto [entity, id] : source.view<const PersistentId>().each()) {
                if (id == wheel.wheel) {
                    sourceWheelEntity = entity;
                    break;
                }
            }
            if (sourceWheelEntity == entt::null) {
                wheel.wheel = PersistentId::invalid();
                continue;
            }
            PersistentId sourceKey = wheel.wheel;
            if (const PrefabSource* entry = source.try_get<PrefabSource>(sourceWheelEntity);
                entry != nullptr && entry->sourceId.valid()) {
                sourceKey = entry->sourceId;
            }
            entt::entity targetWheel = entt::null;
            for (const auto [entity, id] : target.view<const PersistentId>().each()) {
                if (id == sourceKey) {
                    targetWheel = entity;
                    break;
                }
                const PrefabSource* entry = target.try_get<PrefabSource>(entity);
                if (entry != nullptr && entry->sourceId == sourceKey) {
                    targetWheel = entity;
                    break;
                }
            }
            wheel.wheel = targetWheel != entt::null ? target.get<PersistentId>(targetWheel)
                                                    : PersistentId::invalid();
        }
        return result;
    };
    if (const WheeledVehicle2D* sourceVehicle = source.try_get<WheeledVehicle2D>(sourceEntity)) {
        const WheeledVehicle2D remapped = remapVehicle2D(*sourceVehicle);
        if (WheeledVehicle2D* targetVehicle = target.try_get<WheeledVehicle2D>(targetEntity)) {
            *targetVehicle = remapped;
            ++stats.components;
        } else {
            commands.addComponent<WheeledVehicle2D>(targetEntity, remapped);
            ++stats.addedComponents;
        }
    } else if (target.try_get<WheeledVehicle2D>(targetEntity) != nullptr) {
        commands.removeComponent<WheeledVehicle2D>(targetEntity);
        ++stats.removedComponents;
    }

    const auto remapEntityReference = [&](const PersistentId sourceId) {
        if (!sourceId.valid()) {
            return PersistentId::invalid();
        }
        entt::entity sourceReference = entt::null;
        for (const auto [entity, id] : source.view<const PersistentId>().each()) {
            if (id == sourceId) {
                sourceReference = entity;
                break;
            }
        }
        if (sourceReference == entt::null) {
            return PersistentId::invalid();
        }
        PersistentId sourceKey = sourceId;
        if (const PrefabSource* entry = source.try_get<PrefabSource>(sourceReference);
            entry != nullptr && entry->sourceId.valid()) {
            sourceKey = entry->sourceId;
        }
        for (const auto [entity, id] : target.view<const PersistentId>().each()) {
            if (id == sourceKey) {
                return id;
            }
            const PrefabSource* entry = target.try_get<PrefabSource>(entity);
            if (entry != nullptr && entry->sourceId == sourceKey) {
                return target.get<PersistentId>(entity);
            }
        }
        return PersistentId::invalid();
    };
    const auto remapRagdoll = [&](const Ragdoll& ragdoll) {
        Ragdoll result = ragdoll;
        for (RagdollBone& bone : result.bones) {
            bone.entity = remapEntityReference(bone.entity);
            bone.parent = remapEntityReference(bone.parent);
        }
        return result;
    };
    if (const Ragdoll* sourceRagdoll = source.try_get<Ragdoll>(sourceEntity)) {
        const Ragdoll remapped = remapRagdoll(*sourceRagdoll);
        if (Ragdoll* targetRagdoll = target.try_get<Ragdoll>(targetEntity)) {
            *targetRagdoll = remapped;
            ++stats.components;
        } else {
            commands.addComponent<Ragdoll>(targetEntity, remapped);
            ++stats.addedComponents;
        }
    } else if (target.try_get<Ragdoll>(targetEntity) != nullptr) {
        commands.removeComponent<Ragdoll>(targetEntity);
        ++stats.removedComponents;
    }

    if (const Destructible* sourceDestructible = source.try_get<Destructible>(sourceEntity)) {
        Destructible remapped = *sourceDestructible;
        for (PersistentId& part : remapped.detachableParts) {
            part = remapEntityReference(part);
        }
        if (Destructible* targetDestructible = target.try_get<Destructible>(targetEntity)) {
            *targetDestructible = std::move(remapped);
            ++stats.components;
        } else {
            commands.addComponent<Destructible>(targetEntity, std::move(remapped));
            ++stats.addedComponents;
        }
    } else if (target.try_get<Destructible>(targetEntity) != nullptr) {
        commands.removeComponent<Destructible>(targetEntity);
        ++stats.removedComponents;
    }
}

std::vector<entt::entity> collectSubtree(const World& world, const entt::entity root) {
    std::vector<entt::entity> result;
    if (!world.registry().valid(root)) {
        return result;
    }
    for (const entt::entity entity : world.registry().view<const PersistentId>()) {
        entt::entity cursor = entity;
        std::unordered_set<entt::entity> visited;
        while (cursor != entt::null && visited.insert(cursor).second) {
            if (cursor == root) {
                result.push_back(entity);
                break;
            }
            const auto* parent = world.registry().try_get<Parent>(cursor);
            cursor = parent != nullptr ? parent->value : entt::null;
        }
    }
    return result;
}

using EntityChildren = std::unordered_map<entt::entity, std::vector<entt::entity>>;

EntityChildren buildChildren(const World& world, const entt::entity root) {
    EntityChildren children;
    for (const entt::entity entity : collectSubtree(world, root)) {
        const auto* parent = world.registry().try_get<Parent>(entity);
        if (parent != nullptr && parent->value != entt::null) {
            children[parent->value].push_back(entity);
        }
    }
    return children;
}

void visitNestedPrefabEntities(
    const World& scene, const entt::entity sceneRoot, const World& staging,
    const entt::entity stagingRoot, const asset::AssetGuid topGuid,
    const std::unordered_map<entt::entity, entt::entity>& topLevelMatches,
    const std::function<void(entt::entity, entt::entity)>& visit, PrefabOverrideStats& stats) {
    const EntityChildren sceneChildren = buildChildren(scene, sceneRoot);
    const EntityChildren stagingChildren = buildChildren(staging, stagingRoot);
    std::function<void(entt::entity, entt::entity)> walk = [&](const entt::entity sceneParent,
                                                               const entt::entity stagingParent) {
        const auto sceneChildrenIt = sceneChildren.find(sceneParent);
        if (sceneChildrenIt == sceneChildren.end()) {
            return;
        }
        for (const entt::entity sceneChild : sceneChildrenIt->second) {
            const auto* source = scene.registry().try_get<PrefabSource>(sceneChild);
            if (source == nullptr) {
                continue;
            }
            if (source->guid == topGuid) {
                const auto matched = topLevelMatches.find(sceneChild);
                if (matched != topLevelMatches.end()) {
                    walk(sceneChild, matched->second);
                }
                continue;
            }
            std::vector<entt::entity> candidates;
            const auto stagingChildrenIt = stagingChildren.find(stagingParent);
            if (stagingChildrenIt != stagingChildren.end()) {
                for (const entt::entity stagingChild : stagingChildrenIt->second) {
                    const auto* stagedSource =
                        staging.registry().try_get<PrefabSource>(stagingChild);
                    if (stagedSource != nullptr && stagedSource->guid == source->guid &&
                        stagedSource->sourceId == source->sourceId &&
                        stagedSource->root == source->root) {
                        candidates.push_back(stagingChild);
                    }
                }
            }
            if (candidates.size() != 1) {
                ++stats.skipped;
                continue;
            }
            const entt::entity stagingChild = candidates.front();
            visit(sceneChild, stagingChild);
            ++stats.nestedEntities;
            walk(sceneChild, stagingChild);
        }
    };
    walk(sceneRoot, stagingRoot);
}

bool validateInstanceRoot(const World& target, const PersistentId instanceRoot,
                          const PrefabSource*& source, entt::entity& instanceEntity,
                          std::string* error) {
    if (!instanceRoot.valid()) {
        return fail(error, "prefab instance root is invalid");
    }
    instanceEntity = target.lookup(instanceRoot);
    if (instanceEntity == entt::null) {
        return fail(error, "prefab instance root is not in the world");
    }
    source = target.registry().try_get<PrefabSource>(instanceEntity);
    if (source == nullptr || !source->root) {
        return fail(error, "selection is not a prefab instance root");
    }
    return true;
}

} // namespace

Prefab::Prefab() = default;
Prefab::~Prefab() = default;
Prefab::Prefab(Prefab&&) noexcept = default;
Prefab& Prefab::operator=(Prefab&&) noexcept = default;

bool Prefab::create(const SceneData& scene, PersistentId root, asset::AssetGuid guid, Prefab& out,
                    std::string* error) {
#if !defined(HBN_HAS_PARCEL)
    (void)scene;
    (void)root;
    (void)guid;
    (void)out;
    return fail(error, "Parcel scene runtime is unavailable");
#else
    if (scene.nativeScene() == nullptr) {
        return fail(error, "scene document is unavailable");
    }

    const auto* source = static_cast<const parcel::scene::SceneData*>(scene.nativeScene());
    parcel::scene::SceneData subset;
    if (!buildSubset(*source, root, subset, error)) {
        return false;
    }

    auto staging = std::make_unique<World>();
    SceneData subsetDocument;
    *static_cast<parcel::scene::SceneData*>(subsetDocument.nativeScene()) = std::move(subset);
    auto* subsetScene = static_cast<parcel::scene::SceneData*>(subsetDocument.nativeScene());
    std::vector<SceneVfxEmitterRecord> subsetVfx;
    for (const SceneVfxEmitterRecord& record : scene.vfxEmitters()) {
        if (subsetScene->FindEntity(parcel::scene::SceneEntityId{record.entity.value}) != nullptr) {
            subsetVfx.push_back(record);
        }
    }
    subsetDocument.setVfxEmitters(std::move(subsetVfx));
    std::vector<SceneMaterialPropertyBlockRecord> subsetMaterialPropertyBlocks;
    for (const SceneMaterialPropertyBlockRecord& record : scene.materialPropertyBlocks()) {
        if (subsetScene->FindEntity(parcel::scene::SceneEntityId{record.entity.value}) != nullptr) {
            subsetMaterialPropertyBlocks.push_back(record);
        }
    }
    subsetDocument.setMaterialPropertyBlocks(std::move(subsetMaterialPropertyBlocks));
    std::vector<SceneAnimationBlendTreeRecord> subsetBlendTrees;
    for (const SceneAnimationBlendTreeRecord& record : scene.animationBlendTrees()) {
        if (subsetScene->FindEntity(parcel::scene::SceneEntityId{record.entity.value}) != nullptr) {
            subsetBlendTrees.push_back(record);
        }
    }
    subsetDocument.setAnimationBlendTrees(std::move(subsetBlendTrees));
    std::vector<SceneAnimationGraphRecord> subsetGraphs;
    for (const SceneAnimationGraphRecord& record : scene.animationGraphs()) {
        if (subsetScene->FindEntity(parcel::scene::SceneEntityId{record.entity.value}) != nullptr) {
            subsetGraphs.push_back(record);
        }
    }
    subsetDocument.setAnimationGraphs(std::move(subsetGraphs));
    std::vector<SceneAnimatorControllerRecord> subsetControllers;
    for (const SceneAnimatorControllerRecord& record : scene.animatorControllers()) {
        if (subsetScene->FindEntity(parcel::scene::SceneEntityId{record.entity.value}) != nullptr) {
            subsetControllers.push_back(record);
        }
    }
    subsetDocument.setAnimatorControllers(std::move(subsetControllers));
    std::vector<SceneAnimationIKRecord> subsetIKs;
    for (const SceneAnimationIKRecord& record : scene.animationIKs()) {
        if (subsetScene->FindEntity(parcel::scene::SceneEntityId{record.entity.value}) != nullptr) {
            subsetIKs.push_back(record);
        }
    }
    subsetDocument.setAnimationIKs(std::move(subsetIKs));
    std::vector<SceneAnimationLODRecord> subsetLODs;
    for (const SceneAnimationLODRecord& record : scene.animationLODs()) {
        if (subsetScene->FindEntity(parcel::scene::SceneEntityId{record.entity.value}) != nullptr) {
            subsetLODs.push_back(record);
        }
    }
    subsetDocument.setAnimationLODs(std::move(subsetLODs));
    std::vector<SceneSpringBoneRecord> subsetSpringBones;
    for (const SceneSpringBoneRecord& record : scene.springBones()) {
        if (subsetScene->FindEntity(parcel::scene::SceneEntityId{record.entity.value}) != nullptr) {
            subsetSpringBones.push_back(record);
        }
    }
    subsetDocument.setSpringBones(std::move(subsetSpringBones));
    std::vector<SceneSoftBodyRecord> subsetSoftBodies;
    for (const SceneSoftBodyRecord& record : scene.softBodies()) {
        if (subsetScene->FindEntity(parcel::scene::SceneEntityId{record.entity.value}) != nullptr) {
            subsetSoftBodies.push_back(record);
        }
    }
    subsetDocument.setSoftBodies(std::move(subsetSoftBodies));
    std::vector<SceneDestructibleRecord> subsetDestructibles;
    for (const SceneDestructibleRecord& record : scene.destructibles()) {
        if (subsetScene->FindEntity(parcel::scene::SceneEntityId{record.entity.value}) != nullptr) {
            subsetDestructibles.push_back(record);
        }
    }
    subsetDocument.setDestructibles(std::move(subsetDestructibles));
    std::vector<SceneVideoPlayerRecord> subsetVideoPlayers;
    for (const SceneVideoPlayerRecord& record : scene.videoPlayers()) {
        if (subsetScene->FindEntity(parcel::scene::SceneEntityId{record.entity.value}) != nullptr) {
            subsetVideoPlayers.push_back(record);
        }
    }
    subsetDocument.setVideoPlayers(std::move(subsetVideoPlayers));
    std::vector<SceneTimelinePlayerConfigRecord> subsetTimelineConfigs;
    for (const SceneTimelinePlayerConfigRecord& record : scene.timelinePlayerConfigs()) {
        if (subsetScene->FindEntity(parcel::scene::SceneEntityId{record.entity.value}) != nullptr) {
            subsetTimelineConfigs.push_back(record);
        }
    }
    subsetDocument.setTimelinePlayerConfigs(std::move(subsetTimelineConfigs));
    SceneLoader loader;
    if (!loader.instantiate(subsetDocument, *staging, error)) {
        return false;
    }

    auto impl = std::make_unique<Impl>();
    impl->entities = staging->registry().view<PersistentId>().size();
    impl->root = root;
    impl->guid = guid;
    impl->staging = std::move(staging);
    out.impl_ = std::move(impl);
    return true;
#endif
}

namespace {

constexpr std::array<std::byte, 4> kPrefabMagic{std::byte{'H'}, std::byte{'B'}, std::byte{'P'},
                                                std::byte{'F'}};
constexpr std::uint32_t kPrefabVersion = 2;
constexpr std::uint32_t kPrefabVersionLegacy = 1;
constexpr std::size_t kPrefabHeaderV1Size = 4 + 4 + 8 + 16;
constexpr std::size_t kPrefabHeaderSize = kPrefabHeaderV1Size + 8 + 4;
constexpr std::size_t kNestedSourceEntrySize = 8 + 16 + 8 + 1;

void appendU32(std::vector<std::byte>& out, const std::uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) {
        out.push_back(static_cast<std::byte>((value >> shift) & 0xffU));
    }
}

void appendU64(std::vector<std::byte>& out, const std::uint64_t value) {
    for (int shift = 0; shift < 64; shift += 8) {
        out.push_back(static_cast<std::byte>((value >> shift) & 0xffU));
    }
}

std::uint32_t readU32(const std::span<const std::byte> data, const std::size_t offset) {
    std::uint32_t value = 0;
    for (int index = 0; index < 4; ++index) {
        value |= static_cast<std::uint32_t>(data[offset + index]) << (index * 8);
    }
    return value;
}

std::uint64_t readU64(const std::span<const std::byte> data, const std::size_t offset) {
    std::uint64_t value = 0;
    for (int index = 0; index < 8; ++index) {
        value |= static_cast<std::uint64_t>(data[offset + index]) << (index * 8);
    }
    return value;
}

} // namespace

bool Prefab::encode(std::vector<std::byte>& out, std::string* error) const {
    if (impl_ == nullptr || impl_->staging == nullptr || !impl_->root.valid()) {
        return fail(error, "prefab is not initialized");
    }
    const entt::entity rootEntity = impl_->staging->lookup(impl_->root);
    if (rootEntity == entt::null) {
        return fail(error, "prefab root is missing from its staging world");
    }
    hbn::scene::SceneData scene;
    if (!hbn::scene::SceneWriter::write(*impl_->staging, {}, scene, error)) {
        return false;
    }
    std::vector<std::byte> sceneBytes;
    if (!hbn::scene::SceneWriter::encode(scene, sceneBytes, error)) {
        return false;
    }

    std::vector<std::pair<PersistentId, PrefabSource>> nestedSources;
    for (const auto [entity, source] :
         impl_->staging->registry().view<const PrefabSource>().each()) {
        if (entity == rootEntity) {
            continue;
        }
        const PersistentId entityId = impl_->staging->persistentId(entity);
        if (entityId.valid()) {
            nestedSources.emplace_back(entityId, source);
        }
    }
    std::sort(nestedSources.begin(), nestedSources.end(),
              [](const auto& left, const auto& right) { return left.first < right.first; });
    if (nestedSources.size() > std::numeric_limits<std::uint32_t>::max()) {
        return fail(error, "prefab has too many nested sources");
    }

    out.clear();
    out.reserve(kPrefabHeaderSize + sceneBytes.size() +
                nestedSources.size() * kNestedSourceEntrySize);
    out.insert(out.end(), kPrefabMagic.begin(), kPrefabMagic.end());
    appendU32(out, kPrefabVersion);
    appendU64(out, impl_->root.value);
    for (const std::uint8_t byte : impl_->guid.bytes) {
        out.push_back(static_cast<std::byte>(byte));
    }
    appendU64(out, static_cast<std::uint64_t>(sceneBytes.size()));
    appendU32(out, static_cast<std::uint32_t>(nestedSources.size()));
    out.insert(out.end(), sceneBytes.begin(), sceneBytes.end());
    for (const auto& [entityId, source] : nestedSources) {
        appendU64(out, entityId.value);
        for (const std::uint8_t byte : source.guid.bytes) {
            out.push_back(static_cast<std::byte>(byte));
        }
        appendU64(out, source.sourceId.value);
        out.push_back(static_cast<std::byte>(source.root ? 1 : 0));
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool Prefab::decode(const std::span<const std::byte> data, Prefab& out, std::string* error) {
    if (data.size() < kPrefabHeaderV1Size ||
        !std::equal(kPrefabMagic.begin(), kPrefabMagic.end(), data.begin())) {
        return fail(error, "prefab file header is invalid");
    }
    const std::uint32_t version = readU32(data, 4);
    if (version != kPrefabVersionLegacy && version != kPrefabVersion) {
        return fail(error, "prefab file version is unsupported");
    }
    const PersistentId root(readU64(data, 8));
    if (!root.valid()) {
        return fail(error, "prefab file root id is invalid");
    }
    asset::AssetGuid guid;
    for (std::size_t index = 0; index < guid.bytes.size(); ++index) {
        guid.bytes[index] = static_cast<std::uint8_t>(data[16 + index]);
    }

    std::size_t sceneSize = data.size() - kPrefabHeaderV1Size;
    std::size_t headerSize = kPrefabHeaderV1Size;
    std::size_t nestedCount = 0;
    if (version == kPrefabVersion) {
        if (data.size() < kPrefabHeaderSize) {
            return fail(error, "prefab file header is truncated");
        }
        const std::uint64_t encodedSceneSize = readU64(data, kPrefabHeaderV1Size);
        if (encodedSceneSize > static_cast<std::uint64_t>(data.size() - kPrefabHeaderSize)) {
            return fail(error, "prefab scene payload is truncated");
        }
        sceneSize = static_cast<std::size_t>(encodedSceneSize);
        nestedCount = readU32(data, kPrefabHeaderV1Size + 8);
        const std::size_t nestedBytes = data.size() - kPrefabHeaderSize - sceneSize;
        if (nestedCount > nestedBytes / kNestedSourceEntrySize ||
            nestedBytes != nestedCount * kNestedSourceEntrySize) {
            return fail(error, "prefab nested source table is malformed");
        }
        headerSize = kPrefabHeaderSize;
    }

    hbn::scene::SceneData scene;
    if (!hbn::scene::SceneLoader::decode(data.subspan(headerSize, sceneSize), scene, error)) {
        return false;
    }
    auto staging = std::make_unique<World>();
    hbn::scene::SceneLoader loader;
    if (!loader.instantiate(scene, *staging, error)) {
        return false;
    }
    if (staging->lookup(root) == entt::null) {
        return fail(error, "prefab file root is missing from the scene");
    }

    if (nestedCount > 0) {
        std::size_t offset = headerSize + sceneSize;
        for (std::size_t index = 0; index < nestedCount;
             ++index, offset += kNestedSourceEntrySize) {
            const PersistentId entityId(readU64(data, offset));
            PrefabSource source;
            for (std::size_t byteIndex = 0; byteIndex < source.guid.bytes.size(); ++byteIndex) {
                source.guid.bytes[byteIndex] =
                    static_cast<std::uint8_t>(data[offset + 8 + byteIndex]);
            }
            source.sourceId = PersistentId(readU64(data, offset + 24));
            source.root = static_cast<std::uint8_t>(data[offset + 32]) != 0;
            const entt::entity entity = staging->lookup(entityId);
            if (entity == entt::null) {
                return fail(error, "prefab nested source entity is missing");
            }
            staging->commands().addComponent<PrefabSource>(entity, source);
        }
        staging->endFrame(0.0F);
    }

    auto impl = std::make_unique<Impl>();
    impl->entities = staging->registry().view<PersistentId>().size();
    impl->root = root;
    impl->guid = guid;
    impl->staging = std::move(staging);
    out.impl_ = std::move(impl);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}
bool Prefab::instantiate(World& target, PersistentId parent, const LocalTransform& rootTransform,
                         std::string* error, PrefabInstanceStats* stats,
                         PersistentId* outRoot) const {
    if (stats != nullptr) {
        *stats = {};
    }
    if (outRoot != nullptr) {
        *outRoot = PersistentId::invalid();
    }
    if (impl_ == nullptr || impl_->staging == nullptr || !impl_->root.valid()) {
        return fail(error, "prefab is not initialized");
    }

    const World& source = *impl_->staging;
    if (parent.valid() && target.lookup(parent) == entt::null) {
        return fail(error, "prefab parent does not exist in the target world");
    }

    std::vector<SourceEntry> entries;
    for (const auto [entity, id] : source.registry().view<const PersistentId>().each()) {
        if (id.valid()) {
            entries.push_back(SourceEntry{entity, id});
        }
    }
    std::sort(entries.begin(), entries.end(),
              [](const SourceEntry& lhs, const SourceEntry& rhs) { return lhs.id < rhs.id; });
    if (entries.empty()) {
        return fail(error, "prefab has no entities");
    }

    std::unordered_set<std::uint64_t> sourceIds;
    sourceIds.reserve(entries.size());
    bool hasRoot = false;
    for (const SourceEntry& entry : entries) {
        sourceIds.insert(entry.id.value);
        hasRoot = hasRoot || entry.id == impl_->root;
    }
    if (!hasRoot) {
        return fail(error, "prefab root is missing from its staging world");
    }

    for (const auto [entity, skin] : source.registry().view<const SkinBinding>().each()) {
        (void)entity;
        for (const PersistentId joint : skin.joints) {
            if (joint.valid() && !sourceIds.contains(joint.value)) {
                return fail(error, "prefab skin references a joint outside the prefab");
            }
        }
    }
    for (const auto [entity, joint] : source.registry().view<const Joint>().each()) {
        (void)entity;
        if (joint.connected.valid() && !sourceIds.contains(joint.connected.value)) {
            return fail(error, "prefab joint references a body outside the prefab");
        }
    }
    for (const auto [entity, vehicle] : source.registry().view<const WheeledVehicle>().each()) {
        (void)entity;
        if (vehicle.chassis.valid() && !sourceIds.contains(vehicle.chassis.value)) {
            return fail(error, "prefab vehicle references a chassis outside the prefab");
        }
    }
    for (const auto [entity, vehicle] : source.registry().view<const WheeledVehicle2D>().each()) {
        (void)entity;
        for (const WheeledVehicle2DWheel& wheel : vehicle.wheels) {
            if (wheel.wheel.valid() && !sourceIds.contains(wheel.wheel.value)) {
                return fail(error, "prefab vehicle2d references a wheel outside the prefab");
            }
        }
    }
    for (const auto [entity, ragdoll] : source.registry().view<const Ragdoll>().each()) {
        (void)entity;
        for (const RagdollBone& bone : ragdoll.bones) {
            if (bone.entity.valid() && !sourceIds.contains(bone.entity.value)) {
                return fail(error, "prefab ragdoll references a bone outside the prefab");
            }
            if (bone.parent.valid() && !sourceIds.contains(bone.parent.value)) {
                return fail(error, "prefab ragdoll parent is outside the prefab");
            }
        }
    }
    for (const auto [entity, destructible] : source.registry().view<const Destructible>().each()) {
        (void)entity;
        for (const PersistentId part : destructible.detachableParts) {
            if (part.valid() && !sourceIds.contains(part.value)) {
                return fail(error,
                            "prefab destructible references a detachable part outside the prefab");
            }
        }
    }
    for (const auto [entity, springBone] : source.registry().view<const SpringBone>().each()) {
        (void)entity;
        for (const PersistentId joint : springBone.joints) {
            if (joint.valid() && !sourceIds.contains(joint.value)) {
                return fail(error, "prefab spring bone references a joint outside the prefab");
            }
        }
        for (const SpringBoneCollider& collider : springBone.colliders) {
            if (collider.entity.valid() && !sourceIds.contains(collider.entity.value)) {
                return fail(error, "prefab spring bone references a collider outside the prefab");
            }
        }
    }

    entt::registry& destination = target.registry();
    PersistentIdIndex& index = destination.ctx().get<PersistentIdIndex>();
    std::unordered_map<std::uint64_t, entt::entity> mapping;
    mapping.reserve(entries.size());
    std::vector<entt::entity> created;
    created.reserve(entries.size());

    for (const SourceEntry& entry : entries) {
        const PersistentId targetId = target.allocateId();
        const entt::entity entity = destination.create();
        destination.emplace<PersistentId>(entity, targetId);
        if (!index.bind(targetId, entity)) {
            destination.destroy(entity);
            for (const entt::entity createdEntity : created) {
                index.unbind(destination.get<PersistentId>(createdEntity));
                destination.destroy(createdEntity);
            }
            return fail(error, "failed to allocate a prefab entity id");
        }
        mapping.emplace(entry.id.value, entity);
        created.push_back(entity);
    }

    PrefabInstanceStats instanceStats;
    instanceStats.entities = entries.size();
    entt::entity rootEntity = entt::null;
    for (const SourceEntry& entry : entries) {
        const entt::entity destinationEntity = mapping.at(entry.id.value);
        if (entry.id == impl_->root) {
            rootEntity = destinationEntity;
        }

        copyComponent<Name>(source.registry(), destination, entry.entity, destinationEntity,
                            instanceStats);
        copyComponent<LocalTransform>(source.registry(), destination, entry.entity,
                                      destinationEntity, instanceStats);
        copyComponent<Layer>(source.registry(), destination, entry.entity, destinationEntity,
                             instanceStats);
        copyComponent<Disabled>(source.registry(), destination, entry.entity, destinationEntity,
                                instanceStats);
        copyComponent<Camera>(source.registry(), destination, entry.entity, destinationEntity,
                              instanceStats);
        copyComponent<Light>(source.registry(), destination, entry.entity, destinationEntity,
                             instanceStats);
        copyComponent<MeshRenderer>(source.registry(), destination, entry.entity, destinationEntity,
                                    instanceStats);
        copyComponent<SpriteRenderer>(source.registry(), destination, entry.entity,
                                      destinationEntity, instanceStats);
        copyComponent<SpriteMask>(source.registry(), destination, entry.entity, destinationEntity,
                                  instanceStats);
        copyComponent<MaterialPropertyBlock>(source.registry(), destination, entry.entity,
                                             destinationEntity, instanceStats);
        copyComponent<PlanarLight>(source.registry(), destination, entry.entity, destinationEntity,
                                   instanceStats);
        copyComponent<PlanarShadowCaster>(source.registry(), destination, entry.entity,
                                          destinationEntity, instanceStats);
        copyComponent<PlanarLightSettings>(source.registry(), destination, entry.entity,
                                           destinationEntity, instanceStats);
        copyComponent<Decal>(source.registry(), destination, entry.entity, destinationEntity,
                             instanceStats);
        copyComponent<ReflectionProbe>(source.registry(), destination, entry.entity,
                                       destinationEntity, instanceStats);
        copyComponent<LocalFogVolume>(source.registry(), destination, entry.entity,
                                      destinationEntity, instanceStats);
        copyComponent<AudioSource>(source.registry(), destination, entry.entity, destinationEntity,
                                   instanceStats);
        copyComponent<AudioListener>(source.registry(), destination, entry.entity,
                                     destinationEntity, instanceStats);
        copyComponent<AudioReverbZone>(source.registry(), destination, entry.entity,
                                       destinationEntity, instanceStats);
        copyComponent<RigidBody>(source.registry(), destination, entry.entity, destinationEntity,
                                 instanceStats);
        copyComponent<Collider>(source.registry(), destination, entry.entity, destinationEntity,
                                instanceStats);
        copyComponent<RigidBody2D>(source.registry(), destination, entry.entity, destinationEntity,
                                   instanceStats);
        copyComponent<Collider2D>(source.registry(), destination, entry.entity, destinationEntity,
                                  instanceStats);
        copyComponent<MeshCollisionSettings>(source.registry(), destination, entry.entity,
                                             destinationEntity, instanceStats);
        copyComponent<CompoundCollider>(source.registry(), destination, entry.entity,
                                        destinationEntity, instanceStats);
        copyComponent<CharacterController>(source.registry(), destination, entry.entity,
                                           destinationEntity, instanceStats);
        copyComponent<Script>(source.registry(), destination, entry.entity, destinationEntity,
                              instanceStats);
        copyComponent<NavAgent>(source.registry(), destination, entry.entity, destinationEntity,
                                instanceStats);
        copyComponent<NavMeshVolume>(source.registry(), destination, entry.entity,
                                     destinationEntity, instanceStats);
        copyComponent<BehaviorTreeAgent>(source.registry(), destination, entry.entity,
                                         destinationEntity, instanceStats);
        copyComponent<AnimationPlayer>(source.registry(), destination, entry.entity,
                                       destinationEntity, instanceStats);
        copyComponent<AnimationBlendTree>(source.registry(), destination, entry.entity,
                                          destinationEntity, instanceStats);
        copyComponent<AnimationGraph>(source.registry(), destination, entry.entity,
                                      destinationEntity, instanceStats);
        copyComponent<AnimatorController>(source.registry(), destination, entry.entity,
                                          destinationEntity, instanceStats);
        copyComponent<AnimationLOD>(source.registry(), destination, entry.entity, destinationEntity,
                                    instanceStats);
        copyComponent<AnimationRig>(source.registry(), destination, entry.entity, destinationEntity,
                                    instanceStats);
        copyComponent<SoftBody>(source.registry(), destination, entry.entity, destinationEntity,
                                instanceStats);
        copyComponent<MorphWeights>(source.registry(), destination, entry.entity, destinationEntity,
                                    instanceStats);
        copyComponent<VideoPlayer>(source.registry(), destination, entry.entity, destinationEntity,
                                   instanceStats);
        copyComponent<vfx::VfxEmitter>(source.registry(), destination, entry.entity,
                                       destinationEntity, instanceStats);

        if (const SkinBinding* skin = source.registry().try_get<SkinBinding>(entry.entity)) {
            SkinBinding remapped;
            remapped.joints.reserve(skin->joints.size());
            for (const PersistentId joint : skin->joints) {
                if (!joint.valid()) {
                    remapped.joints.push_back(PersistentId::invalid());
                    continue;
                }
                remapped.joints.push_back(destination.get<PersistentId>(mapping.at(joint.value)));
            }
            remapped.inverseBindMatrices = skin->inverseBindMatrices;
            destination.emplace<SkinBinding>(destinationEntity, std::move(remapped));
            ++instanceStats.components;
        }

        if (const SpringBone* springBone = source.registry().try_get<SpringBone>(entry.entity)) {
            SpringBone remapped = *springBone;
            for (PersistentId& joint : remapped.joints) {
                if (joint.valid()) {
                    joint = destination.get<PersistentId>(mapping.at(joint.value));
                }
            }
            for (SpringBoneCollider& collider : remapped.colliders) {
                if (collider.entity.valid()) {
                    collider.entity =
                        destination.get<PersistentId>(mapping.at(collider.entity.value));
                }
            }
            destination.emplace<SpringBone>(destinationEntity, std::move(remapped));
            ++instanceStats.components;
        }

        const PrefabSource* nested = entry.id == impl_->root
                                         ? nullptr
                                         : source.registry().try_get<PrefabSource>(entry.entity);
        if (nested != nullptr) {
            destination.emplace<PrefabSource>(destinationEntity, *nested);
        } else {
            PrefabSource prefabSource;
            prefabSource.guid = impl_->guid;
            prefabSource.sourceId = entry.id;
            prefabSource.root = entry.id == impl_->root;
            destination.emplace<PrefabSource>(destinationEntity, prefabSource);
        }
    }

    for (const auto [entity, joint] : source.registry().view<const Joint>().each()) {
        const entt::entity destinationEntity = mapping.at(source.persistentId(entity).value);
        Joint remapped = joint;
        if (joint.connected.valid()) {
            remapped.connected = destination.get<PersistentId>(mapping.at(joint.connected.value));
        }
        destination.emplace<Joint>(destinationEntity, remapped);
        ++instanceStats.components;
    }
    for (const auto [entity, joint] : source.registry().view<const Joint2D>().each()) {
        const entt::entity destinationEntity = mapping.at(source.persistentId(entity).value);
        Joint2D remapped = joint;
        if (joint.connected.valid()) {
            remapped.connected = destination.get<PersistentId>(mapping.at(joint.connected.value));
        }
        destination.emplace<Joint2D>(destinationEntity, remapped);
        ++instanceStats.components;
    }
    for (const auto [entity, vehicle] : source.registry().view<const WheeledVehicle>().each()) {
        const entt::entity destinationEntity = mapping.at(source.persistentId(entity).value);
        WheeledVehicle remapped = vehicle;
        if (vehicle.chassis.valid()) {
            remapped.chassis = destination.get<PersistentId>(mapping.at(vehicle.chassis.value));
        }
        destination.emplace<WheeledVehicle>(destinationEntity, remapped);
        ++instanceStats.components;
    }
    for (const auto [entity, vehicle] : source.registry().view<const WheeledVehicle2D>().each()) {
        const entt::entity destinationEntity = mapping.at(source.persistentId(entity).value);
        WheeledVehicle2D remapped = vehicle;
        for (WheeledVehicle2DWheel& wheel : remapped.wheels) {
            if (wheel.wheel.valid()) {
                wheel.wheel = destination.get<PersistentId>(mapping.at(wheel.wheel.value));
            }
        }
        destination.emplace<WheeledVehicle2D>(destinationEntity, remapped);
        ++instanceStats.components;
    }
    for (const auto [entity, ragdoll] : source.registry().view<const Ragdoll>().each()) {
        const entt::entity destinationEntity = mapping.at(source.persistentId(entity).value);
        Ragdoll remapped = ragdoll;
        for (RagdollBone& bone : remapped.bones) {
            if (bone.entity.valid()) {
                bone.entity = destination.get<PersistentId>(mapping.at(bone.entity.value));
            }
            if (bone.parent.valid()) {
                bone.parent = destination.get<PersistentId>(mapping.at(bone.parent.value));
            }
        }
        destination.emplace<Ragdoll>(destinationEntity, remapped);
        ++instanceStats.components;
    }
    for (const auto [entity, destructible] :
         source.registry().view<const Destructible>().each()) {
        const entt::entity destinationEntity = mapping.at(source.persistentId(entity).value);
        Destructible remapped = destructible;
        for (PersistentId& part : remapped.detachableParts) {
            const auto found = mapping.find(part.value);
            if (found != mapping.end()) {
                part = destination.get<PersistentId>(found->second);
            }
        }
        destination.emplace<Destructible>(destinationEntity, std::move(remapped));
        ++instanceStats.components;
    }
    for (const auto [entity, config] :
         source.registry().view<const TimelinePlayerConfig>().each()) {
        const entt::entity destinationEntity = mapping.at(source.persistentId(entity).value);
        TimelinePlayerConfig remapped = config;
        for (PersistentId& binding : remapped.bindings) {
            const auto found = mapping.find(binding.value);
            if (found != mapping.end()) {
                binding = destination.get<PersistentId>(found->second);
            }
        }
        destination.emplace<TimelinePlayerConfig>(destinationEntity, std::move(remapped));
        ++instanceStats.components;
    }

    const auto remapIKTarget = [&](AnimationIKTarget& ikTarget) {
        if (ikTarget.space != AnimationIKSpace::Entity || !ikTarget.entity.valid()) {
            return;
        }
        const auto found = mapping.find(ikTarget.entity.value);
        if (found != mapping.end()) {
            ikTarget.entity = destination.get<PersistentId>(found->second);
        }
    };
    for (const auto [entity, foot] : source.registry().view<const AnimationFootIK>().each()) {
        const entt::entity destinationEntity = mapping.at(source.persistentId(entity).value);
        AnimationFootIK remapped = foot;
        remapIKTarget(remapped.left);
        remapIKTarget(remapped.right);
        destination.emplace<AnimationFootIK>(destinationEntity, std::move(remapped));
        ++instanceStats.components;
    }
    for (const auto [entity, hand] : source.registry().view<const AnimationHandIK>().each()) {
        const entt::entity destinationEntity = mapping.at(source.persistentId(entity).value);
        AnimationHandIK remapped = hand;
        remapIKTarget(remapped.left);
        remapIKTarget(remapped.right);
        destination.emplace<AnimationHandIK>(destinationEntity, std::move(remapped));
        ++instanceStats.components;
    }
    for (const auto [entity, lookAt] : source.registry().view<const AnimationLookAtIK>().each()) {
        const entt::entity destinationEntity = mapping.at(source.persistentId(entity).value);
        AnimationLookAtIK remapped = lookAt;
        remapIKTarget(remapped.target);
        destination.emplace<AnimationLookAtIK>(destinationEntity, std::move(remapped));
        ++instanceStats.components;
    }

    for (const SourceEntry& entry : entries) {
        if (entry.id == impl_->root) {
            continue;
        }
        const entt::entity destinationEntity = mapping.at(entry.id.value);
        if (const Parent* sourceParent = source.registry().try_get<Parent>(entry.entity)) {
            const PersistentId parentId = source.persistentId(sourceParent->value);
            const entt::entity destinationParent = mapping.at(parentId.value);
            destination.emplace<Parent>(destinationEntity, Parent{destinationParent});
        }
    }

    if (parent.valid() && rootEntity != entt::null) {
        const entt::entity parentEntity = target.lookup(parent);
        destination.emplace<Parent>(rootEntity, Parent{parentEntity});
        auto& children = destination.get_or_emplace<Children>(parentEntity);
        children.value.push_back(rootEntity);
    }

    std::unordered_map<entt::entity, std::vector<entt::entity>> children;
    for (const SourceEntry& entry : entries) {
        if (entry.id == impl_->root) {
            continue;
        }
        const entt::entity child = mapping.at(entry.id.value);
        if (const Parent* sourceParent = source.registry().try_get<Parent>(entry.entity)) {
            const entt::entity parentEntity =
                mapping.at(source.persistentId(sourceParent->value).value);
            children[parentEntity].push_back(child);
        }
    }
    for (const auto& [parentEntity, childEntities] : children) {
        auto& component = destination.get_or_emplace<Children>(parentEntity);
        component.value = childEntities;
    }

    if (rootEntity != entt::null) {
        destination.emplace_or_replace<LocalTransform>(rootEntity, rootTransform);
    }
    if (outRoot != nullptr && rootEntity != entt::null) {
        *outRoot = target.persistentId(rootEntity);
    }
    if (stats != nullptr) {
        *stats = instanceStats;
    }
    return true;
}

bool Prefab::instantiateDeferred(World& target, CommandBuffer& commands, PersistentId parent,
                                 const LocalTransform& rootTransform, std::string* error,
                                 PrefabInstanceStats* stats, PersistentId* outRoot) const {
    if (stats != nullptr) {
        *stats = {};
    }
    if (outRoot != nullptr) {
        *outRoot = PersistentId::invalid();
    }
    if (impl_ == nullptr || impl_->staging == nullptr || !impl_->root.valid()) {
        return fail(error, "prefab is not initialized");
    }
    if (&commands != &target.commands()) {
        return fail(error, "prefab commands must belong to the target world");
    }

    const World& source = *impl_->staging;
    if (parent.valid() && target.lookup(parent) == entt::null) {
        return fail(error, "prefab parent does not exist in the target world");
    }

    std::vector<SourceEntry> entries;
    for (const auto [entity, id] : source.registry().view<const PersistentId>().each()) {
        if (id.valid()) {
            entries.push_back(SourceEntry{entity, id});
        }
    }
    std::sort(entries.begin(), entries.end(),
              [](const SourceEntry& lhs, const SourceEntry& rhs) { return lhs.id < rhs.id; });
    if (entries.empty()) {
        return fail(error, "prefab has no entities");
    }

    std::unordered_set<std::uint64_t> sourceIds;
    sourceIds.reserve(entries.size());
    bool hasRoot = false;
    for (const SourceEntry& entry : entries) {
        sourceIds.insert(entry.id.value);
        hasRoot = hasRoot || entry.id == impl_->root;
    }
    if (!hasRoot) {
        return fail(error, "prefab root is missing from its staging world");
    }
    for (const auto [entity, skin] : source.registry().view<const SkinBinding>().each()) {
        (void)entity;
        for (const PersistentId joint : skin.joints) {
            if (joint.valid() && !sourceIds.contains(joint.value)) {
                return fail(error, "prefab skin references a joint outside the prefab");
            }
        }
    }
    for (const auto [entity, joint] : source.registry().view<const Joint>().each()) {
        (void)entity;
        if (joint.connected.valid() && !sourceIds.contains(joint.connected.value)) {
            return fail(error, "prefab joint references a body outside the prefab");
        }
    }
    for (const auto [entity, vehicle] : source.registry().view<const WheeledVehicle>().each()) {
        (void)entity;
        if (vehicle.chassis.valid() && !sourceIds.contains(vehicle.chassis.value)) {
            return fail(error, "prefab vehicle references a chassis outside the prefab");
        }
    }
    for (const auto [entity, vehicle] : source.registry().view<const WheeledVehicle2D>().each()) {
        (void)entity;
        for (const WheeledVehicle2DWheel& wheel : vehicle.wheels) {
            if (wheel.wheel.valid() && !sourceIds.contains(wheel.wheel.value)) {
                return fail(error, "prefab vehicle2d references a wheel outside the prefab");
            }
        }
    }
    for (const auto [entity, ragdoll] : source.registry().view<const Ragdoll>().each()) {
        (void)entity;
        for (const RagdollBone& bone : ragdoll.bones) {
            if (bone.entity.valid() && !sourceIds.contains(bone.entity.value)) {
                return fail(error, "prefab ragdoll references a bone outside the prefab");
            }
            if (bone.parent.valid() && !sourceIds.contains(bone.parent.value)) {
                return fail(error, "prefab ragdoll parent is outside the prefab");
            }
        }
    }
    for (const auto [entity, destructible] : source.registry().view<const Destructible>().each()) {
        (void)entity;
        for (const PersistentId part : destructible.detachableParts) {
            if (part.valid() && !sourceIds.contains(part.value)) {
                return fail(error,
                            "prefab destructible references a detachable part outside the prefab");
            }
        }
    }
    for (const auto [entity, springBone] : source.registry().view<const SpringBone>().each()) {
        (void)entity;
        for (const PersistentId joint : springBone.joints) {
            if (joint.valid() && !sourceIds.contains(joint.value)) {
                return fail(error, "prefab spring bone references a joint outside the prefab");
            }
        }
        for (const SpringBoneCollider& collider : springBone.colliders) {
            if (collider.entity.valid() && !sourceIds.contains(collider.entity.value)) {
                return fail(error, "prefab spring bone references a collider outside the prefab");
            }
        }
    }

    PrefabInstanceStats instanceStats;
    instanceStats.entities = entries.size();
    const auto countComponent = [&](const auto& component) {
        (void)component;
        ++instanceStats.components;
    };
    for (const SourceEntry& entry : entries) {
        if (source.registry().try_get<Name>(entry.entity) != nullptr) {
            countComponent(Name{});
        }
        if (source.registry().try_get<LocalTransform>(entry.entity) != nullptr) {
            countComponent(LocalTransform{});
        }
        if (source.registry().try_get<Layer>(entry.entity) != nullptr) {
            countComponent(Layer{});
        }
        if (source.registry().try_get<Disabled>(entry.entity) != nullptr) {
            countComponent(Disabled{});
        }
        if (source.registry().try_get<Camera>(entry.entity) != nullptr) {
            countComponent(Camera{});
        }
        if (source.registry().try_get<Light>(entry.entity) != nullptr) {
            countComponent(Light{});
        }
        if (source.registry().try_get<MeshRenderer>(entry.entity) != nullptr) {
            countComponent(MeshRenderer{});
        }
        if (source.registry().try_get<SpriteRenderer>(entry.entity) != nullptr) {
            countComponent(SpriteRenderer{});
        }
        if (source.registry().try_get<SpriteMask>(entry.entity) != nullptr) {
            countComponent(SpriteMask{});
        }
        if (source.registry().try_get<MaterialPropertyBlock>(entry.entity) != nullptr) {
            countComponent(MaterialPropertyBlock{});
        }
        if (source.registry().try_get<PlanarLight>(entry.entity) != nullptr) {
            countComponent(PlanarLight{});
        }
        if (source.registry().try_get<PlanarShadowCaster>(entry.entity) != nullptr) {
            countComponent(PlanarShadowCaster{});
        }
        if (source.registry().try_get<PlanarLightSettings>(entry.entity) != nullptr) {
            countComponent(PlanarLightSettings{});
        }
        if (source.registry().try_get<Decal>(entry.entity) != nullptr) {
            countComponent(Decal{});
        }
        if (source.registry().try_get<ReflectionProbe>(entry.entity) != nullptr) {
            countComponent(ReflectionProbe{});
        }
        if (source.registry().try_get<LocalFogVolume>(entry.entity) != nullptr) {
            countComponent(LocalFogVolume{});
        }
        if (source.registry().try_get<AudioSource>(entry.entity) != nullptr) {
            countComponent(AudioSource{});
        }
        if (source.registry().try_get<AudioListener>(entry.entity) != nullptr) {
            countComponent(AudioListener{});
        }
        if (source.registry().try_get<AudioReverbZone>(entry.entity) != nullptr) {
            countComponent(AudioReverbZone{});
        }
        if (source.registry().try_get<RigidBody>(entry.entity) != nullptr) {
            countComponent(RigidBody{});
        }
        if (source.registry().try_get<Collider>(entry.entity) != nullptr) {
            countComponent(Collider{});
        }
        if (source.registry().try_get<RigidBody2D>(entry.entity) != nullptr) {
            countComponent(RigidBody2D{});
        }
        if (source.registry().try_get<Collider2D>(entry.entity) != nullptr) {
            countComponent(Collider2D{});
        }
        if (source.registry().try_get<Joint2D>(entry.entity) != nullptr) {
            countComponent(Joint2D{});
        }
        if (source.registry().try_get<MeshCollisionSettings>(entry.entity) != nullptr) {
            countComponent(MeshCollisionSettings{});
        }
        if (source.registry().try_get<CompoundCollider>(entry.entity) != nullptr) {
            countComponent(CompoundCollider{});
        }
        if (source.registry().try_get<CharacterController>(entry.entity) != nullptr) {
            countComponent(CharacterController{});
        }
        if (source.registry().try_get<Joint>(entry.entity) != nullptr) {
            countComponent(Joint{});
        }
        if (source.registry().try_get<WheeledVehicle>(entry.entity) != nullptr) {
            countComponent(WheeledVehicle{});
        }
        if (source.registry().try_get<Ragdoll>(entry.entity) != nullptr) {
            countComponent(Ragdoll{});
        }
        if (source.registry().try_get<Script>(entry.entity) != nullptr) {
            countComponent(Script{});
        }
        if (source.registry().try_get<NavAgent>(entry.entity) != nullptr) {
            countComponent(NavAgent{});
        }
        if (source.registry().try_get<NavMeshVolume>(entry.entity) != nullptr) {
            countComponent(NavMeshVolume{});
        }
        if (source.registry().try_get<BehaviorTreeAgent>(entry.entity) != nullptr) {
            countComponent(BehaviorTreeAgent{});
        }
        if (source.registry().try_get<AnimationPlayer>(entry.entity) != nullptr) {
            countComponent(AnimationPlayer{});
        }
        if (source.registry().try_get<AnimationBlendTree>(entry.entity) != nullptr) {
            countComponent(AnimationBlendTree{});
        }
        if (source.registry().try_get<AnimationGraph>(entry.entity) != nullptr) {
            countComponent(AnimationGraph{});
        }
        if (source.registry().try_get<AnimatorController>(entry.entity) != nullptr) {
            countComponent(AnimatorController{});
        }
        if (source.registry().try_get<AnimationLOD>(entry.entity) != nullptr) {
            countComponent(AnimationLOD{});
        }
        if (source.registry().try_get<AnimationRig>(entry.entity) != nullptr) {
            countComponent(AnimationRig{});
        }
        if (source.registry().try_get<SpringBone>(entry.entity) != nullptr) {
            countComponent(SpringBone{});
        }
        if (source.registry().try_get<SoftBody>(entry.entity) != nullptr) {
            countComponent(SoftBody{});
        }
        if (source.registry().try_get<AnimationFootIK>(entry.entity) != nullptr) {
            countComponent(AnimationFootIK{});
        }
        if (source.registry().try_get<AnimationHandIK>(entry.entity) != nullptr) {
            countComponent(AnimationHandIK{});
        }
        if (source.registry().try_get<AnimationLookAtIK>(entry.entity) != nullptr) {
            countComponent(AnimationLookAtIK{});
        }
        if (source.registry().try_get<MorphWeights>(entry.entity) != nullptr) {
            countComponent(MorphWeights{});
        }
        if (source.registry().try_get<VideoPlayer>(entry.entity) != nullptr) {
            countComponent(VideoPlayer{});
        }
        if (source.registry().try_get<TimelinePlayerConfig>(entry.entity) != nullptr) {
            countComponent(TimelinePlayerConfig{});
        }
        if (source.registry().try_get<vfx::VfxEmitter>(entry.entity) != nullptr) {
            countComponent(vfx::VfxEmitter{});
        }
        if (source.registry().try_get<SkinBinding>(entry.entity) != nullptr) {
            ++instanceStats.components;
        }
    }

    const entt::registry* sourceRegistry = &source.registry();
    const asset::AssetGuid guid = impl_->guid;
    const PersistentId rootSource = impl_->root;
    std::unordered_map<std::uint64_t, PersistentId> targetIds;
    targetIds.reserve(entries.size());
    PersistentId rootTarget;
    for (const SourceEntry& entry : entries) {
        const PersistentId targetId = commands.create({}, [&target, sourceRegistry, entry, guid,
                                                           rootSource,
                                                           rootTransform](entt::entity entity) {
            entt::registry& destination = target.registry();
            const auto copy = [&](const auto& value) {
                destination.emplace<std::decay_t<decltype(value)>>(entity, value);
            };
            if (const auto* value = sourceRegistry->try_get<Name>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<LocalTransform>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<Layer>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<Disabled>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<Camera>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<Light>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<MeshRenderer>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<SpriteRenderer>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<SpriteMask>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<MaterialPropertyBlock>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<PlanarLight>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<PlanarShadowCaster>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<PlanarLightSettings>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<Decal>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<ReflectionProbe>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<LocalFogVolume>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<AudioSource>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<AudioListener>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<AudioReverbZone>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<RigidBody>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<Collider>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<RigidBody2D>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<Collider2D>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<Joint2D>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<MeshCollisionSettings>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<CompoundCollider>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<CharacterController>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<Script>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<NavAgent>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<NavMeshVolume>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<BehaviorTreeAgent>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<AnimationPlayer>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<AnimationBlendTree>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<AnimationGraph>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<AnimatorController>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<AnimationLOD>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<AnimationRig>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<SoftBody>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<MorphWeights>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<VideoPlayer>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<TimelinePlayerConfig>(entry.entity)) {
                copy(*value);
            }
            if (const auto* value = sourceRegistry->try_get<vfx::VfxEmitter>(entry.entity)) {
                copy(*value);
            }
            if (entry.id == rootSource) {
                destination.emplace_or_replace<LocalTransform>(entity, rootTransform);
            }
            const PrefabSource* nested = entry.id == rootSource
                                             ? nullptr
                                             : sourceRegistry->try_get<PrefabSource>(entry.entity);
            if (nested != nullptr) {
                destination.emplace<PrefabSource>(entity, *nested);
            } else {
                PrefabSource prefabSource;
                prefabSource.guid = guid;
                prefabSource.sourceId = entry.id;
                prefabSource.root = entry.id == rootSource;
                destination.emplace<PrefabSource>(entity, prefabSource);
            }
        });
        targetIds.emplace(entry.id.value, targetId);
        if (entry.id == rootSource) {
            rootTarget = targetId;
        }
    }

    for (const SourceEntry& entry : entries) {
        const auto* skin = sourceRegistry->try_get<SkinBinding>(entry.entity);
        if (skin == nullptr) {
            continue;
        }
        const SkinBinding sourceSkin = *skin;
        const PersistentId targetId = targetIds.at(entry.id.value);
        commands.withComponent(targetId, [&target, sourceSkin, targetIds](entt::entity entity) {
            SkinBinding remapped;
            remapped.joints.reserve(sourceSkin.joints.size());
            for (const PersistentId joint : sourceSkin.joints) {
                if (!joint.valid()) {
                    remapped.joints.push_back(PersistentId::invalid());
                    continue;
                }
                remapped.joints.push_back(targetIds.at(joint.value));
            }
            remapped.inverseBindMatrices = sourceSkin.inverseBindMatrices;
            target.registry().emplace<SkinBinding>(entity, std::move(remapped));
        });
    }

    for (const SourceEntry& entry : entries) {
        const SpringBone* springBone = sourceRegistry->try_get<SpringBone>(entry.entity);
        if (springBone == nullptr) {
            continue;
        }
        SpringBone remapped = *springBone;
        for (PersistentId& joint : remapped.joints) {
            if (joint.valid()) {
                joint = targetIds.at(joint.value);
            }
        }
        for (SpringBoneCollider& collider : remapped.colliders) {
            if (collider.entity.valid()) {
                collider.entity = targetIds.at(collider.entity.value);
            }
        }
        const PersistentId targetId = targetIds.at(entry.id.value);
        commands.withComponent(targetId, [&target, remapped](entt::entity entity) {
            target.registry().emplace<SpringBone>(entity, remapped);
        });
    }

    for (const SourceEntry& entry : entries) {
        const Joint* joint = sourceRegistry->try_get<Joint>(entry.entity);
        if (joint == nullptr) {
            continue;
        }
        Joint remapped = *joint;
        if (joint->connected.valid()) {
            remapped.connected = targetIds.at(joint->connected.value);
        }
        const PersistentId targetId = targetIds.at(entry.id.value);
        commands.withComponent(targetId, [&target, remapped](entt::entity entity) {
            target.registry().emplace<Joint>(entity, remapped);
        });
    }

    for (const SourceEntry& entry : entries) {
        const Joint2D* joint = sourceRegistry->try_get<Joint2D>(entry.entity);
        if (joint == nullptr) {
            continue;
        }
        Joint2D remapped = *joint;
        if (joint->connected.valid()) {
            remapped.connected = targetIds.at(joint->connected.value);
        }
        const PersistentId targetId = targetIds.at(entry.id.value);
        commands.withComponent(targetId, [&target, remapped](entt::entity entity) {
            target.registry().emplace<Joint2D>(entity, remapped);
        });
    }

    for (const SourceEntry& entry : entries) {
        const PersistentId targetId = targetIds.at(entry.id.value);
        const auto remapTarget = [targetIds](AnimationIKTarget& target) {
            if (target.space != AnimationIKSpace::Entity || !target.entity.valid()) {
                return;
            }
            const auto found = targetIds.find(target.entity.value);
            if (found != targetIds.end()) {
                target.entity = found->second;
            }
        };
        if (const AnimationFootIK* value = sourceRegistry->try_get<AnimationFootIK>(entry.entity);
            value != nullptr) {
            commands.withComponent(
                targetId, [&target, copy = *value, remapTarget](entt::entity entity) mutable {
                    AnimationFootIK foot = copy;
                    remapTarget(foot.left);
                    remapTarget(foot.right);
                    target.registry().emplace_or_replace<AnimationFootIK>(entity, std::move(foot));
                });
        }
        if (const AnimationHandIK* value = sourceRegistry->try_get<AnimationHandIK>(entry.entity);
            value != nullptr) {
            commands.withComponent(
                targetId, [&target, copy = *value, remapTarget](entt::entity entity) mutable {
                    AnimationHandIK hand = copy;
                    remapTarget(hand.left);
                    remapTarget(hand.right);
                    target.registry().emplace_or_replace<AnimationHandIK>(entity, std::move(hand));
                });
        }
        if (const AnimationLookAtIK* value =
                sourceRegistry->try_get<AnimationLookAtIK>(entry.entity);
            value != nullptr) {
            commands.withComponent(targetId, [&target, copy = *value,
                                              remapTarget](entt::entity entity) mutable {
                AnimationLookAtIK lookAt = copy;
                remapTarget(lookAt.target);
                target.registry().emplace_or_replace<AnimationLookAtIK>(entity, std::move(lookAt));
            });
        }
    }

    for (const SourceEntry& entry : entries) {
        const WheeledVehicle* vehicle = sourceRegistry->try_get<WheeledVehicle>(entry.entity);
        if (vehicle == nullptr) {
            continue;
        }
        WheeledVehicle remapped = *vehicle;
        if (vehicle->chassis.valid()) {
            remapped.chassis = targetIds.at(vehicle->chassis.value);
        }
        const PersistentId targetId = targetIds.at(entry.id.value);
        commands.withComponent(targetId, [&target, remapped](entt::entity entity) {
            target.registry().emplace<WheeledVehicle>(entity, remapped);
        });
    }

    for (const SourceEntry& entry : entries) {
        const WheeledVehicle2D* vehicle = sourceRegistry->try_get<WheeledVehicle2D>(entry.entity);
        if (vehicle == nullptr) {
            continue;
        }
        WheeledVehicle2D remapped = *vehicle;
        for (WheeledVehicle2DWheel& wheel : remapped.wheels) {
            if (wheel.wheel.valid()) {
                wheel.wheel = targetIds.at(wheel.wheel.value);
            }
        }
        const PersistentId targetId = targetIds.at(entry.id.value);
        commands.withComponent(targetId, [&target, remapped](entt::entity entity) {
            target.registry().emplace<WheeledVehicle2D>(entity, remapped);
        });
    }

    for (const SourceEntry& entry : entries) {
        const Ragdoll* ragdoll = sourceRegistry->try_get<Ragdoll>(entry.entity);
        if (ragdoll == nullptr) {
            continue;
        }
        Ragdoll remapped = *ragdoll;
        for (RagdollBone& bone : remapped.bones) {
            if (bone.entity.valid()) {
                bone.entity = targetIds.at(bone.entity.value);
            }
            if (bone.parent.valid()) {
                bone.parent = targetIds.at(bone.parent.value);
            }
        }
        const PersistentId targetId = targetIds.at(entry.id.value);
        commands.withComponent(targetId, [&target, remapped](entt::entity entity) {
            target.registry().emplace<Ragdoll>(entity, remapped);
        });
    }

    std::unordered_map<std::uint64_t, std::vector<PersistentId>> childrenByParent;
    for (const SourceEntry& entry : entries) {
        if (entry.id == rootSource) {
            continue;
        }
        const auto* sourceParent = sourceRegistry->try_get<Parent>(entry.entity);
        if (sourceParent == nullptr) {
            continue;
        }
        const PersistentId sourceParentId = source.persistentId(sourceParent->value);
        if (!sourceParentId.valid()) {
            continue;
        }
        const PersistentId parentTarget = targetIds.at(sourceParentId.value);
        const PersistentId childTarget = targetIds.at(entry.id.value);
        commands.withComponent(childTarget, [&target, parentTarget](entt::entity entity) {
            target.registry().emplace_or_replace<Parent>(entity,
                                                         Parent{target.lookup(parentTarget)});
        });
        childrenByParent[parentTarget.value].push_back(childTarget);
    }
    for (const auto& [parentTarget, childTargets] : childrenByParent) {
        commands.withComponent(PersistentId(parentTarget),
                               [&target, childTargets = childTargets](entt::entity entity) {
                                   auto& children =
                                       target.registry().get_or_emplace<Children>(entity);
                                   children.value.clear();
                                   children.value.reserve(childTargets.size());
                                   for (const PersistentId child : childTargets) {
                                       const entt::entity childEntity = target.lookup(child);
                                       if (childEntity != entt::null) {
                                           children.value.push_back(childEntity);
                                       }
                                   }
                               });
    }

    if (parent.valid() && rootTarget.valid()) {
        commands.withComponent(rootTarget, [&target, parent](entt::entity entity) {
            target.registry().emplace_or_replace<Parent>(entity, Parent{target.lookup(parent)});
        });
        commands.withComponent(parent, [&target, rootTarget](entt::entity entity) {
            auto& children = target.registry().get_or_emplace<Children>(entity);
            const entt::entity childEntity = target.lookup(rootTarget);
            if (childEntity != entt::null) {
                children.value.push_back(childEntity);
            }
        });
    }

    if (stats != nullptr) {
        *stats = instanceStats;
    }
    if (outRoot != nullptr) {
        *outRoot = rootTarget;
    }
    return true;
}

bool Prefab::applyInstanceOverrides(World& target, const PersistentId instanceRoot,
                                    PrefabOverrideStats* stats, std::string* error) {
    PrefabOverrideStats localStats;
    if (stats != nullptr) {
        *stats = {};
    }
    if (impl_ == nullptr || impl_->staging == nullptr) {
        return fail(error, "prefab is not initialized");
    }
    const PrefabSource* instanceSource = nullptr;
    entt::entity instanceEntity = entt::null;
    if (!validateInstanceRoot(target, instanceRoot, instanceSource, instanceEntity, error)) {
        return false;
    }
    (void)instanceEntity;
    if (instanceSource->guid != impl_->guid) {
        return fail(error, "instance belongs to a different prefab");
    }
    if (instanceSource->sourceId != impl_->root) {
        return fail(error, "instance source root does not match the prefab");
    }

    World& staging = *impl_->staging;
    const entt::entity rootEntity = target.lookup(instanceRoot);
    const std::vector<entt::entity> entities = collectSubtree(target, rootEntity);
    std::unordered_map<entt::entity, PersistentId> matchedSources;
    std::unordered_map<entt::entity, entt::entity> matchedStaging;
    std::vector<entt::entity> unmatched;
    for (const entt::entity entity : entities) {
        const PrefabSource* entry = target.registry().try_get<PrefabSource>(entity);
        if (entry != nullptr && entry->guid != impl_->guid) {
            continue;
        }
        if (entry != nullptr && entry->sourceId.valid()) {
            const entt::entity sourceEntity = staging.lookup(entry->sourceId);
            if (sourceEntity != entt::null) {
                matchedSources.emplace(entity, entry->sourceId);
                matchedStaging.emplace(entity, sourceEntity);
                ++localStats.entities;
                copyOverrideComponents(target.registry(), staging.registry(), staging.commands(),
                                       entity, sourceEntity, entry->sourceId != impl_->root,
                                       localStats);
                continue;
            }
        }
        unmatched.push_back(entity);
    }
    staging.endFrame(0.0F);

    const auto depthOf = [&](const entt::entity entity) {
        int depth = 0;
        entt::entity cursor = entity;
        std::unordered_set<entt::entity> visited;
        while (cursor != entt::null && visited.insert(cursor).second) {
            if (cursor == rootEntity) {
                return depth;
            }
            const auto* parent = target.registry().try_get<Parent>(cursor);
            cursor = parent != nullptr ? parent->value : entt::null;
            ++depth;
        }
        return -1;
    };
    std::sort(unmatched.begin(), unmatched.end(),
              [&](const entt::entity left, const entt::entity right) {
                  return depthOf(left) < depthOf(right);
              });

    std::unordered_map<entt::entity, PersistentId> newSources;
    std::unordered_map<entt::entity, PersistentId> newParents;
    for (const entt::entity entity : unmatched) {
        if (entity == rootEntity) {
            ++localStats.skipped;
            continue;
        }
        const auto* entry = target.registry().try_get<PrefabSource>(entity);
        if (entry != nullptr && entry->guid != impl_->guid) {
            ++localStats.skipped;
            continue;
        }
        const auto* parent = target.registry().try_get<Parent>(entity);
        if (parent == nullptr || parent->value == entt::null) {
            ++localStats.skipped;
            continue;
        }
        PersistentId stageParent;
        const auto matched = matchedSources.find(parent->value);
        if (matched != matchedSources.end()) {
            stageParent = matched->second;
        } else {
            const auto created = newSources.find(parent->value);
            if (created != newSources.end()) {
                stageParent = created->second;
            }
        }
        if (!stageParent.valid()) {
            ++localStats.skipped;
            continue;
        }
        const PersistentId newId = staging.commands().create(stageParent);
        newSources.emplace(entity, newId);
        newParents.emplace(entity, stageParent);
    }
    staging.endFrame(0.0F);

    for (const auto& [entity, newId] : newSources) {
        const entt::entity stageEntity = staging.lookup(newId);
        if (stageEntity == entt::null) {
            return fail(error, "failed to create a prefab child entity");
        }
        ++localStats.entities;
        ++localStats.addedEntities;
        copyOverrideComponents(target.registry(), staging.registry(), staging.commands(), entity,
                               stageEntity, true, localStats);
        target.commands().addComponent<PrefabSource>(entity,
                                                     PrefabSource{impl_->guid, newId, false});
        const PersistentId parentId = newParents.at(entity);
        staging.commands().withComponent(parentId, [&staging, newId](entt::entity parentEntity) {
            auto& children = staging.registry().get_or_emplace<Children>(parentEntity);
            const entt::entity child = staging.lookup(newId);
            if (child != entt::null && std::find(children.value.begin(), children.value.end(),
                                                 child) == children.value.end()) {
                children.value.push_back(child);
            }
        });
    }
    staging.endFrame(0.0F);
    target.endFrame(0.0F);

    visitNestedPrefabEntities(
        target, rootEntity, staging, staging.lookup(impl_->root), impl_->guid, matchedStaging,
        [&](const entt::entity sceneEntity, const entt::entity stagedEntity) {
            const std::size_t before = localStats.components;
            copyOverrideComponents(target.registry(), staging.registry(), staging.commands(),
                                   sceneEntity, stagedEntity, true, localStats);
            localStats.nestedComponents += localStats.components - before;
        },
        localStats);
    staging.endFrame(0.0F);

    std::unordered_set<std::uint64_t> keptSourceIds;
    keptSourceIds.insert(impl_->root.value);
    for (const auto& [entity, sourceId] : matchedSources) {
        (void)entity;
        keptSourceIds.insert(sourceId.value);
    }
    for (const auto& [entity, sourceId] : newSources) {
        (void)entity;
        keptSourceIds.insert(sourceId.value);
    }

    const entt::entity stagingRoot = staging.lookup(impl_->root);
    const std::vector<entt::entity> stagingEntities = collectSubtree(staging, stagingRoot);
    std::unordered_map<entt::entity, entt::entity> parentOf;
    std::unordered_map<entt::entity, std::vector<entt::entity>> childrenOf;
    parentOf.reserve(stagingEntities.size());
    childrenOf.reserve(stagingEntities.size());
    for (const entt::entity entity : stagingEntities) {
        const auto* parent = staging.registry().try_get<Parent>(entity);
        if (parent != nullptr && parent->value != entt::null) {
            parentOf.emplace(entity, parent->value);
            childrenOf[parent->value].push_back(entity);
        }
    }

    std::vector<entt::entity> removed;
    std::function<void(entt::entity, bool, bool)> visit =
        [&](const entt::entity entity, const bool parentKept, const bool parentProtected) {
            bool keep = parentKept;
            bool protectNested = parentKept && parentProtected;
            if (parentKept && !parentProtected) {
                const auto* source = staging.registry().try_get<PrefabSource>(entity);
                if (source != nullptr && source->guid != impl_->guid) {
                    protectNested = true;
                } else {
                    const PersistentId sourceId = staging.persistentId(entity);
                    keep = sourceId.valid() && keptSourceIds.contains(sourceId.value);
                }
            }
            if (!keep) {
                removed.push_back(entity);
            }
            const auto children = childrenOf.find(entity);
            if (children != childrenOf.end()) {
                for (const entt::entity child : children->second) {
                    visit(child, keep, protectNested);
                }
            }
        };
    visit(stagingRoot, true, false);

    for (const entt::entity entity : removed) {
        const auto parent = parentOf.find(entity);
        if (parent == parentOf.end()) {
            continue;
        }
        const PersistentId parentId = staging.persistentId(parent->second);
        staging.commands().withComponent(parentId, [&staging, entity](entt::entity parentEntity) {
            auto* children = staging.registry().try_get<Children>(parentEntity);
            if (children == nullptr) {
                return;
            }
            children->value.erase(
                std::remove(children->value.begin(), children->value.end(), entity),
                children->value.end());
        });
    }
    for (auto iterator = removed.rbegin(); iterator != removed.rend(); ++iterator) {
        staging.commands().destroy(staging.persistentId(*iterator));
    }
    staging.endFrame(0.0F);
    localStats.removedEntities = removed.size();

    if (stats != nullptr) {
        *stats = localStats;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}
bool Prefab::revertInstanceOverrides(World& target, const PersistentId instanceRoot,
                                     PrefabOverrideStats* stats, std::string* error) const {
    PrefabOverrideStats localStats;
    if (stats != nullptr) {
        *stats = {};
    }
    if (impl_ == nullptr || impl_->staging == nullptr) {
        return fail(error, "prefab is not initialized");
    }
    const PrefabSource* instanceSource = nullptr;
    entt::entity instanceEntity = entt::null;
    if (!validateInstanceRoot(target, instanceRoot, instanceSource, instanceEntity, error)) {
        return false;
    }
    (void)instanceEntity;
    if (instanceSource->guid != impl_->guid) {
        return fail(error, "instance belongs to a different prefab");
    }
    if (instanceSource->sourceId != impl_->root) {
        return fail(error, "instance source root does not match the prefab");
    }

    const entt::entity rootEntity = target.lookup(instanceRoot);
    const std::vector<entt::entity> entities = collectSubtree(target, rootEntity);
    World& staging = *impl_->staging;
    std::unordered_map<entt::entity, entt::entity> matchedStaging;
    for (const entt::entity entity : entities) {
        const PrefabSource* entry = target.registry().try_get<PrefabSource>(entity);
        if (entry == nullptr || entry->guid != impl_->guid || !entry->sourceId.valid()) {
            continue;
        }
        const entt::entity sourceEntity = staging.lookup(entry->sourceId);
        if (sourceEntity == entt::null) {
            ++localStats.skipped;
            continue;
        }
        matchedStaging.emplace(entity, sourceEntity);
        ++localStats.entities;
        copyOverrideComponents(staging.registry(), target.registry(), target.commands(),
                               sourceEntity, entity, entry->sourceId != impl_->root, localStats);
    }
    visitNestedPrefabEntities(
        target, rootEntity, staging, staging.lookup(impl_->root), impl_->guid, matchedStaging,
        [&](const entt::entity sceneEntity, const entt::entity stagedEntity) {
            const std::size_t before = localStats.components;
            copyOverrideComponents(staging.registry(), target.registry(), target.commands(),
                                   stagedEntity, sceneEntity, true, localStats);
            localStats.nestedComponents += localStats.components - before;
        },
        localStats);
    target.endFrame(0.0F);
    if (stats != nullptr) {
        *stats = localStats;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool Prefab::rebuildInstance(World& target, const PersistentId instanceRoot, PersistentId* outRoot,
                             PrefabInstanceStats* stats, std::string* error) const {
    if (stats != nullptr) {
        *stats = {};
    }
    if (outRoot != nullptr) {
        *outRoot = PersistentId::invalid();
    }
    if (impl_ == nullptr || impl_->staging == nullptr) {
        return fail(error, "prefab is not initialized");
    }
    const PrefabSource* instanceSource = nullptr;
    entt::entity instanceEntity = entt::null;
    if (!validateInstanceRoot(target, instanceRoot, instanceSource, instanceEntity, error)) {
        return false;
    }
    if (instanceSource->guid != impl_->guid || instanceSource->sourceId != impl_->root) {
        return fail(error, "instance source root does not match the prefab");
    }

    LocalTransform rootTransform;
    if (const auto* transform = target.registry().try_get<LocalTransform>(instanceEntity)) {
        rootTransform = *transform;
    }
    PersistentId parentId;
    entt::entity parentEntity = entt::null;
    std::size_t childIndex = std::numeric_limits<std::size_t>::max();
    if (const auto* parent = target.registry().try_get<Parent>(instanceEntity)) {
        parentEntity = parent->value;
        if (parentEntity != entt::null && target.registry().valid(parentEntity)) {
            parentId = target.persistentId(parentEntity);
            if (const auto* children = target.registry().try_get<Children>(parentEntity)) {
                const auto found =
                    std::find(children->value.begin(), children->value.end(), instanceEntity);
                if (found != children->value.end()) {
                    childIndex = static_cast<std::size_t>(found - children->value.begin());
                }
            }
        }
    }

    const std::vector<entt::entity> oldEntities = collectSubtree(target, instanceEntity);
    std::vector<PersistentId> oldIds;
    oldIds.reserve(oldEntities.size());
    for (const entt::entity entity : oldEntities) {
        const PersistentId id = target.persistentId(entity);
        if (id.valid()) {
            oldIds.push_back(id);
        }
    }

    PersistentId newRoot;
    PrefabInstanceStats localStats;
    if (!instantiateDeferred(target, target.commands(), parentId, rootTransform, error, &localStats,
                             &newRoot)) {
        return false;
    }
    target.endFrame(0.0F);

    const entt::entity newRootEntity = target.lookup(newRoot);
    if (newRootEntity == entt::null) {
        return fail(error, "rebuilt prefab has no root entity");
    }
    if (parentId.valid()) {
        target.commands().withComponent(
            parentId, [&target, instanceEntity, newRootEntity, childIndex](entt::entity parent) {
                auto& children = target.registry().get_or_emplace<Children>(parent);
                children.value.erase(
                    std::remove(children.value.begin(), children.value.end(), instanceEntity),
                    children.value.end());
                children.value.erase(
                    std::remove(children.value.begin(), children.value.end(), newRootEntity),
                    children.value.end());
                const std::size_t index =
                    childIndex < children.value.size() ? childIndex : children.value.size();
                children.value.insert(children.value.begin() + static_cast<std::ptrdiff_t>(index),
                                      newRootEntity);
            });
    }
    for (const PersistentId oldId : oldIds) {
        target.commands().destroy(oldId);
    }
    target.endFrame(0.0F);

    if (outRoot != nullptr) {
        *outRoot = newRoot;
    }
    if (stats != nullptr) {
        *stats = localStats;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool Prefab::valid() const noexcept { return impl_ != nullptr && impl_->staging != nullptr; }

hbn::World* Prefab::world() noexcept { return impl_ != nullptr ? impl_->staging.get() : nullptr; }

const hbn::World* Prefab::world() const noexcept {
    return impl_ != nullptr ? impl_->staging.get() : nullptr;
}

std::size_t Prefab::entityCount() const noexcept { return impl_ != nullptr ? impl_->entities : 0; }

PersistentId Prefab::rootSourceId() const noexcept {
    return impl_ != nullptr ? impl_->root : PersistentId::invalid();
}

asset::AssetGuid Prefab::sourceGuid() const noexcept {
    return impl_ != nullptr ? impl_->guid : asset::AssetGuid{};
}

} // namespace hbn::scene
