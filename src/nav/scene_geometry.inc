#include <hbn/nav/scene_geometry.hpp>

#include <hbn/scene/components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hbn::nav {
namespace {

Mat4 rotationMatrix(const Quat& rotation) {
    const float x = rotation.x;
    const float y = rotation.y;
    const float z = rotation.z;
    const float w = rotation.w;
    const float xx = x * x;
    const float yy = y * y;
    const float zz = z * z;
    const float xy = x * y;
    const float xz = x * z;
    const float yz = y * z;
    const float xw = x * w;
    const float yw = y * w;
    const float zw = z * w;
    Mat4 matrix = Mat4::identity();
    matrix.values[0] = 1.0F - 2.0F * (yy + zz);
    matrix.values[1] = 2.0F * (xy + zw);
    matrix.values[2] = 2.0F * (xz - yw);
    matrix.values[4] = 2.0F * (xy - zw);
    matrix.values[5] = 1.0F - 2.0F * (xx + zz);
    matrix.values[6] = 2.0F * (yz + xw);
    matrix.values[8] = 2.0F * (xz + yw);
    matrix.values[9] = 2.0F * (yz - xw);
    matrix.values[10] = 1.0F - 2.0F * (xx + yy);
    return matrix;
}

Mat4 localMatrix(const LocalTransform& transform) {
    Mat4 matrix = rotationMatrix(transform.rotation);
    matrix.values[0] *= transform.scale.x;
    matrix.values[1] *= transform.scale.x;
    matrix.values[2] *= transform.scale.x;
    matrix.values[4] *= transform.scale.y;
    matrix.values[5] *= transform.scale.y;
    matrix.values[6] *= transform.scale.y;
    matrix.values[8] *= transform.scale.z;
    matrix.values[9] *= transform.scale.z;
    matrix.values[10] *= transform.scale.z;
    matrix.values[12] = transform.position.x;
    matrix.values[13] = transform.position.y;
    matrix.values[14] = transform.position.z;
    return matrix;
}

Mat4 entityWorldMatrix(World& world, const entt::entity entity) {
    std::unordered_set<entt::entity> visiting;
    const auto build = [&](const auto& self, const entt::entity current) -> Mat4 {
        if (current == entt::null || !world.registry().valid(current) ||
            !visiting.insert(current).second) {
            return Mat4::identity();
        }
        Mat4 result = Mat4::identity();
        if (const auto* transform = world.registry().try_get<LocalTransform>(current)) {
            result = localMatrix(*transform);
        }
        if (const auto* parent = world.registry().try_get<Parent>(current)) {
            if (parent->value != entt::null) {
                result = self(self, parent->value) * result;
            }
        }
        visiting.erase(current);
        return result;
    };
    return build(build, entity);
}

bool layerIncluded(const std::uint32_t layer, const NavCollisionGeometryOptions& options) {
    const bool included =
        options.includeLayers == 0xffffffffu || (layer & options.includeLayers) != 0;
    return included && (layer & options.excludeLayers) == 0;
}

bool dynamic(const World& world, const entt::entity entity) {
    const auto* body = world.registry().try_get<RigidBody>(entity);
    return body != nullptr && body->motionType != MotionType::Static;
}

Mat4 translationMatrix(const Vec3& translation) {
    Mat4 matrix = Mat4::identity();
    matrix.values[12] = translation.x;
    matrix.values[13] = translation.y;
    matrix.values[14] = translation.z;
    return matrix;
}

void appendMesh(const Mat4& transform, const std::vector<Vec3>& positions,
                const std::vector<std::uint32_t>& meshIndices, std::vector<float>& vertices,
                std::vector<std::int32_t>& indices, std::string* error) {
    if (positions.empty() || meshIndices.empty()) {
        return;
    }
    const std::uint32_t base = static_cast<std::uint32_t>(vertices.size() / 3);
    for (const Vec3& position : positions) {
        const Vec3 world = transformPoint(transform, position);
        if (!std::isfinite(world.x) || !std::isfinite(world.y) || !std::isfinite(world.z)) {
            if (error != nullptr) {
                *error = "nav collision geometry contains a non-finite vertex";
            }
            return;
        }
        vertices.push_back(world.x);
        vertices.push_back(world.y);
        vertices.push_back(world.z);
    }
    for (const std::uint32_t index : meshIndices) {
        if (index >= positions.size()) {
            if (error != nullptr) {
                *error = "nav collision geometry contains an invalid index";
            }
            return;
        }
        indices.push_back(static_cast<std::int32_t>(base + index));
    }
}

void appendBox(const Mat4& transform, const Vec3& center, const Vec3& size,
               std::vector<float>& vertices, std::vector<std::int32_t>& indices,
               std::string* error) {
    const Vec3 half{std::abs(size.x) * 0.5F, std::abs(size.y) * 0.5F, std::abs(size.z) * 0.5F};
    if (half.x <= 0.0F || half.y <= 0.0F || half.z <= 0.0F) {
        return;
    }
    const Vec3 p0{center.x - half.x, center.y - half.y, center.z - half.z};
    const Vec3 p1{center.x + half.x, center.y - half.y, center.z - half.z};
    const Vec3 p2{center.x + half.x, center.y + half.y, center.z - half.z};
    const Vec3 p3{center.x - half.x, center.y + half.y, center.z - half.z};
    const Vec3 p4{center.x - half.x, center.y - half.y, center.z + half.z};
    const Vec3 p5{center.x + half.x, center.y - half.y, center.z + half.z};
    const Vec3 p6{center.x + half.x, center.y + half.y, center.z + half.z};
    const Vec3 p7{center.x - half.x, center.y + half.y, center.z + half.z};
    const std::vector<Vec3> positions = {p0, p1, p2, p3, p4, p5, p6, p7};
    const std::vector<std::uint32_t> meshIndices = {
        3, 7, 6, 3, 6, 2, 0, 1, 5, 0, 5, 4, 0, 3, 2, 0, 2, 1,
        4, 5, 6, 4, 6, 7, 1, 2, 6, 1, 6, 5, 0, 4, 7, 0, 7, 3,
    };
    appendMesh(transform, positions, meshIndices, vertices, indices, error);
}

void appendBoundsBox(const Mat4& transform, const Vec3& min, const Vec3& max,
                     std::vector<float>& vertices, std::vector<std::int32_t>& indices,
                     std::string* error) {
    appendBox(transform,
              Vec3{(min.x + max.x) * 0.5F, (min.y + max.y) * 0.5F, (min.z + max.z) * 0.5F},
              Vec3{max.x - min.x, max.y - min.y, max.z - min.z}, vertices, indices, error);
}

void appendSphere(const Mat4& transform, const Vec3& center, const float radius,
                  std::vector<float>& vertices, std::vector<std::int32_t>& indices,
                  std::string* error) {
    if (!(radius > 0.0F)) {
        return;
    }
    constexpr int rings = 8;
    constexpr int segments = 16;
    std::vector<Vec3> positions;
    positions.reserve(static_cast<std::size_t>((rings + 1) * segments));
    for (int ring = 0; ring <= rings; ++ring) {
        const float latitude = -1.57079632679F + 3.14159265359F * static_cast<float>(ring) / rings;
        const float cosLatitude = std::cos(latitude);
        const float sinLatitude = std::sin(latitude);
        for (int segment = 0; segment < segments; ++segment) {
            const float longitude = 6.28318530718F * static_cast<float>(segment) / segments;
            positions.push_back(Vec3{center.x + radius * cosLatitude * std::cos(longitude),
                                     center.y + radius * sinLatitude,
                                     center.z + radius * cosLatitude * std::sin(longitude)});
        }
    }
    std::vector<std::uint32_t> meshIndices;
    for (int ring = 0; ring < rings; ++ring) {
        for (int segment = 0; segment < segments; ++segment) {
            const std::uint32_t first = static_cast<std::uint32_t>(ring * segments + segment);
            const std::uint32_t next =
                static_cast<std::uint32_t>(ring * segments + (segment + 1) % segments);
            const std::uint32_t upperFirst = first + segments;
            const std::uint32_t upperNext = next + segments;
            meshIndices.push_back(first);
            meshIndices.push_back(upperFirst);
            meshIndices.push_back(upperNext);
            meshIndices.push_back(first);
            meshIndices.push_back(upperNext);
            meshIndices.push_back(next);
        }
    }
    appendMesh(transform, positions, meshIndices, vertices, indices, error);
}

void appendCapsule(const Mat4& transform, const Vec3& center, const Vec3& size,
                   std::vector<float>& vertices, std::vector<std::int32_t>& indices,
                   std::string* error) {
    const float radius = std::max(std::abs(size.x), std::abs(size.z)) * 0.5F;
    if (!(radius > 0.0F)) {
        return;
    }
    const float halfHeight = std::max(std::abs(size.y) * 0.5F - radius, 0.0F);
    constexpr int segments = 16;
    std::vector<Vec3> positions;
    positions.reserve(static_cast<std::size_t>((segments + 1) * 4 + 2));
    const float bottom = center.y - halfHeight;
    const float top = center.y + halfHeight;
    for (int segment = 0; segment <= segments; ++segment) {
        const float angle = 6.28318530718F * static_cast<float>(segment) / segments;
        const float x = center.x + radius * std::cos(angle);
        const float z = center.z + radius * std::sin(angle);
        positions.push_back(Vec3{x, bottom, z});
        positions.push_back(Vec3{x, top, z});
    }
    const std::uint32_t bottomCenter = static_cast<std::uint32_t>(positions.size());
    positions.push_back(Vec3{center.x, bottom, center.z});
    const std::uint32_t topCenter = static_cast<std::uint32_t>(positions.size());
    positions.push_back(Vec3{center.x, top, center.z});
    std::vector<std::uint32_t> meshIndices;
    for (int segment = 0; segment < segments; ++segment) {
        const std::uint32_t lower = static_cast<std::uint32_t>(segment * 2);
        const std::uint32_t upper = lower + 1;
        const std::uint32_t nextLower = lower + 2;
        const std::uint32_t nextUpper = lower + 3;
        meshIndices.push_back(lower);
        meshIndices.push_back(upper);
        meshIndices.push_back(nextUpper);
        meshIndices.push_back(lower);
        meshIndices.push_back(nextUpper);
        meshIndices.push_back(nextLower);
        meshIndices.push_back(bottomCenter);
        meshIndices.push_back(nextLower);
        meshIndices.push_back(lower);
        meshIndices.push_back(topCenter);
        meshIndices.push_back(nextUpper);
        meshIndices.push_back(upper);
    }
    appendMesh(transform, positions, meshIndices, vertices, indices, error);
}

struct HullFace {
    std::uint32_t a = 0;
    std::uint32_t b = 0;
    std::uint32_t c = 0;
    Vec3 normal{};
    float offset = 0.0F;
    bool visible = false;
};

Vec3 hullSubtract(const Vec3 lhs, const Vec3 rhs) {
    return Vec3{lhs.x - rhs.x, lhs.y - rhs.y, lhs.z - rhs.z};
}

Vec3 hullCross(const Vec3 lhs, const Vec3 rhs) {
    return Vec3{lhs.y * rhs.z - lhs.z * rhs.y, lhs.z * rhs.x - lhs.x * rhs.z,
                lhs.x * rhs.y - lhs.y * rhs.x};
}

float hullDot(const Vec3 lhs, const Vec3 rhs) {
    return lhs.x * rhs.x + lhs.y * rhs.y + lhs.z * rhs.z;
}

float hullLengthSquared(const Vec3 value) { return hullDot(value, value); }

bool addHullFace(const std::vector<Vec3>& points, const std::uint32_t a, std::uint32_t b,
                 std::uint32_t c, const Vec3& interior, std::vector<HullFace>& faces) {
    if (a == b || b == c || c == a) {
        return false;
    }
    Vec3 normal = hullCross(hullSubtract(points[b], points[a]), hullSubtract(points[c], points[a]));
    const float lengthSquared = hullLengthSquared(normal);
    if (!(lengthSquared > 1.0e-12F)) {
        return false;
    }
    normal = Vec3{normal.x / std::sqrt(lengthSquared), normal.y / std::sqrt(lengthSquared),
                  normal.z / std::sqrt(lengthSquared)};
    float offset = hullDot(normal, points[a]);
    if (hullDot(normal, hullSubtract(interior, points[a])) > 0.0F) {
        normal = Vec3{-normal.x, -normal.y, -normal.z};
        offset = -offset;
        std::swap(b, c);
    }
    faces.push_back(HullFace{a, b, c, normal, offset, false});
    return true;
}

bool buildHullFaces(const std::vector<Vec3>& points, std::vector<HullFace>& faces) {
    faces.clear();
    if (points.size() < 4) {
        return false;
    }

    std::size_t first = 0;
    for (std::size_t index = 1; index < points.size(); ++index) {
        if (points[index].x < points[first].x ||
            (points[index].x == points[first].x && points[index].y < points[first].y)) {
            first = index;
        }
    }
    std::size_t second = first;
    float bestDistance = 0.0F;
    for (std::size_t index = 0; index < points.size(); ++index) {
        const Vec3 delta = hullSubtract(points[index], points[first]);
        const float distance = hullLengthSquared(delta);
        if (distance > bestDistance) {
            bestDistance = distance;
            second = index;
        }
    }
    if (!(bestDistance > 1.0e-10F)) {
        return false;
    }

    const Vec3 line = hullSubtract(points[second], points[first]);
    const float lineLengthSquared = hullLengthSquared(line);
    std::size_t third = first;
    bestDistance = 0.0F;
    for (std::size_t index = 0; index < points.size(); ++index) {
        const Vec3 relative = hullSubtract(points[index], points[first]);
        const Vec3 perpendicular =
            hullSubtract(relative, Vec3{line.x * hullDot(relative, line) / lineLengthSquared,
                                        line.y * hullDot(relative, line) / lineLengthSquared,
                                        line.z * hullDot(relative, line) / lineLengthSquared});
        const float distance = hullLengthSquared(perpendicular);
        if (distance > bestDistance) {
            bestDistance = distance;
            third = index;
        }
    }
    if (!(bestDistance > 1.0e-10F)) {
        return false;
    }

    const Vec3 planeNormal = hullCross(hullSubtract(points[second], points[first]),
                                       hullSubtract(points[third], points[first]));
    const float planeOffset = hullDot(planeNormal, points[first]);
    std::size_t fourth = first;
    bestDistance = 0.0F;
    for (std::size_t index = 0; index < points.size(); ++index) {
        const float distance = std::abs(hullDot(planeNormal, points[index]) - planeOffset);
        if (distance > bestDistance) {
            bestDistance = distance;
            fourth = index;
        }
    }
    if (!(bestDistance > 1.0e-7F)) {
        return false;
    }

    const Vec3 interior =
        Vec3{(points[first].x + points[second].x + points[third].x + points[fourth].x) * 0.25F,
             (points[first].y + points[second].y + points[third].y + points[fourth].y) * 0.25F,
             (points[first].z + points[second].z + points[third].z + points[fourth].z) * 0.25F};
    addHullFace(points, static_cast<std::uint32_t>(first), static_cast<std::uint32_t>(second),
                static_cast<std::uint32_t>(third), interior, faces);
    addHullFace(points, static_cast<std::uint32_t>(first), static_cast<std::uint32_t>(fourth),
                static_cast<std::uint32_t>(second), interior, faces);
    addHullFace(points, static_cast<std::uint32_t>(second), static_cast<std::uint32_t>(fourth),
                static_cast<std::uint32_t>(third), interior, faces);
    addHullFace(points, static_cast<std::uint32_t>(third), static_cast<std::uint32_t>(fourth),
                static_cast<std::uint32_t>(first), interior, faces);

    for (std::size_t pointIndex = 0; pointIndex < points.size(); ++pointIndex) {
        if (pointIndex == first || pointIndex == second || pointIndex == third ||
            pointIndex == fourth) {
            continue;
        }
        const Vec3& point = points[pointIndex];
        bool anyVisible = false;
        for (HullFace& face : faces) {
            face.visible = hullDot(face.normal, point) - face.offset > 1.0e-7F;
            anyVisible = anyVisible || face.visible;
        }
        if (!anyVisible) {
            continue;
        }

        std::vector<std::array<std::uint32_t, 2>> edges;
        for (const HullFace& face : faces) {
            if (face.visible) {
                edges.push_back({face.a, face.b});
                edges.push_back({face.b, face.c});
                edges.push_back({face.c, face.a});
            }
        }
        std::unordered_set<std::uint64_t> directedEdges;
        directedEdges.reserve(edges.size());
        for (const std::array<std::uint32_t, 2>& edge : edges) {
            directedEdges.insert((static_cast<std::uint64_t>(edge[0]) << 32U) |
                                 static_cast<std::uint64_t>(edge[1]));
        }
        std::unordered_set<std::uint64_t> horizonKeys;
        horizonKeys.reserve(edges.size());
        std::vector<std::array<std::uint32_t, 2>> horizon;
        for (const std::array<std::uint32_t, 2>& edge : edges) {
            const std::uint64_t reverse =
                (static_cast<std::uint64_t>(edge[1]) << 32U) | static_cast<std::uint64_t>(edge[0]);
            const std::uint32_t minimum = std::min(edge[0], edge[1]);
            const std::uint32_t maximum = std::max(edge[0], edge[1]);
            const std::uint64_t key =
                (static_cast<std::uint64_t>(minimum) << 32U) | static_cast<std::uint64_t>(maximum);
            if (!directedEdges.contains(reverse) && horizonKeys.insert(key).second) {
                horizon.push_back(edge);
            }
        }
        faces.erase(std::remove_if(faces.begin(), faces.end(),
                                   [](const HullFace& face) { return face.visible; }),
                    faces.end());
        for (const std::array<std::uint32_t, 2>& edge : horizon) {
            addHullFace(points, edge[0], edge[1], static_cast<std::uint32_t>(pointIndex), interior,
                        faces);
        }
    }
    return !faces.empty();
}

void appendConvexHull(const Mat4& transform, const Vec3& center,
                      const std::vector<Vec3>& sourcePoints, std::vector<float>& vertices,
                      std::vector<std::int32_t>& indices, std::string* error) {
    Vec3 min{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
             std::numeric_limits<float>::max()};
    Vec3 max{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(),
             std::numeric_limits<float>::lowest()};
    std::vector<Vec3> points;
    points.reserve(sourcePoints.size());
    for (const Vec3& source : sourcePoints) {
        if (!std::isfinite(source.x) || !std::isfinite(source.y) || !std::isfinite(source.z)) {
            continue;
        }
        bool duplicate = false;
        for (const Vec3& existing : points) {
            if (hullLengthSquared(hullSubtract(existing, source)) <= 1.0e-12F) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) {
            points.push_back(source);
            min.x = std::min(min.x, source.x);
            min.y = std::min(min.y, source.y);
            min.z = std::min(min.z, source.z);
            max.x = std::max(max.x, source.x);
            max.y = std::max(max.y, source.y);
            max.z = std::max(max.z, source.z);
        }
    }
    if (points.size() < 4 || !(max.x > min.x) || !(max.y > min.y) || !(max.z > min.z)) {
        if (!points.empty()) {
            appendBoundsBox(transform, Vec3{min.x + center.x, min.y + center.y, min.z + center.z},
                            Vec3{max.x - min.x, max.y - min.y, max.z - min.z}, vertices, indices,
                            error);
        }
        return;
    }

    std::vector<HullFace> faces;
    if (!buildHullFaces(points, faces)) {
        appendBoundsBox(transform, Vec3{min.x + center.x, min.y + center.y, min.z + center.z},
                        Vec3{max.x - min.x, max.y - min.y, max.z - min.z}, vertices, indices,
                        error);
        return;
    }
    for (Vec3& point : points) {
        point = Vec3{point.x + center.x, point.y + center.y, point.z + center.z};
    }
    std::vector<std::uint32_t> hullIndices;
    hullIndices.reserve(faces.size() * 3);
    for (const HullFace& face : faces) {
        hullIndices.push_back(face.a);
        hullIndices.push_back(face.b);
        hullIndices.push_back(face.c);
    }
    appendMesh(transform, points, hullIndices, vertices, indices, error);
}
void appendPart(const Mat4& entityTransform, const CompoundPart& part, std::vector<float>& vertices,
                std::vector<std::int32_t>& indices, std::string* error) {
    const Mat4 partTransform = entityTransform * rotationMatrix(part.rotation);
    if (part.shape == CompoundPartShape::Sphere) {
        appendSphere(partTransform, part.center,
                     std::max(std::abs(part.size.x), std::abs(part.size.z)) * 0.5F, vertices,
                     indices, error);
        return;
    }
    if (part.shape == CompoundPartShape::Capsule) {
        appendCapsule(partTransform, part.center, part.size, vertices, indices, error);
        return;
    }
    if (part.shape == CompoundPartShape::ConvexHull && !part.vertices.empty()) {
        appendConvexHull(partTransform, part.center, part.vertices, vertices, indices, error);
        return;
    }
    appendBox(partTransform, part.center, part.size, vertices, indices, error);
}

void appendHeightField(World& world, const entt::entity entity,
                       const HeightFieldCollider& heightField, std::vector<float>& vertices,
                       std::vector<std::int32_t>& indices, std::string* error) {
    if (heightField.sampleCount < 4 ||
        heightField.heights.size() !=
            static_cast<std::size_t>(heightField.sampleCount) * heightField.sampleCount) {
        if (error != nullptr) {
            *error = "height field collider sample count does not match its heights";
        }
        return;
    }
    if (!(heightField.scale.x > 0.0F) || !(heightField.scale.y > 0.0F) ||
        !(heightField.scale.z > 0.0F) || !std::isfinite(heightField.offset.x) ||
        !std::isfinite(heightField.offset.y) || !std::isfinite(heightField.offset.z) ||
        !std::isfinite(heightField.scale.x) || !std::isfinite(heightField.scale.y) ||
        !std::isfinite(heightField.scale.z)) {
        if (error != nullptr) {
            *error = "height field collider offset/scale is invalid";
        }
        return;
    }
    for (const float height : heightField.heights) {
        if (!std::isfinite(height)) {
            if (error != nullptr) {
                *error = "height field collider contains a non-finite sample";
            }
            return;
        }
    }

    const std::uint32_t count = heightField.sampleCount;
    const Mat4 transform = entityWorldMatrix(world, entity);
    const std::uint32_t base = static_cast<std::uint32_t>(vertices.size() / 3);
    for (std::uint32_t z = 0; z < count; ++z) {
        for (std::uint32_t x = 0; x < count; ++x) {
            const float height = heightField.heights[static_cast<std::size_t>(z) * count + x];
            const Vec3 local{heightField.offset.x + static_cast<float>(x) * heightField.scale.x,
                             heightField.offset.y + height * heightField.scale.y,
                             heightField.offset.z + static_cast<float>(z) * heightField.scale.z};
            const Vec3 worldPosition = transformPoint(transform, local);
            vertices.push_back(worldPosition.x);
            vertices.push_back(worldPosition.y);
            vertices.push_back(worldPosition.z);
        }
    }
    for (std::uint32_t z = 0; z + 1 < count; ++z) {
        for (std::uint32_t x = 0; x + 1 < count; ++x) {
            const std::uint32_t i00 = base + z * count + x;
            const std::uint32_t i10 = i00 + 1;
            const std::uint32_t i01 = i00 + count;
            const std::uint32_t i11 = i01 + 1;
            indices.push_back(static_cast<std::int32_t>(i00));
            indices.push_back(static_cast<std::int32_t>(i01));
            indices.push_back(static_cast<std::int32_t>(i10));
            indices.push_back(static_cast<std::int32_t>(i01));
            indices.push_back(static_cast<std::int32_t>(i11));
            indices.push_back(static_cast<std::int32_t>(i10));
        }
    }
}

void collectCollider(World& world, const entt::entity entity, const Collider& collider,
                     std::vector<float>& vertices, std::vector<std::int32_t>& indices,
                     std::string* error) {
    const Mat4 transform = entityWorldMatrix(world, entity);
    const MeshCollision* mesh = world.registry().try_get<MeshCollision>(entity);
    if (collider.shape == ColliderShape::Mesh && mesh != nullptr && !mesh->vertices.empty() &&
        !mesh->indices.empty()) {
        appendMesh(transform * translationMatrix(collider.center), mesh->vertices, mesh->indices,
                   vertices, indices, error);
        return;
    }
    if (collider.shape == ColliderShape::Sphere) {
        appendSphere(transform, collider.center,
                     std::max({std::abs(collider.size.x), std::abs(collider.size.y),
                               std::abs(collider.size.z)}) *
                         0.5F,
                     vertices, indices, error);
        return;
    }
    if (collider.shape == ColliderShape::Capsule) {
        appendCapsule(transform, collider.center, collider.size, vertices, indices, error);
        return;
    }
    if (collider.shape == ColliderShape::ConvexHull && mesh != nullptr && !mesh->vertices.empty()) {
        appendConvexHull(transform, collider.center, mesh->vertices, vertices, indices, error);
        return;
    }
    appendBox(transform, collider.center, collider.size, vertices, indices, error);
}

} // namespace

bool clipNavGeometryToBounds(std::vector<float>& vertices, std::vector<std::int32_t>& indices,
                             const Vec3& min, const Vec3& max, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (vertices.size() % 3 != 0 || indices.size() % 3 != 0) {
        if (error != nullptr) {
            *error = "nav geometry must contain complete triangles";
        }
        return false;
    }
    if (!std::isfinite(min.x) || !std::isfinite(min.y) || !std::isfinite(min.z) ||
        !std::isfinite(max.x) || !std::isfinite(max.y) || !std::isfinite(max.z) || min.x > max.x ||
        min.y > max.y || min.z > max.z) {
        if (error != nullptr) {
            *error = "nav geometry bounds are invalid";
        }
        return false;
    }

    struct ClipVertex {
        float x = 0.0F;
        float y = 0.0F;
        float z = 0.0F;
    };
    const auto coordinate = [](const ClipVertex& vertex, const int axis) {
        return axis == 0 ? vertex.x : (axis == 1 ? vertex.y : vertex.z);
    };
    const auto interpolate = [](const ClipVertex& first, const ClipVertex& second, const float t) {
        return ClipVertex{first.x + (second.x - first.x) * t, first.y + (second.y - first.y) * t,
                          first.z + (second.z - first.z) * t};
    };

    std::vector<ClipVertex> polygon;
    std::vector<ClipVertex> next;
    std::vector<ClipVertex> output;
    polygon.reserve(8);
    next.reserve(8);
    output.reserve(vertices.size() / 3);
    for (std::size_t triangle = 0; triangle < indices.size(); triangle += 3) {
        polygon.clear();
        for (std::size_t corner = 0; corner < 3; ++corner) {
            const std::int32_t index = indices[triangle + corner];
            if (index < 0 || static_cast<std::size_t>(index) * 3 + 2 >= vertices.size()) {
                if (error != nullptr) {
                    *error = "nav geometry index is out of range";
                }
                return false;
            }
            const std::size_t base = static_cast<std::size_t>(index) * 3;
            const ClipVertex vertex{vertices[base], vertices[base + 1], vertices[base + 2]};
            if (!std::isfinite(vertex.x) || !std::isfinite(vertex.y) || !std::isfinite(vertex.z)) {
                if (error != nullptr) {
                    *error = "nav geometry contains a non-finite vertex";
                }
                return false;
            }
            polygon.push_back(vertex);
        }

        for (int axis = 0; axis < 3 && polygon.size() >= 3; ++axis) {
            for (int side = 0; side < 2 && polygon.size() >= 3; ++side) {
                const bool lower = side == 0;
                const float bound =
                    axis == 0 ? (lower ? min.x : max.x)
                              : (axis == 1 ? (lower ? min.y : max.y) : (lower ? min.z : max.z));
                next.clear();
                for (std::size_t index = 0; index < polygon.size(); ++index) {
                    const ClipVertex& first = polygon[index];
                    const ClipVertex& second = polygon[(index + 1) % polygon.size()];
                    const float firstCoordinate = coordinate(first, axis);
                    const float secondCoordinate = coordinate(second, axis);
                    const bool firstInside =
                        lower ? firstCoordinate >= bound : firstCoordinate <= bound;
                    const bool secondInside =
                        lower ? secondCoordinate >= bound : secondCoordinate <= bound;
                    if (firstInside) {
                        next.push_back(first);
                    }
                    if (firstInside != secondInside) {
                        const float delta = secondCoordinate - firstCoordinate;
                        if (std::abs(delta) > 1.0e-12F) {
                            const float t =
                                std::clamp((bound - firstCoordinate) / delta, 0.0F, 1.0F);
                            next.push_back(interpolate(first, second, t));
                        }
                    }
                }
                polygon.swap(next);
            }
        }
        for (std::size_t index = 1; index + 1 < polygon.size(); ++index) {
            output.push_back(polygon[0]);
            output.push_back(polygon[index]);
            output.push_back(polygon[index + 1]);
        }
    }

    vertices.clear();
    vertices.reserve(output.size() * 3);
    for (const ClipVertex& vertex : output) {
        vertices.push_back(vertex.x);
        vertices.push_back(vertex.y);
        vertices.push_back(vertex.z);
    }
    indices.clear();
    indices.reserve(output.size());
    for (std::size_t index = 0; index < output.size(); ++index) {
        indices.push_back(static_cast<std::int32_t>(index));
    }
    return true;
}

bool collectNavCollisionGeometry(World& world, const NavCollisionGeometryOptions& options,
                                 std::vector<float>& vertices, std::vector<std::int32_t>& indices,
                                 std::string* error) {
    vertices.clear();
    indices.clear();
    if (error != nullptr) {
        error->clear();
    }

    for (const entt::entity entity : world.registry().view<const HeightFieldCollider>()) {
        if (world.registry().try_get<CompoundCollider>(entity) != nullptr) {
            continue;
        }
        const auto& heightField = world.registry().get<HeightFieldCollider>(entity);
        if (heightField.trigger && !options.includeTriggers) {
            continue;
        }
        if (!options.includeDynamic && dynamic(world, entity)) {
            continue;
        }
        if (!layerIncluded(heightField.layer, options)) {
            continue;
        }
        const std::size_t before = indices.size();
        appendHeightField(world, entity, heightField, vertices, indices, error);
        if (indices.size() == before && error != nullptr && !error->empty()) {
            return false;
        }
    }

    for (const entt::entity entity : world.registry().view<const CompoundCollider>()) {
        const auto& compound = world.registry().get<CompoundCollider>(entity);
        if (compound.trigger && !options.includeTriggers) {
            continue;
        }
        if (!options.includeDynamic && dynamic(world, entity)) {
            continue;
        }
        if (!layerIncluded(compound.layer, options)) {
            continue;
        }
        const Mat4 transform = entityWorldMatrix(world, entity);
        for (const CompoundPart& part : compound.parts) {
            appendPart(transform, part, vertices, indices, error);
            if (error != nullptr && !error->empty()) {
                return false;
            }
        }
    }

    for (const entt::entity entity : world.registry().view<const Collider>()) {
        if (world.registry().try_get<CompoundCollider>(entity) != nullptr ||
            world.registry().try_get<HeightFieldCollider>(entity) != nullptr) {
            continue;
        }
        const auto& collider = world.registry().get<Collider>(entity);
        if (collider.trigger && !options.includeTriggers) {
            continue;
        }
        if (!options.includeDynamic && dynamic(world, entity)) {
            continue;
        }
        if (!layerIncluded(collider.layer, options)) {
            continue;
        }
        collectCollider(world, entity, collider, vertices, indices, error);
        if (error != nullptr && !error->empty()) {
            return false;
        }
    }
    return true;
}

} // namespace hbn::nav
