#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <hbn/physics2d/physics2d.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

namespace {

hbn::PersistentId createBox(hbn::World& world, const hbn::Vec2 position, const bool dynamic,
                            const hbn::Vec2 size, const std::uint32_t layer = 0,
                            const std::uint32_t mask = 0xffffffffU, const bool sensor = false,
                            const bool oneWay = false) {
    return world.commands().create(
        {}, [&world, position, dynamic, size, layer, mask, sensor,
             oneWay](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = {position.x, position.y, 0.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::Collider2D collider;
            collider.shape = hbn::Collider2DShape::Box;
            collider.size = size;
            collider.trigger = sensor;
            collider.layer = layer;
            collider.mask = mask;
            collider.oneWay = oneWay;
            world.registry().emplace<hbn::Collider2D>(entity, collider);
            if (dynamic) {
                hbn::RigidBody2D body;
                body.motionType = hbn::MotionType::Dynamic;
                body.mass = 1.0F;
                world.registry().emplace<hbn::RigidBody2D>(entity, body);
            }
        });
}

hbn::PersistentId createPolygon(hbn::World& world, const hbn::Vec2 position,
                                std::vector<hbn::Vec2> points) {
    return world.commands().create(
        {}, [&world, position, points = std::move(points)](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = {position.x, position.y, 0.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::Collider2D collider;
            collider.shape = hbn::Collider2DShape::Polygon;
            collider.size = {2.0F, 2.0F};
            collider.points = points;
            world.registry().emplace<hbn::Collider2D>(entity, collider);
        });
}

hbn::PersistentId createEdge(hbn::World& world, const hbn::Vec2 position,
                             std::vector<hbn::Vec2> points) {
    return world.commands().create(
        {}, [&world, position, points = std::move(points)](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = {position.x, position.y, 0.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::Collider2D collider;
            collider.shape = hbn::Collider2DShape::Edge;
            collider.points = points;
            world.registry().emplace<hbn::Collider2D>(entity, collider);
        });
}

hbn::PersistentId createCircle(hbn::World& world, const hbn::Vec2 position, const bool dynamic,
                               const float radius) {
    return world.commands().create(
        {}, [&world, position, dynamic, radius](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = {position.x, position.y, 0.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::Collider2D collider;
            collider.shape = hbn::Collider2DShape::Circle;
            collider.radius = radius;
            world.registry().emplace<hbn::Collider2D>(entity, collider);
            if (dynamic) {
                hbn::RigidBody2D body;
                body.motionType = hbn::MotionType::Dynamic;
                world.registry().emplace<hbn::RigidBody2D>(entity, body);
            }
        });
}

hbn::Vec3 position(const hbn::World& world, const hbn::PersistentId id) {
    const entt::entity entity = world.lookup(id);
    const auto* transform = world.registry().try_get<hbn::LocalTransform>(entity);
    return transform != nullptr ? transform->position : hbn::Vec3{};
}

float distance2D(const hbn::Vec3 first, const hbn::Vec3 second) {
    return std::sqrt((first.x - second.x) * (first.x - second.x) +
                     (first.y - second.y) * (first.y - second.y));
}

} // namespace

TEST_CASE("physics2d dynamic box lands on static ground and raycasts") {
    hbn::World world;
    const hbn::PersistentId ground = createBox(world, {0.0F, 0.0F}, false, {20.0F, 1.0F}, 0);
    const hbn::PersistentId box = createBox(world, {0.0F, 5.0F}, true, {1.0F, 1.0F}, 1, 1U << 0);
    world.endFrame();

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    bool solidBegin = false;
    bool solidStay = false;
    float maximumNormalImpulse = 0.0F;
    for (int frame = 0; frame < 240; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
        for (const hbn::physics2d::Physics2DContact& contact : physics.contacts()) {
            if (!contact.sensor &&
                ((contact.first == ground && contact.second == box) ||
                 (contact.first == box && contact.second == ground))) {
                maximumNormalImpulse = std::max(maximumNormalImpulse, contact.normalImpulse);
            }
        }
        for (const hbn::physics2d::Physics2DContactEvent& event : physics.contactEvents()) {
            if (event.contact.sensor ||
                ((event.contact.first != ground || event.contact.second != box) &&
                 (event.contact.first != box || event.contact.second != ground))) {
                continue;
            }
            solidBegin = solidBegin ||
                         event.phase == hbn::physics2d::Physics2DContactPhase::Begin;
            solidStay = solidStay || event.phase == hbn::physics2d::Physics2DContactPhase::Stay;
        }
    }
    CHECK(solidBegin);
    CHECK(solidStay);
    CHECK(maximumNormalImpulse > 0.0F);
    const hbn::Vec3 landed = position(world, box);
    CHECK(landed.y > 0.9F);
    CHECK(landed.y < 1.25F);
    CHECK(std::fabs(landed.x) < 0.2F);
    CHECK(physics.stats().dynamicBodies == 1);
    CHECK(physics.stats().staticBodies == 1);
    CHECK(physics.stats().shapes == 2);

    hbn::physics2d::Physics2DRaycastHit hit;
    REQUIRE(physics.raycast({5.0F, 8.0F}, {0.0F, -1.0F}, 20.0F, 1U << 0, {}, &hit));
    CHECK(hit.target == ground);
    CHECK(hit.point.y > 0.45F);
    CHECK(hit.point.y < 0.55F);
    CHECK_FALSE(physics.raycast({5.0F, 8.0F}, {0.0F, -1.0F}, 20.0F, 1U << 1, {}, &hit));
    REQUIRE(physics.raycast({0.0F, 5.0F}, {0.0F, -1.0F}, 20.0F, 1U << 1, {}, &hit));
    CHECK(hit.target == box);
}

TEST_CASE("physics2d layer mask and sensors do not generate a solid response") {
    hbn::World world;
    const hbn::PersistentId ground = createBox(world, {0.0F, 0.0F}, false, {20.0F, 1.0F}, 0);
    const hbn::PersistentId ignored =
        createBox(world, {0.0F, 5.0F}, true, {1.0F, 1.0F}, 2, 1U << 2);
    const hbn::PersistentId sensor =
        createBox(world, {0.0F, 2.5F}, false, {3.0F, 1.0F}, 0, 0xffffffffU, true);
    const hbn::PersistentId visitor =
        createBox(world, {0.0F, 6.0F}, true, {0.5F, 0.5F}, 1, 1U << 0);
    world.endFrame();

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    bool sensorTouched = false;
    int sensorBegins = 0;
    int sensorStays = 0;
    int sensorEnds = 0;
    for (int frame = 0; frame < 180; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
        for (const hbn::physics2d::Physics2DContact& contact : physics.contacts()) {
            if (contact.sensor && ((contact.first == sensor && contact.second == visitor) ||
                                   (contact.first == visitor && contact.second == sensor))) {
                sensorTouched = true;
            }
        }
        for (const hbn::physics2d::Physics2DContactEvent& event : physics.contactEvents()) {
            if (!event.contact.sensor ||
                ((event.contact.first != sensor || event.contact.second != visitor) &&
                 (event.contact.first != visitor || event.contact.second != sensor))) {
                continue;
            }
            if (event.phase == hbn::physics2d::Physics2DContactPhase::Begin) {
                ++sensorBegins;
            } else if (event.phase == hbn::physics2d::Physics2DContactPhase::Stay) {
                ++sensorStays;
            } else {
                ++sensorEnds;
            }
        }
    }
    CHECK(sensorTouched);
    CHECK(sensorBegins >= 1);
    CHECK(sensorStays >= 1);
    CHECK(sensorEnds >= 1);
    CHECK(physics.stats().contactEvents > 0);
    CHECK(position(world, ignored).y < 0.0F);
    CHECK(physics.stats().staticBodies == 2);
    CHECK(physics.stats().dynamicBodies == 2);
    CHECK(ground != sensor);
}

TEST_CASE("physics2d kinematic character moves and lands") {
    hbn::World world;
    const hbn::PersistentId ground = createBox(world, {0.0F, 0.0F}, false, {40.0F, 1.0F});
    const hbn::PersistentId character =
        world.commands().create({}, [&world](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = {0.0F, 3.0F, 0.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    world.endFrame();

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    hbn::physics2d::Physics2DCharacterSettings settings;
    settings.radius = 0.4F;
    settings.height = 1.4F;
    settings.maxSlopeAngle = 50.0F;
    settings.mask = 0xffffffffU;
    settings.useGravity = true;
    hbn::physics2d::Physics2DCharacterState state;
    for (int frame = 0; frame < 240; ++frame) {
        REQUIRE_MESSAGE(physics.moveCharacter(world, character, {1.0F, 0.0F}, 1.0F / 60.0F,
                                              settings, &state),
                        error);
    }
    CHECK(state.position.x > 3.5F);
    CHECK(state.position.y > 1.15F);
    CHECK(state.position.y < 1.25F);
    CHECK(state.grounded);
    CHECK(state.groundNormal.y > 0.9F);
    CHECK(state.velocity.y == doctest::Approx(0.0F));
    CHECK_FALSE(state.steepGround);

    REQUIRE(physics.moveCharacter(world, character, {0.0F, 4.0F}, 1.0F / 60.0F, settings,
                                  &state));
    CHECK(state.velocity.y == doctest::Approx(4.0F));
    CHECK_FALSE(state.grounded);
    CHECK(position(world, character).y > 1.2F);
    CHECK(ground.valid());
}

TEST_CASE("physics2d kinematic platform carries character") {
    hbn::World world;
    const hbn::PersistentId platform =
        createBox(world, {0.0F, 0.0F}, false, {20.0F, 1.0F});
    const hbn::PersistentId character =
        world.commands().create({}, [&world](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = {0.0F, 3.0F, 0.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    world.endFrame();
    {
        hbn::RigidBody2D body;
        body.motionType = hbn::MotionType::Kinematic;
        world.registry().emplace<hbn::RigidBody2D>(world.lookup(platform), body);
    }

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    hbn::physics2d::Physics2DCharacterSettings settings;
    settings.radius = 0.4F;
    settings.height = 1.4F;
    hbn::physics2d::Physics2DCharacterState state;
    for (int frame = 0; frame < 120; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
        REQUIRE_MESSAGE(physics.moveCharacter(world, character, {0.0F, 0.0F}, 1.0F / 60.0F,
                                              settings, &state),
                        error);
    }
    REQUIRE(state.grounded);
    REQUIRE(physics.setLinearVelocity(platform, {1.0F, 0.0F}));
    for (int frame = 0; frame < 60; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
        REQUIRE_MESSAGE(physics.moveCharacter(world, character, {0.0F, 0.0F}, 1.0F / 60.0F,
                                              settings, &state),
                        error);
    }
    CHECK(state.grounded);
    CHECK(state.groundVelocity.x == doctest::Approx(1.0F).epsilon(0.05));
    CHECK(position(world, platform).x > 0.9F);
    CHECK(position(world, character).x > 0.8F);
    CHECK(std::fabs(position(world, character).x - position(world, platform).x) < 0.2F);
    CHECK(physics.stats().kinematicBodies == 1);
}

TEST_CASE("physics2d one-way platform blocks from above and passes from below") {
    hbn::World world;
    const hbn::PersistentId platform =
        createBox(world, {0.0F, 0.0F}, false, {8.0F, 0.4F}, 0, 0xffffffffU, false, true);
    const hbn::PersistentId falling = createBox(world, {0.0F, 4.0F}, true, {1.0F, 1.0F});
    const hbn::PersistentId rising = createBox(world, {3.0F, -1.5F}, true, {1.0F, 1.0F});
    world.endFrame();

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    REQUIRE(physics.setLinearVelocity(rising, {0.0F, 8.0F}));

    float maximumRisingY = -10.0F;
    for (int frame = 0; frame < 180; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
        maximumRisingY = std::max(maximumRisingY, position(world, rising).y);
    }
    const hbn::Vec3 landed = position(world, falling);
    CHECK(landed.y > 0.65F);
    CHECK(landed.y < 1.2F);
    CHECK(maximumRisingY > 1.0F);
    CHECK(platform.valid());
}

TEST_CASE("physics2d layer matrix filters collisions and updates filters") {
    hbn::World world;
    const hbn::PersistentId ground =
        createBox(world, {0.0F, 0.0F}, false, {20.0F, 1.0F}, 0);
    const hbn::PersistentId box =
        createBox(world, {0.0F, 4.0F}, true, {1.0F, 1.0F}, 1);
    world.endFrame();

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    CHECK(physics.layerCollision(0, 1));
    CHECK(physics.layerCollision(1, 0));
    REQUIRE(physics.setLayerCollision(0, 1, false));
    CHECK_FALSE(physics.layerCollision(0, 1));
    CHECK_FALSE(physics.layerCollision(1, 0));
    CHECK_FALSE(physics.setLayerCollision(32, 0, false));

    for (int frame = 0; frame < 180; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }
    CHECK(position(world, box).y < -1.0F);

    REQUIRE(physics.setLayerCollision(0, 1, true));
    CHECK(physics.layerCollision(0, 1));
    auto* transform = world.registry().try_get<hbn::LocalTransform>(world.lookup(box));
    REQUIRE(transform != nullptr);
    transform->position.y = 4.0F;
    for (int frame = 0; frame < 240; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }
    const hbn::Vec3 landed = position(world, box);
    CHECK(landed.y > 0.9F);
    CHECK(landed.y < 1.25F);
    CHECK(ground.valid());
}

TEST_CASE("physics2d overlap circle queries bodies with filters") {
    hbn::World world;
    const hbn::PersistentId first = createBox(world, {0.0F, 0.0F}, false, {1.0F, 1.0F});
    const hbn::PersistentId second = createBox(world, {2.0F, 0.0F}, false, {1.0F, 1.0F}, 1);
    world.endFrame();

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);

    std::vector<hbn::PersistentId> targets;
    REQUIRE(physics.overlapCircle({0.0F, 0.0F}, 0.75F, 0xffffffffU, {}, targets, 8U));
    REQUIRE(targets.size() == 1U);
    CHECK(targets[0] == first);

    REQUIRE(physics.overlapCircle({1.0F, 0.0F}, 2.0F, 0xffffffffU, {}, targets, 8U));
    CHECK(std::find(targets.begin(), targets.end(), first) != targets.end());
    CHECK(std::find(targets.begin(), targets.end(), second) != targets.end());

    REQUIRE(physics.overlapCircle({1.0F, 0.0F}, 2.0F, 0xffffffffU, first, targets, 8U));
    REQUIRE(targets.size() == 1U);
    CHECK(targets[0] == second);

    REQUIRE(physics.overlapCircle({1.0F, 0.0F}, 2.0F, 1U << 1U, {}, targets, 8U));
    REQUIRE(targets.size() == 1U);
    CHECK(targets[0] == second);

    REQUIRE(physics.overlapCircle({1.0F, 0.0F}, 2.0F, 0xffffffffU, {}, targets, 1U));
    CHECK(targets.size() == 1U);
    CHECK_FALSE(physics.overlapCircle({0.0F, 0.0F}, 0.0F, 0xffffffffU, {}, targets, 8U));
}

TEST_CASE("physics2d polygon collision and distance joint") {

    hbn::World world;
    const hbn::PersistentId platform = createPolygon(
        world, {0.0F, 0.0F}, {{-3.0F, -1.0F}, {3.0F, -1.0F}, {3.0F, 1.0F}, {-3.0F, 1.0F}});
    const hbn::PersistentId ball = createCircle(world, {0.0F, 5.0F}, true, 0.5F);
    const hbn::PersistentId anchor = createBox(world, {8.0F, 5.0F}, false, {0.25F, 0.25F});
    const hbn::PersistentId joined = createBox(world, {8.0F, 7.0F}, true, {0.5F, 0.5F});
    world.endFrame();
    {
        auto& registry = world.registry();
        hbn::Joint2D joint;
        joint.connected = anchor;
        joint.kind = hbn::Joint2DKind::Distance;
        joint.length = 2.0F;
        registry.emplace<hbn::Joint2D>(world.lookup(joined), joint);
    }

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    for (int frame = 0; frame < 180; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }
    CHECK(position(world, ball).y > 1.0F);
    CHECK(position(world, ball).y < 2.5F);
    const float jointDistance = distance2D(position(world, anchor), position(world, joined));
    CHECK(jointDistance > 1.8F);
    CHECK(jointDistance < 2.2F);
    CHECK(physics.stats().joints == 1);

    auto& joint = world.registry().get<hbn::Joint2D>(world.lookup(joined));
    joint.length = 3.0F;
    for (int frame = 0; frame < 120; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }
    const float updatedDistance =
        distance2D(position(world, anchor), position(world, joined));
    CHECK(updatedDistance > 2.8F);
    CHECK(updatedDistance < 3.2F);
    CHECK(physics.stats().joints == 1);
    CHECK(platform.valid());
}

TEST_CASE("physics2d concave polygon is decomposed without filling the notch") {
    hbn::World world;
    createPolygon(world, {0.0F, 0.0F},
                  {{0.0F, 0.0F}, {2.0F, 0.0F}, {2.0F, 1.0F}, {1.0F, 1.0F},
                   {1.0F, 2.0F}, {0.0F, 2.0F}});
    world.endFrame();

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.stats().staticBodies == 1);
    CHECK(physics.stats().shapes == 2);

    hbn::physics2d::Physics2DRaycastHit hit;
    CHECK_FALSE(physics.raycast({1.5F, 2.5F}, {0.0F, -1.0F}, 0.8F, 0xffffffffU, {}, &hit));
    REQUIRE(physics.raycast({0.5F, 2.5F}, {0.0F, -1.0F}, 4.0F, 0xffffffffU, {}, &hit));
    CHECK(hit.point.y > 1.9F);
    CHECK(hit.point.y < 2.1F);
}

TEST_CASE("physics2d polygon decomposes more than eight vertices") {
    hbn::World world;
    std::vector<hbn::Vec2> points;
    constexpr float kTau = 6.28318530717958647692F;
    for (int index = 0; index < 10; ++index) {
        const float angle = kTau * static_cast<float>(index) / 10.0F;
        points.push_back({std::cos(angle), std::sin(angle)});
    }
    createPolygon(world, {0.0F, 0.0F}, std::move(points));
    world.endFrame();

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.stats().shapes >= 2);

    hbn::physics2d::Physics2DRaycastHit hit;
    REQUIRE(physics.raycast({2.0F, 0.0F}, {-1.0F, 0.0F}, 4.0F, 0xffffffffU, {}, &hit));
    CHECK(hit.point.x > 0.8F);
    CHECK(hit.point.x < 1.2F);
}

TEST_CASE("physics2d polygon merge prefers fewer convex parts") {
    hbn::World world;
    createPolygon(world, {0.0F, 0.0F},
                  {{0.881789352488569F, 0.17119292392253926F},
                   {0.43896258391560883F, 0.8537839312822334F},
                   {-0.46410077244323306F, 0.8839862931492972F},
                   {-0.6424819128489243F, 0.006651637647980839F},
                   {0.47759983448745047F, -0.5018165817546546F},
                   {0.48073550764302786F, -0.20307661035964233F},
                   {0.4215672707562723F, -0.13692437212708106F}});
    world.endFrame();

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.stats().shapes == 2);
}

TEST_CASE("physics2d edge collider creates a polyline") {
    hbn::World world;
    createEdge(world, {0.0F, 0.0F}, {{-2.0F, 0.0F}, {0.0F, 0.0F}, {2.0F, 2.0F}});
    world.endFrame();

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.stats().shapes == 2);

    hbn::physics2d::Physics2DRaycastHit hit;
    REQUIRE(physics.raycast({-1.0F, 1.0F}, {0.0F, -1.0F}, 2.0F, 0xffffffffU, {}, &hit));
    CHECK(hit.point.y > -0.1F);
    CHECK(hit.point.y < 0.1F);
    REQUIRE(physics.raycast({1.0F, 2.0F}, {0.0F, -1.0F}, 2.0F, 0xffffffffU, {}, &hit));
    CHECK(hit.point.y > 0.9F);
    CHECK(hit.point.y < 1.1F);
}

TEST_CASE("physics2d keeps concave mesh parts convex") {
    hbn::World world;
    const hbn::PersistentId bodyId =
        world.commands().create({}, [&world](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = {0.0F, 4.0F, 0.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::RigidBody2D body;
            body.motionType = hbn::MotionType::Dynamic;
            world.registry().emplace<hbn::RigidBody2D>(entity, body);
            hbn::MeshCollision mesh;
            mesh.vertices = {{0.0F, 0.0F, 0.0F}, {2.0F, 0.0F, 0.0F}, {2.0F, 1.0F, 0.0F},
                             {1.0F, 1.0F, 0.0F}, {1.0F, 2.0F, 0.0F}, {0.0F, 2.0F, 0.0F}};
            mesh.indices = {0, 1, 2, 0, 2, 3, 0, 3, 4, 0, 4, 5};
            world.registry().emplace<hbn::MeshCollision>(entity, std::move(mesh));
        });
    world.endFrame();
    CHECK(bodyId.valid());

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.stats().shapes == 2);
}

TEST_CASE("physics2d runtime joint api creates queries and destroys") {
    hbn::World world;
    const hbn::PersistentId ground = createBox(world, {0.0F, 0.0F}, false, {20.0F, 1.0F});
    const hbn::PersistentId body = createBox(world, {0.0F, 4.0F}, true, {0.5F, 0.5F});
    world.endFrame();

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);

    hbn::physics2d::Physics2DJointConfig config;
    config.type = hbn::physics2d::Physics2DJointType::Distance;
    config.anchorA = {0.0F, 0.5F};
    config.anchorB = {0.0F, -0.25F};
    config.length = 2.0F;
    config.enableLimit = true;
    config.minLimit = 1.0F;
    config.maxLimit = 3.0F;
    const hbn::PersistentId joint(900);
    REQUIRE_MESSAGE(physics.createJoint(joint, body, ground, config, &error), error);
    CHECK(physics.hasJoint(joint));
    {
        const auto debug = physics.joints();
        REQUIRE(debug.size() == 1U);
        CHECK(debug[0].joint == joint);
        CHECK(debug[0].type == hbn::physics2d::Physics2DJointType::Distance);
        CHECK(debug[0].runtime);
        const hbn::Vec3 bodyPosition = position(world, body);
        CHECK(debug[0].anchorA.x == doctest::Approx(bodyPosition.x));
        CHECK(debug[0].anchorA.y == doctest::Approx(bodyPosition.y + 0.5F));
        CHECK(debug[0].anchorB.x == doctest::Approx(0.0F));
        CHECK(debug[0].anchorB.y == doctest::Approx(-0.25F));
    }
    CHECK(physics.stats().joints == 1);
    for (int frame = 0; frame < 5; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }
    CHECK(physics.hasJoint(joint));
    CHECK_FALSE(physics.createJoint(joint, body, ground, config, &error));
    CHECK(physics.destroyJoint(joint));
    CHECK_FALSE(physics.hasJoint(joint));
    CHECK(physics.joints().empty());
    CHECK(physics.stats().joints == 0);
}

TEST_CASE("physics2d wheel joint drives a dynamic wheel") {
    hbn::World world;
    const hbn::PersistentId chassis = createBox(world, {-2.0F, 3.0F}, false, {1.0F, 0.5F});
    const hbn::PersistentId wheel = createCircle(world, {1.0F, 3.0F}, true, 0.5F);
    world.endFrame();
    {
        auto& registry = world.registry();
        auto* body = registry.try_get<hbn::RigidBody2D>(world.lookup(wheel));
        REQUIRE(body != nullptr);
        body->gravityScale = 0.0F;
    }

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);

    hbn::physics2d::Physics2DJointConfig config;
    config.type = hbn::physics2d::Physics2DJointType::Wheel;
    config.axis = {0.0F, 1.0F};
    config.anchorB = {3.0F, 0.0F};
    config.enableMotor = true;
    config.motorSpeed = 2.0F;
    config.maxMotorForce = 100.0F;
    const hbn::PersistentId joint(901);
    REQUIRE_MESSAGE(physics.createJoint(joint, wheel, chassis, config, &error), error);
    for (int frame = 0; frame < 60; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }
    const auto* transform = world.registry().try_get<hbn::LocalTransform>(world.lookup(wheel));
    REQUIRE(transform != nullptr);
    CHECK(physics.hasJoint(joint));
    CHECK(physics.stats().joints == 1);
    CHECK(std::fabs(transform->rotation.z) > 0.1F);
    CHECK(std::fabs(transform->position.x - 1.0F) < 0.2F);
    CHECK(std::fabs(transform->position.y - 3.0F) < 0.3F);

    float angular = 0.0F;
    REQUIRE(physics.tryAngularVelocity(wheel, angular));
    CHECK(angular < -1.5F);
    REQUIRE(physics.setJointMotor(joint, true, 1.0F, 100.0F));
    REQUIRE(physics.setJointLimits(joint, true, -0.5F, 0.5F));
    for (int frame = 0; frame < 60; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }
    REQUIRE(physics.tryAngularVelocity(wheel, angular));
    CHECK(angular > -1.5F);
    CHECK(angular < -0.5F);
    CHECK_FALSE(physics.setJointMotor(hbn::PersistentId(999), true, 1.0F, 1.0F));
    CHECK_FALSE(physics.setJointLimits(hbn::PersistentId(999), true, 0.0F, 1.0F));
    CHECK(physics.destroyJoint(joint));
}

TEST_CASE("physics2d vehicle assembly drives wheel joints") {
    hbn::World world;
    const hbn::PersistentId chassis = createBox(world, {-2.0F, 3.0F}, false, {1.0F, 0.5F});
    const hbn::PersistentId wheel = createCircle(world, {1.0F, 3.0F}, true, 0.5F);
    world.endFrame();
    {
        auto& registry = world.registry();
        auto* body = registry.try_get<hbn::RigidBody2D>(world.lookup(wheel));
        REQUIRE(body != nullptr);
        body->gravityScale = 0.0F;
    }

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);

    hbn::physics2d::Physics2DVehicleConfig config;
    config.motorSpeed = 2.0F;
    hbn::physics2d::Physics2DVehicleWheel wheelConfig;
    wheelConfig.wheel = wheel;
    wheelConfig.anchorA = {3.0F, 0.0F};
    wheelConfig.anchorB = {0.0F, 0.0F};
    wheelConfig.axis = {0.0F, 1.0F};
    wheelConfig.frequency = 0.0F;
    wheelConfig.damping = 0.0F;
    wheelConfig.enableMotor = true;
    wheelConfig.maxMotorTorque = 100.0F;
    wheelConfig.drive = true;
    config.wheels.push_back(wheelConfig);
    const hbn::PersistentId vehicle(902);
    REQUIRE_MESSAGE(physics.createVehicle(vehicle, chassis, config, &error), error);
    CHECK(physics.hasVehicle(vehicle));
    CHECK_FALSE(physics.createVehicle(vehicle, chassis, config, &error));
    CHECK(physics.setVehicleMotor(vehicle, 2.0F, 100.0F));
    for (int frame = 0; frame < 60; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }
    const auto* transform = world.registry().try_get<hbn::LocalTransform>(world.lookup(wheel));
    REQUIRE(transform != nullptr);
    CHECK(std::fabs(transform->rotation.z) > 0.1F);
    CHECK(physics.stats().joints == 1);
    CHECK(physics.destroyVehicle(vehicle));
    CHECK_FALSE(physics.hasVehicle(vehicle));
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.stats().joints == 0);
    CHECK(chassis.valid());
}

TEST_CASE("physics2d vehicle component assembles and removes wheel joints") {
    hbn::World world;
    const hbn::PersistentId chassis = createBox(world, {-2.0F, 3.0F}, false, {1.0F, 0.5F});
    const hbn::PersistentId wheel = createCircle(world, {1.0F, 3.0F}, true, 0.5F);
    world.endFrame();
    {
        auto& registry = world.registry();
        auto* body = registry.try_get<hbn::RigidBody2D>(world.lookup(wheel));
        REQUIRE(body != nullptr);
        body->gravityScale = 0.0F;
        hbn::WheeledVehicle2D vehicle;
        vehicle.motorSpeed = 2.0F;
        hbn::WheeledVehicle2DWheel wheelComponent;
        wheelComponent.wheel = wheel;
        wheelComponent.anchorA = {3.0F, 0.0F};
        wheelComponent.anchorB = {0.0F, 0.0F};
        wheelComponent.axis = {0.0F, 1.0F};
        wheelComponent.frequency = 0.0F;
        wheelComponent.damping = 0.0F;
        wheelComponent.enableMotor = true;
        wheelComponent.maxMotorTorque = 100.0F;
        wheelComponent.drive = true;
        vehicle.wheels.push_back(wheelComponent);
        registry.emplace<hbn::WheeledVehicle2D>(world.lookup(chassis), vehicle);
    }

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    for (int frame = 0; frame < 60; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }
    CHECK(physics.hasVehicle(chassis));
    CHECK(physics.stats().joints == 1);
    const auto* transform = world.registry().try_get<hbn::LocalTransform>(world.lookup(wheel));
    REQUIRE(transform != nullptr);
    CHECK(std::fabs(transform->rotation.z) > 0.1F);

    float angular = 0.0F;
    REQUIRE(physics.tryAngularVelocity(wheel, angular));
    auto& vehicle = world.registry().get<hbn::WheeledVehicle2D>(world.lookup(chassis));
    vehicle.motorSpeed = -2.0F;
    for (int frame = 0; frame < 60; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }
    REQUIRE(physics.tryAngularVelocity(wheel, angular));
    CHECK(angular < -0.1F);
    CHECK(physics.stats().joints == 1);

    world.registry().remove<hbn::WheeledVehicle2D>(world.lookup(chassis));
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK_FALSE(physics.hasVehicle(chassis));
    CHECK(physics.stats().joints == 0);
}

TEST_CASE("physics2d angular velocity and torque drive dynamic bodies") {
    hbn::World world;
    const hbn::PersistentId bodyId = createBox(world, {0.0F, 10.0F}, true, {1.0F, 1.0F});
    world.endFrame();
    world.registry().get<hbn::RigidBody2D>(world.lookup(bodyId)).gravityScale = 0.0F;

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    REQUIRE(physics.setAngularVelocity(bodyId, 2.0F));
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);

    float angular = 0.0F;
    REQUIRE(physics.tryAngularVelocity(bodyId, angular));
    CHECK(angular == doctest::Approx(2.0F).epsilon(0.01));
    CHECK(physics.angularVelocity(bodyId) == doctest::Approx(2.0F).epsilon(0.01));

    REQUIRE(physics.addAngularImpulse(bodyId, 1.0F));
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    REQUIRE(physics.tryAngularVelocity(bodyId, angular));
    CHECK(angular > 2.0F);

    const float beforeTorque = angular;
    REQUIRE(physics.addTorque(bodyId, 1.0F));
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    REQUIRE(physics.tryAngularVelocity(bodyId, angular));
    CHECK(angular > beforeTorque);
    CHECK_FALSE(physics.addTorque(hbn::PersistentId(999), 1.0F));
    CHECK_FALSE(physics.setAngularVelocity(bodyId, std::numeric_limits<float>::infinity()));
}

TEST_CASE("physics2d force and impulse at world point create torque") {
    hbn::World world;
    const hbn::PersistentId bodyId = createBox(world, {0.0F, 10.0F}, true, {1.0F, 1.0F});
    world.endFrame();
    world.registry().get<hbn::RigidBody2D>(world.lookup(bodyId)).gravityScale = 0.0F;

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    REQUIRE(physics.applyForce(bodyId, {1.0F, 0.0F}, {0.5F, 10.5F}));
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    float angular = 0.0F;
    REQUIRE(physics.tryAngularVelocity(bodyId, angular));
    CHECK(std::fabs(angular) > 1.0e-4F);

    const float beforeImpulse = angular;
    REQUIRE(physics.applyLinearImpulse(bodyId, {-1.0F, 0.0F}, {0.5F, 10.5F}));
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    REQUIRE(physics.tryAngularVelocity(bodyId, angular));
    CHECK(angular > beforeImpulse);
    CHECK_FALSE(physics.applyForce(hbn::PersistentId(999), {1.0F, 0.0F}, {}));
}

TEST_CASE("physics2d body settings update in place preserves velocity") {
    hbn::World world;
    const hbn::PersistentId bodyId = createBox(world, {0.0F, 10.0F}, true, {1.0F, 1.0F});
    world.endFrame();

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    REQUIRE(physics.setLinearVelocity(bodyId, {2.0F, 0.0F}));
    REQUIRE(physics.setAngularVelocity(bodyId, 1.0F));

    auto& body = world.registry().get<hbn::RigidBody2D>(world.lookup(bodyId));
    body.mass = 2.0F;
    body.gravityScale = 0.0F;
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);

    hbn::Vec2 velocity;
    REQUIRE(physics.linearVelocity(bodyId, velocity));
    CHECK(velocity.x == doctest::Approx(2.0F));
    CHECK(velocity.y == doctest::Approx(0.0F).epsilon(0.01));
    float angular = 0.0F;
    REQUIRE(physics.tryAngularVelocity(bodyId, angular));
    CHECK(angular == doctest::Approx(1.0F).epsilon(0.01));

    body.fixedRotation = true;
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    REQUIRE(physics.tryAngularVelocity(bodyId, angular));
    CHECK(angular == doctest::Approx(0.0F).epsilon(0.01));

    CHECK_FALSE(physics.isContinuous(bodyId));
    body.continuous = true;
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.isContinuous(bodyId));
    body.continuous = false;
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK_FALSE(physics.isContinuous(bodyId));
    CHECK_FALSE(physics.isContinuous(hbn::PersistentId(999)));
}

TEST_CASE("physics2d global continuous collision toggles at runtime") {
    hbn::physics2d::Physics2DConfig config;
    config.enableContinuous = false;
    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);
    CHECK_FALSE(physics.continuousCollision());
    CHECK(physics.setContinuousCollision(true));
    CHECK(physics.continuousCollision());
    CHECK(physics.setContinuousCollision(false));
    CHECK_FALSE(physics.continuousCollision());

    hbn::physics2d::Physics2DWorld uninitialized;
    CHECK_FALSE(uninitialized.continuousCollision());
    CHECK_FALSE(uninitialized.setContinuousCollision(true));
}

TEST_CASE("physics2d debug shapes expose fixture geometry") {
    hbn::World world;
    const hbn::PersistentId box =
        createBox(world, {2.0F, 3.0F}, false, {1.0F, 0.5F}, 0, 0xffffffffU, true);
    const hbn::PersistentId circle = createCircle(world, {-2.0F, 1.0F}, true, 0.75F);
    world.endFrame();

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);

    const auto shapes = physics.debugShapes();
    REQUIRE(shapes.size() == 2U);
    const auto boxShape =
        std::find_if(shapes.begin(), shapes.end(), [box](const auto& shape) {
            return shape.owner == box;
        });
    REQUIRE(boxShape != shapes.end());
    CHECK(boxShape->kind == hbn::physics2d::Physics2DShapeKind::Polygon);
    CHECK(boxShape->sensor);
    REQUIRE(boxShape->points.size() == 4U);
    CHECK(boxShape->center.x == doctest::Approx(2.0F));
    CHECK(boxShape->center.y == doctest::Approx(3.0F));

    const auto circleShape =
        std::find_if(shapes.begin(), shapes.end(), [circle](const auto& shape) {
            return shape.owner == circle;
        });
    REQUIRE(circleShape != shapes.end());
    CHECK(circleShape->kind == hbn::physics2d::Physics2DShapeKind::Circle);
    CHECK_FALSE(circleShape->sensor);
    CHECK(circleShape->radius == doctest::Approx(0.75F));
    CHECK(circleShape->center.x == doctest::Approx(-2.0F));
    CHECK(circleShape->center.y == doctest::Approx(1.0F).epsilon(0.05));
}

TEST_CASE("physics2d world gravity updates at runtime") {
    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    CHECK(physics.gravity().x == doctest::Approx(0.0F));
    CHECK(physics.gravity().y == doctest::Approx(-9.81F));
    REQUIRE(physics.setGravity({1.5F, -3.0F}));
    CHECK(physics.gravity().x == doctest::Approx(1.5F));
    CHECK(physics.gravity().y == doctest::Approx(-3.0F));
    CHECK_FALSE(physics.setGravity({std::numeric_limits<float>::infinity(), 0.0F}));
    CHECK(physics.gravity().x == doctest::Approx(1.5F));

    hbn::physics2d::Physics2DWorld uninitialized;
    CHECK(uninitialized.gravity() == hbn::Vec2{});
    CHECK_FALSE(uninitialized.setGravity({0.0F, -1.0F}));
}

TEST_CASE("physics2d motion type update reuses body") {
    hbn::World world;
    const hbn::PersistentId bodyId = createBox(world, {0.0F, 10.0F}, true, {1.0F, 1.0F});
    world.endFrame();
    world.registry().get<hbn::RigidBody2D>(world.lookup(bodyId)).gravityScale = 0.0F;

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    REQUIRE(physics.setLinearVelocity(bodyId, {2.0F, 0.0F}));

    auto& body = world.registry().get<hbn::RigidBody2D>(world.lookup(bodyId));
    body.motionType = hbn::MotionType::Kinematic;
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.stats().dynamicBodies == 0);
    CHECK(physics.stats().kinematicBodies == 1);
    hbn::Vec2 velocity;
    REQUIRE(physics.linearVelocity(bodyId, velocity));
    CHECK(velocity.x == doctest::Approx(2.0F).epsilon(0.01));
    const auto* transform = world.registry().try_get<hbn::LocalTransform>(world.lookup(bodyId));
    REQUIRE(transform != nullptr);
    CHECK(transform->position.x > 0.0F);

    body.motionType = hbn::MotionType::Static;
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.stats().dynamicBodies == 0);
    CHECK(physics.stats().kinematicBodies == 0);
    CHECK(physics.stats().staticBodies == 1);
}

TEST_CASE("physics2d collider shape update preserves body velocity") {
    hbn::World world;
    const hbn::PersistentId bodyId = createBox(world, {0.0F, 10.0F}, true, {1.0F, 1.0F});
    world.endFrame();

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    REQUIRE(physics.setLinearVelocity(bodyId, {2.0F, 0.0F}));

    auto& collider = world.registry().get<hbn::Collider2D>(world.lookup(bodyId));
    collider.size = {1.5F, 1.0F};
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);

    hbn::Vec2 velocity;
    REQUIRE(physics.linearVelocity(bodyId, velocity));
    CHECK(velocity.x == doctest::Approx(2.0F));
}

TEST_CASE("physics2d mesh update preserves body velocity") {
    hbn::World world;
    const hbn::PersistentId bodyId =
        world.commands().create({}, [&world](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = {0.0F, 10.0F, 0.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::RigidBody2D body;
            body.motionType = hbn::MotionType::Dynamic;
            world.registry().emplace<hbn::RigidBody2D>(entity, body);
            hbn::MeshCollision mesh;
            mesh.vertices = {{-1.0F, -1.0F, 0.0F}, {1.0F, -1.0F, 0.0F},
                             {1.0F, 1.0F, 0.0F}, {-1.0F, 1.0F, 0.0F}};
            mesh.indices = {0, 1, 2, 0, 2, 3};
            world.registry().emplace<hbn::MeshCollision>(entity, std::move(mesh));
        });
    world.endFrame();

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    REQUIRE(physics.setLinearVelocity(bodyId, {2.0F, 0.0F}));

    auto& mesh = world.registry().get<hbn::MeshCollision>(world.lookup(bodyId));
    mesh.revision += 1U;
    mesh.vertices[0].x = -1.1F;
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);

    hbn::Vec2 velocity;
    REQUIRE(physics.linearVelocity(bodyId, velocity));
    CHECK(velocity.x == doctest::Approx(2.0F));
}

TEST_CASE("physics2d keeps disconnected sprite mesh contours separate") {
    hbn::World world;
    world.commands().create({}, [&world](const entt::entity entity) {
        hbn::LocalTransform transform;
        transform.position = {0.0F, 0.0F, 0.0F};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::RigidBody2D body;
        body.motionType = hbn::MotionType::Dynamic;
        world.registry().emplace<hbn::RigidBody2D>(entity, body);
        hbn::Collider2D collider;
        collider.shape = hbn::Collider2DShape::Sprite;
        world.registry().emplace<hbn::Collider2D>(entity, collider);
        hbn::MeshCollision mesh;
        mesh.vertices = {
            {-1.0F, -1.0F, 0.0F}, {0.0F, -1.0F, 0.0F}, {0.0F, 0.0F, 0.0F}, {-1.0F, 0.0F, 0.0F},
            {0.1F, 0.1F, 0.0F},   {1.0F, 0.1F, 0.0F},  {1.0F, 1.0F, 0.0F},  {0.1F, 1.0F, 0.0F}};
        mesh.indices = {0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7};
        world.registry().emplace<hbn::MeshCollision>(entity, std::move(mesh));
    });
    world.endFrame();

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.stats().bodies == 1);
    CHECK(physics.stats().shapes == 2);
}

TEST_CASE("physics2d uses baked sprite mesh when no collider component is present") {
    hbn::World world;
    const hbn::PersistentId ground = createBox(world, {0.0F, 0.0F}, false, {10.0F, 1.0F});
    const hbn::PersistentId sprite =
        world.commands().create({}, [&world](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = {0.0F, 4.0F, 0.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::RigidBody2D body;
            body.motionType = hbn::MotionType::Dynamic;
            world.registry().emplace<hbn::RigidBody2D>(entity, body);
            hbn::MeshCollision mesh;
            mesh.vertices = {
                {-0.5F, -0.5F, 0.0F}, {0.5F, -0.5F, 0.0F}, {0.5F, 0.5F, 0.0F}, {-0.5F, 0.5F, 0.0F}};
            mesh.indices = {0, 1, 2, 0, 2, 3};
            world.registry().emplace<hbn::MeshCollision>(entity, std::move(mesh));
        });
    world.endFrame();

    hbn::physics2d::Physics2DWorld physics;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize({}, &error), error);
    for (int frame = 0; frame < 240; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }
    const hbn::Vec3 landed = position(world, sprite);
    CHECK(landed.y > 0.9F);
    CHECK(landed.y < 1.3F);
    CHECK(physics.stats().dynamicBodies == 1);
    CHECK(physics.stats().staticBodies == 1);
    CHECK(physics.stats().shapes == 2);
    CHECK(ground.valid());
}
