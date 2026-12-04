#include <hbn/secondary/soft_body.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace hbn {
namespace {

Vec3 lerp(const Vec3 from, const Vec3 to, const float alpha) noexcept {
    return Vec3{
        from.x + (to.x - from.x) * alpha,
        from.y + (to.y - from.y) * alpha,
        from.z + (to.z - from.z) * alpha,
    };
}

Vec3 normalizeVector(const Vec3 value) noexcept {
    const float lengthSquared = value.x * value.x + value.y * value.y + value.z * value.z;
    if (lengthSquared <= 1.0e-12F) {
        return value;
    }
    const float inverseLength = 1.0F / std::sqrt(lengthSquared);
    return Vec3{value.x * inverseLength, value.y * inverseLength, value.z * inverseLength};
}

} // namespace

bool interpolateSoftBodyState(const SoftBodyState& state, const float alpha,
                              std::vector<Vec3>& positions, std::vector<Vec3>& normals) {
    if (!state.valid || state.positions.empty() || state.normals.size() != state.positions.size()) {
        return false;
    }

    const float clampedAlpha = std::clamp(alpha, 0.0F, 1.0F);
    const bool hasPrevious = state.previousPositions.size() == state.positions.size();
    positions.resize(state.positions.size());
    normals.resize(state.normals.size());

    for (std::size_t index = 0; index < state.positions.size(); ++index) {
        positions[index] =
            hasPrevious ? lerp(state.previousPositions[index], state.positions[index], clampedAlpha)
                        : state.positions[index];
        normals[index] = normalizeVector(state.normals[index]);
    }
    return true;
}

} // namespace hbn
