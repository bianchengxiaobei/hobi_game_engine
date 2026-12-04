#include <hbn/secondary/spring_bone.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <utility>

namespace hbn::secondary {
namespace {

constexpr float kFixedStep = 1.0F / 60.0F;
constexpr std::uint32_t kMaxSubSteps = 4;
constexpr std::uint32_t kConstraintIterations = 2;
constexpr float kGravity = 9.81F;
constexpr float kEpsilon = 1.0e-6F;
constexpr float kDirectionEpsilon = 1.0e-8F;
constexpr float kTeleportRotationDot = 0.5F;
constexpr float kAnimationPositionEpsilon = 1.0e-4F;
constexpr float kAnimationRotationEpsilon = 1.0e-4F;
constexpr float kAnimationScaleEpsilon = 1.0e-4F;

struct Pose {
    Vec3 position{};
    Quat rotation{};
    Vec3 scale{1.0F, 1.0F, 1.0F};
};

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

Vec3 add(const Vec3 lhs, const Vec3 rhs) noexcept {
    return Vec3{lhs.x + rhs.x, lhs.y + rhs.y, lhs.z + rhs.z};
}

Vec3 subtract(const Vec3 lhs, const Vec3 rhs) noexcept {
    return Vec3{lhs.x - rhs.x, lhs.y - rhs.y, lhs.z - rhs.z};
}

Vec3 multiply(const Vec3 value, const float scalar) noexcept {
    return Vec3{value.x * scalar, value.y * scalar, value.z * scalar};
}

Vec3 divide(const Vec3 value, const Vec3 scale) noexcept {
    return Vec3{
        std::abs(scale.x) > kEpsilon ? value.x / scale.x : value.x,
        std::abs(scale.y) > kEpsilon ? value.y / scale.y : value.y,
        std::abs(scale.z) > kEpsilon ? value.z / scale.z : value.z,
    };
}

Vec3 multiplyComponents(const Vec3 lhs, const Vec3 rhs) noexcept {
    return Vec3{lhs.x * rhs.x, lhs.y * rhs.y, lhs.z * rhs.z};
}

float dotVec(const Vec3 lhs, const Vec3 rhs) noexcept {
    return lhs.x * rhs.x + lhs.y * rhs.y + lhs.z * rhs.z;
}

Vec3 crossVec(const Vec3 lhs, const Vec3 rhs) noexcept {
    return Vec3{lhs.y * rhs.z - lhs.z * rhs.y, lhs.z * rhs.x - lhs.x * rhs.z,
                lhs.x * rhs.y - lhs.y * rhs.x};
}

float lengthSquared(const Vec3 value) noexcept { return dotVec(value, value); }

float lengthVec(const Vec3 value) noexcept { return std::sqrt(lengthSquared(value)); }

Vec3 normalizeOr(const Vec3 value, const Vec3 fallback) noexcept {
    const float squared = lengthSquared(value);
    if (squared <= kDirectionEpsilon) {
        return fallback;
    }
    return multiply(value, 1.0F / std::sqrt(squared));
}

Vec3 lerp(const Vec3 from, const Vec3 to, const float factor) noexcept {
    return add(from, multiply(subtract(to, from), factor));
}

bool finite(const Vec3 value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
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

Quat conjugate(const Quat value) noexcept { return Quat{-value.x, -value.y, -value.z, value.w}; }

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

Vec3 inverseRotate(const Quat rotation, const Vec3 value) noexcept {
    return rotate(conjugate(rotation), value);
}

Quat axisAngle(const Vec3 axis, const float angle) noexcept {
    const float half = 0.5F * angle;
    const float scale = std::sin(half);
    return Quat{axis.x * scale, axis.y * scale, axis.z * scale, std::cos(half)};
}

Quat rotationFromTo(const Vec3 from, const Vec3 to) noexcept {
    const float cosine = std::clamp(dotVec(from, to), -1.0F, 1.0F);
    if (cosine > 1.0F - kEpsilon) {
        return Quat::identity();
    }
    if (cosine < -1.0F + kEpsilon) {
        Vec3 axis = crossVec(from, Vec3{0.0F, 1.0F, 0.0F});
        if (lengthSquared(axis) <= kDirectionEpsilon) {
            axis = crossVec(from, Vec3{1.0F, 0.0F, 0.0F});
        }
        return axisAngle(normalizeOr(axis, Vec3{0.0F, 0.0F, 1.0F}), std::numbers::pi_v<float>);
    }
    return axisAngle(normalizeOr(crossVec(from, to), Vec3{0.0F, 1.0F, 0.0F}), std::acos(cosine));
}

bool finitePose(const Pose& pose) noexcept {
    return finite(pose.position) && finite(pose.scale) && std::isfinite(pose.rotation.x) &&
           std::isfinite(pose.rotation.y) && std::isfinite(pose.rotation.z) &&
           std::isfinite(pose.rotation.w);
}

Pose localPose(const LocalTransform& transform) noexcept {
    return Pose{transform.position, normalizeQuat(transform.rotation), transform.scale};
}

Pose compose(const Pose& parent, const Pose& local) noexcept {
    const Vec3 scaled = multiplyComponents(local.position, parent.scale);
    const Vec3 offset = rotate(parent.rotation, scaled);
    return Pose{
        add(parent.position, offset),
        normalizeQuat(multiplyQuat(parent.rotation, local.rotation)),
        multiplyComponents(parent.scale, local.scale),
    };
}

bool sameRotation(const Quat lhs, const Quat rhs) noexcept {
    const float value = lhs.x * rhs.x + lhs.y * rhs.y + lhs.z * rhs.z + lhs.w * rhs.w;
    return std::abs(value) >= 1.0F - kAnimationRotationEpsilon;
}

bool sameTransform(const LocalTransform& lhs, const LocalTransform& rhs) noexcept {
    const Vec3 positionDelta = subtract(lhs.position, rhs.position);
    const Vec3 scaleDelta = subtract(lhs.scale, rhs.scale);
    return lengthSquared(positionDelta) <= kAnimationPositionEpsilon * kAnimationPositionEpsilon &&
           lengthSquared(scaleDelta) <= kAnimationScaleEpsilon * kAnimationScaleEpsilon &&
           sameRotation(lhs.rotation, rhs.rotation);
}

SpringBoneJointSettings settingAt(const std::span<const SpringBoneJointSettings> settings,
                                  const std::size_t index) {
    if (settings.empty()) {
        return {};
    }
    return settings[std::min(index, settings.size() - 1U)];
}

void closestPointsOnSegments(const Vec3 firstStart, const Vec3 firstEnd, const Vec3 secondStart,
                             const Vec3 secondEnd, Vec3& first, Vec3& second) noexcept {
    const Vec3 firstDirection = subtract(firstEnd, firstStart);
    const Vec3 secondDirection = subtract(secondEnd, secondStart);
    const Vec3 offset = subtract(firstStart, secondStart);
    const float firstSquared = lengthSquared(firstDirection);
    const float secondSquared = lengthSquared(secondDirection);
    const float secondProjection = dotVec(secondDirection, offset);

    float firstT = 0.0F;
    float secondT = 0.0F;
    if (firstSquared <= kDirectionEpsilon && secondSquared <= kDirectionEpsilon) {
        first = firstStart;
        second = secondStart;
        return;
    }
    if (firstSquared <= kDirectionEpsilon) {
        secondT = std::clamp(secondProjection / secondSquared, 0.0F, 1.0F);
    } else {
        const float firstProjection = dotVec(firstDirection, offset);
        if (secondSquared <= kDirectionEpsilon) {
            firstT = std::clamp(-firstProjection / firstSquared, 0.0F, 1.0F);
        } else {
            const float crossProjection = dotVec(firstDirection, secondDirection);
            const float denominator =
                firstSquared * secondSquared - crossProjection * crossProjection;
            if (std::abs(denominator) > kDirectionEpsilon) {
                firstT = std::clamp(
                    (crossProjection * secondProjection - firstProjection * secondSquared) /
                        denominator,
                    0.0F, 1.0F);
            }
            secondT = (crossProjection * firstT + secondProjection) / secondSquared;
            if (secondT < 0.0F) {
                secondT = 0.0F;
                firstT = std::clamp(-firstProjection / firstSquared, 0.0F, 1.0F);
            } else if (secondT > 1.0F) {
                secondT = 1.0F;
                firstT = std::clamp((crossProjection - firstProjection) / firstSquared, 0.0F, 1.0F);
            }
        }
    }
    first = add(firstStart, multiply(firstDirection, firstT));
    second = add(secondStart, multiply(secondDirection, secondT));
}

Vec3 colliderCenter(const SpringBoneColliderState& collider) noexcept {
    return add(collider.position,
               rotate(collider.rotation, multiplyComponents(collider.offset, collider.scale)));
}

Vec3 colliderAxis(const SpringBoneColliderState& collider) noexcept {
    return normalizeOr(rotate(collider.rotation, Vec3{0.0F, 1.0F, 0.0F}), Vec3{0.0F, 1.0F, 0.0F});
}

float colliderRadius(const SpringBoneColliderState& collider) noexcept {
    const float scale = std::max(
        {std::abs(collider.scale.x), std::abs(collider.scale.y), std::abs(collider.scale.z)});
    return std::max(0.0F, collider.radius) * scale;
}

bool applyCollider(const SpringBoneColliderState& collider, const float jointRadius,
                   const Vec3 start, Vec3& current, Vec3& previous) noexcept {
    const float radius = colliderRadius(collider) + std::max(0.0F, jointRadius);
    if (radius <= kEpsilon) {
        return false;
    }

    const Vec3 center = colliderCenter(collider);
    const Vec3 axis = colliderAxis(collider);
    const float halfHeight = 0.5F * std::abs(collider.height) * std::abs(collider.scale.y);
    const Vec3 capsuleStart = add(center, multiply(axis, -halfHeight));
    const Vec3 capsuleEnd = add(center, multiply(axis, halfHeight));

    Vec3 pathPoint{};
    Vec3 colliderPoint{};
    closestPointsOnSegments(start, current, capsuleStart, capsuleEnd, pathPoint, colliderPoint);
    const Vec3 delta = subtract(pathPoint, colliderPoint);
    const float distance = lengthVec(delta);
    if (distance >= radius) {
        return false;
    }

    Vec3 fallback = normalizeOr(subtract(pathPoint, center), Vec3{0.0F, 1.0F, 0.0F});
    if (halfHeight > kEpsilon && lengthSquared(delta) <= kDirectionEpsilon) {
        fallback = crossVec(axis, Vec3{1.0F, 0.0F, 0.0F});
        if (lengthSquared(fallback) <= kDirectionEpsilon) {
            fallback = crossVec(axis, Vec3{0.0F, 0.0F, 1.0F});
        }
    }
    Vec3 normal = normalizeOr(delta, normalizeOr(fallback, Vec3{0.0F, 1.0F, 0.0F}));
    if (!finite(normal)) {
        normal = Vec3{0.0F, 1.0F, 0.0F};
    }
    const Vec3 corrected = add(colliderPoint, multiply(normal, radius));
    const Vec3 velocity = subtract(current, start);
    const Vec3 tangentVelocity = subtract(velocity, multiply(normal, dotVec(velocity, normal)));
    current = corrected;
    previous = subtract(current, tangentVelocity);
    return true;
}

void initialize(const SpringBoneSolveInput& input, const std::span<const LocalTransform> joints,
                SpringBoneSolverState& state) {
    const std::size_t count = joints.size();
    state.previousWorldPositions.resize(count);
    state.currentWorldPositions.resize(count);
    state.substepStartPositions.resize(count);
    state.targetWorldPositions.resize(count);
    state.targetWorldRotations.resize(count);
    state.writtenLocals.assign(joints.begin(), joints.end());

    Pose parent{input.parentPosition, normalizeQuat(input.parentRotation), input.parentScale};
    for (std::size_t index = 0; index < count; ++index) {
        const Pose world = compose(parent, localPose(joints[index]));
        state.targetWorldPositions[index] = world.position;
        state.targetWorldRotations[index] = world.rotation;
        state.previousWorldPositions[index] = world.position;
        state.currentWorldPositions[index] = world.position;
        state.substepStartPositions[index] = world.position;
        parent = world;
    }
    state.lastParentPosition = input.parentPosition;
    state.lastParentRotation = normalizeQuat(input.parentRotation);
    state.initialized = true;
    ++state.resetCount;
}

bool rebuildTarget(const SpringBoneSolveInput& input, const std::span<const LocalTransform> joints,
                   SpringBoneSolverState& state, std::string* error) {
    Pose parent{input.parentPosition, normalizeQuat(input.parentRotation), input.parentScale};
    for (std::size_t index = 0; index < joints.size(); ++index) {
        const Pose world = compose(parent, localPose(joints[index]));
        if (!finitePose(world)) {
            return fail(error, "spring bone target transform is not finite");
        }
        state.targetWorldPositions[index] = world.position;
        state.targetWorldRotations[index] = world.rotation;
        parent = world;
    }
    return true;
}

float chainLength(const SpringBoneSolveInput& input, const SpringBoneSolverState& state) noexcept {
    float result = 0.0F;
    if (state.targetWorldPositions.empty()) {
        return result;
    }
    result += lengthVec(subtract(state.targetWorldPositions.front(), input.parentPosition));
    for (std::size_t index = 1; index < state.targetWorldPositions.size(); ++index) {
        result += lengthVec(
            subtract(state.targetWorldPositions[index], state.targetWorldPositions[index - 1U]));
    }
    return result;
}

void enforceJointConstraint(const SpringBoneJointSettings& settings, const Vec3 currentParent,
                            const Vec3 targetParent, const Vec3 targetPosition, Vec3& position) {
    const Vec3 targetDirection = subtract(targetPosition, targetParent);
    const float targetLength = lengthVec(targetDirection);
    if (targetLength <= kDirectionEpsilon) {
        return;
    }

    const Vec3 baseDirection = multiply(targetDirection, 1.0F / targetLength);
    Vec3 currentDirection = subtract(position, currentParent);
    if (lengthSquared(currentDirection) <= kDirectionEpsilon) {
        currentDirection = baseDirection;
    } else {
        currentDirection = normalizeOr(currentDirection, baseDirection);
    }
    position = add(currentParent, multiply(currentDirection, targetLength));

    const float maxAngle =
        std::clamp(settings.maxAngleDegrees, 0.0F, 180.0F) * (std::numbers::pi_v<float> / 180.0F);
    const float cosine = std::clamp(dotVec(currentDirection, baseDirection), -1.0F, 1.0F);
    const float angle = std::acos(cosine);
    if (angle <= maxAngle + kEpsilon) {
        return;
    }

    Vec3 tangent = subtract(currentDirection, multiply(baseDirection, cosine));
    if (lengthSquared(tangent) <= kDirectionEpsilon) {
        tangent = crossVec(baseDirection, Vec3{0.0F, 1.0F, 0.0F});
        if (lengthSquared(tangent) <= kDirectionEpsilon) {
            tangent = crossVec(baseDirection, Vec3{1.0F, 0.0F, 0.0F});
        }
    }
    tangent = normalizeOr(tangent, Vec3{1.0F, 0.0F, 0.0F});
    const Vec3 limitedDirection =
        add(multiply(baseDirection, std::cos(maxAngle)), multiply(tangent, std::sin(maxAngle)));
    position =
        add(currentParent, multiply(normalizeOr(limitedDirection, baseDirection), targetLength));
}

void enforceConstraints(const SpringBoneSolveInput& input, SpringBoneSolverState& state) {
    std::vector<Vec3>& positions = state.currentWorldPositions;
    for (std::uint32_t iteration = 0; iteration < kConstraintIterations; ++iteration) {
        for (std::size_t index = 0; index < positions.size(); ++index) {
            const SpringBoneJointSettings settings = settingAt(input.settings, index);
            const Vec3 targetParent =
                index == 0 ? input.parentPosition : state.targetWorldPositions[index - 1U];
            const Vec3 currentParent = index == 0 ? input.parentPosition : positions[index - 1U];
            enforceJointConstraint(settings, currentParent, targetParent,
                                   state.targetWorldPositions[index], positions[index]);
        }
    }
}

void applyCollisions(const SpringBoneSolveInput& input, SpringBoneSolverState& state) {
    for (std::size_t index = 0; index < state.currentWorldPositions.size(); ++index) {
        const SpringBoneJointSettings settings = settingAt(input.settings, index);
        for (const SpringBoneColliderState& collider : input.colliders) {
            applyCollider(collider, settings.radius, state.substepStartPositions[index],
                          state.currentWorldPositions[index], state.previousWorldPositions[index]);
        }
    }
}

void writeLocals(const SpringBoneSolveInput& input, const std::span<LocalTransform> joints,
                 SpringBoneSolverState& state) {
    Pose parent{input.parentPosition, normalizeQuat(input.parentRotation), input.parentScale};
    for (std::size_t index = 0; index < joints.size(); ++index) {
        Vec3 targetDirection{};
        Vec3 currentDirection{};
        bool hasDirection = false;
        if (index + 1U < joints.size()) {
            targetDirection =
                subtract(state.targetWorldPositions[index + 1U], state.targetWorldPositions[index]);
            currentDirection = subtract(state.currentWorldPositions[index + 1U],
                                        state.currentWorldPositions[index]);
            hasDirection = true;
        } else if (index > 0U) {
            targetDirection =
                subtract(state.targetWorldPositions[index], state.targetWorldPositions[index - 1U]);
            currentDirection = subtract(state.currentWorldPositions[index],
                                        state.currentWorldPositions[index - 1U]);
            hasDirection = true;
        }

        Quat worldRotation = state.targetWorldRotations[index];
        if (hasDirection) {
            const Vec3 targetNormal = normalizeOr(targetDirection, Vec3{0.0F, 1.0F, 0.0F});
            const Vec3 currentNormal = normalizeOr(currentDirection, targetNormal);
            worldRotation = normalizeQuat(multiplyQuat(rotationFromTo(targetNormal, currentNormal),
                                                       state.targetWorldRotations[index]));
        }

        const Vec3 relative = subtract(state.currentWorldPositions[index], parent.position);
        const Vec3 localPosition = divide(inverseRotate(parent.rotation, relative), parent.scale);
        const Quat localRotation =
            normalizeQuat(multiplyQuat(conjugate(parent.rotation), worldRotation));
        joints[index].position = localPosition;
        joints[index].rotation = localRotation;

        parent.position = state.currentWorldPositions[index];
        parent.rotation = worldRotation;
        parent.scale = multiplyComponents(parent.scale, joints[index].scale);
    }
    state.writtenLocals.assign(joints.begin(), joints.end());
}

} // namespace

void resetSpringBoneSolver(SpringBoneSolverState& state) noexcept {
    state.previousWorldPositions.clear();
    state.currentWorldPositions.clear();
    state.substepStartPositions.clear();
    state.targetWorldPositions.clear();
    state.targetWorldRotations.clear();
    state.writtenLocals.clear();
    state.lastParentPosition = Vec3{};
    state.lastParentRotation = Quat::identity();
    state.resetCount = 0;
    state.initialized = false;
}

bool solveSpringBone(const SpringBoneSolveInput& input, const std::span<LocalTransform> joints,
                     SpringBoneSolverState& state, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (joints.empty()) {
        return fail(error, "spring bone chain is empty");
    }
    if (!finite(input.parentPosition) || !finite(input.parentScale) ||
        !std::isfinite(input.parentRotation.x) || !std::isfinite(input.parentRotation.y) ||
        !std::isfinite(input.parentRotation.z) || !std::isfinite(input.parentRotation.w)) {
        return fail(error, "spring bone parent transform is not finite");
    }
    if (!std::isfinite(input.dt) || input.dt < 0.0F) {
        return fail(error, "spring bone delta time is invalid");
    }
    for (const LocalTransform& joint : joints) {
        if (!finite(joint.position) || !finite(joint.scale) || !std::isfinite(joint.rotation.x) ||
            !std::isfinite(joint.rotation.y) || !std::isfinite(joint.rotation.z) ||
            !std::isfinite(joint.rotation.w)) {
            return fail(error, "spring bone joint transform is not finite");
        }
    }

    if (!state.initialized || state.writtenLocals.size() != joints.size() ||
        state.currentWorldPositions.size() != joints.size()) {
        initialize(input, joints, state);
        return true;
    }

    bool targetChanged = false;
    for (std::size_t index = 0; index < joints.size(); ++index) {
        if (!sameTransform(joints[index], state.writtenLocals[index])) {
            targetChanged = true;
            break;
        }
    }
    if (targetChanged && !rebuildTarget(input, joints, state, error)) {
        return false;
    }

    const Quat parentRotation = normalizeQuat(input.parentRotation);
    const float parentMove = lengthVec(subtract(input.parentPosition, state.lastParentPosition));
    const float threshold = std::max(1.0F, 0.5F * chainLength(input, state));
    const float rotationDot = std::abs(state.lastParentRotation.x * parentRotation.x +
                                       state.lastParentRotation.y * parentRotation.y +
                                       state.lastParentRotation.z * parentRotation.z +
                                       state.lastParentRotation.w * parentRotation.w);
    if (parentMove > threshold || rotationDot < kTeleportRotationDot) {
        initialize(input, joints, state);
        return true;
    }

    if (input.dt > 0.0F) {
        std::uint32_t substeps = 1;
        const float ratio = input.dt / kFixedStep;
        if (ratio >= static_cast<float>(kMaxSubSteps)) {
            substeps = kMaxSubSteps;
        } else if (ratio > 1.0F) {
            substeps = static_cast<std::uint32_t>(std::ceil(ratio));
        }
        const float step = input.dt / static_cast<float>(substeps);

        for (std::uint32_t substep = 0; substep < substeps; ++substep) {
            state.substepStartPositions = state.currentWorldPositions;
            for (std::size_t index = 0; index < state.currentWorldPositions.size(); ++index) {
                const SpringBoneJointSettings settings = settingAt(input.settings, index);
                const Vec3 velocity = subtract(state.currentWorldPositions[index],
                                               state.previousWorldPositions[index]);
                const float damping = std::exp(-std::max(0.0F, settings.drag) * step * 60.0F);
                const Vec3 gravity =
                    multiply(normalizeOr(settings.gravityDir, Vec3{0.0F, -1.0F, 0.0F}),
                             settings.gravityPower * kGravity * step * step);
                Vec3 position = add(
                    add(state.currentWorldPositions[index], multiply(velocity, damping)), gravity);
                const float spring =
                    std::clamp(settings.stiffness, 0.0F, 1.0F) * std::min(1.0F, step / kFixedStep);
                position = lerp(position, state.targetWorldPositions[index], spring);
                state.currentWorldPositions[index] = position;
                state.previousWorldPositions[index] = state.substepStartPositions[index];
            }
            enforceConstraints(input, state);
            applyCollisions(input, state);
        }
    } else {
        state.previousWorldPositions = state.currentWorldPositions;
    }

    writeLocals(input, joints, state);
    state.lastParentPosition = input.parentPosition;
    state.lastParentRotation = parentRotation;
    return true;
}

} // namespace hbn::secondary
