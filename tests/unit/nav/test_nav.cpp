#include <hbn/nav/nav.hpp>
#include <hbn/nav/scene_geometry.hpp>

#include <hbn/scene/components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <span>
#include <string>
#include <vector>

namespace {

struct NavTraversalEventRecorder {
    std::vector<hbn::nav::NavTraversalEvent> events;

    void onEvent(hbn::nav::NavTraversalEvent& event) { events.push_back(event); }
};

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

std::vector<hbn::nav::NavMeshBuildResult> buildFloorGridTiles() {
    constexpr int grid = 20;
    std::vector<float> vertices;
    std::vector<std::int32_t> indices;
    for (int row = 0; row <= grid; ++row) {
        for (int column = 0; column <= grid; ++column) {
            vertices.push_back(-10.0f + static_cast<float>(column) * 2.0f);
            vertices.push_back(0.0f);
            vertices.push_back(-10.0f + static_cast<float>(row) * 2.0f);
        }
    }
    for (int row = 0; row < grid; ++row) {
        for (int column = 0; column < grid; ++column) {
            const std::int32_t a = row * (grid + 1) + column;
            const std::int32_t b = a + 1;
            const std::int32_t c = a + grid + 1;
            const std::int32_t d = c + 1;
            indices.insert(indices.end(), {a, c, b, b, c, d});
        }
    }
    hbn::nav::NavMeshBuildSettings settings;
    settings.gridOriginX = -10.0f;
    settings.gridOriginZ = -10.0f;
    settings.gridTileWidth = 20.0f;
    settings.gridTileHeight = 20.0f;
    std::vector<hbn::nav::NavMeshBuildResult> tiles;
    std::string error;
    REQUIRE_MESSAGE(hbn::nav::buildNavMeshTiles(vertices, indices, settings, tiles, &error), error);
    return tiles;
}

std::vector<hbn::nav::NavMeshBuildResult> buildLargeFloorGrid() {
    constexpr float halfExtent = 40.0f;
    constexpr float tileSize = 20.0f;
    constexpr int subdivisions = 40;
    std::vector<float> vertices;
    std::vector<std::int32_t> indices;
    const float step = (halfExtent * 2.0f) / static_cast<float>(subdivisions);
    for (int row = 0; row <= subdivisions; ++row) {
        for (int column = 0; column <= subdivisions; ++column) {
            vertices.push_back(-halfExtent + static_cast<float>(column) * step);
            vertices.push_back(0.0f);
            vertices.push_back(-halfExtent + static_cast<float>(row) * step);
        }
    }
    for (int row = 0; row < subdivisions; ++row) {
        for (int column = 0; column < subdivisions; ++column) {
            const std::int32_t a = row * (subdivisions + 1) + column;
            const std::int32_t b = a + 1;
            const std::int32_t c = a + subdivisions + 1;
            const std::int32_t d = c + 1;
            indices.insert(indices.end(), {a, c, b, b, c, d});
        }
    }
    hbn::nav::NavMeshBuildSettings settings;
    settings.gridOriginX = -halfExtent;
    settings.gridOriginZ = -halfExtent;
    settings.gridTileWidth = tileSize;
    settings.gridTileHeight = tileSize;
    std::vector<hbn::nav::NavMeshBuildResult> tiles;
    std::string error;
    REQUIRE_MESSAGE(hbn::nav::buildNavMeshTiles(vertices, indices, settings, tiles, &error), error);
    return tiles;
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

TEST_CASE("navmesh service adds and removes streamed tiles") {
    const std::vector<float> vertices = floorVertices();
    const std::vector<std::int32_t> indices = floorIndices();
    hbn::nav::NavMeshBuildSettings settings;
    settings.tileX = 0;
    hbn::nav::NavMeshBuildResult first;
    std::string error;
    REQUIRE_MESSAGE(hbn::nav::buildNavMesh(vertices, indices, settings, first, &error), error);
    settings.tileX = 1;
    hbn::nav::NavMeshBuildResult second;
    REQUIRE_MESSAGE(hbn::nav::buildNavMesh(vertices, indices, settings, second, &error), error);

    hbn::nav::NavMeshService service;
    REQUIRE_MESSAGE(service.load(first.bytes, &error), error);
    CHECK(service.stats().tiles == 1);
    REQUIRE_MESSAGE(service.addTile(second.bytes, &error), error);
    CHECK(service.stats().tiles == 2);
    CHECK(service.removeTile(1, 0));
    CHECK(service.stats().tiles == 1);
    CHECK(service.removeTile(0, 0));
    CHECK_FALSE(service.ready());
    hbn::nav::NavPath path;
    CHECK_FALSE(service.findPath({-5.0f, 0.1f, -5.0f}, {5.0f, 0.1f, 5.0f}, {}, path, &error));
}

TEST_CASE("global bake splits adjacent tiles that path across cells") {
    std::vector<float> vertices;
    std::vector<std::int32_t> indices;
    constexpr int grid = 20;
    for (int row = 0; row <= grid; ++row) {
        for (int column = 0; column <= grid; ++column) {
            vertices.push_back(-10.0f + static_cast<float>(column) * 2.0f);
            vertices.push_back(0.0f);
            vertices.push_back(-10.0f + static_cast<float>(row) * 2.0f);
        }
    }
    for (int row = 0; row < grid; ++row) {
        for (int column = 0; column < grid; ++column) {
            const std::int32_t a = row * (grid + 1) + column;
            const std::int32_t b = a + 1;
            const std::int32_t c = a + grid + 1;
            const std::int32_t d = c + 1;
            indices.insert(indices.end(), {a, c, b, b, c, d});
        }
    }
    hbn::nav::NavMeshBuildSettings settings;
    settings.gridOriginX = -10.0f;
    settings.gridOriginZ = -10.0f;
    settings.gridTileWidth = 20.0f;
    settings.gridTileHeight = 20.0f;
    std::vector<hbn::nav::NavMeshBuildResult> tiles;
    std::string error;
    REQUIRE_MESSAGE(hbn::nav::buildNavMeshTiles(vertices, indices, settings, tiles, &error), error);
    REQUIRE(tiles.size() == 4);
    hbn::nav::NavMeshService service;
    REQUIRE_MESSAGE(service.load(tiles[0].bytes, &error), error);
    for (std::size_t index = 1; index < tiles.size(); ++index) {
        REQUIRE_MESSAGE(service.addTile(tiles[index].bytes, &error), error);
    }
    hbn::Vec3 sampled;
    CHECK(service.samplePosition({-5.0f, 0.1f, -5.0f}, 2.0f, sampled));
    CHECK(service.samplePosition({15.0f, 0.1f, 15.0f}, 2.0f, sampled));
    hbn::nav::NavPath path;
    CHECK(service.findPath({-5.0f, 0.1f, -5.0f}, {15.0f, 0.1f, 15.0f}, {}, path, &error));
    CHECK(path.complete);
}

TEST_CASE("nav agent waits for a missing destination tile") {
    std::vector<hbn::nav::NavMeshBuildResult> tiles = buildFloorGridTiles();
    REQUIRE(tiles.size() == 4);
    hbn::nav::NavMeshService service;
    std::string error;
    REQUIRE_MESSAGE(service.load(tiles[0].bytes, &error), error);
    CHECK(service.tileState({15.0f, 0.1f, 15.0f}) == hbn::nav::NavTileState::Missing);
    CHECK(service.tileState({100.0f, 0.1f, 100.0f}) == hbn::nav::NavTileState::OutOfBounds);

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
    system.setDestination(agentId, {15.0f, 0.1f, 15.0f});
    system.update(world, 1.0f / 60.0f);
    hbn::nav::NavAgentRuntimeState state;
    REQUIRE(system.state(agentId, state));
    CHECK(state.status == hbn::nav::NavAgentStatus::PathPending);

    for (std::size_t index = 1; index < tiles.size(); ++index) {
        REQUIRE_MESSAGE(service.addTile(tiles[index].bytes, &error), error);
    }
    system.update(world, 1.0f / 60.0f);
    REQUIRE(system.state(agentId, state));
    CHECK(state.status == hbn::nav::NavAgentStatus::Moving);
}

TEST_CASE("navmesh tile budget trims distant tiles") {
    std::vector<hbn::nav::NavMeshBuildResult> tiles = buildFloorGridTiles();
    REQUIRE(tiles.size() == 4);
    hbn::nav::NavMeshService service;
    std::string error;
    REQUIRE_MESSAGE(service.load(tiles[0].bytes, &error), error);
    for (std::size_t index = 1; index < tiles.size(); ++index) {
        REQUIRE_MESSAGE(service.addTile(tiles[index].bytes, &error), error);
    }
    const std::uint64_t budget = tiles[0].bytes.size() + 32;
    service.setTileBudget(budget);
    CHECK(service.trimTiles({-5.0f, 0.1f, -5.0f}) > 0);
    CHECK(service.stats().tiles == 1);
    CHECK(service.stats().bytes <= budget);
    CHECK(service.tileState({-5.0f, 0.1f, -5.0f}) == hbn::nav::NavTileState::Loaded);
    CHECK(service.tileState({15.0f, 0.1f, 15.0f}) != hbn::nav::NavTileState::Loaded);
}

TEST_CASE("nav agent path budget queues requests and cancel clears them") {
    const hbn::nav::NavMeshBuildResult built = buildFloor();
    hbn::nav::NavMeshService service;
    std::string error;
    REQUIRE_MESSAGE(service.load(built.bytes, &error), error);
    hbn::World world;
    std::vector<hbn::PersistentId> ids;
    for (int index = 0; index < 2; ++index) {
        const hbn::PersistentId id = world.commands().create();
        world.endFrame();
        const entt::entity entity = world.lookup(id);
        world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        hbn::NavAgent agent;
        agent.speed = 2.0f;
        world.registry().emplace<hbn::NavAgent>(entity, agent);
        world.registry().emplace<hbn::CharacterController>(entity, hbn::CharacterController{});
        ids.push_back(id);
    }
    hbn::nav::NavAgentSystem system(service);
    system.setPathBudget(1);
    for (const hbn::PersistentId id : ids) {
        system.setDestination(id, {5.0f, 0.1f, 5.0f});
    }
    system.update(world, 1.0f / 60.0f);
    CHECK(system.stats().pathQueries == 1);
    CHECK(system.stats().pendingPathRequests == 1);
    std::uint32_t moving = 0;
    std::uint32_t pending = 0;
    for (const hbn::PersistentId id : ids) {
        hbn::nav::NavAgentRuntimeState state;
        REQUIRE(system.state(id, state));
        moving += state.status == hbn::nav::NavAgentStatus::Moving ? 1U : 0U;
        pending += state.status == hbn::nav::NavAgentStatus::PathPending ? 1U : 0U;
    }
    CHECK(moving == 1);
    CHECK(pending == 1);

    system.setPathBudget(2);
    system.update(world, 1.0f / 60.0f);
    for (const hbn::PersistentId id : ids) {
        hbn::nav::NavAgentRuntimeState state;
        REQUIRE(system.state(id, state));
        CHECK(state.status == hbn::nav::NavAgentStatus::Moving);
    }
    system.cancelPath(ids.front());
    hbn::nav::NavAgentRuntimeState cancelled;
    REQUIRE(system.state(ids.front(), cancelled));
    CHECK(cancelled.status == hbn::nav::NavAgentStatus::Idle);
    CHECK_FALSE(cancelled.destinationSet);
    CHECK(system.stats().pendingPathRequests == 0);
}

TEST_CASE("nav agent honors the area mask") {
    const hbn::nav::NavMeshBuildResult built = buildFloor();
    hbn::nav::NavMeshService service;
    std::string error;
    REQUIRE_MESSAGE(service.load(built.bytes, &error), error);
    hbn::World world;
    const hbn::PersistentId id = world.commands().create();
    world.endFrame();
    const entt::entity entity = world.lookup(id);
    world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
    hbn::NavAgent agent;
    agent.areaMask = 0;
    world.registry().emplace<hbn::NavAgent>(entity, agent);
    hbn::nav::NavAgentSystem system(service);
    system.setDestination(id, {5.0f, 0.1f, 5.0f});
    system.update(world, 1.0f / 60.0f);
    hbn::nav::NavAgentRuntimeState state;
    REQUIRE(system.state(id, state));
    CHECK(state.status == hbn::nav::NavAgentStatus::PathFailed);
    CHECK(system.stats().pathQueries == 1);
}

TEST_CASE("nav agent moves directly when no character controller exists") {
    const hbn::nav::NavMeshBuildResult built = buildFloor();
    hbn::nav::NavMeshService service;
    std::string error;
    REQUIRE_MESSAGE(service.load(built.bytes, &error), error);
    hbn::World world;
    const hbn::PersistentId id = world.commands().create();
    world.endFrame();
    const entt::entity entity = world.lookup(id);
    world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
    hbn::NavAgent agent;
    agent.speed = 2.0f;
    world.registry().emplace<hbn::NavAgent>(entity, agent);
    hbn::nav::NavAgentSystem system(service);
    system.setDestination(id, {5.0f, 0.1f, 5.0f});
    system.update(world, 1.0f / 60.0f);
    const hbn::LocalTransform& transform = world.registry().get<hbn::LocalTransform>(entity);
    CHECK((transform.position.x != 0.0f || transform.position.z != 0.0f));
    hbn::nav::NavAgentRuntimeState state;
    REQUIRE(system.state(id, state));
    CHECK(state.status == hbn::nav::NavAgentStatus::Moving);
}

TEST_CASE("nav crowd agents initialise and receive avoidance velocity") {
    const hbn::nav::NavMeshBuildResult built = buildFloor();
    hbn::nav::NavMeshService service;
    std::string error;
    REQUIRE_MESSAGE(service.load(built.bytes, &error), error);
    hbn::World world;
    const hbn::PersistentId firstId = world.commands().create();
    const hbn::PersistentId secondId = world.commands().create();
    world.endFrame();
    for (const hbn::PersistentId id : {firstId, secondId}) {
        const entt::entity entity = world.lookup(id);
        hbn::LocalTransform transform;
        transform.position = id.value == firstId.value ? hbn::Vec3{-5.0f, 0.0f, -5.0f}
                                                       : hbn::Vec3{-5.0f, 0.0f, -4.2f};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::NavAgent agent;
        agent.speed = 2.0f;
        agent.avoidance = hbn::NavAgentAvoidance::Crowd;
        world.registry().emplace<hbn::NavAgent>(entity, agent);
        world.registry().emplace<hbn::CharacterController>(entity, hbn::CharacterController{});
    }
    hbn::nav::NavAgentSystem system(service);
    system.setDestination(firstId, {5.0f, 0.1f, 5.0f});
    system.setDestination(secondId, {5.0f, 0.1f, 5.0f});
    bool moving = false;
    for (int frame = 0; frame < 40 && !moving; ++frame) {
        system.update(world, 1.0f / 60.0f);
        hbn::nav::NavAgentRuntimeState state;
        if (system.state(firstId, state) && state.status == hbn::nav::NavAgentStatus::Moving) {
            moving = true;
        }
    }
    CHECK(moving);
    CHECK(system.stats().crowdAgents == 2);
}

TEST_CASE("pinned navmesh tiles survive budget trimming") {
    std::vector<hbn::nav::NavMeshBuildResult> tiles = buildFloorGridTiles();
    REQUIRE(tiles.size() == 4);
    hbn::nav::NavMeshService service;
    std::string error;
    REQUIRE_MESSAGE(service.load(tiles[0].bytes, &error), error);
    for (std::size_t index = 1; index < tiles.size(); ++index) {
        REQUIRE_MESSAGE(service.addTile(tiles[index].bytes, &error), error);
    }
    service.setTilePinned(1, 1, 0, true);
    service.setTileBudget(tiles[0].bytes.size() + 32);
    CHECK(service.trimTiles({-5.0f, 0.1f, -5.0f}) == 2);
    CHECK(service.stats().tiles == 2);
    CHECK(service.tilePinned(1, 1, 0));
    CHECK(service.tileState({15.0f, 0.1f, 15.0f}) == hbn::nav::NavTileState::Loaded);
    service.setTilePinned(1, 1, 0, false);
    CHECK_FALSE(service.tilePinned(1, 1, 0));
}

TEST_CASE("global bake covers a 4x4 grid and paths across its corners") {
    std::vector<hbn::nav::NavMeshBuildResult> tiles = buildLargeFloorGrid();
    REQUIRE(tiles.size() == 16);
    hbn::nav::NavMeshService service;
    std::string error;
    REQUIRE_MESSAGE(service.load(tiles[0].bytes, &error), error);
    for (std::size_t index = 1; index < tiles.size(); ++index) {
        REQUIRE_MESSAGE(service.addTile(tiles[index].bytes, &error), error);
    }
    CHECK(service.stats().tiles == 16);
    hbn::nav::NavPath path;
    REQUIRE_MESSAGE(
        service.findPath({-35.0f, 0.1f, -35.0f}, {35.0f, 0.1f, 35.0f}, {}, path, &error), error);
    CHECK(path.complete);
}

TEST_CASE("navmesh tile load and unload stays stable over 1000 cycles") {
    const hbn::nav::NavMeshBuildResult built = buildFloor();
    hbn::nav::NavMeshService service;
    std::string error;
    for (int cycle = 0; cycle < 1000; ++cycle) {
        REQUIRE_MESSAGE(service.load(built.bytes, &error), error);
        REQUIRE(service.stats().tiles == 1);
        REQUIRE(service.removeTile(0, 0));
        REQUIRE_FALSE(service.ready());
    }
    CHECK(service.stats().tiles == 0);
    CHECK(service.stats().bytes == 0);
    CHECK(service.stats().polygons == 0);
}

TEST_CASE("200 nav agents run within the path query budget") {
    const hbn::nav::NavMeshBuildResult built = buildFloor();
    hbn::nav::NavMeshService service;
    std::string error;
    REQUIRE_MESSAGE(service.load(built.bytes, &error), error);
    hbn::World world;
    std::vector<hbn::PersistentId> ids;
    ids.reserve(200);
    for (int index = 0; index < 200; ++index) {
        ids.push_back(world.commands().create());
    }
    world.endFrame();
    for (int index = 0; index < 200; ++index) {
        const entt::entity entity = world.lookup(ids[static_cast<std::size_t>(index)]);
        hbn::LocalTransform transform;
        transform.position = {-8.0f + static_cast<float>(index % 20) * 0.7f, 0.0f,
                              -8.0f + static_cast<float>(index / 20) * 0.7f};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::NavAgent agent;
        agent.speed = 1.5f;
        agent.avoidance = hbn::NavAgentAvoidance::None;
        world.registry().emplace<hbn::NavAgent>(entity, agent);
    }
    hbn::nav::NavAgentSystem system(service);
    system.setPathBudget(200);
    for (int index = 0; index < 200; ++index) {
        system.setDestination(ids[static_cast<std::size_t>(index)], {5.0f, 0.1f, 5.0f});
    }
    for (int frame = 0; frame < 10; ++frame) {
        system.update(world, 1.0f / 60.0f);
    }
    CHECK(system.stats().pathQueries <= 200);
    CHECK(system.stats().pendingPathRequests == 0);
    CHECK(system.stats().lastUpdateMs >= 0.0);
}

TEST_CASE("off-mesh links connect separate floor islands and emit path flags") {
    const std::vector<float> vertices = {
        -10.0f, 0.0f, -10.0f, -1.2f, 0.0f, -10.0f, -1.2f, 0.0f, 10.0f, -10.0f, 0.0f, 10.0f,
        1.2f,   0.0f, -10.0f, 10.0f, 0.0f, -10.0f, 10.0f, 0.0f, 10.0f, 1.2f,   0.0f, 10.0f};
    const std::vector<std::int32_t> indices = {0, 2, 1, 0, 3, 2, 4, 6, 5, 4, 7, 6};
    hbn::nav::NavMeshBuildSettings settings;
    settings.agentRadius = 0.3f;
    settings.cellSize = 0.2f;
    settings.minRegionArea = 1;
    settings.mergeRegionArea = 1;
    hbn::nav::NavOffMeshLink link;
    link.start = {-1.2f, 0.1f, 0.0f};
    link.end = {1.2f, 0.1f, 0.0f};
    link.radius = 1.0f;
    const std::array<hbn::nav::NavOffMeshLink, 1> links = {link};
    hbn::nav::NavMeshBuildResult built;
    std::string error;
    REQUIRE_MESSAGE(hbn::nav::buildNavMesh(vertices, indices, settings, built, &error, links),
                    error);
    hbn::nav::NavMeshService service;
    REQUIRE_MESSAGE(service.load(built.bytes, &error), error);
    hbn::nav::NavPath path;
    REQUIRE_MESSAGE(service.findPath({-5.0f, 0.1f, 0.0f}, {5.0f, 0.1f, 0.0f}, {}, path, &error),
                    error);
    CHECK(path.complete);
    CHECK(std::any_of(path.flags.begin(), path.flags.end(),
                      [](const std::uint8_t value) { return (value & 0x04U) != 0; }));
    hbn::World world;
    const hbn::PersistentId id = world.commands().create();
    world.endFrame();
    const entt::entity entity = world.lookup(id);
    hbn::LocalTransform transform;
    transform.position = {-5.0f, 0.1f, 0.0f};
    world.registry().emplace<hbn::LocalTransform>(entity, transform);
    world.registry().emplace<hbn::NavAgent>(entity, hbn::NavAgent{});
    hbn::nav::NavAgentSystem system(service);
    int traversalEvents = 0;
    system.setTraversalCallback(
        [&](hbn::PersistentId, hbn::nav::NavTraversalKind kind, hbn::Vec3, hbn::Vec3) {
            if (kind == hbn::nav::NavTraversalKind::Jump) {
                ++traversalEvents;
            }
        });
    system.setDestination(id, {5.0f, 0.1f, 0.0f});
    system.update(world, 1.0f / 60.0f);
    CHECK(traversalEvents > 0);
}

TEST_CASE("door off-mesh links emit door traversal events") {
    const std::vector<float> vertices = {
        -10.0f, 0.0f, -10.0f, -1.2f, 0.0f, -10.0f, -1.2f, 0.0f, 10.0f, -10.0f, 0.0f, 10.0f,
        1.2f,   0.0f, -10.0f, 10.0f, 0.0f, -10.0f, 10.0f, 0.0f, 10.0f, 1.2f,   0.0f, 10.0f};
    const std::vector<std::int32_t> indices = {0, 2, 1, 0, 3, 2, 4, 6, 5, 4, 7, 6};
    hbn::nav::NavMeshBuildSettings settings;
    settings.agentRadius = 0.3f;
    settings.cellSize = 0.2f;
    settings.minRegionArea = 1;
    settings.mergeRegionArea = 1;
    hbn::nav::NavOffMeshLink link;
    link.start = {-1.2f, 0.1f, 0.0f};
    link.end = {1.2f, 0.1f, 0.0f};
    link.radius = 1.0f;
    link.traversal = hbn::nav::NavTraversalKind::Door;
    const std::array<hbn::nav::NavOffMeshLink, 1> links = {link};
    hbn::nav::NavMeshBuildResult built;
    std::string error;
    REQUIRE_MESSAGE(hbn::nav::buildNavMesh(vertices, indices, settings, built, &error, links),
                    error);
    hbn::nav::NavMeshService service;
    REQUIRE_MESSAGE(service.load(built.bytes, &error), error);
    hbn::nav::NavPath path;
    REQUIRE_MESSAGE(service.findPath({-5.0f, 0.1f, 0.0f}, {5.0f, 0.1f, 0.0f}, {}, path, &error),
                    error);
    CHECK(path.complete);
    CHECK(std::any_of(path.flags.begin(), path.flags.end(), [](const std::uint8_t value) {
        return (value & hbn::nav::kNavPathDoorFlag) != 0;
    }));

    hbn::World world;
    const hbn::PersistentId id = world.commands().create();
    world.endFrame();
    const entt::entity entity = world.lookup(id);
    hbn::LocalTransform transform;
    transform.position = {-5.0f, 0.1f, 0.0f};
    world.registry().emplace<hbn::LocalTransform>(entity, transform);
    world.registry().emplace<hbn::NavAgent>(entity, hbn::NavAgent{});
    NavTraversalEventRecorder recorder;
    world.events().sink<hbn::nav::NavTraversalEvent>().connect<&NavTraversalEventRecorder::onEvent>(
        recorder);
    hbn::nav::NavAgentSystem system(service);
    hbn::nav::NavTraversalKind callbackKind = hbn::nav::NavTraversalKind::Jump;
    int callbackCount = 0;
    system.setTraversalCallback(
        [&](hbn::PersistentId, hbn::nav::NavTraversalKind kind, hbn::Vec3, hbn::Vec3) {
            callbackKind = kind;
            ++callbackCount;
        });
    system.setDestination(id, {5.0f, 0.1f, 0.0f});
    system.update(world, 1.0f / 60.0f);
    world.endFrame();
    CHECK(callbackCount == 1);
    CHECK(callbackKind == hbn::nav::NavTraversalKind::Door);
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events.front().entity == id);
    CHECK(recorder.events.front().kind == hbn::nav::NavTraversalKind::Door);
    system.update(world, 1.0f / 60.0f);
    CHECK(callbackCount == 1);
}

TEST_CASE("grid bake carries off-mesh links through split tiles") {
    const std::vector<float> vertices = floorVertices();
    const std::vector<std::int32_t> indices = floorIndices();
    hbn::nav::NavMeshBuildSettings settings;
    settings.gridOriginX = -10.0f;
    settings.gridOriginZ = -10.0f;
    settings.gridTileWidth = 10.0f;
    settings.gridTileHeight = 10.0f;
    hbn::nav::NavOffMeshLink link;
    link.start = {0.0f, 0.1f, 0.0f};
    link.end = {5.0f, 0.1f, 5.0f};
    link.radius = 1.0f;
    const std::array<hbn::nav::NavOffMeshLink, 1> links = {link};
    std::vector<hbn::nav::NavMeshBuildResult> tiles;
    std::string error;
    REQUIRE_MESSAGE(hbn::nav::buildNavMeshTiles(vertices, indices, settings, tiles, &error, links),
                    error);
    hbn::nav::NavMeshService service;
    REQUIRE_MESSAGE(service.load(tiles[0].bytes, &error), error);
    for (std::size_t index = 1; index < tiles.size(); ++index) {
        REQUIRE_MESSAGE(service.addTile(tiles[index].bytes, &error), error);
    }
    hbn::nav::NavPath path;
    REQUIRE_MESSAGE(service.findPath({-5.0f, 0.1f, -5.0f}, {5.0f, 0.1f, 5.0f}, {}, path, &error),
                    error);
    CHECK(path.complete);
}

TEST_CASE("navmesh tile info exposes bounds for editor overlays") {
    std::vector<hbn::nav::NavMeshBuildResult> tiles = buildFloorGridTiles();
    REQUIRE(tiles.size() == 4);
    hbn::nav::NavMeshService service;
    std::string error;
    REQUIRE_MESSAGE(service.load(tiles[0].bytes, &error), error);
    for (std::size_t index = 1; index < tiles.size(); ++index) {
        REQUIRE_MESSAGE(service.addTile(tiles[index].bytes, &error), error);
    }
    const std::vector<hbn::nav::NavTileInfo> infos = service.tiles();
    REQUIRE(infos.size() == 4);
    for (const hbn::nav::NavTileInfo& info : infos) {
        CHECK(info.max.x > info.min.x);
        CHECK(info.max.z > info.min.z);
        CHECK(info.polygons > 0);
        CHECK(info.bytes > 0);
    }
}

TEST_CASE("nav collision geometry collects box heightfield and compound sources") {
    hbn::World world;
    world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        hbn::Collider collider;
        collider.shape = hbn::ColliderShape::Box;
        collider.size = {10.0f, 1.0f, 10.0f};
        collider.center = {0.0f, -0.5f, 0.0f};
        world.registry().emplace<hbn::Collider>(entity, collider);
    });
    world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        hbn::HeightFieldCollider heightField;
        heightField.sampleCount = 5;
        heightField.offset = {20.0f, 0.0f, -2.0f};
        heightField.scale = {1.0f, 0.1f, 1.0f};
        heightField.heights.assign(25, 0.0f);
        world.registry().emplace<hbn::HeightFieldCollider>(entity, heightField);
    });
    world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        hbn::CompoundCollider compound;
        hbn::CompoundPart part;
        part.shape = hbn::CompoundPartShape::Box;
        part.size = {4.0f, 1.0f, 4.0f};
        part.center = {0.0f, -0.5f, 20.0f};
        compound.parts.push_back(part);
        world.registry().emplace<hbn::CompoundCollider>(entity, compound);
    });
    world.endFrame();

    std::vector<float> vertices;
    std::vector<std::int32_t> indices;
    std::string error;
    REQUIRE_MESSAGE(hbn::nav::collectNavCollisionGeometry(world, {}, vertices, indices, &error),
                    error);
    CHECK(vertices.size() > 3 * 3 * 3);
    CHECK(indices.size() >= 3 * 8);

    hbn::nav::NavMeshBuildSettings settings;
    settings.agentRadius = 0.3f;
    settings.cellSize = 0.2f;
    settings.minRegionArea = 1;
    settings.mergeRegionArea = 1;
    hbn::nav::NavMeshBuildResult built;
    REQUIRE_MESSAGE(hbn::nav::buildNavMesh(vertices, indices, settings, built, &error), error);
    hbn::nav::NavMeshService service;
    REQUIRE_MESSAGE(service.load(built.bytes, &error), error);
    hbn::nav::NavPath path;
    REQUIRE_MESSAGE(service.findPath({-2.0f, 0.1f, 0.0f}, {2.0f, 0.1f, 0.0f}, {}, path, &error),
                    error);
    CHECK(path.complete);
    REQUIRE_MESSAGE(service.findPath({21.0f, 0.1f, 0.0f}, {23.0f, 0.1f, 0.0f}, {}, path, &error),
                    error);
    CHECK(path.complete);
}

TEST_CASE("nav collision convex hull triangulates the hull") {
    hbn::World world;
    world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        hbn::CompoundCollider compound;
        hbn::CompoundPart part;
        part.shape = hbn::CompoundPartShape::ConvexHull;
        part.vertices = {
            {0.0f, 0.0f, 0.0f},
            {1.0f, 0.0f, 0.0f},
            {0.0f, 1.0f, 0.0f},
            {0.0f, 0.0f, 1.0f},
        };
        compound.parts.push_back(part);
        hbn::CompoundPart octahedron;
        octahedron.shape = hbn::CompoundPartShape::ConvexHull;
        octahedron.center = {4.0f, 0.0f, 0.0f};
        octahedron.vertices = {
            {1.0f, 0.0f, 0.0f},  {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
            {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f, 1.0f},  {0.0f, 0.0f, -1.0f},
        };
        compound.parts.push_back(octahedron);
        hbn::CompoundPart cube;
        cube.shape = hbn::CompoundPartShape::ConvexHull;
        cube.center = {8.0f, 0.0f, 0.0f};
        cube.vertices = {
            {-1.0f, -1.0f, -1.0f}, {1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, -1.0f}, {-1.0f, 1.0f, -1.0f},
            {-1.0f, -1.0f, 1.0f},  {1.0f, -1.0f, 1.0f},  {1.0f, 1.0f, 1.0f},  {-1.0f, 1.0f, 1.0f},
        };
        compound.parts.push_back(cube);
        world.registry().emplace<hbn::CompoundCollider>(entity, compound);
    });
    world.endFrame();

    std::vector<float> vertices;
    std::vector<std::int32_t> indices;
    std::string error;
    REQUIRE_MESSAGE(hbn::nav::collectNavCollisionGeometry(world, {}, vertices, indices, &error),
                    error);
    CHECK(vertices.size() == (4U + 6U + 8U) * 3U);
    CHECK(indices.size() == (4U + 8U + 12U) * 3U);
}

TEST_CASE("nav geometry clips triangles to volume bounds") {
    std::vector<float> vertices = {
        -2.0f, 0.0f,  -2.0f, 2.0f,  0.0f,  -2.0f, 2.0f,  0.0f,  2.0f, -2.0f, 0.0f,
        2.0f,  10.0f, 0.0f,  10.0f, 11.0f, 0.0f,  10.0f, 10.0f, 0.0f, 11.0f,
    };
    std::vector<std::int32_t> indices = {0, 1, 2, 0, 2, 3, 4, 5, 6};
    std::string error;
    REQUIRE_MESSAGE(hbn::nav::clipNavGeometryToBounds(vertices, indices, {-1.0f, -1.0f, -1.0f},
                                                      {1.0f, 1.0f, 1.0f}, &error),
                    error);
    REQUIRE_FALSE(indices.empty());
    CHECK(indices.size() % 3 == 0);
    for (std::size_t index = 0; index < vertices.size(); index += 3) {
        CHECK(vertices[index] >= -1.0001f);
        CHECK(vertices[index] <= 1.0001f);
        CHECK(vertices[index + 1] >= -1.0001f);
        CHECK(vertices[index + 1] <= 1.0001f);
        CHECK(vertices[index + 2] >= -1.0001f);
        CHECK(vertices[index + 2] <= 1.0001f);
    }

    std::vector<float> invalidVertices = {0.0f, 0.0f, 0.0f};
    std::vector<std::int32_t> invalidIndices = {0, 0, 0};
    CHECK_FALSE(hbn::nav::clipNavGeometryToBounds(invalidVertices, invalidIndices,
                                                  {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 1.0f}, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("nav bake reports monotonic progress") {
    std::vector<float> steps;
    hbn::nav::NavMeshBuildResult result;
    std::string error;
    const std::vector<float> vertices = floorVertices();
    const std::vector<std::int32_t> indices = floorIndices();
    REQUIRE_MESSAGE(hbn::nav::buildNavMesh(vertices, indices, {}, result, &error, {},
                                           [&steps](const float value) {
                                               steps.push_back(value);
                                               return true;
                                           }),
                    error);
    REQUIRE(steps.size() >= 3);
    CHECK(steps.front() == 0.0F);
    CHECK(steps.back() == 1.0F);
    CHECK(std::is_sorted(steps.begin(), steps.end()));
}

TEST_CASE("nav bake progress can cancel a split build") {
    std::vector<float> vertices = floorVertices();
    std::vector<std::int32_t> indices = floorIndices();
    hbn::nav::NavMeshBuildSettings settings;
    settings.gridOriginX = -10.0f;
    settings.gridOriginZ = -10.0f;
    settings.gridTileWidth = 10.0f;
    settings.gridTileHeight = 10.0f;
    std::vector<hbn::nav::NavMeshBuildResult> tiles;
    std::string error;
    CHECK_FALSE(hbn::nav::buildNavMeshTiles(vertices, indices, settings, tiles, &error, {},
                                            [](const float) { return false; }));
    CHECK(error.find("cancelled") != std::string::npos);
    CHECK(tiles.empty());
}
