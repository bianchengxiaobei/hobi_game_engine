#include <hbn/scene/sprite_collision.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace hbn::scene {
namespace {

constexpr float kCollisionEpsilon = 1.0e-6F;
constexpr std::size_t kMaxSpriteCollisionPoints = 4096;

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

float cross(const Vec2& a, const Vec2& b, const Vec2& c) noexcept {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

float polygonArea(const std::vector<Vec2>& points) noexcept {
    float area = 0.0F;
    for (std::size_t index = 0; index < points.size(); ++index) {
        const Vec2& current = points[index];
        const Vec2& next = points[(index + 1U) % points.size()];
        area += current.x * next.y - next.x * current.y;
    }
    return area * 0.5F;
}

bool pointInTriangle(const Vec2& point, const Vec2& a, const Vec2& b, const Vec2& c) noexcept {
    const float ab = cross(a, b, point);
    const float bc = cross(b, c, point);
    const float ca = cross(c, a, point);
    return ab >= -kCollisionEpsilon && bc >= -kCollisionEpsilon && ca >= -kCollisionEpsilon;
}

bool triangulate(const std::vector<Vec2>& points, std::vector<std::uint32_t>& indices,
                 std::string* error) {
    if (points.size() < 3U) {
        return fail(error, "sprite physics shape requires at least three points");
    }
    if (points.size() > kMaxSpriteCollisionPoints) {
        return fail(error, "sprite physics shape has too many points");
    }

    std::vector<Vec2> contour = points;
    if (contour.size() > 1U) {
        const Vec2& first = contour.front();
        const Vec2& last = contour.back();
        if ((first.x - last.x) * (first.x - last.x) + (first.y - last.y) * (first.y - last.y) <=
            kCollisionEpsilon * kCollisionEpsilon) {
            contour.pop_back();
        }
    }
    for (std::size_t index = contour.size(); index > 1U; --index) {
        const Vec2& previous = contour[index - 2U];
        const Vec2& current = contour[index - 1U];
        if ((previous.x - current.x) * (previous.x - current.x) +
                (previous.y - current.y) * (previous.y - current.y) <=
            kCollisionEpsilon * kCollisionEpsilon) {
            contour.erase(contour.begin() + static_cast<std::ptrdiff_t>(index - 1U));
        }
    }
    if (contour.size() < 3U) {
        return fail(error, "sprite physics shape has fewer than three distinct points");
    }

    const float area = polygonArea(contour);
    if (std::abs(area) <= kCollisionEpsilon) {
        return fail(error, "sprite physics shape has zero area");
    }
    if (area < 0.0F) {
        std::reverse(contour.begin(), contour.end());
    }

    std::vector<std::size_t> remaining(contour.size());
    for (std::size_t index = 0; index < remaining.size(); ++index) {
        remaining[index] = index;
    }

    indices.clear();
    indices.reserve((contour.size() - 2U) * 3U);
    while (remaining.size() > 3U) {
        bool foundEar = false;
        for (std::size_t index = 0; index < remaining.size(); ++index) {
            const std::size_t previous =
                remaining[(index + remaining.size() - 1U) % remaining.size()];
            const std::size_t current = remaining[index];
            const std::size_t next = remaining[(index + 1U) % remaining.size()];
            const Vec2& a = contour[previous];
            const Vec2& b = contour[current];
            const Vec2& c = contour[next];
            if (cross(a, b, c) <= kCollisionEpsilon) {
                continue;
            }
            bool containsPoint = false;
            for (const std::size_t candidate : remaining) {
                if (candidate == previous || candidate == current || candidate == next) {
                    continue;
                }
                if (pointInTriangle(contour[candidate], a, b, c)) {
                    containsPoint = true;
                    break;
                }
            }
            if (containsPoint) {
                continue;
            }
            indices.push_back(static_cast<std::uint32_t>(previous));
            indices.push_back(static_cast<std::uint32_t>(current));
            indices.push_back(static_cast<std::uint32_t>(next));
            remaining.erase(remaining.begin() + static_cast<std::ptrdiff_t>(index));
            foundEar = true;
            break;
        }
        if (!foundEar) {
            return fail(error, "sprite physics shape is self-intersecting or degenerate");
        }
    }
    if (remaining.size() == 3U) {
        indices.push_back(static_cast<std::uint32_t>(remaining[0]));
        indices.push_back(static_cast<std::uint32_t>(remaining[1]));
        indices.push_back(static_cast<std::uint32_t>(remaining[2]));
    }
    if (indices.size() != (contour.size() - 2U) * 3U) {
        return fail(error, "sprite physics shape triangulation failed");
    }
    return true;
}

Vec2 localPoint(const Vec2& point, const Vec2& pivot, const Vec2& targetSize, const bool flipX,
                const bool flipY) noexcept {
    const float normalizedX = flipX ? 1.0F - point.x : point.x;
    const float normalizedY = flipY ? point.y : 1.0F - point.y;
    return Vec2{(normalizedX - pivot.x) * targetSize.x, (normalizedY - pivot.y) * targetSize.y};
}

} // namespace

bool buildSpriteCollisionMesh(const asset::SpriteView& view, const SpriteRenderer& renderer,
                              const std::uint64_t revision, MeshCollision& collision,
                              std::string* error) {
    if (view.rect.z <= kCollisionEpsilon || view.rect.w <= kCollisionEpsilon) {
        return fail(error, "sprite has an invalid source rect");
    }
    const float pixelsPerUnit =
        view.pixelsPerUnit > kCollisionEpsilon ? view.pixelsPerUnit : 100.0F;
    Vec2 targetSize = renderer.size;
    if (targetSize.x <= kCollisionEpsilon) {
        targetSize.x = view.rect.z / pixelsPerUnit;
    }
    if (targetSize.y <= kCollisionEpsilon) {
        targetSize.y = view.rect.w / pixelsPerUnit;
    }
    if (targetSize.x <= kCollisionEpsilon || targetSize.y <= kCollisionEpsilon) {
        return fail(error, "sprite has an invalid target size");
    }

    std::vector<Vec2> sourcePoints = view.physicsShape;
    if (sourcePoints.empty()) {
        sourcePoints = {Vec2{0.0F, 0.0F}, Vec2{1.0F, 0.0F}, Vec2{1.0F, 1.0F}, Vec2{0.0F, 1.0F}};
    } else if (sourcePoints.size() < 3U) {
        return fail(error, "sprite physics shape requires at least three points");
    }

    std::vector<Vec2> localPoints;
    localPoints.reserve(sourcePoints.size());
    for (const Vec2& point : sourcePoints) {
        if (!std::isfinite(point.x) || !std::isfinite(point.y) || point.x < 0.0F ||
            point.x > 1.0F || point.y < 0.0F || point.y > 1.0F) {
            return fail(error, "sprite physics shape points must be normalized to [0, 1]");
        }
        localPoints.push_back(
            localPoint(point, view.pivot, targetSize, renderer.flipX, renderer.flipY));
    }

    std::vector<std::uint32_t> indices;
    if (!triangulate(localPoints, indices, error)) {
        return false;
    }

    collision = {};
    collision.mesh = renderer.sprite;
    collision.revision = revision;
    collision.settings.doubleSided = true;
    collision.vertices.reserve(localPoints.size());
    for (const Vec2& point : localPoints) {
        collision.vertices.push_back(Vec3{point.x, point.y, 0.0F});
    }
    collision.indices = std::move(indices);
    return true;
}

} // namespace hbn::scene
