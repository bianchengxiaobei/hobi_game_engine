#include <hbn/scene/sprite_alpha_contour.hpp>

#include <hbn/scene/sprite_collision.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <queue>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace hbn::scene {
namespace {

constexpr float kEpsilon = 1.0e-6F;

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

struct Edge {
    int x0 = 0;
    int y0 = 0;
    int x1 = 0;
    int y1 = 0;
};

struct Direction {
    int x = 0;
    int y = 0;
};

std::uint64_t vertexKey(const int x, const int y) noexcept {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(y)) << 32U) |
           static_cast<std::uint32_t>(x);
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

void removeRedundantPoints(std::vector<Vec2>& points) {
    if (points.size() > 1U) {
        const Vec2& first = points.front();
        const Vec2& last = points.back();
        if ((first.x - last.x) * (first.x - last.x) + (first.y - last.y) * (first.y - last.y) <=
            kEpsilon * kEpsilon) {
            points.pop_back();
        }
    }
    for (std::size_t index = points.size(); index > 1U; --index) {
        const Vec2& previous = points[index - 2U];
        const Vec2& current = points[index - 1U];
        if ((previous.x - current.x) * (previous.x - current.x) +
                (previous.y - current.y) * (previous.y - current.y) <=
            kEpsilon * kEpsilon) {
            points.erase(points.begin() + static_cast<std::ptrdiff_t>(index - 1U));
        }
    }
    bool removed = true;
    while (removed && points.size() > 3U) {
        removed = false;
        for (std::size_t index = 0; index < points.size(); ++index) {
            const Vec2& previous = points[(index + points.size() - 1U) % points.size()];
            const Vec2& current = points[index];
            const Vec2& next = points[(index + 1U) % points.size()];
            if (std::abs(cross(previous, current, next)) <= kEpsilon) {
                points.erase(points.begin() + static_cast<std::ptrdiff_t>(index));
                removed = true;
                break;
            }
        }
    }
}

float pointSegmentDistanceSquared(const Vec2& point, const Vec2& a, const Vec2& b) noexcept {
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float lengthSquared = dx * dx + dy * dy;
    if (lengthSquared <= kEpsilon) {
        const float px = point.x - a.x;
        const float py = point.y - a.y;
        return px * px + py * py;
    }
    const float t = std::clamp(((point.x - a.x) * dx + (point.y - a.y) * dy) / lengthSquared, 0.0F,
                               1.0F);
    const float px = point.x - (a.x + dx * t);
    const float py = point.y - (a.y + dy * t);
    return px * px + py * py;
}

struct SimplifyNode {
    std::size_t previous = 0;
    std::size_t next = 0;
    std::uint64_t version = 0;
    bool removed = false;
};

struct SimplifyEntry {
    float distance = 0.0F;
    std::size_t index = 0;
    std::uint64_t version = 0;
};

struct SimplifyEntryGreater {
    bool operator()(const SimplifyEntry& left, const SimplifyEntry& right) const noexcept {
        return left.distance > right.distance;
    }
};

std::vector<Vec2> simplify(const std::vector<Vec2>& input, const float tolerance,
                           const std::size_t maxPoints, std::string* error) {
    std::vector<Vec2> points = input;
    removeRedundantPoints(points);
    if (points.size() <= 3U) {
        return points;
    }

    const float toleranceSquared = std::max(tolerance, 0.0F) * std::max(tolerance, 0.0F);
    const std::size_t count = points.size();
    std::vector<SimplifyNode> nodes(count);
    for (std::size_t index = 0; index < count; ++index) {
        nodes[index].previous = (index + count - 1U) % count;
        nodes[index].next = (index + 1U) % count;
    }

    std::priority_queue<SimplifyEntry, std::vector<SimplifyEntry>, SimplifyEntryGreater> queue;
    const auto push = [&](const std::size_t index) {
        if (nodes[index].removed) {
            return;
        }
        ++nodes[index].version;
        const std::size_t previous = nodes[index].previous;
        const std::size_t next = nodes[index].next;
        queue.push(SimplifyEntry{pointSegmentDistanceSquared(points[index], points[previous],
                                                            points[next]),
                                 index, nodes[index].version});
    };
    for (std::size_t index = 0; index < count; ++index) {
        push(index);
    }

    std::size_t remaining = count;
    while (remaining > 3U) {
        if (queue.empty()) {
            break;
        }
        const SimplifyEntry entry = queue.top();
        queue.pop();
        if (nodes[entry.index].removed || entry.version != nodes[entry.index].version) {
            continue;
        }
        if (remaining <= maxPoints && entry.distance > toleranceSquared) {
            break;
        }
        const std::size_t previous = nodes[entry.index].previous;
        const std::size_t next = nodes[entry.index].next;
        nodes[entry.index].removed = true;
        nodes[previous].next = next;
        nodes[next].previous = previous;
        --remaining;
        push(previous);
        push(next);
    }

    if (remaining > maxPoints) {
        fail(error, "alpha contour requires more than " + std::to_string(maxPoints) +
                        " points; increase the simplification tolerance");
        return {};
    }
    std::size_t start = 0U;
    while (start < count && nodes[start].removed) {
        ++start;
    }
    if (start >= count) {
        return {};
    }
    std::vector<Vec2> result;
    result.reserve(remaining);
    std::size_t current = start;
    do {
        result.push_back(points[current]);
        current = nodes[current].next;
    } while (current != start && result.size() <= remaining);
    return result;
}

} // namespace

bool simplifySpritePhysicsShape(const std::vector<Vec2>& points, const float tolerance,
                                const std::size_t maxPoints, std::vector<Vec2>& simplified,
                                std::string* error) {
    simplified.clear();
    if (points.size() < 3U) {
        return fail(error, "sprite physics shape requires at least three points");
    }
    if (points.size() > kMaxSpritePhysicsShapePoints) {
        return fail(error, "sprite physics shape has too many points");
    }
    if (maxPoints < 3U || maxPoints > kMaxSpritePhysicsShapePoints) {
        return fail(error, "simplified physics shape maxPoints must be between 3 and " +
                               std::to_string(kMaxSpritePhysicsShapePoints));
    }
    if (!std::isfinite(tolerance) || tolerance < 0.0F) {
        return fail(error, "sprite physics shape tolerance must be a non-negative finite value");
    }
    SpritePhysicsShapeInfo info;
    if (!inspectSpritePhysicsShape(points, info, error)) {
        return false;
    }
    simplified = simplify(points, tolerance, maxPoints, error);
    if (simplified.empty()) {
        return false;
    }
    if (!inspectSpritePhysicsShape(simplified, info, error)) {
        simplified.clear();
        return false;
    }
    return true;
}

bool extractSpriteAlphaContour(const std::vector<std::uint8_t>& rgba, const std::uint32_t width,
                               const std::uint32_t height, const Vec4 rect,
                               const SpriteAlphaContourOptions& options,
                               std::vector<Vec2>& points, SpriteAlphaContourInfo* info,
                               std::string* error) {
    points.clear();
    if (info != nullptr) {
        *info = {};
    }
    if (width == 0U || height == 0U) {
        return fail(error, "sprite texture has no pixels");
    }
    const std::size_t pixelCount = static_cast<std::size_t>(width) * height;
    if (rgba.size() < pixelCount * 4U) {
        return fail(error, "sprite texture pixel buffer is incomplete");
    }
    if (!(rect.z > 0.0F) || !(rect.w > 0.0F)) {
        return fail(error, "sprite rect has no area");
    }
    if (options.maxPoints == 0U || options.maxPoints > kMaxSpritePhysicsShapePoints) {
        return fail(error, "alpha contour maxPoints must be between 1 and " +
                               std::to_string(kMaxSpritePhysicsShapePoints));
    }

    const int left = std::clamp(static_cast<int>(std::floor(rect.x)), 0,
                                static_cast<int>(width));
    const int top = std::clamp(static_cast<int>(std::floor(rect.y)), 0,
                               static_cast<int>(height));
    const int right = std::clamp(static_cast<int>(std::ceil(rect.x + rect.z)), 0,
                                 static_cast<int>(width));
    const int bottom = std::clamp(static_cast<int>(std::ceil(rect.y + rect.w)), 0,
                                  static_cast<int>(height));
    const int maskWidth = right - left;
    const int maskHeight = bottom - top;
    if (maskWidth <= 0 || maskHeight <= 0) {
        return fail(error, "sprite rect is outside the texture");
    }

    const auto filled = [&](const int x, const int y) {
        const std::uint8_t alpha = rgba[(static_cast<std::size_t>(y) * width +
                                         static_cast<std::size_t>(x)) *
                                            4U +
                                        3U];
        return alpha > 0U && alpha >= options.alphaThreshold;
    };

    struct Component {
        int label = 0;
        std::size_t pixelCount = 0U;
        int startX = 0;
        int startY = 0;
    };
    std::vector<std::int32_t> labels(static_cast<std::size_t>(maskWidth) * maskHeight, -1);
    std::vector<std::size_t> queue;
    std::vector<Component> components;
    for (int y = 0; y < maskHeight; ++y) {
        for (int x = 0; x < maskWidth; ++x) {
            const std::size_t index = static_cast<std::size_t>(y) * maskWidth + x;
            if (labels[index] != -1 || !filled(left + x, top + y)) {
                continue;
            }
            const int label = static_cast<int>(components.size());
            labels[index] = label;
            queue.clear();
            queue.push_back(index);
            std::size_t count = 0U;
            int componentStartX = x;
            int componentStartY = y;
            for (std::size_t head = 0U; head < queue.size(); ++head) {
                const std::size_t current = queue[head];
                const int currentX = static_cast<int>(current % maskWidth);
                const int currentY = static_cast<int>(current / maskWidth);
                ++count;
                if (currentY < componentStartY ||
                    (currentY == componentStartY && currentX < componentStartX)) {
                    componentStartY = currentY;
                    componentStartX = currentX;
                }
                constexpr int kNeighbors[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
                for (const auto& offset : kNeighbors) {
                    const int nextX = currentX + offset[0];
                    const int nextY = currentY + offset[1];
                    if (nextX < 0 || nextY < 0 || nextX >= maskWidth || nextY >= maskHeight) {
                        continue;
                    }
                    const std::size_t next = static_cast<std::size_t>(nextY) * maskWidth + nextX;
                    if (labels[next] == -1 && filled(left + nextX, top + nextY)) {
                        labels[next] = label;
                        queue.push_back(next);
                    }
                }
            }
            components.push_back(Component{label, count, componentStartX, componentStartY});
        }
    }

    if (components.empty()) {
        return fail(error, "sprite rect has no pixels above alpha threshold");
    }
    std::stable_sort(components.begin(), components.end(),
                     [](const Component& lhs, const Component& rhs) {
                         if (lhs.pixelCount != rhs.pixelCount) {
                             return lhs.pixelCount > rhs.pixelCount;
                         }
                         if (lhs.startY != rhs.startY) {
                             return lhs.startY < rhs.startY;
                         }
                         if (lhs.startX != rhs.startX) {
                             return lhs.startX < rhs.startX;
                         }
                         return lhs.label < rhs.label;
                     });
    if (options.componentIndex >= components.size()) {
        return fail(error, "alpha component index " +
                               std::to_string(options.componentIndex) + " is out of range for " +
                               std::to_string(components.size()) + " components");
    }
    const Component& selectedComponent = components[options.componentIndex];
    const int selectedLabel = selectedComponent.label;
    const int startX = selectedComponent.startX;
    const int startY = selectedComponent.startY;
    if (info != nullptr) {
        info->pixelCount = selectedComponent.pixelCount;
        info->componentCount = components.size();
        info->selectedComponent = options.componentIndex;
        info->ignoredAdditionalComponents = components.size() > 1U;
    }

    std::vector<Edge> edges;
    std::unordered_map<std::uint64_t, std::vector<int>> outgoing;
    const auto addEdge = [&](const int x0, const int y0, const int x1, const int y1) {
        const int id = static_cast<int>(edges.size());
        edges.push_back(Edge{x0, y0, x1, y1});
        outgoing[vertexKey(x0, y0)].push_back(id);
    };
    for (int y = 0; y < maskHeight; ++y) {
        for (int x = 0; x < maskWidth; ++x) {
            if (labels[static_cast<std::size_t>(y) * maskWidth + x] != selectedLabel) {
                continue;
            }
            if (y == 0 || labels[static_cast<std::size_t>(y - 1) * maskWidth + x] != selectedLabel) {
                addEdge(x, y, x + 1, y);
            }
            if (x + 1 == maskWidth ||
                labels[static_cast<std::size_t>(y) * maskWidth + x + 1] != selectedLabel) {
                addEdge(x + 1, y, x + 1, y + 1);
            }
            if (y + 1 == maskHeight ||
                labels[static_cast<std::size_t>(y + 1) * maskWidth + x] != selectedLabel) {
                addEdge(x + 1, y + 1, x, y + 1);
            }
            if (x == 0 || labels[static_cast<std::size_t>(y) * maskWidth + x - 1] != selectedLabel) {
                addEdge(x, y + 1, x, y);
            }
        }
    }

    int startEdge = -1;
    const auto startIt = outgoing.find(vertexKey(startX, startY));
    if (startIt != outgoing.end()) {
        for (const int id : startIt->second) {
            if (edges[id].x1 == startX + 1 && edges[id].y1 == startY) {
                startEdge = id;
                break;
            }
        }
    }
    if (startEdge < 0) {
        return fail(error, "could not start the alpha contour");
    }

    std::vector<char> visited(edges.size(), 0);
    std::vector<Edge> contour;
    contour.reserve(edges.size());
    bool closed = false;
    int current = startEdge;
    for (std::size_t step = 0; step <= edges.size(); ++step) {
        if (current < 0 || current >= static_cast<int>(edges.size()) ||
            (visited[static_cast<std::size_t>(current)] != 0 && current != startEdge)) {
            return fail(error, "alpha contour is not a simple closed loop");
        }
        visited[static_cast<std::size_t>(current)] = 1;
        contour.push_back(edges[static_cast<std::size_t>(current)]);
        const Edge& edge = edges[static_cast<std::size_t>(current)];
        if (edge.x1 == startX && edge.y1 == startY) {
            closed = true;
            break;
        }
        const auto candidatesIt = outgoing.find(vertexKey(edge.x1, edge.y1));
        if (candidatesIt == outgoing.end()) {
            return fail(error, "alpha contour is not closed");
        }
        const Direction incoming{edge.x1 - edge.x0, edge.y1 - edge.y0};
        int best = -1;
        int bestRank = 5;
        for (const int id : candidatesIt->second) {
            if (id == current) {
                continue;
            }
            const Edge& candidate = edges[static_cast<std::size_t>(id)];
            if (visited[static_cast<std::size_t>(id)] != 0 && id != startEdge) {
                continue;
            }
            const Direction outgoingDirection{candidate.x1 - candidate.x0,
                                              candidate.y1 - candidate.y0};
            int rank = 3;
            if (id == startEdge) {
                rank = -1;
            } else if (outgoingDirection.x == -incoming.x &&
                       outgoingDirection.y == -incoming.y) {
                continue;
            } else if (outgoingDirection.x == incoming.x &&
                       outgoingDirection.y == incoming.y) {
                rank = 1;
            } else {
                const int turn = incoming.x * outgoingDirection.y -
                                 incoming.y * outgoingDirection.x;
                rank = turn > 0 ? 0 : 2;
            }
            if (rank < bestRank) {
                bestRank = rank;
                best = id;
            }
        }
        if (best < 0) {
            return fail(error, "alpha contour has an open boundary");
        }
        if (best == startEdge) {
            closed = true;
            break;
        }
        current = best;
    }
    if (!closed) {
        return fail(error, "alpha contour is not closed");
    }

    std::vector<Vec2> contourPoints;
    contourPoints.reserve(contour.size());
    for (const Edge& edge : contour) {
        contourPoints.push_back(Vec2{static_cast<float>(edge.x0), static_cast<float>(edge.y0)});
    }
    removeRedundantPoints(contourPoints);
    if (contourPoints.size() < 3U) {
        return fail(error, "alpha contour is too small");
    }
    if (std::abs(polygonArea(contourPoints)) <= kEpsilon) {
        return fail(error, "alpha contour has zero area");
    }
    points = simplify(contourPoints, options.simplificationTolerance, options.maxPoints, error);
    if (points.size() < 3U) {
        points.clear();
        return false;
    }

    for (Vec2& point : points) {
        point.x = std::clamp((static_cast<float>(left) + point.x - rect.x) / rect.z, 0.0F, 1.0F);
        point.y = std::clamp((static_cast<float>(top) + point.y - rect.y) / rect.w, 0.0F, 1.0F);
    }
    return true;
}

} // namespace hbn::scene
