#include <hbn/secondary/spring_bone_system.hpp>

#include <hbn/secondary/spring_bone.hpp>

#include <hbn/core/log.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hbn::secondary {
namespace {

constexpr float kDirectionEpsilon = 1.0e-8F;
constexpr int kMaxHierarchyDepth = 64;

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

Vec3 multiply(const Vec3 value, const float scalar) noexcept {
    return Vec3{value.x * scalar, value.y * scalar, value.z * scalar};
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

Quat normalize(const Quat value) noexcept {
    const float squared =
        value.x * value.x + value.y * value.y + value.z * value.z + value.w * value.w;
    if (squared <= kDirectionEpsilon) {
        return Quat::identity();
    }
    const float inverse = 1.0F / std::sqrt(squared);
    return Quat{value.x * inverse, value.y * inverse, value.z * inverse, value.w * inverse};
}

Quat multiply(const Quat lhs, const Quat rhs) noexcept {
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
        normalize(multiply(parent.rotation, local.rotation)),
        multiplyComponents(parent.scale, local.scale),
    };
}

bool worldPose(const entt::registry& registry, const entt::entity entity, Pose& pose,
               const int depth = 0) noexcept {
    if (depth >= kMaxHierarchyDepth || !registry.valid(entity)) {
        return false;
    }
    const LocalTransform* local = registry.try_get<LocalTransform>(entity);
    if (local == nullptr || !finite(local->position) || !finite(local->scale) ||
        !finite(local->rotation)) {
        return false;
    }
    Pose localPose{local->position, normalize(local->rotation), local->scale};
    const Parent* parent = registry.try_get<Parent>(entity);
    if (parent == nullptr || parent->value == entt::null || parent->value == entity ||
        !registry.valid(parent->value)) {
        pose = localPose;
        return true;
    }
    Pose parentPose{};
    if (!worldPose(registry, parent->value, parentPose, depth + 1)) {
        return false;
    }
    pose = compose(parentPose, localPose);
    return finite(pose.position) && finite(pose.rotation) && finite(pose.scale);
}

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

std::uint32_t stridePhase(const entt::entity entity, const std::uint32_t stride) noexcept {
    if (stride <= 1) {
        return 0;
    }
    std::uint64_t value =
        static_cast<std::uint64_t>(entt::to_integral(entity)) + 0x9e3779b97f4a7c15ull;
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ull;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebull;
    value ^= value >> 31;
    return static_cast<std::uint32_t>(value % stride);
}

struct ChainCache {
    SpringBoneSolverState solver;
    std::vector<entt::entity> jointEntities;
    std::vector<entt::entity> resolvedJoints;
    std::vector<LocalTransform> locals;
    std::vector<SpringBoneColliderState> colliders;
    std::uint64_t lastSeen = 0;
    float pendingDt = 0.0F;
    bool warned = false;
    bool colliderWarned = false;
};

bool resolveChain(World& world, const SpringBone& bone, ChainCache& cache, Pose& parentPose,
                  std::string* error) {
    entt::registry& registry = world.registry();
    const std::size_t count = bone.joints.size();
    if (count == 0) {
        return fail(error, "spring bone chain is empty");
    }

    cache.resolvedJoints.clear();
    cache.resolvedJoints.reserve(count);
    cache.locals.clear();
    cache.locals.reserve(count);
    std::unordered_set<entt::entity> seen;
    seen.reserve(count);

    for (std::size_t index = 0; index < count; ++index) {
        const entt::entity joint = world.lookup(bone.joints[index]);
        if (joint == entt::null || !registry.valid(joint)) {
            return fail(error, "spring bone joint is missing");
        }
        if (!seen.insert(joint).second) {
            return fail(error, "spring bone chain contains a cycle or duplicate joint");
        }
        const LocalTransform* local = registry.try_get<LocalTransform>(joint);
        if (local == nullptr) {
            return fail(error, "spring bone joint is missing LocalTransform");
        }
        if (index > 0) {
            const Parent* parent = registry.try_get<Parent>(joint);
            if (parent == nullptr || parent->value != cache.resolvedJoints[index - 1U]) {
                return fail(error, "spring bone chain is not continuous");
            }
        }
        cache.resolvedJoints.push_back(joint);
        cache.locals.push_back(*local);
    }

    const entt::entity root = cache.resolvedJoints.front();
    const Parent* rootParent = registry.try_get<Parent>(root);
    if (rootParent == nullptr || rootParent->value == entt::null || rootParent->value == root ||
        seen.contains(rootParent->value) || !registry.valid(rootParent->value)) {
        return fail(error, "spring bone root parent is invalid");
    }
    if (!worldPose(registry, rootParent->value, parentPose)) {
        return fail(error, "spring bone root parent has no valid transform");
    }

    cache.colliders.clear();
    cache.colliders.reserve(bone.colliders.size());
    for (const SpringBoneCollider& collider : bone.colliders) {
        const entt::entity entity = world.lookup(collider.entity);
        if (entity == entt::null || !registry.valid(entity)) {
            if (!cache.colliderWarned) {
                HBN_LOG_WARN("secondary") << "spring bone collider entity is missing";
                cache.colliderWarned = true;
            }
            continue;
        }
        Pose pose{};
        if (!worldPose(registry, entity, pose)) {
            if (!cache.colliderWarned) {
                HBN_LOG_WARN("secondary") << "spring bone collider has no valid transform";
                cache.colliderWarned = true;
            }
            continue;
        }
        cache.colliders.push_back(SpringBoneColliderState{
            pose.position,
            pose.rotation,
            pose.scale,
            collider.offset,
            collider.radius,
            collider.height,
        });
    }

    return true;
}

bool sameJoints(const std::vector<entt::entity>& lhs,
                const std::vector<entt::entity>& rhs) noexcept {
    return lhs == rhs;
}

} // namespace

struct SpringBoneSystem::Impl {
    World* world = nullptr;
    std::uint64_t frame = 0;
    std::unordered_map<entt::entity, ChainCache> caches;
    SpringBoneStats stats;
    std::string lastError;
};

SpringBoneSystem::SpringBoneSystem() : impl_(std::make_unique<Impl>()) {}

SpringBoneSystem::~SpringBoneSystem() = default;

bool SpringBoneSystem::update(World& world, const float dt, std::string* error) {
    using Clock = std::chrono::steady_clock;
    const Clock::time_point start = Clock::now();
    if (error != nullptr) {
        error->clear();
    }
    if (impl_->world != &world) {
        impl_->caches.clear();
        impl_->stats = {};
        impl_->world = &world;
    }
    ++impl_->frame;
    const double previousMaxUpdateMs = impl_->stats.maxUpdateMs;
    impl_->stats = {};
    impl_->stats.maxUpdateMs = previousMaxUpdateMs;
    impl_->lastError.clear();
    std::string firstError;

    entt::registry& registry = world.registry();
    const auto view = registry.view<SpringBone>();
    if (view.size() > impl_->caches.size()) {
        impl_->caches.reserve(view.size());
    }

    const float safeDt = std::isfinite(dt) && dt > 0.0F ? dt : 0.0F;
    for (const entt::entity owner : view) {
        ChainCache& cache = impl_->caches[owner];
        cache.lastSeen = impl_->frame;
        ++impl_->stats.chains;

        const SpringBone& bone = view.get<SpringBone>(owner);
        if (!bone.enabled) {
            cache.pendingDt = 0.0F;
            resetSpringBoneSolver(cache.solver);
            continue;
        }

        Pose parentPose{};
        std::string chainError;
        if (!resolveChain(world, bone, cache, parentPose, &chainError)) {
            ++impl_->stats.invalid;
            if (firstError.empty()) {
                firstError = chainError;
            }
            if (!cache.warned) {
                HBN_LOG_WARN("secondary") << chainError;
                cache.warned = true;
            }
            cache.pendingDt = 0.0F;
            resetSpringBoneSolver(cache.solver);
            cache.jointEntities.clear();
            continue;
        }

        const bool changed = !sameJoints(cache.jointEntities, cache.resolvedJoints);
        cache.jointEntities.swap(cache.resolvedJoints);
        if (changed) {
            resetSpringBoneSolver(cache.solver);
            cache.pendingDt = 0.0F;
        }
        cache.warned = false;
        impl_->stats.joints += cache.jointEntities.size();
        impl_->stats.colliders += cache.colliders.size();

        const std::uint32_t stride = std::max<std::uint32_t>(1U, bone.updateStride);
        cache.pendingDt += safeDt;
        const std::uint32_t phase = stridePhase(owner, stride);
        if ((impl_->frame + phase) % stride != 0U) {
            ++impl_->stats.skippedStride;
            continue;
        }

        SpringBoneSolveInput input;
        input.parentPosition = parentPose.position;
        input.parentRotation = parentPose.rotation;
        input.parentScale = parentPose.scale;
        input.settings = bone.settings;
        input.colliders = cache.colliders;
        input.dt = cache.pendingDt;
        cache.pendingDt = 0.0F;

        if (!solveSpringBone(input, cache.locals, cache.solver, &chainError)) {
            ++impl_->stats.invalid;
            if (firstError.empty()) {
                firstError = chainError;
            }
            if (!cache.warned) {
                HBN_LOG_WARN("secondary") << chainError;
                cache.warned = true;
            }
            continue;
        }

        for (std::size_t index = 0; index < cache.jointEntities.size(); ++index) {
            LocalTransform* transform =
                registry.try_get<LocalTransform>(cache.jointEntities[index]);
            if (transform != nullptr) {
                *transform = cache.locals[index];
            }
        }
        ++impl_->stats.solved;
    }

    for (auto it = impl_->caches.begin(); it != impl_->caches.end();) {
        if (it->second.lastSeen != impl_->frame) {
            it = impl_->caches.erase(it);
        } else {
            ++it;
        }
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

const SpringBoneStats& SpringBoneSystem::stats() const noexcept { return impl_->stats; }

const std::string& SpringBoneSystem::lastError() const noexcept { return impl_->lastError; }

void SpringBoneSystem::reset() noexcept {
    impl_->world = nullptr;
    impl_->frame = 0;
    impl_->caches.clear();
    impl_->stats = {};
    impl_->lastError.clear();
}

std::uint64_t registerSpringBoneSystem(World& world, SpringBoneSystem& system, const int priority) {
    SystemAccess access;
    access.read<SpringBone>();
    access.read<Parent>();
    access.readWrite<LocalTransform>();
    return world.scheduler().add(
        FramePhase::Update, "hbn.secondary.springbone", std::move(access), priority,
        [&system](World& current, const float dt) { system.update(current, dt); });
}

} // namespace hbn::secondary
