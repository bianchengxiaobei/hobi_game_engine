#include <hbn/destruction/destruction.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <entt/entity/registry.hpp>

#include <hbn/core/log.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/system_scheduler.hpp>
#include <hbn/world/world.hpp>

namespace hbn::destruction {
namespace {

constexpr std::size_t kMaxHierarchyDepth = 64;
constexpr std::size_t kMaxDetachableParts = 8;

Mat4 localMatrix(const LocalTransform& transform) {
    Quat rotation = transform.rotation;
    const float lengthSquared = rotation.x * rotation.x + rotation.y * rotation.y +
                                rotation.z * rotation.z + rotation.w * rotation.w;
    if (lengthSquared > 1.0e-12F) {
        const float inverseLength = 1.0F / std::sqrt(lengthSquared);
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
    matrix.values[0] = (1.0F - 2.0F * (yy + zz)) * transform.scale.x;
    matrix.values[1] = (2.0F * (xy + zw)) * transform.scale.x;
    matrix.values[2] = (2.0F * (xz - yw)) * transform.scale.x;
    matrix.values[4] = (2.0F * (xy - zw)) * transform.scale.y;
    matrix.values[5] = (1.0F - 2.0F * (xx + zz)) * transform.scale.y;
    matrix.values[6] = (2.0F * (yz + xw)) * transform.scale.y;
    matrix.values[8] = (2.0F * (xz + yw)) * transform.scale.z;
    matrix.values[9] = (2.0F * (yz - xw)) * transform.scale.z;
    matrix.values[10] = (1.0F - 2.0F * (xx + yy)) * transform.scale.z;
    matrix.values[12] = transform.position.x;
    matrix.values[13] = transform.position.y;
    matrix.values[14] = transform.position.z;
    return matrix;
}

bool worldMatrix(const entt::registry& registry, const entt::entity entity, Mat4& matrix,
                 const std::size_t depth = 0) {
    if (depth > kMaxHierarchyDepth) {
        return false;
    }
    const LocalTransform* local = registry.try_get<LocalTransform>(entity);
    if (local == nullptr) {
        return false;
    }
    matrix = localMatrix(*local);
    const Parent* parent = registry.try_get<Parent>(entity);
    if (parent == nullptr || parent->value == entt::null || !registry.valid(parent->value)) {
        return true;
    }
    Mat4 parentWorld = Mat4::identity();
    if (worldMatrix(registry, parent->value, parentWorld, depth + 1)) {
        matrix = parentWorld * matrix;
    }
    return true;
}

Quat quaternionFromAxes(const Vec3& xAxis, const Vec3& yAxis, const Vec3& zAxis) {
    const float m00 = xAxis.x;
    const float m10 = xAxis.y;
    const float m20 = xAxis.z;
    const float m01 = yAxis.x;
    const float m11 = yAxis.y;
    const float m21 = yAxis.z;
    const float m02 = zAxis.x;
    const float m12 = zAxis.y;
    const float m22 = zAxis.z;

    Quat result{};
    const float trace = m00 + m11 + m22;
    if (trace > 0.0F) {
        const float scale = std::sqrt(trace + 1.0F) * 2.0F;
        result.w = 0.25F * scale;
        result.x = (m21 - m12) / scale;
        result.y = (m02 - m20) / scale;
        result.z = (m10 - m01) / scale;
    } else if (m00 > m11 && m00 > m22) {
        const float scale = std::sqrt(1.0F + m00 - m11 - m22) * 2.0F;
        result.w = (m21 - m12) / scale;
        result.x = 0.25F * scale;
        result.y = (m01 + m10) / scale;
        result.z = (m02 + m20) / scale;
    } else if (m11 > m22) {
        const float scale = std::sqrt(1.0F + m11 - m00 - m22) * 2.0F;
        result.w = (m02 - m20) / scale;
        result.x = (m01 + m10) / scale;
        result.y = 0.25F * scale;
        result.z = (m12 + m21) / scale;
    } else {
        const float scale = std::sqrt(1.0F + m22 - m00 - m11) * 2.0F;
        result.w = (m10 - m01) / scale;
        result.x = (m02 + m20) / scale;
        result.y = (m12 + m21) / scale;
        result.z = 0.25F * scale;
    }

    const float lengthSquared =
        result.x * result.x + result.y * result.y + result.z * result.z + result.w * result.w;
    if (lengthSquared > 1.0e-12F) {
        const float inverseLength = 1.0F / std::sqrt(lengthSquared);
        result.x *= inverseLength;
        result.y *= inverseLength;
        result.z *= inverseLength;
        result.w *= inverseLength;
    } else {
        result = Quat::identity();
    }
    return result;
}

LocalTransform decomposeTransform(const Mat4& matrix) {
    LocalTransform result;
    result.position = Vec3{matrix.values[12], matrix.values[13], matrix.values[14]};

    Vec3 xAxis{matrix.values[0], matrix.values[1], matrix.values[2]};
    Vec3 yAxis{matrix.values[4], matrix.values[5], matrix.values[6]};
    Vec3 zAxis{matrix.values[8], matrix.values[9], matrix.values[10]};

    const auto length = [](const Vec3& value) {
        return std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
    };
    const auto normalize = [length](Vec3& value) {
        const float valueLength = length(value);
        if (valueLength > 1.0e-8F) {
            const float inverse = 1.0F / valueLength;
            value.x *= inverse;
            value.y *= inverse;
            value.z *= inverse;
        } else {
            value = Vec3{1.0F, 0.0F, 0.0F};
        }
    };

    result.scale = Vec3{length(xAxis), length(yAxis), length(zAxis)};
    if (result.scale.x <= 1.0e-8F) {
        result.scale.x = 1.0F;
        xAxis = Vec3{1.0F, 0.0F, 0.0F};
    } else {
        normalize(xAxis);
    }
    if (result.scale.y <= 1.0e-8F) {
        result.scale.y = 1.0F;
        yAxis = Vec3{0.0F, 1.0F, 0.0F};
    } else {
        normalize(yAxis);
    }
    if (result.scale.z <= 1.0e-8F) {
        result.scale.z = 1.0F;
        zAxis = Vec3{0.0F, 0.0F, 1.0F};
    } else {
        normalize(zAxis);
    }

    result.rotation = quaternionFromAxes(xAxis, yAxis, zAxis);
    return result;
}

bool hasChunkData(const FractureChunkDesc& chunk) {
    return chunk.meshAsset.valid() || (!chunk.positions.empty() && !chunk.indices.empty());
}

Vec3 vecAdd(const Vec3& left, const Vec3& right) {
    return Vec3{left.x + right.x, left.y + right.y, left.z + right.z};
}

Vec3 vecSubtract(const Vec3& left, const Vec3& right) {
    return Vec3{left.x - right.x, left.y - right.y, left.z - right.z};
}

Vec3 vecScale(const Vec3& value, const float scalar) {
    return Vec3{value.x * scalar, value.y * scalar, value.z * scalar};
}

float vecDot(const Vec3& left, const Vec3& right) {
    return left.x * right.x + left.y * right.y + left.z * right.z;
}

float vecLength(const Vec3& value) { return std::sqrt(vecDot(value, value)); }

bool vecFinite(const Vec3& value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

Vec3 vecNormalizeOr(const Vec3& value, const Vec3& fallback) {
    const float valueLength = vecLength(value);
    if (valueLength <= 1.0e-8F) {
        return fallback;
    }
    return vecScale(value, 1.0F / valueLength);
}

Vec3 vecCross(const Vec3& left, const Vec3& right) {
    return Vec3{left.y * right.z - left.z * right.y, left.z * right.x - left.x * right.z,
                left.x * right.y - left.y * right.x};
}

bool validConvexHull(const std::vector<Vec3>& hull) {
    if (hull.size() < 4 || hull.size() > kMaxCompoundPartVertices) {
        return false;
    }
    for (const Vec3& point : hull) {
        if (!vecFinite(point)) {
            return false;
        }
    }

    Vec3 min = hull.front();
    Vec3 max = hull.front();
    for (const Vec3& point : hull) {
        min.x = std::min(min.x, point.x);
        min.y = std::min(min.y, point.y);
        min.z = std::min(min.z, point.z);
        max.x = std::max(max.x, point.x);
        max.y = std::max(max.y, point.y);
        max.z = std::max(max.z, point.z);
    }
    const float extent = std::max({max.x - min.x, max.y - min.y, max.z - min.z});
    const float epsilon = std::max(1.0e-4F, extent * 1.0e-4F);

    const Vec3 origin = hull.front();
    Vec3 first = origin;
    float firstDistance = 0.0F;
    for (const Vec3& point : hull) {
        const float distance = vecLength(vecSubtract(point, origin));
        if (distance > firstDistance) {
            firstDistance = distance;
            first = point;
        }
    }
    if (firstDistance <= epsilon) {
        return false;
    }

    const Vec3 axis = vecNormalizeOr(vecSubtract(first, origin), Vec3{1.0F, 0.0F, 0.0F});
    Vec3 second = first;
    float secondDistance = 0.0F;
    for (const Vec3& point : hull) {
        const Vec3 offset = vecSubtract(point, origin);
        const Vec3 rejection = vecSubtract(offset, vecScale(axis, vecDot(offset, axis)));
        const float distance = vecLength(rejection);
        if (distance > secondDistance) {
            secondDistance = distance;
            second = point;
        }
    }
    if (secondDistance <= epsilon) {
        return false;
    }

    const Vec3 secondAxis = vecNormalizeOr(vecSubtract(second, origin), Vec3{0.0F, 1.0F, 0.0F});
    const Vec3 normal = vecNormalizeOr(vecCross(axis, secondAxis), Vec3{0.0F, 0.0F, 1.0F});
    float planeDistance = 0.0F;
    for (const Vec3& point : hull) {
        const float candidate = std::abs(vecDot(vecSubtract(point, origin), normal));
        planeDistance = candidate > planeDistance ? candidate : planeDistance;
    }
    return planeDistance > epsilon;
}

Bounds chunkBounds(const DebrisChunk& chunk) {
    Bounds bounds;
    const auto include = [&bounds](const std::vector<Vec3>& points) {
        for (const Vec3& point : points) {
            if (!vecFinite(point)) {
                continue;
            }
            bounds.min.x = std::min(bounds.min.x, point.x);
            bounds.min.y = std::min(bounds.min.y, point.y);
            bounds.min.z = std::min(bounds.min.z, point.z);
            bounds.max.x = std::max(bounds.max.x, point.x);
            bounds.max.y = std::max(bounds.max.y, point.y);
            bounds.max.z = std::max(bounds.max.z, point.z);
        }
    };
    include(chunk.positions);
    include(chunk.convexHull);
    if (!bounds.valid()) {
        bounds.min = Vec3{-0.25F, -0.25F, -0.25F};
        bounds.max = Vec3{0.25F, 0.25F, 0.25F};
    }
    return bounds;
}

Vec3 impulseDirection(const Vec3& normal, const Vec3& impactPoint, const Vec3& chunkCenter) {
    const Vec3 radial =
        vecNormalizeOr(vecSubtract(chunkCenter, impactPoint), Vec3{0.0F, 0.0F, 0.0F});
    const Vec3 combined =
        vecAdd(vecNormalizeOr(normal, Vec3{0.0F, 0.0F, 0.0F}), vecScale(radial, 0.5F));
    return vecNormalizeOr(combined, Vec3{0.0F, 1.0F, 0.0F});
}

Bounds meshBounds(const MeshCollision* mesh) {
    Bounds bounds;
    if (mesh == nullptr) {
        return bounds;
    }
    for (const Vec3& vertex : mesh->vertices) {
        if (!vecFinite(vertex)) {
            continue;
        }
        bounds.min.x = std::min(bounds.min.x, vertex.x);
        bounds.min.y = std::min(bounds.min.y, vertex.y);
        bounds.min.z = std::min(bounds.min.z, vertex.z);
        bounds.max.x = std::max(bounds.max.x, vertex.x);
        bounds.max.y = std::max(bounds.max.y, vertex.y);
        bounds.max.z = std::max(bounds.max.z, vertex.z);
    }
    return bounds;
}

bool parentWithinSkeleton(World& world, const entt::entity part, const entt::entity owner,
                          const std::unordered_set<std::uint64_t>& bones) {
    const entt::registry& registry = world.registry();
    const Parent* parent = registry.try_get<Parent>(part);
    if (parent == nullptr || parent->value == entt::null || !registry.valid(parent->value)) {
        return false;
    }
    entt::entity cursor = parent->value;
    for (std::size_t depth = 0; depth < kMaxHierarchyDepth; ++depth) {
        if (cursor == owner) {
            return true;
        }
        const PersistentId cursorId = world.persistentId(cursor);
        if (cursorId.valid() && bones.contains(cursorId.value)) {
            return true;
        }
        const Parent* up = registry.try_get<Parent>(cursor);
        if (up == nullptr || up->value == entt::null || up->value == cursor ||
            !registry.valid(up->value)) {
            return false;
        }
        cursor = up->value;
    }
    return false;
}

bool hasCollider(const entt::registry& registry, const entt::entity entity) {
    return registry.try_get<Collider>(entity) != nullptr ||
           registry.try_get<CompoundCollider>(entity) != nullptr ||
           registry.try_get<MeshCollision>(entity) != nullptr ||
           registry.try_get<HeightFieldCollider>(entity) != nullptr;
}

DebrisChunk makeDebrisChunk(FractureChunkDesc& chunk) {
    DebrisChunk result;
    result.positions = std::move(chunk.positions);
    result.normals = std::move(chunk.normals);
    result.uvs = std::move(chunk.uvs);
    result.indices = std::move(chunk.indices);
    result.convexHull = std::move(chunk.convexHull);
    result.mass = chunk.mass;
    result.material = chunk.material;
    return result;
}

} // namespace

DestructionSystem::DestructionSystem(FractureProvider* provider, DestructionSystemConfig config)
    : provider_(provider), config_(config) {
    config_.hardChunkBudget = std::min(config_.hardChunkBudget, 128U);
    config_.globalChunkBudget = std::min(config_.globalChunkBudget, config_.hardChunkBudget);
    config_.maxChunksPerObject = std::min(config_.maxChunksPerObject, config_.hardChunkBudget);
    config_.maxChunksPerFrame = std::max(1U, config_.maxChunksPerFrame);
}

void DestructionSystem::setProvider(FractureProvider* provider) noexcept { provider_ = provider; }

FractureProvider* DestructionSystem::provider() const noexcept { return provider_; }

const DestructionSystemConfig& DestructionSystem::config() const noexcept { return config_; }

void DestructionSystem::applyDamage(const DamageEvent& event) { pendingDamage_.push_back(event); }

bool DestructionSystem::update(World& world, const float dt, std::string* error) {
    stats_ = {};
    stats_.pendingDamage = pendingDamage_.size();
    ++frame_;

    entt::registry& registry = world.registry();
    CommandBuffer& commands = world.commands();

    const std::uint32_t budget = std::min(config_.globalChunkBudget, config_.hardChunkBudget);
    const float safeDt = std::max(0.0F, dt);

    std::size_t activeDebris = 0;
    std::vector<std::pair<std::uint64_t, entt::entity>> lifetimeOrder;
    const auto debrisView = registry.view<DebrisTag>();
    lifetimeOrder.reserve(debrisView.size());
    for (const entt::entity entity : debrisView) {
        DebrisTag& tag = debrisView.get<DebrisTag>(entity);
        if (tag.lifetime > 0.0F) {
            tag.age += safeDt;
            if (tag.age >= tag.lifetime) {
                commands.destroy(entity);
                continue;
            }
        }
        ++activeDebris;
        lifetimeOrder.emplace_back(tag.spawnedFrame, entity);
    }

    if (activeDebris > budget) {
        std::sort(lifetimeOrder.begin(), lifetimeOrder.end(),
                  [](const auto& left, const auto& right) {
                      if (left.first != right.first) {
                          return left.first < right.first;
                      }
                      return static_cast<std::uint32_t>(left.second) <
                             static_cast<std::uint32_t>(right.second);
                  });
        const std::size_t excess = activeDebris - budget;
        for (std::size_t index = 0; index < excess && index < lifetimeOrder.size(); ++index) {
            commands.destroy(lifetimeOrder[index].second);
            --activeDebris;
        }
    }

    std::unordered_map<entt::entity, DestructibleState> working;
    const auto destructibles = registry.view<Destructible>();
    working.reserve(destructibles.size());
    for (const entt::entity entity : destructibles) {
        const Destructible& destructible = destructibles.get<Destructible>(entity);
        if (const DestructibleState* state = registry.try_get<DestructibleState>(entity)) {
            working.emplace(entity, *state);
        } else {
            DestructibleState initial;
            initial.health = destructible.health;
            working.emplace(entity, initial);
            commands.addComponent<DestructibleState>(entity, initial);
        }
    }

    std::unordered_set<entt::entity> dirty;
    std::vector<DamageEvent> events = std::move(pendingDamage_);
    pendingDamage_.clear();

    for (const DamageEvent& event : events) {
        const entt::entity entity = world.lookup(event.target);
        if (entity == entt::null || !registry.valid(entity)) {
            continue;
        }
        Destructible* destructible = registry.try_get<Destructible>(entity);
        auto stateIt = working.find(entity);
        if (destructible == nullptr || stateIt == working.end()) {
            continue;
        }
        DestructibleState& state = stateIt->second;
        if (!destructible->enabled || state.destroyed || event.amount <= 0.0F) {
            continue;
        }
        if (event.impulse > 0.0F && event.impulse < destructible->impactThreshold) {
            continue;
        }

        state.health = std::max(0.0F, state.health - event.amount);
        ++state.revision;
        dirty.insert(entity);
        if (state.health > 0.0F) {
            continue;
        }

        if (destructible->kind == DestructionKind::Character) {
            if (!destroyCharacter(world, world.persistentId(entity), *destructible, event, error)) {
                ++stats_.failedCharacters;
                dirty.insert(entity);
                continue;
            }
            state.destroyed = true;
            state.chunkCount = 0;
            ++state.revision;
            ++stats_.destroyedObjects;
            dirty.insert(entity);
            continue;
        }

        Mat4 ownerWorld = Mat4::identity();
        worldMatrix(registry, entity, ownerWorld);

        std::vector<FractureChunkDesc> chunks;
        std::string providerError;
        bool fractured = false;
        if (provider_ != nullptr) {
            FractureRequest request;
            request.mesh = destructible->fracture;
            request.world = ownerWorld;
            request.impactPoint = event.point;
            request.impactNormal = event.normal;
            request.energy = std::max(0.0F, event.impulse);
            request.seed = seed_++;
            fractured = provider_->fracture(request, chunks, &providerError);
        } else {
            providerError = "fracture provider is unavailable";
        }

        if (!fractured) {
            ++stats_.failedFractures;
            stats_.lastError = providerError.empty() ? "fracture provider failed" : providerError;
            if (error != nullptr && error->empty()) {
                *error = stats_.lastError;
            }
            chunks.clear();
        }

        const std::size_t chunkLimit =
            std::min<std::size_t>(destructible->maxChunks, config_.maxChunksPerObject);
        const std::size_t validChunks =
            static_cast<std::size_t>(std::count_if(chunks.begin(), chunks.end(), hasChunkData));
        const std::size_t selectedChunks = std::min(validChunks, chunkLimit);
        if (validChunks > selectedChunks) {
            stats_.skippedChunks += validChunks - selectedChunks;
        }
        std::erase_if(chunks, [](const FractureChunkDesc& chunk) { return !hasChunkData(chunk); });
        if (chunks.size() > selectedChunks) {
            chunks.resize(selectedChunks);
        }

        state.destroyed = true;
        state.chunkCount = static_cast<std::uint32_t>(chunks.size());
        ++state.revision;
        ++stats_.destroyedObjects;

        commands.removeComponent<MeshRenderer>(entity);
        commands.removeComponent<MeshCollision>(entity);
        commands.removeComponent<Collider>(entity);
        commands.removeComponent<CompoundCollider>(entity);
        commands.removeComponent<RigidBody>(entity);

        if (!chunks.empty()) {
            PendingFracture pending;
            pending.owner = world.persistentId(entity);
            pending.ownerWorld = ownerWorld;
            pending.impactPoint = event.point;
            pending.impactNormal = event.normal;
            pending.impulse = std::max(0.0F, event.impulse);
            pending.chunks = std::move(chunks);
            pending.lifetime = std::max(0.0F, destructible->debrisLifetime);
            pendingFractures_.push_back(std::move(pending));
        }
        dirty.insert(entity);
    }

    for (const entt::entity entity : dirty) {
        const auto state = working.find(entity);
        if (state != working.end()) {
            commands.addComponent<DestructibleState>(entity, state->second);
        }
    }

    std::size_t spawnedThisUpdate = 0;
    spawnedThisUpdate = pumpPending(world, activeDebris, spawnedThisUpdate);
    stats_.spawnedDebris = spawnedThisUpdate;
    stats_.activeDebris = activeDebris + spawnedThisUpdate;
    stats_.pendingChunks = 0;
    for (const PendingFracture& pending : pendingFractures_) {
        stats_.pendingChunks += pending.chunks.size() - pending.next;
    }
    return true;
}

bool DestructionSystem::destroyCharacter(World& world, const PersistentId ownerId,
                                         const Destructible& destructible,
                                         const DamageEvent& event, std::string* error) {
    entt::registry& registry = world.registry();
    const entt::entity owner = ownerId.valid() ? world.lookup(ownerId) : entt::null;
    if (owner == entt::null || !registry.valid(owner)) {
        const std::string message = "character destructible entity is missing";
        stats_.lastError = message;
        if (error != nullptr && error->empty()) {
            *error = message;
        }
        return false;
    }

    const Ragdoll* source = registry.try_get<Ragdoll>(owner);
    if (source == nullptr || source->bones.empty()) {
        const std::string message = "character has no Ragdoll bones";
        stats_.lastError = message;
        if (error != nullptr && error->empty()) {
            *error = message;
        }
        return false;
    }

    std::unordered_set<std::uint64_t> bones;
    bones.reserve(source->bones.size());
    for (const RagdollBone& bone : source->bones) {
        if (!bone.entity.valid() || world.lookup(bone.entity) == entt::null) {
            const std::string message = "character Ragdoll references a missing bone";
            stats_.lastError = message;
            if (error != nullptr && error->empty()) {
                *error = message;
            }
            return false;
        }
        if (bone.parent.valid() && world.lookup(bone.parent) == entt::null) {
            const std::string message = "character Ragdoll references a missing parent bone";
            stats_.lastError = message;
            if (error != nullptr && error->empty()) {
                *error = message;
            }
            return false;
        }
        bones.insert(bone.entity.value);
    }

    Ragdoll activated = *source;
    activated.active = true;
    world.commands().addComponent<Ragdoll>(owner, std::move(activated));
    world.commands().removeComponent<AnimationPlayer>(owner);
    world.commands().removeComponent<CharacterController>(owner);
    ++stats_.activatedRagdolls;

    const std::size_t requested = destructible.detachableParts.size();
    if (requested > kMaxDetachableParts) {
        stats_.skippedParts += requested - kMaxDetachableParts;
    }
    const std::size_t count = std::min(requested, kMaxDetachableParts);
    for (std::size_t index = 0; index < count; ++index) {
        const PersistentId partId = destructible.detachableParts[index];
        if (!partId.valid()) {
            ++stats_.skippedParts;
            continue;
        }
        const entt::entity part = world.lookup(partId);
        if (part == entt::null || !registry.valid(part) || part == owner ||
            bones.contains(partId.value)) {
            ++stats_.skippedParts;
            continue;
        }
        if (registry.try_get<SkinBinding>(part) != nullptr) {
            HBN_LOG_WARN("destruction")
                << "detachable part has SkinBinding and was rejected: " << partId.value;
            ++stats_.skippedParts;
            continue;
        }
        if (!parentWithinSkeleton(world, part, owner, bones)) {
            HBN_LOG_WARN("destruction")
                << "detachable part is outside the character hierarchy: " << partId.value;
            ++stats_.skippedParts;
            continue;
        }

        Mat4 partWorld = Mat4::identity();
        if (!worldMatrix(registry, part, partWorld)) {
            ++stats_.skippedParts;
            continue;
        }
        const LocalTransform local = decomposeTransform(partWorld);
        const entt::entity parent = registry.get<Parent>(part).value;

        world.commands().withComponent(
            part, [&registry, part, parent, local](const entt::entity entity) {
                registry.emplace_or_replace<LocalTransform>(entity, local);
                registry.remove<Parent>(entity);
                if (parent == entt::null || !registry.valid(parent)) {
                    return;
                }
                if (Children* children = registry.try_get<Children>(parent)) {
                    std::erase(children->value, part);
                }
            });

        if (registry.try_get<RigidBody>(part) == nullptr) {
            RigidBody body;
            body.motionType = MotionType::Dynamic;
            body.useGravity = true;
            world.commands().addComponent<RigidBody>(part, body);
        }

        if (!hasCollider(registry, part)) {
            const Bounds bounds = meshBounds(registry.try_get<MeshCollision>(part));
            Collider box;
            box.shape = ColliderShape::Box;
            if (bounds.valid()) {
                box.size = Vec3{
                    std::max(bounds.max.x - bounds.min.x, 0.05F),
                    std::max(bounds.max.y - bounds.min.y, 0.05F),
                    std::max(bounds.max.z - bounds.min.z, 0.05F),
                };
                box.center = bounds.center();
            } else {
                box.size = Vec3{0.5F, 0.5F, 0.5F};
            }
            world.commands().addComponent<Collider>(part, box);
        }

        const Vec3 partCenter{partWorld.values[12], partWorld.values[13],
                              partWorld.values[14]};
        const float strength =
            std::max(std::isfinite(event.impulse) ? event.impulse : 0.0F, 1.0F);
        RigidBodyImpulse impulse;
        impulse.value = vecScale(impulseDirection(event.normal, event.point, partCenter), strength);
        impulse.worldPoint = partCenter;
        impulse.atWorldPoint = true;
        world.commands().addComponent<RigidBodyImpulse>(part, std::move(impulse));
        ++stats_.detachedParts;
    }

    if (error != nullptr) {
        error->clear();
    }
    return true;
}

std::size_t DestructionSystem::pumpPending(World& world, const std::size_t activeDebris,
                                           std::size_t spawnedThisUpdate) {
    const std::uint32_t budget = std::min(config_.globalChunkBudget, config_.hardChunkBudget);
    std::size_t available = activeDebris < budget ? budget - activeDebris : 0;
    const std::size_t frameLimit = config_.maxChunksPerFrame;

    for (auto pending = pendingFractures_.begin(); pending != pendingFractures_.end();) {
        while (pending->next < pending->chunks.size() && available > 0 &&
               spawnedThisUpdate < frameLimit) {
            FractureChunkDesc& chunk = pending->chunks[pending->next];
            const Mat4 chunkWorld = pending->ownerWorld * chunk.localTransform;
            const LocalTransform local = decomposeTransform(chunkWorld);
            const DebrisTag tag{pending->owner, frame_, pending->lifetime, 0.0F};
            DebrisChunk data = makeDebrisChunk(chunk);
            const asset::AssetGuid mesh = chunk.meshAsset;
            const asset::AssetGuid material = chunk.material;
            const Bounds bounds = chunkBounds(data);
            const bool useHull = validConvexHull(data.convexHull);
            const Vec3 chunkCenter{chunkWorld.values[12], chunkWorld.values[13],
                                   chunkWorld.values[14]};
            const Vec3 boxSize{
                std::max(bounds.max.x - bounds.min.x, 0.05F),
                std::max(bounds.max.y - bounds.min.y, 0.05F),
                std::max(bounds.max.z - bounds.min.z, 0.05F),
            };
            const Vec3 boxCenter = bounds.center();
            const float strength =
                std::max(std::isfinite(pending->impulse) ? pending->impulse : 0.0F, 1.0F);

            RigidBody body;
            body.motionType = MotionType::Dynamic;
            body.mass = std::isfinite(data.mass) ? std::max(data.mass, 0.01F) : 1.0F;
            body.useGravity = true;

            RigidBodyImpulse impulse;
            impulse.value =
                vecScale(impulseDirection(pending->impactNormal, pending->impactPoint, chunkCenter),
                         strength);
            impulse.worldPoint = chunkCenter;
            impulse.atWorldPoint = true;

            CompoundCollider compound;
            if (useHull) {
                CompoundPart part;
                part.shape = CompoundPartShape::ConvexHull;
                part.vertices = data.convexHull;
                part.size = boxSize;
                compound.parts.push_back(std::move(part));
            }
            Collider box;
            box.shape = ColliderShape::Box;
            box.size = boxSize;
            box.center = boxCenter;

            world.commands().create(
                PersistentId::invalid(),
                [&world, local, tag, data = std::move(data), mesh, material, body, impulse,
                 compound = std::move(compound), box, useHull](const entt::entity entity) mutable {
                    entt::registry& registry = world.registry();
                    registry.emplace<LocalTransform>(entity, local);
                    registry.emplace<DebrisTag>(entity, tag);
                    registry.emplace<DebrisChunk>(entity, std::move(data));
                    registry.emplace<RigidBody>(entity, body);
                    if (useHull) {
                        registry.emplace<CompoundCollider>(entity, std::move(compound));
                    } else {
                        registry.emplace<Collider>(entity, box);
                    }
                    registry.emplace<RigidBodyImpulse>(entity, impulse);
                    if (mesh.valid()) {
                        MeshRenderer renderer;
                        renderer.mesh = mesh;
                        if (material.valid()) {
                            renderer.materials.push_back(material);
                        }
                        registry.emplace<MeshRenderer>(entity, std::move(renderer));
                    }
                });

            ++pending->next;
            ++spawnedThisUpdate;
            --available;
        }
        if (pending->next >= pending->chunks.size()) {
            pending = pendingFractures_.erase(pending);
        } else {
            ++pending;
        }
    }
    return spawnedThisUpdate;
}

const DestructionSystemStats& DestructionSystem::stats() const noexcept { return stats_; }

std::uint64_t DestructionSystem::frame() const noexcept { return frame_; }

void DestructionSystem::reset() noexcept {
    pendingDamage_.clear();
    pendingFractures_.clear();
    stats_ = {};
    frame_ = 0;
    seed_ = 0;
}

std::uint64_t registerDestructionSystem(World& world, DestructionSystem& system,
                                        const int priority) {
    SystemAccess access;
    access.readWrite<Destructible>();
    access.read<Parent>();
    access.readWrite<Children>();
    access.readWrite<DestructibleState>();
    access.readWrite<DebrisTag>();
    access.write<DebrisChunk>();
    access.readWrite<LocalTransform>();
    access.write<MeshRenderer>();
    access.write<Collider>();
    access.write<CompoundCollider>();
    access.readWrite<MeshCollision>();
    access.read<HeightFieldCollider>();
    access.read<Ragdoll>();
    access.write<Ragdoll>();
    access.write<RigidBody>();
    access.write<RigidBodyImpulse>();
    access.write<AnimationPlayer>();
    access.write<CharacterController>();
    access.read<SkinBinding>();
    return world.scheduler().add(
        FramePhase::Update, "hbn.destruction", std::move(access), priority,
        [&system](World& current, const float dt) { system.update(current, dt); });
}

} // namespace hbn::destruction
