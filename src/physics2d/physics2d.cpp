#include <hbn/physics2d/physics2d.hpp>

#include <hbn/scene/components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#include <box2d/box2d.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace hbn::physics2d {
namespace {

constexpr float kEpsilon = 1.0e-5F;
constexpr float kMinExtent = 1.0e-3F;
constexpr std::uintptr_t kOneWayShapeMarker = 1U;

void* oneWayShapeData() noexcept {
    return reinterpret_cast<void*>(kOneWayShapeMarker);
}

bool isOneWayShape(const b2ShapeId shape) noexcept {
    return b2Shape_GetUserData(shape) == oneWayShapeData();
}

b2Vec2 toBox2D(const Vec2 value) noexcept { return b2Vec2{value.x, value.y}; }

Vec2 fromBox2D(const b2Vec2 value) noexcept { return Vec2{value.x, value.y}; }

b2Vec2 transformPoint(const b2Transform& transform, const b2Vec2 point) noexcept {
    return b2Vec2{transform.p.x + transform.q.c * point.x - transform.q.s * point.y,
                  transform.p.y + transform.q.s * point.x + transform.q.c * point.y};
}

bool finite(const Vec2 value) noexcept { return std::isfinite(value.x) && std::isfinite(value.y); }

float yawFromQuat(const Quat rotation) noexcept {
    const float sinYaw = 2.0F * (rotation.w * rotation.z + rotation.x * rotation.y);
    const float cosYaw = 1.0F - 2.0F * (rotation.y * rotation.y + rotation.z * rotation.z);
    return std::atan2(sinYaw, cosYaw);
}

Quat quatFromYaw(const float yaw) noexcept {
    const float half = yaw * 0.5F;
    return Quat{0.0F, 0.0F, std::sin(half), std::cos(half)};
}

b2BodyType toBox2D(const MotionType type) noexcept {
    switch (type) {
    case MotionType::Static:
        return b2_staticBody;
    case MotionType::Kinematic:
        return b2_kinematicBody;
    case MotionType::Dynamic:
        return b2_dynamicBody;
    }
    return b2_staticBody;
}

void mix(std::uint64_t& hash, const std::uint64_t value) noexcept {
    hash ^= value;
    hash *= 1099511628211ULL;
}

void mixFloat(std::uint64_t& hash, const float value) noexcept {
    std::uint32_t bits = 0;
    static_assert(sizeof(bits) == sizeof(value));
    std::memcpy(&bits, &value, sizeof(bits));
    mix(hash, bits);
}

void mixVec2(std::uint64_t& hash, const Vec2 value) noexcept {
    mixFloat(hash, value.x);
    mixFloat(hash, value.y);
}

bool usesSpriteMesh(const Collider2D* collider, const MeshCollision* mesh) noexcept {
    return mesh != nullptr && mesh->vertices.size() >= 3U && !mesh->indices.empty() &&
           (collider == nullptr || collider->shape == Collider2DShape::Sprite);
}

std::uint64_t bodyHash(const RigidBody2D* body) noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    mix(hash, body != nullptr ? 1ULL : 0ULL);
    if (body != nullptr) {
        mix(hash, body->enabled ? 1ULL : 0ULL);
    }
    return hash;
}

std::uint64_t meshShapeHash(const MeshCollision& mesh) noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    mix(hash, mesh.revision);
    mix(hash, static_cast<std::uint64_t>(mesh.vertices.size()));
    for (const Vec3 point : mesh.vertices) {
        mixFloat(hash, point.x);
        mixFloat(hash, point.y);
        mixFloat(hash, point.z);
    }
    mix(hash, static_cast<std::uint64_t>(mesh.indices.size()));
    for (const std::uint32_t index : mesh.indices) {
        mix(hash, index);
    }
    return hash;
}

std::uint64_t colliderShapeHash(const Collider2D* collider,
                               const MeshCollision* mesh) noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    mix(hash, collider != nullptr ? 1ULL : 0ULL);
    if (collider != nullptr) {
        mix(hash, static_cast<std::uint64_t>(collider->shape));
        mixVec2(hash, collider->size);
        mixFloat(hash, collider->radius);
        mixVec2(hash, collider->offset);
        mix(hash, static_cast<std::uint64_t>(collider->points.size()));
        for (const Vec2 point : collider->points) {
            mixVec2(hash, point);
        }
        mix(hash, collider->trigger ? 1ULL : 0ULL);
        mix(hash, collider->enabled ? 1ULL : 0ULL);
        mixFloat(hash, collider->friction);
        mixFloat(hash, collider->restitution);
        mix(hash, collider->layer);
        mix(hash, collider->mask);
        mix(hash, collider->oneWay ? 1ULL : 0ULL);
    }
    if (usesSpriteMesh(collider, mesh)) {
        mix(hash, meshShapeHash(*mesh));
    }
    return hash;
}

std::uint64_t jointTopologyHash(const Joint2D& joint, const b2BodyId first,
                                 const b2BodyId second) noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    mix(hash, joint.connected.value);
    mix(hash, static_cast<std::uint64_t>(joint.kind));
    mixVec2(hash, joint.anchorA);
    mixVec2(hash, joint.anchorB);
    mixVec2(hash, joint.axis);
    mix(hash, joint.collideConnected ? 1ULL : 0ULL);
    mix(hash, static_cast<std::uint64_t>(first.index1));
    mix(hash, static_cast<std::uint64_t>(first.generation));
    mix(hash, static_cast<std::uint64_t>(second.index1));
    mix(hash, static_cast<std::uint64_t>(second.generation));
    return hash;
}

std::uint64_t jointSettingsHash(const Joint2D& joint) noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    mixFloat(hash, joint.length);
    mix(hash, joint.enableLimit ? 1ULL : 0ULL);
    mixFloat(hash, joint.minLimit);
    mixFloat(hash, joint.maxLimit);
    mix(hash, joint.enableMotor ? 1ULL : 0ULL);
    mixFloat(hash, joint.motorSpeed);
    mixFloat(hash, joint.maxMotorForce);
    mixFloat(hash, joint.frequency);
    mixFloat(hash, joint.damping);
    return hash;
}

bool updateBox2DJointSettings(const Joint2D& joint, const b2JointId jointId) {
    if (B2_IS_NULL(jointId)) {
        return false;
    }
    const float minLimit = std::isfinite(joint.minLimit) ? joint.minLimit : 0.0F;
    const float maxLimit = std::isfinite(joint.maxLimit) ? joint.maxLimit : minLimit;
    const float maxForce = std::max(std::isfinite(joint.maxMotorForce) ? joint.maxMotorForce : 0.0F,
                                    0.0F);
    switch (joint.kind) {
    case Joint2DKind::Distance: {
        const float length = joint.length > kEpsilon ? joint.length : 1.0F;
        b2DistanceJoint_SetLength(jointId, length);
        const bool spring = joint.frequency > kEpsilon;
        b2DistanceJoint_EnableSpring(jointId, spring);
        if (spring) {
            b2DistanceJoint_SetSpringHertz(jointId, joint.frequency);
            b2DistanceJoint_SetSpringDampingRatio(jointId, joint.damping);
        }
        b2DistanceJoint_EnableLimit(jointId, joint.enableLimit);
        b2DistanceJoint_SetLengthRange(jointId, std::max(minLimit, 0.0F),
                                       std::max(maxLimit, std::max(minLimit, 0.0F)));
        b2DistanceJoint_EnableMotor(jointId, joint.enableMotor);
        if (joint.enableMotor) {
            b2DistanceJoint_SetMotorSpeed(jointId, joint.motorSpeed);
            b2DistanceJoint_SetMaxMotorForce(jointId, maxForce);
        }
        break;
    }
    case Joint2DKind::Revolute:
        b2RevoluteJoint_EnableLimit(jointId, joint.enableLimit);
        b2RevoluteJoint_SetLimits(jointId, minLimit, std::max(maxLimit, minLimit));
        b2RevoluteJoint_EnableMotor(jointId, joint.enableMotor);
        if (joint.enableMotor) {
            b2RevoluteJoint_SetMotorSpeed(jointId, joint.motorSpeed);
            b2RevoluteJoint_SetMaxMotorTorque(jointId, maxForce);
        }
        break;
    case Joint2DKind::Prismatic:
        b2PrismaticJoint_EnableLimit(jointId, joint.enableLimit);
        b2PrismaticJoint_SetLimits(jointId, minLimit, std::max(maxLimit, minLimit));
        b2PrismaticJoint_EnableMotor(jointId, joint.enableMotor);
        if (joint.enableMotor) {
            b2PrismaticJoint_SetMotorSpeed(jointId, joint.motorSpeed);
            b2PrismaticJoint_SetMaxMotorForce(jointId, maxForce);
        }
        break;
    case Joint2DKind::Weld:
        b2WeldJoint_SetLinearHertz(jointId, joint.frequency);
        b2WeldJoint_SetLinearDampingRatio(jointId, joint.damping);
        b2WeldJoint_SetAngularHertz(jointId, joint.frequency);
        b2WeldJoint_SetAngularDampingRatio(jointId, joint.damping);
        break;
    case Joint2DKind::Wheel: {
        const bool spring = joint.frequency > kEpsilon;
        b2WheelJoint_EnableSpring(jointId, spring);
        if (spring) {
            b2WheelJoint_SetSpringHertz(jointId, joint.frequency);
            b2WheelJoint_SetSpringDampingRatio(jointId, joint.damping);
        }
        b2WheelJoint_EnableLimit(jointId, joint.enableLimit);
        b2WheelJoint_SetLimits(jointId, minLimit, std::max(maxLimit, minLimit));
        b2WheelJoint_EnableMotor(jointId, joint.enableMotor);
        if (joint.enableMotor) {
            b2WheelJoint_SetMotorSpeed(jointId, joint.motorSpeed);
            b2WheelJoint_SetMaxMotorTorque(jointId, maxForce);
        }
        break;
    }
    }
    return true;
}

std::uint64_t vehicleComponentHash(const WheeledVehicle2D& vehicle) noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    mixFloat(hash, vehicle.motorSpeed);
    mix(hash, static_cast<std::uint64_t>(vehicle.wheels.size()));
    for (const WheeledVehicle2DWheel& wheel : vehicle.wheels) {
        mix(hash, wheel.wheel.value);
        mixVec2(hash, wheel.anchorA);
        mixVec2(hash, wheel.anchorB);
        mixVec2(hash, wheel.axis);
        mixFloat(hash, wheel.frequency);
        mixFloat(hash, wheel.damping);
        mix(hash, wheel.enableLimit ? 1ULL : 0ULL);
        mixFloat(hash, wheel.minLimit);
        mixFloat(hash, wheel.maxLimit);
        mix(hash, wheel.enableMotor ? 1ULL : 0ULL);
        mixFloat(hash, wheel.maxMotorTorque);
        mix(hash, wheel.drive ? 1ULL : 0ULL);
    }
    return hash;
}

b2ShapeDef shapeDefFor(const Collider2D* collider, const std::uint64_t layerMask) noexcept {
    b2ShapeDef def = b2DefaultShapeDef();
    def.density = 1.0F;
    def.material.friction = collider != nullptr ? collider->friction : 0.6F;
    def.material.restitution = collider != nullptr ? collider->restitution : 0.0F;
    const std::uint32_t layer = collider != nullptr ? collider->layer : 0U;
    const std::uint32_t mask = collider != nullptr ? collider->mask : 0xffffffffU;
    def.filter.categoryBits = 1ULL << (layer & 63U);
    def.filter.maskBits = static_cast<std::uint64_t>(mask) & layerMask;
    const bool trigger = collider != nullptr && collider->trigger;
    def.isSensor = trigger;
    def.enableContactEvents = !trigger;
    // Both the sensor and its visitor must opt in to sensor events in Box2D v3.
    def.enableSensorEvents = true;
    def.userData = collider != nullptr && collider->oneWay ? oneWayShapeData() : nullptr;
    // Pre-solve is evaluated on the dynamic shape; enable it for every solid shape so
    // one-way static/kinematic platforms can reject contacts from their underside.
    def.enablePreSolveEvents = !trigger;
    return def;
}

float shapeExtent(const float value) noexcept { return std::max(std::fabs(value), kMinExtent); }

bool createPolygonShape(const b2BodyId body, const b2ShapeDef& def, const b2Polygon& polygon,
                        std::uint32_t& shapeCount) {
    if (polygon.count < 3) {
        return false;
    }
    const b2ShapeId id = b2CreatePolygonShape(body, &def, &polygon);
    if (!B2_IS_NULL(id)) {
        ++shapeCount;
        return true;
    }
    return false;
}

using MeshPart = std::vector<std::uint32_t>;
using MeshEdge = std::pair<std::uint32_t, std::uint32_t>;

MeshEdge meshEdgeKey(const std::uint32_t first, const std::uint32_t second) noexcept {
    return first < second ? MeshEdge{first, second} : MeshEdge{second, first};
}

float meshCross(const MeshCollision& mesh, const std::uint32_t a, const std::uint32_t b,
                const std::uint32_t c) noexcept {
    return (mesh.vertices[b].x - mesh.vertices[a].x) *
               (mesh.vertices[c].y - mesh.vertices[a].y) -
           (mesh.vertices[b].y - mesh.vertices[a].y) *
               (mesh.vertices[c].x - mesh.vertices[a].x);
}

float meshPartArea(const MeshCollision& mesh, const MeshPart& part) noexcept {
    float area = 0.0F;
    for (std::size_t index = 0; index < part.size(); ++index) {
        const Vec3& current = mesh.vertices[part[index]];
        const Vec3& next = mesh.vertices[part[(index + 1U) % part.size()]];
        area += current.x * next.y - next.x * current.y;
    }
    return area * 0.5F;
}

float meshPartPerimeter(const MeshCollision& mesh, const MeshPart& part) noexcept {
    float perimeter = 0.0F;
    for (std::size_t index = 0; index < part.size(); ++index) {
        const Vec3& current = mesh.vertices[part[index]];
        const Vec3& next = mesh.vertices[part[(index + 1U) % part.size()]];
        const float dx = next.x - current.x;
        const float dy = next.y - current.y;
        perimeter += std::sqrt(dx * dx + dy * dy);
    }
    return perimeter;
}

bool meshPartConvex(const MeshCollision& mesh, const MeshPart& part) noexcept {
    if (part.size() < 3U || part.size() > B2_MAX_POLYGON_VERTICES) {
        return false;
    }
    for (std::size_t index = 0; index < part.size(); ++index) {
        if (meshCross(mesh, part[(index + part.size() - 1U) % part.size()], part[index],
                      part[(index + 1U) % part.size()]) < -kEpsilon) {
            return false;
        }
    }
    return true;
}

bool mergeMeshParts(const MeshCollision& mesh, const MeshPart& first, const MeshPart& second,
                    MeshPart& merged) {
    std::map<MeshEdge, std::size_t> secondEdges;
    for (std::size_t index = 0; index < second.size(); ++index) {
        secondEdges.emplace(MeshEdge{second[index], second[(index + 1U) % second.size()]}, index);
    }
    for (std::size_t index = 0; index < first.size(); ++index) {
        const std::uint32_t u = first[index];
        const std::uint32_t v = first[(index + 1U) % first.size()];
        const auto found = secondEdges.find(MeshEdge{v, u});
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
        if (meshPartConvex(mesh, merged) && meshPartArea(mesh, merged) > kEpsilon) {
            return true;
        }
    }
    merged.clear();
    return false;
}

std::vector<MeshPart> buildMeshParts(const MeshCollision& mesh) {
    std::vector<MeshPart> parts;
    for (std::size_t index = 0; index + 2U < mesh.indices.size(); index += 3U) {
        const std::uint32_t i0 = mesh.indices[index];
        const std::uint32_t i1 = mesh.indices[index + 1U];
        const std::uint32_t i2 = mesh.indices[index + 2U];
        if (i0 >= mesh.vertices.size() || i1 >= mesh.vertices.size() ||
            i2 >= mesh.vertices.size()) {
            continue;
        }
        MeshPart part{i0, i1, i2};
        if (meshPartArea(mesh, part) < 0.0F) {
            std::swap(part[1], part[2]);
        }
        if (std::fabs(meshPartArea(mesh, part)) <= kEpsilon) {
            continue;
        }
        parts.push_back(std::move(part));
    }

    while (true) {
        std::map<MeshEdge, std::vector<std::size_t>> adjacency;
        for (std::size_t partIndex = 0; partIndex < parts.size(); ++partIndex) {
            const MeshPart& part = parts[partIndex];
            for (std::size_t edgeIndex = 0; edgeIndex < part.size(); ++edgeIndex) {
                adjacency[meshEdgeKey(part[edgeIndex],
                                      part[(edgeIndex + 1U) % part.size()])]
                    .push_back(partIndex);
            }
        }
        struct Candidate {
            std::size_t first = 0;
            std::size_t second = 0;
            float perimeterDelta = 0.0F;
            float area = 0.0F;
            MeshPart merged;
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
            if (!mergeMeshParts(mesh, parts[candidate.first], parts[candidate.second],
                                candidate.merged)) {
                continue;
            }
            candidate.perimeterDelta =
                meshPartPerimeter(mesh, candidate.merged) -
                meshPartPerimeter(mesh, parts[candidate.first]) -
                meshPartPerimeter(mesh, parts[candidate.second]);
            candidate.area = meshPartArea(mesh, candidate.merged);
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
        std::vector<MeshPart> next;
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

float polygonCross(const Vec2 a, const Vec2 b, const Vec2 c) noexcept {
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

bool polygonPointInTriangle(const Vec2 point, const Vec2 a, const Vec2 b, const Vec2 c) noexcept {
    return polygonCross(a, b, point) >= -kEpsilon &&
           polygonCross(b, c, point) >= -kEpsilon &&
           polygonCross(c, a, point) >= -kEpsilon;
}

bool buildPolygonMesh(std::vector<Vec2> points, MeshCollision& mesh) {
    std::vector<Vec2> contour;
    contour.reserve(points.size());
    for (const Vec2 point : points) {
        if (!finite(point)) {
            return false;
        }
        if (!contour.empty()) {
            const Vec2 delta{point.x - contour.back().x, point.y - contour.back().y};
            if (delta.x * delta.x + delta.y * delta.y <= kEpsilon * kEpsilon) {
                continue;
            }
        }
        contour.push_back(point);
    }
    if (contour.size() > 1U) {
        const Vec2 delta{contour.front().x - contour.back().x,
                         contour.front().y - contour.back().y};
        if (delta.x * delta.x + delta.y * delta.y <= kEpsilon * kEpsilon) {
            contour.pop_back();
        }
    }
    if (contour.size() < 3U) {
        return false;
    }

    const float area = polygonArea(contour);
    if (std::fabs(area) <= kEpsilon) {
        return false;
    }
    if (area < 0.0F) {
        std::reverse(contour.begin(), contour.end());
    }

    std::vector<std::size_t> remaining(contour.size());
    for (std::size_t index = 0; index < remaining.size(); ++index) {
        remaining[index] = index;
    }
    std::vector<std::uint32_t> indices;
    indices.reserve((contour.size() - 2U) * 3U);
    while (remaining.size() > 3U) {
        bool foundEar = false;
        for (std::size_t index = 0; index < remaining.size(); ++index) {
            const std::size_t previous =
                remaining[(index + remaining.size() - 1U) % remaining.size()];
            const std::size_t current = remaining[index];
            const std::size_t next = remaining[(index + 1U) % remaining.size()];
            const Vec2 a = contour[previous];
            const Vec2 b = contour[current];
            const Vec2 c = contour[next];
            if (polygonCross(a, b, c) <= kEpsilon) {
                continue;
            }
            bool containsPoint = false;
            for (const std::size_t candidate : remaining) {
                if (candidate == previous || candidate == current || candidate == next) {
                    continue;
                }
                if (polygonPointInTriangle(contour[candidate], a, b, c)) {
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
            return false;
        }
    }
    indices.push_back(static_cast<std::uint32_t>(remaining[0]));
    indices.push_back(static_cast<std::uint32_t>(remaining[1]));
    indices.push_back(static_cast<std::uint32_t>(remaining[2]));

    mesh = {};
    mesh.vertices.reserve(contour.size());
    for (const Vec2 point : contour) {
        mesh.vertices.push_back(Vec3{point.x, point.y, 0.0F});
    }
    mesh.indices = std::move(indices);
    return true;
}

bool createMeshShapes(const b2BodyId body, const b2ShapeDef& def, const MeshCollision& mesh,
                      const Vec2 offset, std::uint32_t& shapeCount) {
    if (mesh.vertices.size() < 3U || mesh.indices.size() < 3U) {
        return false;
    }
    bool created = false;
    for (const MeshPart& part : buildMeshParts(mesh)) {
        std::vector<b2Vec2> points;
        points.reserve(part.size());
        for (const std::uint32_t index : part) {
            points.push_back(b2Vec2{mesh.vertices[index].x + offset.x,
                                    mesh.vertices[index].y + offset.y});
        }
        if (points.size() < 3U) {
            continue;
        }
        const b2Hull hull = b2ComputeHull(points.data(), static_cast<int>(points.size()));
        if (hull.count < 3) {
            continue;
        }
        const b2Polygon polygon = b2MakePolygon(&hull, 0.0F);
        created = createPolygonShape(body, def, polygon, shapeCount) || created;
    }
    return created;
}

std::uint32_t createBodyShapes(const b2BodyId body, const RigidBody2D* bodyComponent,
                               const Collider2D* collider, const MeshCollision* mesh,
                               const std::uint64_t layerMask) {
    std::uint32_t shapeCount = 0;
    b2ShapeDef def = shapeDefFor(collider, layerMask);
    const Vec2 offset = collider != nullptr ? collider->offset : Vec2{};

    if (usesSpriteMesh(collider, mesh)) {
        createMeshShapes(body, def, *mesh, offset, shapeCount);
    } else if (collider != nullptr) {
        switch (collider->shape) {
        case Collider2DShape::Box: {
            const b2Polygon polygon = b2MakeOffsetBox(shapeExtent(collider->size.x * 0.5F),
                                                      shapeExtent(collider->size.y * 0.5F),
                                                      toBox2D(offset), b2Rot_identity);
            createPolygonShape(body, def, polygon, shapeCount);
            break;
        }
        case Collider2DShape::Circle: {
            b2Circle circle{toBox2D(offset), shapeExtent(collider->radius)};
            const b2ShapeId id = b2CreateCircleShape(body, &def, &circle);
            if (!B2_IS_NULL(id)) {
                ++shapeCount;
            }
            break;
        }
        case Collider2DShape::Capsule: {
            const float radius = shapeExtent(collider->radius);
            const float halfHeight = std::max(shapeExtent(collider->size.y * 0.5F) - radius, 0.0F);
            b2Capsule capsule{b2Vec2{offset.x, offset.y - halfHeight},
                              b2Vec2{offset.x, offset.y + halfHeight}, radius};
            const b2ShapeId id = b2CreateCapsuleShape(body, &def, &capsule);
            if (!B2_IS_NULL(id)) {
                ++shapeCount;
            }
            break;
        }
        case Collider2DShape::Polygon: {
            bool decomposed = false;
            if (collider->points.size() >= 3U) {
                MeshCollision polygonMesh;
                if (buildPolygonMesh(collider->points, polygonMesh)) {
                    createMeshShapes(body, def, polygonMesh, offset, shapeCount);
                    decomposed = shapeCount > 0U;
                }
            }
            if (!decomposed) {
                std::vector<b2Vec2> points;
                points.reserve(collider->points.size());
                for (const Vec2 point : collider->points) {
                    points.push_back(b2Vec2{point.x + offset.x, point.y + offset.y});
                }
                const b2Hull hull = b2ComputeHull(points.data(), static_cast<int>(points.size()));
                if (hull.count >= 3) {
                    const b2Polygon polygon = b2MakePolygon(&hull, 0.0F);
                    createPolygonShape(body, def, polygon, shapeCount);
                }
            }
            if (shapeCount == 0U) {
                const b2Polygon polygon = b2MakeOffsetBox(shapeExtent(collider->size.x * 0.5F),
                                                          shapeExtent(collider->size.y * 0.5F),
                                                          toBox2D(offset), b2Rot_identity);
                createPolygonShape(body, def, polygon, shapeCount);
            }
            break;
        }
        case Collider2DShape::Edge: {
            if (collider->points.size() >= 2U) {
                b2ShapeDef edgeDef = def;
                edgeDef.density = 0.0F;
                for (std::size_t index = 0; index + 1U < collider->points.size(); ++index) {
                    const Vec2 first = collider->points[index];
                    const Vec2 second = collider->points[index + 1U];
                    b2Segment segment{b2Vec2{first.x + offset.x, first.y + offset.y},
                                      b2Vec2{second.x + offset.x, second.y + offset.y}};
                    const b2ShapeId id = b2CreateSegmentShape(body, &edgeDef, &segment);
                    if (!B2_IS_NULL(id)) {
                        ++shapeCount;
                    }
                }
            }
            break;
        }
        case Collider2DShape::Sprite:
            if (mesh != nullptr) {
                createMeshShapes(body, def, *mesh, offset, shapeCount);
            }
            if (shapeCount == 0U) {
                const b2Polygon polygon = b2MakeOffsetBox(shapeExtent(collider->size.x * 0.5F),
                                                          shapeExtent(collider->size.y * 0.5F),
                                                          toBox2D(offset), b2Rot_identity);
                createPolygonShape(body, def, polygon, shapeCount);
            }
            break;
        }
    } else if (bodyComponent != nullptr && mesh != nullptr) {
        createMeshShapes(body, def, *mesh, {}, shapeCount);
    }

    if (bodyComponent != nullptr && bodyComponent->motionType == MotionType::Dynamic &&
        bodyComponent->mass > kEpsilon && shapeCount > 0U) {
        b2MassData mass = b2Body_GetMassData(body);
        if (mass.mass > kEpsilon) {
            const float scale = bodyComponent->mass / mass.mass;
            mass.mass = bodyComponent->mass;
            mass.rotationalInertia *= scale;
            b2Body_SetMassData(body, mass);
        }
    }
    return shapeCount;
}

struct RaycastContext {
    PersistentId ignore{};
    b2Vec2 origin{};
    float maxDistance = 0.0F;
    bool hit = false;
    PersistentId target{};
    b2Vec2 point{};
    b2Vec2 normal{};
    float fraction = 1.0F;
};

float raycastCallback(const b2ShapeId shapeId, const b2Vec2 point, const b2Vec2 normal,
                      const float fraction, void* userData) {
    auto* context = static_cast<RaycastContext*>(userData);
    if (context == nullptr || fraction > context->fraction) {
        return 1.0F;
    }
    const b2BodyId body = b2Shape_GetBody(shapeId);
    if (B2_IS_NULL(body)) {
        return 1.0F;
    }
    const auto raw = reinterpret_cast<std::uintptr_t>(b2Body_GetUserData(body));
    const PersistentId target{static_cast<PersistentId::Value>(raw)};
    if (target == context->ignore) {
        return 1.0F;
    }
    context->hit = true;
    context->target = target;
    context->point = point;
    context->normal = normal;
    context->fraction = fraction;
    return fraction;
}

using ShapePair = std::tuple<std::uint64_t, std::uint64_t>;
using BodyContactKey = std::tuple<std::uint64_t, std::uint64_t, bool>;

std::uint64_t shapeKey(const b2ShapeId shape) noexcept {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(shape.index1)) << 32U) |
           (static_cast<std::uint64_t>(shape.world0) << 16U) | shape.generation;
}

ShapePair shapePairKey(const b2ShapeId first, const b2ShapeId second) noexcept {
    const std::uint64_t firstKey = shapeKey(first);
    const std::uint64_t secondKey = shapeKey(second);
    return firstKey <= secondKey ? ShapePair{firstKey, secondKey}
                                 : ShapePair{secondKey, firstKey};
}

BodyContactKey bodyContactKey(const PersistentId first, const PersistentId second,
                              const bool sensor) noexcept {
    return first.value <= second.value
               ? BodyContactKey{first.value, second.value, sensor}
               : BodyContactKey{second.value, first.value, sensor};
}

void addBodyContact(
    std::map<BodyContactKey, Physics2DContact>& contacts, const bool sensor,
    const Physics2DContact& contact) {
    contacts.insert_or_assign(bodyContactKey(contact.first, contact.second, sensor), contact);
}

} // namespace

struct MoverContext {
    PersistentId ignore{};
    std::array<b2CollisionPlane, 64> planes{};
    int count = 0;
    b2Vec2 groundNormal{0.0F, 0.0F};
    b2Vec2 groundVelocity{0.0F, 0.0F};
    bool groundHit = false;
};

bool collectMoverPlane(const b2ShapeId shapeId, const b2PlaneResult* plane, void* userData) {
    auto* context = static_cast<MoverContext*>(userData);
    if (context == nullptr || plane == nullptr || !plane->hit) {
        return true;
    }
    const b2BodyId body = b2Shape_GetBody(shapeId);
    if (!B2_IS_NULL(body)) {
        const auto raw = reinterpret_cast<std::uintptr_t>(b2Body_GetUserData(body));
        if (context->ignore.valid() &&
            PersistentId{static_cast<PersistentId::Value>(raw)} == context->ignore) {
            return true;
        }
    }
    if (context->count < static_cast<int>(context->planes.size())) {
        b2CollisionPlane& target = context->planes[static_cast<std::size_t>(context->count++)];
        target.plane = plane->plane;
        target.pushLimit = std::numeric_limits<float>::max();
        target.push = 0.0F;
        target.clipVelocity = true;
    }
    if (plane->plane.normal.y > context->groundNormal.y) {
        context->groundNormal = plane->plane.normal;
        context->groundHit = plane->plane.normal.y > 0.0F;
        context->groundVelocity = b2Vec2{0.0F, 0.0F};
        if (!B2_IS_NULL(body)) {
            context->groundVelocity = b2Body_GetLinearVelocity(body);
        }
    }
    return true;
}

struct Physics2DWorld::Impl {
    struct BodyRecord {
        b2BodyId body{};
        std::uint64_t configHash = 0;
        std::uint64_t shapeHash = 0;
        MotionType motionType = MotionType::Static;
        bool dynamic = false;
        bool kinematic = false;
        float mass = 0.0F;
        float gravityScale = 0.0F;
        float linearDamping = 0.0F;
        float angularDamping = 0.0F;
        bool fixedRotation = false;
        bool continuous = false;
        Vec2 lastPosition{};
        float lastYaw = 0.0F;
        std::uint32_t layer = 0;
        std::uint32_t mask = 0xffffffffU;
        std::uint64_t effectiveMask = 0xffffffffffffffffULL;

        void updateLayerMask(const std::uint64_t layerMask, const b2BodyId bodyId) {
            const std::uint64_t effective = static_cast<std::uint64_t>(mask) & layerMask;
            if (effective == effectiveMask || B2_IS_NULL(bodyId)) {
                return;
            }
            const int capacity = b2Body_GetShapeCount(bodyId);
            if (capacity <= 0) {
                effectiveMask = effective;
                return;
            }
            std::vector<b2ShapeId> shapes(static_cast<std::size_t>(capacity));
            const int count = b2Body_GetShapes(bodyId, shapes.data(), capacity);
            for (int index = 0; index < count; ++index) {
                b2Filter filter = b2Shape_GetFilter(shapes[static_cast<std::size_t>(index)]);
                filter.maskBits = effective;
                b2Shape_SetFilter(shapes[static_cast<std::size_t>(index)], filter);
            }
            effectiveMask = effective;
        }
    };

    struct JointRecord {
        b2JointId joint{};
        std::uint64_t hash = 0;
        std::uint64_t settingsHash = 0;
        PersistentId first{};
        PersistentId second{};
        bool runtime = false;
        Physics2DJointType type = Physics2DJointType::Distance;
        Vec2 anchorA{};
        Vec2 anchorB{};
        Vec2 axis{};
        float length = 0.0F;
    };

    struct VehicleRecord {
        PersistentId chassis{};
        std::vector<PersistentId> wheels;
        std::vector<b2JointId> joints;
        std::vector<bool> driven;
        bool component = false;
        std::uint64_t componentHash = 0;
    };

    b2WorldId world{};
    Physics2DConfig config{};
    std::unordered_map<PersistentId, BodyRecord> bodies;
    std::unordered_map<PersistentId, JointRecord> joints;
    std::unordered_map<PersistentId, VehicleRecord> vehicles;
    std::array<std::uint64_t, 32> layerMasks{};
    std::map<std::tuple<std::uint64_t, std::uint64_t>, Physics2DContact> solidContacts;
    std::map<std::tuple<std::uint64_t, std::uint64_t>, Physics2DContact> sensorContacts;
    struct CharacterRecord {
        Vec2 velocity{};
        bool grounded = false;
    };
    std::unordered_map<PersistentId, CharacterRecord> characters;
    std::vector<Physics2DContact> contacts;
    std::vector<Physics2DContactEvent> contactEvents;
    Physics2DStats stats{};

    void removeJointsForBody(const PersistentId id) {
        for (auto it = joints.begin(); it != joints.end();) {
            if (it->second.first != id && it->second.second != id) {
                ++it;
                continue;
            }
            if (B2_IS_NON_NULL(it->second.joint)) {
                b2DestroyJoint(it->second.joint);
            }
            it = joints.erase(it);
        }
    }

    void destroyVehicleJoints(VehicleRecord& vehicle) {
        for (const b2JointId joint : vehicle.joints) {
            if (B2_IS_NON_NULL(joint)) {
                b2DestroyJoint(joint);
            }
        }
        vehicle.wheels.clear();
        vehicle.joints.clear();
        vehicle.driven.clear();
    }

    void removeVehiclesForBody(const PersistentId id) {
        for (auto it = vehicles.begin(); it != vehicles.end();) {
            const bool referencesBody =
                it->second.chassis == id ||
                std::find(it->second.wheels.begin(), it->second.wheels.end(), id) !=
                    it->second.wheels.end();
            if (!referencesBody) {
                ++it;
                continue;
            }
            destroyVehicleJoints(it->second);
            it = vehicles.erase(it);
        }
    }

    void destroyBody(const PersistentId id) {
        auto found = bodies.find(id);
        if (found == bodies.end()) {
            return;
        }
        removeJointsForBody(id);
        removeVehiclesForBody(id);
        if (B2_IS_NON_NULL(found->second.body)) {
            b2DestroyBody(found->second.body);
        }
        bodies.erase(found);
    }

    bool oneWayPreSolve(b2ShapeId shapeA, b2ShapeId shapeB, b2Manifold* manifold) {
        if (manifold == nullptr || manifold->pointCount == 0) {
            return true;
        }
        const bool oneWayA = isOneWayShape(shapeA);
        const bool oneWayB = isOneWayShape(shapeB);
        if (!oneWayA && !oneWayB) {
            return true;
        }
        const b2ShapeId platformShape = oneWayA ? shapeA : shapeB;
        const b2BodyId platformBody = b2Shape_GetBody(platformShape);
        if (B2_IS_NULL(platformBody)) {
            return true;
        }
        b2Vec2 normal = manifold->normal;
        if (!oneWayA) {
            normal = b2Vec2{-normal.x, -normal.y};
        }
        const b2Vec2 up = b2Rot_GetYAxis(b2Body_GetRotation(platformBody));
        return b2Dot(normal, up) > 0.5F;
    }

    void resetLayerMasks() noexcept {
        layerMasks.fill(0xffffffffffffffffULL);
    }

    void destroyAll() noexcept {
        for (auto& [id, vehicle] : vehicles) {
            static_cast<void>(id);
            destroyVehicleJoints(vehicle);
        }
        vehicles.clear();
        for (auto& [id, record] : bodies) {
            static_cast<void>(id);
            if (B2_IS_NON_NULL(record.body)) {
                b2DestroyBody(record.body);
            }
        }
        bodies.clear();
        joints.clear();
        solidContacts.clear();
        sensorContacts.clear();
    }
};

namespace {

bool syncBodies(World& world, Physics2DWorld::Impl& impl, std::string* error) {
    entt::registry& registry = world.registry();
    std::unordered_set<PersistentId> seen;
    for (const entt::entity entity : registry.view<LocalTransform>()) {
        const auto* transform = registry.try_get<LocalTransform>(entity);
        const auto* body = registry.try_get<RigidBody2D>(entity);
        const auto* collider = registry.try_get<Collider2D>(entity);
        if (transform == nullptr || (body == nullptr && collider == nullptr)) {
            continue;
        }
        const auto* disabled = registry.try_get<Disabled>(entity);
        if (disabled != nullptr && disabled->disabled()) {
            continue;
        }
        if ((body != nullptr && !body->enabled) || (collider != nullptr && !collider->enabled)) {
            continue;
        }
        const PersistentId id = world.persistentId(entity);
        if (!id.valid()) {
            continue;
        }
        const auto* mesh = registry.try_get<MeshCollision>(entity);
        const std::uint32_t layer = collider != nullptr ? collider->layer : 0U;
        const std::uint32_t mask = collider != nullptr ? collider->mask : 0xffffffffU;
        const std::uint64_t layerMask =
            layer < impl.layerMasks.size() ? impl.layerMasks[layer] : ~0ULL;
        const std::uint64_t configHash = bodyHash(body);
        const std::uint64_t shapeHash = colliderShapeHash(collider, mesh);
        auto found = impl.bodies.find(id);
        if (found != impl.bodies.end() && found->second.configHash != configHash) {
            impl.destroyBody(id);
            found = impl.bodies.end();
        }

        const Vec2 position{transform->position.x, transform->position.y};
        const float yaw = yawFromQuat(transform->rotation);
        if (found == impl.bodies.end()) {
            b2BodyDef definition = b2DefaultBodyDef();
            definition.type = body != nullptr ? toBox2D(body->motionType) : b2_staticBody;
            definition.position = toBox2D(position);
            definition.rotation = b2MakeRot(yaw);
            definition.linearDamping = body != nullptr ? body->linearDamping : 0.0F;
            definition.angularDamping = body != nullptr ? body->angularDamping : 0.0F;
            definition.gravityScale = body != nullptr ? body->gravityScale : 0.0F;
            definition.fixedRotation = body != nullptr && body->fixedRotation;
            definition.isBullet = body != nullptr && body->continuous;
            definition.enableSleep = impl.config.enableSleep;
            definition.isAwake = true;
            definition.userData = reinterpret_cast<void*>(static_cast<std::uintptr_t>(id.value));
            const b2BodyId created = b2CreateBody(impl.world, &definition);
            if (B2_IS_NULL(created)) {
                if (error != nullptr) {
                    *error = "Box2D failed to create a 2D body";
                }
                return false;
            }
            const std::uint32_t shapes =
                createBodyShapes(created, body, collider, mesh, layerMask);
            Physics2DWorld::Impl::BodyRecord record;
            record.body = created;
            record.configHash = configHash;
            record.shapeHash = shapeHash;
            record.motionType = body != nullptr ? body->motionType : MotionType::Static;
            record.dynamic = body != nullptr && body->motionType == MotionType::Dynamic;
            record.kinematic = body != nullptr && body->motionType == MotionType::Kinematic;
            record.mass = body != nullptr ? body->mass : 0.0F;
            record.gravityScale = body != nullptr ? body->gravityScale : 0.0F;
            record.linearDamping = body != nullptr ? body->linearDamping : 0.0F;
            record.angularDamping = body != nullptr ? body->angularDamping : 0.0F;
            record.fixedRotation = body != nullptr && body->fixedRotation;
            record.continuous = body != nullptr && body->continuous;
            record.lastPosition = position;
            record.lastYaw = yaw;
            record.layer = layer;
            record.mask = mask;
            record.effectiveMask = layerMask;
            impl.bodies.emplace(id, record);
            static_cast<void>(shapes);
        } else {
            Physics2DWorld::Impl::BodyRecord& record = found->second;
            if (record.shapeHash != shapeHash) {
                const int capacity = b2Body_GetShapeCount(record.body);
                if (capacity > 0) {
                    std::vector<b2ShapeId> shapes(static_cast<std::size_t>(capacity));
                    const int count = b2Body_GetShapes(record.body, shapes.data(), capacity);
                    for (int index = 0; index < count; ++index) {
                        b2DestroyShape(shapes[static_cast<std::size_t>(index)], true);
                    }
                }
                static_cast<void>(createBodyShapes(record.body, body, collider, mesh, layerMask));
                b2Body_SetAwake(record.body, true);
                record.shapeHash = shapeHash;
                record.layer = layer;
                record.mask = mask;
                record.effectiveMask = static_cast<std::uint64_t>(mask) & layerMask;
            }
            if (body != nullptr) {
                bool settingsChanged = false;
                if (record.motionType != body->motionType) {
                    b2Body_SetType(record.body, toBox2D(body->motionType));
                    record.motionType = body->motionType;
                    record.dynamic = body->motionType == MotionType::Dynamic;
                    record.kinematic = body->motionType == MotionType::Kinematic;
                    record.mass = -1.0F;
                    settingsChanged = true;
                }
                if (record.gravityScale != body->gravityScale) {
                    b2Body_SetGravityScale(record.body, body->gravityScale);
                    record.gravityScale = body->gravityScale;
                    settingsChanged = true;
                }
                if (record.linearDamping != body->linearDamping) {
                    b2Body_SetLinearDamping(record.body, body->linearDamping);
                    record.linearDamping = body->linearDamping;
                    settingsChanged = true;
                }
                if (record.angularDamping != body->angularDamping) {
                    b2Body_SetAngularDamping(record.body, body->angularDamping);
                    record.angularDamping = body->angularDamping;
                    settingsChanged = true;
                }
                if (record.fixedRotation != body->fixedRotation) {
                    b2Body_SetFixedRotation(record.body, body->fixedRotation);
                    record.fixedRotation = body->fixedRotation;
                    settingsChanged = true;
                }
                if (record.continuous != body->continuous) {
                    b2Body_SetBullet(record.body, body->continuous);
                    record.continuous = body->continuous;
                    settingsChanged = true;
                }
                if (record.mass != body->mass) {
                    if (body->motionType == MotionType::Dynamic && body->mass > kEpsilon) {
                        b2MassData mass = b2Body_GetMassData(record.body);
                        if (mass.mass > kEpsilon) {
                            const float scale = body->mass / mass.mass;
                            mass.mass = body->mass;
                            mass.rotationalInertia *= scale;
                            b2Body_SetMassData(record.body, mass);
                        }
                    } else if (body->motionType == MotionType::Dynamic) {
                        b2Body_ApplyMassFromShapes(record.body);
                    }
                    record.mass = body->mass;
                    settingsChanged = true;
                }
                if (settingsChanged) {
                    b2Body_SetAwake(record.body, true);
                }
            }
            const bool moved = std::fabs(record.lastPosition.x - position.x) > kEpsilon ||
                               std::fabs(record.lastPosition.y - position.y) > kEpsilon ||
                               std::fabs(record.lastYaw - yaw) > kEpsilon;
            if (moved) {
                b2Body_SetTransform(record.body, toBox2D(position), b2MakeRot(yaw));
                record.lastPosition = position;
                record.lastYaw = yaw;
            }
        }
        seen.insert(id);
    }

    for (auto it = impl.bodies.begin(); it != impl.bodies.end();) {
        if (seen.contains(it->first) && world.lookup(it->first) != entt::null) {
            ++it;
            continue;
        }
        impl.removeJointsForBody(it->first);
        if (B2_IS_NON_NULL(it->second.body)) {
            b2DestroyBody(it->second.body);
        }
        it = impl.bodies.erase(it);
    }
    return true;
}

bool createBox2DJoint(const Joint2D& joint, const b2BodyId first, const b2BodyId second,
                 b2JointId& result) {
    const b2Vec2 anchorA = toBox2D(joint.anchorA);
    const b2Vec2 anchorB = toBox2D(joint.anchorB);
    switch (joint.kind) {
    case Joint2DKind::Distance: {
        b2DistanceJointDef definition = b2DefaultDistanceJointDef();
        definition.bodyIdA = first;
        definition.bodyIdB = second;
        definition.localAnchorA = anchorA;
        definition.localAnchorB = anchorB;
        definition.length = joint.length > kEpsilon ? joint.length : 1.0F;
        definition.enableSpring = joint.frequency > kEpsilon;
        definition.hertz = joint.frequency;
        definition.dampingRatio = joint.damping;
        definition.enableLimit = joint.enableLimit;
        definition.minLength = std::max(joint.minLimit, 0.0F);
        definition.maxLength = std::max(joint.maxLimit, definition.minLength);
        definition.enableMotor = joint.enableMotor;
        definition.maxMotorForce = joint.maxMotorForce;
        definition.motorSpeed = joint.motorSpeed;
        definition.collideConnected = joint.collideConnected;
        result = b2CreateDistanceJoint(b2Body_GetWorld(first), &definition);
        break;
    }
    case Joint2DKind::Revolute: {
        b2RevoluteJointDef definition = b2DefaultRevoluteJointDef();
        definition.bodyIdA = first;
        definition.bodyIdB = second;
        definition.localAnchorA = anchorA;
        definition.localAnchorB = anchorB;
        definition.enableLimit = joint.enableLimit;
        definition.lowerAngle = joint.minLimit;
        definition.upperAngle = joint.maxLimit;
        definition.enableMotor = joint.enableMotor;
        definition.maxMotorTorque = joint.maxMotorForce;
        definition.motorSpeed = joint.motorSpeed;
        definition.collideConnected = joint.collideConnected;
        result = b2CreateRevoluteJoint(b2Body_GetWorld(first), &definition);
        break;
    }
    case Joint2DKind::Prismatic: {
        b2PrismaticJointDef definition = b2DefaultPrismaticJointDef();
        definition.bodyIdA = first;
        definition.bodyIdB = second;
        definition.localAnchorA = anchorA;
        definition.localAnchorB = anchorB;
        const float axisLength =
            std::sqrt(joint.axis.x * joint.axis.x + joint.axis.y * joint.axis.y);
        definition.localAxisA = axisLength > kEpsilon
                                    ? b2Vec2{joint.axis.x / axisLength, joint.axis.y / axisLength}
                                    : b2Vec2{1.0F, 0.0F};
        definition.enableLimit = joint.enableLimit;
        definition.lowerTranslation = joint.minLimit;
        definition.upperTranslation = joint.maxLimit;
        definition.enableMotor = joint.enableMotor;
        definition.maxMotorForce = joint.maxMotorForce;
        definition.motorSpeed = joint.motorSpeed;
        definition.collideConnected = joint.collideConnected;
        result = b2CreatePrismaticJoint(b2Body_GetWorld(first), &definition);
        break;
    }
    case Joint2DKind::Weld: {
        b2WeldJointDef definition = b2DefaultWeldJointDef();
        definition.bodyIdA = first;
        definition.bodyIdB = second;
        definition.localAnchorA = anchorA;
        definition.localAnchorB = anchorB;
        definition.linearHertz = joint.frequency;
        definition.linearDampingRatio = joint.damping;
        definition.angularHertz = joint.frequency;
        definition.angularDampingRatio = joint.damping;
        definition.collideConnected = joint.collideConnected;
        result = b2CreateWeldJoint(b2Body_GetWorld(first), &definition);
        break;
    }
    case Joint2DKind::Wheel: {
        b2WheelJointDef definition = b2DefaultWheelJointDef();
        definition.bodyIdA = first;
        definition.bodyIdB = second;
        definition.localAnchorA = anchorA;
        definition.localAnchorB = anchorB;
        const float axisLength =
            std::sqrt(joint.axis.x * joint.axis.x + joint.axis.y * joint.axis.y);
        definition.localAxisA = axisLength > kEpsilon
                                    ? b2Vec2{joint.axis.x / axisLength, joint.axis.y / axisLength}
                                    : b2Vec2{0.0F, 1.0F};
        definition.enableSpring = joint.frequency > kEpsilon;
        definition.hertz = joint.frequency;
        definition.dampingRatio = joint.damping;
        definition.enableLimit = joint.enableLimit;
        definition.lowerTranslation = joint.minLimit;
        definition.upperTranslation = joint.maxLimit;
        definition.enableMotor = joint.enableMotor;
        definition.maxMotorTorque = joint.maxMotorForce;
        definition.motorSpeed = joint.motorSpeed;
        definition.collideConnected = joint.collideConnected;
        result = b2CreateWheelJoint(b2Body_GetWorld(first), &definition);
        break;
    }
    }
    return B2_IS_NON_NULL(result);
}

Physics2DJointType toPhysics2DType(const Joint2DKind kind) noexcept {
    switch (kind) {
    case Joint2DKind::Distance:
        return Physics2DJointType::Distance;
    case Joint2DKind::Revolute:
        return Physics2DJointType::Revolute;
    case Joint2DKind::Prismatic:
        return Physics2DJointType::Prismatic;
    case Joint2DKind::Weld:
        return Physics2DJointType::Weld;
    case Joint2DKind::Wheel:
        return Physics2DJointType::Wheel;
    }
    return Physics2DJointType::Distance;
}

void wakeJointBodies(const b2JointId jointId) {
    if (B2_IS_NULL(jointId)) {
        return;
    }
    b2Body_SetAwake(b2Joint_GetBodyA(jointId), true);
    b2Body_SetAwake(b2Joint_GetBodyB(jointId), true);
}

bool syncJoints(World& world, Physics2DWorld::Impl& impl, std::string* error) {
    entt::registry& registry = world.registry();
    std::unordered_set<PersistentId> seen;
    for (const entt::entity entity : registry.view<Joint2D>()) {
        const auto& joint = registry.get<Joint2D>(entity);
        if (!joint.enabled || !joint.connected.valid()) {
            continue;
        }
        const PersistentId id = world.persistentId(entity);
        if (!id.valid()) {
            continue;
        }
        const auto first = impl.bodies.find(id);
        const auto second = impl.bodies.find(joint.connected);
        if (first == impl.bodies.end() || second == impl.bodies.end()) {
            continue;
        }
        auto found = impl.joints.find(id);
        if (found != impl.joints.end() && found->second.runtime) {
            seen.insert(id);
            continue;
        }
        const std::uint64_t hash = jointTopologyHash(joint, first->second.body, second->second.body);
        if (found != impl.joints.end() && found->second.hash == hash &&
            B2_IS_NON_NULL(found->second.joint)) {
            const std::uint64_t settingsHash = jointSettingsHash(joint);
            if (found->second.settingsHash != settingsHash) {
                if (!updateBox2DJointSettings(joint, found->second.joint)) {
                    if (error != nullptr) {
                        *error = "Box2D failed to update a 2D joint";
                    }
                    return false;
                }
                found->second.settingsHash = settingsHash;
                found->second.length = joint.length;
                wakeJointBodies(found->second.joint);
            }
            seen.insert(id);
            continue;
        }
        if (found != impl.joints.end()) {
            if (B2_IS_NON_NULL(found->second.joint)) {
                b2DestroyJoint(found->second.joint);
            }
            impl.joints.erase(found);
        }
        b2JointId created{};
        if (!createBox2DJoint(joint, first->second.body, second->second.body, created)) {
            if (error != nullptr) {
                *error = "Box2D failed to create a 2D joint";
            }
            return false;
        }
        auto [inserted, createdRecord] = impl.joints.emplace(
            id, Physics2DWorld::Impl::JointRecord{created, hash, 0, id, joint.connected, false,
                                                  toPhysics2DType(joint.kind), joint.anchorA,
                                                  joint.anchorB, joint.axis, joint.length});
        static_cast<void>(createdRecord);
        inserted->second.settingsHash = jointSettingsHash(joint);
        seen.insert(id);
    }
    for (auto it = impl.joints.begin(); it != impl.joints.end();) {
        if (it->second.runtime ||
            (seen.contains(it->first) && world.lookup(it->first) != entt::null)) {
            ++it;
            continue;
        }
        if (B2_IS_NON_NULL(it->second.joint)) {
            b2DestroyJoint(it->second.joint);
        }
        it = impl.joints.erase(it);
    }
    return true;
}

float solidNormalImpulse(const Physics2DWorld::Impl& impl, const Physics2DContact& contact) {
    const auto first = impl.bodies.find(contact.first);
    if (first == impl.bodies.end() || !B2_IS_NON_NULL(first->second.body)) {
        return 0.0F;
    }
    const int capacity = b2Body_GetContactCapacity(first->second.body);
    if (capacity <= 0) {
        return 0.0F;
    }
    std::vector<b2ContactData> data(static_cast<std::size_t>(capacity));
    const int count = b2Body_GetContactData(first->second.body, data.data(), capacity);
    float impulse = 0.0F;
    for (int index = 0; index < count; ++index) {
        const b2BodyId shapeA = b2Shape_GetBody(data[static_cast<std::size_t>(index)].shapeIdA);
        const b2BodyId shapeB = b2Shape_GetBody(data[static_cast<std::size_t>(index)].shapeIdB);
        if (B2_IS_NULL(shapeA) || B2_IS_NULL(shapeB)) {
            continue;
        }
        const auto idA = reinterpret_cast<std::uintptr_t>(b2Body_GetUserData(shapeA));
        const auto idB = reinterpret_cast<std::uintptr_t>(b2Body_GetUserData(shapeB));
        if (idA != contact.second.value && idB != contact.second.value) {
            continue;
        }
        const b2Manifold& manifold = data[static_cast<std::size_t>(index)].manifold;
        for (int point = 0; point < manifold.pointCount; ++point) {
            impulse += manifold.points[point].totalNormalImpulse;
        }
        break;
    }
    return impulse;
}

void collectEvents(Physics2DWorld::Impl& impl) {
    std::map<BodyContactKey, Physics2DContact> previous;
    for (const auto& [shape, contact] : impl.solidContacts) {
        static_cast<void>(shape);
        addBodyContact(previous, false, contact);
    }
    for (const auto& [shape, contact] : impl.sensorContacts) {
        static_cast<void>(shape);
        addBodyContact(previous, true, contact);
    }

    const b2ContactEvents contactEvents = b2World_GetContactEvents(impl.world);
    for (int index = 0; index < contactEvents.beginCount; ++index) {
        const b2ContactBeginTouchEvent& event = contactEvents.beginEvents[index];
        const b2BodyId firstBody = b2Shape_GetBody(event.shapeIdA);
        const b2BodyId secondBody = b2Shape_GetBody(event.shapeIdB);
        if (B2_IS_NULL(firstBody) || B2_IS_NULL(secondBody)) {
            continue;
        }
        const auto firstRaw = reinterpret_cast<std::uintptr_t>(b2Body_GetUserData(firstBody));
        const auto secondRaw = reinterpret_cast<std::uintptr_t>(b2Body_GetUserData(secondBody));
        Physics2DContact contact;
        contact.first = PersistentId{static_cast<PersistentId::Value>(firstRaw)};
        contact.second = PersistentId{static_cast<PersistentId::Value>(secondRaw)};
        contact.normal = fromBox2D(event.manifold.normal);
        contact.sensor = b2Shape_IsSensor(event.shapeIdA) || b2Shape_IsSensor(event.shapeIdB);
        if (event.manifold.pointCount > 0) {
            const b2ManifoldPoint& point = event.manifold.points[0];
            contact.point = fromBox2D(point.point);
            contact.penetration = -point.separation;
        }
        impl.solidContacts.insert_or_assign(shapePairKey(event.shapeIdA, event.shapeIdB),
                                            contact);
    }
    for (int index = 0; index < contactEvents.endCount; ++index) {
        const b2ContactEndTouchEvent& event = contactEvents.endEvents[index];
        impl.solidContacts.erase(shapePairKey(event.shapeIdA, event.shapeIdB));
    }

    const b2SensorEvents sensorEvents = b2World_GetSensorEvents(impl.world);
    for (int index = 0; index < sensorEvents.beginCount; ++index) {
        const b2SensorBeginTouchEvent& event = sensorEvents.beginEvents[index];
        const b2BodyId sensorBody = b2Shape_GetBody(event.sensorShapeId);
        const b2BodyId visitorBody = b2Shape_GetBody(event.visitorShapeId);
        if (B2_IS_NULL(sensorBody) || B2_IS_NULL(visitorBody)) {
            continue;
        }
        const auto firstRaw = reinterpret_cast<std::uintptr_t>(b2Body_GetUserData(sensorBody));
        const auto secondRaw = reinterpret_cast<std::uintptr_t>(b2Body_GetUserData(visitorBody));
        Physics2DContact contact;
        contact.first = PersistentId{static_cast<PersistentId::Value>(firstRaw)};
        contact.second = PersistentId{static_cast<PersistentId::Value>(secondRaw)};
        const b2Vec2 firstPosition = b2Body_GetPosition(sensorBody);
        const b2Vec2 secondPosition = b2Body_GetPosition(visitorBody);
        contact.point = fromBox2D(b2Vec2{(firstPosition.x + secondPosition.x) * 0.5F,
                                         (firstPosition.y + secondPosition.y) * 0.5F});
        contact.sensor = true;
        impl.sensorContacts.insert_or_assign(shapePairKey(event.sensorShapeId,
                                                          event.visitorShapeId),
                                             contact);
    }
    for (int index = 0; index < sensorEvents.endCount; ++index) {
        const b2SensorEndTouchEvent& event = sensorEvents.endEvents[index];
        impl.sensorContacts.erase(shapePairKey(event.sensorShapeId, event.visitorShapeId));
    }

    auto pruneMissingBodies = [&impl](auto& contacts) {
        for (auto it = contacts.begin(); it != contacts.end();) {
            const Physics2DContact& contact = it->second;
            if (!impl.bodies.contains(contact.first) || !impl.bodies.contains(contact.second)) {
                it = contacts.erase(it);
            } else {
                ++it;
            }
        }
    };
    pruneMissingBodies(impl.solidContacts);
    pruneMissingBodies(impl.sensorContacts);
    for (auto& [shape, contact] : impl.solidContacts) {
        static_cast<void>(shape);
        contact.normalImpulse = solidNormalImpulse(impl, contact);
    }

    std::map<BodyContactKey, Physics2DContact> current;
    for (const auto& [shape, contact] : impl.solidContacts) {
        static_cast<void>(shape);
        addBodyContact(current, false, contact);
    }
    for (const auto& [shape, contact] : impl.sensorContacts) {
        static_cast<void>(shape);
        addBodyContact(current, true, contact);
    }

    impl.contactEvents.clear();
    impl.contacts.clear();
    for (const auto& [key, contact] : current) {
        impl.contacts.push_back(contact);
        const auto found = previous.find(key);
        impl.contactEvents.push_back(
            {contact, found == previous.end() ? Physics2DContactPhase::Begin
                                              : Physics2DContactPhase::Stay});
    }
    for (const auto& [key, contact] : previous) {
        if (current.find(key) == current.end()) {
            impl.contactEvents.push_back({contact, Physics2DContactPhase::End});
        }
    }
}

void writeBackBodies(World& world, Physics2DWorld::Impl& impl) {
    entt::registry& registry = world.registry();
    for (auto& [id, record] : impl.bodies) {
        if (!record.dynamic && !record.kinematic) {
            continue;
        }
        const entt::entity entity = world.lookup(id);
        if (entity == entt::null) {
            continue;
        }
        auto* transform = registry.try_get<LocalTransform>(entity);
        if (transform == nullptr) {
            continue;
        }
        const b2Transform bodyTransform = b2Body_GetTransform(record.body);
        const Vec2 position = fromBox2D(bodyTransform.p);
        const float yaw = b2Rot_GetAngle(bodyTransform.q);
        transform->position.x = position.x;
        transform->position.y = position.y;
        transform->rotation = quatFromYaw(yaw);
        record.lastPosition = position;
        record.lastYaw = yaw;
    }
}

void updateStats(Physics2DWorld::Impl& impl) {
    impl.stats = {};
    impl.stats.bodies = static_cast<std::uint32_t>(impl.bodies.size());
    for (const auto& [id, record] : impl.bodies) {
        static_cast<void>(id);
        if (!B2_IS_NON_NULL(record.body)) {
            continue;
        }
        const b2BodyType type = b2Body_GetType(record.body);
        if (type == b2_dynamicBody) {
            ++impl.stats.dynamicBodies;
        } else if (type == b2_kinematicBody) {
            ++impl.stats.kinematicBodies;
        } else {
            ++impl.stats.staticBodies;
        }
        impl.stats.shapes += static_cast<std::uint32_t>(b2Body_GetShapeCount(record.body));
    }
    std::size_t vehicleJoints = 0;
    for (const auto& [id, vehicle] : impl.vehicles) {
        static_cast<void>(id);
        vehicleJoints += vehicle.joints.size();
    }
    impl.stats.joints = static_cast<std::uint32_t>(impl.joints.size() + vehicleJoints);
    impl.stats.contacts = static_cast<std::uint32_t>(impl.contacts.size());
    impl.stats.contactEvents = static_cast<std::uint32_t>(impl.contactEvents.size());
}

} // namespace

Physics2DWorld::Physics2DWorld() : impl_(std::make_unique<Impl>()) {}

Physics2DWorld::~Physics2DWorld() { shutdown(); }

bool Physics2DWorld::initialize(const Physics2DConfig& config, std::string* error) {
    shutdown();
    impl_->config = config;
    impl_->config.subSteps = std::max(config.subSteps, 1);
    impl_->resetLayerMasks();
    b2WorldDef definition = b2DefaultWorldDef();
    definition.gravity = toBox2D(config.gravity);
    definition.enableSleep = config.enableSleep;
    definition.enableContinuous = config.enableContinuous;
    impl_->world = b2CreateWorld(&definition);
    if (!b2World_IsValid(impl_->world)) {
        if (error != nullptr) {
            *error = "Box2D failed to create a world";
        }
        return false;
    }
    b2World_SetPreSolveCallback(
        impl_->world,
        [](const b2ShapeId shapeA, const b2ShapeId shapeB, b2Manifold* manifold,
           void* context) {
            return context != nullptr &&
                   static_cast<Physics2DWorld::Impl*>(context)->oneWayPreSolve(shapeA, shapeB,
                                                                              manifold);
        },
        impl_.get());
    return true;
}

void Physics2DWorld::shutdown() noexcept {
    if (impl_ == nullptr) {
        return;
    }
    if (b2World_IsValid(impl_->world)) {
        impl_->destroyAll();
        b2DestroyWorld(impl_->world);
    }
    impl_->world = {};
    impl_->bodies.clear();
    impl_->joints.clear();
    impl_->vehicles.clear();
    impl_->solidContacts.clear();
    impl_->sensorContacts.clear();
    impl_->characters.clear();
    impl_->contacts.clear();
    impl_->contactEvents.clear();
    impl_->stats = {};
}

bool Physics2DWorld::initialized() const noexcept {
    return impl_ != nullptr && b2World_IsValid(impl_->world);
}

bool Physics2DWorld::step(World& world, const float deltaSeconds, std::string* error) {
    if (!initialized()) {
        if (error != nullptr) {
            *error = "physics2d is not initialized";
        }
        return false;
    }
    if (!std::isfinite(deltaSeconds) || deltaSeconds <= 0.0F) {
        if (error != nullptr) {
            *error = "physics2d delta time must be positive and finite";
        }
        return false;
    }
    if (!syncBodies(world, *impl_, error)) {
        return false;
    }
    if (!syncJoints(world, *impl_, error)) {
        return false;
    }
    std::unordered_set<PersistentId> componentVehicles;
    for (const entt::entity entity : world.registry().view<WheeledVehicle2D>()) {
        const auto& vehicle = world.registry().get<WheeledVehicle2D>(entity);
        if (!vehicle.enabled) {
            continue;
        }
        const PersistentId id = world.persistentId(entity);
        if (!id.valid()) {
            continue;
        }
        componentVehicles.insert(id);
        const std::uint64_t componentHash = vehicleComponentHash(vehicle);
        const auto existing = impl_->vehicles.find(id);
        if (existing != impl_->vehicles.end()) {
            if (!existing->second.component || existing->second.componentHash == componentHash) {
                continue;
            }
            destroyVehicle(id);
        }
        Physics2DVehicleConfig config;
        config.motorSpeed = vehicle.motorSpeed;
        config.wheels.reserve(vehicle.wheels.size());
        for (const WheeledVehicle2DWheel& source : vehicle.wheels) {
            Physics2DVehicleWheel wheel;
            wheel.wheel = source.wheel;
            wheel.anchorA = source.anchorA;
            wheel.anchorB = source.anchorB;
            wheel.axis = source.axis;
            wheel.frequency = source.frequency;
            wheel.damping = source.damping;
            wheel.enableLimit = source.enableLimit;
            wheel.minLimit = source.minLimit;
            wheel.maxLimit = source.maxLimit;
            wheel.enableMotor = source.enableMotor;
            wheel.maxMotorTorque = source.maxMotorTorque;
            wheel.drive = source.drive;
            config.wheels.push_back(wheel);
        }
        std::string ignored;
        if (createVehicle(id, id, config, &ignored)) {
            auto& record = impl_->vehicles[id];
            record.component = true;
            record.componentHash = componentHash;
        }
    }
    for (auto it = impl_->vehicles.begin(); it != impl_->vehicles.end();) {
        if (it->second.component && !componentVehicles.contains(it->first)) {
            for (const b2JointId joint : it->second.joints) {
                if (B2_IS_NON_NULL(joint)) {
                    b2DestroyJoint(joint);
                }
            }
            it = impl_->vehicles.erase(it);
        } else {
            ++it;
        }
    }
    b2World_Step(impl_->world, std::min(deltaSeconds, 0.1F), impl_->config.subSteps);
    collectEvents(*impl_);
    writeBackBodies(world, *impl_);
    updateStats(*impl_);
    return true;
}

bool Physics2DWorld::raycast(const Vec2 origin, const Vec2 direction, const float maxDistance,
                             const std::uint32_t layerMask, const PersistentId ignore,
                             Physics2DRaycastHit* hit) const {
    if (hit == nullptr || !initialized() || !finite(origin) || !finite(direction) ||
        !(maxDistance > 0.0F)) {
        return false;
    }
    const float length = std::sqrt(direction.x * direction.x + direction.y * direction.y);
    if (!(length > kEpsilon)) {
        return false;
    }
    const Vec2 normalized{direction.x / length, direction.y / length};
    b2QueryFilter filter = b2DefaultQueryFilter();
    filter.categoryBits = 0xffffffffffffffffULL;
    filter.maskBits = layerMask == 0U ? 0xffffffffffffffffULL : layerMask;
    RaycastContext context;
    context.ignore = ignore;
    context.origin = toBox2D(origin);
    context.maxDistance = maxDistance;
    const b2Vec2 translation{normalized.x * maxDistance, normalized.y * maxDistance};
    b2World_CastRay(impl_->world, context.origin, translation, filter, &raycastCallback, &context);
    if (!context.hit) {
        return false;
    }
    hit->target = context.target;
    hit->point = fromBox2D(context.point);
    hit->normal = fromBox2D(context.normal);
    hit->distance = context.fraction * maxDistance;
    return true;
}

struct OverlapContext {
    PersistentId ignore{};
    std::vector<PersistentId> targets;
    std::size_t maxResults = 0;
};

bool overlapCallback(const b2ShapeId shapeId, void* userData) {
    auto* context = static_cast<OverlapContext*>(userData);
    if (context == nullptr) {
        return false;
    }
    const b2BodyId body = b2Shape_GetBody(shapeId);
    if (B2_IS_NULL(body)) {
        return true;
    }
    const auto raw = reinterpret_cast<std::uintptr_t>(b2Body_GetUserData(body));
    const PersistentId target{static_cast<PersistentId::Value>(raw)};
    if (target == context->ignore ||
        std::find(context->targets.begin(), context->targets.end(), target) !=
            context->targets.end()) {
        return true;
    }
    context->targets.push_back(target);
    return context->targets.size() < context->maxResults;
}

bool Physics2DWorld::setLinearVelocity(const PersistentId target, const Vec2 velocity) {
    const auto found = impl_->bodies.find(target);
    if (found == impl_->bodies.end() || !B2_IS_NON_NULL(found->second.body)) {
        return false;
    }
    b2Body_SetLinearVelocity(found->second.body, toBox2D(velocity));
    return true;
}

bool Physics2DWorld::overlapCircle(const Vec2 center, const float radius,
                                    const std::uint32_t layerMask, const PersistentId ignore,
                                    std::vector<PersistentId>& targets,
                                    const std::size_t maxResults) const {
    targets.clear();
    if (!initialized() || !finite(center) || !std::isfinite(radius) || radius <= 0.0F) {
        return false;
    }
    if (maxResults == 0U) {
        return true;
    }
    OverlapContext context;
    context.ignore = ignore;
    context.maxResults = maxResults;
    context.targets.reserve(std::min<std::size_t>(maxResults, 32U));
    const b2Vec2 point = toBox2D(center);
    const b2ShapeProxy proxy = b2MakeProxy(&point, 1, radius);
    b2QueryFilter filter = b2DefaultQueryFilter();
    filter.maskBits = layerMask;
    b2World_OverlapShape(impl_->world, &proxy, filter, &overlapCallback, &context);
    targets = std::move(context.targets);
    return true;
}

bool Physics2DWorld::linearVelocity(const PersistentId target, Vec2& velocity) const {
    const auto found = impl_->bodies.find(target);
    if (found == impl_->bodies.end() || !B2_IS_NON_NULL(found->second.body)) {
        return false;
    }
    velocity = fromBox2D(b2Body_GetLinearVelocity(found->second.body));
    return true;
}

bool Physics2DWorld::applyForce(const PersistentId target, const Vec2 force) {
    const auto found = impl_->bodies.find(target);
    if (found == impl_->bodies.end() || !B2_IS_NON_NULL(found->second.body)) {
        return false;
    }
    b2Body_ApplyForceToCenter(found->second.body, toBox2D(force), true);
    return true;
}

bool Physics2DWorld::applyForce(const PersistentId target, const Vec2 force,
                               const Vec2 worldPoint) {
    const auto found = impl_->bodies.find(target);
    if (found == impl_->bodies.end() || !B2_IS_NON_NULL(found->second.body)) {
        return false;
    }
    b2Body_ApplyForce(found->second.body, toBox2D(force), toBox2D(worldPoint), true);
    return true;
}

bool Physics2DWorld::applyLinearImpulse(const PersistentId target, const Vec2 impulse) {
    const auto found = impl_->bodies.find(target);
    if (found == impl_->bodies.end() || !B2_IS_NON_NULL(found->second.body)) {
        return false;
    }
    b2Body_ApplyLinearImpulseToCenter(found->second.body, toBox2D(impulse), true);
    return true;
}

bool Physics2DWorld::applyLinearImpulse(const PersistentId target, const Vec2 impulse,
                                        const Vec2 worldPoint) {
    const auto found = impl_->bodies.find(target);
    if (found == impl_->bodies.end() || !B2_IS_NON_NULL(found->second.body)) {
        return false;
    }
    b2Body_ApplyLinearImpulse(found->second.body, toBox2D(impulse), toBox2D(worldPoint), true);
    return true;
}

bool Physics2DWorld::addTorque(const PersistentId target, const float torque) {
    const auto found = impl_->bodies.find(target);
    if (found == impl_->bodies.end() || !B2_IS_NON_NULL(found->second.body) ||
        !std::isfinite(torque)) {
        return false;
    }
    b2Body_ApplyTorque(found->second.body, torque, true);
    return true;
}

bool Physics2DWorld::addAngularImpulse(const PersistentId target, const float impulse) {
    const auto found = impl_->bodies.find(target);
    if (found == impl_->bodies.end() || !B2_IS_NON_NULL(found->second.body) ||
        !std::isfinite(impulse)) {
        return false;
    }
    b2Body_ApplyAngularImpulse(found->second.body, impulse, true);
    return true;
}

bool Physics2DWorld::setAngularVelocity(const PersistentId target, const float velocity) {
    const auto found = impl_->bodies.find(target);
    if (found == impl_->bodies.end() || !B2_IS_NON_NULL(found->second.body) ||
        !std::isfinite(velocity)) {
        return false;
    }
    b2Body_SetAngularVelocity(found->second.body, velocity);
    return true;
}

float Physics2DWorld::angularVelocity(const PersistentId target) const {
    const auto found = impl_->bodies.find(target);
    if (found == impl_->bodies.end() || !B2_IS_NON_NULL(found->second.body)) {
        return 0.0F;
    }
    return b2Body_GetAngularVelocity(found->second.body);
}

bool Physics2DWorld::tryAngularVelocity(const PersistentId target, float& velocity) const {
    const auto found = impl_->bodies.find(target);
    if (found == impl_->bodies.end() || !B2_IS_NON_NULL(found->second.body)) {
        return false;
    }
    velocity = b2Body_GetAngularVelocity(found->second.body);
    return true;
}

bool Physics2DWorld::isContinuous(const PersistentId target) const {
    const auto found = impl_->bodies.find(target);
    return found != impl_->bodies.end() && B2_IS_NON_NULL(found->second.body) &&
           b2Body_IsBullet(found->second.body);
}

bool Physics2DWorld::setContinuousCollision(const bool enabled) {
    if (!initialized()) {
        return false;
    }
    impl_->config.enableContinuous = enabled;
    b2World_EnableContinuous(impl_->world, enabled);
    return true;
}

bool Physics2DWorld::continuousCollision() const {
    return initialized() && b2World_IsContinuousEnabled(impl_->world);
}

bool Physics2DWorld::setGravity(const Vec2 gravity) {
    if (!initialized() || !finite(gravity)) {
        return false;
    }
    impl_->config.gravity = gravity;
    b2World_SetGravity(impl_->world, toBox2D(gravity));
    return true;
}

Vec2 Physics2DWorld::gravity() const {
    if (!initialized()) {
        return {};
    }
    return fromBox2D(b2World_GetGravity(impl_->world));
}

bool Physics2DWorld::setLayerCollision(const std::uint32_t layerA,
                                       const std::uint32_t layerB, const bool enabled) {
    if (!initialized() || layerA >= 32U || layerB >= 32U) {
        return false;
    }
    const std::uint64_t bitA = 1ULL << layerA;
    const std::uint64_t bitB = 1ULL << layerB;
    if (enabled) {
        impl_->layerMasks[layerA] |= bitB;
        impl_->layerMasks[layerB] |= bitA;
    } else {
        impl_->layerMasks[layerA] &= ~bitB;
        impl_->layerMasks[layerB] &= ~bitA;
    }
    for (auto& [id, record] : impl_->bodies) {
        static_cast<void>(id);
        if (layerA == record.layer || layerB == record.layer) {
            record.updateLayerMask(impl_->layerMasks[record.layer], record.body);
        }
    }
    return true;
}

bool Physics2DWorld::layerCollision(const std::uint32_t layerA,
                                    const std::uint32_t layerB) const {
    if (!initialized() || layerA >= 32U || layerB >= 32U) {
        return false;
    }
    return (impl_->layerMasks[layerA] & (1ULL << layerB)) != 0U;
}

bool Physics2DWorld::createVehicle(const PersistentId vehicle, const PersistentId chassis,
                                   const Physics2DVehicleConfig& config,
                                   std::string* error) {
    if (!initialized() || !vehicle.valid() || !chassis.valid() || config.wheels.empty()) {
        if (error != nullptr) {
            *error = "invalid 2D vehicle handle or configuration";
        }
        return false;
    }
    if (impl_->vehicles.contains(vehicle)) {
        if (error != nullptr) {
            *error = "2D vehicle already exists";
        }
        return false;
    }
    const auto chassisBody = impl_->bodies.find(chassis);
    if (chassisBody == impl_->bodies.end() || !B2_IS_NON_NULL(chassisBody->second.body)) {
        if (error != nullptr) {
            *error = "2D vehicle chassis is not synchronized";
        }
        return false;
    }

    Physics2DWorld::Impl::VehicleRecord record;
    record.chassis = chassis;
    record.joints.reserve(config.wheels.size());
    record.driven.reserve(config.wheels.size());
    std::unordered_set<PersistentId> seenWheels;
    for (const Physics2DVehicleWheel& wheel : config.wheels) {
        if (!wheel.wheel.valid() || wheel.wheel == chassis ||
            !seenWheels.insert(wheel.wheel).second) {
            for (const b2JointId joint : record.joints) {
                if (B2_IS_NON_NULL(joint)) {
                    b2DestroyJoint(joint);
                }
            }
            if (error != nullptr) {
                *error = "2D vehicle wheel is invalid or duplicated";
            }
            return false;
        }
        const auto wheelBody = impl_->bodies.find(wheel.wheel);
        if (wheelBody == impl_->bodies.end() || !B2_IS_NON_NULL(wheelBody->second.body)) {
            for (const b2JointId joint : record.joints) {
                if (B2_IS_NON_NULL(joint)) {
                    b2DestroyJoint(joint);
                }
            }
            if (error != nullptr) {
                *error = "2D vehicle wheel is not synchronized";
            }
            return false;
        }

        b2WheelJointDef definition = b2DefaultWheelJointDef();
        definition.bodyIdA = chassisBody->second.body;
        definition.bodyIdB = wheelBody->second.body;
        definition.localAnchorA = toBox2D(wheel.anchorA);
        definition.localAnchorB = toBox2D(wheel.anchorB);
        const float axisLength =
            std::sqrt(wheel.axis.x * wheel.axis.x + wheel.axis.y * wheel.axis.y);
        definition.localAxisA =
            axisLength > kEpsilon ? b2Vec2{wheel.axis.x / axisLength, wheel.axis.y / axisLength}
                                  : b2Vec2{0.0F, 1.0F};
        definition.enableSpring = wheel.frequency > kEpsilon;
        definition.hertz = wheel.frequency;
        definition.dampingRatio = wheel.damping;
        definition.enableLimit = wheel.enableLimit;
        definition.lowerTranslation = wheel.minLimit;
        definition.upperTranslation = wheel.maxLimit;
        definition.enableMotor = wheel.enableMotor && wheel.drive;
        definition.motorSpeed = config.motorSpeed;
        definition.maxMotorTorque = wheel.maxMotorTorque;
        definition.collideConnected = false;
        const b2JointId joint = b2CreateWheelJoint(impl_->world, &definition);
        if (B2_IS_NULL(joint)) {
            for (const b2JointId created : record.joints) {
                if (B2_IS_NON_NULL(created)) {
                    b2DestroyJoint(created);
                }
            }
            if (error != nullptr) {
                *error = "Box2D failed to create a 2D vehicle wheel joint";
            }
            return false;
        }
        record.wheels.push_back(wheel.wheel);
        record.joints.push_back(joint);
        record.driven.push_back(wheel.drive);
    }
    impl_->vehicles.emplace(vehicle, std::move(record));
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool Physics2DWorld::setVehicleMotor(const PersistentId vehicle, const float motorSpeed,
                                     const float maxMotorTorque) {
    const auto found = impl_->vehicles.find(vehicle);
    if (found == impl_->vehicles.end() || !std::isfinite(motorSpeed) ||
        !std::isfinite(maxMotorTorque) || maxMotorTorque < 0.0F) {
        return false;
    }
    for (std::size_t index = 0; index < found->second.joints.size(); ++index) {
        const b2JointId joint = found->second.joints[index];
        if (!B2_IS_NON_NULL(joint)) {
            continue;
        }
        if (found->second.driven[index]) {
            b2WheelJoint_EnableMotor(joint, true);
            b2WheelJoint_SetMotorSpeed(joint, motorSpeed);
            b2WheelJoint_SetMaxMotorTorque(joint, maxMotorTorque);
        } else {
            b2WheelJoint_EnableMotor(joint, false);
        }
    }
    return true;
}

bool Physics2DWorld::hasVehicle(const PersistentId vehicle) const {
    return impl_->vehicles.contains(vehicle);
}

bool Physics2DWorld::destroyVehicle(const PersistentId vehicle) {
    const auto found = impl_->vehicles.find(vehicle);
    if (found == impl_->vehicles.end()) {
        return false;
    }
    for (const b2JointId joint : found->second.joints) {
        if (B2_IS_NON_NULL(joint)) {
            b2DestroyJoint(joint);
        }
    }
    impl_->vehicles.erase(found);
    return true;
}

bool Physics2DWorld::createJoint(const PersistentId joint, const PersistentId first,
                                 const PersistentId second, const Physics2DJointConfig& config,
                                 std::string* error) {
    if (!initialized() || !joint.valid() || !first.valid() || !second.valid() ||
        first == second) {
        if (error != nullptr) {
            *error = "invalid 2D joint handle or body";
        }
        return false;
    }
    if (impl_->joints.contains(joint)) {
        if (error != nullptr) {
            *error = "2D joint already exists";
        }
        return false;
    }
    const auto firstBody = impl_->bodies.find(first);
    const auto secondBody = impl_->bodies.find(second);
    if (firstBody == impl_->bodies.end() || secondBody == impl_->bodies.end()) {
        if (error != nullptr) {
            *error = "2D joint bodies are not synchronized";
        }
        return false;
    }

    Joint2D component;
    component.connected = second;
    switch (config.type) {
    case Physics2DJointType::Distance:
        component.kind = Joint2DKind::Distance;
        break;
    case Physics2DJointType::Revolute:
        component.kind = Joint2DKind::Revolute;
        break;
    case Physics2DJointType::Prismatic:
        component.kind = Joint2DKind::Prismatic;
        break;
    case Physics2DJointType::Weld:
        component.kind = Joint2DKind::Weld;
        break;
    case Physics2DJointType::Wheel:
        component.kind = Joint2DKind::Wheel;
        break;
    }
    component.anchorA = config.anchorA;
    component.anchorB = config.anchorB;
    component.axis = config.axis;
    component.length = config.length;
    component.enableLimit = config.enableLimit;
    component.minLimit = config.minLimit;
    component.maxLimit = config.maxLimit;
    component.enableMotor = config.enableMotor;
    component.motorSpeed = config.motorSpeed;
    component.maxMotorForce = config.maxMotorForce;
    component.frequency = config.frequency;
    component.damping = config.damping;
    component.collideConnected = config.collideConnected;

    b2JointId created{};
    if (!createBox2DJoint(component, firstBody->second.body, secondBody->second.body, created)) {
        if (error != nullptr) {
            *error = "Box2D failed to create a runtime 2D joint";
        }
        return false;
    }
    auto [inserted, createdRecord] = impl_->joints.emplace(
        joint, Physics2DWorld::Impl::JointRecord{
                   created,
                   jointTopologyHash(component, firstBody->second.body, secondBody->second.body),
                   0, first, second, true, config.type, config.anchorA, config.anchorB,
                   config.axis, config.length});
    static_cast<void>(createdRecord);
    inserted->second.settingsHash = jointSettingsHash(component);
    ++impl_->stats.joints;
    return true;
}

bool Physics2DWorld::setJointMotor(const PersistentId joint, const bool enable,
                                   const float motorSpeed, const float maxMotorForce) {
    if (!initialized() || !std::isfinite(motorSpeed) || !std::isfinite(maxMotorForce) ||
        maxMotorForce < 0.0F) {
        return false;
    }
    const auto found = impl_->joints.find(joint);
    if (found == impl_->joints.end() || B2_IS_NULL(found->second.joint)) {
        return false;
    }
    const b2JointId jointId = found->second.joint;
    wakeJointBodies(jointId);
    const float force = std::max(maxMotorForce, 0.0F);
    switch (found->second.type) {
    case Physics2DJointType::Distance:
        b2DistanceJoint_EnableMotor(jointId, enable);
        if (enable) {
            b2DistanceJoint_SetMotorSpeed(jointId, motorSpeed);
            b2DistanceJoint_SetMaxMotorForce(jointId, force);
        }
        break;
    case Physics2DJointType::Revolute:
        b2RevoluteJoint_EnableMotor(jointId, enable);
        if (enable) {
            b2RevoluteJoint_SetMotorSpeed(jointId, motorSpeed);
            b2RevoluteJoint_SetMaxMotorTorque(jointId, force);
        }
        break;
    case Physics2DJointType::Prismatic:
        b2PrismaticJoint_EnableMotor(jointId, enable);
        if (enable) {
            b2PrismaticJoint_SetMotorSpeed(jointId, motorSpeed);
            b2PrismaticJoint_SetMaxMotorForce(jointId, force);
        }
        break;
    case Physics2DJointType::Wheel:
        b2WheelJoint_EnableMotor(jointId, enable);
        if (enable) {
            b2WheelJoint_SetMotorSpeed(jointId, motorSpeed);
            b2WheelJoint_SetMaxMotorTorque(jointId, force);
        }
        break;
    case Physics2DJointType::Weld:
        return false;
    }
    wakeJointBodies(jointId);
    return true;
}

bool Physics2DWorld::setJointLimits(const PersistentId joint, const bool enable,
                                    const float minLimit, const float maxLimit) {
    if (!initialized() || !std::isfinite(minLimit) || !std::isfinite(maxLimit)) {
        return false;
    }
    const auto found = impl_->joints.find(joint);
    if (found == impl_->joints.end() || B2_IS_NULL(found->second.joint)) {
        return false;
    }
    const b2JointId jointId = found->second.joint;
    wakeJointBodies(jointId);
    const float lower = std::min(minLimit, maxLimit);
    const float upper = std::max(minLimit, maxLimit);
    switch (found->second.type) {
    case Physics2DJointType::Distance:
        b2DistanceJoint_EnableLimit(jointId, enable);
        b2DistanceJoint_SetLengthRange(jointId, std::max(lower, 0.0F),
                                       std::max(upper, 0.0F));
        break;
    case Physics2DJointType::Revolute:
        b2RevoluteJoint_EnableLimit(jointId, enable);
        b2RevoluteJoint_SetLimits(jointId, lower, upper);
        break;
    case Physics2DJointType::Prismatic:
        b2PrismaticJoint_EnableLimit(jointId, enable);
        b2PrismaticJoint_SetLimits(jointId, lower, upper);
        break;
    case Physics2DJointType::Wheel:
        b2WheelJoint_EnableLimit(jointId, enable);
        b2WheelJoint_SetLimits(jointId, lower, upper);
        break;
    case Physics2DJointType::Weld:
        return false;
    }
    wakeJointBodies(jointId);
    return true;
}

bool Physics2DWorld::destroyJoint(const PersistentId joint) {
    if (!initialized()) {
        return false;
    }
    const auto found = impl_->joints.find(joint);
    if (found == impl_->joints.end()) {
        return false;
    }
    if (B2_IS_NON_NULL(found->second.joint)) {
        b2DestroyJoint(found->second.joint);
    }
    impl_->joints.erase(found);
    if (impl_->stats.joints > 0) {
        --impl_->stats.joints;
    }
    return true;
}

bool Physics2DWorld::hasJoint(const PersistentId joint) const {
    return initialized() && impl_->joints.contains(joint);
}

bool Physics2DWorld::moveCharacter(World& world, const PersistentId target,
                                  const Vec2 desiredVelocity, const float deltaSeconds,
                                  const Physics2DCharacterSettings& settings,
                                  Physics2DCharacterState* state) {
    Physics2DCharacterState localState;
    Physics2DCharacterState& result = state != nullptr ? *state : localState;
    result = {};
    if (!initialized() || !target.valid() || !std::isfinite(deltaSeconds) ||
        deltaSeconds <= 0.0F || !std::isfinite(desiredVelocity.x) ||
        !std::isfinite(desiredVelocity.y)) {
        return false;
    }
    const entt::entity entity = world.lookup(target);
    if (entity == entt::null) {
        return false;
    }
    auto* transform = world.registry().try_get<LocalTransform>(entity);
    if (transform == nullptr) {
        return false;
    }

    const float delta = std::min(deltaSeconds, 0.1F);
    const float radius = std::max(settings.radius, kMinExtent);
    const float height = std::max(settings.height, radius * 2.0F + kMinExtent);
    const float halfSegment = std::max(height * 0.5F - radius, 0.0F);
    const Vec2 position{transform->position.x, transform->position.y};
    b2Capsule capsule{
        b2Vec2{position.x, position.y - halfSegment},
        b2Vec2{position.x, position.y + halfSegment},
        radius,
    };

    Impl::CharacterRecord& record = impl_->characters[target];
    Vec2 velocity = record.velocity;
    if (settings.useGravity && !record.grounded) {
        velocity.y += impl_->config.gravity.y * delta;
    }
    velocity.x = desiredVelocity.x;
    if (desiredVelocity.y > 0.0F) {
        velocity.y = desiredVelocity.y;
    } else if (desiredVelocity.y < 0.0F) {
        velocity.y = desiredVelocity.y;
    } else if (record.grounded) {
        velocity.y = 0.0F;
    }

    b2QueryFilter filter = b2DefaultQueryFilter();
    filter.categoryBits = 0xffffffffffffffffULL;
    filter.maskBits = settings.mask == 0U ? 0xffffffffffffffffULL : settings.mask;
    const float slopeRadians = settings.maxSlopeAngle * 3.14159265358979323846F / 180.0F;
    const float slopeLimit = std::cos(slopeRadians);
    MoverContext context;
    context.ignore = target;
    b2World_CollideMover(impl_->world, &capsule, filter, &collectMoverPlane, &context);
    Vec2 carriedVelocity{};
    if (context.groundHit && context.groundNormal.y >= slopeLimit && velocity.y <= 0.01F) {
        carriedVelocity = fromBox2D(context.groundVelocity);
    }
    const b2Vec2 targetDelta{(velocity.x + carriedVelocity.x) * delta,
                             (velocity.y + carriedVelocity.y) * delta};
    const b2PlaneSolverResult solved =
        context.count > 0 ? b2SolvePlanes(targetDelta, context.planes.data(), context.count)
                          : b2PlaneSolverResult{targetDelta, 0};
    b2Vec2 motion = solved.translation;
    if (b2LengthSquared(motion) > kEpsilon * kEpsilon) {
        const float fraction = b2World_CastMover(impl_->world, &capsule, motion, filter);
        motion.x *= fraction;
        motion.y *= fraction;
    }
    transform->position.x += motion.x;
    transform->position.y += motion.y;
    if (context.count > 0) {
        velocity = fromBox2D(b2ClipVector(toBox2D(velocity), context.planes.data(),
                                          context.count));
    }

    result.position = {transform->position.x, transform->position.y};
    result.velocity = velocity;
    result.groundNormal = fromBox2D(context.groundNormal);
    result.groundVelocity = fromBox2D(context.groundVelocity);
    const bool walking = velocity.y <= 0.01F;
    result.grounded = walking && context.groundHit && context.groundNormal.y >= slopeLimit;
    result.steepGround = walking && context.groundHit && !result.grounded;
    if (result.grounded && velocity.y < 0.0F) {
        velocity.y = 0.0F;
        result.velocity.y = 0.0F;
    }
    record.velocity = velocity;
    record.grounded = result.grounded;
    return true;
}

bool Physics2DWorld::teleportCharacter(World& world, const PersistentId target,
                                       const Vec2 position) {
    if (!initialized() || !target.valid() || !finite(position)) {
        return false;
    }
    const entt::entity entity = world.lookup(target);
    if (entity == entt::null) {
        return false;
    }
    auto* transform = world.registry().try_get<LocalTransform>(entity);
    if (transform == nullptr) {
        return false;
    }
    transform->position.x = position.x;
    transform->position.y = position.y;
    impl_->characters.erase(target);
    return true;
}

std::vector<Physics2DJointDebug> Physics2DWorld::joints() const {
    std::vector<Physics2DJointDebug> result;
    if (!initialized()) {
        return result;
    }
    result.reserve(impl_->joints.size());
    for (const auto& [id, record] : impl_->joints) {
        if (!B2_IS_NON_NULL(record.joint)) {
            continue;
        }
        const auto firstBody = impl_->bodies.find(record.first);
        const auto secondBody = impl_->bodies.find(record.second);
        if (firstBody == impl_->bodies.end() || secondBody == impl_->bodies.end() ||
            !B2_IS_NON_NULL(firstBody->second.body) ||
            !B2_IS_NON_NULL(secondBody->second.body)) {
            continue;
        }
        Physics2DJointDebug debug;
        debug.joint = id;
        debug.first = record.first;
        debug.second = record.second;
        debug.type = record.type;
        debug.length = record.length;
        debug.runtime = record.runtime;
        debug.anchorA = fromBox2D(
            b2Body_GetWorldPoint(firstBody->second.body, toBox2D(record.anchorA)));
        debug.anchorB = fromBox2D(
            b2Body_GetWorldPoint(secondBody->second.body, toBox2D(record.anchorB)));
        debug.axis = fromBox2D(b2RotateVector(
            b2Body_GetRotation(firstBody->second.body), toBox2D(record.axis)));
        result.push_back(debug);
    }
    std::sort(result.begin(), result.end(),
              [](const Physics2DJointDebug& left, const Physics2DJointDebug& right) {
                  return left.joint.value < right.joint.value;
              });
    return result;
}

std::vector<Physics2DShapeDebug> Physics2DWorld::debugShapes() const {
    std::vector<Physics2DShapeDebug> result;
    if (!initialized()) {
        return result;
    }
    for (const auto& [id, record] : impl_->bodies) {
        if (!B2_IS_NON_NULL(record.body)) {
            continue;
        }
        const int capacity = b2Body_GetShapeCount(record.body);
        if (capacity <= 0) {
            continue;
        }
        std::vector<b2ShapeId> shapes(static_cast<std::size_t>(capacity));
        const int count = b2Body_GetShapes(record.body, shapes.data(), capacity);
        const b2Transform transform = b2Body_GetTransform(record.body);
        for (int index = 0; index < count; ++index) {
            const b2ShapeId shape = shapes[static_cast<std::size_t>(index)];
            if (B2_IS_NULL(shape)) {
                continue;
            }
            Physics2DShapeDebug debug;
            debug.owner = id;
            debug.sensor = b2Shape_IsSensor(shape);
            switch (b2Shape_GetType(shape)) {
            case b2_circleShape: {
                const b2Circle circle = b2Shape_GetCircle(shape);
                debug.kind = Physics2DShapeKind::Circle;
                debug.center = fromBox2D(transformPoint(transform, circle.center));
                debug.radius = circle.radius;
                break;
            }
            case b2_capsuleShape: {
                const b2Capsule capsule = b2Shape_GetCapsule(shape);
                debug.kind = Physics2DShapeKind::Capsule;
                debug.point1 = fromBox2D(transformPoint(transform, capsule.center1));
                debug.point2 = fromBox2D(transformPoint(transform, capsule.center2));
                debug.center = {(debug.point1.x + debug.point2.x) * 0.5F,
                                (debug.point1.y + debug.point2.y) * 0.5F};
                debug.radius = capsule.radius;
                break;
            }
            case b2_segmentShape: {
                const b2Segment segment = b2Shape_GetSegment(shape);
                debug.kind = Physics2DShapeKind::Segment;
                debug.point1 = fromBox2D(transformPoint(transform, segment.point1));
                debug.point2 = fromBox2D(transformPoint(transform, segment.point2));
                debug.center = {(debug.point1.x + debug.point2.x) * 0.5F,
                                (debug.point1.y + debug.point2.y) * 0.5F};
                break;
            }
            case b2_polygonShape: {
                const b2Polygon polygon = b2Shape_GetPolygon(shape);
                if (polygon.count < 3) {
                    continue;
                }
                debug.kind = Physics2DShapeKind::Polygon;
                debug.points.reserve(static_cast<std::size_t>(polygon.count));
                for (int vertex = 0; vertex < polygon.count; ++vertex) {
                    debug.points.push_back(
                        fromBox2D(transformPoint(transform, polygon.vertices[vertex])));
                }
                debug.center = fromBox2D(transformPoint(transform, polygon.centroid));
                debug.radius = polygon.radius;
                break;
            }
            default:
                continue;
            }
            result.push_back(std::move(debug));
        }
    }
    std::sort(result.begin(), result.end(),
              [](const Physics2DShapeDebug& left, const Physics2DShapeDebug& right) {
                  if (left.owner.value != right.owner.value) {
                      return left.owner.value < right.owner.value;
                  }
                  return static_cast<std::uint8_t>(left.kind) <
                         static_cast<std::uint8_t>(right.kind);
              });
    return result;
}

Physics2DStats Physics2DWorld::stats() const noexcept { return impl_->stats; }

const std::vector<Physics2DContact>& Physics2DWorld::contacts() const noexcept {
    return impl_->contacts;
}

const std::vector<Physics2DContactEvent>& Physics2DWorld::contactEvents() const noexcept {
    return impl_->contactEvents;
}

} // namespace hbn::physics2d
