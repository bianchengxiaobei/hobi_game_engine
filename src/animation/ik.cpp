#include <hbn/animation/ik.hpp>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace hbn::animation {
namespace {

constexpr float kEpsilon = 1.0e-6f;

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

Vec3 ikAdd(const Vec3& lhs, const Vec3& rhs) {
    return Vec3{lhs.x + rhs.x, lhs.y + rhs.y, lhs.z + rhs.z};
}

Vec3 ikSub(const Vec3& lhs, const Vec3& rhs) {
    return Vec3{lhs.x - rhs.x, lhs.y - rhs.y, lhs.z - rhs.z};
}

Vec3 ikScale(const Vec3& value, const float factor) {
    return Vec3{value.x * factor, value.y * factor, value.z * factor};
}

Vec3 ikMultiply(const Vec3& lhs, const Vec3& rhs) {
    return Vec3{lhs.x * rhs.x, lhs.y * rhs.y, lhs.z * rhs.z};
}

float ikDot(const Vec3& lhs, const Vec3& rhs) {
    return lhs.x * rhs.x + lhs.y * rhs.y + lhs.z * rhs.z;
}

Vec3 ikCross(const Vec3& lhs, const Vec3& rhs) {
    return Vec3{lhs.y * rhs.z - lhs.z * rhs.y, lhs.z * rhs.x - lhs.x * rhs.z,
                lhs.x * rhs.y - lhs.y * rhs.x};
}

float ikLengthSquared(const Vec3& value) {
    return ikDot(value, value);
}

float ikLength(const Vec3& value) {
    return std::sqrt(ikLengthSquared(value));
}

Vec3 ikNormalize(const Vec3& value, const Vec3& fallback = Vec3{1.0f, 0.0f, 0.0f}) {
    const float len = ikLength(value);
    return len > kEpsilon ? ikScale(value, 1.0f / len) : fallback;
}

bool finite(const Vec3& value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

Quat ikNormalize(const Quat& value) {
    const float lenSquared = value.x * value.x + value.y * value.y + value.z * value.z +
                             value.w * value.w;
    if (lenSquared <= 1.0e-12f) {
        return Quat::identity();
    }
    const float inverseLength = 1.0f / std::sqrt(lenSquared);
    return Quat{value.x * inverseLength, value.y * inverseLength, value.z * inverseLength,
                value.w * inverseLength};
}

Quat ikMultiply(const Quat& lhs, const Quat& rhs) {
    return Quat{lhs.w * rhs.x + lhs.x * rhs.w + lhs.y * rhs.z - lhs.z * rhs.y,
                lhs.w * rhs.y - lhs.x * rhs.z + lhs.y * rhs.w + lhs.z * rhs.x,
                lhs.w * rhs.z + lhs.x * rhs.y - lhs.y * rhs.x + lhs.z * rhs.w,
                lhs.w * rhs.w - lhs.x * rhs.x - lhs.y * rhs.y - lhs.z * rhs.z};
}

Quat conjugate(const Quat& value) {
    return Quat{-value.x, -value.y, -value.z, value.w};
}

Vec3 rotate(const Quat& rotation, const Vec3& value) {
    const Quat q = ikNormalize(rotation);
    const Vec3 u{q.x, q.y, q.z};
    const Vec3 uv = ikCross(u, value);
    const Vec3 uuv = ikCross(u, uv);
    return ikAdd(value, ikAdd(ikScale(uv, 2.0f * q.w), ikScale(uuv, 2.0f)));
}

Quat ikSlerp(const Quat& from, Quat to, const float weight) {
    float cosine = from.x * to.x + from.y * to.y + from.z * to.z + from.w * to.w;
    if (cosine < 0.0f) {
        to = Quat{-to.x, -to.y, -to.z, -to.w};
        cosine = -cosine;
    }
    if (cosine > 0.9995f) {
        return ikNormalize(Quat{from.x + (to.x - from.x) * weight,
                              from.y + (to.y - from.y) * weight,
                              from.z + (to.z - from.z) * weight,
                              from.w + (to.w - from.w) * weight});
    }
    const float theta = std::acos(std::clamp(cosine, -1.0f, 1.0f));
    const float sine = std::sin(theta);
    if (std::abs(sine) <= kEpsilon) {
        return from;
    }
    const float fromScale = std::sin((1.0f - weight) * theta) / sine;
    const float toScale = std::sin(weight * theta) / sine;
    return Quat{from.x * fromScale + to.x * toScale, from.y * fromScale + to.y * toScale,
                from.z * fromScale + to.z * toScale, from.w * fromScale + to.w * toScale};
}

Quat ikFromToRotation(const Vec3& from, const Vec3& to) {
    const Vec3 normalizedFrom = ikNormalize(from, Vec3{});
    const Vec3 normalizedTo = ikNormalize(to, Vec3{});
    if (ikLengthSquared(normalizedFrom) <= kEpsilon || ikLengthSquared(normalizedTo) <= kEpsilon) {
        return Quat::identity();
    }
    const float cosine = std::clamp(ikDot(normalizedFrom, normalizedTo), -1.0f, 1.0f);
    if (cosine > 1.0f - kEpsilon) {
        return Quat::identity();
    }
    if (cosine < -1.0f + kEpsilon) {
        Vec3 axis = ikCross(normalizedFrom, Vec3{0.0f, 1.0f, 0.0f});
        if (ikLengthSquared(axis) <= kEpsilon) {
            axis = ikCross(normalizedFrom, Vec3{1.0f, 0.0f, 0.0f});
        }
        axis = ikNormalize(axis);
        return Quat{axis.x, axis.y, axis.z, 0.0f};
    }
    const Vec3 axis = ikNormalize(ikCross(normalizedFrom, normalizedTo));
    const float angle = std::acos(cosine);
    const float sine = std::sin(angle * 0.5f);
    return Quat{axis.x * sine, axis.y * sine, axis.z * sine, std::cos(angle * 0.5f)};
}

struct WorldPose {
    std::vector<Vec3> positions;
    std::vector<Quat> rotations;
    std::vector<Vec3> scales;
};

bool buildWorldPose(const Skeleton& skeleton, const Pose& pose, WorldPose& world,
                    std::string* error) {
    if (!skeleton.validate(error)) {
        return false;
    }
    if (!pose.matches(skeleton)) {
        return fail(error, "animation pose does not match the skeleton");
    }
    const std::size_t count = skeleton.bones.size();
    world.positions.resize(count);
    world.rotations.resize(count);
    world.scales.resize(count);
    for (std::size_t index = 0; index < count; ++index) {
        const animation::Pose::Local& local = pose.locals[index];
        const std::int32_t parent = skeleton.bones[index].parent;
        const Quat rotation = ikNormalize(local.rotation);
        if (parent < 0) {
            world.positions[index] = local.translation;
            world.rotations[index] = rotation;
            world.scales[index] = local.scale;
            continue;
        }
        const std::size_t parentIndex = static_cast<std::size_t>(parent);
        world.positions[index] =
            ikAdd(world.positions[parentIndex],
                rotate(world.rotations[parentIndex],
                       ikMultiply(local.translation, world.scales[parentIndex])));
        world.rotations[index] = ikNormalize(ikMultiply(world.rotations[parentIndex], rotation));
        world.scales[index] = ikMultiply(world.scales[parentIndex], local.scale);
    }
    return true;
}

bool setWorldRotation(Pose& pose, const Skeleton& skeleton, WorldPose& world,
                      const std::int32_t bone, const Quat& rotation, std::string* error) {
    animation::Pose::Local& local = pose.locals[static_cast<std::size_t>(bone)];
    const std::int32_t parent = skeleton.bones[static_cast<std::size_t>(bone)].parent;
    const Quat parentRotation =
        parent >= 0 ? world.rotations[static_cast<std::size_t>(parent)] : Quat::identity();
    local.rotation = ikNormalize(ikMultiply(conjugate(parentRotation), ikNormalize(rotation)));
    return buildWorldPose(skeleton, pose, world, error);
}

void blendLocal(animation::Pose::Local& target, const animation::Pose::Local& original,
                const float weight) {
    target.translation = ikAdd(original.translation,
                             ikScale(ikSub(target.translation, original.translation), weight));
    target.rotation = ikSlerp(original.rotation, target.rotation, weight);
    target.scale = ikAdd(original.scale, ikScale(ikSub(target.scale, original.scale), weight));
}

} // namespace

bool solveTwoBoneIK(Pose& pose, const Skeleton& skeleton, const std::int32_t top,
                    const std::int32_t mid, const std::int32_t low, const Vec3 target,
                    const float weight, std::string* error) {
    const float clampedWeight = std::clamp(weight, 0.0f, 1.0f);
    if (!std::isfinite(clampedWeight)) {
        return fail(error, "two-bone IK weight is not finite");
    }
    if (clampedWeight <= 0.0f) {
        return true;
    }
    const std::size_t count = skeleton.bones.size();
    if (top < 0 || mid < 0 || low < 0 || static_cast<std::size_t>(top) >= count ||
        static_cast<std::size_t>(mid) >= count || static_cast<std::size_t>(low) >= count) {
        return fail(error, "two-bone IK bone index is out of range");
    }
    if (skeleton.bones[static_cast<std::size_t>(mid)].parent != top ||
        skeleton.bones[static_cast<std::size_t>(low)].parent != mid) {
        return fail(error, "two-bone IK requires a contiguous top-mid-low chain");
    }
    if (!finite(target)) {
        return fail(error, "two-bone IK target is not finite");
    }

    WorldPose world;
    if (!buildWorldPose(skeleton, pose, world, error)) {
        return false;
    }
    const std::size_t topIndex = static_cast<std::size_t>(top);
    const std::size_t midIndex = static_cast<std::size_t>(mid);
    const std::size_t lowIndex = static_cast<std::size_t>(low);
    const Vec3 a = world.positions[topIndex];
    const Vec3 b = world.positions[midIndex];
    const Vec3 c = world.positions[lowIndex];
    const Vec3 ab = ikSub(b, a);
    const Vec3 bc = ikSub(c, b);
    const Vec3 ac = ikSub(c, a);
    const float upperLength = ikLength(ab);
    const float lowerLength = ikLength(bc);
    if (upperLength <= kEpsilon || lowerLength <= kEpsilon) {
        return fail(error, "two-bone IK chain has a zero-length segment");
    }

    Vec3 toTarget = ikSub(target, a);
    float targetDistance = ikLength(toTarget);
    if (!std::isfinite(targetDistance)) {
        return fail(error, "two-bone IK target is not finite");
    }
    if (targetDistance <= kEpsilon) {
        toTarget = ac;
        targetDistance = ikLength(toTarget);
    }
    const Vec3 targetDirection = ikNormalize(toTarget, ikNormalize(ac));
    const float minReach = std::abs(upperLength - lowerLength);
    const float maxReach = upperLength + lowerLength;
    const float safeMinReach = std::max(minReach, kEpsilon * 10.0f);
    const float clampedDistance = std::clamp(targetDistance, safeMinReach, maxReach);
    const Vec3 clampedTarget = ikAdd(a, ikScale(targetDirection, clampedDistance));
    const Vec3 desiredAt = ikNormalize(ikSub(clampedTarget, a), targetDirection);

    Vec3 bendDirection = ikSub(ab, ikScale(desiredAt, ikDot(ab, desiredAt)));
    if (ikLengthSquared(bendDirection) <= kEpsilon) {
        bendDirection = ikCross(desiredAt, Vec3{0.0f, 1.0f, 0.0f});
    }
    if (ikLengthSquared(bendDirection) <= kEpsilon) {
        bendDirection = ikCross(desiredAt, Vec3{1.0f, 0.0f, 0.0f});
    }
    bendDirection = ikNormalize(bendDirection);

    const float cosine =
        std::clamp((upperLength * upperLength + clampedDistance * clampedDistance -
                    lowerLength * lowerLength) /
                       (2.0f * upperLength * clampedDistance),
                   -1.0f, 1.0f);
    const float sine = std::sqrt(std::max(0.0f, 1.0f - cosine * cosine));
    const Vec3 desiredAB =
        ikAdd(ikScale(desiredAt, upperLength * cosine), ikScale(bendDirection, upperLength * sine));
    const Vec3 desiredB = ikAdd(a, desiredAB);
    const Vec3 desiredBC = ikNormalize(ikSub(clampedTarget, desiredB), desiredAt);

    const animation::Pose::Local originalTop = pose.locals[topIndex];
    const animation::Pose::Local originalMid = pose.locals[midIndex];
    const animation::Pose::Local originalLow = pose.locals[lowIndex];

    const Quat topWorld = ikMultiply(ikFromToRotation(ab, desiredAB), world.rotations[topIndex]);
    if (!setWorldRotation(pose, skeleton, world, top, topWorld, error)) {
        return false;
    }
    const Vec3 rotatedBC = ikSub(world.positions[lowIndex], world.positions[midIndex]);
    const Quat midWorld =
        ikMultiply(ikFromToRotation(rotatedBC, desiredBC), world.rotations[midIndex]);
    if (!setWorldRotation(pose, skeleton, world, mid, midWorld, error)) {
        return false;
    }

    if (clampedWeight < 1.0f) {
        blendLocal(pose.locals[topIndex], originalTop, clampedWeight);
        blendLocal(pose.locals[midIndex], originalMid, clampedWeight);
        blendLocal(pose.locals[lowIndex], originalLow, clampedWeight);
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace hbn::animation