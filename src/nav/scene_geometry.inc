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
        Vec3 min{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                 std::numeric_limits<float>::max()};
        Vec3 max{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(),
                 std::numeric_limits<float>::lowest()};
        for (const Vec3& vertex : part.vertices) {
            min.x = std::min(min.x, vertex.x);
            min.y = std::min(min.y, vertex.y);
            min.z = std::min(min.z, vertex.z);
            max.x = std::max(max.x, vertex.x);
            max.y = std::max(max.y, vertex.y);
            max.z = std::max(max.z, vertex.z);
        }
        appendBoundsBox(partTransform,
                        Vec3{min.x + part.center.x, min.y + part.center.y, min.z + part.center.z},
                        Vec3{max.x - min.x, max.y - min.y, max.z - min.z}, vertices, indices,
                        error);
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
        Vec3 min{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                 std::numeric_limits<float>::max()};
        Vec3 max{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(),
                 std::numeric_limits<float>::lowest()};
        for (const Vec3& vertex : mesh->vertices) {
            min.x = std::min(min.x, vertex.x);
            min.y = std::min(min.y, vertex.y);
            min.z = std::min(min.z, vertex.z);
            max.x = std::max(max.x, vertex.x);
            max.y = std::max(max.y, vertex.y);
            max.z = std::max(max.z, vertex.z);
        }
        appendBoundsBox(
            transform,
            Vec3{min.x + collider.center.x, min.y + collider.center.y, min.z + collider.center.z},
            Vec3{max.x - min.x, max.y - min.y, max.z - min.z}, vertices, indices, error);
        return;
    }
    appendBox(transform, collider.center, collider.size, vertices, indices, error);
}

} // namespace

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
