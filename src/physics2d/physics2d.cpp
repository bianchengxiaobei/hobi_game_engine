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

b2Vec2 toBox2D(const Vec2 value) noexcept { return b2Vec2{value.x, value.y}; }

Vec2 fromBox2D(const b2Vec2 value) noexcept { return Vec2{value.x, value.y}; }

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

std::uint64_t bodyHash(const RigidBody2D* body, const Collider2D* collider,
                       const MeshCollision* mesh) noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    mix(hash, body != nullptr ? 1ULL : 0ULL);
    if (body != nullptr) {
        mix(hash, static_cast<std::uint64_t>(body->motionType));
        mixFloat(hash, body->mass);
        mixFloat(hash, body->gravityScale);
        mixFloat(hash, body->linearDamping);
        mixFloat(hash, body->angularDamping);
        mix(hash, body->fixedRotation ? 1ULL : 0ULL);
        mix(hash, body->enabled ? 1ULL : 0ULL);
    }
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
    }
    if (usesSpriteMesh(collider, mesh)) {
        mix(hash, mesh->revision);
        mix(hash, static_cast<std::uint64_t>(mesh->vertices.size()));
        for (const Vec3 point : mesh->vertices) {
            mixFloat(hash, point.x);
            mixFloat(hash, point.y);
            mixFloat(hash, point.z);
        }
        mix(hash, static_cast<std::uint64_t>(mesh->indices.size()));
        for (const std::uint32_t index : mesh->indices) {
            mix(hash, index);
        }
    }
    return hash;
}

std::uint64_t jointHash(const Joint2D& joint, const b2BodyId first,
                        const b2BodyId second) noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    mix(hash, joint.connected.value);
    mix(hash, static_cast<std::uint64_t>(joint.kind));
    mixVec2(hash, joint.anchorA);
    mixVec2(hash, joint.anchorB);
    mixVec2(hash, joint.axis);
    mixFloat(hash, joint.length);
    mix(hash, joint.enableLimit ? 1ULL : 0ULL);
    mixFloat(hash, joint.minLimit);
    mixFloat(hash, joint.maxLimit);
    mix(hash, joint.enableMotor ? 1ULL : 0ULL);
    mixFloat(hash, joint.motorSpeed);
    mixFloat(hash, joint.maxMotorForce);
    mixFloat(hash, joint.frequency);
    mixFloat(hash, joint.damping);
    mix(hash, joint.collideConnected ? 1ULL : 0ULL);
    mix(hash, static_cast<std::uint64_t>(first.index1));
    mix(hash, static_cast<std::uint64_t>(first.generation));
    mix(hash, static_cast<std::uint64_t>(second.index1));
    mix(hash, static_cast<std::uint64_t>(second.generation));
    return hash;
}

b2ShapeDef shapeDefFor(const Collider2D* collider) noexcept {
    b2ShapeDef def = b2DefaultShapeDef();
    def.density = 1.0F;
    def.material.friction = collider != nullptr ? collider->friction : 0.6F;
    def.material.restitution = collider != nullptr ? collider->restitution : 0.0F;
    const std::uint32_t layer = collider != nullptr ? collider->layer : 0U;
    const std::uint32_t mask = collider != nullptr ? collider->mask : 0xffffffffU;
    def.filter.categoryBits = 1ULL << (layer & 63U);
    def.filter.maskBits = static_cast<std::uint64_t>(mask);
    const bool trigger = collider != nullptr && collider->trigger;
    def.isSensor = trigger;
    def.enableContactEvents = !trigger;
    // Both the sensor and its visitor must opt in to sensor events in Box2D v3.
    def.enableSensorEvents = true;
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

bool createMeshShapes(const b2BodyId body, const b2ShapeDef& def, const MeshCollision& mesh,
                      const Vec2 offset, std::uint32_t& shapeCount) {
    if (mesh.vertices.size() < 3U || mesh.indices.size() < 3U) {
        return false;
    }
    bool created = false;
    for (std::size_t index = 0; index + 2U < mesh.indices.size(); index += 3U) {
        const std::uint32_t i0 = mesh.indices[index];
        const std::uint32_t i1 = mesh.indices[index + 1U];
        const std::uint32_t i2 = mesh.indices[index + 2U];
        if (i0 >= mesh.vertices.size() || i1 >= mesh.vertices.size() ||
            i2 >= mesh.vertices.size()) {
            continue;
        }
        const b2Vec2 points[3] = {
            b2Vec2{mesh.vertices[i0].x + offset.x, mesh.vertices[i0].y + offset.y},
            b2Vec2{mesh.vertices[i1].x + offset.x, mesh.vertices[i1].y + offset.y},
            b2Vec2{mesh.vertices[i2].x + offset.x, mesh.vertices[i2].y + offset.y},
        };
        const b2Hull hull = b2ComputeHull(points, 3);
        if (hull.count < 3) {
            continue;
        }
        const b2Polygon polygon = b2MakePolygon(&hull, 0.0F);
        created = createPolygonShape(body, def, polygon, shapeCount) || created;
    }
    return created;
}

std::uint32_t createBodyShapes(const b2BodyId body, const RigidBody2D* bodyComponent,
                               const Collider2D* collider, const MeshCollision* mesh) {
    std::uint32_t shapeCount = 0;
    b2ShapeDef def = shapeDefFor(collider);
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
            if (collider->points.size() >= 3U) {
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
                b2Segment segment{
                    b2Vec2{collider->points[0].x + offset.x, collider->points[0].y + offset.y},
                    b2Vec2{collider->points[1].x + offset.x, collider->points[1].y + offset.y}};
                const b2ShapeId id = b2CreateSegmentShape(body, &edgeDef, &segment);
                if (!B2_IS_NULL(id)) {
                    ++shapeCount;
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
        std::uint64_t hash = 0;
        bool dynamic = false;
        bool kinematic = false;
        Vec2 lastPosition{};
        float lastYaw = 0.0F;
    };

    struct JointRecord {
        b2JointId joint{};
        std::uint64_t hash = 0;
        PersistentId first{};
        PersistentId second{};
        bool runtime = false;
    };

    b2WorldId world{};
    Physics2DConfig config{};
    std::unordered_map<PersistentId, BodyRecord> bodies;
    std::unordered_map<PersistentId, JointRecord> joints;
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

    void destroyBody(const PersistentId id) {
        auto found = bodies.find(id);
        if (found == bodies.end()) {
            return;
        }
        removeJointsForBody(id);
        if (B2_IS_NON_NULL(found->second.body)) {
            b2DestroyBody(found->second.body);
        }
        bodies.erase(found);
    }

    void destroyAll() noexcept {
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
        const std::uint64_t hash = bodyHash(body, collider, mesh);
        auto found = impl.bodies.find(id);
        if (found != impl.bodies.end() && found->second.hash != hash) {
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
            const std::uint32_t shapes = createBodyShapes(created, body, collider, mesh);
            Physics2DWorld::Impl::BodyRecord record;
            record.body = created;
            record.hash = hash;
            record.dynamic = body != nullptr && body->motionType == MotionType::Dynamic;
            record.kinematic = body != nullptr && body->motionType == MotionType::Kinematic;
            record.lastPosition = position;
            record.lastYaw = yaw;
            impl.bodies.emplace(id, record);
            static_cast<void>(shapes);
        } else {
            Physics2DWorld::Impl::BodyRecord& record = found->second;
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
        const std::uint64_t hash = jointHash(joint, first->second.body, second->second.body);
        if (found != impl.joints.end() && found->second.hash == hash) {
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
        impl.joints.emplace(id,
                            Physics2DWorld::Impl::JointRecord{created, hash, id, joint.connected});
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
    impl.stats.joints = static_cast<std::uint32_t>(impl.joints.size());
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

bool Physics2DWorld::setLinearVelocity(const PersistentId target, const Vec2 velocity) {
    const auto found = impl_->bodies.find(target);
    if (found == impl_->bodies.end() || !B2_IS_NON_NULL(found->second.body)) {
        return false;
    }
    b2Body_SetLinearVelocity(found->second.body, toBox2D(velocity));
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

bool Physics2DWorld::applyLinearImpulse(const PersistentId target, const Vec2 impulse) {
    const auto found = impl_->bodies.find(target);
    if (found == impl_->bodies.end() || !B2_IS_NON_NULL(found->second.body)) {
        return false;
    }
    b2Body_ApplyLinearImpulseToCenter(found->second.body, toBox2D(impulse), true);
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
    impl_->joints.emplace(
        joint, Physics2DWorld::Impl::JointRecord{
                   created, jointHash(component, firstBody->second.body, secondBody->second.body),
                   first, second, true});
    ++impl_->stats.joints;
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

Physics2DStats Physics2DWorld::stats() const noexcept { return impl_->stats; }

const std::vector<Physics2DContact>& Physics2DWorld::contacts() const noexcept {
    return impl_->contacts;
}

const std::vector<Physics2DContactEvent>& Physics2DWorld::contactEvents() const noexcept {
    return impl_->contactEvents;
}

} // namespace hbn::physics2d
