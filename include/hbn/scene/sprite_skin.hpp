#pragma once

#include <hbn/asset/render_assets.hpp>
#include <hbn/core/math.hpp>
#include <hbn/scene/sprite_geometry.hpp>

#include <array>
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace hbn::scene {

// World-space corners for one generated sprite quad after CPU skinning.
using SpriteSkinQuad = std::array<Vec3, 4>;

// Builds the sprite-local bind matrices for view.bones. The bones use sprite
// pixels, top-left origin, y-down; targetSize/pivot describe the rendered
// sprite. The returned matrices are in sprite-local world units.
[[nodiscard]] bool buildSpriteBoneBindMatrices(const asset::SpriteView& view,
                                               const Mat4& spriteWorld, const Vec2& targetSize,
                                               std::vector<Mat4>& bindMatrices,
                                               std::string* error = nullptr);

// Deforms every quad in geometry with the CPU lattice. boneWorldMatrices are
// current joint world matrices aligned with view.bones; both the bind pose and
// target live in view/sprite space. The output is sprite-space world corners
// per input quad and is intended for hbg::render::Sprite custom geometry.
[[nodiscard]] bool buildSpriteSkinGeometry(const asset::SpriteView& view,
                                           const SpriteGeometry& geometry, const Mat4& spriteWorld,
                                           bool flipX, bool flipY,
                                           std::span<const Mat4> boneWorldMatrices,
                                           std::vector<SpriteSkinQuad>& out,
                                           std::string* error = nullptr);

} // namespace hbn::scene
