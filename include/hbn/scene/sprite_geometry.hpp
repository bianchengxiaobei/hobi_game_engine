#pragma once

#include <hbn/asset/render_assets.hpp>
#include <hbn/core/math.hpp>
#include <hbn/scene/components.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace hbn::scene {

struct SpriteGeometryDesc {
    Vec4 sourceRectPixels{};
    Vec4 uvRect{0.0F, 0.0F, 1.0F, 1.0F};
    Vec4 borderPixels{};
    float pixelsPerUnit = 100.0F;
    Vec2 targetSize{};
    Vec2 pivot{0.5F, 0.5F};
    SpriteDrawMode drawMode = SpriteDrawMode::Simple;
    SpriteTileMode tileMode = SpriteTileMode::Continuous;
    SpriteSortPoint sortPoint = SpriteSortPoint::Center;
};

struct SpriteGeometryQuad {
    Vec4 rect{};
    Vec4 uvRect{};
};

struct SpriteGeometryVertex {
    Vec3 position{};
    Vec2 uv{};
};

struct SpriteGeometry {
    std::vector<SpriteGeometryVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<SpriteGeometryQuad> quads;
    Vec2 targetSize{};
    Vec2 sortOffset{};
};

inline constexpr std::size_t kMaxSpriteGeometryQuads = 4096;

[[nodiscard]] SpriteGeometry buildSpriteGeometry(const SpriteGeometryDesc& desc);
[[nodiscard]] SpriteGeometry buildSpriteGeometry(const asset::SpriteView& view,
                                                 const SpriteRenderer& renderer);

[[nodiscard]] inline std::size_t
spriteGeometryVertexCount(const SpriteGeometry& geometry) noexcept {
    return geometry.vertices.size();
}

[[nodiscard]] inline std::size_t spriteGeometryIndexCount(const SpriteGeometry& geometry) noexcept {
    return geometry.indices.size();
}

} // namespace hbn::scene
