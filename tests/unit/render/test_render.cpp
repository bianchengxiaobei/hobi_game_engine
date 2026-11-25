#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cmath>
#include <string>
#include <utility>

#include <hbn/components/render.hpp>
#include <hbn/render/ecs_bridge.hpp>
#include <hbn/render/transform.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>
#include <render/culling/draw_source.h>
#include <render/scene/render_scene.h>

namespace {

hbn::Vec3 worldPosition(const hbn::components::LocalToWorld& transform) {
    return hbn::Vec3{transform.value.values[12], transform.value.values[13],
                     transform.value.values[14]};
}

void addRenderable(hbn::World& world, const entt::entity entity) {
    world.registry().emplace<hbn::components::LocalToWorld>(entity);
    world.registry().emplace<hbn::components::RenderBounds>(entity);
    world.registry().emplace<hbn::components::MaterialMeshInfo>(
        entity, hbn::components::MaterialMeshInfo::fromArrayIndices(0, 0));
}

} // namespace

TEST_CASE("transform composes hierarchy translation, rotation, and scale") {
    hbn::World world;
    const entt::entity root = world.registry().create();
    const entt::entity child = world.registry().create();
    const entt::entity grandchild = world.registry().create();

    hbn::LocalTransform rootTransform;
    rootTransform.position = hbn::Vec3{1.0f, 2.0f, 3.0f};
    rootTransform.rotation.z = std::sin(0.78539816339f);
    rootTransform.rotation.w = std::cos(0.78539816339f);
    rootTransform.scale = hbn::Vec3{2.0f, 2.0f, 2.0f};
    world.registry().emplace<hbn::LocalTransform>(root, rootTransform);

    hbn::LocalTransform childTransform;
    childTransform.position = hbn::Vec3{0.0f, 1.0f, 0.0f};
    world.registry().emplace<hbn::LocalTransform>(child, childTransform);
    world.registry().emplace<hbn::Parent>(child, hbn::Parent{root});

    hbn::LocalTransform grandchildTransform;
    grandchildTransform.position = hbn::Vec3{1.0f, 0.0f, 0.0f};
    world.registry().emplace<hbn::LocalTransform>(grandchild, grandchildTransform);
    world.registry().emplace<hbn::Parent>(grandchild, hbn::Parent{child});

    std::string error;
    REQUIRE(hbn::render::updateLocalToWorld(world.registry(), &error));
    CHECK(error.empty());

    const auto& rootWorld = world.registry().get<hbn::components::LocalToWorld>(root);
    const auto& childWorld = world.registry().get<hbn::components::LocalToWorld>(child);
    const auto& grandchildWorld = world.registry().get<hbn::components::LocalToWorld>(grandchild);

    CHECK(worldPosition(rootWorld) == (hbn::Vec3{1.0f, 2.0f, 3.0f}));
    const hbn::Vec3 childPosition = worldPosition(childWorld);
    CHECK(childPosition.x == doctest::Approx(-1.0f));
    CHECK(childPosition.y == doctest::Approx(2.0f));
    CHECK(childPosition.z == doctest::Approx(3.0f));
    const hbn::Vec3 grandchildPosition = worldPosition(grandchildWorld);
    CHECK(grandchildPosition.x == doctest::Approx(-1.0f));
    CHECK(grandchildPosition.y == doctest::Approx(4.0f));
    CHECK(grandchildPosition.z == doctest::Approx(3.0f));
}

TEST_CASE("transform rejects a cyclic hierarchy") {
    hbn::World world;
    const entt::entity first = world.registry().create();
    const entt::entity second = world.registry().create();
    world.registry().emplace<hbn::LocalTransform>(first);
    world.registry().emplace<hbn::LocalTransform>(second);
    world.registry().emplace<hbn::Parent>(first, hbn::Parent{second});
    world.registry().emplace<hbn::Parent>(second, hbn::Parent{first});

    std::string error;
    CHECK_FALSE(hbn::render::updateLocalToWorld(world.registry(), &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(world.registry().all_of<hbn::components::LocalToWorld>(first));
    CHECK_FALSE(world.registry().all_of<hbn::components::LocalToWorld>(second));
}

TEST_CASE("ECS bridge draw source exposes batched draw items") {
    hbg::render::RenderScene scene;
    hbg::asset::Mesh mesh;
    hbg::asset::SubMesh submesh;
    submesh.indexCount = 3;
    submesh.bounds.min = hbn::Vec3{-1.0f, -1.0f, -1.0f};
    submesh.bounds.max = hbn::Vec3{1.0f, 1.0f, 1.0f};
    mesh.submeshes.push_back(submesh);
    mesh.indices = {0, 1, 2};
    mesh.bounds = submesh.bounds;
    scene.meshes.push_back(std::move(mesh));
    scene.meshIds.push_back(1);
    hbg::asset::Material material;
    scene.materials.push_back(material);
    scene.materialIds.push_back(1);

    hbn::World world;
    const entt::entity entity = world.registry().create();
    addRenderable(world, entity);
    world.registry().get<hbn::components::RenderBounds>(entity).value = submesh.bounds;

    hbn::render::EcsBridgeConfig config;
    config.maxEntitiesPerBatch = 64;
    config.allocatorBytes = 1u << 20;
    config.initialInstanceBytes = 16u << 10;
    config.maxInstanceBytes = 1u << 20;
    config.copyChunkBytes = 4u << 10;
    hbn::render::EcsBridge bridge;
    bridge.setRenderScene(&scene);
    std::string error;
    REQUIRE(bridge.initialize(config, &error));
    REQUIRE(bridge.update(world, &error));

    const hbg::render::EcsDrawSource* source = bridge.drawSource();
    REQUIRE(source != nullptr);
    const auto items = source->items();
    REQUIRE(items.size() == 1);
    CHECK(items[0].meshIndex == 0);
    CHECK(items[0].materialIndex == 0);
    CHECK(items[0].indexOffset == 0);
    CHECK(items[0].indexCount == 3);
    CHECK(items[0].firstInstance == 0);
    CHECK(items[0].instanceCount == 1);
    CHECK(items[0].persistentInstances);
    CHECK_FALSE(items[0].transparent);
    CHECK(items[0].queueType == hbg::render::RenderQueueType::Opaque);
    CHECK(items[0].worldBounds.valid());
    CHECK(source->instanceStride() > 0);
    CHECK_FALSE(source->commandPathActive());
    CHECK_FALSE(source->gpuCompactionActive());
    CHECK(source->compactedInstanceCount() == 0);

    scene.materials[0].renderQueue = hbg::render::kRenderQueueTransparent;
    bridge.setRenderScene(&scene);
    const auto transparentItems = source->items();
    REQUIRE(transparentItems.size() == 1);
    CHECK(transparentItems[0].transparent);
    CHECK(transparentItems[0].queueType == hbg::render::RenderQueueType::Transparent);
    CHECK(transparentItems[0].instanceCount == 1);

    bridge.shutdown();
    CHECK(bridge.drawSource() == nullptr);
}

TEST_CASE("ECS bridge extracts renderables and rebuilds batches") {
    hbn::World world;
    const entt::entity first = world.registry().create();
    const entt::entity second = world.registry().create();
    addRenderable(world, first);
    addRenderable(world, second);

    hbn::render::EcsBridgeConfig config;
    config.maxEntitiesPerBatch = 64;
    config.allocatorBytes = 1u << 20;
    config.initialInstanceBytes = 16u << 10;
    config.maxInstanceBytes = 1u << 20;
    config.copyChunkBytes = 4u << 10;
    hbn::render::EcsBridge bridge;
    std::string error;
    REQUIRE(bridge.initialize(config, &error));
    CHECK(bridge.initialized());
    REQUIRE(bridge.update(world, &error));
    CHECK(error.empty());

    const hbn::render::EcsBridgeStats firstStats = bridge.stats();
    CHECK(firstStats.liveEntities == 2);
    CHECK(firstStats.batches == 1);
    CHECK(firstStats.slotsWritten == 2);
    CHECK(firstStats.bytesWritten >= 2 * sizeof(hbn::Mat4));

    world.registry().destroy(second);
    REQUIRE(bridge.update(world, &error));
    CHECK(bridge.stats().liveEntities == 1);
    CHECK(bridge.stats().slotsWritten == 1);

    bridge.shutdown();
    CHECK_FALSE(bridge.initialized());
}
