#include <hbn/streaming/world_bake.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <hbn/core/cell_id.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/vfx_components.hpp>
#include <hbn/world/world.hpp>

namespace hbn::streaming {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

Mat4 multiply(const Mat4& left, const Mat4& right) {
    Mat4 result{};
    for (std::size_t column = 0; column < 4; ++column) {
        for (std::size_t row = 0; row < 4; ++row) {
            float value = 0.0f;
            for (std::size_t inner = 0; inner < 4; ++inner) {
                value += left.values[inner * 4 + row] * right.values[column * 4 + inner];
            }
            result.values[column * 4 + row] = value;
        }
    }
    return result;
}

Mat4 localMatrix(const LocalTransform& transform) {
    Quat rotation = transform.rotation;
    const float lengthSquared = rotation.x * rotation.x + rotation.y * rotation.y +
                                rotation.z * rotation.z + rotation.w * rotation.w;
    if (lengthSquared > 1.0e-12f) {
        const float inverseLength = 1.0f / std::sqrt(lengthSquared);
        rotation.x *= inverseLength;
        rotation.y *= inverseLength;
        rotation.z *= inverseLength;
        rotation.w *= inverseLength;
    } else {
        rotation = Quat::identity();
    }
    const float x = rotation.x;
    const float y = rotation.y;
    const float z = rotation.z;
    const float w = rotation.w;
    const float xx = x * x;
    const float yy = y * y;
    const float zz = z * z;
    const float xy = x * y;
    const float xz = x * z;
    const float yz = y * z;
    const float xw = x * w;
    const float yw = y * w;
    const float zw = z * w;
    Mat4 matrix = Mat4::identity();
    matrix.values[0] = (1.0f - 2.0f * (yy + zz)) * transform.scale.x;
    matrix.values[1] = (2.0f * (xy + zw)) * transform.scale.x;
    matrix.values[2] = (2.0f * (xz - yw)) * transform.scale.x;
    matrix.values[4] = (2.0f * (xy - zw)) * transform.scale.y;
    matrix.values[5] = (1.0f - 2.0f * (xx + zz)) * transform.scale.y;
    matrix.values[6] = (2.0f * (yz + xw)) * transform.scale.y;
    matrix.values[8] = (2.0f * (xz + yw)) * transform.scale.z;
    matrix.values[9] = (2.0f * (yz - xw)) * transform.scale.z;
    matrix.values[10] = (1.0f - 2.0f * (xx + yy)) * transform.scale.z;
    matrix.values[12] = transform.position.x;
    matrix.values[13] = transform.position.y;
    matrix.values[14] = transform.position.z;
    return matrix;
}

Mat4 worldMatrix(const World& world, const entt::entity entity,
                 std::unordered_map<entt::entity, Mat4>& cache, std::size_t depth = 0) {
    if (const auto cached = cache.find(entity); cached != cache.end()) {
        return cached->second;
    }
    if (depth > 256) {
        return Mat4::identity();
    }
    Mat4 result = Mat4::identity();
    if (const LocalTransform* transform = world.registry().try_get<LocalTransform>(entity);
        transform != nullptr) {
        result = localMatrix(*transform);
    }
    if (const Parent* parent = world.registry().try_get<Parent>(entity);
        parent != nullptr && parent->value != entt::null &&
        world.registry().valid(parent->value)) {
        result = multiply(worldMatrix(world, parent->value, cache, depth + 1), result);
    }
    cache.emplace(entity, result);
    return result;
}

std::string cellSceneName(const std::string& prefix, std::uint16_t slot) {
    std::string result = prefix.empty() ? "world" : prefix;
    if (!result.empty() && result.back() != '/') {
        result.push_back('/');
    }
    result += "cell_";
    result += std::to_string(slot);
    return result;
}

std::string cellHlodName(const std::string& prefix, std::uint16_t slot) {
    std::string result = prefix.empty() ? "world" : prefix;
    if (!result.empty() && result.back() != '/') {
        result.push_back('/');
    }
    result += "hlod/cell_";
    result += std::to_string(slot);
    result += ".hbnhlod";
    return result;
}

bool collectCrossCellReferences(const World& world, std::unordered_set<std::uint16_t>& slots,
                                std::string* error) {
    const entt::registry& registry = world.registry();
    const auto mark = [&slots, error](std::uint16_t sourceSlot, PersistentId reference,
                                      const char* what) {
        if (!reference.valid()) {
            return true;
        }
        const std::uint16_t targetSlot = cellSlotOf(reference);
        if (targetSlot == sourceSlot) {
            return true;
        }
        if (targetSlot == kGlobalCellSlot || sourceSlot == kGlobalCellSlot) {
            return fail(error, std::string(what) +
                                   " crosses the global cell, which is not supported");
        }
        slots.insert(sourceSlot);
        slots.insert(targetSlot);
        return true;
    };

    for (const auto [entity, id] : registry.view<const PersistentId>().each()) {
        if (!id.valid()) {
            return fail(error, "target world contains an invalid persistent id");
        }
        const std::uint16_t sourceSlot = cellSlotOf(id);
        if (const Parent* parent = registry.try_get<Parent>(entity);
            parent != nullptr && parent->value != entt::null) {
            const PersistentId parentId = world.persistentId(parent->value);
            if (!parentId.valid() || cellSlotOf(parentId) != sourceSlot) {
                return fail(error, "cross-cell hierarchy references are not supported");
            }
        }
        if (const Joint* joint = registry.try_get<Joint>(entity);
            joint != nullptr && !mark(sourceSlot, joint->connected, "joint")) {
            return false;
        }
        if (const WheeledVehicle* vehicle = registry.try_get<WheeledVehicle>(entity);
            vehicle != nullptr && !mark(sourceSlot, vehicle->chassis, "vehicle")) {
            return false;
        }
        if (const Ragdoll* ragdoll = registry.try_get<Ragdoll>(entity); ragdoll != nullptr) {
            for (const RagdollBone& bone : ragdoll->bones) {
                if (!mark(sourceSlot, bone.entity, "ragdoll") ||
                    !mark(sourceSlot, bone.parent, "ragdoll")) {
                    return false;
                }
            }
        }
        if (const SkinBinding* skin = registry.try_get<SkinBinding>(entity); skin != nullptr) {
            for (const PersistentId joint : skin->joints) {
                if (!mark(sourceSlot, joint, "skin")) {
                    return false;
                }
            }
        }
    }
    return true;
}

} // namespace

bool bakeWorldPartition(const World& source, const WorldBakeConfig& config,
                        WorldBakeResult& out, std::string* error) {
    if (!(config.cellHeight > 0.0f) || !(config.terrainChunkSize > 0.0f)) {
        return fail(error, "world bake config dimensions must be positive");
    }

    WorldPartition partition;
    if (!partition.configure(config.partition, error)) {
        return false;
    }
    if (config.unassignedCell != 0 &&
        config.unassignedCell > partition.cellCount()) {
        return fail(error, "unassigned cell slot is outside the partition grid");
    }

    std::vector<WorldBakeIssue> issues;
    const entt::registry& registry = source.registry();
    std::vector<PersistentId> ids;
    for (const auto [entity, id] : registry.view<const PersistentId>().each()) {
        (void)entity;
        if (!id.valid()) {
            return fail(error, "source world contains an invalid persistent id");
        }
        ids.push_back(id);
    }
    const auto* entityStorage = registry.storage<entt::entity>();
    if (entityStorage != nullptr && entityStorage->size() != ids.size()) {
        return fail(error, "source world contains entities without a persistent id");
    }
    std::sort(ids.begin(), ids.end(),
              [](PersistentId left, PersistentId right) { return left.value < right.value; });

    std::unordered_map<std::uint64_t, PersistentId> parents;
    std::unordered_map<std::uint64_t, std::vector<PersistentId>> children;
    std::unordered_set<std::uint64_t> known;
    known.reserve(ids.size());
    for (const PersistentId id : ids) {
        known.insert(id.value);
    }
    for (const PersistentId id : ids) {
        const entt::entity entity = source.lookup(id);
        if (entity == entt::null) {
            return fail(error, "source entity is missing for id " + std::to_string(id.value));
        }
        const Parent* parent = registry.try_get<Parent>(entity);
        if (parent == nullptr || parent->value == entt::null) {
            continue;
        }
        const PersistentId parentId = source.persistentId(parent->value);
        if (!parentId.valid()) {
            return fail(error, "entity " + std::to_string(id.value) +
                                   " has a parent without a persistent id");
        }
        if (!known.contains(parentId.value)) {
            return fail(error, "entity " + std::to_string(id.value) +
                                   " references a parent outside the source scene");
        }
        parents.emplace(id.value, parentId);
        children[parentId.value].push_back(id);
    }

    std::unordered_map<std::uint64_t, std::uint16_t> slots;
    slots.reserve(ids.size());
    for (const PersistentId root : ids) {
        if (parents.contains(root.value)) {
            continue;
        }

        Vec3 position{};
        std::unordered_set<std::uint64_t> guard;
        PersistentId cursor = root;
        while (cursor.valid()) {
            if (!guard.insert(cursor.value).second) {
                return fail(error, "source hierarchy contains a cycle at entity " +
                                       std::to_string(cursor.value));
            }
            const entt::entity entity = source.lookup(cursor);
            if (entity == entt::null) {
                return fail(error, "source hierarchy references a missing entity");
            }
            if (const LocalTransform* transform = registry.try_get<LocalTransform>(entity)) {
                position = Vec3{position.x + transform->position.x,
                                position.y + transform->position.y,
                                position.z + transform->position.z};
            }
            const auto parent = parents.find(cursor.value);
            if (parent == parents.end()) {
                break;
            }
            cursor = parent->second;
        }

        const std::optional<CellCoord> coord = partition.coordForPoint(position);
        std::uint16_t slot = 0;
        if (!coord.has_value()) {
            if (config.unassignedCell == 0) {
                return fail(error, "entity " + std::to_string(root.value) +
                                       " is outside the partition grid");
            }
            slot = config.unassignedCell;
            issues.push_back(WorldBakeIssue{
                WorldBakeIssueKind::UnassignedEntity, root, slot, 0,
                "entity " + std::to_string(root.value) + " is outside the grid; assigned to cell " +
                    std::to_string(slot)});
        } else {
            slot = partition.slotFor(*coord);
        }

        std::vector<PersistentId> pending{root};
        while (!pending.empty()) {
            const PersistentId current = pending.back();
            pending.pop_back();
            if (!slots.emplace(current.value, slot).second) {
                return fail(error, "source entity appears in more than one hierarchy");
            }
            const auto childIt = children.find(current.value);
            if (childIt != children.end()) {
                pending.insert(pending.end(), childIt->second.begin(), childIt->second.end());
            }
        }
    }
    if (slots.size() != ids.size()) {
        return fail(error, "source hierarchy contains a cycle or orphaned entity");
    }

    std::vector<PersistentId> ordered = ids;
    std::sort(ordered.begin(), ordered.end(), [&slots](PersistentId left, PersistentId right) {
        const std::uint16_t leftSlot = slots.at(left.value);
        const std::uint16_t rightSlot = slots.at(right.value);
        if (leftSlot != rightSlot) {
            return leftSlot < rightSlot;
        }
        return left.value < right.value;
    });

    std::unordered_map<std::uint64_t, PersistentId> targetIds;
    targetIds.reserve(ordered.size());
    std::unordered_map<std::uint16_t, std::uint64_t> nextLocal;
    World target;
    for (const PersistentId sourceId : ordered) {
        const std::uint16_t slot = slots.at(sourceId.value);
        const std::uint64_t local = ++nextLocal[slot];
        if (local > kMaxCellLocalId) {
            return fail(error, "cell " + std::to_string(slot) + " has too many entities");
        }
        const PersistentId targetId = makeCellEntityId(slot, local);
        if (!targetId.valid()) {
            return fail(error, "failed to allocate a cell entity id");
        }
        targetIds.emplace(sourceId.value, targetId);
        target.commands().createWithId(targetId);
    }
    target.endFrame();

    const std::uint32_t cellEntityLimit = config.maxEntitiesPerCell != 0
                                              ? config.maxEntitiesPerCell
                                              : config.streaming.maxInstancesPerFrame;
    if (cellEntityLimit != 0) {
        for (const auto& [slot, count] : nextLocal) {
            if (count > cellEntityLimit) {
                issues.push_back(WorldBakeIssue{
                    WorldBakeIssueKind::OversizedCell, PersistentId::invalid(), slot,
                    static_cast<std::size_t>(count),
                    "cell " + std::to_string(slot) + " has " + std::to_string(count) +
                        " entities, above the limit " + std::to_string(cellEntityLimit)});
            }
        }
    }

    const auto remap = [&targetIds, error](PersistentId& id, const char* what) {
        if (!id.valid()) {
            return true;
        }
        const auto it = targetIds.find(id.value);
        if (it == targetIds.end()) {
            if (error != nullptr) {
                *error = std::string(what) + " references an entity outside the scene";
            }
            return false;
        }
        id = it->second;
        return true;
    };

    for (const PersistentId sourceId : ordered) {
        const entt::entity sourceEntity = source.lookup(sourceId);
        const entt::entity targetEntity = target.lookup(targetIds.at(sourceId.value));
        if (sourceEntity == entt::null || targetEntity == entt::null) {
            return fail(error, "failed to create target entity for id " +
                                   std::to_string(sourceId.value));
        }

        const auto copy = [&](auto tag) {
            using T = std::decay_t<decltype(tag)>;
            if (const T* value = registry.try_get<T>(sourceEntity)) {
                target.registry().emplace<T>(targetEntity, *value);
            }
        };
        copy(Name{});
        copy(LocalTransform{});
        copy(Layer{});
        copy(Disabled{});
        copy(Camera{});
        copy(Light{});
        copy(MeshRenderer{});
        copy(SpriteRenderer{});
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
        copy(MeshCollisionSettings{});
        copy(CompoundCollider{});
        copy(CharacterController{});
        copy(Script{});
        copy(AnimationPlayer{});
        copy(AnimationBlendTree{});
        copy(MorphWeights{});
        copy(SkinBinding{});
        copy(Joint{});
        copy(WheeledVehicle{});
        copy(Ragdoll{});
        copy(PrefabSource{});
        copy(vfx::VfxEmitter{});

        if (const Parent* parent = registry.try_get<Parent>(sourceEntity);
            parent != nullptr && parent->value != entt::null) {
            const PersistentId parentId = source.persistentId(parent->value);
            const auto targetParent = targetIds.find(parentId.value);
            if (targetParent == targetIds.end()) {
                return fail(error, "entity " + std::to_string(sourceId.value) +
                                       " references a parent outside the scene");
            }
            target.registry().emplace<Parent>(
                targetEntity, Parent{target.lookup(targetParent->second)});
        }

        if (Joint* joint = target.registry().try_get<Joint>(targetEntity)) {
            if (!remap(joint->connected, "joint")) {
                return false;
            }
        }
        if (WheeledVehicle* vehicle = target.registry().try_get<WheeledVehicle>(targetEntity)) {
            if (!remap(vehicle->chassis, "vehicle")) {
                return false;
            }
        }
        if (Ragdoll* ragdoll = target.registry().try_get<Ragdoll>(targetEntity)) {
            for (RagdollBone& bone : ragdoll->bones) {
                if (!remap(bone.entity, "ragdoll") || !remap(bone.parent, "ragdoll")) {
                    return false;
                }
            }
        }
        if (SkinBinding* skin = target.registry().try_get<SkinBinding>(targetEntity)) {
            for (PersistentId& joint : skin->joints) {
                if (!remap(joint, "skin")) {
                    return false;
                }
            }
        }
    }

    std::unordered_set<std::uint16_t> crossCellSlots;
    if (!collectCrossCellReferences(target, crossCellSlots, error)) {
        return false;
    }
    if (!crossCellSlots.empty() &&
        config.crossCellReferences == CrossCellReferencePolicy::Error) {
        return fail(error, "cross-cell references are not allowed by the bake policy");
    }
    const bool allowExternalReferences =
        config.crossCellReferences == CrossCellReferencePolicy::AlwaysLoaded;

    std::unordered_map<std::uint16_t, std::vector<HlodSourceInstance>> hlodInstances;
    if (config.bakeHlod) {
        std::unordered_map<entt::entity, Mat4> transformCache;
        for (const auto [entity, renderer] : target.registry().view<const MeshRenderer>().each()) {
            const Disabled* disabled = target.registry().try_get<Disabled>(entity);
            if (disabled != nullptr && disabled->disabled()) {
                continue;
            }
            if (target.registry().try_get<SkinBinding>(entity) != nullptr ||
                target.registry().try_get<MorphWeights>(entity) != nullptr ||
                target.registry().try_get<Script>(entity) != nullptr ||
                target.registry().try_get<AnimationPlayer>(entity) != nullptr ||
                target.registry().try_get<AnimationBlendTree>(entity) != nullptr) {
                continue;
            }
            if (!renderer.mesh.valid() || renderer.materials.empty() ||
                !renderer.materials.front().valid()) {
                continue;
            }
            const PersistentId id = target.persistentId(entity);
            if (!id.valid() || cellSlotOf(id) == kGlobalCellSlot) {
                continue;
            }
            hlodInstances[cellSlotOf(id)].push_back(HlodSourceInstance{
                renderer.mesh, renderer.materials.front(),
                worldMatrix(target, entity, transformCache)});
        }
    }

    std::sort(issues.begin(), issues.end(),
              [](const WorldBakeIssue& left, const WorldBakeIssue& right) {
                  if (left.slot != right.slot) {
                      return left.slot < right.slot;
                  }
                  if (left.kind != right.kind) {
                      return left.kind < right.kind;
                  }
                  return left.entity.value < right.entity.value;
              });

    WorldManifest manifest;
    manifest.schema = kWorldManifestSchema;
    manifest.name = config.name;
    manifest.origin = config.partition.origin;
    manifest.cellSize = config.partition.cellSize;
    manifest.gridX = config.partition.cellCountX;
    manifest.gridZ = config.partition.cellCountZ;
    manifest.terrainChunkSize = config.terrainChunkSize;
    manifest.settings = config.sceneSettingsRefs;
    manifest.streaming = config.streaming;

    WorldBakeResult result;
    result.manifest = std::move(manifest);
    result.issues = std::move(issues);
    for (std::uint32_t rawSlot = 1; rawSlot <= partition.cellCount(); ++rawSlot) {
        const std::uint16_t slot = static_cast<std::uint16_t>(rawSlot);
        if (!nextLocal.contains(slot)) {
            continue;
        }
        const CellDesc* cell = partition.findBySlot(slot);
        if (cell == nullptr) {
            return fail(error, "partition cell disappeared during bake");
        }
        BakedCell baked;
        baked.desc = *cell;
        baked.desc.scene = cellSceneName(config.cellScenePrefix, slot);
        baked.desc.id = "cell_" + std::to_string(slot);
        baked.desc.alwaysLoaded = crossCellSlots.contains(slot);
        if (config.bakeHlod) {
            baked.hlod.schema = kHlodSchema;
            baked.hlod.cell = baked.desc.id;
            HlodCluster cluster;
            cluster.bounds.min = partition.cellMin(cell->coord);
            cluster.bounds.max =
                Vec3{cluster.bounds.min.x + config.partition.cellSize,
                     cluster.bounds.min.y + config.cellHeight,
                     cluster.bounds.min.z + config.partition.cellSize};
            cluster.proxy = "bounds";
            const int radiusCells = std::max(1, config.streaming.hlodRadius);
            cluster.lods.push_back(HlodLod{
                {}, {}, static_cast<float>(radiusCells) * config.partition.cellSize});
            baked.hlod.clusters.push_back(std::move(cluster));
            baked.hlodAddress = cellHlodName(config.cellScenePrefix, slot);
            baked.desc.hlod = baked.hlodAddress;
        }
        if (const auto instances = hlodInstances.find(slot); instances != hlodInstances.end()) {
            baked.hlodInstances = std::move(instances->second);
        }
        if (!scene::SceneWriter::writeCell(target, slot, config.sceneSettings, baked.scene,
                                           error, &baked.stats, allowExternalReferences)) {
            return false;
        }

        WorldCellDesc manifestCell;
        manifestCell.id = baked.desc.id;
        manifestCell.slot = slot;
        manifestCell.boundsMin = partition.cellMin(cell->coord);
        manifestCell.boundsSize =
            Vec3{config.partition.cellSize, config.cellHeight, config.partition.cellSize};
        manifestCell.scene = baked.desc.scene;
        manifestCell.hlod = baked.desc.hlod;
        manifestCell.alwaysLoaded = baked.desc.alwaysLoaded;
        result.manifest.cells.push_back(std::move(manifestCell));
        result.cells.push_back(std::move(baked));
    }

    out = std::move(result);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace hbn::streaming
