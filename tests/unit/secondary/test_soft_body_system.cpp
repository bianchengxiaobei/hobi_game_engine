#include <doctest/doctest.h>

#include <hbn/asset/asset.hpp>
#include <hbn/physics/physics.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/secondary/soft_body_system.hpp>
#include <hbn/world/world.hpp>

#include <string>
#include <vector>

namespace {

hbn::asset::AssetGuid makeGuid() {
    hbn::asset::AssetGuid guid;
    guid.bytes[0] = 1;
    return guid;
}

hbn::secondary::SoftBodySource makeSource() {
    hbn::secondary::SoftBodySource source;
    source.cloth.version = 1;
    source.cloth.sourceMesh = makeGuid();
    source.cloth.sourceHash = "cloth-source";
    source.cloth.contentHash = 0x1234U;
    source.cloth.topologyHash = 0x5678U;
    source.cloth.skin.push_back(hbn::secondary::ClothSkinBinding{0, "Hips", 1.0F});
    source.vertices = {
        {0.0F, 0.0F, 0.0F},
        {0.5F, 0.0F, 0.0F},
        {0.0F, 0.0F, 0.5F},
        {0.5F, 0.0F, 0.5F},
    };
    source.indices = {0, 1, 2, 1, 3, 2};
    return source;
}

} // namespace

TEST_CASE("soft body system creates a skinned instance and extracts state") {
    hbn::World world;
    const hbn::PersistentId ownerId = world.commands().create();
    const hbn::PersistentId jointId = world.commands().create();
    world.endFrame();

    const entt::entity owner = world.lookup(ownerId);
    const entt::entity joint = world.lookup(jointId);
    entt::registry& registry = world.registry();
    REQUIRE(registry.valid(owner));
    REQUIRE(registry.valid(joint));

    registry.emplace<hbn::LocalTransform>(owner);
    registry.emplace<hbn::LocalTransform>(joint);
    registry.emplace<hbn::Name>(joint, hbn::Name{"Hips"});
    hbn::SkinBinding skin;
    skin.joints = {jointId};
    skin.inverseBindMatrices = {hbn::Mat4::identity()};
    registry.emplace<hbn::SkinBinding>(owner, skin);
    hbn::SoftBody body;
    body.cloth = makeGuid();
    body.iterations = 5;
    registry.emplace<hbn::SoftBody>(owner, body);

    const hbn::secondary::SoftBodySource source = makeSource();
    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);

    hbn::secondary::SoftBodySystem system;
    system.setPhysics(&physics);
    system.setSourceProvider(
        [source](const hbn::asset::AssetGuid&, hbn::secondary::SoftBodySource& out, std::string*) {
            out = source;
            return true;
        });
    const std::uint64_t systemId = hbn::secondary::registerSoftBodySystem(world, system);
    CHECK(systemId != 0);
    const auto systems = world.scheduler().systems(hbn::FramePhase::FixedUpdate);
    REQUIRE(systems.size() == 1);
    CHECK(systems.front().name == "hbn.secondary.softbody");
    CHECK(systems.front().priority == 10);

    world.runPhase(hbn::FramePhase::FixedUpdate, 1.0F / 60.0F);

    const auto& stats = system.stats();
    CHECK(stats.instances == 1);
    CHECK(stats.active == 1);
    CHECK(stats.skinned == 1);
    CHECK(physics.hasSoftBody(ownerId));

    const hbn::SoftBodyState* state = registry.try_get<hbn::SoftBodyState>(owner);
    REQUIRE(state != nullptr);
    CHECK(state->valid);
    REQUIRE(state->positions.size() == source.vertices.size());
    REQUIRE(state->normals.size() == source.vertices.size());
    CHECK(state->indices == source.indices);
    CHECK(state->previousPositions.size() == state->positions.size());
    CHECK(state->bounds.min.x <= state->bounds.max.x);
    CHECK(state->bounds.min.y <= state->bounds.max.y);
    CHECK(state->bounds.min.z <= state->bounds.max.z);

    hbn::LocalTransform* jointTransform = registry.try_get<hbn::LocalTransform>(joint);
    REQUIRE(jointTransform != nullptr);
    jointTransform->position.x = 1.0F;
    const std::uint32_t revision = state->revision;
    world.runPhase(hbn::FramePhase::FixedUpdate, 1.0F / 60.0F);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    world.runPhase(hbn::FramePhase::FixedUpdate, 1.0F / 60.0F);

    CHECK(state->revision > revision);
    CHECK(state->positions[0].x > 0.1F);
    CHECK(registry.try_get<hbn::SoftBodyState>(owner)->valid);
    physics.shutdown();
}

TEST_CASE("soft body system retries a temporarily unavailable source") {
    hbn::World world;
    const hbn::PersistentId ownerId = world.commands().create();
    world.endFrame();

    entt::registry& registry = world.registry();
    const entt::entity owner = world.lookup(ownerId);
    REQUIRE(registry.valid(owner));
    registry.emplace<hbn::LocalTransform>(owner);
    hbn::SoftBody body;
    body.cloth = makeGuid();
    registry.emplace<hbn::SoftBody>(owner, body);

    hbn::secondary::SoftBodySource source = makeSource();
    source.cloth.skin.clear();

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);

    int sourceCalls = 0;
    hbn::secondary::SoftBodySystem system;
    system.setPhysics(&physics);
    system.setSourceProvider([source, &sourceCalls](const hbn::asset::AssetGuid&,
                                                    hbn::secondary::SoftBodySource& out,
                                                    std::string* sourceError) {
        ++sourceCalls;
        if (sourceCalls == 1) {
            if (sourceError != nullptr) {
                *sourceError = "asset is not ready";
            }
            return false;
        }
        out = source;
        return true;
    });
    hbn::secondary::registerSoftBodySystem(world, system);

    world.runPhase(hbn::FramePhase::FixedUpdate, 1.0F / 60.0F);
    CHECK(sourceCalls == 1);
    CHECK_FALSE(registry.try_get<hbn::SoftBodyState>(owner)->valid);

    world.runPhase(hbn::FramePhase::FixedUpdate, 1.0F / 60.0F);
    CHECK(sourceCalls == 2);
    const hbn::SoftBodyState* state = registry.try_get<hbn::SoftBodyState>(owner);
    REQUIRE(state != nullptr);
    CHECK(state->valid);
    CHECK(physics.hasSoftBody(ownerId));
    physics.shutdown();
}

TEST_CASE("soft body system collides with a static rigid body") {
    hbn::World world;
    const hbn::PersistentId ownerId = world.commands().create();
    const hbn::PersistentId groundId = world.commands().create();
    world.endFrame();

    entt::registry& registry = world.registry();
    const entt::entity owner = world.lookup(ownerId);
    const entt::entity ground = world.lookup(groundId);
    REQUIRE(registry.valid(owner));
    REQUIRE(registry.valid(ground));

    registry.emplace<hbn::LocalTransform>(owner);
    hbn::SoftBody body;
    body.cloth = makeGuid();
    registry.emplace<hbn::SoftBody>(owner, body);
    registry.emplace<hbn::LocalTransform>(ground).position = {0.0F, -0.1F, 0.0F};
    registry.emplace<hbn::RigidBody>(ground).motionType = hbn::MotionType::Static;
    hbn::Collider collider;
    collider.size = {10.0F, 0.2F, 10.0F};
    registry.emplace<hbn::Collider>(ground, collider);

    hbn::secondary::SoftBodySource source;
    source.cloth.version = 1;
    source.cloth.sourceMesh = makeGuid();
    source.cloth.sourceHash = "ground-cloth";
    source.cloth.contentHash = 0x9abcU;
    source.cloth.topologyHash = 0xdef0U;
    source.vertices = {
        {0.0F, 2.0F, 0.0F}, {0.5F, 2.0F, 0.0F}, {0.0F, 2.0F, 0.5F}, {0.5F, 2.0F, 0.5F}};
    source.indices = {0, 1, 2, 1, 3, 2};

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);
    hbn::secondary::SoftBodySystem system;
    system.setPhysics(&physics);
    system.setSourceProvider(
        [source](const hbn::asset::AssetGuid&, hbn::secondary::SoftBodySource& out, std::string*) {
            out = source;
            return true;
        });
    hbn::secondary::registerSoftBodySystem(world, system);

    world.runPhase(hbn::FramePhase::FixedUpdate, 1.0F / 60.0F);
    REQUIRE(physics.hasSoftBody(ownerId));
    for (int frame = 0; frame < 120; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
        world.runPhase(hbn::FramePhase::FixedUpdate, 1.0F / 60.0F);
    }

    const hbn::SoftBodyState* state = registry.try_get<hbn::SoftBodyState>(owner);
    REQUIRE(state != nullptr);
    REQUIRE(state->valid);
    CHECK(state->bounds.min.y > -0.3F);
    physics.shutdown();
}
