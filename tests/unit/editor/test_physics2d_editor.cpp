#include <doctest/doctest.h>

#include <hbn/editor/editor_inspector.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/world.hpp>

#include <string>

TEST_CASE("editor inspector round-trips 2d physics components") {
    hbn::World world;
    const hbn::PersistentId id = world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::Name>(entity, hbn::Name{"Body2D"});
        world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
    });
    world.endFrame();
    hbn::editor::EditorInspector inspector(world);

    REQUIRE(inspector.addComponent(id, "RigidBody2D"));
    REQUIRE(inspector.addComponent(id, "Collider2D"));
    REQUIRE(inspector.addComponent(id, "Joint2D"));
    REQUIRE(inspector.addComponent(id, "WheeledVehicle2D"));

    hbn::editor::EditorRigidBody2DSettings body;
    REQUIRE(inspector.readRigidBody2D(id, body));
    CHECK(body.present);
    body.motionType = hbn::MotionType::Kinematic;
    body.mass = 3.0F;
    body.gravityScale = 0.25F;
    body.linearDamping = 0.1F;
    body.angularDamping = 0.2F;
    body.fixedRotation = true;
    body.continuous = true;
    body.enabled = false;
    std::string error;
    REQUIRE_MESSAGE(inspector.applyRigidBody2D(id, body, &error), error);

    hbn::editor::EditorCollider2DSettings collider;
    REQUIRE(inspector.readCollider2D(id, collider));
    CHECK(collider.present);
    collider.shape = hbn::Collider2DShape::Polygon;
    collider.size = {2.0F, 1.0F};
    collider.radius = 0.75F;
    collider.offset = {0.25F, -0.5F};
    collider.points = {{-1.0F, -0.5F}, {1.0F, -0.5F}, {0.0F, 0.5F}};
    collider.trigger = true;
    collider.enabled = false;
    collider.friction = 0.2F;
    collider.restitution = 0.4F;
    collider.layer = 2;
    collider.mask = 3;
    REQUIRE_MESSAGE(inspector.applyCollider2D(id, collider, &error), error);

    hbn::editor::EditorJoint2DSettings joint;
    REQUIRE(inspector.readJoint2D(id, joint));
    CHECK(joint.present);
    joint.connected = 42;
    joint.kind = hbn::Joint2DKind::Revolute;
    joint.anchorA = {0.1F, 0.2F};
    joint.anchorB = {-0.1F, -0.2F};
    joint.axis = {0.0F, 1.0F};
    joint.length = 2.0F;
    joint.enableLimit = true;
    joint.minLimit = -0.5F;
    joint.maxLimit = 0.5F;
    joint.enableMotor = true;
    joint.motorSpeed = 1.5F;
    joint.maxMotorForce = 20.0F;
    joint.frequency = 2.0F;
    joint.damping = 0.5F;
    joint.collideConnected = true;
    joint.enabled = false;
    REQUIRE_MESSAGE(inspector.applyJoint2D(id, joint, &error), error);

    hbn::editor::EditorWheeledVehicle2DSettings vehicle;
    REQUIRE(inspector.readWheeledVehicle2D(id, vehicle));
    CHECK(vehicle.present);
    vehicle.motorSpeed = 2.5F;
    vehicle.enabled = false;
    hbn::editor::EditorWheeledVehicle2DWheelSettings wheel;
    wheel.wheel = 42;
    wheel.anchorA = {1.0F, -0.5F};
    wheel.anchorB = {0.0F, 0.0F};
    wheel.axis = {0.0F, 1.0F};
    wheel.frequency = 3.0F;
    wheel.damping = 0.5F;
    wheel.enableLimit = true;
    wheel.minLimit = -0.5F;
    wheel.maxLimit = 0.5F;
    wheel.enableMotor = true;
    wheel.maxMotorTorque = 250.0F;
    wheel.drive = true;
    vehicle.wheels.push_back(wheel);
    REQUIRE_MESSAGE(inspector.applyWheeledVehicle2D(id, vehicle, &error), error);

    hbn::editor::EditorRigidBody2DSettings readBody;
    REQUIRE(inspector.readRigidBody2D(id, readBody));
    CHECK(readBody.motionType == hbn::MotionType::Kinematic);
    CHECK(readBody.mass == doctest::Approx(3.0F));
    CHECK(readBody.gravityScale == doctest::Approx(0.25F));
    CHECK(readBody.fixedRotation);
    CHECK(readBody.continuous);
    CHECK_FALSE(readBody.enabled);

    hbn::editor::EditorCollider2DSettings readCollider;
    REQUIRE(inspector.readCollider2D(id, readCollider));
    CHECK(readCollider.shape == hbn::Collider2DShape::Polygon);
    REQUIRE(readCollider.points.size() == 3U);
    CHECK(readCollider.points[2] == (hbn::Vec2{0.0F, 0.5F}));
    CHECK(readCollider.trigger);
    CHECK_FALSE(readCollider.enabled);
    CHECK(readCollider.layer == 2U);
    CHECK(readCollider.mask == 3U);

    hbn::editor::EditorJoint2DSettings readJoint;
    REQUIRE(inspector.readJoint2D(id, readJoint));
    CHECK(readJoint.connected == 42U);
    CHECK(readJoint.kind == hbn::Joint2DKind::Revolute);
    CHECK(readJoint.anchorA == (hbn::Vec2{0.1F, 0.2F}));
    CHECK(readJoint.enableLimit);
    CHECK(readJoint.minLimit == doctest::Approx(-0.5F));
    CHECK_FALSE(readJoint.enabled);

    hbn::editor::EditorWheeledVehicle2DSettings readVehicle;
    REQUIRE(inspector.readWheeledVehicle2D(id, readVehicle));
    CHECK(readVehicle.present);
    CHECK(readVehicle.motorSpeed == doctest::Approx(2.5F));
    CHECK_FALSE(readVehicle.enabled);
    REQUIRE(readVehicle.wheels.size() == 1U);
    CHECK(readVehicle.wheels[0].wheel == 42U);
    CHECK(readVehicle.wheels[0].anchorA == (hbn::Vec2{1.0F, -0.5F}));
    CHECK(readVehicle.wheels[0].enableLimit);
    CHECK(readVehicle.wheels[0].maxMotorTorque == doctest::Approx(250.0F));

    hbn::editor::EditorCollider2DSettings invalid = readCollider;
    invalid.points = {{0.0F, 0.0F}, {1.0F, 0.0F}};
    CHECK_FALSE(inspector.applyCollider2D(id, invalid, &error));

    CHECK(inspector.removeComponent(id, "RigidBody2D"));
    CHECK(inspector.removeComponent(id, "Collider2D"));
    CHECK(inspector.removeComponent(id, "Joint2D"));
    CHECK(inspector.removeComponent(id, "WheeledVehicle2D"));
    const entt::entity entity = world.lookup(id);
    CHECK(world.registry().try_get<hbn::RigidBody2D>(entity) == nullptr);
    CHECK(world.registry().try_get<hbn::Collider2D>(entity) == nullptr);
    CHECK(world.registry().try_get<hbn::Joint2D>(entity) == nullptr);
    CHECK(world.registry().try_get<hbn::WheeledVehicle2D>(entity) == nullptr);
}
