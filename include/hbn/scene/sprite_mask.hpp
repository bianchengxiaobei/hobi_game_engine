#pragma once

#include <hbn/scene/components.hpp>
#include <hbn/scene/sprite_geometry.hpp>
#include <hbn/scene/sprite_skin.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace hbn::scene {

inline constexpr std::uint8_t kMaxSpriteMaskDepth = 4;

struct SpriteMaskRange {
    std::int32_t sortingLayer = 0;
    std::int32_t sortingOrder = 0;
    std::int32_t frontRange = 0;
    std::int32_t backRange = 0;
    bool enabled = true;
};

[[nodiscard]] bool spriteMaskRangeContains(const SpriteMaskRange& range, std::int32_t sortingLayer,
                                           std::int32_t sortingOrder) noexcept;

// Returns the number of enabled masks whose sorting range contains the sprite,
// clamped to kMaxSpriteMaskDepth. Multiple matching masks form an intersection:
// VisibleInside requires all bits, VisibleOutside requires none.
[[nodiscard]] std::uint8_t spriteMaskDepthFor(std::span<const SpriteMaskRange> masks,
                                              std::int32_t sortingLayer,
                                              std::int32_t sortingOrder) noexcept;

struct SpriteMaskSourceQuad {
    Vec4 rect{};
    Vec4 uvRect{};
    Vec3 boundsMin{};
    Vec3 boundsMax{};
    SpriteSkinQuad vertices{};
    bool skinned = false;
};

[[nodiscard]] bool buildSpriteMaskSourceQuads(const SpriteGeometry& geometry,
                                              const Mat4& worldMatrix,
                                              std::span<const SpriteSkinQuad> skinnedQuads,
                                              std::vector<SpriteMaskSourceQuad>& out,
                                              std::string* error = nullptr);

} // namespace hbn::scene
