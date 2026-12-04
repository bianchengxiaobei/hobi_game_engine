#include <hbn/physics/physics.hpp>

#include <hbn/scene/components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#include <Jolt/Jolt.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/Memory.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayer.h>
#include <Jolt/Physics/Collision/ObjectLayer.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayerInterfaceMask.h>
#include <Jolt/Physics/Collision/BroadPhase/ObjectVsBroadPhaseLayerFilterMask.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/ObjectLayerPairFilterMask.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/TransformedShape.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/HeightFieldShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/SoftBody/SoftBodyCreationSettings.h>
#include <Jolt/Physics/SoftBody/SoftBodyMotionProperties.h>
#include <Jolt/Physics/SoftBody/SoftBodySharedSettings.h>
#include <Jolt/Physics/Constraints/Constraint.h>
#include <Jolt/Physics/Constraints/DistanceConstraint.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Constraints/SpringSettings.h>
#include <Jolt/Physics/Vehicle/VehicleCollisionTester.h>
#include <Jolt/Physics/Vehicle/VehicleConstraint.h>
#include <Jolt/Physics/Vehicle/VehicleDifferential.h>
#include <Jolt/Physics/Vehicle/WheeledVehicleController.h>
#include <Jolt/Physics/EPhysicsUpdateError.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <functional>
#include <limits>
#include <mutex>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hbn::physics {
namespace {

constexpr float kMinExtent = 0.001F;
constexpr float kPoseEpsilon = 1.0e-5F;
constexpr std::size_t kMaxHullVertices = 256;

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

Vec3 subVec3(const Vec3 lhs, const Vec3 rhs) noexcept {
    return Vec3{lhs.x - rhs.x, lhs.y - rhs.y, lhs.z - rhs.z};
}

Vec3 crossVec3(const Vec3 lhs, const Vec3 rhs) noexcept {
    return Vec3{lhs.y * rhs.z - lhs.z * rhs.y, lhs.z * rhs.x - lhs.x * rhs.z,
                lhs.x * rhs.y - lhs.y * rhs.x};
}

float dotVec3(const Vec3 lhs, const Vec3 rhs) noexcept {
    return lhs.x * rhs.x + lhs.y * rhs.y + lhs.z * rhs.z;
}

std::mutex gJoltMutex;
std::uint32_t gJoltUsers = 0;

void acquireJolt() {
    std::lock_guard lock(gJoltMutex);
    if (gJoltUsers == 0) {
        JPH::RegisterDefaultAllocator();
        JPH::Factory::sInstance = new JPH::Factory();
        JPH::RegisterTypes();
    }
    ++gJoltUsers;
}

void releaseJolt() {
    std::lock_guard lock(gJoltMutex);
    if (gJoltUsers == 0) {
        return;
    }
    --gJoltUsers;
    if (gJoltUsers == 0) {
        JPH::UnregisterTypes();
        delete JPH::Factory::sInstance;
        JPH::Factory::sInstance = nullptr;
    }
}

struct Pose {
    Vec3 position{};
    Quat rotation{};
    Vec3 scale{1.0F, 1.0F, 1.0F};
};

Quat normalize(const Quat value) noexcept {
    const float lengthSquared =
        value.x * value.x + value.y * value.y + value.z * value.z + value.w * value.w;
    if (lengthSquared <= 1.0e-12F) {
        return Quat::identity();
    }
    const float inverse = 1.0F / std::sqrt(lengthSquared);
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

Quat conjugate(const Quat value) noexcept {
    return Quat{-value.x, -value.y, -value.z, value.w};
}

Vec3 rotate(const Quat rotation, const Vec3 value) noexcept {
    const Vec3 q{rotation.x, rotation.y, rotation.z};
    const Vec3 t{2.0F * (q.y * value.z - q.z * value.y),
                 2.0F * (q.z * value.x - q.x * value.z),
                 2.0F * (q.x * value.y - q.y * value.x)};
    return Vec3{
        value.x + rotation.w * t.x + (q.y * t.z - q.z * t.y),
        value.y + rotation.w * t.y + (q.z * t.x - q.x * t.z),
        value.z + rotation.w * t.z + (q.x * t.y - q.y * t.x),
    };
}

Vec3 inverseRotate(const Quat rotation, const Vec3 value) noexcept {
    return rotate(conjugate(rotation), value);
}

Pose compose(const Pose& parent, const Pose& local) noexcept {
    const Vec3 scaled{local.position.x * parent.scale.x, local.position.y * parent.scale.y,
                      local.position.z * parent.scale.z};
    const Vec3 offset = rotate(parent.rotation, scaled);
    return Pose{
        Vec3{parent.position.x + offset.x, parent.position.y + offset.y,
             parent.position.z + offset.z},
        normalize(multiply(parent.rotation, local.rotation)),
        Vec3{parent.scale.x * local.scale.x, parent.scale.y * local.scale.y,
             parent.scale.z * local.scale.z},
    };
}

Pose localPose(const LocalTransform& transform) noexcept {
    return Pose{transform.position, normalize(transform.rotation), transform.scale};
}

Pose worldPose(const entt::registry& registry, const entt::entity entity,
               const int depth = 0) noexcept {
    const LocalTransform* transform = registry.try_get<LocalTransform>(entity);
    if (transform == nullptr) {
        return {};
    }
    const Parent* parent = registry.try_get<Parent>(entity);
    if (depth >= 64 || parent == nullptr || parent->value == entt::null ||
        !registry.valid(parent->value) || parent->value == entity) {
        return localPose(*transform);
    }
    return compose(worldPose(registry, parent->value, depth + 1), localPose(*transform));
}

bool posesEqual(const Pose& lhs, const Pose& rhs) noexcept {
    const float dx = lhs.position.x - rhs.position.x;
    const float dy = lhs.position.y - rhs.position.y;
    const float dz = lhs.position.z - rhs.position.z;
    if (dx * dx + dy * dy + dz * dz > kPoseEpsilon * kPoseEpsilon) {
        return false;
    }
    const float dot =
        lhs.rotation.x * rhs.rotation.x + lhs.rotation.y * rhs.rotation.y +
        lhs.rotation.z * rhs.rotation.z + lhs.rotation.w * rhs.rotation.w;
    return std::abs(dot) >= 1.0F - kPoseEpsilon;
}

JPH::Vec3 toJolt(const Vec3 value) noexcept { return JPH::Vec3(value.x, value.y, value.z); }

JPH::RVec3 toJoltR(const Vec3 value) noexcept {
    return JPH::RVec3(static_cast<JPH::Real>(value.x), static_cast<JPH::Real>(value.y),
                      static_cast<JPH::Real>(value.z));
}

JPH::Quat toJolt(const Quat value) noexcept {
    return JPH::Quat(value.x, value.y, value.z, value.w);
}

JPH::Mat44 toJolt(const Mat4& value) noexcept {
    return JPH::Mat44(JPH::Vec4(value.values[0], value.values[1], value.values[2],
                                value.values[3]),
                      JPH::Vec4(value.values[4], value.values[5], value.values[6],
                                value.values[7]),
                      JPH::Vec4(value.values[8], value.values[9], value.values[10],
                                value.values[11]),
                      JPH::Vec4(value.values[12], value.values[13], value.values[14],
                                value.values[15]));
}

Vec3 fromJolt(const JPH::Vec3 value) noexcept {
    return Vec3{value.GetX(), value.GetY(), value.GetZ()};
}

#if defined(JPH_DOUBLE_PRECISION)
Vec3 fromJolt(const JPH::RVec3 value) noexcept {
    return Vec3{static_cast<float>(value.GetX()), static_cast<float>(value.GetY()),
                static_cast<float>(value.GetZ())};
}
#endif

Quat fromJolt(const JPH::Quat value) noexcept {
    return normalize(Quat{value.GetX(), value.GetY(), value.GetZ(), value.GetW()});
}

bool finite(const float value) noexcept { return std::isfinite(value); }

bool finite(const Vec3 value) noexcept {
    return finite(value.x) && finite(value.y) && finite(value.z);
}

JPH::EMotionType motionType(const RigidBody* body) noexcept {
    if (body == nullptr) {
        return JPH::EMotionType::Static;
    }
    switch (body->motionType) {
    case MotionType::Static:
        return JPH::EMotionType::Static;
    case MotionType::Kinematic:
        return JPH::EMotionType::Kinematic;
    case MotionType::Dynamic:
        return JPH::EMotionType::Dynamic;
    }
    return JPH::EMotionType::Static;
}

JPH::EAllowedDOFs allowedDofs(const std::uint32_t constraints) noexcept {
    JPH::EAllowedDOFs result = JPH::EAllowedDOFs::All;
    if ((constraints & (1U << 0)) != 0) {
        result = result & ~JPH::EAllowedDOFs::TranslationX;
    }
    if ((constraints & (1U << 1)) != 0) {
        result = result & ~JPH::EAllowedDOFs::TranslationY;
    }
    if ((constraints & (1U << 2)) != 0) {
        result = result & ~JPH::EAllowedDOFs::TranslationZ;
    }
    if ((constraints & (1U << 3)) != 0) {
        result = result & ~JPH::EAllowedDOFs::RotationX;
    }
    if ((constraints & (1U << 4)) != 0) {
        result = result & ~JPH::EAllowedDOFs::RotationY;
    }
    if ((constraints & (1U << 5)) != 0) {
        result = result & ~JPH::EAllowedDOFs::RotationZ;
    }
    return result == JPH::EAllowedDOFs::None ? JPH::EAllowedDOFs::All : result;
}

JPH::ObjectLayer toObjectLayer(const std::uint32_t layer, const std::uint32_t mask) noexcept {
    const std::uint32_t group = 1U << (layer & 7U);
    return JPH::ObjectLayerPairFilterMask::sGetObjectLayer(group, mask & 0xffU);
}

void hashCombine(std::size_t& seed, const std::size_t value) noexcept {
    seed ^= value + 0x9e3779b97f4a7c15ULL + (seed << 6U) + (seed >> 2U);
}

struct SoftBodySettingsKeyHash {
    std::size_t operator()(const SoftBodySettingsKey& key) const noexcept {
        std::size_t seed = std::hash<std::uint64_t>{}(key.assetHash);
        hashCombine(seed, static_cast<std::size_t>(key.topologyHash));
        return seed;
    }
};

void hashCombineQuat(std::size_t& seed, const Quat value) noexcept {
    hashCombine(seed, std::hash<float>{}(value.x));
    hashCombine(seed, std::hash<float>{}(value.y));
    hashCombine(seed, std::hash<float>{}(value.z));
    hashCombine(seed, std::hash<float>{}(value.w));
}

std::size_t bodyHash(const Collider* collider, const CompoundCollider* compoundCollider,
                     const HeightFieldCollider* heightField, const RigidBody* body,
                     const Vec3 scale, const MeshCollision* meshCollision) noexcept {
    std::size_t seed = 0;
    hashCombine(seed, std::hash<float>{}(scale.x));
    hashCombine(seed, std::hash<float>{}(scale.y));
    hashCombine(seed, std::hash<float>{}(scale.z));
    if (compoundCollider != nullptr) {
        hashCombine(seed, 1);
        hashCombine(seed, compoundCollider->revision);
        hashCombine(seed, compoundCollider->parts.size());
        for (const CompoundPart& part : compoundCollider->parts) {
            hashCombine(seed, static_cast<std::size_t>(part.shape));
            hashCombine(seed, std::hash<float>{}(part.center.x));
            hashCombine(seed, std::hash<float>{}(part.center.y));
            hashCombine(seed, std::hash<float>{}(part.center.z));
            hashCombineQuat(seed, part.rotation);
            hashCombine(seed, std::hash<float>{}(part.size.x));
            hashCombine(seed, std::hash<float>{}(part.size.y));
            hashCombine(seed, std::hash<float>{}(part.size.z));
            hashCombine(seed, part.vertices.size());
        }
        hashCombine(seed, compoundCollider->trigger);
        hashCombine(seed, std::hash<float>{}(compoundCollider->friction));
        hashCombine(seed, std::hash<float>{}(compoundCollider->restitution));
        hashCombine(seed, compoundCollider->layer);
        hashCombine(seed, compoundCollider->mask);
    } else if (heightField != nullptr) {
        hashCombine(seed, 2);
        hashCombine(seed, heightField->revision);
        hashCombine(seed, heightField->sampleCount);
        hashCombine(seed, heightField->heights.size());
        hashCombine(seed, std::hash<float>{}(heightField->offset.x));
        hashCombine(seed, std::hash<float>{}(heightField->offset.y));
        hashCombine(seed, std::hash<float>{}(heightField->offset.z));
        hashCombine(seed, std::hash<float>{}(heightField->scale.x));
        hashCombine(seed, std::hash<float>{}(heightField->scale.y));
        hashCombine(seed, std::hash<float>{}(heightField->scale.z));
        hashCombine(seed, heightField->trigger);
        hashCombine(seed, std::hash<float>{}(heightField->friction));
        hashCombine(seed, std::hash<float>{}(heightField->restitution));
        hashCombine(seed, heightField->layer);
        hashCombine(seed, heightField->mask);
    } else if (collider != nullptr) {
        hashCombine(seed, 0);
        hashCombine(seed, static_cast<std::size_t>(collider->shape));
        hashCombine(seed, std::hash<float>{}(collider->size.x));
        hashCombine(seed, std::hash<float>{}(collider->size.y));
        hashCombine(seed, std::hash<float>{}(collider->size.z));
        hashCombine(seed, std::hash<float>{}(collider->center.x));
        hashCombine(seed, std::hash<float>{}(collider->center.y));
        hashCombine(seed, std::hash<float>{}(collider->center.z));
        hashCombine(seed, collider->trigger);
        hashCombine(seed, std::hash<float>{}(collider->friction));
        hashCombine(seed, std::hash<float>{}(collider->restitution));
        hashCombine(seed, collider->layer);
        hashCombine(seed, collider->mask);
        if (meshCollision != nullptr) {
            hashCombine(seed, meshCollision->revision);
            hashCombine(seed, meshCollision->settings.doubleSided);
            hashCombine(seed, meshCollision->settings.convex);
            hashCombine(seed, meshCollision->settings.walkable);
            hashCombine(seed, meshCollision->vertices.size());
            hashCombine(seed, meshCollision->indices.size());
        }
    }
    if (body != nullptr) {
        hashCombine(seed, static_cast<std::size_t>(body->motionType));
        hashCombine(seed, std::hash<float>{}(body->mass));
        hashCombine(seed, std::hash<float>{}(body->drag));
        hashCombine(seed, std::hash<float>{}(body->angularDrag));
        hashCombine(seed, body->useGravity);
        hashCombine(seed, body->constraints);
    }
    return seed;
}

std::size_t jointHash(const JointConfig& config) noexcept {
    std::size_t seed = 0;
    hashCombine(seed, static_cast<std::size_t>(config.type));
    hashCombine(seed, std::hash<float>{}(config.anchorA.x));
    hashCombine(seed, std::hash<float>{}(config.anchorA.y));
    hashCombine(seed, std::hash<float>{}(config.anchorA.z));
    hashCombine(seed, std::hash<float>{}(config.anchorB.x));
    hashCombine(seed, std::hash<float>{}(config.anchorB.y));
    hashCombine(seed, std::hash<float>{}(config.anchorB.z));
    hashCombine(seed, std::hash<float>{}(config.axis.x));
    hashCombine(seed, std::hash<float>{}(config.axis.y));
    hashCombine(seed, std::hash<float>{}(config.axis.z));
    hashCombine(seed, std::hash<float>{}(config.minDistance));
    hashCombine(seed, std::hash<float>{}(config.maxDistance));
    hashCombine(seed, std::hash<float>{}(config.minAngle));
    hashCombine(seed, std::hash<float>{}(config.maxAngle));
    return seed;
}

std::size_t characterHash(const CharacterController& controller, const Vec3 scale) noexcept {
    std::size_t seed = 0;
    hashCombine(seed, std::hash<float>{}(controller.radius));
    hashCombine(seed, std::hash<float>{}(controller.height));
    hashCombine(seed, std::hash<float>{}(controller.mass));
    hashCombine(seed, std::hash<float>{}(controller.maxStrength));
    hashCombine(seed, std::hash<float>{}(controller.maxSlopeAngle));
    hashCombine(seed, controller.mask);
    hashCombine(seed, controller.useGravity);
    hashCombine(seed, std::hash<float>{}(scale.x));
    hashCombine(seed, std::hash<float>{}(scale.y));
    hashCombine(seed, std::hash<float>{}(scale.z));
    return seed;
}
struct BodyRecord {
    JPH::BodyID id;
    std::size_t hash = 0;
    JPH::EMotionType motion = JPH::EMotionType::Static;
    Pose lastLocal{};
    Pose lastWorld{};
};

struct SoftBodyRecord {
    JPH::BodyID id;
    JPH::Ref<JPH::SoftBodySharedSettings> settings;
};

struct CharacterRecord {
    JPH::Ref<JPH::CharacterVirtual> character;
    CharacterConfig config;
    Vec3 velocity{};
    std::size_t hash = 0;
    Pose lastWorld{};
    bool fromWorld = false;
};

struct JointRecord {
    JPH::Ref<JPH::Constraint> constraint;
    JPH::BodyID first;
    JPH::BodyID second;
    JointConfig config;
    std::size_t hash = 0;
    bool fromWorld = false;
};

struct VehicleRecord {
    JPH::Ref<JPH::VehicleConstraint> constraint;
    JPH::RefConst<JPH::VehicleCollisionTester> tester;
    JPH::BodyID chassis;
    std::size_t hash = 0;
    bool fromWorld = false;
};

struct RagdollRecord {
    RagdollConfig config;
    std::size_t hash = 0;
    bool pendingCreate = false;
};

class CharacterLayerFilter final : public JPH::ObjectLayerFilter {
  public:
    explicit CharacterLayerFilter(const std::uint32_t mask) noexcept : mask_(mask & 0xffU) {}

    bool ShouldCollide(const JPH::ObjectLayer layer) const override {
        return (JPH::ObjectLayerPairFilterMask::sGetGroup(layer) & mask_) != 0;
    }

  private:
    std::uint32_t mask_ = 0xffU;
};

class QueryBodyFilter final : public JPH::BodyFilter {
  public:
    QueryBodyFilter(const JPH::BodyInterface* bodies, const std::uint32_t mask,
                    const JPH::BodyID ignore) noexcept
        : bodies_(bodies), mask_(mask & 0xffU), ignore_(ignore) {}

    bool ShouldCollide(const JPH::BodyID& body) const override {
        if (body == ignore_) {
            return false;
        }
        const JPH::ObjectLayer layer = bodies_->GetObjectLayer(body);
        return (JPH::ObjectLayerPairFilterMask::sGetGroup(layer) & mask_) != 0;
    }

    bool ShouldCollideLocked(const JPH::Body& body) const override {
        if (body.GetID() == ignore_) {
            return false;
        }
        return (JPH::ObjectLayerPairFilterMask::sGetGroup(body.GetObjectLayer()) & mask_) != 0;
    }

  private:
    const JPH::BodyInterface* bodies_ = nullptr;
    std::uint32_t mask_ = 0xffU;
    JPH::BodyID ignore_{};
};

constexpr std::size_t kMaxSoftBodyVertices = 65536;
constexpr std::size_t kMaxSoftBodyFaces = 131072;

bool validateSoftBodyConfig(const SoftBodyConfig& config, std::string* error) {
    if (config.vertices.empty()) {
        return fail(error, "soft body has no vertices");
    }
    if (config.vertices.size() > kMaxSoftBodyVertices) {
        return fail(error, "soft body exceeds the vertex limit");
    }
    if (config.indices.empty() || config.indices.size() % 3U != 0U) {
        return fail(error, "soft body indices must form triangles");
    }
    if (config.indices.size() / 3U > kMaxSoftBodyFaces) {
        return fail(error, "soft body exceeds the face limit");
    }
    if (!std::isfinite(config.pressure) || !std::isfinite(config.friction) ||
        !std::isfinite(config.restitution) || !std::isfinite(config.vertexRadius) ||
        !std::isfinite(config.gravityFactor) || config.friction < 0.0F ||
        config.restitution < 0.0F || config.vertexRadius < 0.0F || config.iterations == 0U ||
        !finite(config.position) || !std::isfinite(config.rotation.x) ||
        !std::isfinite(config.rotation.y) || !std::isfinite(config.rotation.z) ||
        !std::isfinite(config.rotation.w)) {
        return fail(error, "soft body contains an invalid material or solver value");
    }
    for (const Vec3& vertex : config.vertices) {
        if (!finite(vertex)) {
            return fail(error, "soft body contains a non-finite vertex");
        }
    }

    std::unordered_map<std::uint64_t, std::uint32_t> edges;
    edges.reserve(config.indices.size());
    for (std::size_t index = 0; index < config.indices.size(); index += 3U) {
        const std::uint32_t a = config.indices[index];
        const std::uint32_t b = config.indices[index + 1U];
        const std::uint32_t c = config.indices[index + 2U];
        if (a >= config.vertices.size() || b >= config.vertices.size() ||
            c >= config.vertices.size()) {
            return fail(error, "soft body index is out of range");
        }
        if (a == b || a == c || b == c) {
            return fail(error, "soft body contains a degenerate triangle");
        }
        const Vec3 ab = subVec3(config.vertices[b], config.vertices[a]);
        const Vec3 ac = subVec3(config.vertices[c], config.vertices[a]);
        const Vec3 normal = crossVec3(ab, ac);
        if (dotVec3(normal, normal) <= 1.0e-12F) {
            return fail(error, "soft body contains a degenerate triangle");
        }
        const std::uint32_t triangle[3] = {a, b, c};
        for (std::uint32_t edge = 0; edge < 3; ++edge) {
            const std::uint32_t first = triangle[edge];
            const std::uint32_t second = triangle[(edge + 1U) % 3U];
            const std::uint32_t low = std::min(first, second);
            const std::uint32_t high = std::max(first, second);
            const std::uint64_t key =
                (static_cast<std::uint64_t>(low) << 32U) | static_cast<std::uint64_t>(high);
            const std::uint32_t count = ++edges[key];
            if (count > 2U) {
                return fail(error, "soft body contains a non-manifold edge");
            }
        }
    }

    for (const std::uint32_t index : config.pinnedVertices) {
        if (index >= config.vertices.size()) {
            return fail(error, "soft body pinned vertex is out of range");
        }
    }
    for (const SoftBodySkinBinding& binding : config.skinned) {
        if (binding.vertex >= config.vertices.size() || binding.count > 4U ||
            !std::isfinite(binding.maxDistance) || binding.maxDistance < 0.0F ||
            !std::isfinite(binding.backStopDistance) ||
            !std::isfinite(binding.backStopRadius) || binding.backStopRadius < 0.0F) {
            return fail(error, "soft body skin binding is invalid");
        }
        float total = 0.0F;
        for (std::uint8_t index = 0; index < binding.count; ++index) {
            const SoftBodySkinWeight& weight = binding.weights[index];
            if (!std::isfinite(weight.weight) || weight.weight < 0.0F) {
                return fail(error, "soft body skin weight is invalid");
            }
            if (weight.weight > 0.0F && weight.bone.empty()) {
                return fail(error, "soft body skin weight has no bone");
            }
            total += weight.weight;
        }
        if (binding.count > 0U && total <= 0.0F) {
            return fail(error, "soft body skin binding has no positive weight");
        }
    }
    return true;
}

JPH::Ref<JPH::SoftBodySharedSettings> buildSoftBodySettings(const SoftBodyConfig& config) {
    JPH::Ref<JPH::SoftBodySharedSettings> settings = new JPH::SoftBodySharedSettings();
    settings->mVertices.reserve(static_cast<JPH::uint>(config.vertices.size()));
    std::vector<bool> pinned(config.vertices.size(), false);
    for (const std::uint32_t index : config.pinnedVertices) {
        pinned[index] = true;
    }
    for (std::size_t index = 0; index < config.vertices.size(); ++index) {
        const Vec3& source = config.vertices[index];
        const JPH::Float3 position(source.x, source.y, source.z);
        const JPH::Float3 velocity(0.0F, 0.0F, 0.0F);
        settings->mVertices.push_back(
            JPH::SoftBodySharedSettings::Vertex(position, velocity, pinned[index] ? 0.0F : 1.0F));
    }
    for (std::size_t index = 0; index < config.indices.size(); index += 3U) {
        settings->AddFace(JPH::SoftBodySharedSettings::Face(config.indices[index],
                                                            config.indices[index + 1U],
                                                            config.indices[index + 2U]));
    }
    std::vector<JPH::SoftBodySharedSettings::VertexAttributes> attributes(config.vertices.size());
    settings->CreateConstraints(attributes.data(),
                                static_cast<JPH::uint>(attributes.size()),
                                JPH::SoftBodySharedSettings::EBendType::Distance);

    if (!config.skinned.empty()) {
        for (const SoftBodySkinBinding& binding : config.skinned) {
            JPH::SoftBodySharedSettings::Skinned skinned(
                binding.vertex, binding.maxDistance, binding.backStopDistance,
                binding.backStopRadius);
            JPH::uint slot = 0;
            for (std::uint8_t index = 0; index < binding.count; ++index) {
                const SoftBodySkinWeight& weight = binding.weights[index];
                if (weight.weight <= 0.0F) {
                    continue;
                }
                JPH::uint invBindIndex = 0;
                bool found = false;
                for (JPH::uint candidate = 0; candidate < settings->mInvBindMatrices.size();
                     ++candidate) {
                    if (settings->mInvBindMatrices[candidate].mJointIndex == weight.joint) {
                        invBindIndex = candidate;
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    invBindIndex =
                        static_cast<JPH::uint>(settings->mInvBindMatrices.size());
                    settings->mInvBindMatrices.push_back(JPH::SoftBodySharedSettings::InvBind(
                        weight.joint, toJolt(weight.inverseBind)));
                }
                skinned.mWeights[slot++] = JPH::SoftBodySharedSettings::SkinWeight(
                    invBindIndex, weight.weight);
            }
            if (slot > 0U) {
                skinned.NormalizeWeights();
                settings->mSkinnedConstraints.push_back(skinned);
            }
        }
        settings->CalculateSkinnedConstraintNormals();
    }

    settings->Optimize();
    return settings;
}

} // namespace

struct PhysicsWorld::Impl final : JPH::ContactListener {
    Impl() = default;

    ~Impl() { shutdown(); }

    void shutdown() noexcept {
        if (!initialized && !runtimeAcquired) {
            return;
        }
        if (system != nullptr && bodyInterface != nullptr) {
            system->SetContactListener(nullptr);
            for (auto& [id, vehicle] : vehicles) {
                (void)id;
                system->RemoveStepListener(vehicle.constraint.GetPtr());
                system->RemoveConstraint(vehicle.constraint.GetPtr());
            }
            vehicles.clear();
            ragdolls.clear();
            for (auto& [id, joint] : joints) {
                (void)id;
                system->RemoveConstraint(joint.constraint);
            }
            joints.clear();
            for (auto& [key, record] : softBodies) {
                (void)key;
                if (record.id.IsInvalid()) {
                    continue;
                }
                if (bodyInterface->IsAdded(record.id)) {
                    bodyInterface->RemoveBody(record.id);
                }
                bodyInterface->DestroyBody(record.id);
            }
            softBodies.clear();
            softBodySettings.clear();
            for (auto& [entity, record] : records) {
                (void)entity;
                if (record.id.IsInvalid()) {
                    continue;
                }
                if (bodyInterface->IsAdded(record.id)) {
                    bodyInterface->RemoveBody(record.id);
                }
                bodyInterface->DestroyBody(record.id);
            }
        }
        records.clear();
        softBodies.clear();
        softBodySettings.clear();
        softBodySettingsHits = 0;
        characters.clear();
        ragdolls.clear();
        bodyInterface = nullptr;
        system.reset();
        broadPhaseFilter.reset();
        layerFilter.reset();
        broadPhaseLayers.reset();
        jobs.reset();
        tempAllocator.reset();
        {
            std::lock_guard lock(contactMutex);
            collectedContacts.clear();
            contacts.clear();
        }
        initialized = false;
        if (runtimeAcquired) {
            releaseJolt();
            runtimeAcquired = false;
        }
    }

    JPH::BodyID findBody(const PersistentId target) const noexcept {
        if (!initialized || bodyInterface == nullptr || !target.valid()) {
            return {};
        }
        for (const auto& [entity, record] : records) {
            (void)entity;
            if (!record.id.IsInvalid() && bodyInterface->GetUserData(record.id) == target.value) {
                return record.id;
            }
        }
        return {};
    }

    bool isDynamic(const JPH::BodyID id) const noexcept {
        return !id.IsInvalid() &&
               bodyInterface->GetMotionType(id) == JPH::EMotionType::Dynamic;
    }

    void OnContactAdded(const JPH::Body& body1, const JPH::Body& body2,
                        const JPH::ContactManifold& manifold,
                        JPH::ContactSettings& settings) override {
        (void)settings;
        const PersistentId first(body1.GetUserData());
        const PersistentId second(body2.GetUserData());
        if (!first.valid() && !second.valid()) {
            return;
        }

        PhysicsContact contact;
        contact.first = first;
        contact.second = second;
        contact.normal = fromJolt(manifold.mWorldSpaceNormal);
        contact.penetration = manifold.mPenetrationDepth;
        contact.sensor = body1.IsSensor() || body2.IsSensor();
        if (!manifold.mRelativeContactPointsOn1.empty()) {
            contact.point = fromJolt(manifold.GetWorldSpaceContactPointOn1(0));
        } else {
            contact.point = fromJolt(manifold.mBaseOffset);
        }

        std::lock_guard lock(contactMutex);
        collectedContacts.push_back(contact);
    }

    std::unique_ptr<JPH::BroadPhaseLayerInterfaceMask> broadPhaseLayers;
    std::unique_ptr<JPH::ObjectVsBroadPhaseLayerFilterMask> broadPhaseFilter;
    std::unique_ptr<JPH::ObjectLayerPairFilterMask> layerFilter;
    std::unique_ptr<JPH::PhysicsSystem> system;
    std::unique_ptr<JPH::TempAllocatorImpl> tempAllocator;
    std::unique_ptr<JPH::JobSystemThreadPool> jobs;
    JPH::BodyInterface* bodyInterface = nullptr;
    std::unordered_map<entt::entity, BodyRecord> records;
    std::unordered_map<std::uint64_t, SoftBodyRecord> softBodies;
    std::unordered_map<SoftBodySettingsKey, JPH::Ref<JPH::SoftBodySharedSettings>,
                       SoftBodySettingsKeyHash>
        softBodySettings;
    std::unordered_map<std::uint64_t, CharacterRecord> characters;
    std::unordered_map<std::uint64_t, JointRecord> joints;
    std::unordered_map<std::uint64_t, VehicleRecord> vehicles;
    std::unordered_map<std::uint64_t, RagdollRecord> ragdolls;
    std::vector<PhysicsContact> contacts;
    std::vector<PhysicsContact> collectedContacts;
    std::mutex contactMutex;
    std::uint32_t collisionSteps = 1;
    std::uint32_t convexHullFallbacks = 0;
    std::uint32_t softBodySettingsHits = 0;
    Vec3 gravity{0.0F, -9.81F, 0.0F};
    bool initialized = false;
    bool runtimeAcquired = false;
};

namespace {

std::unique_ptr<JPH::ShapeSettings> makeBoxSettings(const Vec3 size, const Vec3 absScale) {
    const Vec3 half{
        std::max(std::abs(size.x * absScale.x) * 0.5F, kMinExtent),
        std::max(std::abs(size.y * absScale.y) * 0.5F, kMinExtent),
        std::max(std::abs(size.z * absScale.z) * 0.5F, kMinExtent),
    };
    return std::make_unique<JPH::BoxShapeSettings>(toJolt(half));
}

bool selectHullPoints(const std::span<const Vec3> vertices, const Vec3 scale,
                      std::vector<Vec3>* points) {
    points->clear();
    points->reserve(vertices.size());
    for (const Vec3 vertex : vertices) {
        const Vec3 scaled{vertex.x * scale.x, vertex.y * scale.y, vertex.z * scale.z};
        if (!finite(scaled)) {
            return false;
        }
        points->push_back(scaled);
    }
    if (points->size() < 4) {
        return false;
    }
    if (points->size() > kMaxHullVertices) {
        Vec3 center{};
        for (const Vec3 point : *points) {
            center.x += point.x;
            center.y += point.y;
            center.z += point.z;
        }
        const float inverse = 1.0F / static_cast<float>(points->size());
        center.x *= inverse;
        center.y *= inverse;
        center.z *= inverse;
        std::sort(points->begin(), points->end(), [center](const Vec3 lhs, const Vec3 rhs) {
            const Vec3 lhsDelta{lhs.x - center.x, lhs.y - center.y, lhs.z - center.z};
            const Vec3 rhsDelta{rhs.x - center.x, rhs.y - center.y, rhs.z - center.z};
            const float lhsDistance =
                lhsDelta.x * lhsDelta.x + lhsDelta.y * lhsDelta.y + lhsDelta.z * lhsDelta.z;
            const float rhsDistance =
                rhsDelta.x * rhsDelta.x + rhsDelta.y * rhsDelta.y + rhsDelta.z * rhsDelta.z;
            return lhsDistance > rhsDistance;
        });
        points->resize(kMaxHullVertices);
    }

    const Vec3 origin = points->front();
    float extent = 0.0F;
    for (const Vec3 point : *points) {
        extent = std::max({extent, std::abs(point.x - origin.x), std::abs(point.y - origin.y),
                           std::abs(point.z - origin.z)});
    }
    if (!(extent > kMinExtent)) {
        return false;
    }
    const float epsilon = std::max(extent * 1.0e-5F, 1.0e-6F);
    Vec3 edge1{};
    bool foundEdge = false;
    for (std::size_t index = 1; index < points->size(); ++index) {
        const Vec3 delta{(*points)[index].x - origin.x, (*points)[index].y - origin.y,
                         (*points)[index].z - origin.z};
        if (delta.x * delta.x + delta.y * delta.y + delta.z * delta.z > epsilon * epsilon) {
            edge1 = delta;
            foundEdge = true;
            break;
        }
    }
    if (!foundEdge) {
        return false;
    }
    Vec3 normal{};
    bool foundNormal = false;
    for (std::size_t index = 1; index < points->size(); ++index) {
        const Vec3 delta{(*points)[index].x - origin.x, (*points)[index].y - origin.y,
                         (*points)[index].z - origin.z};
        normal = Vec3{edge1.y * delta.z - edge1.z * delta.y,
                      edge1.z * delta.x - edge1.x * delta.z,
                      edge1.x * delta.y - edge1.y * delta.x};
        const float lengthSquared =
            normal.x * normal.x + normal.y * normal.y + normal.z * normal.z;
        if (lengthSquared > epsilon * epsilon * epsilon) {
            foundNormal = true;
            break;
        }
    }
    if (!foundNormal) {
        return false;
    }
    const float normalLength =
        std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
    for (const Vec3 point : *points) {
        const float distance =
            std::abs(normal.x * (point.x - origin.x) + normal.y * (point.y - origin.y) +
                     normal.z * (point.z - origin.z)) /
            normalLength;
        if (distance > epsilon) {
            return true;
        }
    }
    return false;
}

bool createConvexHullShape(const std::span<const Vec3> vertices, const Vec3 scale,
                           JPH::ShapeRefC* shape) {
    std::vector<Vec3> points;
    if (!selectHullPoints(vertices, scale, &points)) {
        return false;
    }
    std::vector<JPH::Vec3> joltPoints;
    joltPoints.reserve(points.size());
    for (const Vec3 point : points) {
        joltPoints.push_back(toJolt(point));
    }
    const JPH::ConvexHullShapeSettings settings(joltPoints.data(),
                                                static_cast<int>(joltPoints.size()));
    const JPH::ShapeSettings::ShapeResult result = settings.Create();
    if (!result.IsValid()) {
        return false;
    }
    *shape = result.Get();
    return true;
}

void warnConvexHullFallback(std::uint32_t* fallbackCount, const char* reason) {
    if (fallbackCount != nullptr) {
        ++*fallbackCount;
    }
    std::fprintf(stderr, "physics: convex hull fallback to box (%s)\n", reason);
}

bool createHeightFieldShape(const HeightFieldCollider& collider, JPH::ShapeRefC* shape,
                            std::string* error) {
    if (collider.sampleCount < 4) {
        if (error != nullptr) {
            *error = "height field collider sample count must be at least 4";
        }
        return false;
    }
    if (collider.heights.size() !=
        static_cast<std::size_t>(collider.sampleCount) * collider.sampleCount) {
        if (error != nullptr) {
            *error = "height field collider sample count does not match its heights";
        }
        return false;
    }
    if (!(collider.scale.x > 0.0F) || !(collider.scale.y > 0.0F) ||
        !(collider.scale.z > 0.0F) || !finite(collider.offset) ||
        !finite(collider.scale)) {
        if (error != nullptr) {
            *error = "height field collider offset/scale is invalid";
        }
        return false;
    }
    for (const float height : collider.heights) {
        if (!std::isfinite(height)) {
            if (error != nullptr) {
                *error = "height field collider contains a non-finite sample";
            }
            return false;
        }
    }

    JPH::HeightFieldShapeSettings settings(collider.heights.data(), toJolt(collider.offset),
                                           toJolt(collider.scale), collider.sampleCount);
    settings.mBitsPerSample = 16;
    const JPH::ShapeSettings::ShapeResult result = settings.Create();
    if (!result.IsValid()) {
        if (error != nullptr) {
            *error = result.GetError().c_str();
        }
        return false;
    }
    *shape = result.Get();
    return true;
}

bool createShape(const Collider& collider, const Vec3 scale,
                 const MeshCollision* meshCollision, JPH::ShapeRefC* shape,
                 std::uint32_t* convexHullFallbacks, std::string* error) {
    const Vec3 absScale{std::abs(scale.x), std::abs(scale.y), std::abs(scale.z)};
    std::unique_ptr<JPH::ShapeSettings> base;
    switch (collider.shape) {
    case ColliderShape::Sphere: {
        const float radius =
            std::max({std::abs(collider.size.x * absScale.x),
                      std::abs(collider.size.y * absScale.y),
                      std::abs(collider.size.z * absScale.z)}) *
            0.5F;
        base = std::make_unique<JPH::SphereShapeSettings>(std::max(radius, kMinExtent));
        break;
    }
    case ColliderShape::Capsule: {
        const float radius =
            std::max(std::abs(collider.size.x * absScale.x),
                     std::abs(collider.size.z * absScale.z)) *
            0.5F;
        const float halfHeight =
            std::max(std::abs(collider.size.y * absScale.y) * 0.5F - radius, 0.0F);
        base = std::make_unique<JPH::CapsuleShapeSettings>(halfHeight,
                                                           std::max(radius, kMinExtent));
        break;
    }
    case ColliderShape::Mesh: {
        if (meshCollision != nullptr && !meshCollision->vertices.empty() &&
            !meshCollision->indices.empty()) {
            JPH::VertexList vertices;
            vertices.reserve(meshCollision->vertices.size());
            for (const Vec3 vertex : meshCollision->vertices) {
                const Vec3 scaled{vertex.x * scale.x, vertex.y * scale.y, vertex.z * scale.z};
                if (!finite(scaled)) {
                    if (error != nullptr) {
                        *error = "mesh collider contains a non-finite vertex";
                    }
                    return false;
                }
                vertices.push_back(JPH::Float3(scaled.x, scaled.y, scaled.z));
            }
            JPH::IndexedTriangleList triangles;
            triangles.reserve(meshCollision->indices.size() / 3);
            for (std::size_t index = 0; index + 2 < meshCollision->indices.size(); index += 3) {
                const std::uint32_t first = meshCollision->indices[index];
                const std::uint32_t second = meshCollision->indices[index + 1];
                const std::uint32_t third = meshCollision->indices[index + 2];
                if (first >= vertices.size() || second >= vertices.size() ||
                    third >= vertices.size() || first == second || second == third ||
                    first == third) {
                    if (error != nullptr) {
                        *error = "mesh collider contains an invalid triangle";
                    }
                    return false;
                }
                triangles.push_back(JPH::IndexedTriangle(first, second, third, 0));
            }
            if (triangles.empty()) {
                if (error != nullptr) {
                    *error = "mesh collider has no triangles";
                }
                return false;
            }
            if (meshCollision->settings.doubleSided) {
                const std::size_t singleSidedCount = triangles.size();
                triangles.reserve(singleSidedCount * 2U);
                for (std::size_t index = 0; index < singleSidedCount; ++index) {
                    const JPH::IndexedTriangle& triangle = triangles[index];
                    triangles.push_back(JPH::IndexedTriangle(
                        triangle.mIdx[0], triangle.mIdx[2], triangle.mIdx[1],
                        triangle.mMaterialIndex, triangle.mUserData));
                }
            }
            base = std::make_unique<JPH::MeshShapeSettings>(std::move(vertices),
                                                            std::move(triangles));
            break;
        }
        base = makeBoxSettings(collider.size, absScale);
        break;
    }
    case ColliderShape::ConvexHull: {
        if (meshCollision != nullptr && !meshCollision->vertices.empty()) {
            JPH::ShapeRefC hull;
            if (createConvexHullShape(meshCollision->vertices, scale, &hull)) {
                const Vec3 center{collider.center.x * scale.x, collider.center.y * scale.y,
                                  collider.center.z * scale.z};
                if (center.x * center.x + center.y * center.y + center.z * center.z <=
                    1.0e-12F) {
                    *shape = hull;
                    return true;
                }
                JPH::RotatedTranslatedShapeSettings offset(
                    toJolt(center), JPH::Quat::sIdentity(), hull.GetPtr());
                const JPH::ShapeSettings::ShapeResult result = offset.Create();
                if (result.IsValid()) {
                    *shape = result.Get();
                    return true;
                }
            }
        }
        warnConvexHullFallback(convexHullFallbacks, "invalid or missing mesh vertices");
        base = makeBoxSettings(collider.size, absScale);
        break;
    }
    case ColliderShape::Box:
    default: {
        base = makeBoxSettings(collider.size, absScale);
        break;
    }
    }

    const Vec3 center{collider.center.x * scale.x, collider.center.y * scale.y,
                      collider.center.z * scale.z};
    std::unique_ptr<JPH::RotatedTranslatedShapeSettings> offset;
    const JPH::ShapeSettings* settings = base.get();
    if (center.x * center.x + center.y * center.y + center.z * center.z > 1.0e-12F) {
        offset = std::make_unique<JPH::RotatedTranslatedShapeSettings>(
            toJolt(center), JPH::Quat::sIdentity(), base.get());
        settings = offset.get();
    }

    const JPH::ShapeSettings::ShapeResult result = settings->Create();
    if (!result.IsValid()) {
        if (error != nullptr) {
            *error = result.GetError().c_str();
        }
        return false;
    }
    *shape = result.Get();
    return true;
}

bool createCompoundShape(const CompoundCollider& collider, const Vec3 scale,
                         JPH::ShapeRefC* shape, std::uint32_t* convexHullFallbacks,
                         std::string* error) {
    if (collider.parts.empty()) {
        if (error != nullptr) {
            *error = "compound collider has no parts";
        }
        return false;
    }
    if (collider.parts.size() > kMaxCompoundParts) {
        if (error != nullptr) {
            *error = "compound collider has too many parts";
        }
        return false;
    }

    const Vec3 absScale{std::abs(scale.x), std::abs(scale.y), std::abs(scale.z)};
    JPH::StaticCompoundShapeSettings settings;
    for (const CompoundPart& part : collider.parts) {
        if (!finite(part.center) || !finite(part.size) || !finite(part.rotation.x) ||
            !finite(part.rotation.y) || !finite(part.rotation.z) ||
            !finite(part.rotation.w)) {
            if (error != nullptr) {
                *error = "compound collider part contains a non-finite value";
            }
            return false;
        }

        std::unique_ptr<JPH::ShapeSettings> base;
        switch (part.shape) {
        case CompoundPartShape::Sphere: {
            const float radius =
                std::max({std::abs(part.size.x * absScale.x),
                          std::abs(part.size.y * absScale.y),
                          std::abs(part.size.z * absScale.z)}) *
                0.5F;
            base = std::make_unique<JPH::SphereShapeSettings>(std::max(radius, kMinExtent));
            break;
        }
        case CompoundPartShape::Capsule: {
            const float radius =
                std::max(std::abs(part.size.x * absScale.x),
                         std::abs(part.size.z * absScale.z)) *
                0.5F;
            const float halfHeight =
                std::max(std::abs(part.size.y * absScale.y) * 0.5F - radius, 0.0F);
            base = std::make_unique<JPH::CapsuleShapeSettings>(
                halfHeight, std::max(radius, kMinExtent));
            break;
        }
        case CompoundPartShape::Box: {
            base = makeBoxSettings(part.size, absScale);
            break;
        }
        case CompoundPartShape::ConvexHull: {
            JPH::ShapeRefC hull;
            if (part.vertices.size() >= 4 &&
                part.vertices.size() <= kMaxCompoundPartVertices &&
                createConvexHullShape(part.vertices, scale, &hull)) {
                const Vec3 center{part.center.x * scale.x, part.center.y * scale.y,
                                  part.center.z * scale.z};
                JPH::RotatedTranslatedShapeSettings offset(
                    toJolt(center), toJolt(normalize(part.rotation)), hull.GetPtr());
                const JPH::ShapeSettings::ShapeResult offsetResult = offset.Create();
                if (offsetResult.IsValid()) {
                    settings.AddShape(JPH::Vec3::sZero(), JPH::Quat::sIdentity(),
                                      offsetResult.Get().GetPtr());
                    continue;
                }
            }
            warnConvexHullFallback(convexHullFallbacks, "invalid compound part vertices");
            base = makeBoxSettings(part.size, absScale);
            break;
        }
        default: {
            if (error != nullptr) {
                *error = "compound collider part shape is unsupported";
            }
            return false;
        }
        }

        const JPH::ShapeSettings::ShapeResult baseResult = base->Create();
        if (!baseResult.IsValid()) {
            if (error != nullptr) {
                *error = baseResult.GetError().c_str();
            }
            return false;
        }

        const Vec3 center{part.center.x * scale.x, part.center.y * scale.y,
                          part.center.z * scale.z};
        JPH::RotatedTranslatedShapeSettings offset(
            toJolt(center), toJolt(normalize(part.rotation)), baseResult.Get().GetPtr());
        const JPH::ShapeSettings::ShapeResult offsetResult = offset.Create();
        if (!offsetResult.IsValid()) {
            if (error != nullptr) {
                *error = offsetResult.GetError().c_str();
            }
            return false;
        }
        settings.AddShape(JPH::Vec3::sZero(), JPH::Quat::sIdentity(),
                          offsetResult.Get().GetPtr());
    }

    const JPH::ShapeSettings::ShapeResult result = settings.Create();
    if (!result.IsValid()) {
        if (error != nullptr) {
            *error = result.GetError().c_str();
        }
        return false;
    }
    *shape = result.Get();
    return true;
}

bool createCharacterShape(const CharacterConfig& config, JPH::ShapeRefC* shape,
                          std::string* error) {
    const float height = std::max(config.height, 2.0F * kMinExtent);
    const float radius = std::clamp(std::abs(config.radius), kMinExtent, height * 0.5F);
    const float halfHeight = std::max(height * 0.5F - radius, 0.0F);
    JPH::CapsuleShapeSettings capsule(halfHeight, radius);
    const JPH::ShapeSettings::ShapeResult capsuleResult = capsule.Create();
    if (!capsuleResult.IsValid()) {
        if (error != nullptr) {
            *error = capsuleResult.GetError().c_str();
        }
        return false;
    }

    JPH::RotatedTranslatedShapeSettings offset(
        toJolt(Vec3{0.0F, halfHeight + radius, 0.0F}), JPH::Quat::sIdentity(),
        capsuleResult.Get().GetPtr());
    const JPH::ShapeSettings::ShapeResult result = offset.Create();
    if (!result.IsValid()) {
        if (error != nullptr) {
            *error = result.GetError().c_str();
        }
        return false;
    }
    *shape = result.Get();
    return true;
}

bool createCharacterForRecord(const PersistentId target, const Vec3 position,
                              const Quat rotation, const CharacterConfig& config,
                              JPH::PhysicsSystem* system, CharacterRecord* record,
                              std::string* error) {
    JPH::ShapeRefC shape;
    if (!createCharacterShape(config, &shape, error)) {
        return false;
    }

    JPH::CharacterVirtualSettings settings;
    settings.mShape = shape;
    settings.mUp = JPH::Vec3::sAxisY();
    settings.mMaxSlopeAngle =
        std::clamp(config.maxSlopeAngle, 0.0F, 89.0F) * 0.017453292519943295F;
    settings.mMass = std::max(config.mass, kMinExtent);
    settings.mMaxStrength = std::max(config.maxStrength, 0.0F);

    record->config = config;
    record->character = new JPH::CharacterVirtual(&settings, toJoltR(position), toJolt(rotation),
                                                  target.value, system);
    return true;
}
bool createBody(World& world, const entt::entity entity, const Collider* collider,
                const CompoundCollider* compoundCollider,
                const HeightFieldCollider* heightField, const RigidBody* body,
                const Pose& pose, BodyRecord* record, JPH::BodyInterface* bodyInterface,
                std::uint32_t* convexHullFallbacks, std::string* error) {
    JPH::ShapeRefC shape;
    if (compoundCollider != nullptr) {
        if (!createCompoundShape(*compoundCollider, pose.scale, &shape, convexHullFallbacks,
                                 error)) {
            return false;
        }
    } else if (heightField != nullptr) {
        if (!createHeightFieldShape(*heightField, &shape, error)) {
            return false;
        }
    } else if (collider != nullptr) {
        const MeshCollision* meshCollision = world.registry().try_get<MeshCollision>(entity);
        if (!createShape(*collider, pose.scale, meshCollision, &shape, convexHullFallbacks,
                         error)) {
            return false;
        }
    } else {
        if (error != nullptr) {
            *error = "physics body has no collider";
        }
        return false;
    }

    const JPH::EMotionType motion = motionType(body);
    const bool dynamic = motion == JPH::EMotionType::Dynamic;
    const bool useCompound = compoundCollider != nullptr;
    const bool useHeightField = !useCompound && heightField != nullptr;
    const std::uint32_t layer = useCompound   ? compoundCollider->layer
                                : useHeightField ? heightField->layer
                                                 : collider->layer;
    const std::uint32_t mask = useCompound   ? compoundCollider->mask
                               : useHeightField ? heightField->mask
                                                : collider->mask;
    const float friction = useCompound   ? compoundCollider->friction
                           : useHeightField ? heightField->friction
                                            : collider->friction;
    const float restitution = useCompound   ? compoundCollider->restitution
                              : useHeightField ? heightField->restitution
                                               : collider->restitution;
    const bool trigger = useCompound   ? compoundCollider->trigger
                         : useHeightField ? heightField->trigger
                                          : collider->trigger;
    JPH::BodyCreationSettings settings(shape.GetPtr(), toJoltR(pose.position),
                                       toJolt(pose.rotation), motion, toObjectLayer(layer, mask));
    settings.mUserData = world.persistentId(entity).value;
    settings.mFriction = std::max(friction, 0.0F);
    settings.mRestitution = std::max(restitution, 0.0F);
    settings.mIsSensor = trigger;
    settings.mAllowSleeping = true;
    settings.mCollideKinematicVsNonDynamic = true;
    settings.mMotionQuality = JPH::EMotionQuality::LinearCast;
    settings.mGravityFactor = body != nullptr && body->useGravity ? 1.0F : 0.0F;
    settings.mLinearDamping = body != nullptr ? std::max(body->drag, 0.0F) : 0.0F;
    settings.mAngularDamping = body != nullptr ? std::max(body->angularDrag, 0.0F) : 0.0F;
    settings.mAllowedDOFs = allowedDofs(body != nullptr ? body->constraints : 0U);
    if (dynamic) {
        settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
        settings.mMassPropertiesOverride.mMass =
            std::max(body != nullptr ? body->mass : 1.0F, kMinExtent);
    }

    const JPH::BodyID id = bodyInterface->CreateAndAddBody(settings, JPH::EActivation::Activate);
    if (id.IsInvalid()) {
        if (error != nullptr) {
            *error = "failed to create physics body";
        }
        return false;
    }

    record->id = id;
    record->motion = motion;
    record->lastLocal = localPose(*world.registry().try_get<LocalTransform>(entity));
    record->lastWorld = pose;
    return true;
}

void removeJointsForBody(PhysicsWorld::Impl& impl, const JPH::BodyID id) noexcept {
    if (impl.system == nullptr) {
        return;
    }
    for (auto it = impl.joints.begin(); it != impl.joints.end();) {
        if (it->second.first == id || it->second.second == id) {
            impl.system->RemoveConstraint(it->second.constraint);
            it = impl.joints.erase(it);
        } else {
            ++it;
        }
    }
}

void removeVehiclesForBody(PhysicsWorld::Impl& impl, const JPH::BodyID id) noexcept {
    if (impl.system == nullptr) {
        return;
    }
    for (auto it = impl.vehicles.begin(); it != impl.vehicles.end();) {
        if (it->second.chassis == id) {
            impl.system->RemoveStepListener(it->second.constraint.GetPtr());
            impl.system->RemoveConstraint(it->second.constraint.GetPtr());
            it = impl.vehicles.erase(it);
        } else {
            ++it;
        }
    }
}

void destroyBody(JPH::BodyInterface* bodyInterface, BodyRecord& record) noexcept {
    if (bodyInterface == nullptr || record.id.IsInvalid()) {
        return;
    }
    if (bodyInterface->IsAdded(record.id)) {
        bodyInterface->RemoveBody(record.id);
    }
    bodyInterface->DestroyBody(record.id);
    record.id = JPH::BodyID();
}

void writeDynamicPose(entt::registry& registry, const entt::entity entity, const Pose& world,
                      BodyRecord& record) noexcept {
    LocalTransform* transform = registry.try_get<LocalTransform>(entity);
    if (transform == nullptr) {
        return;
    }
    const Parent* parent = registry.try_get<Parent>(entity);
    if (parent != nullptr && parent->value != entt::null && registry.valid(parent->value) &&
        parent->value != entity) {
        const Pose parentPose = worldPose(registry, parent->value);
        const Vec3 relative{world.position.x - parentPose.position.x,
                            world.position.y - parentPose.position.y,
                            world.position.z - parentPose.position.z};
        const Vec3 unscaled = inverseRotate(parentPose.rotation, relative);
        const float scaleX = std::abs(parentPose.scale.x) > kMinExtent ? parentPose.scale.x : 1.0F;
        const float scaleY = std::abs(parentPose.scale.y) > kMinExtent ? parentPose.scale.y : 1.0F;
        const float scaleZ = std::abs(parentPose.scale.z) > kMinExtent ? parentPose.scale.z : 1.0F;
        transform->position = Vec3{unscaled.x / scaleX, unscaled.y / scaleY, unscaled.z / scaleZ};
        transform->rotation =
            normalize(multiply(conjugate(parentPose.rotation), world.rotation));
    } else {
        transform->position = world.position;
        transform->rotation = world.rotation;
    }
    record.lastLocal = localPose(*transform);
    record.lastWorld = world;
    record.lastWorld.scale = transform->scale;
}

void writeCharacterPose(entt::registry& registry, const entt::entity entity,
                        const Vec3 worldPosition, const Quat worldRotation) noexcept {
    LocalTransform* transform = registry.try_get<LocalTransform>(entity);
    if (transform == nullptr) {
        return;
    }
    const Parent* parent = registry.try_get<Parent>(entity);
    if (parent != nullptr && parent->value != entt::null && registry.valid(parent->value) &&
        parent->value != entity) {
        const Pose parentPose = worldPose(registry, parent->value);
        const Vec3 relative{worldPosition.x - parentPose.position.x,
                            worldPosition.y - parentPose.position.y,
                            worldPosition.z - parentPose.position.z};
        const Vec3 unscaled = inverseRotate(parentPose.rotation, relative);
        const float scaleX = std::abs(parentPose.scale.x) > kMinExtent ? parentPose.scale.x : 1.0F;
        const float scaleY = std::abs(parentPose.scale.y) > kMinExtent ? parentPose.scale.y : 1.0F;
        const float scaleZ = std::abs(parentPose.scale.z) > kMinExtent ? parentPose.scale.z : 1.0F;
        transform->position = Vec3{unscaled.x / scaleX, unscaled.y / scaleY, unscaled.z / scaleZ};
        transform->rotation =
            normalize(multiply(conjugate(parentPose.rotation), worldRotation));
    } else {
        transform->position = worldPosition;
        transform->rotation = worldRotation;
    }
}

bool syncCharacters(World& world, PhysicsWorld::Impl& impl, std::string* error) {
    entt::registry& registry = world.registry();
    std::unordered_set<std::uint64_t> seen;
    const auto view = registry.view<LocalTransform, CharacterController>();
    seen.reserve(static_cast<std::size_t>(view.size_hint()));

    for (const entt::entity entity : view) {
        const Disabled* disabled = registry.try_get<Disabled>(entity);
        if (disabled != nullptr && disabled->disabled()) {
            continue;
        }
        const PersistentId id = world.persistentId(entity);
        if (!id.valid()) {
            continue;
        }
        const CharacterController& controller = registry.get<CharacterController>(entity);
        const Pose pose = worldPose(registry, entity);
        const std::size_t hash = characterHash(controller, pose.scale);

        auto found = impl.characters.find(id.value);
        if (found != impl.characters.end() && !found->second.fromWorld) {
            impl.characters.erase(found);
            found = impl.characters.end();
        }
        if (found != impl.characters.end() && found->second.hash != hash) {
            impl.characters.erase(found);
            found = impl.characters.end();
        }

        if (found == impl.characters.end()) {
            CharacterConfig config;
            config.radius = controller.radius;
            config.height = controller.height;
            config.mass = controller.mass;
            config.maxStrength = controller.maxStrength;
            config.maxSlopeAngle = controller.maxSlopeAngle;
            config.mask = controller.mask;
            config.useGravity = controller.useGravity;
            CharacterRecord record;
            record.hash = hash;
            record.fromWorld = true;
            record.lastWorld = pose;
            if (!createCharacterForRecord(id, pose.position, pose.rotation, config,
                                          impl.system.get(), &record, error)) {
                return false;
            }
            impl.characters.emplace(id.value, std::move(record));
        } else {
            CharacterRecord& record = found->second;
            record.fromWorld = true;
            if (!posesEqual(pose, record.lastWorld)) {
                record.character->SetPosition(toJoltR(pose.position));
                record.character->SetRotation(toJolt(pose.rotation));
                record.character->SetLinearVelocity(JPH::Vec3::sZero());
                record.velocity = {};
                record.lastWorld = pose;
            }
        }
        seen.insert(id.value);
    }

    for (auto it = impl.characters.begin(); it != impl.characters.end();) {
        if (it->second.fromWorld && !seen.contains(it->first)) {
            it = impl.characters.erase(it);
        } else {
            ++it;
        }
    }
    return true;
}

std::size_t vehicleHash(const VehicleConfig& config) noexcept {
    std::size_t seed = 0;
    hashCombine(seed, std::hash<float>{}(config.up.x));
    hashCombine(seed, std::hash<float>{}(config.up.y));
    hashCombine(seed, std::hash<float>{}(config.up.z));
    hashCombine(seed, std::hash<float>{}(config.forward.x));
    hashCombine(seed, std::hash<float>{}(config.forward.y));
    hashCombine(seed, std::hash<float>{}(config.forward.z));
    hashCombine(seed, std::hash<float>{}(config.maxPitchRollAngle));
    hashCombine(seed, std::hash<float>{}(config.maxEngineTorque));
    hashCombine(seed, std::hash<float>{}(config.engineIdleRPM));
    hashCombine(seed, std::hash<float>{}(config.engineMaxRPM));
    hashCombine(seed, std::hash<float>{}(config.differentialTorqueSplit));
    hashCombine(seed, std::hash<float>{}(config.antiRollBarStiffness));
    hashCombine(seed, config.engineTorqueCurve.size());
    for (const VehicleTorquePoint& point : config.engineTorqueCurve) {
        hashCombine(seed, std::hash<float>{}(point.rpm));
        hashCombine(seed, std::hash<float>{}(point.torqueRatio));
    }
    hashCombine(seed, config.wheels.size());
    for (const VehicleWheelConfig& wheel : config.wheels) {
        hashCombine(seed, std::hash<float>{}(wheel.position.x));
        hashCombine(seed, std::hash<float>{}(wheel.position.y));
        hashCombine(seed, std::hash<float>{}(wheel.position.z));
        hashCombine(seed, std::hash<float>{}(wheel.radius));
        hashCombine(seed, std::hash<float>{}(wheel.width));
        hashCombine(seed, std::hash<float>{}(wheel.suspensionMinLength));
        hashCombine(seed, std::hash<float>{}(wheel.suspensionMaxLength));
        hashCombine(seed, wheel.steerable);
        hashCombine(seed, std::hash<float>{}(wheel.maxSteerAngle));
        hashCombine(seed, std::hash<float>{}(wheel.brakeTorque));
        hashCombine(seed, std::hash<float>{}(wheel.handbrakeTorque));
        hashCombine(seed, std::hash<float>{}(wheel.suspensionFrequency));
        hashCombine(seed, std::hash<float>{}(wheel.suspensionDamping));
        hashCombine(seed, std::hash<float>{}(wheel.tireFriction));
    }
    return seed;
}

VehicleConfig makeVehicleConfig(const hbn::WheeledVehicle& source) noexcept {
    VehicleConfig config;
    config.up = source.up;
    config.forward = source.forward;
    config.maxPitchRollAngle = source.maxPitchRollAngle;
    config.maxEngineTorque = source.maxEngineTorque;
    config.engineIdleRPM = source.engineIdleRPM;
    config.engineMaxRPM = source.engineMaxRPM;
    config.differentialTorqueSplit = source.differentialTorqueSplit;
    config.antiRollBarStiffness = source.antiRollBarStiffness;
    config.engineTorqueCurve.reserve(source.engineTorqueCurve.size());
    for (const hbn::WheeledVehicleTorquePoint& sourcePoint : source.engineTorqueCurve) {
        config.engineTorqueCurve.push_back({sourcePoint.rpm, sourcePoint.torqueRatio});
    }
    config.wheels.reserve(source.wheels.size());
    for (const hbn::WheeledVehicleWheel& sourceWheel : source.wheels) {
        VehicleWheelConfig wheel;
        wheel.position = sourceWheel.position;
        wheel.radius = sourceWheel.radius;
        wheel.width = sourceWheel.width;
        wheel.suspensionMinLength = sourceWheel.suspensionMinLength;
        wheel.suspensionMaxLength = sourceWheel.suspensionMaxLength;
        wheel.steerable = sourceWheel.steerable;
        wheel.maxSteerAngle = sourceWheel.maxSteerAngle;
        wheel.brakeTorque = sourceWheel.brakeTorque;
        wheel.handbrakeTorque = sourceWheel.handbrakeTorque;
        wheel.suspensionFrequency = sourceWheel.suspensionFrequency;
        wheel.suspensionDamping = sourceWheel.suspensionDamping;
        wheel.tireFriction = sourceWheel.tireFriction;
        config.wheels.push_back(wheel);
    }
    return config;
}

std::size_t ragdollHash(const RagdollConfig& config) noexcept {
    std::size_t seed = 0;
    hashCombine(seed, config.bones.size());
    hashCombine(seed, config.layer);
    hashCombine(seed, config.mask);
    hashCombine(seed, config.useGravity);
    for (const RagdollBone& bone : config.bones) {
        hashCombine(seed, bone.entity.value);
        hashCombine(seed, bone.parent.value);
        hashCombine(seed, std::hash<float>{}(bone.anchor.x));
        hashCombine(seed, std::hash<float>{}(bone.anchor.y));
        hashCombine(seed, std::hash<float>{}(bone.anchor.z));
        hashCombine(seed, std::hash<float>{}(bone.radius));
        hashCombine(seed, std::hash<float>{}(bone.halfHeight));
        hashCombine(seed, std::hash<float>{}(bone.mass));
    }
    return seed;
}

RagdollConfig makeRagdollConfig(const hbn::Ragdoll& source) noexcept {
    RagdollConfig config;
    config.layer = source.layer;
    config.mask = source.mask;
    config.useGravity = source.useGravity;
    config.bones.reserve(source.bones.size());
    for (const hbn::RagdollBone& sourceBone : source.bones) {
        RagdollBone bone;
        bone.entity = sourceBone.entity;
        bone.parent = sourceBone.parent;
        bone.anchor = sourceBone.anchor;
        bone.radius = sourceBone.radius;
        bone.halfHeight = sourceBone.halfHeight;
        bone.mass = sourceBone.mass;
        config.bones.push_back(bone);
    }
    return config;
}

JointConfig makeJointConfig(const hbn::Joint& source) noexcept {
    JointConfig config;
    switch (source.kind) {
    case hbn::JointKind::Fixed:
        config.type = JointType::Fixed;
        break;
    case hbn::JointKind::Hinge:
        config.type = JointType::Hinge;
        break;
    case hbn::JointKind::Distance:
        config.type = JointType::Distance;
        break;
    }
    config.anchorA = source.anchorA;
    config.anchorB = source.anchorB;
    config.axis = source.axis;
    config.minDistance = source.minDistance;
    config.maxDistance = source.maxDistance;
    config.minAngle = source.minAngle;
    config.maxAngle = source.maxAngle;
    return config;
}

bool syncBodies(World& world, const float deltaSeconds, PhysicsWorld::Impl& impl,
                std::string* error) {
    entt::registry& registry = world.registry();
    std::unordered_set<entt::entity> seen;
    const auto view = registry.view<LocalTransform>();
    seen.reserve(static_cast<std::size_t>(registry.storage<LocalTransform>().size()));

    for (const entt::entity entity : view) {
        const Collider* collider = registry.try_get<Collider>(entity);
        const CompoundCollider* compoundCollider =
            registry.try_get<CompoundCollider>(entity);
        const HeightFieldCollider* heightField =
            registry.try_get<HeightFieldCollider>(entity);
        if (collider == nullptr && compoundCollider == nullptr && heightField == nullptr) {
            continue;
        }
        const Disabled* disabled = registry.try_get<Disabled>(entity);
        if (disabled != nullptr && disabled->disabled()) {
            continue;
        }
        if (registry.try_get<CharacterController>(entity) != nullptr) {
            continue;
        }
        const LocalTransform& transform = registry.get<LocalTransform>(entity);
        const RigidBody* body = registry.try_get<RigidBody>(entity);
        const MeshCollision* meshCollision =
            compoundCollider == nullptr && heightField == nullptr
                ? registry.try_get<MeshCollision>(entity)
                : nullptr;
        const Pose local = localPose(transform);
        const Pose pose = worldPose(registry, entity);
        const std::size_t hash = bodyHash(collider, compoundCollider, heightField, body,
                                          pose.scale, meshCollision);

        auto found = impl.records.find(entity);
        if (found != impl.records.end() && found->second.hash != hash) {
            removeVehiclesForBody(impl, found->second.id);
            removeJointsForBody(impl, found->second.id);
            destroyBody(impl.bodyInterface, found->second);
            impl.records.erase(found);
            found = impl.records.end();
        }

        if (found == impl.records.end()) {
            BodyRecord record;
            record.hash = hash;
            if (!createBody(world, entity, collider, compoundCollider, heightField, body,
                            pose, &record, impl.bodyInterface, &impl.convexHullFallbacks,
                            error)) {
                return false;
            }
            impl.records.emplace(entity, record);
        } else {
            BodyRecord& record = found->second;
            if (record.motion == JPH::EMotionType::Dynamic) {
                if (!posesEqual(local, record.lastLocal)) {
                    impl.bodyInterface->SetPositionAndRotation(
                        record.id, toJoltR(pose.position), toJolt(pose.rotation),
                        JPH::EActivation::Activate);
                    record.lastWorld = pose;
                    record.lastLocal = local;
                }
            } else if (!posesEqual(pose, record.lastWorld)) {
                if (record.motion == JPH::EMotionType::Kinematic) {
                    impl.bodyInterface->MoveKinematic(record.id, toJoltR(pose.position),
                                                      toJolt(pose.rotation), deltaSeconds);
                } else {
                    impl.bodyInterface->SetPositionAndRotation(
                        record.id, toJoltR(pose.position), toJolt(pose.rotation),
                        JPH::EActivation::DontActivate);
                }
                record.lastWorld = pose;
                record.lastLocal = local;
            }
        }
        seen.insert(entity);
    }

    for (auto it = impl.records.begin(); it != impl.records.end();) {
        if (seen.contains(it->first) && registry.valid(it->first)) {
            ++it;
            continue;
        }
        removeVehiclesForBody(impl, it->second.id);
        removeJointsForBody(impl, it->second.id);
        destroyBody(impl.bodyInterface, it->second);
        it = impl.records.erase(it);
    }
    return true;
}

void applyRigidBodyImpulses(World& world, PhysicsWorld::Impl& impl) {
    entt::registry& registry = world.registry();
    const auto view = registry.view<RigidBodyImpulse>();
    for (const entt::entity entity : view) {
        RigidBodyImpulse& impulse = view.get<RigidBodyImpulse>(entity);
        if (impulse.applied) {
            world.commands().removeComponent<RigidBodyImpulse>(entity);
            continue;
        }
        const auto found = impl.records.find(entity);
        if (found == impl.records.end()) {
            continue;
        }
        if (found->second.motion != JPH::EMotionType::Dynamic ||
            !finite(impulse.value) ||
            (impulse.atWorldPoint && !finite(impulse.worldPoint))) {
            impulse.applied = true;
            world.commands().removeComponent<RigidBodyImpulse>(entity);
            continue;
        }
        if (impulse.atWorldPoint) {
            impl.bodyInterface->AddImpulse(found->second.id, toJolt(impulse.value),
                                           toJoltR(impulse.worldPoint));
        } else {
            impl.bodyInterface->AddImpulse(found->second.id, toJolt(impulse.value));
        }
        impulse.applied = true;
        world.commands().removeComponent<RigidBodyImpulse>(entity);
    }
}
void writeBackBodies(World& world, PhysicsWorld::Impl& impl) {
    entt::registry& registry = world.registry();
    for (auto& [entity, record] : impl.records) {
        if (record.motion != JPH::EMotionType::Dynamic || !registry.valid(entity)) {
            continue;
        }
        JPH::RVec3 position;
        JPH::Quat rotation;
        impl.bodyInterface->GetPositionAndRotation(record.id, position, rotation);
        Pose pose;
        pose.position = fromJolt(position);
        pose.rotation = fromJolt(rotation);
        pose.scale = record.lastWorld.scale;
        writeDynamicPose(registry, entity, pose, record);
    }
}

} // namespace

PhysicsWorld::PhysicsWorld() : impl_(std::make_unique<Impl>()) {}

PhysicsWorld::~PhysicsWorld() = default;

bool PhysicsWorld::initialize(const PhysicsConfig& config, std::string* error) {
    impl_->shutdown();
    if (config.maxBodies == 0 || config.maxBodyPairs == 0 || config.maxContactConstraints == 0) {
        if (error != nullptr) {
            *error = "physics limits must be non-zero";
        }
        return false;
    }

    acquireJolt();
    impl_->runtimeAcquired = true;
    impl_->collisionSteps = std::max(config.collisionSteps, 1U);
    impl_->convexHullFallbacks = 0;
    impl_->gravity = config.gravity;
    impl_->broadPhaseLayers = std::make_unique<JPH::BroadPhaseLayerInterfaceMask>(1);
    impl_->broadPhaseLayers->ConfigureLayer(JPH::BroadPhaseLayer(0), 0xff, 0);
    impl_->broadPhaseFilter =
        std::make_unique<JPH::ObjectVsBroadPhaseLayerFilterMask>(*impl_->broadPhaseLayers);
    impl_->layerFilter = std::make_unique<JPH::ObjectLayerPairFilterMask>();
    impl_->tempAllocator = std::make_unique<JPH::TempAllocatorImpl>(
        std::max(config.tempAllocatorBytes, 1024U * 1024U));
    const int workerThreads = config.workerThreads > 0 ? config.workerThreads : -1;
    impl_->jobs = std::make_unique<JPH::JobSystemThreadPool>(2048, 8, workerThreads);
    impl_->system = std::make_unique<JPH::PhysicsSystem>();
    impl_->system->Init(config.maxBodies, 0, config.maxBodyPairs, config.maxContactConstraints,
                        *impl_->broadPhaseLayers, *impl_->broadPhaseFilter, *impl_->layerFilter);
    impl_->system->SetGravity(toJolt(config.gravity));
    impl_->system->SetContactListener(impl_.get());
    impl_->bodyInterface = &impl_->system->GetBodyInterface();
    impl_->initialized = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void PhysicsWorld::shutdown() noexcept { impl_->shutdown(); }

bool PhysicsWorld::initialized() const noexcept { return impl_->initialized; }

bool PhysicsWorld::step(World& world, const float deltaSeconds, std::string* error) {
    if (!impl_->initialized) {
        if (error != nullptr) {
            *error = "physics world is not initialized";
        }
        return false;
    }
    if (!std::isfinite(deltaSeconds) || deltaSeconds <= 0.0F) {
        if (error != nullptr) {
            *error = "physics delta time must be positive";
        }
        return false;
    }
    {
        std::lock_guard lock(impl_->contactMutex);
        impl_->collectedContacts.clear();
        impl_->contacts.clear();
    }
    if (!syncBodies(world, deltaSeconds, *impl_, error)) {
        return false;
    }
    applyRigidBodyImpulses(world, *impl_);
    if (!syncCharacters(world, *impl_, error)) {
        return false;
    }
    if (!syncJoints(world, error)) {
        return false;
    }
    if (!syncVehicles(world, error)) {
        return false;
    }
    if (!syncRagdolls(world, error)) {
        return false;
    }

    const JPH::EPhysicsUpdateError result =
        impl_->system->Update(deltaSeconds, static_cast<int>(impl_->collisionSteps),
                              impl_->tempAllocator.get(), impl_->jobs.get());
    if (result != JPH::EPhysicsUpdateError::None) {
        if (error != nullptr) {
            *error = "Jolt physics update failed with error flags " +
                     std::to_string(static_cast<std::uint32_t>(result));
        }
        return false;
    }

    writeBackBodies(world, *impl_);
    for (auto& [key, record] : impl_->characters) {
        if (!record.fromWorld) {
            continue;
        }
        const entt::entity entity = world.lookup(PersistentId(key));
        if (entity == entt::null || !world.registry().valid(entity)) {
            continue;
        }
        CharacterController* controller =
            world.registry().try_get<CharacterController>(entity);
        if (controller == nullptr) {
            continue;
        }
        Vec3 desiredVelocity = controller->velocity;
        if (controller->hasRootMotion) {
            desiredVelocity.x += controller->rootMotionTranslation.x / deltaSeconds;
            desiredVelocity.z += controller->rootMotionTranslation.z / deltaSeconds;
            if (!controller->useGravity) {
                desiredVelocity.y += controller->rootMotionTranslation.y / deltaSeconds;
            }
            const Quat rotation = normalize(multiply(
                fromJolt(record.character->GetRotation()), controller->rootMotionRotation));
            record.character->SetRotation(toJolt(rotation));
            controller->rootMotionTranslation = {};
            controller->rootMotionRotation = Quat::identity();
            controller->hasRootMotion = false;
        }
        CharacterState state;
        if (!moveCharacter(PersistentId(key), desiredVelocity, deltaSeconds, &state, error)) {
            return false;
        }
        writeCharacterPose(world.registry(), entity, state.position, state.rotation);
        record.lastWorld.position = state.position;
        record.lastWorld.rotation = state.rotation;
    }
    {
        std::lock_guard lock(impl_->contactMutex);
        impl_->contacts = impl_->collectedContacts;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool PhysicsWorld::raycast(const Vec3 origin, const Vec3 direction, const float maxDistance,
                           const std::uint32_t layerMask, const PersistentId ignore,
                           PhysicsRaycastHit* hit) const {
    if (!impl_->initialized || hit == nullptr || maxDistance <= 0.0F) {
        return false;
    }
    const float length = std::sqrt(direction.x * direction.x + direction.y * direction.y +
                                   direction.z * direction.z);
    if (!std::isfinite(length) || length <= 1.0e-6F) {
        return false;
    }
    const Vec3 normalized{direction.x / length, direction.y / length, direction.z / length};
    const JPH::RRayCast ray(toJoltR(origin), toJolt(normalized) * maxDistance);

    JPH::BodyID ignored{};
    if (ignore.valid()) {
        for (const auto& [entity, record] : impl_->records) {
            (void)entity;
            if (impl_->bodyInterface->GetUserData(record.id) == ignore.value) {
                ignored = record.id;
                break;
            }
        }
    }
    const QueryBodyFilter filter(impl_->bodyInterface, layerMask, ignored);
    JPH::RayCastSettings settings;
    settings.SetBackFaceMode(JPH::EBackFaceMode::CollideWithBackFaces);
    JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> collector;
    impl_->system->GetNarrowPhaseQuery().CastRay(ray, settings, collector, {}, {}, filter);
    if (!collector.HadHit()) {
        return false;
    }
    const JPH::RayCastResult& result = collector.mHit;
    hit->target = PersistentId(impl_->bodyInterface->GetUserData(result.mBodyID));
    hit->distance = result.mFraction * maxDistance;
    hit->point = Vec3{origin.x + normalized.x * hit->distance,
                      origin.y + normalized.y * hit->distance,
                      origin.z + normalized.z * hit->distance};
    hit->normal = fromJolt(impl_->bodyInterface->GetTransformedShape(result.mBodyID)
                               .GetWorldSpaceSurfaceNormal(result.mSubShapeID2,
                                                          toJoltR(hit->point)));
    return true;
}

bool PhysicsWorld::addForce(const PersistentId target, const Vec3 force) {
    const JPH::BodyID id = impl_->findBody(target);
    if (!impl_->isDynamic(id) || !finite(force)) {
        return false;
    }
    impl_->bodyInterface->AddForce(id, toJolt(force));
    return true;
}

bool PhysicsWorld::addForce(const PersistentId target, const Vec3 force, const Vec3 worldPoint) {
    const JPH::BodyID id = impl_->findBody(target);
    if (!impl_->isDynamic(id) || !finite(force) || !finite(worldPoint)) {
        return false;
    }
    impl_->bodyInterface->AddForce(id, toJolt(force), toJoltR(worldPoint));
    return true;
}

bool PhysicsWorld::addTorque(const PersistentId target, const Vec3 torque) {
    const JPH::BodyID id = impl_->findBody(target);
    if (!impl_->isDynamic(id) || !finite(torque)) {
        return false;
    }
    impl_->bodyInterface->AddTorque(id, toJolt(torque));
    return true;
}

bool PhysicsWorld::addImpulse(const PersistentId target, const Vec3 impulse) {
    const JPH::BodyID id = impl_->findBody(target);
    if (!impl_->isDynamic(id) || !finite(impulse)) {
        return false;
    }
    impl_->bodyInterface->AddImpulse(id, toJolt(impulse));
    return true;
}

bool PhysicsWorld::addImpulse(const PersistentId target, const Vec3 impulse,
                              const Vec3 worldPoint) {
    const JPH::BodyID id = impl_->findBody(target);
    if (!impl_->isDynamic(id) || !finite(impulse) || !finite(worldPoint)) {
        return false;
    }
    impl_->bodyInterface->AddImpulse(id, toJolt(impulse), toJoltR(worldPoint));
    return true;
}

bool PhysicsWorld::addAngularImpulse(const PersistentId target, const Vec3 impulse) {
    const JPH::BodyID id = impl_->findBody(target);
    if (!impl_->isDynamic(id) || !finite(impulse)) {
        return false;
    }
    impl_->bodyInterface->AddAngularImpulse(id, toJolt(impulse));
    return true;
}

bool PhysicsWorld::setLinearVelocity(const PersistentId target, const Vec3 velocity) {
    const JPH::BodyID id = impl_->findBody(target);
    if (!impl_->isDynamic(id) || !finite(velocity)) {
        return false;
    }
    impl_->bodyInterface->SetLinearVelocity(id, toJolt(velocity));
    impl_->bodyInterface->ActivateBody(id);
    return true;
}

bool PhysicsWorld::setAngularVelocity(const PersistentId target, const Vec3 velocity) {
    const JPH::BodyID id = impl_->findBody(target);
    if (!impl_->isDynamic(id) || !finite(velocity)) {
        return false;
    }
    impl_->bodyInterface->SetAngularVelocity(id, toJolt(velocity));
    impl_->bodyInterface->ActivateBody(id);
    return true;
}

Vec3 PhysicsWorld::linearVelocity(const PersistentId target) const {
    Vec3 velocity;
    return tryLinearVelocity(target, velocity) ? velocity : Vec3{};
}

Vec3 PhysicsWorld::angularVelocity(const PersistentId target) const {
    Vec3 velocity;
    return tryAngularVelocity(target, velocity) ? velocity : Vec3{};
}

bool PhysicsWorld::tryLinearVelocity(const PersistentId target, Vec3& velocity) const {
    const JPH::BodyID id = impl_->findBody(target);
    if (!impl_->isDynamic(id)) {
        return false;
    }
    velocity = fromJolt(impl_->bodyInterface->GetLinearVelocity(id));
    return true;
}

bool PhysicsWorld::tryAngularVelocity(const PersistentId target, Vec3& velocity) const {
    const JPH::BodyID id = impl_->findBody(target);
    if (!impl_->isDynamic(id)) {
        return false;
    }
    velocity = fromJolt(impl_->bodyInterface->GetAngularVelocity(id));
    return true;
}

bool PhysicsWorld::createCharacter(const PersistentId target, const Vec3 position,
                                   const Quat rotation, const CharacterConfig& config,
                                   std::string* error) {
    if (!impl_->initialized || impl_->system == nullptr) {
        if (error != nullptr) {
            *error = "physics world is not initialized";
        }
        return false;
    }
    if (!target.valid()) {
        if (error != nullptr) {
            *error = "character target is invalid";
        }
        return false;
    }
    if (impl_->characters.contains(target.value)) {
        if (error != nullptr) {
            *error = "character already exists";
        }
        return false;
    }
    if (!finite(position) || !finite(config.radius) || !finite(config.height) ||
        !finite(config.mass) || !finite(config.maxStrength) || !finite(config.maxSlopeAngle)) {
        if (error != nullptr) {
            *error = "character configuration contains non-finite values";
        }
        return false;
    }

    CharacterRecord record;
    if (!createCharacterForRecord(target, position, rotation, config, impl_->system.get(),
                                  &record, error)) {
        return false;
    }
    impl_->characters.emplace(target.value, std::move(record));
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool PhysicsWorld::moveCharacter(const PersistentId target, const Vec3 desiredVelocity,
                                 const float deltaSeconds, CharacterState* state,
                                 std::string* error) {
    if (!impl_->initialized) {
        if (error != nullptr) {
            *error = "physics world is not initialized";
        }
        return false;
    }
    if (!std::isfinite(deltaSeconds) || deltaSeconds <= 0.0F || !finite(desiredVelocity)) {
        if (error != nullptr) {
            *error = "character delta time and velocity must be finite";
        }
        return false;
    }
    const auto found = impl_->characters.find(target.value);
    if (found == impl_->characters.end()) {
        if (error != nullptr) {
            *error = "character not found";
        }
        return false;
    }

    CharacterRecord& record = found->second;
    const Vec3 gravity = record.config.useGravity ? impl_->gravity : Vec3{};
    Vec3 velocity = desiredVelocity;
    if (record.config.useGravity) {
        velocity.y = record.velocity.y + gravity.y * deltaSeconds;
    }
    record.character->SetLinearVelocity(toJolt(velocity));

    JPH::CharacterVirtual::ExtendedUpdateSettings updateSettings;
    JPH::BroadPhaseLayerFilter broadPhaseFilter;
    const CharacterLayerFilter layerFilter(record.config.mask);
    JPH::BodyFilter bodyFilter;
    JPH::ShapeFilter shapeFilter;
    record.character->ExtendedUpdate(deltaSeconds, toJolt(gravity), updateSettings,
                                     broadPhaseFilter, layerFilter, bodyFilter, shapeFilter,
                                     *impl_->tempAllocator);

    record.velocity = fromJolt(record.character->GetLinearVelocity());
    if (record.character->GetGroundState() == JPH::CharacterBase::EGroundState::OnGround &&
        record.velocity.y < 0.0F) {
        record.velocity.y = 0.0F;
    }
    if (state != nullptr) {
        state->position = fromJolt(record.character->GetPosition());
        state->rotation = fromJolt(record.character->GetRotation());
        state->velocity = record.velocity;
        state->groundNormal = fromJolt(record.character->GetGroundNormal());
        state->groundVelocity = fromJolt(record.character->GetGroundVelocity());
        state->grounded =
            record.character->GetGroundState() == JPH::CharacterBase::EGroundState::OnGround;
        state->steepGround = record.character->GetGroundState() ==
                             JPH::CharacterBase::EGroundState::OnSteepGround;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool PhysicsWorld::teleportCharacter(const PersistentId target, const Vec3 position,
                                     const Quat rotation) {
    const auto found = impl_->characters.find(target.value);
    if (!impl_->initialized || found == impl_->characters.end() || !finite(position)) {
        return false;
    }
    found->second.character->SetPosition(toJoltR(position));
    found->second.character->SetRotation(toJolt(normalize(rotation)));
    found->second.character->SetLinearVelocity(JPH::Vec3::sZero());
    found->second.velocity = {};
    return true;
}

bool PhysicsWorld::destroyCharacter(const PersistentId target) {
    if (!impl_->initialized) {
        return false;
    }
    return impl_->characters.erase(target.value) != 0;
}

bool PhysicsWorld::characterState(const PersistentId target, CharacterState& state) const {
    const auto found = impl_->characters.find(target.value);
    if (!impl_->initialized || found == impl_->characters.end()) {
        return false;
    }
    const CharacterRecord& record = found->second;
    state.position = fromJolt(record.character->GetPosition());
    state.rotation = fromJolt(record.character->GetRotation());
    state.velocity = record.velocity;
    state.groundNormal = fromJolt(record.character->GetGroundNormal());
    state.groundVelocity = fromJolt(record.character->GetGroundVelocity());
    state.grounded =
        record.character->GetGroundState() == JPH::CharacterBase::EGroundState::OnGround;
    state.steepGround =
        record.character->GetGroundState() == JPH::CharacterBase::EGroundState::OnSteepGround;
    return true;
}

bool PhysicsWorld::createSoftBody(const PersistentId target, const SoftBodyConfig& config,
                                  std::string* error) {
    if (!impl_->initialized || impl_->system == nullptr || impl_->bodyInterface == nullptr) {
        return fail(error, "physics world is not initialized");
    }
    if (!target.valid()) {
        return fail(error, "soft body target is invalid");
    }
    if (impl_->softBodies.contains(target.value)) {
        return fail(error, "soft body already exists");
    }
    std::string validationError;
    if (!validateSoftBodyConfig(config, &validationError)) {
        return fail(error, validationError);
    }

    JPH::Ref<JPH::SoftBodySharedSettings> settings;
    bool insertedSettings = false;
    if (config.settingsKey.valid()) {
        const auto found = impl_->softBodySettings.find(config.settingsKey);
        if (found != impl_->softBodySettings.end()) {
            settings = found->second;
            ++impl_->softBodySettingsHits;
        } else {
            settings = buildSoftBodySettings(config);
            impl_->softBodySettings.emplace(config.settingsKey, settings);
            insertedSettings = true;
        }
    } else {
        settings = buildSoftBodySettings(config);
    }
    JPH::SoftBodyCreationSettings creation(
        settings.GetPtr(), toJoltR(config.position), toJolt(normalize(config.rotation)),
        toObjectLayer(config.layer, config.mask));
    creation.mUserData = target.value;
    creation.mNumIterations = config.iterations;
    creation.mFriction = config.friction;
    creation.mRestitution = config.restitution;
    creation.mPressure = config.pressure;
    creation.mGravityFactor = config.gravityFactor;
    creation.mVertexRadius = config.vertexRadius;
    creation.mFacesDoubleSided = config.doubleSided;

    const JPH::BodyID id =
        impl_->bodyInterface->CreateAndAddSoftBody(creation, JPH::EActivation::Activate);
    if (id.IsInvalid()) {
        if (insertedSettings) {
            impl_->softBodySettings.erase(config.settingsKey);
        }
        return fail(error, "failed to create soft body");
    }
    impl_->softBodies.emplace(target.value, SoftBodyRecord{id, settings});
    return true;
}

bool PhysicsWorld::destroySoftBody(const PersistentId target) {
    if (!impl_->initialized || impl_->bodyInterface == nullptr) {
        return false;
    }
    const auto found = impl_->softBodies.find(target.value);
    if (found == impl_->softBodies.end()) {
        return false;
    }
    if (!found->second.id.IsInvalid()) {
        if (impl_->bodyInterface->IsAdded(found->second.id)) {
            impl_->bodyInterface->RemoveBody(found->second.id);
        }
        impl_->bodyInterface->DestroyBody(found->second.id);
    }
    impl_->softBodies.erase(found);
    return true;
}

bool PhysicsWorld::hasSoftBody(const PersistentId target) const {
    return impl_->initialized && target.valid() && impl_->softBodies.contains(target.value);
}

bool PhysicsWorld::softBodyVertices(const PersistentId target, std::vector<Vec3>& out) const {
    out.clear();
    if (!impl_->initialized || impl_->system == nullptr || !target.valid()) {
        return false;
    }
    const auto found = impl_->softBodies.find(target.value);
    if (found == impl_->softBodies.end()) {
        return false;
    }
    JPH::Body* body = impl_->system->GetBodyLockInterface().TryGetBody(found->second.id);
    if (body == nullptr || !body->IsSoftBody() || body->GetMotionProperties() == nullptr) {
        return false;
    }
    const auto* motion =
        static_cast<const JPH::SoftBodyMotionProperties*>(body->GetMotionProperties());
    const auto& vertices = motion->GetVertices();
    out.resize(vertices.size());
    const JPH::RMat44 transform = body->GetCenterOfMassTransform();
    for (std::size_t index = 0; index < vertices.size(); ++index) {
        const JPH::RVec3 position = transform * vertices[index].mPosition;
        out[index] = fromJolt(position);
    }
    return true;
}

bool PhysicsWorld::softBodyNormals(const PersistentId target, std::vector<Vec3>& out) const {
    out.clear();
    std::vector<Vec3> positions;
    if (!softBodyVertices(target, positions)) {
        return false;
    }
    if (!impl_->initialized || impl_->system == nullptr) {
        return false;
    }
    const auto found = impl_->softBodies.find(target.value);
    if (found == impl_->softBodies.end()) {
        return false;
    }
    JPH::Body* body = impl_->system->GetBodyLockInterface().TryGetBody(found->second.id);
    if (body == nullptr || body->GetMotionProperties() == nullptr) {
        return false;
    }
    const auto* motion =
        static_cast<const JPH::SoftBodyMotionProperties*>(body->GetMotionProperties());
    const auto& faces = motion->GetFaces();
    out.assign(positions.size(), Vec3{});
    for (const JPH::SoftBodySharedSettings::Face& face : faces) {
        const std::uint32_t a = face.mVertex[0];
        const std::uint32_t b = face.mVertex[1];
        const std::uint32_t c = face.mVertex[2];
        if (a >= positions.size() || b >= positions.size() || c >= positions.size()) {
            continue;
        }
        const Vec3 normal =
            crossVec3(subVec3(positions[b], positions[a]), subVec3(positions[c], positions[a]));
        const float squared = dotVec3(normal, normal);
        if (squared <= 1.0e-12F) {
            continue;
        }
        const float inverseLength = 1.0F / std::sqrt(squared);
        for (const std::uint32_t index : {a, b, c}) {
            out[index].x += normal.x * inverseLength;
            out[index].y += normal.y * inverseLength;
            out[index].z += normal.z * inverseLength;
        }
    }
    for (Vec3& normal : out) {
        const float squared = dotVec3(normal, normal);
        if (squared > 1.0e-12F) {
            const float inverseLength = 1.0F / std::sqrt(squared);
            normal.x *= inverseLength;
            normal.y *= inverseLength;
            normal.z *= inverseLength;
        } else {
            normal = Vec3{0.0F, 1.0F, 0.0F};
        }
    }
    return true;
}

bool PhysicsWorld::updateSoftBodySkin(const PersistentId target,
                                      const std::span<const Mat4> jointWorldMatrices,
                                      const bool hardSkinAll) {
    if (!impl_->initialized || impl_->system == nullptr || impl_->tempAllocator == nullptr ||
        !target.valid() || jointWorldMatrices.empty() ||
        jointWorldMatrices.size() > std::numeric_limits<JPH::uint>::max()) {
        return false;
    }
    const auto found = impl_->softBodies.find(target.value);
    if (found == impl_->softBodies.end()) {
        return false;
    }
    JPH::Body* body = impl_->system->GetBodyLockInterface().TryGetBody(found->second.id);
    if (body == nullptr || !body->IsSoftBody() || body->GetMotionProperties() == nullptr) {
        return false;
    }
    auto* motion = static_cast<JPH::SoftBodyMotionProperties*>(body->GetMotionProperties());
    const JPH::Mat44 bodyTransform = body->GetCenterOfMassTransform().ToMat44();
    const JPH::Mat44 inverseBody = bodyTransform.InversedRotationTranslation();
    std::vector<JPH::Mat44> relative;
    relative.reserve(jointWorldMatrices.size());
    for (const Mat4& matrix : jointWorldMatrices) {
        relative.push_back(inverseBody * toJolt(matrix));
    }
    motion->SkinVertices(bodyTransform, relative.data(), static_cast<JPH::uint>(relative.size()),
                         hardSkinAll, *impl_->tempAllocator);
    return true;
}

bool PhysicsWorld::createJoint(const PersistentId joint, const PersistentId first,
                               const PersistentId second, const JointConfig& config,
                               std::string* error) {
    if (!impl_->initialized || impl_->system == nullptr) {
        if (error != nullptr) {
            *error = "physics world is not initialized";
        }
        return false;
    }
    if (!joint.valid() || !first.valid() || !second.valid() || first == second) {
        if (error != nullptr) {
            *error = "joint body ids are invalid";
        }
        return false;
    }
    if (impl_->joints.contains(joint.value)) {
        if (error != nullptr) {
            *error = "joint already exists";
        }
        return false;
    }
    if (!finite(config.anchorA) || !finite(config.anchorB) || !finite(config.axis) ||
        !std::isfinite(config.minDistance) || !std::isfinite(config.maxDistance) ||
        !std::isfinite(config.minAngle) || !std::isfinite(config.maxAngle)) {
        if (error != nullptr) {
            *error = "joint configuration contains non-finite values";
        }
        return false;
    }

    const JPH::BodyID firstId = impl_->findBody(first);
    const JPH::BodyID secondId = impl_->findBody(second);
    if (firstId.IsInvalid() || secondId.IsInvalid()) {
        if (error != nullptr) {
            *error = "joint body not found";
        }
        return false;
    }
    JPH::Body* firstBody = impl_->system->GetBodyLockInterface().TryGetBody(firstId);
    JPH::Body* secondBody = impl_->system->GetBodyLockInterface().TryGetBody(secondId);
    if (firstBody == nullptr || secondBody == nullptr) {
        if (error != nullptr) {
            *error = "joint body is not available";
        }
        return false;
    }

    constexpr float kPi = 3.14159265358979323846F;
    JPH::Ref<JPH::Constraint> constraint;
    switch (config.type) {
    case JointType::Fixed: {
        JPH::FixedConstraintSettings settings;
        settings.mSpace = JPH::EConstraintSpace::WorldSpace;
        settings.mAutoDetectPoint = true;
        settings.mUserData = joint.value;
        constraint = new JPH::FixedConstraint(*firstBody, *secondBody, settings);
        break;
    }
    case JointType::Hinge: {
        const JPH::Vec3 axis = toJolt(config.axis);
        if (axis.LengthSq() <= 1.0e-12F) {
            if (error != nullptr) {
                *error = "hinge axis is invalid";
            }
            return false;
        }
        if (config.minAngle < -kPi || config.maxAngle > kPi ||
            config.minAngle > config.maxAngle || config.minAngle > 0.0F ||
            config.maxAngle < 0.0F) {
            if (error != nullptr) {
                *error = "hinge angle limits must straddle zero";
            }
            return false;
        }
        const JPH::Vec3 normalizedAxis = axis.Normalized();
        const JPH::Vec3 normal = std::abs(normalizedAxis.GetY()) > 0.9F
                                     ? JPH::Vec3::sAxisX()
                                     : normalizedAxis.Cross(JPH::Vec3::sAxisY()).Normalized();
        JPH::HingeConstraintSettings settings;
        settings.mSpace = JPH::EConstraintSpace::WorldSpace;
        settings.mPoint1 = toJoltR(config.anchorA);
        settings.mPoint2 = toJoltR(config.anchorB);
        settings.mHingeAxis1 = normalizedAxis;
        settings.mHingeAxis2 = normalizedAxis;
        settings.mNormalAxis1 = normal;
        settings.mNormalAxis2 = normal;
        settings.mLimitsMin = config.minAngle;
        settings.mLimitsMax = config.maxAngle;
        settings.mUserData = joint.value;
        constraint = new JPH::HingeConstraint(*firstBody, *secondBody, settings);
        break;
    }
    case JointType::Distance: {
        if ((config.minDistance >= 0.0F && config.maxDistance >= 0.0F &&
             config.minDistance > config.maxDistance)) {
            if (error != nullptr) {
                *error = "distance limits are invalid";
            }
            return false;
        }
        JPH::DistanceConstraintSettings settings;
        settings.mSpace = JPH::EConstraintSpace::WorldSpace;
        settings.mPoint1 = toJoltR(config.anchorA);
        settings.mPoint2 = toJoltR(config.anchorB);
        settings.mMinDistance = config.minDistance;
        settings.mMaxDistance = config.maxDistance;
        settings.mUserData = joint.value;
        constraint = new JPH::DistanceConstraint(*firstBody, *secondBody, settings);
        break;
    }
    default:
        if (error != nullptr) {
            *error = "unsupported joint type";
        }
        return false;
    }

    impl_->system->AddConstraint(constraint);
    JointRecord record;
    record.constraint = std::move(constraint);
    record.first = firstId;
    record.second = secondId;
    record.config = config;
    record.hash = jointHash(config);
    impl_->joints.emplace(joint.value, std::move(record));
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool PhysicsWorld::destroyJoint(const PersistentId joint) {
    if (!impl_->initialized || impl_->system == nullptr || !joint.valid()) {
        return false;
    }
    const auto found = impl_->joints.find(joint.value);
    if (found == impl_->joints.end()) {
        return false;
    }
    impl_->system->RemoveConstraint(found->second.constraint);
    impl_->joints.erase(found);
    return true;
}

bool PhysicsWorld::hasJoint(const PersistentId joint) const {
    return impl_->initialized && joint.valid() && impl_->joints.contains(joint.value);
}

bool PhysicsWorld::createVehicle(const PersistentId vehicle, const PersistentId chassis,
                                 const VehicleConfig& config, std::string* error) {
    if (!impl_->initialized || impl_->system == nullptr || !vehicle.valid() ||
        !chassis.valid()) {
        if (error != nullptr) {
            *error = "vehicle or chassis id is invalid";
        }
        return false;
    }
    if (impl_->vehicles.contains(vehicle.value)) {
        if (error != nullptr) {
            *error = "vehicle already exists";
        }
        return false;
    }
    if (config.wheels.empty()) {
        if (error != nullptr) {
            *error = "vehicle has no wheels";
        }
        return false;
    }
    const JPH::BodyID chassisId = impl_->findBody(chassis);
    if (chassisId.IsInvalid()) {
        if (error != nullptr) {
            *error = "vehicle chassis body not found";
        }
        return false;
    }
    if (!impl_->isDynamic(chassisId)) {
        if (error != nullptr) {
            *error = "vehicle chassis must be dynamic";
        }
        return false;
    }
    JPH::Body* chassisBody = impl_->system->GetBodyLockInterface().TryGetBody(chassisId);
    if (chassisBody == nullptr) {
        if (error != nullptr) {
            *error = "vehicle chassis body is unavailable";
        }
        return false;
    }
    const JPH::Vec3 up = toJolt(config.up);
    const JPH::Vec3 forward = toJolt(config.forward);
    if (up.LengthSq() <= 1.0e-12F || forward.LengthSq() <= 1.0e-12F ||
        !finite(config.up) || !finite(config.forward) || !finite(config.maxPitchRollAngle) ||
        !finite(config.maxEngineTorque) || !finite(config.engineIdleRPM) ||
        !finite(config.engineMaxRPM) || !finite(config.differentialTorqueSplit) ||
        !finite(config.antiRollBarStiffness)) {
        if (error != nullptr) {
            *error = "vehicle orientation or settings are invalid";
        }
        return false;
    }
    if (config.engineIdleRPM < 0.0F || config.engineMaxRPM <= config.engineIdleRPM ||
        config.differentialTorqueSplit < 0.0F || config.differentialTorqueSplit > 1.0F ||
        config.antiRollBarStiffness < 0.0F) {
        if (error != nullptr) {
            *error = "vehicle engine or drivetrain settings are invalid";
        }
        return false;
    }
    for (const VehicleTorquePoint& point : config.engineTorqueCurve) {
        if (!std::isfinite(point.rpm) || !std::isfinite(point.torqueRatio) ||
            point.rpm < 0.0F || point.rpm > config.engineMaxRPM ||
            point.torqueRatio < 0.0F) {
            if (error != nullptr) {
                *error = "vehicle torque curve is invalid";
            }
            return false;
        }
    }
    for (const VehicleWheelConfig& wheel : config.wheels) {
        if (!finite(wheel.position) || !std::isfinite(wheel.radius) ||
            !std::isfinite(wheel.width) || !std::isfinite(wheel.suspensionMinLength) ||
            !std::isfinite(wheel.suspensionMaxLength) || !(wheel.radius > 0.0F) ||
            !(wheel.width > 0.0F) || wheel.suspensionMinLength < 0.0F ||
            wheel.suspensionMaxLength < wheel.suspensionMinLength ||
            !std::isfinite(wheel.maxSteerAngle) || wheel.maxSteerAngle < 0.0F ||
            wheel.maxSteerAngle > 90.0F || !std::isfinite(wheel.brakeTorque) ||
            wheel.brakeTorque < 0.0F || !std::isfinite(wheel.handbrakeTorque) ||
            wheel.handbrakeTorque < 0.0F || !std::isfinite(wheel.suspensionFrequency) ||
            !(wheel.suspensionFrequency > 0.0F) ||
            !std::isfinite(wheel.suspensionDamping) || wheel.suspensionDamping < 0.0F ||
            !std::isfinite(wheel.tireFriction) || wheel.tireFriction < 0.0F) {
            if (error != nullptr) {
                *error = "vehicle wheel settings are invalid";
            }
            return false;
        }
    }

    JPH::VehicleConstraintSettings settings;
    settings.mUp = up.Normalized();
    settings.mForward = forward.Normalized();
    settings.mMaxPitchRollAngle = config.maxPitchRollAngle;
    settings.mWheels.reserve(config.wheels.size());
    for (const VehicleWheelConfig& wheelConfig : config.wheels) {
        JPH::Ref<JPH::WheelSettings> wheel = new JPH::WheelSettingsWV();
        auto* wheelWV = static_cast<JPH::WheelSettingsWV*>(wheel.GetPtr());
        wheelWV->mPosition = toJolt(wheelConfig.position);
        wheelWV->mRadius = wheelConfig.radius;
        wheelWV->mWidth = wheelConfig.width;
        wheelWV->mSuspensionMinLength = wheelConfig.suspensionMinLength;
        wheelWV->mSuspensionMaxLength = wheelConfig.suspensionMaxLength;
        wheelWV->mSuspensionSpring = JPH::SpringSettings(
            JPH::ESpringMode::FrequencyAndDamping, wheelConfig.suspensionFrequency,
            wheelConfig.suspensionDamping);
        wheelWV->mMaxSteerAngle =
            wheelConfig.steerable ? JPH::DegreesToRadians(wheelConfig.maxSteerAngle) : 0.0F;
        wheelWV->mMaxBrakeTorque = wheelConfig.brakeTorque;
        wheelWV->mMaxHandBrakeTorque = wheelConfig.handbrakeTorque;
        wheelWV->mLongitudinalFriction.Clear();
        wheelWV->mLongitudinalFriction.AddPoint(0.0F, wheelConfig.tireFriction);
        wheelWV->mLongitudinalFriction.AddPoint(1.0F, wheelConfig.tireFriction);
        wheelWV->mLateralFriction.Clear();
        wheelWV->mLateralFriction.AddPoint(0.0F, wheelConfig.tireFriction);
        wheelWV->mLateralFriction.AddPoint(90.0F, wheelConfig.tireFriction);
        settings.mWheels.push_back(wheel);
    }

    JPH::Ref<JPH::VehicleControllerSettings> controller =
        new JPH::WheeledVehicleControllerSettings();
    auto* wheeled = static_cast<JPH::WheeledVehicleControllerSettings*>(controller.GetPtr());
    wheeled->mEngine.mMaxTorque = config.maxEngineTorque;
    wheeled->mEngine.mMinRPM = config.engineIdleRPM;
    wheeled->mEngine.mMaxRPM = config.engineMaxRPM;
    if (!config.engineTorqueCurve.empty()) {
        wheeled->mEngine.mNormalizedTorque.Clear();
        for (const VehicleTorquePoint& point : config.engineTorqueCurve) {
            wheeled->mEngine.mNormalizedTorque.AddPoint(
                std::clamp(point.rpm / config.engineMaxRPM, 0.0F, 1.0F), point.torqueRatio);
        }
        wheeled->mEngine.mNormalizedTorque.Sort();
    }
    const std::size_t pairCount = (config.wheels.size() + 1U) / 2U;
    for (std::size_t left = 0; left < config.wheels.size(); left += 2U) {
        JPH::VehicleDifferentialSettings differential;
        differential.mLeftWheel = static_cast<int>(left);
        differential.mRightWheel = left + 1U < config.wheels.size()
                                       ? static_cast<int>(left + 1U)
                                       : -1;
        differential.mEngineTorqueRatio =
            pairCount == 0 ? 1.0F : 1.0F / static_cast<float>(pairCount);
        differential.mLeftRightSplit = config.differentialTorqueSplit;
        wheeled->mDifferentials.push_back(differential);
        if (config.antiRollBarStiffness > 0.0F && differential.mRightWheel >= 0) {
            JPH::VehicleAntiRollBar antiRollBar;
            antiRollBar.mLeftWheel = differential.mLeftWheel;
            antiRollBar.mRightWheel = differential.mRightWheel;
            antiRollBar.mStiffness = config.antiRollBarStiffness;
            settings.mAntiRollBars.push_back(antiRollBar);
        }
    }
    settings.mController = controller;

    JPH::Ref<JPH::VehicleCollisionTester> tester = new JPH::VehicleCollisionTesterRay(
        chassisBody->GetObjectLayer(), settings.mUp, JPH::DegreesToRadians(80.0F));
    JPH::Ref<JPH::VehicleConstraint> constraint =
        new JPH::VehicleConstraint(*chassisBody, settings);
    constraint->SetVehicleCollisionTester(tester);
    impl_->system->AddConstraint(constraint.GetPtr());
    impl_->system->AddStepListener(constraint.GetPtr());

    VehicleRecord record;
    record.constraint = std::move(constraint);
    record.tester = tester;
    record.chassis = chassisId;
    impl_->vehicles.emplace(vehicle.value, std::move(record));
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool PhysicsWorld::destroyVehicle(const PersistentId vehicle) {
    if (!impl_->initialized || impl_->system == nullptr || !vehicle.valid()) {
        return false;
    }
    const auto found = impl_->vehicles.find(vehicle.value);
    if (found == impl_->vehicles.end()) {
        return false;
    }
    impl_->system->RemoveStepListener(found->second.constraint.GetPtr());
    impl_->system->RemoveConstraint(found->second.constraint.GetPtr());
    impl_->vehicles.erase(found);
    return true;
}

bool PhysicsWorld::hasVehicle(const PersistentId vehicle) const {
    return impl_->initialized && vehicle.valid() && impl_->vehicles.contains(vehicle.value);
}

bool PhysicsWorld::setVehicleInput(const PersistentId vehicle, const float forward,
                                   const float right, const float brake, const bool handbrake) {
    if (!impl_->initialized || !vehicle.valid() || !std::isfinite(forward) ||
        !std::isfinite(right) || !std::isfinite(brake)) {
        return false;
    }
    const auto found = impl_->vehicles.find(vehicle.value);
    if (found == impl_->vehicles.end()) {
        return false;
    }
    auto* controller =
        static_cast<JPH::WheeledVehicleController*>(found->second.constraint->GetController());
    if (controller == nullptr) {
        return false;
    }
    controller->SetDriverInput(std::clamp(forward, -1.0F, 1.0F),
                               std::clamp(right, -1.0F, 1.0F),
                               std::clamp(brake, 0.0F, 1.0F), handbrake ? 1.0F : 0.0F);
    return true;
}

bool PhysicsWorld::syncVehicles(World& world, std::string* error) {
    entt::registry& registry = world.registry();
    std::unordered_set<std::uint64_t> seen;
    const auto view = registry.view<hbn::WheeledVehicle>();
    for (const entt::entity entity : view) {
        const Disabled* disabled = registry.try_get<Disabled>(entity);
        if (disabled != nullptr && disabled->disabled()) {
            continue;
        }
        const PersistentId id = world.persistentId(entity);
        const hbn::WheeledVehicle& source = view.get<hbn::WheeledVehicle>(entity);
        if (!id.valid() || !source.chassis.valid() || id == source.chassis) {
            continue;
        }
        const JPH::BodyID chassisId = impl_->findBody(source.chassis);
        if (chassisId.IsInvalid()) {
            continue;
        }
        const VehicleConfig config = makeVehicleConfig(source);
        const std::size_t hash = vehicleHash(config);
        auto found = impl_->vehicles.find(id.value);
        if (found != impl_->vehicles.end() && !found->second.fromWorld) {
            continue;
        }
        if (found != impl_->vehicles.end() && found->second.hash == hash &&
            found->second.chassis == chassisId) {
            seen.insert(id.value);
            continue;
        }
        if (found != impl_->vehicles.end()) {
            impl_->system->RemoveStepListener(found->second.constraint.GetPtr());
            impl_->system->RemoveConstraint(found->second.constraint.GetPtr());
            impl_->vehicles.erase(found);
        }
        std::string vehicleError;
        if (!createVehicle(id, source.chassis, config, &vehicleError)) {
            if (!vehicleError.empty() && error != nullptr) {
                *error = vehicleError;
            }
            return false;
        }
        found = impl_->vehicles.find(id.value);
        if (found != impl_->vehicles.end()) {
            found->second.hash = hash;
            found->second.fromWorld = true;
            seen.insert(id.value);
        }
    }

    for (auto it = impl_->vehicles.begin(); it != impl_->vehicles.end();) {
        if (it->second.fromWorld && !seen.contains(it->first)) {
            impl_->system->RemoveStepListener(it->second.constraint.GetPtr());
            impl_->system->RemoveConstraint(it->second.constraint.GetPtr());
            it = impl_->vehicles.erase(it);
        } else {
            ++it;
        }
    }
    return true;
}

bool PhysicsWorld::syncRagdolls(World& world, std::string* error) {
    entt::registry& registry = world.registry();
    std::unordered_set<std::uint64_t> seen;
    const auto view = registry.view<hbn::Ragdoll>();

    const auto queueDestroy = [&world](const RagdollConfig& config) {
        for (const RagdollBone& bone : config.bones) {
            const entt::entity entity = world.lookup(bone.entity);
            if (entity == entt::null) {
                continue;
            }
            if (bone.parent.valid()) {
                world.commands().removeComponent<hbn::Joint>(entity);
            }
            world.commands().removeComponent<hbn::RigidBody>(entity);
            world.commands().removeComponent<hbn::Collider>(entity);
        }
    };

    for (const entt::entity entity : view) {
        const Disabled* disabled = registry.try_get<Disabled>(entity);
        if (disabled != nullptr && disabled->disabled()) {
            continue;
        }
        const PersistentId id = world.persistentId(entity);
        if (!id.valid()) {
            continue;
        }
        const hbn::Ragdoll& source = view.get<hbn::Ragdoll>(entity);
        auto found = impl_->ragdolls.find(id.value);
        if (source.bones.empty()) {
            if (found != impl_->ragdolls.end()) {
                queueDestroy(found->second.config);
                impl_->ragdolls.erase(found);
            }
            continue;
        }
        if (!source.active) {
            if (found != impl_->ragdolls.end()) {
                queueDestroy(found->second.config);
                impl_->ragdolls.erase(found);
            }
            continue;
        }

        const RagdollConfig config = makeRagdollConfig(source);
        const std::size_t hash = ragdollHash(config);
        if (found == impl_->ragdolls.end()) {
            std::string createError;
            if (!createRagdoll(world, config, &createError)) {
                if (error != nullptr) {
                    *error = createError;
                }
                return false;
            }
            RagdollRecord record;
            record.config = config;
            record.hash = hash;
            impl_->ragdolls.emplace(id.value, std::move(record));
            seen.insert(id.value);
            continue;
        }

        if (found->second.pendingCreate) {
            bool hasPhysicsComponents = false;
            for (const RagdollBone& bone : config.bones) {
                const entt::entity boneEntity = world.lookup(bone.entity);
                if (boneEntity != entt::null &&
                    (registry.try_get<hbn::RigidBody>(boneEntity) != nullptr ||
                     registry.try_get<hbn::Collider>(boneEntity) != nullptr ||
                     registry.try_get<hbn::Joint>(boneEntity) != nullptr)) {
                    hasPhysicsComponents = true;
                    break;
                }
            }
            if (hasPhysicsComponents) {
                seen.insert(id.value);
                continue;
            }
            std::string createError;
            if (!createRagdoll(world, config, &createError)) {
                if (error != nullptr) {
                    *error = createError;
                }
                return false;
            }
            found->second.config = config;
            found->second.hash = hash;
            found->second.pendingCreate = false;
            seen.insert(id.value);
            continue;
        }

        if (found->second.hash == hash) {
            seen.insert(id.value);
            continue;
        }

        queueDestroy(found->second.config);
        found->second.config = config;
        found->second.hash = hash;
        found->second.pendingCreate = true;
        seen.insert(id.value);
    }

    for (auto it = impl_->ragdolls.begin(); it != impl_->ragdolls.end();) {
        if (seen.contains(it->first)) {
            ++it;
            continue;
        }
        queueDestroy(it->second.config);
        it = impl_->ragdolls.erase(it);
    }
    return true;
}

bool PhysicsWorld::syncJoints(World& world, std::string* error) {
    entt::registry& registry = world.registry();
    std::unordered_set<std::uint64_t> seen;
    const auto view = registry.view<hbn::Joint>();
    for (const entt::entity entity : view) {
        const Disabled* disabled = registry.try_get<Disabled>(entity);
        if (disabled != nullptr && disabled->disabled()) {
            continue;
        }
        const PersistentId id = world.persistentId(entity);
        const hbn::Joint& source = view.get<hbn::Joint>(entity);
        if (!id.valid() || !source.connected.valid() || id == source.connected) {
            continue;
        }
        const JPH::BodyID firstId = impl_->findBody(id);
        const JPH::BodyID secondId = impl_->findBody(source.connected);
        if (firstId.IsInvalid() || secondId.IsInvalid()) {
            continue;
        }
        const JointConfig config = makeJointConfig(source);
        const std::size_t hash = jointHash(config);
        auto found = impl_->joints.find(id.value);
        if (found != impl_->joints.end() && !found->second.fromWorld) {
            continue;
        }
        if (found != impl_->joints.end() && found->second.hash == hash &&
            found->second.first == firstId && found->second.second == secondId) {
            seen.insert(id.value);
            continue;
        }
        if (found != impl_->joints.end()) {
            impl_->system->RemoveConstraint(found->second.constraint);
            impl_->joints.erase(found);
        }
        std::string jointError;
        if (!createJoint(id, id, source.connected, config, &jointError)) {
            if (!jointError.empty() && error != nullptr) {
                *error = jointError;
            }
            return false;
        }
        found = impl_->joints.find(id.value);
        if (found != impl_->joints.end()) {
            found->second.fromWorld = true;
            seen.insert(id.value);
        }
    }

    for (auto it = impl_->joints.begin(); it != impl_->joints.end();) {
        if (it->second.fromWorld && !seen.contains(it->first)) {
            impl_->system->RemoveConstraint(it->second.constraint);
            it = impl_->joints.erase(it);
        } else {
            ++it;
        }
    }
    return true;
}

PhysicsStats PhysicsWorld::stats() const noexcept {
    PhysicsStats result;
    if (!impl_->initialized) {
        return result;
    }
    result.bodies = static_cast<std::uint32_t>(impl_->records.size());
    result.characters = static_cast<std::uint32_t>(impl_->characters.size());
    result.joints = static_cast<std::uint32_t>(impl_->joints.size());
    result.vehicles = static_cast<std::uint32_t>(impl_->vehicles.size());
    result.ragdolls = static_cast<std::uint32_t>(impl_->ragdolls.size());
    result.softBodies = static_cast<std::uint32_t>(impl_->softBodies.size());
    result.softBodySharedSettings =
        static_cast<std::uint32_t>(impl_->softBodySettings.size());
    result.softBodySettingsHits = impl_->softBodySettingsHits;
    for (const auto& [key, record] : impl_->softBodies) {
        (void)key;
        if (record.settings != nullptr) {
            result.softBodyVertices +=
                static_cast<std::uint32_t>(record.settings->mVertices.size());
            result.softBodyFaces += static_cast<std::uint32_t>(record.settings->mFaces.size());
        }
    }
    result.convexHullFallbacks = impl_->convexHullFallbacks;
    result.activeBodies = impl_->system->GetNumActiveBodies(JPH::EBodyType::RigidBody);
    for (const auto& [entity, record] : impl_->records) {
        (void)entity;
        switch (record.motion) {
        case JPH::EMotionType::Dynamic:
            ++result.dynamicBodies;
            break;
        case JPH::EMotionType::Kinematic:
            ++result.kinematicBodies;
            break;
        case JPH::EMotionType::Static:
            ++result.staticBodies;
            break;
        }
    }
    return result;
}

namespace {

bool validateRagdoll(const World& world, const RagdollConfig& config, const bool requireUnused,
                     std::string* error) {
    if (config.bones.empty()) {
        if (error != nullptr) {
            *error = "ragdoll has no bones";
        }
        return false;
    }
    std::unordered_set<std::uint64_t> ids;
    ids.reserve(config.bones.size());
    for (const RagdollBone& bone : config.bones) {
        if (!bone.entity.valid() || world.lookup(bone.entity) == entt::null) {
            if (error != nullptr) {
                *error = "ragdoll bone entity is missing";
            }
            return false;
        }
        if (!ids.insert(bone.entity.value).second) {
            if (error != nullptr) {
                *error = "ragdoll bone entity is duplicated";
            }
            return false;
        }
        if (!finite(bone.anchor) || !std::isfinite(bone.radius) ||
            !std::isfinite(bone.halfHeight) || !std::isfinite(bone.mass)) {
            if (error != nullptr) {
                *error = "ragdoll bone contains a non-finite value";
            }
            return false;
        }
        if (!(bone.radius > 0.0F) || bone.halfHeight < 0.0F || !(bone.mass > 0.0F)) {
            if (error != nullptr) {
                *error = "ragdoll bone dimensions or mass is invalid";
            }
            return false;
        }
        const entt::entity entity = world.lookup(bone.entity);
        if (world.registry().try_get<LocalTransform>(entity) == nullptr) {
            if (error != nullptr) {
                *error = "ragdoll bone has no LocalTransform";
            }
            return false;
        }
        if (requireUnused && (world.registry().try_get<RigidBody>(entity) != nullptr ||
                              world.registry().try_get<Collider>(entity) != nullptr ||
                              world.registry().try_get<CompoundCollider>(entity) != nullptr ||
                              world.registry().try_get<hbn::Joint>(entity) != nullptr)) {
            if (error != nullptr) {
                *error = "ragdoll bone already has physics components";
            }
            return false;
        }
    }
    for (const RagdollBone& bone : config.bones) {
        if (bone.parent.valid() && !ids.contains(bone.parent.value)) {
            if (error != nullptr) {
                *error = "ragdoll parent is not a bone in the ragdoll";
            }
            return false;
        }
    }
    return true;
}

} // namespace

bool createRagdoll(World& world, const RagdollConfig& config, std::string* error) {
    if (!validateRagdoll(world, config, true, error)) {
        return false;
    }
    for (const RagdollBone& bone : config.bones) {
        const entt::entity entity = world.lookup(bone.entity);
        hbn::RigidBody body;
        body.motionType = hbn::MotionType::Dynamic;
        body.mass = bone.mass;
        body.useGravity = config.useGravity;
        world.commands().addComponent<hbn::RigidBody>(entity, body);

        hbn::Collider collider;
        collider.shape = hbn::ColliderShape::Capsule;
        collider.size = {bone.radius * 2.0F, (bone.halfHeight + bone.radius) * 2.0F,
                         bone.radius * 2.0F};
        collider.layer = config.layer;
        collider.mask = config.mask;
        world.commands().addComponent<hbn::Collider>(entity, collider);

        if (bone.parent.valid()) {
            hbn::Joint joint;
            joint.connected = bone.parent;
            joint.kind = hbn::JointKind::Distance;
            joint.anchorA = bone.anchor;
            joint.anchorB = bone.anchor;
            joint.minDistance = 0.0F;
            joint.maxDistance = 0.0F;
            world.commands().addComponent<hbn::Joint>(entity, joint);
        }
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool destroyRagdoll(World& world, const RagdollConfig& config, std::string* error) {
    if (!validateRagdoll(world, config, false, error)) {
        return false;
    }
    for (const RagdollBone& bone : config.bones) {
        const entt::entity entity = world.lookup(bone.entity);
        if (bone.parent.valid()) {
            world.commands().removeComponent<hbn::Joint>(entity);
        }
        world.commands().removeComponent<hbn::RigidBody>(entity);
        world.commands().removeComponent<hbn::Collider>(entity);
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

const std::vector<PhysicsContact>& PhysicsWorld::contacts() const noexcept {
    return impl_->contacts;
}

} // namespace hbn::physics
