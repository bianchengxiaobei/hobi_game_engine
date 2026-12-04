#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <hbn/core/math.hpp>

namespace hbn {
class World;
}

namespace hbn::nav {

struct NavCollisionGeometryOptions {
    std::uint32_t includeLayers = 0xffffffffu;
    std::uint32_t excludeLayers = 0;
    bool includeTriggers = false;
    bool includeDynamic = false;
};

bool collectNavCollisionGeometry(World& world, const NavCollisionGeometryOptions& options,
                                 std::vector<float>& vertices, std::vector<std::int32_t>& indices,
                                 std::string* error = nullptr);

// Clips a triangle soup to the inclusive AABB, replacing vertices/indices.
// Returns false for malformed triangles, non-finite data, or min > max.
bool clipNavGeometryToBounds(std::vector<float>& vertices, std::vector<std::int32_t>& indices,
                             const Vec3& min, const Vec3& max, std::string* error = nullptr);

} // namespace hbn::nav
