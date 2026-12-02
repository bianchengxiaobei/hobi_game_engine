#pragma once

#include <cstdint>
#include <string>

#include <hbn/animation/animation.hpp>

namespace hbn::animation {

// Solves a contiguous top->mid->low chain in pose space. The target is expressed in the
// same space as the pose root; targets outside the chain reach are clamped to the
// nearest reachable point. weight <= 0 is a no-op.
bool solveTwoBoneIK(Pose& pose, const Skeleton& skeleton, std::int32_t top, std::int32_t mid,
                    std::int32_t low, Vec3 target, float weight = 1.0f,
                    std::string* error = nullptr);

} // namespace hbn::animation