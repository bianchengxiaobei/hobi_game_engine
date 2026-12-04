#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include <hbn/core/math.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/components.hpp>

namespace hbn::secondary {

struct SpringBoneColliderState {
    Vec3 position{};
    Quat rotation{};
    Vec3 scale{1.0F, 1.0F, 1.0F};
    Vec3 offset{};
    float radius = 0.05F;
    float height = 0.0F;
};

struct SpringBoneSolveInput {
    Vec3 parentPosition{};
    Quat parentRotation{};
    Vec3 parentScale{1.0F, 1.0F, 1.0F};
    std::span<const SpringBoneJointSettings> settings{};
    std::span<const SpringBoneColliderState> colliders{};
    float dt = 0.0F;
};

struct SpringBoneSolverState {
    std::vector<Vec3> previousWorldPositions;
    std::vector<Vec3> currentWorldPositions;
    std::vector<Vec3> substepStartPositions;
    std::vector<Vec3> targetWorldPositions;
    std::vector<Quat> targetWorldRotations;
    std::vector<LocalTransform> writtenLocals;
    Vec3 lastParentPosition{};
    Quat lastParentRotation{};
    std::uint32_t resetCount = 0;
    bool initialized = false;
};

void resetSpringBoneSolver(SpringBoneSolverState& state) noexcept;

bool solveSpringBone(const SpringBoneSolveInput& input, std::span<LocalTransform> joints,
                     SpringBoneSolverState& state, std::string* error = nullptr);

} // namespace hbn::secondary
