#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <hbn/physics/convex_decomposition.hpp>
#include <hbn/physics/physics.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/sprite_collision.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <utility>
#include <vector>

namespace {

hbn::PersistentId createTransformBody(hbn::World& world, const bool dynamic,
                                      const hbn::Vec3 position, const hbn::Vec3 size,
                                      const std::uint32_t layer = 0,
                                      const std::uint32_t mask = 0xffffffffU) {
    return world.commands().create(
        {}, [&world, dynamic, position, size, layer, mask](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = position;
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::Collider collider;
            collider.shape = hbn::ColliderShape::Box;
            collider.size = size;
            collider.layer = layer;
            collider.mask = mask;
            world.registry().emplace<hbn::Collider>(entity, collider);
            if (dynamic) {
                hbn::RigidBody body;
                body.motionType = hbn::MotionType::Dynamic;
                body.mass = 1.0F;
                world.registry().emplace<hbn::RigidBody>(entity, body);
            }
        });
}

std::vector<hbn::Vec3> gridPoints(const int count) {
    std::vector<hbn::Vec3> points;
    points.reserve(static_cast<std::size_t>(count * count * count));
    for (int x = 0; x < count; ++x) {
        for (int y = 0; y < count; ++y) {
            for (int z = 0; z < count; ++z) {
                const float scale = 2.0F / static_cast<float>(count - 1);
                points.push_back({-1.0F + static_cast<float>(x) * scale,
                                  -1.0F + static_cast<float>(y) * scale,
                                  -1.0F + static_cast<float>(z) * scale});
            }
        }
    }
    return points;
}

std::vector<hbn::Vec3> boxHullVertices(const float half) {
    return {{-half, -half, -half}, {half, -half, -half}, {half, half, -half}, {-half, half, -half},
            {-half, -half, half},  {half, -half, half},  {half, half, half},  {-half, half, half}};
}

hbn::PersistentId createCompoundBody(hbn::World& world, const bool dynamic,
                                     const hbn::Vec3 position, std::vector<hbn::CompoundPart> parts,
                                     const std::uint32_t layer = 0,
                                     const std::uint32_t mask = 0xffffffffU) {
    return world.commands().create({}, [&world, dynamic, position, parts = std::move(parts), layer,
                                        mask](const entt::entity entity) {
        hbn::LocalTransform transform;
        transform.position = position;
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::CompoundCollider collider;
        collider.parts = parts;
        collider.layer = layer;
        collider.mask = mask;
        world.registry().emplace<hbn::CompoundCollider>(entity, collider);
        if (dynamic) {
            hbn::RigidBody body;
            body.motionType = hbn::MotionType::Dynamic;
            body.mass = 1.0F;
            world.registry().emplace<hbn::RigidBody>(entity, body);
        }
    });
}

} // namespace

TEST_CASE("physics height field collider supports raycast and rigid bodies") {
    hbn::World world;
    const hbn::PersistentId terrain = world.commands().create(
        {}, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            hbn::HeightFieldCollider collider;
            collider.sampleCount = 4;
            collider.offset = {-15.0F, 0.0F, -15.0F};
            collider.scale = {10.0F, 2.0F, 10.0F};
            collider.heights.assign(16, 0.5F);
            collider.friction = 0.8F;
            collider.layer = 2;
            world.registry().emplace<hbn::HeightFieldCollider>(entity, std::move(collider));
        });
    const hbn::PersistentId box =
        createTransformBody(world, true, {0.0F, 3.0F, 0.0F}, {1.0F, 1.0F, 1.0F});
    world.commands().flush(world.registry());

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);

    for (int frame = 0; frame < 240; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }

    const hbn::LocalTransform* boxTransform =
        world.registry().try_get<hbn::LocalTransform>(world.lookup(box));
    REQUIRE(boxTransform != nullptr);
    CHECK(boxTransform->position.y > 1.35F);
    CHECK(boxTransform->position.y < 1.7F);

    hbn::physics::PhysicsRaycastHit hit;
    REQUIRE(physics.raycast({5.0F, 3.0F, 5.0F}, {0.0F, -1.0F, 0.0F}, 10.0F, 1U << 2, {},
                            &hit));
    CHECK(hit.target == terrain);
    CHECK(hit.point.y > 0.95F);
    CHECK(hit.point.y < 1.05F);
    CHECK_FALSE(physics.raycast({5.0F, 3.0F, 5.0F}, {0.0F, -1.0F, 0.0F}, 10.0F, 1U << 1,
                                {}, &hit));
    CHECK(physics.stats().staticBodies == 1);
    CHECK(physics.stats().dynamicBodies == 1);

    hbn::physics::CharacterConfig characterConfig;
    characterConfig.radius = 0.4F;
    characterConfig.height = 1.8F;
    characterConfig.mask = 1U << 2;
    const hbn::PersistentId grounded(950);
    REQUIRE_MESSAGE(physics.createCharacter(grounded, {8.0F, 3.0F, 8.0F},
                                            hbn::Quat::identity(), characterConfig, &error),
                    error);
    hbn::physics::CharacterState state;
    for (int frame = 0; frame < 180; ++frame) {
        REQUIRE_MESSAGE(physics.moveCharacter(grounded, {}, 1.0F / 60.0F, &state, &error),
                        error);
    }
    CHECK(state.grounded);
    CHECK(state.position.y > 0.8F);
    CHECK(state.position.y < 1.2F);

    characterConfig.mask = 1U << 1;
    const hbn::PersistentId masked(951);
    REQUIRE_MESSAGE(physics.createCharacter(masked, {10.0F, 3.0F, 10.0F},
                                            hbn::Quat::identity(), characterConfig, &error),
                    error);
    for (int frame = 0; frame < 90; ++frame) {
        REQUIRE_MESSAGE(physics.moveCharacter(masked, {}, 1.0F / 60.0F, &state, &error),
                        error);
    }
    CHECK_FALSE(state.grounded);
    CHECK(state.position.y < 0.0F);
    CHECK(physics.destroyCharacter(grounded));
    CHECK(physics.destroyCharacter(masked));

    world.commands().destroy(terrain);
    world.endFrame();
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.stats().staticBodies == 0);
    physics.shutdown();
}

TEST_CASE("physics simulates a dynamic box falling onto a static collider") {
    hbn::World world;
    const hbn::PersistentId ground =
        createTransformBody(world, false, {0.0F, -0.5F, 0.0F}, {20.0F, 1.0F, 20.0F});
    const hbn::PersistentId box =
        createTransformBody(world, true, {0.0F, 3.0F, 0.0F}, {1.0F, 1.0F, 1.0F});
    world.commands().flush(world.registry());

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);

    for (int frame = 0; frame < 240; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }

    const hbn::LocalTransform* boxTransform =
        world.registry().try_get<hbn::LocalTransform>(world.lookup(box));
    REQUIRE(boxTransform != nullptr);
    CHECK(boxTransform->position.y > 0.35F);
    CHECK(boxTransform->position.y < 0.7F);

    const hbn::physics::PhysicsStats stats = physics.stats();
    CHECK(stats.bodies == 2);
    CHECK(stats.dynamicBodies == 1);
    CHECK(stats.staticBodies == 1);

    world.registry().remove<hbn::Collider>(world.lookup(box));
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.stats().bodies == 1);

    world.commands().destroy(ground);
    world.commands().flush(world.registry());
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.stats().bodies == 0);
    physics.shutdown();
    CHECK_FALSE(physics.initialized());
}

TEST_CASE("physics simulates a compound collider falling and contacting as one body") {
    hbn::World world;
    createTransformBody(world, false, {0.0F, -0.5F, 0.0F}, {20.0F, 1.0F, 20.0F});
    hbn::CompoundPart left;
    left.shape = hbn::CompoundPartShape::Box;
    left.center = {-0.6F, 0.0F, 0.0F};
    left.size = {1.0F, 1.0F, 1.0F};
    hbn::CompoundPart right = left;
    right.center.x = 0.6F;
    const hbn::PersistentId body =
        createCompoundBody(world, true, {0.0F, 3.0F, 0.0F}, {left, right});
    world.commands().flush(world.registry());

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);
    for (int frame = 0; frame < 240; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }

    const hbn::LocalTransform* transform =
        world.registry().try_get<hbn::LocalTransform>(world.lookup(body));
    REQUIRE(transform != nullptr);
    CHECK(transform->position.y > 0.35F);
    CHECK(transform->position.y < 0.7F);
    CHECK(std::abs(transform->position.x) < 0.2F);
    const hbn::physics::PhysicsStats stats = physics.stats();
    CHECK(stats.bodies == 2);
    CHECK(stats.dynamicBodies == 1);
    CHECK(stats.staticBodies == 1);
    physics.shutdown();
}

TEST_CASE("physics convex hull collider falls and contacts the ground") {
    hbn::World world;
    createTransformBody(world, false, {0.0F, -0.5F, 0.0F}, {20.0F, 1.0F, 20.0F});
    const hbn::PersistentId body = world.commands().create({}, [&world](const entt::entity entity) {
        hbn::LocalTransform transform;
        transform.position = {0.0F, 3.0F, 0.0F};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::Collider collider;
        collider.shape = hbn::ColliderShape::ConvexHull;
        collider.size = {1.0F, 1.0F, 1.0F};
        world.registry().emplace<hbn::Collider>(entity, collider);
        hbn::MeshCollision mesh;
        mesh.vertices = boxHullVertices(0.5F);
        world.registry().emplace<hbn::MeshCollision>(entity, mesh);
        hbn::RigidBody rigidBody;
        rigidBody.motionType = hbn::MotionType::Dynamic;
        rigidBody.mass = 1.0F;
        world.registry().emplace<hbn::RigidBody>(entity, rigidBody);
    });
    world.commands().flush(world.registry());

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);
    for (int frame = 0; frame < 240; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }

    const hbn::LocalTransform* transform =
        world.registry().try_get<hbn::LocalTransform>(world.lookup(body));
    REQUIRE(transform != nullptr);
    CHECK(transform->position.y > 0.35F);
    CHECK(transform->position.y < 0.7F);
    CHECK(physics.stats().convexHullFallbacks == 0);
    physics.shutdown();
}

TEST_CASE("physics convex hull falls back to a box for degenerate vertices") {
    hbn::World world;
    createTransformBody(world, false, {0.0F, -0.5F, 0.0F}, {20.0F, 1.0F, 20.0F});
    const hbn::PersistentId body = world.commands().create({}, [&world](const entt::entity entity) {
        hbn::LocalTransform transform;
        transform.position = {0.0F, 3.0F, 0.0F};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::Collider collider;
        collider.shape = hbn::ColliderShape::ConvexHull;
        collider.size = {1.0F, 1.0F, 1.0F};
        world.registry().emplace<hbn::Collider>(entity, collider);
        hbn::MeshCollision mesh;
        mesh.vertices = {
            {0.0F, 0.0F, 0.0F}, {0.5F, 0.0F, 0.0F}, {1.0F, 0.0F, 0.0F}, {1.5F, 0.0F, 0.0F}};
        world.registry().emplace<hbn::MeshCollision>(entity, mesh);
        hbn::RigidBody rigidBody;
        rigidBody.motionType = hbn::MotionType::Dynamic;
        rigidBody.mass = 1.0F;
        world.registry().emplace<hbn::RigidBody>(entity, rigidBody);
    });
    world.commands().flush(world.registry());

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);
    for (int frame = 0; frame < 240; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }

    const hbn::LocalTransform* transform =
        world.registry().try_get<hbn::LocalTransform>(world.lookup(body));
    REQUIRE(transform != nullptr);
    CHECK(transform->position.y > 0.35F);
    CHECK(transform->position.y < 0.7F);
    CHECK(physics.stats().convexHullFallbacks > 0);
    physics.shutdown();
}

TEST_CASE("convex decomposition budgets parts and loads into a compound collider") {
    const std::vector<hbn::Vec3> points = gridPoints(5);
    const std::span<const hbn::Vec3> vertexSpan(points);
    const std::span<const std::uint32_t> indexSpan;
    hbn::physics::ConvexDecompositionSettings settings;
    settings.maxParts = 4;
    settings.maxVerticesPerPart = 64;
    settings.quality = 1.0F;
    hbn::physics::ConvexDecomposition decomposition;
    std::string error;
    REQUIRE_MESSAGE(
        hbn::physics::decomposeConvexMesh(vertexSpan, indexSpan, settings, decomposition, &error),
        error);
    CHECK(decomposition.sourceHash == hbn::physics::hashConvexMesh(vertexSpan, indexSpan));
    REQUIRE(decomposition.parts.size() == 4);
    for (const hbn::CompoundPart& part : decomposition.parts) {
        CHECK(part.shape == hbn::CompoundPartShape::ConvexHull);
        CHECK(part.vertices.size() >= 4);
        CHECK(part.vertices.size() <= settings.maxVerticesPerPart);
    }

    const std::string sidecar = hbn::physics::encodeConvexDecompositionSidecar(decomposition);
    hbn::physics::ConvexDecomposition decoded;
    REQUIRE_MESSAGE(hbn::physics::decodeConvexDecompositionSidecar(
                        sidecar, settings, decomposition.sourceHash, decoded, &error),
                    error);
    CHECK(decoded.parts.size() == decomposition.parts.size());
    REQUIRE(decoded.parts.size() == 4);
    CHECK(decoded.parts[0].vertices.size() == decomposition.parts[0].vertices.size());
    CHECK_FALSE(hbn::physics::decodeConvexDecompositionSidecar(
        sidecar, settings, decomposition.sourceHash + 1, decoded, &error));
    hbn::physics::ConvexDecompositionSettings changedSettings = settings;
    changedSettings.maxParts = 8;
    CHECK_FALSE(hbn::physics::decodeConvexDecompositionSidecar(
        sidecar, changedSettings, decomposition.sourceHash, decoded, &error));

    const std::filesystem::path sidecarPath =
        std::filesystem::temp_directory_path() / "hbn_convex_test.hbnconvex";
    {
        std::ofstream sidecarFile(sidecarPath, std::ios::binary | std::ios::trunc);
        REQUIRE(sidecarFile);
        sidecarFile.write(sidecar.data(), static_cast<std::streamsize>(sidecar.size()));
    }
    hbn::World sidecarWorld;
    const hbn::PersistentId sidecarEntity =
        sidecarWorld.commands().create({}, [&sidecarWorld, &points](const entt::entity entity) {
            sidecarWorld.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            hbn::MeshCollision mesh;
            mesh.vertices = points;
            sidecarWorld.registry().emplace<hbn::MeshCollision>(entity, mesh);
        });
    sidecarWorld.commands().flush(sidecarWorld.registry());
    REQUIRE_MESSAGE(hbn::physics::applyConvexDecompositionSidecar(sidecarWorld, sidecarEntity,
                                                                  sidecarPath, settings, &error),
                    error);
    sidecarWorld.endFrame(0.0F);
    const auto* sidecarCompound =
        sidecarWorld.registry().try_get<hbn::CompoundCollider>(sidecarWorld.lookup(sidecarEntity));
    REQUIRE(sidecarCompound != nullptr);
    CHECK(sidecarCompound->parts.size() == 4);
    std::error_code filesystemError;
    std::filesystem::remove(sidecarPath, filesystemError);

    hbn::World world;
    createTransformBody(world, false, {0.0F, -0.5F, 0.0F}, {20.0F, 1.0F, 20.0F});
    const hbn::PersistentId body = world.commands().create({}, [&world](const entt::entity entity) {
        hbn::LocalTransform transform;
        transform.position = {0.0F, 3.0F, 0.0F};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::Collider collider;
        collider.friction = 0.3F;
        collider.layer = 2;
        world.registry().emplace<hbn::Collider>(entity, collider);
        hbn::RigidBody rigidBody;
        rigidBody.motionType = hbn::MotionType::Dynamic;
        rigidBody.mass = 1.0F;
        world.registry().emplace<hbn::RigidBody>(entity, rigidBody);
    });
    world.commands().flush(world.registry());
    REQUIRE_MESSAGE(hbn::physics::applyConvexDecomposition(world, body, decomposition, &error),
                    error);
    world.endFrame(0.0F);
    const entt::entity entity = world.lookup(body);
    const auto* compound = world.registry().try_get<hbn::CompoundCollider>(entity);
    REQUIRE(compound != nullptr);
    CHECK(compound->revision == 1);
    CHECK(compound->friction == doctest::Approx(0.3F));
    CHECK(compound->layer == 2);
    CHECK((world.registry().try_get<hbn::Collider>(entity) == nullptr));
    CHECK(compound->parts.size() == 4);

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);
    for (int frame = 0; frame < 240; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }
    const hbn::LocalTransform* transform = world.registry().try_get<hbn::LocalTransform>(entity);
    REQUIRE(transform != nullptr);
    CHECK(transform->position.y > 0.2F);
    CHECK(transform->position.y < 1.5F);
    CHECK(physics.stats().convexHullFallbacks == 0);
    physics.shutdown();
}

TEST_CASE("physics compound collider overrides a single collider on the same body") {
    hbn::World world;
    hbn::CompoundPart boxPart;
    boxPart.shape = hbn::CompoundPartShape::Box;
    boxPart.center = {4.0F, 0.0F, 0.0F};
    boxPart.size = {1.0F, 1.0F, 1.0F};
    hbn::CompoundPart spherePart;
    spherePart.shape = hbn::CompoundPartShape::Sphere;
    spherePart.center = {6.0F, 0.0F, 0.0F};
    spherePart.size = {1.0F, 1.0F, 1.0F};
    hbn::CompoundPart capsulePart;
    capsulePart.shape = hbn::CompoundPartShape::Capsule;
    capsulePart.center = {8.0F, 0.0F, 0.0F};
    capsulePart.size = {0.6F, 1.2F, 0.6F};
    const hbn::PersistentId body =
        createCompoundBody(world, false, {0.0F, 0.0F, 0.0F}, {boxPart, spherePart, capsulePart});
    world.commands().flush(world.registry());
    const entt::entity entity = world.lookup(body);
    hbn::Collider collider;
    collider.shape = hbn::ColliderShape::Box;
    collider.size = {1.0F, 1.0F, 1.0F};
    world.registry().emplace<hbn::Collider>(entity, collider);
    world.commands().flush(world.registry());

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);

    hbn::physics::PhysicsRaycastHit hit;
    REQUIRE(physics.raycast({4.0F, 3.0F, 0.0F}, {0.0F, -1.0F, 0.0F}, 10.0F, 0xffffffffU, {}, &hit));
    CHECK(hit.target == body);
    REQUIRE(physics.raycast({6.0F, 3.0F, 0.0F}, {0.0F, -1.0F, 0.0F}, 10.0F, 0xffffffffU, {}, &hit));
    CHECK(hit.target == body);
    REQUIRE(physics.raycast({8.0F, 3.0F, 0.0F}, {0.0F, -1.0F, 0.0F}, 10.0F, 0xffffffffU, {}, &hit));
    CHECK(hit.target == body);
    CHECK_FALSE(
        physics.raycast({0.0F, 3.0F, 0.0F}, {0.0F, -1.0F, 0.0F}, 10.0F, 0xffffffffU, {}, &hit));
    CHECK(physics.stats().bodies == 1);
    physics.shutdown();
}

TEST_CASE("physics raycast honors layer masks and ignored entities") {
    hbn::World world;
    const hbn::PersistentId ground =
        createTransformBody(world, false, {0.0F, -0.5F, 0.0F}, {20.0F, 1.0F, 20.0F}, 2);
    world.commands().flush(world.registry());

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);

    hbn::physics::PhysicsRaycastHit hit;
    REQUIRE(physics.raycast({0.0F, 5.0F, 0.0F}, {0.0F, -1.0F, 0.0F}, 20.0F, 1U << 2, {}, &hit));
    CHECK(hit.target == ground);
    CHECK(hit.distance == doctest::Approx(5.0F).epsilon(0.01));
    CHECK(hit.point.y == doctest::Approx(0.0F).epsilon(0.01));
    CHECK(hit.normal.x == doctest::Approx(0.0F).epsilon(0.01));
    CHECK(hit.normal.y == doctest::Approx(1.0F).epsilon(0.01));
    CHECK(hit.normal.z == doctest::Approx(0.0F).epsilon(0.01));
    CHECK_FALSE(physics.raycast({0.0F, 5.0F, 0.0F}, {0.0F, -1.0F, 0.0F}, 20.0F, 1U << 1, {}, &hit));
    CHECK_FALSE(
        physics.raycast({0.0F, 5.0F, 0.0F}, {0.0F, -1.0F, 0.0F}, 20.0F, 1U << 2, ground, &hit));
}

TEST_CASE("physics applies forces, impulses, and velocities to dynamic bodies") {
    hbn::World world;
    const hbn::PersistentId ground =
        createTransformBody(world, false, {0.0F, -10.0F, 0.0F}, {1.0F, 1.0F, 1.0F});
    const hbn::PersistentId box =
        createTransformBody(world, true, {0.0F, 2.0F, 0.0F}, {1.0F, 1.0F, 1.0F});
    world.commands().flush(world.registry());

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.gravity = {0.0F, 0.0F, 0.0F};
    config.workerThreads = 1;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);

    REQUIRE(physics.addImpulse(box, {2.0F, 0.0F, 0.0F}));
    CHECK(physics.linearVelocity(box).x == doctest::Approx(2.0F).epsilon(0.01));
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    const hbn::LocalTransform* boxTransform =
        world.registry().try_get<hbn::LocalTransform>(world.lookup(box));
    REQUIRE(boxTransform != nullptr);
    CHECK(boxTransform->position.x == doctest::Approx(2.0F / 60.0F).epsilon(0.1));

    REQUIRE(physics.setLinearVelocity(box, {0.0F, 0.0F, 0.0F}));
    REQUIRE(physics.addForce(box, {60.0F, 0.0F, 0.0F}));
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.linearVelocity(box).x == doctest::Approx(1.0F).epsilon(0.02));

    REQUIRE(physics.setAngularVelocity(box, {0.0F, 0.0F, 2.0F}));
    CHECK(physics.angularVelocity(box).z == doctest::Approx(2.0F).epsilon(0.01));
    REQUIRE(physics.addAngularImpulse(box, {0.0F, 0.0F, 1.0F}));
    CHECK(physics.angularVelocity(box).z > 2.0F);

    REQUIRE(physics.setAngularVelocity(box, {0.0F, 0.0F, 0.0F}));
    REQUIRE(physics.addTorque(box, {0.0F, 0.0F, 60.0F}));
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.angularVelocity(box).z > 0.0F);

    hbn::Vec3 linearVelocity;
    REQUIRE(physics.tryLinearVelocity(box, linearVelocity));
    CHECK(linearVelocity.x == doctest::Approx(1.0F).epsilon(0.02));
    hbn::Vec3 angularVelocity;
    CHECK(physics.tryAngularVelocity(box, angularVelocity));
    CHECK_FALSE(physics.tryLinearVelocity(ground, linearVelocity));
    CHECK_FALSE(physics.tryAngularVelocity(hbn::PersistentId{}, angularVelocity));

    CHECK_FALSE(physics.addForce(hbn::PersistentId{}, {1.0F, 0.0F, 0.0F}));
    CHECK_FALSE(physics.addImpulse(ground, {1.0F, 0.0F, 0.0F}));
    CHECK_FALSE(
        physics.setLinearVelocity(box, {0.0F, std::numeric_limits<float>::infinity(), 0.0F}));

    const hbn::PersistentId fixedA =
        createTransformBody(world, true, {0.0F, 5.0F, 0.0F}, {1.0F, 1.0F, 1.0F});
    const hbn::PersistentId fixedB =
        createTransformBody(world, true, {2.0F, 5.0F, 0.0F}, {1.0F, 1.0F, 1.0F});
    world.commands().flush(world.registry());
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    hbn::physics::JointConfig fixed;
    fixed.type = hbn::physics::JointType::Fixed;
    REQUIRE_MESSAGE(physics.createJoint(hbn::PersistentId(700), fixedA, fixedB, fixed, &error),
                    error);
    CHECK(physics.hasJoint(hbn::PersistentId(700)));
    REQUIRE(physics.addImpulse(fixedB, {0.0F, 0.0F, 2.0F}));
    for (int frame = 0; frame < 10; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }
    const hbn::LocalTransform* fixedATransform =
        world.registry().try_get<hbn::LocalTransform>(world.lookup(fixedA));
    const hbn::LocalTransform* fixedBTransform =
        world.registry().try_get<hbn::LocalTransform>(world.lookup(fixedB));
    REQUIRE(fixedATransform != nullptr);
    REQUIRE(fixedBTransform != nullptr);
    CHECK(fixedBTransform->position.x - fixedATransform->position.x ==
          doctest::Approx(2.0F).epsilon(0.02));
    CHECK(fixedBTransform->position.y - fixedATransform->position.y ==
          doctest::Approx(0.0F).epsilon(0.02));
    CHECK(physics.stats().joints == 1);
    REQUIRE(physics.destroyJoint(hbn::PersistentId(700)));
    CHECK_FALSE(physics.hasJoint(hbn::PersistentId(700)));

    const entt::entity fixedAEntity = world.lookup(fixedA);
    hbn::Joint ecsJoint;
    ecsJoint.connected = fixedB;
    ecsJoint.kind = hbn::JointKind::Fixed;
    world.registry().emplace<hbn::Joint>(fixedAEntity, ecsJoint);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.hasJoint(fixedA));
    CHECK(physics.stats().joints == 1);
    world.registry().remove<hbn::Joint>(fixedAEntity);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK_FALSE(physics.hasJoint(fixedA));
    CHECK(physics.stats().joints == 0);

    const hbn::PersistentId hingeAnchor =
        createTransformBody(world, false, {0.0F, 0.0F, 10.0F}, {0.5F, 0.5F, 0.5F});
    const hbn::PersistentId hingeBody =
        createTransformBody(world, true, {2.0F, 0.0F, 10.0F}, {0.5F, 0.5F, 0.5F});
    world.commands().flush(world.registry());
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    hbn::physics::JointConfig hinge;
    hinge.type = hbn::physics::JointType::Hinge;
    hinge.anchorA = {0.0F, 0.0F, 10.0F};
    hinge.anchorB = {0.0F, 0.0F, 10.0F};
    hinge.axis = {0.0F, 1.0F, 0.0F};
    REQUIRE_MESSAGE(
        physics.createJoint(hbn::PersistentId(701), hingeAnchor, hingeBody, hinge, &error), error);
    CHECK(physics.hasJoint(hbn::PersistentId(701)));
    CHECK(physics.stats().joints == 1);
    REQUIRE(physics.addImpulse(hingeBody, {0.0F, 0.0F, 2.0F}));
    for (int frame = 0; frame < 60; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }
    CHECK(physics.hasJoint(hbn::PersistentId(701)));
    CHECK(physics.stats().joints == 1);
    const hbn::LocalTransform* hingeTransform =
        world.registry().try_get<hbn::LocalTransform>(world.lookup(hingeBody));
    REQUIRE(hingeTransform != nullptr);
    const float hingeX = hingeTransform->position.x;
    const float hingeZ = hingeTransform->position.z - 10.0F;
    const float hingeRadius = std::sqrt(hingeX * hingeX + hingeZ * hingeZ);
    CHECK(hingeRadius == doctest::Approx(2.0F).epsilon(0.05));
    CHECK(hingeTransform->position.y == doctest::Approx(0.0F).epsilon(0.05));

    const hbn::PersistentId distanceA =
        createTransformBody(world, true, {0.0F, 0.0F, 20.0F}, {0.5F, 0.5F, 0.5F});
    const hbn::PersistentId distanceB =
        createTransformBody(world, true, {2.0F, 0.0F, 20.0F}, {0.5F, 0.5F, 0.5F});
    world.commands().flush(world.registry());
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    hbn::physics::JointConfig distance;
    distance.type = hbn::physics::JointType::Distance;
    distance.anchorA = {0.0F, 0.0F, 20.0F};
    distance.anchorB = {2.0F, 0.0F, 20.0F};
    distance.minDistance = 2.0F;
    distance.maxDistance = 2.0F;
    REQUIRE_MESSAGE(
        physics.createJoint(hbn::PersistentId(702), distanceA, distanceB, distance, &error), error);
    REQUIRE(physics.addImpulse(distanceB, {0.0F, 0.0F, 2.0F}));
    for (int frame = 0; frame < 30; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }
    const hbn::LocalTransform* distanceATransform =
        world.registry().try_get<hbn::LocalTransform>(world.lookup(distanceA));
    const hbn::LocalTransform* distanceBTransform =
        world.registry().try_get<hbn::LocalTransform>(world.lookup(distanceB));
    REQUIRE(distanceATransform != nullptr);
    REQUIRE(distanceBTransform != nullptr);
    const float dx = distanceBTransform->position.x - distanceATransform->position.x;
    const float dz = distanceBTransform->position.z - distanceATransform->position.z;
    CHECK(std::sqrt(dx * dx + dz * dz) == doctest::Approx(2.0F).epsilon(0.05));
    CHECK(physics.stats().joints == 2);
    world.registry().remove<hbn::Collider>(world.lookup(distanceB));
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.stats().joints == 1);
    physics.shutdown();
}

TEST_CASE("physics character controller falls, walks, and exposes state") {
    hbn::World world;
    const hbn::PersistentId ground =
        createTransformBody(world, false, {0.0F, -0.5F, 0.0F}, {20.0F, 1.0F, 20.0F});
    world.commands().flush(world.registry());

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);

    hbn::physics::CharacterConfig characterConfig;
    characterConfig.radius = 0.4F;
    characterConfig.height = 1.8F;
    const hbn::PersistentId character(900);
    REQUIRE_MESSAGE(physics.createCharacter(character, {0.0F, 2.0F, 0.0F}, hbn::Quat::identity(),
                                            characterConfig, &error),
                    error);
    CHECK(physics.stats().characters == 1);

    hbn::physics::CharacterState state;
    for (int frame = 0; frame < 180; ++frame) {
        REQUIRE_MESSAGE(
            physics.moveCharacter(character, {0.0F, 0.0F, 0.0F}, 1.0F / 60.0F, &state, &error),
            error);
    }
    CHECK(state.grounded);
    CHECK(state.position.y > -0.1F);
    CHECK(state.position.y < 0.2F);
    CHECK(state.groundNormal.y > 0.9F);
    CHECK(state.velocity.y == doctest::Approx(0.0F).epsilon(0.01));

    for (int frame = 0; frame < 120; ++frame) {
        REQUIRE_MESSAGE(
            physics.moveCharacter(character, {2.0F, 0.0F, 0.0F}, 1.0F / 60.0F, &state, &error),
            error);
    }
    CHECK(state.position.x > 1.0F);
    CHECK(state.grounded);
    CHECK(state.position.y > -0.1F);
    CHECK(state.position.y < 0.2F);

    const hbn::physics::CharacterState beforeTeleport = state;
    REQUIRE(physics.teleportCharacter(character, {0.0F, 2.0F, 0.0F}, hbn::Quat::identity()));
    REQUIRE(physics.characterState(character, state));
    CHECK(state.position.y == doctest::Approx(2.0F));
    CHECK(state.position.x == doctest::Approx(0.0F));
    CHECK(beforeTeleport.position.x > 1.0F);

    CHECK(physics.destroyCharacter(character));
    CHECK(physics.stats().characters == 0);
    CHECK_FALSE(physics.characterState(character, state));
    CHECK_FALSE(physics.moveCharacter(character, {}, 1.0F / 60.0F, &state));

    const hbn::PersistentId ecsCharacter =
        world.commands().create({}, [&world](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = {0.0F, 2.0F, 0.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::CharacterController controller;
            controller.velocity = {2.0F, 0.0F, 0.0F};
            world.registry().emplace<hbn::CharacterController>(entity, controller);
        });
    world.commands().flush(world.registry());
    for (int frame = 0; frame < 180; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }
    REQUIRE(physics.characterState(ecsCharacter, state));
    CHECK(physics.stats().characters == 1);
    CHECK(state.grounded);
    CHECK(state.position.x > 1.0F);
    CHECK(state.position.y > -0.1F);
    CHECK(state.position.y < 0.2F);
    const entt::entity ecsEntity = world.lookup(ecsCharacter);
    REQUIRE(world.registry().valid(ecsEntity));
    const hbn::LocalTransform* ecsTransform =
        world.registry().try_get<hbn::LocalTransform>(ecsEntity);
    REQUIRE(ecsTransform != nullptr);
    CHECK(ecsTransform->position.x > 1.0F);
    CHECK(ecsTransform->position.y > -0.1F);
    CHECK(ecsTransform->position.y < 0.2F);

    hbn::CharacterController* ecsController =
        world.registry().try_get<hbn::CharacterController>(ecsEntity);
    REQUIRE(ecsController != nullptr);
    const float beforeRootMotion = ecsTransform->position.x;
    ecsController->velocity = {};
    ecsController->rootMotionTranslation = {1.0F, 0.0F, 0.0F};
    ecsController->rootMotionRotation = hbn::Quat{0.0F, 0.70710678F, 0.0F, 0.70710678F};
    ecsController->hasRootMotion = true;
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(ecsTransform->position.x > beforeRootMotion + 0.5F);
    CHECK(ecsTransform->rotation.y > 0.5F);
    CHECK_FALSE(ecsController->hasRootMotion);
    REQUIRE(physics.characterState(ecsCharacter, state));
    CHECK(state.rotation.y > 0.5F);

    world.registry().remove<hbn::CharacterController>(ecsEntity);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.stats().characters == 0);
    physics.shutdown();
}
TEST_CASE("physics builds and tears down a ragdoll") {
    hbn::World world;
    const hbn::PersistentId root = world.commands().create({}, [&world](const entt::entity entity) {
        hbn::LocalTransform transform;
        transform.position = {0.0F, 3.0F, 0.0F};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
    });
    const hbn::PersistentId child =
        world.commands().create({}, [&world](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = {0.0F, 2.0F, 0.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    world.commands().flush(world.registry());

    hbn::physics::RagdollConfig config;
    config.useGravity = true;
    hbn::physics::RagdollBone rootBone;
    rootBone.entity = root;
    rootBone.radius = 0.1F;
    rootBone.halfHeight = 0.25F;
    rootBone.mass = 2.0F;
    hbn::physics::RagdollBone childBone;
    childBone.entity = child;
    childBone.parent = root;
    childBone.anchor = {0.0F, 2.0F, 0.0F};
    childBone.radius = 0.1F;
    childBone.halfHeight = 0.25F;
    childBone.mass = 2.0F;
    config.bones = {rootBone, childBone};

    std::string error;
    REQUIRE_MESSAGE(hbn::physics::createRagdoll(world, config, &error), error);
    world.endFrame(0.0F);
    const entt::entity rootEntity = world.lookup(root);
    REQUIRE(world.registry().try_get<hbn::RigidBody>(rootEntity) != nullptr);
    REQUIRE(world.registry().try_get<hbn::Collider>(rootEntity) != nullptr);
    REQUIRE(world.registry().try_get<hbn::Joint>(world.lookup(child)) != nullptr);

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig physicsConfig;
    physicsConfig.workerThreads = 1;
    REQUIRE_MESSAGE(physics.initialize(physicsConfig, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.stats().bodies == 2);
    CHECK(physics.stats().joints == 1);
    CHECK(physics.hasJoint(child));
    for (int frame = 0; frame < 30; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }
    CHECK(std::isfinite(world.registry().get<hbn::LocalTransform>(rootEntity).position.y));
    CHECK(std::isfinite(world.registry().get<hbn::LocalTransform>(world.lookup(child)).position.y));

    REQUIRE_MESSAGE(hbn::physics::destroyRagdoll(world, config, &error), error);
    world.endFrame(0.0F);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.stats().bodies == 0);
    CHECK(physics.stats().joints == 0);
    CHECK_FALSE(physics.hasJoint(child));
    physics.shutdown();
}

TEST_CASE("physics synchronizes an ECS ragdoll") {
    hbn::World world;
    const hbn::PersistentId root = world.commands().create({}, [&world](const entt::entity entity) {
        hbn::LocalTransform transform;
        transform.position = {0.0F, 3.0F, 0.0F};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
    });
    const hbn::PersistentId child =
        world.commands().create({}, [&world](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = {0.0F, 2.0F, 0.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    world.endFrame(0.0F);

    const entt::entity rootEntity = world.lookup(root);
    hbn::Ragdoll ragdoll;
    ragdoll.bones.resize(2);
    ragdoll.bones[0].entity = root;
    ragdoll.bones[0].radius = 0.1F;
    ragdoll.bones[0].halfHeight = 0.25F;
    ragdoll.bones[0].mass = 2.0F;
    ragdoll.bones[1].entity = child;
    ragdoll.bones[1].parent = root;
    ragdoll.bones[1].anchor = {0.0F, 2.0F, 0.0F};
    ragdoll.bones[1].radius = 0.1F;
    ragdoll.bones[1].halfHeight = 0.25F;
    ragdoll.bones[1].mass = 2.0F;
    world.registry().emplace<hbn::Ragdoll>(rootEntity, ragdoll);

    std::string error;
    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);
    const auto pump = [&]() {
        for (int frame = 0; frame < 4; ++frame) {
            REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
            world.endFrame(0.0F);
        }
    };
    pump();
    CHECK(physics.stats().ragdolls == 1);
    CHECK(physics.stats().bodies == 2);
    CHECK(physics.stats().joints == 1);
    CHECK(physics.hasJoint(child));

    hbn::Ragdoll* live = world.registry().try_get<hbn::Ragdoll>(rootEntity);
    REQUIRE(live != nullptr);
    live->bones[1].mass = 4.0F;
    pump();
    CHECK(physics.stats().ragdolls == 1);
    CHECK(physics.stats().bodies == 2);
    CHECK(physics.stats().joints == 1);
    CHECK(world.registry().get<hbn::RigidBody>(world.lookup(child)).mass == doctest::Approx(4.0F));

    live->active = false;
    pump();
    CHECK(physics.stats().ragdolls == 0);
    CHECK(physics.stats().bodies == 0);
    CHECK(physics.stats().joints == 0);
    CHECK(world.registry().try_get<hbn::RigidBody>(world.lookup(root)) == nullptr);
    CHECK(world.registry().try_get<hbn::Collider>(world.lookup(child)) == nullptr);
    CHECK(world.registry().try_get<hbn::Joint>(world.lookup(child)) == nullptr);

    live->active = true;
    pump();
    CHECK(physics.stats().ragdolls == 1);
    CHECK(physics.stats().bodies == 2);
    CHECK(physics.stats().joints == 1);

    world.registry().remove<hbn::Ragdoll>(rootEntity);
    pump();
    CHECK(physics.stats().ragdolls == 0);
    CHECK(physics.stats().bodies == 0);
    CHECK(physics.stats().joints == 0);
    physics.shutdown();
}

TEST_CASE("physics creates drives and destroys a wheeled vehicle") {
    hbn::World world;
    createTransformBody(world, false, {0.0F, -0.5F, 0.0F}, {40.0F, 1.0F, 40.0F});
    const hbn::PersistentId chassis =
        world.commands().create({}, [&world](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = {0.0F, 0.7F, 0.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::Collider collider;
            collider.size = {1.6F, 0.5F, 2.4F};
            world.registry().emplace<hbn::Collider>(entity, collider);
            hbn::RigidBody body;
            body.motionType = hbn::MotionType::Dynamic;
            body.mass = 1200.0F;
            world.registry().emplace<hbn::RigidBody>(entity, body);
        });
    world.commands().flush(world.registry());

    std::string error;
    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);

    hbn::physics::VehicleConfig vehicle;
    vehicle.maxEngineTorque = 400.0F;
    for (int index = 0; index < 4; ++index) {
        hbn::physics::VehicleWheelConfig wheel;
        wheel.position = {index % 2 == 0 ? -0.75F : 0.75F, -0.15F, index < 2 ? -1.0F : 1.0F};
        wheel.radius = 0.3F;
        wheel.width = 0.2F;
        wheel.suspensionMinLength = 0.15F;
        wheel.suspensionMaxLength = 0.45F;
        wheel.steerable = index < 2;
        vehicle.wheels.push_back(wheel);
    }
    const hbn::PersistentId vehicleId(500);
    REQUIRE_MESSAGE(physics.createVehicle(vehicleId, chassis, vehicle, &error), error);
    CHECK(physics.hasVehicle(vehicleId));
    CHECK(physics.stats().vehicles == 1);
    REQUIRE(physics.setVehicleInput(vehicleId, 0.5F, 0.2F, 0.0F));
    for (int frame = 0; frame < 60; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }
    CHECK(physics.stats().vehicles == 1);
    REQUIRE(physics.destroyVehicle(vehicleId));
    CHECK_FALSE(physics.hasVehicle(vehicleId));
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.stats().vehicles == 0);

    const hbn::PersistentId ecsVehicle = world.commands().create({}, [&world,
                                                                      chassis](const entt::entity
                                                                                   entity) {
        hbn::WheeledVehicle component;
        component.chassis = chassis;
        component.maxEngineTorque = 350.0F;
        for (int index = 0; index < 4; ++index) {
            hbn::WheeledVehicleWheel wheel;
            wheel.position = {index % 2 == 0 ? -0.75F : 0.75F, -0.15F, index < 2 ? -1.0F : 1.0F};
            wheel.radius = 0.3F;
            wheel.width = 0.2F;
            wheel.suspensionMinLength = 0.15F;
            wheel.suspensionMaxLength = 0.45F;
            wheel.steerable = index < 2;
            component.wheels.push_back(wheel);
        }
        world.registry().emplace<hbn::WheeledVehicle>(entity, component);
    });
    world.commands().flush(world.registry());
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.hasVehicle(ecsVehicle));
    CHECK(physics.stats().vehicles == 1);
    REQUIRE(physics.setVehicleInput(ecsVehicle, 0.4F, 0.1F, 0.0F));
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.stats().vehicles == 1);
    world.registry().remove<hbn::WheeledVehicle>(world.lookup(ecsVehicle));
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK_FALSE(physics.hasVehicle(ecsVehicle));
    CHECK(physics.stats().vehicles == 0);
    physics.shutdown();
}

TEST_CASE("physics vehicle steering angle changes yaw") {
    hbn::World world;
    createTransformBody(world, false, {0.0F, -0.5F, 0.0F}, {50.0F, 1.0F, 50.0F});
    const auto createChassis = [&world](const float x) {
        return world.commands().create({}, [&world, x](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = {x, 0.7F, 0.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::Collider collider;
            collider.size = {1.6F, 0.5F, 2.4F};
            world.registry().emplace<hbn::Collider>(entity, collider);
            hbn::RigidBody body;
            body.motionType = hbn::MotionType::Dynamic;
            body.mass = 1200.0F;
            world.registry().emplace<hbn::RigidBody>(entity, body);
        });
    };
    const hbn::PersistentId straightChassis = createChassis(-4.0F);
    const hbn::PersistentId turningChassis = createChassis(4.0F);
    world.commands().flush(world.registry());

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);

    const auto makeVehicle = [](const float steerAngle) {
        hbn::physics::VehicleConfig vehicle;
        vehicle.maxEngineTorque = 500.0F;
        vehicle.antiRollBarStiffness = 1800.0F;
        for (int index = 0; index < 4; ++index) {
            hbn::physics::VehicleWheelConfig wheel;
            wheel.position = {index % 2 == 0 ? -0.75F : 0.75F, -0.15F, index < 2 ? 1.2F : -1.2F};
            wheel.radius = 0.3F;
            wheel.width = 0.2F;
            wheel.suspensionMinLength = 0.15F;
            wheel.suspensionMaxLength = 0.45F;
            wheel.steerable = index < 2;
            wheel.maxSteerAngle = steerAngle;
            wheel.tireFriction = 1.5F;
            vehicle.wheels.push_back(wheel);
        }
        return vehicle;
    };
    const hbn::PersistentId straightVehicle(600);
    const hbn::PersistentId turningVehicle(601);
    REQUIRE_MESSAGE(
        physics.createVehicle(straightVehicle, straightChassis, makeVehicle(0.0F), &error), error);
    REQUIRE_MESSAGE(
        physics.createVehicle(turningVehicle, turningChassis, makeVehicle(30.0F), &error), error);
    REQUIRE(physics.setVehicleInput(straightVehicle, 0.7F, 0.0F, 0.0F));
    REQUIRE(physics.setVehicleInput(turningVehicle, 0.7F, 1.0F, 0.0F));
    for (int frame = 0; frame < 90; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }
    const auto* straightTransform =
        world.registry().try_get<hbn::LocalTransform>(world.lookup(straightChassis));
    const auto* turningTransform =
        world.registry().try_get<hbn::LocalTransform>(world.lookup(turningChassis));
    REQUIRE(straightTransform != nullptr);
    REQUIRE(turningTransform != nullptr);
    CHECK(std::abs(turningTransform->rotation.y) > std::abs(straightTransform->rotation.y) + 0.1F);
    physics.shutdown();
}

TEST_CASE("physics vehicle brake torque changes stopping speed") {
    hbn::World world;
    createTransformBody(world, false, {0.0F, -0.5F, 0.0F}, {50.0F, 1.0F, 50.0F});
    const auto createChassis = [&world](const float x) {
        return world.commands().create({}, [&world, x](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = {x, 0.7F, 0.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::Collider collider;
            collider.size = {1.6F, 0.5F, 2.4F};
            world.registry().emplace<hbn::Collider>(entity, collider);
            hbn::RigidBody body;
            body.motionType = hbn::MotionType::Dynamic;
            body.mass = 1200.0F;
            world.registry().emplace<hbn::RigidBody>(entity, body);
        });
    };
    const hbn::PersistentId coastingChassis = createChassis(-4.0F);
    const hbn::PersistentId brakingChassis = createChassis(4.0F);
    world.commands().flush(world.registry());

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);

    const auto makeVehicle = [](const float brakeTorque) {
        hbn::physics::VehicleConfig vehicle;
        vehicle.maxEngineTorque = 500.0F;
        vehicle.antiRollBarStiffness = 1800.0F;
        for (int index = 0; index < 4; ++index) {
            hbn::physics::VehicleWheelConfig wheel;
            wheel.position = {index % 2 == 0 ? -0.75F : 0.75F, -0.15F, index < 2 ? 1.2F : -1.2F};
            wheel.radius = 0.3F;
            wheel.width = 0.2F;
            wheel.suspensionMinLength = 0.15F;
            wheel.suspensionMaxLength = 0.45F;
            wheel.steerable = index < 2;
            wheel.brakeTorque = brakeTorque;
            wheel.tireFriction = 1.5F;
            vehicle.wheels.push_back(wheel);
        }
        return vehicle;
    };
    const hbn::PersistentId coastingVehicle(610);
    const hbn::PersistentId brakingVehicle(611);
    REQUIRE_MESSAGE(
        physics.createVehicle(coastingVehicle, coastingChassis, makeVehicle(0.0F), &error), error);
    REQUIRE_MESSAGE(
        physics.createVehicle(brakingVehicle, brakingChassis, makeVehicle(12000.0F), &error),
        error);
    REQUIRE(physics.setVehicleInput(coastingVehicle, 1.0F, 0.0F, 0.0F));
    REQUIRE(physics.setVehicleInput(brakingVehicle, 1.0F, 0.0F, 0.0F));
    for (int frame = 0; frame < 90; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }
    REQUIRE(physics.setVehicleInput(coastingVehicle, 0.0F, 0.0F, 1.0F));
    REQUIRE(physics.setVehicleInput(brakingVehicle, 0.0F, 0.0F, 1.0F));
    for (int frame = 0; frame < 45; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }
    const hbn::Vec3 coastingVelocity = physics.linearVelocity(coastingChassis);
    const hbn::Vec3 brakingVelocity = physics.linearVelocity(brakingChassis);
    const float coastingSpeed = std::sqrt(coastingVelocity.x * coastingVelocity.x +
                                          coastingVelocity.y * coastingVelocity.y +
                                          coastingVelocity.z * coastingVelocity.z);
    const float brakingSpeed =
        std::sqrt(brakingVelocity.x * brakingVelocity.x + brakingVelocity.y * brakingVelocity.y +
                  brakingVelocity.z * brakingVelocity.z);
    CHECK(coastingSpeed > 1.0F);
    CHECK(brakingSpeed < coastingSpeed * 0.8F);
    physics.shutdown();
}

TEST_CASE("physics mesh collider uses baked triangle mesh") {
    hbn::World world;
    const hbn::PersistentId floor =
        world.commands().create({}, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            hbn::Collider collider;
            collider.shape = hbn::ColliderShape::Mesh;
            world.registry().emplace<hbn::Collider>(entity, collider);
            hbn::MeshCollision mesh;
            mesh.revision = 1;
            mesh.vertices = {
                {-2.0F, 0.0F, -2.0F}, {-2.0F, 0.0F, 2.0F}, {2.0F, 0.0F, 2.0F}, {2.0F, 0.0F, -2.0F}};
            mesh.indices = {0, 1, 2, 0, 2, 3};
            world.registry().emplace<hbn::MeshCollision>(entity, mesh);
        });
    const hbn::PersistentId box =
        createTransformBody(world, true, {0.0F, 3.0F, 0.0F}, {1.0F, 1.0F, 1.0F});
    world.commands().flush(world.registry());

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);
    for (int frame = 0; frame < 180; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }

    const hbn::LocalTransform* boxTransform =
        world.registry().try_get<hbn::LocalTransform>(world.lookup(box));
    REQUIRE(boxTransform != nullptr);
    CHECK(boxTransform->position.y > 0.4F);
    CHECK(boxTransform->position.y < 0.7F);
    const hbn::LocalTransform* floorTransform =
        world.registry().try_get<hbn::LocalTransform>(world.lookup(floor));
    REQUIRE(floorTransform != nullptr);
    CHECK(floorTransform->position.y == doctest::Approx(0.0F));
    physics.shutdown();
}

TEST_CASE("physics sprite physics shape bakes an aligned planar mesh collider") {
    hbn::asset::SpriteView view;
    view.valid = true;
    view.rect = {0.0F, 0.0F, 16.0F, 16.0F};
    view.pivot = {0.5F, 0.5F};
    view.pixelsPerUnit = 8.0F;
    view.physicsShape = {{0.0F, 0.0F}, {1.0F, 0.0F}, {1.0F, 1.0F}, {0.0F, 1.0F}};
    hbn::SpriteRenderer renderer;
    renderer.size = {2.0F, 2.0F};

    hbn::MeshCollision collision;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::buildSpriteCollisionMesh(view, renderer, 7, collision, &error),
                    error);
    REQUIRE(collision.vertices.size() == 4);
    REQUIRE(collision.indices.size() == 6);
    CHECK(collision.settings.doubleSided);
    float minX = std::numeric_limits<float>::max();
    float maxX = -std::numeric_limits<float>::max();
    float minY = std::numeric_limits<float>::max();
    float maxY = -std::numeric_limits<float>::max();
    for (const hbn::Vec3& vertex : collision.vertices) {
        minX = std::min(minX, vertex.x);
        maxX = std::max(maxX, vertex.x);
        minY = std::min(minY, vertex.y);
        maxY = std::max(maxY, vertex.y);
    }
    CHECK(minX == doctest::Approx(-1.0F));
    CHECK(maxX == doctest::Approx(1.0F));
    CHECK(minY == doctest::Approx(-1.0F));
    CHECK(maxY == doctest::Approx(1.0F));

    hbn::asset::SpriteView concave = view;
    concave.physicsShape = {{0.1F, 0.1F}, {0.9F, 0.1F}, {0.9F, 0.4F},
                            {0.4F, 0.4F}, {0.4F, 0.9F}, {0.1F, 0.9F}};
    REQUIRE(hbn::scene::buildSpriteCollisionMesh(concave, renderer, 7, collision, &error));
    CHECK(collision.vertices.size() == 6);
    CHECK(collision.indices.size() == 12);
    hbn::asset::SpriteView invalid = view;
    invalid.physicsShape = {{0.0F, 0.0F}, {1.0F, 1.0F}};
    CHECK_FALSE(hbn::scene::buildSpriteCollisionMesh(invalid, renderer, 7, collision, &error));
    CHECK(error.find("three") != std::string::npos);
    REQUIRE_MESSAGE(hbn::scene::buildSpriteCollisionMesh(view, renderer, 7, collision, &error),
                    error);

    hbn::World world;
    const hbn::PersistentId sprite =
        world.commands().create({}, [&world, collision](const entt::entity entity) {
            world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            hbn::Collider collider;
            collider.shape = hbn::ColliderShape::Mesh;
            world.registry().emplace<hbn::Collider>(entity, collider);
            world.registry().emplace<hbn::MeshCollision>(entity, collision);
        });
    world.commands().flush(world.registry());

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);

    hbn::physics::PhysicsRaycastHit hit;
    REQUIRE(physics.raycast({0.0F, 0.0F, 2.0F}, {0.0F, 0.0F, -1.0F}, 10.0F, 0xffffffffU, {}, &hit));
    CHECK(hit.target == sprite);
    CHECK(hit.point.z == doctest::Approx(0.0F).epsilon(0.01));
    REQUIRE(physics.raycast({0.0F, 0.0F, -2.0F}, {0.0F, 0.0F, 1.0F}, 10.0F, 0xffffffffU, {}, &hit));
    CHECK(hit.target == sprite);
    CHECK_FALSE(
        physics.raycast({1.5F, 0.0F, 2.0F}, {0.0F, 0.0F, -1.0F}, 10.0F, 0xffffffffU, {}, &hit));
    physics.shutdown();
}

TEST_CASE("physics mesh rays hit back faces") {
    hbn::World world;
    const hbn::PersistentId wall = world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        hbn::Collider collider;
        collider.shape = hbn::ColliderShape::Mesh;
        world.registry().emplace<hbn::Collider>(entity, collider);
        hbn::MeshCollision mesh;
        mesh.vertices = {
            {-2.0F, -2.0F, 0.0F}, {2.0F, -2.0F, 0.0F}, {2.0F, 2.0F, 0.0F}, {-2.0F, 2.0F, 0.0F}};
        mesh.indices = {0, 1, 2, 0, 2, 3};
        world.registry().emplace<hbn::MeshCollision>(entity, mesh);
    });
    world.commands().flush(world.registry());

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);

    hbn::physics::PhysicsRaycastHit backHit;
    REQUIRE(
        physics.raycast({0.0F, 0.0F, -3.0F}, {0.0F, 0.0F, 1.0F}, 10.0F, 0xffffffffU, {}, &backHit));
    CHECK(backHit.target == wall);
    hbn::physics::PhysicsRaycastHit frontHit;
    REQUIRE(physics.raycast({0.0F, 0.0F, 3.0F}, {0.0F, 0.0F, -1.0F}, 10.0F, 0xffffffffU, {},
                            &frontHit));
    CHECK(frontHit.target == wall);
    physics.shutdown();
}

TEST_CASE("physics double-sided mesh blocks boxes from both sides") {
    hbn::World world;
    const hbn::PersistentId wall = world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        hbn::Collider collider;
        collider.shape = hbn::ColliderShape::Mesh;
        world.registry().emplace<hbn::Collider>(entity, collider);
        hbn::MeshCollision mesh;
        mesh.settings.doubleSided = true;
        mesh.vertices = {
            {-2.0F, -2.0F, 0.0F}, {2.0F, -2.0F, 0.0F}, {2.0F, 2.0F, 0.0F}, {-2.0F, 2.0F, 0.0F}};
        mesh.indices = {0, 1, 2, 0, 2, 3};
        world.registry().emplace<hbn::MeshCollision>(entity, mesh);
    });
    const hbn::PersistentId left =
        createTransformBody(world, true, {0.0F, 0.0F, -1.0F}, {0.5F, 0.5F, 0.5F});
    const hbn::PersistentId right =
        createTransformBody(world, true, {0.0F, 0.0F, 1.0F}, {0.5F, 0.5F, 0.5F});
    world.commands().flush(world.registry());

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.gravity = {};
    config.workerThreads = 1;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    REQUIRE(physics.setLinearVelocity(left, {0.0F, 0.0F, 0.5F}));
    REQUIRE(physics.setLinearVelocity(right, {0.0F, 0.0F, -0.5F}));
    for (int frame = 0; frame < 180; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }

    const auto* leftTransform = world.registry().try_get<hbn::LocalTransform>(world.lookup(left));
    const auto* rightTransform = world.registry().try_get<hbn::LocalTransform>(world.lookup(right));
    REQUIRE(leftTransform != nullptr);
    REQUIRE(rightTransform != nullptr);
    CHECK(leftTransform->position.z < -0.2F);
    CHECK(rightTransform->position.z > 0.2F);
    CHECK(world.registry().try_get<hbn::Collider>(world.lookup(wall)) != nullptr);
    physics.shutdown();
}

TEST_CASE("physics reports sensor contacts") {
    hbn::World world;
    const hbn::PersistentId sensor =
        world.commands().create({}, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            hbn::Collider collider;
            collider.size = {2.0F, 2.0F, 2.0F};
            collider.trigger = true;
            world.registry().emplace<hbn::Collider>(entity, collider);
        });
    const hbn::PersistentId box =
        createTransformBody(world, true, {0.0F, 0.0F, 0.0F}, {0.5F, 0.5F, 0.5F});
    world.commands().flush(world.registry());

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);

    bool foundSensorContact = false;
    for (const hbn::physics::PhysicsContact& contact : physics.contacts()) {
        if (contact.sensor && ((contact.first == sensor && contact.second == box) ||
                               (contact.first == box && contact.second == sensor))) {
            foundSensorContact = true;
            break;
        }
    }
    CHECK(foundSensorContact);
    physics.shutdown();
}

TEST_CASE("physics creates simulates and destroys a soft body") {
    hbn::physics::SoftBodyConfig softBody;
    const int resolution = 3;
    softBody.vertices.reserve(static_cast<std::size_t>(resolution * resolution));
    for (int z = 0; z < resolution; ++z) {
        for (int x = 0; x < resolution; ++x) {
            softBody.vertices.push_back(
                {static_cast<float>(x) * 0.5F, 2.0F, static_cast<float>(z) * 0.5F});
        }
    }
    for (int z = 0; z + 1 < resolution; ++z) {
        for (int x = 0; x + 1 < resolution; ++x) {
            const std::uint32_t a = static_cast<std::uint32_t>(z * resolution + x);
            const std::uint32_t b = a + 1U;
            const std::uint32_t c = a + static_cast<std::uint32_t>(resolution);
            const std::uint32_t d = c + 1U;
            softBody.indices.insert(softBody.indices.end(), {a, b, c, b, d, c});
        }
    }
    softBody.pinnedVertices = {0};
    softBody.iterations = 5;

    hbn::World world;
    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);

    const hbn::PersistentId target(12000);
    REQUIRE_MESSAGE(physics.createSoftBody(target, softBody, &error), error);
    CHECK(physics.hasSoftBody(target));
    CHECK(physics.stats().softBodies == 1);
    CHECK(physics.stats().softBodyVertices == 9);
    CHECK(physics.stats().softBodyFaces == 8);
    CHECK_FALSE(physics.createSoftBody(target, softBody, &error));
    CHECK(error.find("already exists") != std::string::npos);

    std::vector<hbn::Vec3> initial;
    REQUIRE(physics.softBodyVertices(target, initial));
    REQUIRE(initial.size() == softBody.vertices.size());
    const hbn::Vec3 initialCenter = initial[4];
    for (int frame = 0; frame < 90; ++frame) {
        REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    }

    std::vector<hbn::Vec3> positions;
    REQUIRE(physics.softBodyVertices(target, positions));
    REQUIRE(positions.size() == softBody.vertices.size());
    CHECK(positions[4].y < initialCenter.y - 0.05F);
    for (const std::uint32_t index : softBody.pinnedVertices) {
        CHECK(positions[index].y > 1.8F);
    }

    std::vector<hbn::Vec3> normals;
    REQUIRE(physics.softBodyNormals(target, normals));
    REQUIRE(normals.size() == softBody.vertices.size());
    for (const hbn::Vec3& normal : normals) {
        const float length = std::sqrt(normal.x * normal.x + normal.y * normal.y +
                                       normal.z * normal.z);
        CHECK(length > 0.9F);
    }

    CHECK(physics.destroySoftBody(target));
    CHECK_FALSE(physics.hasSoftBody(target));
    CHECK(physics.stats().softBodies == 0);
    CHECK_FALSE(physics.softBodyVertices(target, positions));
    CHECK_FALSE(physics.destroySoftBody(target));
    physics.shutdown();
}

TEST_CASE("soft bodies share cached settings by key") {
    hbn::physics::SoftBodyConfig softBody;
    softBody.vertices = {{0.0F, 0.0F, 0.0F}, {0.5F, 0.0F, 0.0F}, {0.0F, 0.0F, 0.5F},
                         {0.5F, 0.0F, 0.5F}};
    softBody.indices = {0, 1, 2, 1, 3, 2};
    softBody.settingsKey = hbn::physics::SoftBodySettingsKey{0x1234U, 0x5678U};

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);

    const hbn::PersistentId first(12500);
    const hbn::PersistentId second(12501);
    REQUIRE_MESSAGE(physics.createSoftBody(first, softBody, &error), error);
    REQUIRE_MESSAGE(physics.createSoftBody(second, softBody, &error), error);

    hbn::physics::PhysicsStats stats = physics.stats();
    CHECK(stats.softBodies == 2);
    CHECK(stats.softBodySharedSettings == 1);
    CHECK(stats.softBodySettingsHits == 1);

    CHECK(physics.destroySoftBody(first));
    CHECK(physics.destroySoftBody(second));
    CHECK(physics.stats().softBodies == 0);
    CHECK(physics.stats().softBodySharedSettings == 1);

    REQUIRE_MESSAGE(physics.createSoftBody(first, softBody, &error), error);
    stats = physics.stats();
    CHECK(stats.softBodySharedSettings == 1);
    CHECK(stats.softBodySettingsHits == 2);
    CHECK(physics.destroySoftBody(first));

    hbn::physics::SoftBodyConfig other = softBody;
    other.settingsKey = hbn::physics::SoftBodySettingsKey{0x1234U, 0x9abcU};
    REQUIRE_MESSAGE(physics.createSoftBody(first, other, &error), error);
    stats = physics.stats();
    CHECK(stats.softBodySharedSettings == 2);
    CHECK(stats.softBodySettingsHits == 2);
    physics.shutdown();
}

TEST_CASE("physics applies soft body skin joint matrices") {
    hbn::physics::SoftBodyConfig softBody;
    softBody.vertices = {{0.0F, 0.0F, 0.0F}, {0.5F, 0.0F, 0.0F}, {0.0F, 0.0F, 0.5F},
                         {0.5F, 0.0F, 0.5F}};
    softBody.indices = {0, 1, 2, 1, 3, 2};
    hbn::physics::SoftBodySkinBinding skin;
    skin.vertex = 0;
    skin.count = 1;
    skin.maxDistance = 0.0F;
    skin.weights[0].bone = "Hips";
    skin.weights[0].weight = 1.0F;
    skin.weights[0].joint = 0;
    softBody.skinned.push_back(skin);

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);
    const hbn::PersistentId target(12600);
    REQUIRE_MESSAGE(physics.createSoftBody(target, softBody, &error), error);

    hbn::Mat4 joint = hbn::Mat4::identity();
    joint.values[12] = 1.0F;
    const hbn::Mat4 joints[] = {joint};
    REQUIRE(physics.updateSoftBodySkin(target, joints, true));

    std::vector<hbn::Vec3> positions;
    REQUIRE(physics.softBodyVertices(target, positions));
    CHECK(positions[0].x > 0.5F);
    physics.shutdown();
}

TEST_CASE("physics rejects invalid soft body configurations") {
    hbn::World world;
    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);

    hbn::physics::SoftBodyConfig empty;
    CHECK_FALSE(physics.createSoftBody(hbn::PersistentId(13000), empty, &error));
    CHECK(error.find("vertices") != std::string::npos);

    hbn::physics::SoftBodyConfig outOfRange;
    outOfRange.vertices = {{0.0F, 0.0F, 0.0F}, {1.0F, 0.0F, 0.0F}, {0.0F, 1.0F, 0.0F}};
    outOfRange.indices = {0, 1, 3};
    CHECK_FALSE(physics.createSoftBody(hbn::PersistentId(13001), outOfRange, &error));
    CHECK(error.find("range") != std::string::npos);

    hbn::physics::SoftBodyConfig degenerate;
    degenerate.vertices = {{0.0F, 0.0F, 0.0F}, {1.0F, 0.0F, 0.0F}, {2.0F, 0.0F, 0.0F}};
    degenerate.indices = {0, 1, 2};
    CHECK_FALSE(physics.createSoftBody(hbn::PersistentId(13002), degenerate, &error));
    CHECK(error.find("degenerate") != std::string::npos);

    hbn::physics::SoftBodyConfig nonManifold;
    nonManifold.vertices = {{0.0F, 0.0F, 0.0F}, {1.0F, 0.0F, 0.0F}, {0.0F, 1.0F, 0.0F},
                            {0.0F, -1.0F, 0.0F}, {0.0F, 0.0F, 1.0F}};
    nonManifold.indices = {0, 1, 2, 0, 1, 3, 0, 1, 4};
    CHECK_FALSE(physics.createSoftBody(hbn::PersistentId(13003), nonManifold, &error));
    CHECK(error.find("non-manifold") != std::string::npos);

    hbn::physics::SoftBodyConfig badPinned;
    badPinned.vertices = {{0.0F, 0.0F, 0.0F}, {1.0F, 0.0F, 0.0F}, {0.0F, 1.0F, 0.0F}};
    badPinned.indices = {0, 1, 2};
    badPinned.pinnedVertices = {3};
    CHECK_FALSE(physics.createSoftBody(hbn::PersistentId(13004), badPinned, &error));
    CHECK(error.find("pinned") != std::string::npos);

    hbn::physics::SoftBodyConfig badSkin = badPinned;
    badSkin.pinnedVertices.clear();
    badSkin.skinned.push_back(hbn::physics::SoftBodySkinBinding{0, {}, 5});
    CHECK_FALSE(physics.createSoftBody(hbn::PersistentId(13005), badSkin, &error));
    CHECK(error.find("skin binding") != std::string::npos);
    physics.shutdown();
}

TEST_CASE("physics consumes a queued rigid body impulse on the first step") {
    hbn::World world;
    const hbn::PersistentId bodyId =
        createTransformBody(world, true, {0.0F, 0.0F, 0.0F}, {1.0F, 1.0F, 1.0F});
    world.flushStructural();
    const entt::entity entity = world.lookup(bodyId);
    REQUIRE(world.registry().valid(entity));

    hbn::RigidBodyImpulse impulse;
    impulse.value = {0.0F, 10.0F, 0.0F};
    world.registry().emplace<hbn::RigidBodyImpulse>(entity, impulse);

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.gravity = {0.0F, 0.0F, 0.0F};
    config.workerThreads = 1;
    std::string error;
    REQUIRE_MESSAGE(physics.initialize(config, &error), error);
    REQUIRE_MESSAGE(physics.step(world, 1.0F / 60.0F, &error), error);
    CHECK(physics.linearVelocity(bodyId).y == doctest::Approx(10.0F).epsilon(0.01));

    const auto* applied = world.registry().try_get<hbn::RigidBodyImpulse>(entity);
    REQUIRE(applied != nullptr);
    CHECK(applied->applied);
    world.flushStructural();
    CHECK(world.registry().try_get<hbn::RigidBodyImpulse>(entity) == nullptr);
}
