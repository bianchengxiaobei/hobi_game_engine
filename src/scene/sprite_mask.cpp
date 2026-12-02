#include <hbn/scene/sprite_mask.hpp>

#include <algorithm>

namespace hbn::scene {

bool spriteMaskRangeContains(const SpriteMaskRange& range, const std::int32_t sortingLayer,
                             const std::int32_t sortingOrder) noexcept {
    if (!range.enabled || range.sortingLayer != sortingLayer) {
        return false;
    }
    const std::int64_t front =
        static_cast<std::int64_t>(range.sortingOrder) + std::max(range.frontRange, 0);
    const std::int64_t back =
        static_cast<std::int64_t>(range.sortingOrder) - std::max(range.backRange, 0);
    return static_cast<std::int64_t>(sortingOrder) >= back &&
           static_cast<std::int64_t>(sortingOrder) <= front;
}

std::uint8_t spriteMaskDepthFor(const std::span<const SpriteMaskRange> masks,
                                const std::int32_t sortingLayer,
                                const std::int32_t sortingOrder) noexcept {
    std::uint8_t depth = 0;
    for (const SpriteMaskRange& mask : masks) {
        if (!spriteMaskRangeContains(mask, sortingLayer, sortingOrder)) {
            continue;
        }
        if (depth < kMaxSpriteMaskDepth) {
            ++depth;
        }
    }
    return depth;
}

} // namespace hbn::scene
