#include <hbn/scene/sprite_mask.hpp>

#include <algorithm>
#include <utility>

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

bool buildSpriteMaskSourceQuads(const SpriteGeometry& geometry, const Mat4& worldMatrix,
                                const std::span<const SpriteSkinQuad> skinnedQuads,
                                std::vector<SpriteMaskSourceQuad>& out, std::string* error) {
    out.clear();
    for (std::size_t index = 0; index < geometry.quads.size(); ++index) {
        const SpriteGeometryQuad& quad = geometry.quads[index];
        if (quad.rect.z <= 0.0f || quad.rect.w <= 0.0f) {
            continue;
        }
        SpriteMaskSourceQuad source;
        source.rect = quad.rect;
        source.uvRect = quad.uvRect;
        if (index < skinnedQuads.size()) {
            source.skinned = true;
            source.vertices = skinnedQuads[index];
            source.boundsMin = source.vertices.front();
            source.boundsMax = source.vertices.front();
            for (const Vec3& vertex : source.vertices) {
                source.boundsMin.x = std::min(source.boundsMin.x, vertex.x);
                source.boundsMin.y = std::min(source.boundsMin.y, vertex.y);
                source.boundsMin.z = std::min(source.boundsMin.z, vertex.z);
                source.boundsMax.x = std::max(source.boundsMax.x, vertex.x);
                source.boundsMax.y = std::max(source.boundsMax.y, vertex.y);
                source.boundsMax.z = std::max(source.boundsMax.z, vertex.z);
            }
        } else {
            const Vec3 corners[4] = {
                transformPoint(worldMatrix, Vec3{quad.rect.x, quad.rect.y, 0.0f}),
                transformPoint(worldMatrix,
                               Vec3{quad.rect.x + quad.rect.z, quad.rect.y, 0.0f}),
                transformPoint(worldMatrix,
                               Vec3{quad.rect.x + quad.rect.z, quad.rect.y + quad.rect.w, 0.0f}),
                transformPoint(worldMatrix, Vec3{quad.rect.x, quad.rect.y + quad.rect.w, 0.0f}),
            };
            source.boundsMin = corners[0];
            source.boundsMax = corners[0];
            for (const Vec3& corner : corners) {
                source.boundsMin.x = std::min(source.boundsMin.x, corner.x);
                source.boundsMin.y = std::min(source.boundsMin.y, corner.y);
                source.boundsMin.z = std::min(source.boundsMin.z, corner.z);
                source.boundsMax.x = std::max(source.boundsMax.x, corner.x);
                source.boundsMax.y = std::max(source.boundsMax.y, corner.y);
                source.boundsMax.z = std::max(source.boundsMax.z, corner.z);
            }
        }
        out.push_back(source);
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace hbn::scene
