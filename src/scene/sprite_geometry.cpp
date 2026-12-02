#include <hbn/scene/sprite_geometry.hpp>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace hbn::scene {
namespace {

constexpr float kGeometryEpsilon = 1.0e-6F;

float lerp(const float a, const float b, const float t) noexcept { return a + (b - a) * t; }

struct AxisSegment {
    float targetStart = 0.0F;
    float targetEnd = 0.0F;
    float sourceStart = 0.0F;
    float sourceEnd = 1.0F;
};

struct Region {
    float targetStart = 0.0F;
    float targetEnd = 0.0F;
    float sourceStart = 0.0F;
    float sourceEnd = 1.0F;
    bool repeat = false;
};

float regionLength(const Region& region) noexcept { return region.targetEnd - region.targetStart; }

void clampPair(float& first, float& second, const float extent) noexcept {
    const float sum = first + second;
    if (sum > extent && sum > kGeometryEpsilon) {
        const float scale = extent / sum;
        first *= scale;
        second *= scale;
    }
}

Vec4 clampSourceBorder(const Vec4& border, const Vec4& sourceRect) noexcept {
    Vec4 result{std::max(border.x, 0.0F), std::max(border.y, 0.0F), std::max(border.z, 0.0F),
                std::max(border.w, 0.0F)};
    clampPair(result.x, result.z, sourceRect.z);
    clampPair(result.y, result.w, sourceRect.w);
    return result;
}

Vec4 clampTargetBorder(const Vec4& borderUnits, const Vec2& targetSize) noexcept {
    Vec4 result = borderUnits;
    clampPair(result.x, result.z, targetSize.x);
    clampPair(result.y, result.w, targetSize.y);
    return result;
}

std::vector<AxisSegment> repeatedSegments(const float targetStart, const float targetLength,
                                          const float sourceStart, const float sourceLength,
                                          const float sourceUnitLength, const bool adaptive) {
    std::vector<AxisSegment> segments;
    if (targetLength <= kGeometryEpsilon || sourceLength <= kGeometryEpsilon ||
        sourceUnitLength <= kGeometryEpsilon) {
        return segments;
    }
    const int count = std::max(
        1, static_cast<int>(std::ceil(targetLength / sourceUnitLength - kGeometryEpsilon)));
    segments.reserve(static_cast<std::size_t>(count));
    const float targetEnd = targetStart + targetLength;
    if (adaptive) {
        const float step = targetLength / static_cast<float>(count);
        for (int index = 0; index < count; ++index) {
            AxisSegment segment;
            segment.targetStart = targetStart + step * static_cast<float>(index);
            segment.targetEnd = targetStart + step * static_cast<float>(index + 1);
            segment.sourceStart = sourceStart;
            segment.sourceEnd = sourceStart + sourceLength;
            segments.push_back(segment);
        }
        return segments;
    }
    for (int index = 0; index < count; ++index) {
        const float start = targetStart + sourceUnitLength * static_cast<float>(index);
        if (start >= targetEnd - kGeometryEpsilon) {
            break;
        }
        const float end = std::min(targetEnd, start + sourceUnitLength);
        const float fraction = (end - start) / sourceUnitLength;
        AxisSegment segment;
        segment.targetStart = start;
        segment.targetEnd = end;
        segment.sourceStart = sourceStart;
        segment.sourceEnd = sourceStart + sourceLength * fraction;
        segments.push_back(segment);
    }
    return segments;
}

std::vector<AxisSegment> fixedSegments(const Region& region) {
    std::vector<AxisSegment> segments;
    if (regionLength(region) <= kGeometryEpsilon ||
        region.sourceEnd - region.sourceStart <= kGeometryEpsilon) {
        return segments;
    }
    AxisSegment segment;
    segment.targetStart = region.targetStart;
    segment.targetEnd = region.targetEnd;
    segment.sourceStart = region.sourceStart;
    segment.sourceEnd = region.sourceEnd;
    segments.push_back(segment);
    return segments;
}

void appendQuad(SpriteGeometry& geometry, const SpriteGeometryDesc& desc, const AxisSegment& x,
                const AxisSegment& y) {
    if (geometry.quads.size() >= kMaxSpriteGeometryQuads) {
        return;
    }
    const float width = x.targetEnd - x.targetStart;
    const float height = y.targetEnd - y.targetStart;
    if (width <= kGeometryEpsilon || height <= kGeometryEpsilon ||
        x.sourceEnd - x.sourceStart <= kGeometryEpsilon ||
        y.sourceEnd - y.sourceStart <= kGeometryEpsilon) {
        return;
    }

    float sourceStartX = x.sourceStart;
    float sourceEndX = x.sourceEnd;
    float sourceStartY = y.sourceStart;
    float sourceEndY = y.sourceEnd;
    if (desc.drawMode != SpriteDrawMode::Simple) {
        const float insetX = 0.5F / desc.sourceRectPixels.z;
        if (sourceEndX - sourceStartX > insetX * 2.0F) {
            sourceStartX += insetX;
            sourceEndX -= insetX;
        }
        const float insetY = 0.5F / desc.sourceRectPixels.w;
        if (sourceEndY - sourceStartY > insetY * 2.0F) {
            sourceStartY += insetY;
            sourceEndY -= insetY;
        }
    }

    const float u0 = lerp(desc.uvRect.x, desc.uvRect.z, sourceStartX);
    const float u1 = lerp(desc.uvRect.x, desc.uvRect.z, sourceEndX);
    const float vBottom = lerp(desc.uvRect.w, desc.uvRect.y, sourceStartY);
    const float vTop = lerp(desc.uvRect.w, desc.uvRect.y, sourceEndY);

    SpriteGeometryQuad quad;
    quad.rect = Vec4{x.targetStart, y.targetStart, width, height};
    quad.uvRect = Vec4{u0, vTop, u1, vBottom};

    const std::uint32_t base = static_cast<std::uint32_t>(geometry.vertices.size());
    geometry.vertices.push_back(
        SpriteGeometryVertex{Vec3{x.targetStart, y.targetStart, 0.0F}, Vec2{u0, vBottom}});
    geometry.vertices.push_back(
        SpriteGeometryVertex{Vec3{x.targetEnd, y.targetStart, 0.0F}, Vec2{u1, vBottom}});
    geometry.vertices.push_back(
        SpriteGeometryVertex{Vec3{x.targetEnd, y.targetEnd, 0.0F}, Vec2{u1, vTop}});
    geometry.vertices.push_back(
        SpriteGeometryVertex{Vec3{x.targetStart, y.targetEnd, 0.0F}, Vec2{u0, vTop}});
    geometry.indices.push_back(base + 0U);
    geometry.indices.push_back(base + 1U);
    geometry.indices.push_back(base + 2U);
    geometry.indices.push_back(base + 0U);
    geometry.indices.push_back(base + 2U);
    geometry.indices.push_back(base + 3U);
    geometry.quads.push_back(quad);
}

void buildSimple(SpriteGeometry& geometry, const SpriteGeometryDesc& desc, const float x0,
                 const float y0, const float x1, const float y1) {
    AxisSegment x{x0, x1, 0.0F, 1.0F};
    AxisSegment y{y0, y1, 0.0F, 1.0F};
    appendQuad(geometry, desc, x, y);
}

void buildSlicedOrTiled(SpriteGeometry& geometry, const SpriteGeometryDesc& desc, const float x0,
                        const float y0, const float x1, const float y1, const Vec4& sourceBorder,
                        const Vec4& targetBorder, const float sourceWidth,
                        const float sourceHeight) {
    const float sourceLeft = desc.sourceRectPixels.z > kGeometryEpsilon
                                 ? sourceBorder.x / desc.sourceRectPixels.z
                                 : 0.0F;
    const float sourceRight = desc.sourceRectPixels.z > kGeometryEpsilon
                                  ? sourceBorder.z / desc.sourceRectPixels.z
                                  : 0.0F;
    const float sourceBottom = desc.sourceRectPixels.w > kGeometryEpsilon
                                   ? sourceBorder.y / desc.sourceRectPixels.w
                                   : 0.0F;
    const float sourceTop = desc.sourceRectPixels.w > kGeometryEpsilon
                                ? sourceBorder.w / desc.sourceRectPixels.w
                                : 0.0F;

    const Region columns[3] = {
        {x0, x0 + targetBorder.x, 0.0F, sourceLeft, false},
        {x0 + targetBorder.x, x1 - targetBorder.z, sourceLeft, 1.0F - sourceRight, true},
        {x1 - targetBorder.z, x1, 1.0F - sourceRight, 1.0F, false},
    };
    const Region rows[3] = {
        {y0, y0 + targetBorder.y, 0.0F, sourceBottom, false},
        {y0 + targetBorder.y, y1 - targetBorder.w, sourceBottom, 1.0F - sourceTop, true},
        {y1 - targetBorder.w, y1, 1.0F - sourceTop, 1.0F, false},
    };

    const bool tiled = desc.drawMode == SpriteDrawMode::Tiled;
    for (const Region& column : columns) {
        if (regionLength(column) <= kGeometryEpsilon) {
            continue;
        }
        std::vector<AxisSegment> xSegments;
        if (tiled && column.repeat) {
            const float sourceLength = column.sourceEnd - column.sourceStart;
            xSegments = repeatedSegments(
                column.targetStart, regionLength(column), column.sourceStart, sourceLength,
                sourceLength * sourceWidth, desc.tileMode == SpriteTileMode::Adaptive);
        } else {
            xSegments = fixedSegments(column);
        }
        for (const Region& row : rows) {
            if (regionLength(row) <= kGeometryEpsilon) {
                continue;
            }
            std::vector<AxisSegment> ySegments;
            if (tiled && row.repeat) {
                const float sourceLength = row.sourceEnd - row.sourceStart;
                ySegments = repeatedSegments(row.targetStart, regionLength(row), row.sourceStart,
                                             sourceLength, sourceLength * sourceHeight,
                                             desc.tileMode == SpriteTileMode::Adaptive);
            } else {
                ySegments = fixedSegments(row);
            }
            for (const AxisSegment& x : xSegments) {
                for (const AxisSegment& y : ySegments) {
                    appendQuad(geometry, desc, x, y);
                }
            }
        }
    }
}

} // namespace

SpriteGeometry buildSpriteGeometry(const SpriteGeometryDesc& desc) {
    SpriteGeometry geometry;
    const float pixelsPerUnit = desc.pixelsPerUnit > kGeometryEpsilon ? desc.pixelsPerUnit : 100.0F;
    if (desc.sourceRectPixels.z <= kGeometryEpsilon ||
        desc.sourceRectPixels.w <= kGeometryEpsilon) {
        return geometry;
    }

    const float sourceWidth = desc.sourceRectPixels.z / pixelsPerUnit;
    const float sourceHeight = desc.sourceRectPixels.w / pixelsPerUnit;
    Vec2 targetSize = desc.targetSize;
    if (targetSize.x <= kGeometryEpsilon) {
        targetSize.x = sourceWidth;
    }
    if (targetSize.y <= kGeometryEpsilon) {
        targetSize.y = sourceHeight;
    }
    geometry.targetSize = targetSize;

    const float pivotX = desc.pivot.x;
    const float pivotY = desc.pivot.y;
    const float x0 = -pivotX * targetSize.x;
    const float x1 = (1.0F - pivotX) * targetSize.x;
    const float y0 = -pivotY * targetSize.y;
    const float y1 = (1.0F - pivotY) * targetSize.y;

    if (desc.sortPoint == SpriteSortPoint::Center) {
        geometry.sortOffset = Vec2{(0.5F - pivotX) * targetSize.x, (0.5F - pivotY) * targetSize.y};
    }

    if (desc.drawMode == SpriteDrawMode::Simple) {
        buildSimple(geometry, desc, x0, y0, x1, y1);
        return geometry;
    }

    const Vec4 sourceBorder = clampSourceBorder(desc.borderPixels, desc.sourceRectPixels);
    const Vec4 borderUnits{sourceBorder.x / pixelsPerUnit, sourceBorder.y / pixelsPerUnit,
                           sourceBorder.z / pixelsPerUnit, sourceBorder.w / pixelsPerUnit};
    const Vec4 targetBorder = clampTargetBorder(borderUnits, targetSize);
    buildSlicedOrTiled(geometry, desc, x0, y0, x1, y1, sourceBorder, targetBorder, sourceWidth,
                       sourceHeight);
    return geometry;
}

SpriteGeometry buildSpriteGeometry(const asset::SpriteView& view, const SpriteRenderer& renderer) {
    SpriteGeometryDesc desc;
    desc.sourceRectPixels = view.rect;
    desc.borderPixels = view.border;
    if (renderer.flipX) {
        std::swap(desc.borderPixels.x, desc.borderPixels.z);
    }
    if (renderer.flipY) {
        std::swap(desc.borderPixels.y, desc.borderPixels.w);
    }
    desc.pixelsPerUnit = view.pixelsPerUnit > 0.0F ? view.pixelsPerUnit : 100.0F;
    desc.targetSize = renderer.size;
    desc.pivot = view.pivot;
    desc.drawMode = renderer.drawMode;
    desc.tileMode = renderer.tileMode;
    desc.sortPoint = renderer.sortPoint;

    const float textureWidth = static_cast<float>(std::max(view.textureWidth, 1U));
    const float textureHeight = static_cast<float>(std::max(view.textureHeight, 1U));
    float u0 = view.rect.x / textureWidth;
    float v0 = view.rect.y / textureHeight;
    float u1 = (view.rect.x + view.rect.z) / textureWidth;
    float v1 = (view.rect.y + view.rect.w) / textureHeight;
    if (renderer.flipX) {
        std::swap(u0, u1);
    }
    if (renderer.flipY) {
        std::swap(v0, v1);
    }
    desc.uvRect = Vec4{u0, v0, u1, v1};
    return buildSpriteGeometry(desc);
}

} // namespace hbn::scene
