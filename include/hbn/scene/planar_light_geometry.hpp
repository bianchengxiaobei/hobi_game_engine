#pragma once

#include <hbn/core/math.hpp>
#include <hbn/scene/components.hpp>

#include <cstdint>
#include <vector>

namespace hbn::scene {

struct PlanarLightGeometryVertex {
    Vec3 position{};
    Vec4 color{};
    Vec2 uv{};
};

struct PlanarLightGeometry {
    std::vector<PlanarLightGeometryVertex> vertices;
    std::vector<std::uint32_t> indices;
    Vec3 boundsMin{};
    Vec3 boundsMax{};

    [[nodiscard]] bool empty() const noexcept { return vertices.empty() || indices.empty(); }
};

[[nodiscard]] std::vector<Vec2> cleanPlanarLightShapePath(const std::vector<Vec2>& shapePath);

[[nodiscard]] PlanarLightGeometry buildPlanarPointLightGeometry(float outerRadius);
[[nodiscard]] PlanarLightGeometry buildPlanarSpriteLightGeometry(const Vec2& size, const Vec2& pivot,
                                                                 const Vec4& uvRect);
[[nodiscard]] PlanarLightGeometry buildPlanarFreeformLightGeometry(
    const std::vector<Vec2>& shapePath, float falloffDistance);

} // namespace hbn::scene