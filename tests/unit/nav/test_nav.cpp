#include <hbn/nav/nav.hpp>

#include <hbn/scene/components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <span>
#include <string>
#include <vector>

namespace {

std::vector<float> floorVertices() {
    return {
        -10.0f, 0.0f, -10.0f, 10.0f, 0.0f, -10.0f, 10.0f, 0.0f, 10.0f, -10.0f, 0.0f, 10.0f,
    };
}

std::vector<std::int32_t> floorIndices() { return {0, 2, 1, 0, 3, 2}; }

hbn::nav::NavMeshBuildResult buildFloor() {
    const std::vector<float> vertices = floorVertices();
    const std::vector<std::int32_t> indices = floorIndices();
    hbn::nav::NavMeshBuildResult result;
    std::string error;
    REQUIRE_MESSAGE(hbn::nav::buildNavMesh(vertices, indices, {}, result, &error), error);
    return result;
}

} // namespace

TEST_CASE("navmesh builder and query round-trip") {
    const hbn::nav::NavMeshBuildResult built = buildFloor();
    CHECK(built.polygonCount > 0);
    CHECK_FALSE(built.bytes.empty());
    CHECK(built.sourceHash != 0);

    hbn::nav::NavMeshService service;
    std::string error;
    REQUIRE_MESSAGE(service.load(built.bytes, &error), error);
    CHECK(service.ready());
    CHECK(service.stats().tiles == 1);
    CHECK(service.stats().polygons == built.polygonCount);

    hbn::Vec3 sampled{};
    CHECK(service.samplePosition({0.0f, 0.1f, 0.0f}, 2.0f, sampled));
    CHECK(std::abs(sampled.y) < 0.5f);

    hbn::nav::NavPath path;
    REQUIRE_MESSAGE(service.findPath({-5.0f, 0.1f, -5.0f}, {5.0f, 0.1f, 5.0f}, {}, path, &error),
                    error);
    CHECK(path.complete);
    CHECK(path.points.size() >= 2);
}

TEST_CASE("navmesh builder is deterministic") {
    const hbn::nav::NavMeshBuildResult first = buildFloor();
    const hbn::nav::NavMeshBuildResult second = buildFloor();
    CHECK(first.bytes == second.bytes);
    CHECK(first.sourceHash == second.sourceHash);
    CHECK(first.polygonCount == second.polygonCount);
}

TEST_CASE("navmesh rejects invalid input") {
    hbn::nav::NavMeshBuildResult result;
    std::string error;
    CHECK_FALSE(hbn::nav::buildNavMesh(std::span<const float>{}, std::span<const std::int32_t>{},
                                       {}, result, &error));
    CHECK_FALSE(error.empty());

    hbn::nav::NavMeshService service;
    const std::vector<std::byte> corrupt = {std::byte{1}, std::byte{2}, std::byte{3}};
    CHECK_FALSE(service.load(corrupt, &error));
    CHECK_FALSE(service.ready());
}

TEST_CASE("nav agent follows a path and writes character velocity") {
    const hbn::nav::NavMeshBuildResult built = buildFloor();
    hbn::nav::NavMeshService service;
    std::string error;
    REQUIRE_MESSAGE(service.load(built.bytes, &error), error);

    hbn::World world;
    const hbn::PersistentId agentId = world.commands().create();
    world.endFrame();
    const entt::entity agentEntity = world.lookup(agentId);
    REQUIRE(world.registry().valid(agentEntity));

    world.registry().emplace<hbn::LocalTransform>(agentEntity, hbn::LocalTransform{});
    hbn::NavAgent agent;
    agent.speed = 2.0f;
    agent.stoppingDistance = 0.1f;
    world.registry().emplace<hbn::NavAgent>(agentEntity, agent);
    world.registry().emplace<hbn::CharacterController>(agentEntity, hbn::CharacterController{});

    hbn::nav::NavAgentSystem system(service);
    system.setDestination(agentId, {5.0f, 0.1f, 5.0f});
    system.update(world, 1.0f / 60.0f);

    hbn::nav::NavAgentRuntimeState state;
    REQUIRE(system.state(agentId, state));
    CHECK(state.status == hbn::nav::NavAgentStatus::Moving);
    const float speed = std::sqrt(state.desiredVelocity.x * state.desiredVelocity.x +
                                  state.desiredVelocity.z * state.desiredVelocity.z);
    CHECK(speed > 0.1f);

    const hbn::CharacterController& controller =
        world.registry().get<hbn::CharacterController>(agentEntity);
    CHECK(controller.velocity.x == state.desiredVelocity.x);
    CHECK(controller.velocity.z == state.desiredVelocity.z);

    system.setDestination(agentId, {100.0f, 0.0f, 100.0f});
    system.update(world, 1.0f / 60.0f);
    REQUIRE(system.state(agentId, state));
    CHECK(state.status == hbn::nav::NavAgentStatus::PathFailed);
}

TEST_CASE("navmesh unload marks agents inactive and reload recovers") {
    const hbn::nav::NavMeshBuildResult built = buildFloor();
    hbn::nav::NavMeshService service;
    std::string error;
    REQUIRE_MESSAGE(service.load(built.bytes, &error), error);

    hbn::World world;
    const hbn::PersistentId agentId = world.commands().create();
    world.endFrame();
    const entt::entity agentEntity = world.lookup(agentId);
    REQUIRE(world.registry().valid(agentEntity));
    world.registry().emplace<hbn::LocalTransform>(agentEntity, hbn::LocalTransform{});
    hbn::NavAgent agent;
    agent.speed = 2.0f;
    world.registry().emplace<hbn::NavAgent>(agentEntity, agent);
    world.registry().emplace<hbn::CharacterController>(agentEntity, hbn::CharacterController{});

    hbn::nav::NavAgentSystem system(service);
    system.setDestination(agentId, {5.0f, 0.1f, 5.0f});
    system.update(world, 1.0f / 60.0f);
    hbn::nav::NavAgentRuntimeState state;
    REQUIRE(system.state(agentId, state));
    CHECK(state.status == hbn::nav::NavAgentStatus::Moving);

    service.unload();
    system.update(world, 1.0f / 60.0f);
    REQUIRE(system.state(agentId, state));
    CHECK(state.status == hbn::nav::NavAgentStatus::Inactive);
    CHECK(state.desiredVelocity.x == 0.0f);
    CHECK(state.desiredVelocity.z == 0.0f);
    const hbn::CharacterController& stopped =
        world.registry().get<hbn::CharacterController>(agentEntity);
    CHECK(stopped.velocity.x == 0.0f);
    CHECK(stopped.velocity.z == 0.0f);

    REQUIRE_MESSAGE(service.load(built.bytes, &error), error);
    system.update(world, 1.0f / 60.0f);
    REQUIRE(system.state(agentId, state));
    CHECK(state.status == hbn::nav::NavAgentStatus::Moving);
}
