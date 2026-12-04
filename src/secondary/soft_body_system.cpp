#include <hbn/secondary/soft_body_system.hpp>

#include <hbn/core/log.hpp>
#include <hbn/physics/physics.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace hbn::secondary {
namespace {

constexpr int kMaxHierarchyDepth = 64;
constexpr float kDirectionEpsilon = 1.0e-8F;

struct Pose {
    Vec3 position{};
    Quat rotation{};
    Vec3 scale{1.0F, 1.0F, 1.0F};
};

bool finite(const Vec3 value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool finite(const Quat value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z) &&
           std::isfinite(value.w);
}

Vec3 add(const Vec3 lhs, const Vec3 rhs) noexcept {
    return Vec3{lhs.x + rhs.x, lhs.y + rhs.y, lhs.z + rhs.z};
}

Vec3 multiplyComponents(const Vec3 lhs, const Vec3 rhs) noexcept {
    return Vec3{lhs.x * rhs.x, lhs.y * rhs.y, lhs.z * rhs.z};
}

Vec3 rotate(const Quat rotation, const Vec3 value) noexcept {
    const Vec3 q{rotation.x, rotation.y, rotation.z};
    const Vec3 t{
        2.0F * (q.y * value.z - q.z * value.y),
        2.0F * (q.z * value.x - q.x * value.z),
        2.0F * (q.x * value.y - q.y * value.x),
    };
    return Vec3{
        value.x + rotation.w * t.x + (q.y * t.z - q.z * t.y),
        value.y + rotation.w * t.y + (q.z * t.x - q.x * t.z),
        value.z + rotation.w * t.z + (q.x * t.y - q.y * t.x),
    };
}

Quat normalizeQuat(const Quat value) noexcept {
    const float squared =
        value.x * value.x + value.y * value.y + value.z * value.z + value.w * value.w;
    if (squared <= kDirectionEpsilon) {
        return Quat::identity();
    }
    const float inverse = 1.0F / std::sqrt(squared);
    return Quat{value.x * inverse, value.y * inverse, value.z * inverse, value.w * inverse};
}

Quat multiplyQuat(const Quat lhs, const Quat rhs) noexcept {
    return Quat{
        lhs.w * rhs.x + lhs.x * rhs.w + lhs.y * rhs.z - lhs.z * rhs.y,
        lhs.w * rhs.y - lhs.x * rhs.z + lhs.y * rhs.w + lhs.z * rhs.x,
        lhs.w * rhs.z + lhs.x * rhs.y - lhs.y * rhs.x + lhs.z * rhs.w,
        lhs.w * rhs.w - lhs.x * rhs.x - lhs.y * rhs.y - lhs.z * rhs.z,
    };
}

Pose compose(const Pose& parent, const Pose& local) noexcept {
    const Vec3 scaled = multiplyComponents(local.position, parent.scale);
    return Pose{
        add(parent.position, rotate(parent.rotation, scaled)),
        normalizeQuat(multiplyQuat(parent.rotation, local.rotation)),
        multiplyComponents(parent.scale, local.scale),
    };
}

bool worldPose(const entt::registry& registry, const entt::entity entity, Pose& pose,
               const int depth = 0) noexcept {
    if (depth >= kMaxHierarchyDepth || !registry.valid(entity)) {
        return false;
    }
    const LocalTransform* local = registry.try_get<LocalTransform>(entity);
    if (local == nullptr || !finite(local->position) || !finite(local->rotation) ||
        !finite(local->scale)) {
        return false;
    }
    const Pose localPose{local->position, normalizeQuat(local->rotation), local->scale};
    const Parent* parent = registry.try_get<Parent>(entity);
    if (parent == nullptr || parent->value == entt::null || parent->value == entity ||
        !registry.valid(parent->value)) {
        pose = localPose;
        return finite(pose.position) && finite(pose.rotation);
    }
    Pose parentPose{};
    if (!worldPose(registry, parent->value, parentPose, depth + 1)) {
        return false;
    }
    pose = compose(parentPose, localPose);
    return finite(pose.position) && finite(pose.rotation);
}

Mat4 poseMatrix(const Pose& pose) noexcept {
    const Quat rotation = normalizeQuat(pose.rotation);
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
    matrix.values[0] = (1.0F - 2.0F * (yy + zz)) * pose.scale.x;
    matrix.values[1] = (2.0F * (xy + zw)) * pose.scale.x;
    matrix.values[2] = (2.0F * (xz - yw)) * pose.scale.x;
    matrix.values[4] = (2.0F * (xy - zw)) * pose.scale.y;
    matrix.values[5] = (1.0F - 2.0F * (xx + zz)) * pose.scale.y;
    matrix.values[6] = (2.0F * (yz + xw)) * pose.scale.y;
    matrix.values[8] = (2.0F * (xz + yw)) * pose.scale.z;
    matrix.values[9] = (2.0F * (yz - xw)) * pose.scale.z;
    matrix.values[10] = (1.0F - 2.0F * (xx + yy)) * pose.scale.z;
    matrix.values[12] = pose.position.x;
    matrix.values[13] = pose.position.y;
    matrix.values[14] = pose.position.z;
    return matrix;
}

bool worldMatrix(const entt::registry& registry, const entt::entity entity, Mat4& matrix,
                 const int depth = 0) noexcept {
    if (depth >= kMaxHierarchyDepth || !registry.valid(entity)) {
        return false;
    }
    Pose pose{};
    if (!worldPose(registry, entity, pose)) {
        return false;
    }
    matrix = poseMatrix(pose);
    return true;
}

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

void clearState(SoftBodyState* state) noexcept {
    if (state == nullptr) {
        return;
    }
    state->positions.clear();
    state->previousPositions.clear();
    state->normals.clear();
    state->indices.clear();
    state->bounds = {};
    state->valid = false;
}

} // namespace

struct SoftBodySystem::Impl {
    struct Instance {
        asset::AssetGuid cloth{};
        PersistentId id{};
        SoftBodySource source;
        std::vector<Mat4> jointMatrices;
        std::uint64_t lastSeen = 0;
        bool sourceLoaded = false;
        bool sourceFailed = false;
        bool created = false;
        bool warned = false;
        bool skinWarned = false;
        bool selfCollisionWarned = false;
        bool hardSkin = true;
        bool skinActive = false;
    };

    std::vector<physics::SoftBodySkinBinding> buildSkinBindings(World& world, entt::entity owner,
                                                                Instance& cache,
                                                                std::size_t vertexCount,
                                                                std::string* error);
    void refreshJointMatrices(World& world, entt::entity owner, Instance& cache);

    physics::PhysicsWorld* physics = nullptr;
    SoftBodySourceProvider provider;
    World* worldPtr = nullptr;
    std::uint64_t frame = 0;
    std::unordered_map<entt::entity, Instance> instances;
    SoftBodyStats stats;
    std::string lastError;
};

SoftBodySystem::SoftBodySystem() : impl_(std::make_unique<Impl>()) {}

SoftBodySystem::~SoftBodySystem() = default;

void SoftBodySystem::setPhysics(physics::PhysicsWorld* physics) noexcept {
    if (impl_->physics != physics) {
        // Destroy bodies from the old world before dropping the pointer.
        for (auto& [entity, instance] : impl_->instances) {
            if (impl_->worldPtr != nullptr && impl_->worldPtr->registry().valid(entity)) {
                clearState(impl_->worldPtr->registry().try_get<SoftBodyState>(entity));
            }
            if (impl_->physics != nullptr && instance.created) {
                impl_->physics->destroySoftBody(instance.id);
            }
        }
        impl_->instances.clear();
        impl_->stats = {};
        impl_->lastError.clear();
    }
    impl_->physics = physics;
}

void SoftBodySystem::setSourceProvider(SoftBodySourceProvider provider) {
    for (auto& [entity, instance] : impl_->instances) {
        if (impl_->worldPtr != nullptr && impl_->worldPtr->registry().valid(entity)) {
            clearState(impl_->worldPtr->registry().try_get<SoftBodyState>(entity));
        }
        if (impl_->physics != nullptr && instance.created) {
            impl_->physics->destroySoftBody(instance.id);
        }
    }
    impl_->provider = std::move(provider);
    impl_->instances.clear();
    impl_->stats = {};
    impl_->lastError.clear();
}

bool SoftBodySystem::update(World& world, const float dt, std::string* error) {
    using Clock = std::chrono::steady_clock;
    const Clock::time_point start = Clock::now();
    if (error != nullptr) {
        error->clear();
    }
    (void)dt;
    if (impl_->physics == nullptr) {
        return fail(error, "soft body physics world is not set");
    }
    impl_->worldPtr = &world;

    ++impl_->frame;
    const double previousMaxUpdateMs = impl_->stats.maxUpdateMs;
    impl_->stats = {};
    impl_->stats.maxUpdateMs = previousMaxUpdateMs;
    impl_->lastError.clear();
    std::string firstError;

    entt::registry& registry = world.registry();
    const auto view = registry.view<SoftBody>();
    if (view.size() > impl_->instances.size()) {
        impl_->instances.reserve(view.size());
    }

    for (const entt::entity owner : view) {
        Impl::Instance& cache = impl_->instances[owner];
        cache.lastSeen = impl_->frame;
        ++impl_->stats.instances;
        const SoftBody& body = view.get<SoftBody>(owner);
        SoftBodyState* state = registry.try_get<SoftBodyState>(owner);
        if (state == nullptr) {
            state = &registry.emplace<SoftBodyState>(owner);
        }
        const PersistentId ownerId = world.persistentId(owner);

        if (!body.enabled) {
            if (cache.created) {
                impl_->physics->destroySoftBody(cache.id);
                cache.created = false;
            }
            clearState(state);
            ++impl_->stats.skipped;
            continue;
        }
        if (!ownerId.valid() || !body.cloth.valid()) {
            if (cache.created) {
                impl_->physics->destroySoftBody(cache.id);
                cache.created = false;
            }
            clearState(state);
            ++impl_->stats.invalid;
            if (firstError.empty()) {
                firstError = "soft body owner or cloth asset is invalid";
            }
            continue;
        }
        if (cache.cloth != body.cloth) {
            if (cache.created) {
                impl_->physics->destroySoftBody(cache.id);
                cache.created = false;
            }
            cache = Impl::Instance{};
            cache.cloth = body.cloth;
            cache.id = ownerId;
            cache.lastSeen = impl_->frame;
        }
        cache.id = ownerId;

        if (!cache.sourceLoaded && !cache.sourceFailed) {
            std::string sourceError;
            if (impl_->provider == nullptr ||
                !impl_->provider(cache.cloth, cache.source, &sourceError)) {
                // Asset-backed providers may not be ready on the first fixed step;
                // retry instead of permanently disabling the body.
                clearState(state);
                ++impl_->stats.invalid;
                if (firstError.empty()) {
                    firstError =
                        sourceError.empty() ? "soft body source is unavailable" : sourceError;
                }
                if (!cache.warned) {
                    HBN_LOG_WARN("secondary") << firstError;
                    cache.warned = true;
                }
                continue;
            }
            cache.sourceLoaded = true;
        }
        if (!cache.sourceLoaded) {
            clearState(state);
            ++impl_->stats.invalid;
            continue;
        }

        Pose ownerPose{};
        if (!worldPose(registry, owner, ownerPose)) {
            if (cache.created) {
                impl_->physics->destroySoftBody(cache.id);
                cache.created = false;
            }
            clearState(state);
            ++impl_->stats.invalid;
            if (firstError.empty()) {
                firstError = "soft body owner has no valid transform";
            }
            continue;
        }

        if (!cache.created) {
            physics::SoftBodyConfig config;
            config.vertices = cache.source.vertices;
            for (Vec3& vertex : config.vertices) {
                vertex = multiplyComponents(vertex, ownerPose.scale);
            }
            config.indices = cache.source.indices;
            config.pinnedVertices = cache.source.cloth.pinnedVertices;
            config.position = ownerPose.position;
            config.rotation = ownerPose.rotation;
            config.pressure = body.pressure;
            config.friction = body.friction;
            config.restitution = body.restitution;
            config.vertexRadius = body.vertexRadius;
            config.iterations = body.iterations;
            config.gravityFactor = body.gravityFactor;
            config.doubleSided = body.doubleSided;
            config.layer = body.layer;
            config.mask = body.mask;
            config.settingsKey.assetHash = cache.source.cloth.contentHash;
            config.settingsKey.topologyHash = cache.source.cloth.topologyHash;
            if (std::abs(ownerPose.scale.x - 1.0F) > 1.0e-6F ||
                std::abs(ownerPose.scale.y - 1.0F) > 1.0e-6F ||
                std::abs(ownerPose.scale.z - 1.0F) > 1.0e-6F) {
                config.settingsKey = {};
            }
            std::string skinError;
            config.skinned =
                impl_->buildSkinBindings(world, owner, cache, config.vertices.size(), &skinError);
            if (!skinError.empty()) {
                cache.sourceFailed = true;
                clearState(state);
                ++impl_->stats.invalid;
                if (firstError.empty()) {
                    firstError = skinError;
                }
                if (!cache.warned) {
                    HBN_LOG_WARN("secondary") << skinError;
                    cache.warned = true;
                }
                continue;
            }
            cache.skinActive = !config.skinned.empty();
            if (body.selfCollision && !cache.selfCollisionWarned) {
                HBN_LOG_WARN("secondary")
                    << "soft body self-collision is not supported by the v1 backend";
                cache.selfCollisionWarned = true;
            }

            if (!impl_->physics->createSoftBody(cache.id, config, &firstError)) {
                cache.sourceFailed = true;
                clearState(state);
                ++impl_->stats.invalid;
                if (!cache.warned) {
                    HBN_LOG_WARN("secondary") << firstError;
                    cache.warned = true;
                }
                continue;
            }
            cache.created = true;
            cache.hardSkin = true;
        }

        if (cache.skinActive) {
            impl_->refreshJointMatrices(world, owner, cache);
            if (!cache.jointMatrices.empty() &&
                !impl_->physics->updateSoftBodySkin(cache.id, cache.jointMatrices,
                                                    cache.hardSkin) &&
                !cache.skinWarned) {
                HBN_LOG_WARN("secondary") << "soft body skin update failed";
                cache.skinWarned = true;
            }
            cache.hardSkin = false;
            ++impl_->stats.skinned;
        }

        std::vector<Vec3> positions;
        std::vector<Vec3> normals;
        if (!impl_->physics->softBodyVertices(cache.id, positions) ||
            !impl_->physics->softBodyNormals(cache.id, normals) ||
            positions.size() != normals.size()) {
            if (cache.created) {
                impl_->physics->destroySoftBody(cache.id);
                cache.created = false;
            }
            clearState(state);
            ++impl_->stats.invalid;
            if (firstError.empty()) {
                firstError = "soft body extraction failed";
            }
            continue;
        }

        if (positions.empty()) {
            clearState(state);
            ++impl_->stats.invalid;
            continue;
        }
        if (state->valid && state->positions.size() == positions.size()) {
            state->previousPositions = state->positions;
        } else {
            state->previousPositions = positions;
        }
        state->positions = std::move(positions);
        state->normals = std::move(normals);
        state->indices = cache.source.indices;
        state->bounds.min =
            Vec3{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                 std::numeric_limits<float>::max()};
        state->bounds.max =
            Vec3{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(),
                 std::numeric_limits<float>::lowest()};
        for (const Vec3& position : state->positions) {
            state->bounds.min.x = std::min(state->bounds.min.x, position.x);
            state->bounds.min.y = std::min(state->bounds.min.y, position.y);
            state->bounds.min.z = std::min(state->bounds.min.z, position.z);
            state->bounds.max.x = std::max(state->bounds.max.x, position.x);
            state->bounds.max.y = std::max(state->bounds.max.y, position.y);
            state->bounds.max.z = std::max(state->bounds.max.z, position.z);
        }
        state->valid = true;
        ++state->revision;
        ++impl_->stats.active;
    }

    for (auto it = impl_->instances.begin(); it != impl_->instances.end();) {
        if (it->second.lastSeen == impl_->frame) {
            ++it;
            continue;
        }
        if (it->second.created) {
            impl_->physics->destroySoftBody(it->second.id);
        }
        if (registry.valid(it->first)) {
            registry.remove<SoftBodyState>(it->first);
        }
        it = impl_->instances.erase(it);
    }

    impl_->lastError = firstError;
    if (!firstError.empty() && error != nullptr) {
        *error = std::move(firstError);
    }
    const Clock::time_point end = Clock::now();
    impl_->stats.lastUpdateMs = std::chrono::duration<double, std::milli>(end - start).count();
    impl_->stats.maxUpdateMs = std::max(impl_->stats.maxUpdateMs, impl_->stats.lastUpdateMs);
    return true;
}

std::vector<physics::SoftBodySkinBinding>
SoftBodySystem::Impl::buildSkinBindings(World& world, const entt::entity owner, Instance& cache,
                                        const std::size_t vertexCount, std::string* error) {
    std::vector<physics::SoftBodySkinBinding> result;
    const SkinBinding* binding = world.registry().try_get<SkinBinding>(owner);
    if (cache.source.cloth.skin.empty()) {
        return result;
    }
    if (binding == nullptr || binding->joints.empty()) {
        if (!cache.skinWarned) {
            HBN_LOG_WARN("secondary") << "cloth skin has no SkinBinding";
            cache.skinWarned = true;
        }
        return result;
    }

    std::unordered_map<std::string, std::uint32_t> boneIndices;
    boneIndices.reserve(binding->joints.size());
    cache.jointMatrices.assign(binding->joints.size(), Mat4::identity());
    for (std::size_t index = 0; index < binding->joints.size(); ++index) {
        const entt::entity joint = world.lookup(binding->joints[index]);
        if (joint == entt::null || !world.registry().valid(joint)) {
            continue;
        }
        std::string name = "joint" + std::to_string(index);
        if (const Name* component = world.registry().try_get<Name>(joint);
            component != nullptr && !component->value.empty()) {
            name = component->value;
        }
        boneIndices.emplace(name, static_cast<std::uint32_t>(index));
        Mat4 matrix = Mat4::identity();
        if (worldMatrix(world.registry(), joint, matrix)) {
            cache.jointMatrices[index] = matrix;
        }
    }

    std::unordered_map<std::uint32_t, std::size_t> groups;
    groups.reserve(cache.source.cloth.skin.size());
    for (const ClothSkinBinding& source : cache.source.cloth.skin) {
        if (source.vertex >= vertexCount) {
            if (error != nullptr) {
                *error = "cloth skin vertex is out of range";
            }
            result.clear();
            return result;
        }
        const auto bone = boneIndices.find(source.bone);
        if (bone == boneIndices.end()) {
            if (!cache.skinWarned) {
                HBN_LOG_WARN("secondary") << "cloth skin references a missing bone";
                cache.skinWarned = true;
            }
            continue;
        }
        std::size_t groupIndex = 0;
        const auto found = groups.find(source.vertex);
        if (found != groups.end()) {
            groupIndex = found->second;
        } else {
            groupIndex = result.size();
            groups.emplace(source.vertex, groupIndex);
            result.push_back(physics::SoftBodySkinBinding{});
            result.back().vertex = source.vertex;
        }
        physics::SoftBodySkinBinding& target = result[groupIndex];
        if (target.count >= target.weights.size()) {
            if (!cache.skinWarned) {
                HBN_LOG_WARN("secondary") << "cloth skin has too many influences";
                cache.skinWarned = true;
            }
            continue;
        }
        physics::SoftBodySkinWeight& weight = target.weights[target.count++];
        weight.bone = source.bone;
        weight.weight = source.weight;
        weight.joint = bone->second;
        if (binding->inverseBindMatrices.size() == binding->joints.size() &&
            bone->second < binding->inverseBindMatrices.size()) {
            weight.inverseBind = binding->inverseBindMatrices[bone->second];
        }
    }
    return result;
}

void SoftBodySystem::Impl::refreshJointMatrices(World& world, const entt::entity owner,
                                                Instance& cache) {
    const SkinBinding* binding = world.registry().try_get<SkinBinding>(owner);
    if (binding == nullptr || binding->joints.empty()) {
        cache.jointMatrices.clear();
        return;
    }
    cache.jointMatrices.assign(binding->joints.size(), Mat4::identity());
    for (std::size_t index = 0; index < binding->joints.size(); ++index) {
        const entt::entity joint = world.lookup(binding->joints[index]);
        if (joint == entt::null || !world.registry().valid(joint)) {
            continue;
        }
        Mat4 matrix = Mat4::identity();
        if (worldMatrix(world.registry(), joint, matrix)) {
            cache.jointMatrices[index] = matrix;
        }
    }
}

const SoftBodyStats& SoftBodySystem::stats() const noexcept { return impl_->stats; }

const std::string& SoftBodySystem::lastError() const noexcept { return impl_->lastError; }

void SoftBodySystem::reset() noexcept {
    for (auto& [entity, instance] : impl_->instances) {
        if (impl_->worldPtr != nullptr && impl_->worldPtr->registry().valid(entity)) {
            clearState(impl_->worldPtr->registry().try_get<SoftBodyState>(entity));
        }
        if (impl_->physics != nullptr && instance.created) {
            impl_->physics->destroySoftBody(instance.id);
        }
    }
    impl_->instances.clear();
    impl_->frame = 0;
    impl_->worldPtr = nullptr;
    impl_->stats = {};
    impl_->lastError.clear();
}

std::uint64_t registerSoftBodySystem(World& world, SoftBodySystem& system, const int priority) {
    SystemAccess access;
    access.read<SoftBody>();
    access.read<SkinBinding>();
    access.read<Name>();
    access.read<LocalTransform>();
    access.read<Parent>();
    access.readWrite<SoftBodyState>();
    return world.scheduler().add(
        FramePhase::FixedUpdate, "hbn.secondary.softbody", std::move(access), priority,
        [&system](World& current, const float dt) { system.update(current, dt); });
}

} // namespace hbn::secondary
