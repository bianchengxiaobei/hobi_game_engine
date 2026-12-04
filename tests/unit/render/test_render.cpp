#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cmath>
#include <string>
#include <utility>

#include <ecs_render/material_property_registry.h>
#include <hbn/components/render.hpp>
#include <hbn/render/ecs_bridge.hpp>
#include <hbn/render/render_device.hpp>
#include <hbn/render/transform.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/skin.hpp>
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

TEST_CASE("render device reports no capabilities before initialization") {
    hbn::render::RenderDevice device;
    const hbn::render::RenderCapabilities& capabilities = device.capabilities();
    CHECK(capabilities.backend == hbn::render::RenderBackend::Unknown);
    CHECK(capabilities.profile == hbn::render::ShaderProfile::Unknown);
    CHECK_FALSE(capabilities.compute);
    CHECK_FALSE(capabilities.storageBuffer);
    CHECK_FALSE(capabilities.indirectDraw);
    CHECK_FALSE(capabilities.occlusionQueries);
    CHECK_FALSE(capabilities.texture3D);
    CHECK_FALSE(capabilities.readback);
    CHECK(capabilities.maxTextureSize == 0);
    CHECK(capabilities.maxDrawCalls == 0);

    std::string error;
    CHECK_FALSE(device.requestScreenshot("uninitialized.png", &error));
    CHECK_FALSE(error.empty());
}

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

TEST_CASE("transform updates LOD ranges and group reference points") {
    hbn::World world;
    const entt::entity group = world.registry().create();
    const entt::entity mesh = world.registry().create();

    hbn::LocalTransform groupTransform;
    groupTransform.position = hbn::Vec3{10.0f, 0.0f, 0.0f};
    world.registry().emplace<hbn::LocalTransform>(group, groupTransform);
    hbn::components::MeshLODGroupComponent lodGroup;
    lodGroup.lodDistances0 = hbn::Vec4{10.0f, 20.0f, 30.0f, 40.0f};
    lodGroup.lodDistances1 = hbn::Vec4{50.0f, 60.0f, 70.0f, 80.0f};
    lodGroup.localReferencePoint = hbn::Vec3{1.0f, 0.0f, 0.0f};
    world.registry().emplace<hbn::components::MeshLODGroupComponent>(group, lodGroup);

    world.registry().emplace<hbn::LocalTransform>(mesh);
    world.registry().emplace<hbn::Parent>(mesh, hbn::Parent{group});
    hbn::components::MeshLODComponent lod;
    lod.group = group;
    lod.lodMask = 0b111;
    world.registry().emplace<hbn::components::MeshLODComponent>(mesh, lod);
    world.registry().emplace<hbn::components::LODRange>(mesh);

    std::string error;
    REQUIRE(hbn::render::updateLocalToWorld(world.registry(), &error));
    CHECK(error.empty());

    const auto& reference =
        world.registry().get<hbn::components::LODGroupWorldReferencePoint>(group);
    CHECK(reference.value.x == doctest::Approx(11.0f));
    CHECK(reference.value.y == doctest::Approx(0.0f));
    CHECK(reference.value.z == doctest::Approx(0.0f));

    const auto& range = world.registry().get<hbn::components::LODRange>(mesh);
    CHECK(range.minDist == doctest::Approx(0.0f));
    CHECK(range.maxDist == doctest::Approx(30.0f));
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

TEST_CASE("ECS bridge packs per-entity material property overrides") {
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
    scene.materials.emplace_back();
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
    REQUIRE(source->items().size() == 1);
    CHECK(source->items()[0].instancePropertyMask == 0);

    world.registry().emplace<hbn::components::HDRPMaterialPropertyBaseColor>(
        entity,
        hbn::components::HDRPMaterialPropertyBaseColor{hbn::Vec4{0.25f, 0.5f, 0.75f, 1.0f}});
    world.registry().emplace<hbn::components::HDRPMaterialPropertyMetallic>(
        entity, hbn::components::HDRPMaterialPropertyMetallic{0.8f});
    REQUIRE(bridge.update(world, &error));
    REQUIRE(source->items().size() == 1);
    CHECK(source->items()[0].instancePropertyMask ==
          (hbg::ecs_render::kInstanceBaseColorPropertyMask |
           hbg::ecs_render::kInstanceMetallicPropertyMask));

    world.registry().remove<hbn::components::HDRPMaterialPropertyMetallic>(entity);
    REQUIRE(bridge.update(world, &error));
    REQUIRE(source->items().size() == 1);
    CHECK(source->items()[0].instancePropertyMask ==
          hbg::ecs_render::kInstanceBaseColorPropertyMask);

    world.registry().remove<hbn::components::HDRPMaterialPropertyBaseColor>(entity);
    REQUIRE(bridge.update(world, &error));
    REQUIRE(source->items().size() == 1);
    CHECK(source->items()[0].instancePropertyMask == 0);

    bridge.shutdown();
}

TEST_CASE("ECS bridge applies a camera layer culling mask") {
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
    scene.materials.emplace_back();
    scene.materialIds.push_back(1);

    hbn::World world;
    const entt::entity first = world.registry().create();
    const entt::entity second = world.registry().create();
    addRenderable(world, first);
    addRenderable(world, second);
    world.registry().get<hbn::components::RenderBounds>(first).value = submesh.bounds;
    world.registry().get<hbn::components::RenderBounds>(second).value = submesh.bounds;
    hbn::components::RenderFilterSettings firstFilter;
    firstFilter.layer = 0;
    hbn::components::RenderFilterSettings secondFilter;
    secondFilter.layer = 1;
    world.registry().emplace<hbn::components::RenderFilterSettings>(first, firstFilter);
    world.registry().emplace<hbn::components::RenderFilterSettings>(second, secondFilter);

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
    CHECK(source->items().size() == 2);

    bridge.setCameraCullingMask(1u << 1);
    REQUIRE(bridge.update(world, &error));
    REQUIRE(source->items().size() == 1);
    CHECK(source->items()[0].instanceCount == 1);

    bridge.setCameraCullingMask(0xffffffffU);
    REQUIRE(bridge.update(world, &error));
    CHECK(source->items().size() == 2);

    bridge.setCameraCullingMask(0);
    REQUIRE(bridge.update(world, &error));
    CHECK(source->items().empty());
    CHECK(bridge.stats().liveEntities == 2);

    bridge.shutdown();
}

TEST_CASE("ECS bridge draw source emits every mesh submesh") {
    hbg::render::RenderScene scene;
    hbg::asset::Mesh mesh;
    hbg::asset::SubMesh firstSubmesh;
    firstSubmesh.indexOffset = 0;
    firstSubmesh.indexCount = 3;
    firstSubmesh.bounds.min = hbn::Vec3{-1.0f, -1.0f, -1.0f};
    firstSubmesh.bounds.max = hbn::Vec3{1.0f, 1.0f, 1.0f};
    firstSubmesh.materialIndex = 0;
    hbg::asset::SubMesh secondSubmesh = firstSubmesh;
    secondSubmesh.indexOffset = 3;
    secondSubmesh.materialIndex = 1;
    mesh.submeshes.push_back(firstSubmesh);
    mesh.submeshes.push_back(secondSubmesh);
    mesh.indices = {0, 1, 2, 0, 2, 3};
    mesh.bounds = firstSubmesh.bounds;
    scene.meshes.push_back(std::move(mesh));
    scene.meshIds.push_back(1);
    scene.materials.emplace_back();
    scene.materials.emplace_back();
    scene.materialIds.push_back(1);
    scene.materialIds.push_back(2);

    hbn::World world;
    const entt::entity entity = world.registry().create();
    addRenderable(world, entity);
    world.registry().get<hbn::components::RenderBounds>(entity).value = firstSubmesh.bounds;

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
    REQUIRE(items.size() == 2);
    CHECK(items[0].subMeshIndex == 0);
    CHECK(items[0].materialIndex == 0);
    CHECK(items[0].indexOffset == 0);
    CHECK(items[0].indexCount == 3);
    CHECK_FALSE(items[0].transparent);
    CHECK(items[1].subMeshIndex == 1);
    CHECK(items[1].materialIndex == 1);
    CHECK(items[1].indexOffset == 3);
    CHECK(items[1].indexCount == 3);
    CHECK_FALSE(items[1].transparent);
    CHECK(items[0].batchKey != items[1].batchKey);
    CHECK(items[0].firstInstance == items[1].firstInstance);
    CHECK(items[0].instanceCount == 1);
    CHECK(items[1].instanceCount == 1);

    scene.materials[1].renderQueue = hbg::render::kRenderQueueTransparent;
    bridge.setRenderScene(&scene);
    const auto splitItems = source->items();
    REQUIRE(splitItems.size() == 2);
    CHECK_FALSE(splitItems[0].transparent);
    CHECK(splitItems[0].queueType == hbg::render::RenderQueueType::Opaque);
    CHECK(splitItems[1].transparent);
    CHECK(splitItems[1].queueType == hbg::render::RenderQueueType::Transparent);
    CHECK(splitItems[1].instanceCount == 1);

    bridge.shutdown();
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

TEST_CASE("ECS bridge emits skinned draw items with a resolved palette") {
    hbg::render::RenderScene scene;
    hbg::asset::Mesh mesh;
    mesh.hasSkin = true;
    hbg::asset::MeshVertex vertex;
    vertex.position = hbn::Vec3(0.0f, 0.0f, 0.0f);
    vertex.skinWeights = hbn::Vec4(1.0f, 0.0f, 0.0f, 0.0f);
    vertex.skinJoints = hbn::Vec4(0.0f, 0.0f, 0.0f, 0.0f);
    mesh.vertices.push_back(vertex);
    vertex.position = hbn::Vec3(1.0f, 0.0f, 0.0f);
    mesh.vertices.push_back(vertex);
    vertex.position = hbn::Vec3(0.0f, 1.0f, 0.0f);
    mesh.vertices.push_back(vertex);
    mesh.indices = {0, 1, 2};
    hbg::asset::SubMesh submesh;
    submesh.indexCount = 3;
    submesh.bounds.min = hbn::Vec3{-1.0f, -1.0f, -1.0f};
    submesh.bounds.max = hbn::Vec3{1.0f, 1.0f, 1.0f};
    mesh.submeshes.push_back(submesh);
    mesh.bounds = submesh.bounds;
    scene.meshes.push_back(std::move(mesh));
    scene.meshIds.push_back(1);
    scene.materials.emplace_back();
    scene.materialIds.push_back(1);

    hbn::World world;
    const hbn::PersistentId firstJointId =
        world.commands().create({}, [&](const entt::entity entity) {
            hbn::components::LocalToWorld transform;
            transform.value = hbn::Mat4::identity();
            transform.value.values[13] = 1.0f;
            world.registry().emplace<hbn::components::LocalToWorld>(entity, transform);
        });
    const hbn::PersistentId secondJointId =
        world.commands().create({}, [&](const entt::entity entity) {
            world.registry().emplace<hbn::components::LocalToWorld>(entity);
        });
    const hbn::PersistentId renderableId =
        world.commands().create({}, [&](const entt::entity entity) {
            addRenderable(world, entity);
            world.registry().get<hbn::components::RenderBounds>(entity).value = submesh.bounds;
            hbn::SkinBinding binding;
            binding.joints = {firstJointId, secondJointId};
            binding.inverseBindMatrices = {hbn::Mat4::identity(), hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
        });
    CHECK(renderableId.valid());
    world.commands().flush(world.registry());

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
    CHECK(items[0].skin != nullptr);
    REQUIRE(items[0].skin != nullptr);
    CHECK(items[0].skin->valid());
    CHECK(items[0].skin->boneCount == 2);
    CHECK(items[0].skin->matrices[0].values[13] == doctest::Approx(1.0f));
    CHECK(items[0].skin->matrices[1].values[13] == doctest::Approx(0.0f));
    CHECK_FALSE(items[0].persistentInstances);
    CHECK(items[0].forceSeparateBatch);
    CHECK(items[0].instanceCount == 1);
    CHECK(items[0].batchKey != 0);

    source->updateDeformation();
    const auto deformedItems = source->items();
    REQUIRE(deformedItems.size() == 1);
    CHECK(deformedItems[0].deformedVertexOffset != UINT32_MAX);
    CHECK(deformedItems[0].deformedVertexCount == 3);
    CHECK(deformedItems[0].skinInfluenceCount == 1);
    CHECK(deformedItems[0].skinBoneCount == 2);
    CHECK_FALSE(deformedItems[0].cpuSkinned);
    const std::uint32_t firstDeformedOffset = deformedItems[0].deformedVertexOffset;

    hbg::render::DeformationFrameView frame;
    REQUIRE(source->deformationFrame(frame));
    CHECK(frame.activeIndex < 2);
    CHECK_FALSE(frame.sourceVertices.empty());
    CHECK_FALSE(frame.skinMatrices.empty());
    CHECK(frame.cpuSkinning == false);

    source->updateDeformation();
    CHECK(source->items()[0].previousDeformedVertexOffset == firstDeformedOffset);
    CHECK(source->items()[0].previousDeformedVertexCount == 3);
    source->resetDeformationHistory();
    CHECK(source->items()[0].previousDeformedVertexOffset == UINT32_MAX);
    CHECK(source->items()[0].previousDeformedVertexCount == 0);

    bridge.shutdown();
}

TEST_CASE("ECS bridge emits morph-only draw items and uploads blend weights") {
    hbg::render::RenderScene scene;
    hbg::asset::Mesh mesh;
    hbg::asset::MeshVertex vertex;
    vertex.position = hbn::Vec3(0.0f, 0.0f, 0.0f);
    mesh.vertices.push_back(vertex);
    vertex.position = hbn::Vec3(1.0f, 0.0f, 0.0f);
    mesh.vertices.push_back(vertex);
    vertex.position = hbn::Vec3(0.0f, 1.0f, 0.0f);
    mesh.vertices.push_back(vertex);
    mesh.indices = {0, 1, 2};
    hbg::asset::MorphTarget target;
    target.positionDeltas.assign(3, hbn::Vec3(0.5f, 0.0f, 0.0f));
    mesh.morphTargets.push_back(std::move(target));
    mesh.morphWeights = {1.0f};
    hbg::asset::SubMesh submesh;
    submesh.indexCount = 3;
    submesh.bounds.min = hbn::Vec3{-1.0f, -1.0f, -1.0f};
    submesh.bounds.max = hbn::Vec3{1.0f, 1.0f, 1.0f};
    mesh.submeshes.push_back(submesh);
    mesh.bounds = submesh.bounds;
    scene.meshes.push_back(std::move(mesh));
    scene.meshIds.push_back(1);
    scene.materials.emplace_back();
    scene.materialIds.push_back(1);

    hbn::World world;
    const entt::entity entity = world.registry().create();
    addRenderable(world, entity);
    world.registry().get<hbn::components::RenderBounds>(entity).value = submesh.bounds;
    hbn::components::BlendShapeWeights weights;
    weights.count = 1;
    weights.values[0] = 0.25f;
    world.registry().emplace<hbn::components::BlendShapeWeights>(entity, weights);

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
    CHECK(items[0].skin == nullptr);
    CHECK(items[0].forceSeparateBatch);
    CHECK_FALSE(items[0].persistentInstances);
    CHECK(items[0].instanceCount == 1);

    source->updateDeformation();
    const auto deformedItems = source->items();
    REQUIRE(deformedItems.size() == 1);
    CHECK(deformedItems[0].deformedVertexOffset != UINT32_MAX);
    CHECK(deformedItems[0].deformedVertexCount == 3);
    CHECK(deformedItems[0].morphTargetCount == 1);
    CHECK(deformedItems[0].morphRangeOffset != UINT32_MAX);
    CHECK(deformedItems[0].morphWeightOffset != UINT32_MAX);

    hbg::render::DeformationFrameView frame;
    REQUIRE(source->deformationFrame(frame));
    REQUIRE(frame.morphWeights.size() >= 1);
    CHECK(frame.morphWeights[0] == doctest::Approx(0.25f));
    CHECK_FALSE(frame.morphDeltas.empty());

    hbg::render::Camera camera;
    camera.world = hbg::inverse(hbg::lookAtRH(
        hbn::Vec3(0.0f, 0.0f, 5.0f), hbn::Vec3(0.0f, 0.0f, 0.0f), hbn::Vec3(0.0f, 1.0f, 0.0f)));
    hbg::render::ViewState viewState;
    viewState.update(camera, 640, 360, 1.0f, false, false);
    source->prepare(viewState);
    CHECK_FALSE(source->commandPathActive());
    CHECK(source->commands().empty());

    bridge.shutdown();
}
