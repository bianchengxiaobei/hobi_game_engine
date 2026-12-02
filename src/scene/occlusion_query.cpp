#include <hbn/scene/occlusion_query.hpp>

#include <hbn/scene/components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace hbn::scene {
namespace {

struct Pose {
    Vec3 position{};
    Quat rotation{};
    Vec3 scale{1.0f, 1.0f, 1.0f};
};

struct Aabb {
    Vec3 min{};
    Vec3 max{};
};

Quat normalize(const Quat value) noexcept {
    const float lengthSquared =
        value.x * value.x + value.y * value.y + value.z * value.z + value.w * value.w;
    if (lengthSquared <= 1.0e-12f) {
        return Quat::identity();
    }
    const float inverse = 1.0f / std::sqrt(lengthSquared);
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

Vec3 rotate(const Quat rotation, const Vec3 value) noexcept {
    const Vec3 q{rotation.x, rotation.y, rotation.z};
    const Vec3 t{2.0f * (q.y * value.z - q.z * value.y), 2.0f * (q.z * value.x - q.x * value.z),
                 2.0f * (q.x * value.y - q.y * value.x)};
    return Vec3{
        value.x + rotation.w * t.x + (q.y * t.z - q.z * t.y),
        value.y + rotation.w * t.y + (q.z * t.x - q.x * t.z),
        value.z + rotation.w * t.z + (q.x * t.y - q.y * t.x),
    };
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

Aabb colliderBounds(const Collider& collider, const Pose& pose) noexcept {
    const float scaleX = std::fabs(pose.scale.x);
    const float scaleY = std::fabs(pose.scale.y);
    const float scaleZ = std::fabs(pose.scale.z);
    const Vec3 centerOffset{collider.center.x * pose.scale.x, collider.center.y * pose.scale.y,
                            collider.center.z * pose.scale.z};
    const Vec3 rotatedCenter = rotate(pose.rotation, centerOffset);
    const Vec3 center{pose.position.x + rotatedCenter.x, pose.position.y + rotatedCenter.y,
                      pose.position.z + rotatedCenter.z};

    if (collider.shape == ColliderShape::Sphere) {
        const float radius = 0.5f * std::max({collider.size.x, collider.size.y, collider.size.z}) *
                             std::max({scaleX, scaleY, scaleZ});
        return Aabb{Vec3{center.x - radius, center.y - radius, center.z - radius},
                    Vec3{center.x + radius, center.y + radius, center.z + radius}};
    }

    if (collider.shape == ColliderShape::Capsule) {
        const float radius =
            0.5f * std::max(collider.size.x, collider.size.z) * std::max(scaleX, scaleZ);
        const float halfHeight = std::max(0.0f, 0.5f * collider.size.y * scaleY - radius);
        const Vec3 axis = rotate(pose.rotation, Vec3{0.0f, halfHeight, 0.0f});
        const Vec3 extents{std::fabs(axis.x) + radius, std::fabs(axis.y) + radius,
                           std::fabs(axis.z) + radius};
        return Aabb{Vec3{center.x - extents.x, center.y - extents.y, center.z - extents.z},
                    Vec3{center.x + extents.x, center.y + extents.y, center.z + extents.z}};
    }

    const Vec3 half{collider.size.x * 0.5f, collider.size.y * 0.5f, collider.size.z * 0.5f};
    const Vec3 axisX = rotate(pose.rotation, Vec3{1.0f, 0.0f, 0.0f});
    const Vec3 axisY = rotate(pose.rotation, Vec3{0.0f, 1.0f, 0.0f});
    const Vec3 axisZ = rotate(pose.rotation, Vec3{0.0f, 0.0f, 1.0f});
    const Vec3 extents{
        std::fabs(axisX.x) * half.x * scaleX + std::fabs(axisY.x) * half.y * scaleY +
            std::fabs(axisZ.x) * half.z * scaleZ,
        std::fabs(axisX.y) * half.x * scaleX + std::fabs(axisY.y) * half.y * scaleY +
            std::fabs(axisZ.y) * half.z * scaleZ,
        std::fabs(axisX.z) * half.x * scaleX + std::fabs(axisY.z) * half.y * scaleY +
            std::fabs(axisZ.z) * half.z * scaleZ,
    };
    return Aabb{Vec3{center.x - extents.x, center.y - extents.y, center.z - extents.z},
                Vec3{center.x + extents.x, center.y + extents.y, center.z + extents.z}};
}

Aabb expand(const Aabb& bounds, const float radius) noexcept {
    return Aabb{Vec3{bounds.min.x - radius, bounds.min.y - radius, bounds.min.z - radius},
                Vec3{bounds.max.x + radius, bounds.max.y + radius, bounds.max.z + radius}};
}

bool intersects(const Aabb& bounds, const Vec3 origin, const Vec3 direction,
                const float maxDistance, float& distance, Vec3& normal) noexcept {
    float near = -std::numeric_limits<float>::infinity();
    float far = std::numeric_limits<float>::infinity();
    int axis = -1;
    bool nearPositive = false;

    const auto update = [&](const float slabOrigin, const float slabDirection, const float slabMin,
                            const float slabMax, const int slabAxis) {
        if (std::fabs(slabDirection) <= 1.0e-8f) {
            return slabOrigin >= slabMin && slabOrigin <= slabMax;
        }
        const float inverse = 1.0f / slabDirection;
        float enter = (slabMin - slabOrigin) * inverse;
        float exit = (slabMax - slabOrigin) * inverse;
        if (enter > exit) {
            std::swap(enter, exit);
        }
        if (enter > near) {
            near = enter;
            axis = slabAxis;
            nearPositive = slabDirection > 0.0f;
        }
        far = std::min(far, exit);
        return near <= far;
    };

    if (!update(origin.x, direction.x, bounds.min.x, bounds.max.x, 0) ||
        !update(origin.y, direction.y, bounds.min.y, bounds.max.y, 1) ||
        !update(origin.z, direction.z, bounds.min.z, bounds.max.z, 2)) {
        return false;
    }
    if (far < 0.0f) {
        return false;
    }

    if (near < 0.0f) {
        distance = far;
        normal = Vec3{-direction.x, -direction.y, -direction.z};
        return distance <= maxDistance;
    }

    distance = near;
    if (distance > maxDistance) {
        return false;
    }
    normal = Vec3{};
    if (axis == 0) {
        normal.x = nearPositive ? -1.0f : 1.0f;
    } else if (axis == 1) {
        normal.y = nearPositive ? -1.0f : 1.0f;
    } else if (axis == 2) {
        normal.z = nearPositive ? -1.0f : 1.0f;
    }
    return true;
}

bool cast(World& world, const Vec3 origin, const Vec3 direction, const float radius,
          const float maxDistance, const std::uint32_t layerMask, const PersistentId ignore,
          camera::CameraOcclusionHit* hit) {
    Vec3 ray = direction;
    const float lengthSquared = ray.x * ray.x + ray.y * ray.y + ray.z * ray.z;
    if (lengthSquared <= 1.0e-12f) {
        return false;
    }
    const float inverseLength = 1.0f / std::sqrt(lengthSquared);
    ray = Vec3{ray.x * inverseLength, ray.y * inverseLength, ray.z * inverseLength};

    float nearest = std::numeric_limits<float>::infinity();
    PersistentId nearestTarget{};
    Vec3 nearestPoint{};
    Vec3 nearestNormal{};
    bool found = false;

    const entt::registry& registry = world.registry();
    for (const auto [entity, collider, id] :
         registry.view<const Collider, const PersistentId>().each()) {
        (void)entity;
        if (collider.trigger || id == ignore || !id.valid()) {
            continue;
        }
        const std::uint32_t layer = 1U << (collider.layer & 31U);
        if ((layerMask & layer) == 0) {
            continue;
        }
        const LocalTransform* transform = registry.try_get<LocalTransform>(entity);
        if (transform == nullptr) {
            continue;
        }
        const Aabb bounds = expand(colliderBounds(collider, worldPose(registry, entity)), radius);
        float distance = 0.0f;
        Vec3 normal{};
        if (!intersects(bounds, origin, ray, maxDistance, distance, normal)) {
            continue;
        }
        if (distance >= nearest) {
            continue;
        }
        nearest = distance;
        nearestTarget = id;
        nearestPoint = Vec3{origin.x + ray.x * distance, origin.y + ray.y * distance,
                            origin.z + ray.z * distance};
        nearestNormal = normal;
        found = true;
    }

    if (!found) {
        return false;
    }
    if (hit != nullptr) {
        hit->target = nearestTarget;
        hit->point = nearestPoint;
        hit->normal = nearestNormal;
        hit->distance = nearest;
    }
    return true;
}

} // namespace

SceneOcclusionQuery::SceneOcclusionQuery(World& world) noexcept : world_(&world) {}

bool SceneOcclusionQuery::raycast(const Vec3 origin, const Vec3 direction, const float maxDistance,
                                  const std::uint32_t layerMask, const PersistentId ignore,
                                  camera::CameraOcclusionHit* hit) const {
    return world_ != nullptr &&
           cast(*world_, origin, direction, 0.0f, maxDistance, layerMask, ignore, hit);
}

bool SceneOcclusionQuery::sphereCast(const Vec3 origin, const Vec3 direction, const float radius,
                                     const float maxDistance, const std::uint32_t layerMask,
                                     const PersistentId ignore,
                                     camera::CameraOcclusionHit* hit) const {
    return world_ != nullptr && cast(*world_, origin, direction, std::max(0.0f, radius),
                                     maxDistance, layerMask, ignore, hit);
}

bool SceneOcclusionQuery::bounds(const PersistentId target, Vec3* min, Vec3* max) const {
    if (world_ == nullptr || !target.valid()) {
        return false;
    }
    const entt::entity entity = world_->lookup(target);
    if (entity == entt::null) {
        return false;
    }
    const Collider* collider = world_->registry().try_get<Collider>(entity);
    if (collider == nullptr || world_->registry().try_get<LocalTransform>(entity) == nullptr) {
        return false;
    }
    const Aabb result = colliderBounds(*collider, worldPose(world_->registry(), entity));
    if (min != nullptr) {
        *min = result.min;
    }
    if (max != nullptr) {
        *max = result.max;
    }
    return true;
}

} // namespace hbn::scene
