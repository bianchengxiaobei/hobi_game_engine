#pragma once

#include <cstdint>
#include <vector>

#include <hbn/core/math.hpp>

namespace hbn {

struct SoftBodyState {
    std::vector<Vec3> positions;
    std::vector<Vec3> previousPositions;
    std::vector<Vec3> normals;
    std::vector<std::uint32_t> indices;
    Bounds bounds;
    bool valid = false;
    std::uint32_t revision = 0;
};

// Interpolates the latest fixed-step state. Returns false when there is no
// renderable state; output vectors are resized only when the topology changes.
bool interpolateSoftBodyState(const SoftBodyState& state, float alpha, std::vector<Vec3>& positions,
                              std::vector<Vec3>& normals);

} // namespace hbn
