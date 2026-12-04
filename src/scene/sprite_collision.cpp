#include <hbn/scene/sprite_collision.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace hbn::scene {
namespace {

constexpr float kCollisionEpsilon = 1.0e-6F;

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

using ConvexPart = std::vector<std::uint32_t>;
using ConvexEdge = std::pair<std::uint32_t, std::uint32_t>;

constexpr std::size_t kMaxConvexPartVertices = 8;

ConvexEdge convexEdgeKey(const std::uint32_t first, const std::uint32_t second) noexcept {
    return first < second ? ConvexEdge{first, second} : ConvexEdge{second, first};
}

float partArea(const std::vector<Vec2>& points, const ConvexPart& part) noexcept {
    float area = 0.0F;
    for (std::size_t index = 0; index < part.size(); ++index) {
        const Vec2& current = points[part[index]];
        const Vec2& next = points[part[(index + 1U) % part.size()]];
        area += current.x * next.y - next.x * current.y;
    }
    return area * 0.5F;
}

float partPerimeter(const std::vector<Vec2>& points, const ConvexPart& part) noexcept {
    float perimeter = 0.0F;
    for (std::size_t index = 0; index < part.size(); ++index) {
        const Vec2& current = points[part[index]];
        const Vec2& next = points[part[(index + 1U) % part.size()]];
        const float dx = next.x - current.x;
        const float dy = next.y - current.y;
        perimeter += std::sqrt(dx * dx + dy * dy);
    }
    return perimeter;
}

bool partConvex(const std::vector<Vec2>& points, const ConvexPart& part) noexcept {
    if (part.size() < 3U || part.size() > kMaxConvexPartVertices) {
        return false;
    }
    for (std::size_t index = 0; index < part.size(); ++index) {
        if (cross(points[part[(index + part.size() - 1U) % part.size()]], points[part[index]],
                  points[part[(index + 1U) % part.size()]]) < -kCollisionEpsilon) {
            return false;
        }
    }
    return true;
}

bool mergeConvexParts(const std::vector<Vec2>& points, const ConvexPart& first,
                      const ConvexPart& second, ConvexPart& merged) {
    std::map<ConvexEdge, std::size_t> secondEdges;
    for (std::size_t index = 0; index < second.size(); ++index) {
        secondEdges.emplace(ConvexEdge{second[index], second[(index + 1U) % second.size()]},
                            index);
    }
    for (std::size_t index = 0; index < first.size(); ++index) {
        const std::uint32_t u = first[index];
        const std::uint32_t v = first[(index + 1U) % first.size()];
        const auto found = secondEdges.find(ConvexEdge{v, u});
        if (found == secondEdges.end()) {
            continue;
        }
        const std::size_t secondIndex = found->second;
        merged.clear();
        merged.reserve(first.size() + second.size() - 2U);
        for (std::size_t step = 1; step <= first.size(); ++step) {
            merged.push_back(first[(index + step) % first.size()]);
        }
        for (std::size_t step = 2; step < second.size(); ++step) {
            merged.push_back(second[(secondIndex + step) % second.size()]);
        }
        if (partConvex(points, merged) && partArea(points, merged) > kCollisionEpsilon) {
            return true;
        }
    }
    merged.clear();
    return false;
}

std::vector<ConvexPart> buildConvexParts(const std::vector<Vec2>& points,
                                         const std::vector<std::uint32_t>& indices) {
    std::vector<ConvexPart> parts;
    for (std::size_t index = 0; index + 2U < indices.size(); index += 3U) {
        const std::uint32_t i0 = indices[index];
        const std::uint32_t i1 = indices[index + 1U];
        const std::uint32_t i2 = indices[index + 2U];
        if (i0 >= points.size() || i1 >= points.size() || i2 >= points.size()) {
            continue;
        }
        ConvexPart part{i0, i1, i2};
        if (partArea(points, part) < 0.0F) {
            std::swap(part[1], part[2]);
        }
        if (std::fabs(partArea(points, part)) <= kCollisionEpsilon) {
            continue;
        }
        parts.push_back(std::move(part));
    }

    while (true) {
        std::map<ConvexEdge, std::vector<std::size_t>> adjacency;
        for (std::size_t partIndex = 0; partIndex < parts.size(); ++partIndex) {
            const ConvexPart& part = parts[partIndex];
            for (std::size_t edgeIndex = 0; edgeIndex < part.size(); ++edgeIndex) {
                adjacency[convexEdgeKey(part[edgeIndex],
                                        part[(edgeIndex + 1U) % part.size()])]
                    .push_back(partIndex);
            }
        }
        struct Candidate {
            std::size_t first = 0;
            std::size_t second = 0;
            float perimeterDelta = 0.0F;
            float area = 0.0F;
            ConvexPart merged;
        };
        std::vector<Candidate> candidates;
        for (const auto& [edge, owners] : adjacency) {
            (void)edge;
            if (owners.size() != 2U || owners[0] == owners[1]) {
                continue;
            }
            Candidate candidate;
            candidate.first = owners[0];
            candidate.second = owners[1];
            if (!mergeConvexParts(points, parts[candidate.first], parts[candidate.second],
                                  candidate.merged)) {
                continue;
            }
            candidate.perimeterDelta =
                partPerimeter(points, candidate.merged) -
                partPerimeter(points, parts[candidate.first]) -
                partPerimeter(points, parts[candidate.second]);
            candidate.area = partArea(points, candidate.merged);
            candidates.push_back(std::move(candidate));
        }
        if (candidates.empty()) {
            break;
        }
        std::sort(candidates.begin(), candidates.end(),
                  [](const Candidate& lhs, const Candidate& rhs) {
                      if (lhs.perimeterDelta != rhs.perimeterDelta) {
                          return lhs.perimeterDelta < rhs.perimeterDelta;
                      }
                      if (lhs.area != rhs.area) {
                          return lhs.area > rhs.area;
                      }
                      return std::tie(lhs.first, lhs.second) < std::tie(rhs.first, rhs.second);
                  });
        std::vector<char> used(parts.size(), 0);
        std::vector<char> removed(parts.size(), 0);
        for (Candidate& candidate : candidates) {
            if (used[candidate.first] || used[candidate.second]) {
                continue;
            }
            used[candidate.first] = 1;
            used[candidate.second] = 1;
            parts[candidate.first] = std::move(candidate.merged);
            removed[candidate.second] = 1;
        }
        std::vector<ConvexPart> next;
        next.reserve(parts.size());
        for (std::size_t index = 0; index < parts.size(); ++index) {
            if (!removed[index]) {
                next.push_back(std::move(parts[index]));
            }
        }
        parts = std::move(next);
    }
    return parts;
}

bool triangulate(const std::vector<Vec2>& points, std::vector<std::uint32_t>& indices,
                 std::string* error, std::vector<Vec2>* cleanedPoints = nullptr) {
    if (points.size() < 3U) {
        return fail(error, "sprite physics shape requires at least three points");
    }
    if (points.size() > kMaxSpritePhysicsShapePoints) {
        return fail(error, "sprite physics shape has " + std::to_string(points.size()) +
                               " points; limit is " +
                               std::to_string(kMaxSpritePhysicsShapePoints));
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
    if (cleanedPoints != nullptr) {
        *cleanedPoints = std::move(contour);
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

bool inspectSpritePhysicsShape(const std::vector<Vec2>& points, SpritePhysicsShapeInfo& info,
                               std::string* error) {
    info = {};
    info.pointCount = points.size();
    if (points.empty()) {
        info.fallback = true;
        info.warning = "no authored physics shape; the full sprite rect will be used";
        return true;
    }
    for (const Vec2& point : points) {
        if (!std::isfinite(point.x) || !std::isfinite(point.y) || point.x < 0.0F ||
            point.x > 1.0F || point.y < 0.0F || point.y > 1.0F) {
            return fail(error, "sprite physics shape points must be normalized to [0, 1]");
        }
    }
    if (points.size() < 3U) {
        return fail(error, "sprite physics shape requires at least three points");
    }
    if (points.size() > kMaxSpritePhysicsShapePoints) {
        return fail(error, "sprite physics shape has " + std::to_string(points.size()) +
                               " points; limit is " +
                               std::to_string(kMaxSpritePhysicsShapePoints));
    }

    std::vector<Vec2> contour;
    std::vector<std::uint32_t> indices;
    if (!triangulate(points, indices, error, &contour)) {
        return false;
    }
    info.triangleCount = indices.size() / 3U;
    info.convexPartCount = buildConvexParts(contour, indices).size();
    float winding = 0.0F;
    info.convex = true;
    for (std::size_t index = 0; index < contour.size(); ++index) {
        const Vec2& a = contour[index];
        const Vec2& b = contour[(index + 1U) % contour.size()];
        const Vec2& c = contour[(index + 2U) % contour.size()];
        const float turn = cross(a, b, c);
        if (std::abs(turn) <= kCollisionEpsilon) {
            continue;
        }
        if (std::abs(winding) <= kCollisionEpsilon) {
            winding = turn;
        } else if (turn * winding < 0.0F) {
            info.convex = false;
            break;
        }
    }
    if (!info.convex) {
        info.warning = "concave shape is triangulated into " +
                       std::to_string(info.triangleCount) + " triangles and " +
                       std::to_string(info.convexPartCount) + " convex parts";
    }
    if (info.pointCount > kRecommendedSpritePhysicsShapePoints) {
        if (!info.warning.empty()) {
            info.warning += "; ";
        }
        info.warning += "point count exceeds the recommended " +
                        std::to_string(kRecommendedSpritePhysicsShapePoints) +
                        " points for runtime triangulation";
    }
    return true;
}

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

    std::vector<std::vector<Vec2>> sourceShapes;
    if (!view.physicsShapes.empty()) {
        sourceShapes = view.physicsShapes;
    } else if (!view.physicsShape.empty()) {
        sourceShapes.push_back(view.physicsShape);
    } else {
        sourceShapes.push_back(
            {Vec2{0.0F, 0.0F}, Vec2{1.0F, 0.0F}, Vec2{1.0F, 1.0F}, Vec2{0.0F, 1.0F}});
    }
    if (sourceShapes.size() > kMaxSpritePhysicsShapes) {
        return fail(error, "sprite has too many physics shapes");
    }
    for (std::size_t shapeIndex = 0; shapeIndex < sourceShapes.size(); ++shapeIndex) {
        if (sourceShapes[shapeIndex].size() < 3U) {
            return fail(error, "sprite physics shape " + std::to_string(shapeIndex) +
                                   " requires at least three points");
        }
    }

    collision = {};
    collision.mesh = renderer.sprite;
    collision.revision = revision;
    collision.settings.doubleSided = true;
    for (std::size_t shapeIndex = 0; shapeIndex < sourceShapes.size(); ++shapeIndex) {
        const std::vector<Vec2>& sourcePoints = sourceShapes[shapeIndex];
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

        SpritePhysicsShapeInfo shapeInfo;
        if (!inspectSpritePhysicsShape(sourcePoints, shapeInfo, error)) {
            return false;
        }
        std::vector<Vec2> contour;
        std::vector<std::uint32_t> indices;
        if (!triangulate(localPoints, indices, error, &contour)) {
            return false;
        }
        const std::uint32_t vertexOffset = static_cast<std::uint32_t>(collision.vertices.size());
        collision.vertices.reserve(collision.vertices.size() + contour.size());
        for (const Vec2& point : contour) {
            collision.vertices.push_back(Vec3{point.x, point.y, 0.0F});
        }
        collision.indices.reserve(collision.indices.size() + indices.size());
        for (const std::uint32_t index : indices) {
            collision.indices.push_back(vertexOffset + index);
        }
    }
    return true;
}

} // namespace hbn::scene
