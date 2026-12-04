#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <hbn/editor/editor_asset_browser.hpp>
#include <hbn/editor/editor_asset_drop.hpp>
#include <hbn/editor/editor_command_stack.hpp>
#include <hbn/editor/editor_console.hpp>
#include <hbn/editor/editor_entity_ops.hpp>
#include <hbn/editor/editor_hierarchy.hpp>
#include <hbn/editor/editor_hlod_bake_panel.hpp>
#include <hbn/editor/editor_inspector.hpp>
#include <hbn/editor/editor_pack_panel.hpp>
#include <hbn/editor/editor_pie.hpp>
#include <hbn/editor/editor_prefab_panel.hpp>
#include <hbn/editor/editor_scene_snapshot.hpp>
#include <hbn/editor/editor_sprite_editor.hpp>
#include <hbn/editor/editor_vfx_asset.hpp>
#include <hbn/editor/editor_viewport.hpp>
#include <hbn/editor/sprite_default_assets.hpp>
#include <hbn/editor/sprite_editor_module.hpp>
#include <hbn/editor/sprite_sheet.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/scene/vfx_components.hpp>
#include <hbn/vfx/vfx_asset.hpp>
#include <hbn/world/world.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <string>

TEST_CASE("editor console keeps a bounded recent log") {
    hbn::editor::EditorConsole console(3);
    console.append(hbn::editor::EditorLogSeverity::Info, "one");
    console.append(hbn::editor::EditorLogSeverity::Warning, "two");
    console.append(hbn::editor::EditorLogSeverity::Error, "three");
    console.append(hbn::editor::EditorLogSeverity::Info, "four");

    CHECK(console.size() == 3);
    const auto entries = console.entries();
    REQUIRE(entries.size() == 3);
    CHECK(entries[0].text == "two");
    CHECK(entries[1].text == "three");
    CHECK(entries[2].text == "four");
}

TEST_CASE("editor console filters severity and splits compiler output") {
    hbn::editor::EditorConsole console;
    console.appendOutput("Build started\r\nwarning: sample\r\nerror: broken\r\n");
    console.setFilter(hbn::editor::EditorLogLevel::Error);

    const auto entries = console.entries();
    REQUIRE(entries.size() == 1);
    CHECK(entries[0].severity == hbn::editor::EditorLogSeverity::Error);
    CHECK(entries[0].text == "error: broken");
    CHECK(console.size() == 3);
}

TEST_CASE("editor console clears entries") {
    hbn::editor::EditorConsole console;
    console.append(hbn::editor::EditorLogSeverity::Error, "failure");
    console.clear();
    CHECK(console.size() == 0);
    CHECK(console.entries().empty());
}

#if defined(HBN_EDITOR_HAS_PARCEL)
TEST_CASE("editor prefab panel creates and instantiates a selection") {
    hbn::World world;
    const hbn::PersistentId root = world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::Name>(entity, hbn::Name{"PrefabRoot"});
        hbn::LocalTransform transform;
        transform.position = {1.0F, 2.0F, 3.0F};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
    });
    world.endFrame();
    const hbn::PersistentId child =
        world.commands().create(root, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::Name>(entity, hbn::Name{"PrefabChild"});
            world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            world.registry().emplace<hbn::Layer>(entity, hbn::Layer{2});
        });
    world.endFrame();
    auto& originalChildren = world.registry().get_or_emplace<hbn::Children>(world.lookup(root));
    originalChildren.value.push_back(world.lookup(child));

    hbn::editor::EditorPrefabPanel panel;
    std::string error;
    REQUIRE_MESSAGE(panel.createFromSelection(world, root, &error), error);
    CHECK(panel.hasPrefab());
    CHECK(panel.entityCount() == 2);

    hbn::PersistentId instanceRoot;
    REQUIRE_MESSAGE(panel.instantiate(world, root, {}, &error, &instanceRoot), error);
    CHECK(instanceRoot.valid());
    CHECK(world.registry().view<hbn::PrefabSource>().size() == 2);
    const entt::entity instance = world.lookup(instanceRoot);
    REQUIRE((instance != entt::null));
    CHECK(world.registry().get<hbn::Name>(instance).value == "PrefabRoot");
    const auto* children = world.registry().try_get<hbn::Children>(world.lookup(root));
    REQUIRE(children != nullptr);
    CHECK(children->value.size() == 2);
    CHECK(std::find(children->value.begin(), children->value.end(), instance) !=
          children->value.end());
    CHECK((world.lookup(child) != entt::null));

    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "hbn_editor_prefab_test.hbnprefab";
    REQUIRE_MESSAGE(panel.save(path.string(), &error), error);
    panel.clear();
    CHECK_FALSE(panel.hasPrefab());
    REQUIRE_MESSAGE(panel.load(path.string(), &error), error);
    CHECK(panel.hasPrefab());
    CHECK(panel.entityCount() == 2);

    REQUIRE_MESSAGE(panel.beginEdit(&error), error);
    CHECK(panel.editing());
    hbn::World* prefabWorld = panel.editWorld();
    REQUIRE(prefabWorld != nullptr);
    const hbn::PersistentId prefabRoot = panel.editRoot();
    REQUIRE(prefabRoot.valid());
    CHECK((prefabWorld->lookup(prefabRoot) != entt::null));
    entt::entity prefabChildEntity = entt::null;
    for (const entt::entity entity : prefabWorld->registry().view<hbn::Name>()) {
        if (prefabWorld->registry().get<hbn::Name>(entity).value == "PrefabChild") {
            prefabChildEntity = entity;
        }
    }
    REQUIRE((prefabChildEntity != entt::null));
    auto* prefabTransform = prefabWorld->registry().try_get<hbn::LocalTransform>(prefabChildEntity);
    REQUIRE(prefabTransform != nullptr);
    prefabTransform->position = {9.0F, 2.0F, 3.0F};
    REQUIRE_MESSAGE(panel.save(path.string(), &error), error);
    panel.endEdit();
    CHECK_FALSE(panel.editing());
    CHECK(panel.editWorld() == nullptr);

    hbn::editor::EditorPrefabPanel reloaded;
    REQUIRE_MESSAGE(reloaded.load(path.string(), &error), error);
    hbn::World editedTarget;
    hbn::PersistentId editedRoot;
    REQUIRE_MESSAGE(reloaded.instantiate(editedTarget, {}, {}, &error, &editedRoot), error);
    entt::entity editedChild = entt::null;
    for (const entt::entity entity : editedTarget.registry().view<hbn::Name>()) {
        if (editedTarget.registry().get<hbn::Name>(entity).value == "PrefabChild") {
            editedChild = entity;
        }
    }
    REQUIRE((editedChild != entt::null));
    const auto* editedTransform = editedTarget.registry().try_get<hbn::LocalTransform>(editedChild);
    REQUIRE(editedTransform != nullptr);
    CHECK(editedTransform->position.x == doctest::Approx(9.0F));

    std::error_code fsError;
    std::filesystem::remove(path, fsError);
}

TEST_CASE("editor prefab instance applies and reverts property overrides") {
    hbn::World world;
    const hbn::PersistentId root = world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::Name>(entity, hbn::Name{"PrefabRoot"});
        hbn::LocalTransform transform;
        transform.position = {1.0F, 2.0F, 3.0F};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
    });
    world.endFrame();
    const hbn::PersistentId child =
        world.commands().create(root, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::Name>(entity, hbn::Name{"PrefabChild"});
            world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            world.registry().emplace<hbn::Camera>(entity, hbn::Camera{});
        });
    world.endFrame();
    auto& children = world.registry().get_or_emplace<hbn::Children>(world.lookup(root));
    children.value.push_back(world.lookup(child));

    hbn::editor::EditorPrefabPanel panel;
    std::string error;
    REQUIRE_MESSAGE(panel.createFromSelection(world, root, &error), error);
    hbn::PersistentId instanceRoot;
    hbn::LocalTransform instanceTransform;
    instanceTransform.position = {5.0F, 6.0F, 7.0F};
    REQUIRE_MESSAGE(panel.instantiate(world, {}, instanceTransform, &error, &instanceRoot), error);

    entt::entity instanceChild = entt::null;
    for (const auto [entity, source] : world.registry().view<const hbn::PrefabSource>().each()) {
        if (!source.root && source.sourceId == hbn::PersistentId(child.value)) {
            instanceChild = entity;
        }
    }
    REQUIRE((instanceChild != entt::null));
    world.registry().get<hbn::Name>(world.lookup(instanceRoot)).value = "RootChanged";
    world.registry().get<hbn::Name>(instanceChild).value = "ChildChanged";
    world.registry().get<hbn::LocalTransform>(instanceChild).position = {4.0F, 0.0F, 0.0F};
    world.registry().remove<hbn::Camera>(instanceChild);
    world.registry().emplace<hbn::AudioListener>(instanceChild, hbn::AudioListener{});

    hbn::scene::PrefabOverrideStats stats;
    REQUIRE_MESSAGE(panel.revertInstanceOverrides(world, instanceRoot, &stats, &error), error);
    CHECK(stats.addedComponents >= 1);
    CHECK(stats.removedComponents >= 1);
    CHECK(world.registry().get<hbn::Name>(instanceChild).value == "PrefabChild");
    REQUIRE((world.registry().try_get<hbn::Camera>(instanceChild) != nullptr));
    CHECK((world.registry().try_get<hbn::AudioListener>(instanceChild) == nullptr));

    world.registry().get<hbn::Name>(world.lookup(instanceRoot)).value = "RootChanged";
    world.registry().get<hbn::Name>(instanceChild).value = "ChildChanged";
    world.registry().get<hbn::LocalTransform>(instanceChild).position = {4.0F, 0.0F, 0.0F};
    world.registry().remove<hbn::Camera>(instanceChild);
    world.registry().emplace<hbn::AudioListener>(instanceChild, hbn::AudioListener{});
    REQUIRE_MESSAGE(panel.applyInstanceOverrides(world, instanceRoot, &stats, &error), error);
    CHECK(stats.entities == 2);
    CHECK(stats.components > 0);
    CHECK(stats.addedComponents >= 1);
    CHECK(stats.removedComponents >= 1);

    REQUIRE_MESSAGE(panel.beginEdit(&error), error);
    hbn::World* prefabWorld = panel.editWorld();
    REQUIRE(prefabWorld != nullptr);
    const entt::entity prefabRootEntity = prefabWorld->lookup(panel.editRoot());
    REQUIRE((prefabRootEntity != entt::null));
    CHECK(prefabWorld->registry().get<hbn::Name>(prefabRootEntity).value == "RootChanged");
    const auto* prefabRootTransform =
        prefabWorld->registry().try_get<hbn::LocalTransform>(prefabRootEntity);
    REQUIRE(prefabRootTransform != nullptr);
    CHECK(prefabRootTransform->position.x == doctest::Approx(1.0F));
    entt::entity prefabChildEntity = entt::null;
    for (const entt::entity entity : prefabWorld->registry().view<hbn::Name>()) {
        if (prefabWorld->registry().get<hbn::Name>(entity).value == "ChildChanged") {
            prefabChildEntity = entity;
        }
    }
    REQUIRE((prefabChildEntity != entt::null));
    const auto* prefabChildTransform =
        prefabWorld->registry().try_get<hbn::LocalTransform>(prefabChildEntity);
    REQUIRE(prefabChildTransform != nullptr);
    CHECK(prefabChildTransform->position.x == doctest::Approx(4.0F));
    CHECK((prefabWorld->registry().try_get<hbn::Camera>(prefabChildEntity) == nullptr));
    CHECK((prefabWorld->registry().try_get<hbn::AudioListener>(prefabChildEntity) != nullptr));
    panel.endEdit();

    world.registry().get<hbn::Name>(instanceChild).value = "ChildAgain";
    world.registry().get<hbn::LocalTransform>(instanceChild).position = {8.0F, 0.0F, 0.0F};
    REQUIRE_MESSAGE(panel.revertInstanceOverrides(world, instanceRoot, &stats, &error), error);
    CHECK(stats.entities == 2);
    CHECK(world.registry().get<hbn::Name>(instanceChild).value == "ChildChanged");
    CHECK(world.registry().get<hbn::LocalTransform>(instanceChild).position.x ==
          doctest::Approx(4.0F));
    CHECK((world.registry().try_get<hbn::Camera>(instanceChild) == nullptr));
    CHECK((world.registry().try_get<hbn::AudioListener>(instanceChild) != nullptr));
    const auto* instanceRootTransform =
        world.registry().try_get<hbn::LocalTransform>(world.lookup(instanceRoot));
    REQUIRE(instanceRootTransform != nullptr);
    CHECK(instanceRootTransform->position.x == doctest::Approx(5.0F));
}

TEST_CASE("editor inspector edits mesh renderer settings") {
    hbn::World world;
    const hbn::PersistentId entityId = world.commands().create();
    world.endFrame();

    hbn::editor::EditorInspector inspector(world);
    hbn::editor::EditorMeshRendererSettings settings;
    REQUIRE(inspector.readMeshRenderer(entityId, settings));
    CHECK_FALSE(settings.present);

    settings.mesh.bytes[0] = 0x71;
    settings.castShadows = false;
    settings.receiveShadows = false;
    settings.sortingLayer = 3;
    settings.sortingOrder = -2;
    settings.lightLayerMask = 0x00ffU;
    std::string error;
    REQUIRE_MESSAGE(inspector.applyMeshRenderer(entityId, settings, &error), error);
    const entt::entity entity = world.lookup(entityId);
    REQUIRE((entity != entt::null));
    auto* renderer = world.registry().try_get<hbn::MeshRenderer>(entity);
    REQUIRE(renderer != nullptr);
    CHECK(renderer->mesh == settings.mesh);
    CHECK_FALSE(renderer->castShadows);
    CHECK_FALSE(renderer->receiveShadows);
    CHECK(renderer->sortingLayer == 3);
    CHECK(renderer->sortingOrder == -2);
    CHECK(renderer->lightLayerMask == 0x00ffU);

    hbn::asset::AssetGuid materialGuid;
    materialGuid.bytes[0] = 0x33;
    settings.materials = {materialGuid};
    settings.submeshMaterials = {0};
    settings.mesh.bytes[1] = 0x72;
    settings.castShadows = true;
    REQUIRE_MESSAGE(inspector.applyMeshRenderer(entityId, settings, &error), error);
    renderer = world.registry().try_get<hbn::MeshRenderer>(entity);
    REQUIRE(renderer != nullptr);
    CHECK(renderer->mesh == settings.mesh);
    CHECK(renderer->castShadows);
    REQUIRE(renderer->materials.size() == 1);
    CHECK(renderer->materials.front() == materialGuid);
    REQUIRE(renderer->submeshMaterials.size() == 1);
    CHECK(renderer->submeshMaterials.front() == 0);

    hbn::editor::EditorMeshRendererSettings read;
    REQUIRE(inspector.readMeshRenderer(entityId, read));
    CHECK(read.present);
    CHECK(read.mesh == settings.mesh);
    REQUIRE(read.materials.size() == 1);
    CHECK(read.materials.front() == materialGuid);
    REQUIRE(read.submeshMaterials.size() == 1);
    CHECK(read.submeshMaterials.front() == 0);

    settings.mesh = {};
    REQUIRE_MESSAGE(inspector.applyMeshRenderer(entityId, settings, &error), error);
    CHECK((world.registry().try_get<hbn::MeshRenderer>(entity) == nullptr));
}

TEST_CASE("editor inspector edits sprite renderer settings") {
    hbn::World world;
    const hbn::PersistentId entityId = world.commands().create();
    world.endFrame();

    hbn::editor::EditorInspector inspector(world);
    hbn::editor::EditorSpriteRendererSettings settings;
    REQUIRE(inspector.readSpriteRenderer(entityId, settings));
    CHECK_FALSE(settings.present);

    settings.sprite.bytes[0] = 0x21;
    settings.color = hbn::Vec4{0.5F, 0.25F, 0.75F, 1.0F};
    settings.flipX = true;
    settings.flipY = true;
    settings.alphaClip = true;
    settings.alphaCutoff = 0.25F;
    settings.sortingLayer = 5;
    settings.sortingOrder = -4;
    settings.rendererPriority = 8;
    settings.lightLayerMask = 0x00ffU;
    settings.castShadows = true;
    settings.receiveShadows = true;
    settings.size = hbn::Vec2{4.0F, 2.5F};
    settings.drawMode = hbn::SpriteDrawMode::Sliced;
    settings.tileMode = hbn::SpriteTileMode::Adaptive;
    settings.sortPoint = hbn::SpriteSortPoint::Pivot;
    settings.maskInteraction = hbn::SpriteMaskInteraction::VisibleInside;
    std::string error;
    REQUIRE_MESSAGE(inspector.applySpriteRenderer(entityId, settings, &error), error);
    const entt::entity entity = world.lookup(entityId);
    REQUIRE((entity != entt::null));
    const auto* renderer = world.registry().try_get<hbn::SpriteRenderer>(entity);
    REQUIRE(renderer != nullptr);
    CHECK(renderer->sprite == settings.sprite);
    CHECK(renderer->color == settings.color);
    CHECK(renderer->flipX);
    CHECK(renderer->flipY);
    CHECK(renderer->alphaClip);
    CHECK(renderer->alphaCutoff == doctest::Approx(0.25F));
    CHECK(renderer->sortingLayer == 5);
    CHECK(renderer->sortingOrder == -4);
    CHECK(renderer->rendererPriority == 8);
    CHECK(renderer->lightLayerMask == 0x00ffU);
    CHECK(renderer->castShadows);
    CHECK(renderer->receiveShadows);
    CHECK(renderer->size == (hbn::Vec2{4.0F, 2.5F}));
    CHECK(renderer->drawMode == hbn::SpriteDrawMode::Sliced);
    CHECK(renderer->tileMode == hbn::SpriteTileMode::Adaptive);
    CHECK(renderer->sortPoint == hbn::SpriteSortPoint::Pivot);
    CHECK(renderer->maskInteraction == hbn::SpriteMaskInteraction::VisibleInside);

    hbn::editor::EditorSpriteRendererSettings read;
    REQUIRE(inspector.readSpriteRenderer(entityId, read));
    CHECK(read.present);
    CHECK(read.sprite == settings.sprite);
    CHECK(read.color == settings.color);
    CHECK(read.sortingLayer == 5);
    CHECK(read.sortingOrder == -4);
    CHECK(read.size == settings.size);
    CHECK(read.drawMode == hbn::SpriteDrawMode::Sliced);
    CHECK(read.tileMode == hbn::SpriteTileMode::Adaptive);
    CHECK(read.sortPoint == hbn::SpriteSortPoint::Pivot);
    CHECK(read.maskInteraction == hbn::SpriteMaskInteraction::VisibleInside);

    hbn::editor::EditorSpriteMaskSettings mask;
    REQUIRE(inspector.readSpriteMask(entityId, mask));
    CHECK_FALSE(mask.present);
    mask.sprite = settings.sprite;
    mask.alphaCutoff = 0.375F;
    mask.frontRange = 3;
    mask.backRange = 2;
    mask.enabled = false;
    mask.present = true;
    REQUIRE_MESSAGE(inspector.applySpriteMask(entityId, mask, &error), error);
    const auto* savedMask = world.registry().try_get<hbn::SpriteMask>(entity);
    REQUIRE(savedMask != nullptr);
    CHECK(savedMask->sprite == mask.sprite);
    CHECK(savedMask->alphaCutoff == doctest::Approx(0.375F));
    CHECK(savedMask->frontRange == 3);
    CHECK(savedMask->backRange == 2);
    CHECK_FALSE(savedMask->enabled);
    hbn::editor::EditorSpriteMaskSettings readMask;
    REQUIRE(inspector.readSpriteMask(entityId, readMask));
    CHECK(readMask.present);
    CHECK(readMask.sprite == mask.sprite);
    CHECK(readMask.alphaCutoff == doctest::Approx(0.375F));

    mask.present = false;
    REQUIRE_MESSAGE(inspector.applySpriteMask(entityId, mask, &error), error);
    CHECK(world.registry().try_get<hbn::SpriteMask>(entity) == nullptr);

    settings.sprite = {};
    REQUIRE_MESSAGE(inspector.applySpriteRenderer(entityId, settings, &error), error);
    CHECK((world.registry().try_get<hbn::SpriteRenderer>(entity) == nullptr));
}

TEST_CASE("editor inspector edits camera and light settings") {
    hbn::World world;
    const hbn::PersistentId entityId = world.commands().create();
    world.endFrame();
    hbn::editor::EditorInspector inspector(world);

    hbn::editor::EditorCameraSettings camera;
    REQUIRE(inspector.readCamera(entityId, camera));
    CHECK_FALSE(camera.present);
    camera.present = true;
    camera.projection = hbn::CameraProjection::Orthographic;
    camera.yfovDegrees = 55.0F;
    camera.nearClip = 0.25F;
    camera.farClip = 250.0F;
    camera.xmag = 2.0F;
    camera.ymag = 3.0F;
    camera.clearColor = {0.1F, 0.2F, 0.3F, 0.4F};
    camera.cullingMask = 0x00ff00ffU;
    camera.priority = 7;
    std::string error;
    REQUIRE_MESSAGE(inspector.applyCamera(entityId, camera, &error), error);
    const entt::entity entity = world.lookup(entityId);
    REQUIRE((entity != entt::null));
    const auto* appliedCamera = world.registry().try_get<hbn::Camera>(entity);
    REQUIRE(appliedCamera != nullptr);
    CHECK(appliedCamera->projection == hbn::CameraProjection::Orthographic);
    CHECK(appliedCamera->yfov == doctest::Approx(55.0F * 3.14159265358979323846F / 180.0F));
    CHECK(appliedCamera->nearClip == doctest::Approx(0.25F));
    CHECK(appliedCamera->farClip == doctest::Approx(250.0F));
    CHECK(appliedCamera->xmag == doctest::Approx(2.0F));
    CHECK(appliedCamera->ymag == doctest::Approx(3.0F));
    CHECK(appliedCamera->clearColor.x == doctest::Approx(0.1F));
    CHECK(appliedCamera->cullingMask == 0x00ff00ffU);
    CHECK(appliedCamera->priority == 7);

    hbn::editor::EditorCameraSettings readCamera;
    REQUIRE(inspector.readCamera(entityId, readCamera));
    CHECK(readCamera.present);
    CHECK(readCamera.yfovDegrees == doctest::Approx(55.0F));
    camera.present = false;
    REQUIRE_MESSAGE(inspector.applyCamera(entityId, camera, &error), error);
    CHECK((world.registry().try_get<hbn::Camera>(entity) == nullptr));

    hbn::editor::EditorLightSettings light;
    REQUIRE(inspector.readLight(entityId, light));
    CHECK_FALSE(light.present);
    light.present = true;
    light.type = hbn::LightType::Spot;
    light.color = {0.8F, 0.7F, 0.6F};
    light.intensity = 4.0F;
    light.range = 12.0F;
    light.innerConeDegrees = 20.0F;
    light.outerConeDegrees = 50.0F;
    light.castShadows = true;
    light.lightLayerMask = 0x00ffU;
    REQUIRE_MESSAGE(inspector.applyLight(entityId, light, &error), error);
    const auto* appliedLight = world.registry().try_get<hbn::Light>(entity);
    REQUIRE(appliedLight != nullptr);
    CHECK(appliedLight->type == hbn::LightType::Spot);
    CHECK(appliedLight->color.x == doctest::Approx(0.8F));
    CHECK(appliedLight->intensity == doctest::Approx(4.0F));
    CHECK(appliedLight->range == doctest::Approx(12.0F));
    CHECK(appliedLight->outerConeAngle ==
          doctest::Approx(50.0F * 3.14159265358979323846F / 180.0F));
    CHECK(appliedLight->castShadows);
    CHECK(appliedLight->lightLayerMask == 0x00ffU);

    hbn::editor::EditorLightSettings readLight;
    REQUIRE(inspector.readLight(entityId, readLight));
    CHECK(readLight.present);
    CHECK(readLight.type == hbn::LightType::Spot);
    CHECK(readLight.outerConeDegrees == doctest::Approx(50.0F));
    light.present = false;
    REQUIRE_MESSAGE(inspector.applyLight(entityId, light, &error), error);
    CHECK((world.registry().try_get<hbn::Light>(entity) == nullptr));
}

TEST_CASE("editor inspector edits planar light settings") {
    hbn::World world;
    const hbn::PersistentId entityId = world.commands().create();
    world.endFrame();
    hbn::editor::EditorInspector inspector(world);
    std::string error;
    const entt::entity entity = world.lookup(entityId);
    REQUIRE((entity != entt::null));

    hbn::editor::EditorPlanarLightSettings light;
    REQUIRE(inspector.readPlanarLight(entityId, light));
    CHECK_FALSE(light.present);
    light.present = true;
    light.shape = hbn::PlanarLightShape::Freeform;
    light.color = {0.8F, 0.7F, 0.6F, 1.0F};
    light.intensity = 3.0F;
    light.shapePath = {{-1.0F, 0.0F}, {0.0F, 1.0F}};
    light.targetSortingLayers = {3, 5};
    light.lightLayerMask = 0x00ffU;
    light.overlapOperation = hbn::PlanarLightOverlapOperation::AlphaBlend;
    REQUIRE_MESSAGE(inspector.applyPlanarLight(entityId, light, &error), error);
    const auto* appliedLight = world.registry().try_get<hbn::PlanarLight>(entity);
    REQUIRE(appliedLight != nullptr);
    CHECK(appliedLight->shape == hbn::PlanarLightShape::Freeform);
    CHECK(appliedLight->shapePath.size() == 2);
    CHECK(appliedLight->targetSortingLayerCount == 2);
    CHECK(appliedLight->targetSortingLayers[1] == 5);
    CHECK(appliedLight->overlapOperation == hbn::PlanarLightOverlapOperation::AlphaBlend);
    hbn::editor::EditorPlanarLightSettings readLight;
    REQUIRE(inspector.readPlanarLight(entityId, readLight));
    CHECK(readLight.present);
    CHECK(readLight.targetSortingLayers.size() == 2);
    light.present = false;
    REQUIRE_MESSAGE(inspector.applyPlanarLight(entityId, light, &error), error);
    CHECK((world.registry().try_get<hbn::PlanarLight>(entity) == nullptr));

    hbn::editor::EditorPlanarShadowCasterSettings caster;
    caster.present = true;
    caster.shapePath = {{0.0F, 0.0F}, {1.0F, 0.0F}};
    caster.targetSortingLayers = {4};
    caster.alphaCutoff = 0.2F;
    caster.castsShadows = false;
    REQUIRE_MESSAGE(inspector.applyPlanarShadowCaster(entityId, caster, &error), error);
    const auto* appliedCaster = world.registry().try_get<hbn::PlanarShadowCaster>(entity);
    REQUIRE(appliedCaster != nullptr);
    CHECK(appliedCaster->shapePath.size() == 2);
    CHECK(appliedCaster->targetSortingLayerCount == 1);
    CHECK_FALSE(appliedCaster->castsShadows);
    caster.present = false;
    REQUIRE_MESSAGE(inspector.applyPlanarShadowCaster(entityId, caster, &error), error);
    CHECK((world.registry().try_get<hbn::PlanarShadowCaster>(entity) == nullptr));

    hbn::editor::EditorPlanarStylesSettings styles;
    styles.present = true;
    styles.styles[0].blendMode = hbn::PlanarLightBlendMode::Multiply;
    styles.styles[1].maskChannel = hbn::PlanarLightMaskChannel::G;
    REQUIRE_MESSAGE(inspector.applyPlanarStyles(entityId, styles, &error), error);
    const auto* appliedStyles = world.registry().try_get<hbn::PlanarLightSettings>(entity);
    REQUIRE(appliedStyles != nullptr);
    CHECK(appliedStyles->styles[0].blendMode == hbn::PlanarLightBlendMode::Multiply);
    CHECK(appliedStyles->styles[1].maskChannel == hbn::PlanarLightMaskChannel::G);
    styles.present = false;
    REQUIRE_MESSAGE(inspector.applyPlanarStyles(entityId, styles, &error), error);
    CHECK((world.registry().try_get<hbn::PlanarLightSettings>(entity) == nullptr));
}

TEST_CASE("editor inspector edits audio source settings") {
    hbn::World world;
    const hbn::PersistentId entityId = world.commands().create();
    world.endFrame();
    hbn::editor::EditorInspector inspector(world);

    hbn::editor::EditorAudioSourceSettings source;
    REQUIRE(inspector.readAudioSource(entityId, source));
    CHECK_FALSE(source.present);
    source.present = true;
    source.clip.bytes[0] = 0x71;
    source.bus = hbn::AudioBus::Music;
    source.priority = 2;
    source.volume = 0.5F;
    source.pitch = 1.25F;
    source.loop = true;
    source.playOnAwake = false;
    source.spatial = false;
    source.minDistance = 2.0F;
    source.maxDistance = 20.0F;
    source.rolloff = hbn::AudioRolloffMode::Linear;
    std::string error;
    REQUIRE_MESSAGE(inspector.applyAudioSource(entityId, source, &error), error);
    const entt::entity entity = world.lookup(entityId);
    REQUIRE((entity != entt::null));
    const auto* component = world.registry().try_get<hbn::AudioSource>(entity);
    REQUIRE(component != nullptr);
    CHECK(component->clip == source.clip);
    CHECK(component->bus == hbn::AudioBus::Music);
    CHECK(component->priority == 2);
    CHECK(component->volume == doctest::Approx(0.5F));
    CHECK(component->pitch == doctest::Approx(1.25F));
    CHECK(component->loop);
    CHECK_FALSE(component->playOnAwake);
    CHECK_FALSE(component->spatial);
    CHECK(component->minDistance == doctest::Approx(2.0F));
    CHECK(component->maxDistance == doctest::Approx(20.0F));
    CHECK(component->rolloff == hbn::AudioRolloffMode::Linear);

    hbn::editor::EditorAudioSourceSettings read;
    REQUIRE(inspector.readAudioSource(entityId, read));
    CHECK(read.present);
    CHECK(read.clip == source.clip);
    CHECK(read.rolloff == hbn::AudioRolloffMode::Linear);
    source.present = false;
    REQUIRE_MESSAGE(inspector.applyAudioSource(entityId, source, &error), error);
    CHECK((world.registry().try_get<hbn::AudioSource>(entity) == nullptr));
}

TEST_CASE("editor inspector edits video player settings") {
    hbn::World world;
    const hbn::PersistentId entityId = world.commands().create();
    world.endFrame();
    hbn::editor::EditorInspector inspector(world);

    hbn::editor::EditorVideoPlayerSettings player;
    REQUIRE(inspector.readVideoPlayer(entityId, player));
    CHECK_FALSE(player.present);
    player.present = true;
    player.clip.bytes[0] = 0x71;
    player.assetPath = "video/clip.webm";
    player.subtitlePath = "video/clip.vtt";
    player.playOnAwake = false;
    player.paused = true;
    player.loop = true;
    player.muted = true;
    player.muteEmbeddedAudio = true;
    player.volume = 0.5F;
    player.playbackSpeed = 1.25F;
    player.renderMode = hbn::VideoRenderMode::Fullscreen;
    player.aspectMode = hbn::VideoAspectMode::Cover;
    player.surfaceSize = {16.0F, 9.0F};
    player.doubleSided = true;
    player.receiveScenePostProcess = false;
    player.subtitlesEnabled = false;
    player.sortingLayer = 2;
    player.sortingOrder = 3;
    player.rendererPriority = 4;
    std::string error;
    REQUIRE_MESSAGE(inspector.applyVideoPlayer(entityId, player, &error), error);
    const entt::entity entity = world.lookup(entityId);
    REQUIRE((entity != entt::null));
    auto* component = world.registry().try_get<hbn::VideoPlayer>(entity);
    REQUIRE(component != nullptr);
    CHECK(component->clip == player.clip);
    CHECK(component->assetPath == "video/clip.webm");
    CHECK(component->subtitlePath == "video/clip.vtt");
    CHECK_FALSE(component->playOnAwake);
    CHECK(component->paused);
    CHECK(component->loop);
    CHECK(component->muted);
    CHECK(component->muteEmbeddedAudio);
    CHECK(component->volume == doctest::Approx(0.5F));
    CHECK(component->playbackSpeed == doctest::Approx(1.25F));
    CHECK(component->renderMode == hbn::VideoRenderMode::Fullscreen);
    CHECK(component->aspectMode == hbn::VideoAspectMode::Cover);
    CHECK(component->surfaceSize.x == doctest::Approx(16.0F));
    CHECK(component->surfaceSize.y == doctest::Approx(9.0F));
    CHECK(component->doubleSided);
    CHECK_FALSE(component->receiveScenePostProcess);
    CHECK_FALSE(component->subtitlesEnabled);
    CHECK(component->sortingLayer == 2);
    CHECK(component->sortingOrder == 3);
    CHECK(component->rendererPriority == 4);

    component->restartRequested = true;
    component->seekRequested = true;
    component->seekTime = 2.5;
    hbn::editor::EditorVideoPlayerSettings read;
    REQUIRE(inspector.readVideoPlayer(entityId, read));
    CHECK(read.present);
    CHECK(read.assetPath == "video/clip.webm");
    CHECK(read.aspectMode == hbn::VideoAspectMode::Cover);
    CHECK(read.sortingOrder == 3);
    read.volume = 0.75F;
    REQUIRE_MESSAGE(inspector.applyVideoPlayer(entityId, read, &error), error);
    const auto* updated = world.registry().try_get<hbn::VideoPlayer>(entity);
    REQUIRE(updated != nullptr);
    CHECK(updated->volume == doctest::Approx(0.75F));
    CHECK(updated->restartRequested);
    CHECK(updated->seekRequested);
    CHECK(updated->seekTime == doctest::Approx(2.5));

    player.present = false;
    REQUIRE_MESSAGE(inspector.applyVideoPlayer(entityId, player, &error), error);
    CHECK((world.registry().try_get<hbn::VideoPlayer>(entity) == nullptr));
}

TEST_CASE("editor inspector rejects invalid video player values") {
    hbn::World world;
    const hbn::PersistentId entityId = world.commands().create();
    world.endFrame();
    hbn::editor::EditorInspector inspector(world);

    hbn::editor::EditorVideoPlayerSettings player;
    player.present = true;
    std::string error;
    player.volume = -1.0F;
    CHECK_FALSE(inspector.applyVideoPlayer(entityId, player, &error));
    CHECK_FALSE(error.empty());
    player.volume = 1.0F;
    player.playbackSpeed = 0.0F;
    CHECK_FALSE(inspector.applyVideoPlayer(entityId, player, &error));
    player.playbackSpeed = 1.0F;
    player.surfaceSize = {0.0F, 1.0F};
    CHECK_FALSE(inspector.applyVideoPlayer(entityId, player, &error));
}

TEST_CASE("editor inspector edits decal settings") {
    hbn::World world;
    const hbn::PersistentId entityId = world.commands().create();
    world.endFrame();
    hbn::editor::EditorInspector inspector(world);

    hbn::editor::EditorDecalSettings decal;
    REQUIRE(inspector.readDecal(entityId, decal));
    CHECK_FALSE(decal.present);
    decal.present = true;
    decal.albedo.bytes[0] = 0x71;
    decal.position = {1.0F, 2.0F, 3.0F};
    decal.rotation = {4.0F, 5.0F, 6.0F};
    decal.size = {2.0F, 3.0F, 4.0F};
    decal.baseColor = {0.1F, 0.2F, 0.3F, 0.4F};
    decal.opacity = 0.75F;
    decal.layerMask = 0x03U;
    decal.channelMask = 0x05U;
    decal.enabled = false;
    std::string error;
    REQUIRE_MESSAGE(inspector.applyDecal(entityId, decal, &error), error);
    const entt::entity entity = world.lookup(entityId);
    REQUIRE((entity != entt::null));
    const auto* component = world.registry().try_get<hbn::Decal>(entity);
    REQUIRE(component != nullptr);
    CHECK(component->albedo == decal.albedo);
    CHECK(component->position.y == doctest::Approx(2.0F));
    CHECK(component->size.z == doctest::Approx(4.0F));
    CHECK(component->baseColor.w == doctest::Approx(0.4F));
    CHECK(component->opacity == doctest::Approx(0.75F));
    CHECK(component->layerMask == 0x03U);
    CHECK(component->channelMask == 0x05U);
    CHECK_FALSE(component->enabled);

    hbn::editor::EditorDecalSettings read;
    REQUIRE(inspector.readDecal(entityId, read));
    CHECK(read.present);
    CHECK(read.albedo == decal.albedo);
    CHECK(read.size.x == doctest::Approx(2.0F));
    decal.present = false;
    REQUIRE_MESSAGE(inspector.applyDecal(entityId, decal, &error), error);
    CHECK((world.registry().try_get<hbn::Decal>(entity) == nullptr));
}

TEST_CASE("editor inspector edits reflection probe settings") {
    hbn::World world;
    const hbn::PersistentId entityId = world.commands().create();
    world.endFrame();
    hbn::editor::EditorInspector inspector(world);

    hbn::editor::EditorReflectionProbeSettings probe;
    REQUIRE(inspector.readReflectionProbe(entityId, probe));
    CHECK_FALSE(probe.present);
    probe.present = true;
    probe.image.bytes[0] = 0x71;
    probe.position = {1.0F, 2.0F, 3.0F};
    probe.rotation = {4.0F, 5.0F, 6.0F};
    probe.boxExtents = {2.0F, 3.0F, 4.0F};
    probe.blendDistance = 0.25F;
    probe.intensity = 1.5F;
    probe.enabled = false;
    std::string error;
    REQUIRE_MESSAGE(inspector.applyReflectionProbe(entityId, probe, &error), error);
    const entt::entity entity = world.lookup(entityId);
    REQUIRE((entity != entt::null));
    const auto* component = world.registry().try_get<hbn::ReflectionProbe>(entity);
    REQUIRE(component != nullptr);
    CHECK(component->image == probe.image);
    CHECK(component->position.y == doctest::Approx(2.0F));
    CHECK(component->boxExtents.z == doctest::Approx(4.0F));
    CHECK(component->blendDistance == doctest::Approx(0.25F));
    CHECK(component->intensity == doctest::Approx(1.5F));
    CHECK_FALSE(component->enabled);

    hbn::editor::EditorReflectionProbeSettings read;
    REQUIRE(inspector.readReflectionProbe(entityId, read));
    CHECK(read.present);
    CHECK(read.image == probe.image);
    CHECK(read.boxExtents.x == doctest::Approx(2.0F));
    probe.present = false;
    REQUIRE_MESSAGE(inspector.applyReflectionProbe(entityId, probe, &error), error);
    CHECK((world.registry().try_get<hbn::ReflectionProbe>(entity) == nullptr));
}

TEST_CASE("editor inspector edits local fog settings") {
    hbn::World world;
    const hbn::PersistentId entityId = world.commands().create();
    world.endFrame();
    hbn::editor::EditorInspector inspector(world);

    hbn::editor::EditorLocalFogSettings fog;
    REQUIRE(inspector.readLocalFog(entityId, fog));
    CHECK_FALSE(fog.present);
    fog.present = true;
    fog.shape = hbn::LocalFogShape::Sphere;
    fog.falloff = hbn::LocalFogFalloff::Exponential;
    fog.center = {1.0F, 2.0F, 3.0F};
    fog.rotation = {4.0F, 5.0F, 6.0F};
    fog.size = {2.0F, 3.0F, 4.0F};
    fog.albedo = {0.8F, 0.7F, 0.6F};
    fog.meanFreePath = 12.0F;
    fog.anisotropy = 0.25F;
    fog.distanceFadeStart = 5.0F;
    fog.distanceFadeEnd = 50.0F;
    fog.mask.bytes[0] = 0x71;
    fog.maskIntensity = 0.5F;
    fog.enabled = false;
    std::string error;
    REQUIRE_MESSAGE(inspector.applyLocalFog(entityId, fog, &error), error);
    const entt::entity entity = world.lookup(entityId);
    REQUIRE((entity != entt::null));
    const auto* component = world.registry().try_get<hbn::LocalFogVolume>(entity);
    REQUIRE(component != nullptr);
    CHECK(component->shape == hbn::LocalFogShape::Sphere);
    CHECK(component->falloff == hbn::LocalFogFalloff::Exponential);
    CHECK(component->center.y == doctest::Approx(2.0F));
    CHECK(component->size.z == doctest::Approx(4.0F));
    CHECK(component->albedo.x == doctest::Approx(0.8F));
    CHECK(component->meanFreePath == doctest::Approx(12.0F));
    CHECK(component->anisotropy == doctest::Approx(0.25F));
    CHECK(component->distanceFadeEnd == doctest::Approx(50.0F));
    CHECK(component->mask == fog.mask);
    CHECK(component->maskIntensity == doctest::Approx(0.5F));
    CHECK_FALSE(component->enabled);

    hbn::editor::EditorLocalFogSettings read;
    REQUIRE(inspector.readLocalFog(entityId, read));
    CHECK(read.present);
    CHECK(read.shape == hbn::LocalFogShape::Sphere);
    CHECK(read.size.x == doctest::Approx(2.0F));
    fog.present = false;
    REQUIRE_MESSAGE(inspector.applyLocalFog(entityId, fog, &error), error);
    CHECK((world.registry().try_get<hbn::LocalFogVolume>(entity) == nullptr));
}

TEST_CASE("editor inspector edits physics settings") {
    hbn::World world;
    const hbn::PersistentId entityId = world.commands().create();
    world.endFrame();
    hbn::editor::EditorInspector inspector(world);

    hbn::editor::EditorRigidBodySettings body;
    REQUIRE(inspector.readRigidBody(entityId, body));
    CHECK_FALSE(body.present);
    body.present = true;
    body.motionType = hbn::MotionType::Kinematic;
    body.mass = 2.5F;
    body.drag = 0.25F;
    body.angularDrag = 0.1F;
    body.useGravity = false;
    body.constraints = 3;
    body.interpolation = hbn::RigidBodyInterpolation::Interpolate;
    std::string error;
    REQUIRE_MESSAGE(inspector.applyRigidBody(entityId, body, &error), error);
    const entt::entity entity = world.lookup(entityId);
    REQUIRE((entity != entt::null));
    world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
    const auto* appliedBody = world.registry().try_get<hbn::RigidBody>(entity);
    REQUIRE(appliedBody != nullptr);
    CHECK(appliedBody->motionType == hbn::MotionType::Kinematic);
    CHECK(appliedBody->mass == doctest::Approx(2.5F));
    CHECK(appliedBody->drag == doctest::Approx(0.25F));
    CHECK_FALSE(appliedBody->useGravity);
    CHECK(appliedBody->constraints == 3);
    CHECK(appliedBody->interpolation == hbn::RigidBodyInterpolation::Interpolate);

    hbn::editor::EditorColliderSettings collider;
    REQUIRE(inspector.readCollider(entityId, collider));
    CHECK_FALSE(collider.present);
    collider.present = true;
    collider.shape = hbn::ColliderShape::Capsule;
    collider.size = {1.0F, 2.0F, 3.0F};
    collider.center = {4.0F, 5.0F, 6.0F};
    collider.trigger = true;
    collider.friction = 0.3F;
    collider.restitution = 0.5F;
    collider.layer = 2;
    collider.mask = 0x00ffU;
    REQUIRE_MESSAGE(inspector.applyCollider(entityId, collider, &error), error);
    const auto* appliedCollider = world.registry().try_get<hbn::Collider>(entity);
    REQUIRE(appliedCollider != nullptr);
    CHECK(appliedCollider->shape == hbn::ColliderShape::Capsule);
    CHECK(appliedCollider->size.z == doctest::Approx(3.0F));
    CHECK(appliedCollider->center.y == doctest::Approx(5.0F));
    CHECK(appliedCollider->trigger);
    CHECK(appliedCollider->friction == doctest::Approx(0.3F));
    CHECK(appliedCollider->restitution == doctest::Approx(0.5F));
    CHECK(appliedCollider->layer == 2);
    CHECK(appliedCollider->mask == 0x00ffU);

    collider.shape = hbn::ColliderShape::Mesh;
    collider.doubleSided = true;
    REQUIRE_MESSAGE(inspector.applyCollider(entityId, collider, &error), error);
    const auto* meshSettings = world.registry().try_get<hbn::MeshCollisionSettings>(entity);
    REQUIRE(meshSettings != nullptr);
    CHECK(meshSettings->doubleSided);
    hbn::editor::EditorColliderSettings readCollider;
    REQUIRE(inspector.readCollider(entityId, readCollider));
    CHECK(readCollider.doubleSided);
    collider.shape = hbn::ColliderShape::ConvexHull;
    REQUIRE_MESSAGE(inspector.applyCollider(entityId, collider, &error), error);
    const auto* hullCollider = world.registry().try_get<hbn::Collider>(entity);
    REQUIRE(hullCollider != nullptr);
    CHECK(hullCollider->shape == hbn::ColliderShape::ConvexHull);
    CHECK((world.registry().try_get<hbn::MeshCollisionSettings>(entity) == nullptr));

    hbn::editor::EditorCompoundColliderSettings compound;
    REQUIRE(inspector.readCompoundCollider(entityId, compound));
    CHECK_FALSE(compound.present);
    compound.present = true;
    compound.trigger = true;
    compound.friction = 0.35F;
    compound.restitution = 0.2F;
    compound.layer = 3;
    compound.mask = 0x00ffU;
    compound.parts.resize(2);
    compound.parts[0].shape = hbn::CompoundPartShape::Box;
    compound.parts[0].center = {1.0F, 2.0F, 3.0F};
    compound.parts[0].rotationDegrees = {0.0F, 45.0F, 0.0F};
    compound.parts[0].size = {1.0F, 2.0F, 3.0F};
    compound.parts[1].shape = hbn::CompoundPartShape::Sphere;
    compound.parts[1].center = {-1.0F, 0.5F, 0.0F};
    compound.parts[1].size = {0.5F, 0.5F, 0.5F};
    REQUIRE_MESSAGE(inspector.applyCompoundCollider(entityId, compound, &error), error);
    const auto* appliedCompound = world.registry().try_get<hbn::CompoundCollider>(entity);
    REQUIRE(appliedCompound != nullptr);
    CHECK((world.registry().try_get<hbn::Collider>(entity) == nullptr));
    CHECK((world.registry().try_get<hbn::MeshCollisionSettings>(entity) == nullptr));
    CHECK(appliedCompound->revision == 1);
    CHECK(appliedCompound->trigger);
    CHECK(appliedCompound->friction == doctest::Approx(0.35F));
    CHECK(appliedCompound->restitution == doctest::Approx(0.2F));
    CHECK(appliedCompound->layer == 3);
    CHECK(appliedCompound->mask == 0x00ffU);
    REQUIRE(appliedCompound->parts.size() == 2);
    CHECK(appliedCompound->parts[0].shape == hbn::CompoundPartShape::Box);
    CHECK(appliedCompound->parts[0].center == (hbn::Vec3{1.0F, 2.0F, 3.0F}));
    CHECK(appliedCompound->parts[0].rotation.y == doctest::Approx(0.3826834F));
    CHECK(appliedCompound->parts[0].size == (hbn::Vec3{1.0F, 2.0F, 3.0F}));
    CHECK(appliedCompound->parts[1].shape == hbn::CompoundPartShape::Sphere);
    hbn::editor::EditorCompoundColliderSettings readCompound;
    REQUIRE(inspector.readCompoundCollider(entityId, readCompound));
    CHECK(readCompound.present);
    REQUIRE(readCompound.parts.size() == 2);
    CHECK(readCompound.parts[0].rotationDegrees.y == doctest::Approx(45.0F));
    CHECK(readCompound.parts[1].size.x == doctest::Approx(0.5F));

    hbn::editor::EditorCharacterControllerSettings character;
    REQUIRE(inspector.readCharacterController(entityId, character));
    CHECK_FALSE(character.present);
    character.present = true;
    character.radius = 0.45F;
    character.height = 1.9F;
    character.mass = 80.0F;
    character.maxStrength = 120.0F;
    character.maxSlopeAngle = 55.0F;
    character.mask = 0x00ffU;
    character.useGravity = false;
    REQUIRE_MESSAGE(inspector.applyCharacterController(entityId, character, &error), error);
    const auto* appliedCharacter = world.registry().try_get<hbn::CharacterController>(entity);
    REQUIRE(appliedCharacter != nullptr);
    CHECK(appliedCharacter->radius == doctest::Approx(0.45F));
    CHECK(appliedCharacter->height == doctest::Approx(1.9F));
    CHECK(appliedCharacter->mass == doctest::Approx(80.0F));
    CHECK(appliedCharacter->maxStrength == doctest::Approx(120.0F));
    CHECK(appliedCharacter->maxSlopeAngle == doctest::Approx(55.0F));
    CHECK(appliedCharacter->mask == 0x00ffU);
    CHECK_FALSE(appliedCharacter->useGravity);

    hbn::editor::EditorJointSettings joint;
    REQUIRE(inspector.readJoint(entityId, joint));
    CHECK_FALSE(joint.present);
    joint.present = true;
    joint.connected = 30;
    joint.kind = hbn::JointKind::Hinge;
    joint.anchorA = {1.0F, 2.0F, 3.0F};
    joint.anchorB = {4.0F, 5.0F, 6.0F};
    joint.axis = {0.0F, 1.0F, 0.0F};
    joint.minDistance = 0.5F;
    joint.maxDistance = 2.0F;
    joint.minAngle = -0.25F;
    joint.maxAngle = 0.75F;
    REQUIRE_MESSAGE(inspector.applyJoint(entityId, joint, &error), error);
    const auto* appliedJoint = world.registry().try_get<hbn::Joint>(entity);
    REQUIRE(appliedJoint != nullptr);
    CHECK(appliedJoint->connected == hbn::PersistentId(30));
    CHECK(appliedJoint->kind == hbn::JointKind::Hinge);
    CHECK(appliedJoint->anchorA == (hbn::Vec3{1.0F, 2.0F, 3.0F}));
    CHECK(appliedJoint->anchorB == (hbn::Vec3{4.0F, 5.0F, 6.0F}));
    CHECK(appliedJoint->axis == (hbn::Vec3{0.0F, 1.0F, 0.0F}));
    CHECK(appliedJoint->minDistance == doctest::Approx(0.5F));
    CHECK(appliedJoint->maxDistance == doctest::Approx(2.0F));
    CHECK(appliedJoint->minAngle == doctest::Approx(-0.25F));
    CHECK(appliedJoint->maxAngle == doctest::Approx(0.75F));

    hbn::editor::EditorWheeledVehicleSettings vehicle;
    REQUIRE(inspector.readWheeledVehicle(entityId, vehicle));
    CHECK_FALSE(vehicle.present);
    vehicle.present = true;
    vehicle.chassis = 30;
    vehicle.maxPitchRollAngle = 0.5F;
    vehicle.maxEngineTorque = 400.0F;
    vehicle.engineIdleRPM = 900.0F;
    vehicle.engineMaxRPM = 7200.0F;
    vehicle.engineTorqueCurve = {{900.0F, 0.6F}, {4200.0F, 1.0F}};
    vehicle.differentialTorqueSplit = 0.45F;
    vehicle.antiRollBarStiffness = 1800.0F;
    vehicle.wheels.resize(2);
    vehicle.wheels[0].position = {-0.8F, 0.0F, 1.0F};
    vehicle.wheels[0].radius = 0.3F;
    vehicle.wheels[0].width = 0.2F;
    vehicle.wheels[0].suspensionMinLength = 0.15F;
    vehicle.wheels[0].suspensionMaxLength = 0.45F;
    vehicle.wheels[0].steerable = true;
    vehicle.wheels[0].maxSteerAngle = 28.0F;
    vehicle.wheels[0].brakeTorque = 1200.0F;
    vehicle.wheels[0].handbrakeTorque = 6000.0F;
    vehicle.wheels[0].suspensionFrequency = 2.2F;
    vehicle.wheels[0].suspensionDamping = 0.7F;
    vehicle.wheels[0].tireFriction = 1.4F;
    vehicle.wheels[1].position = {0.8F, 0.0F, 1.0F};
    REQUIRE_MESSAGE(inspector.applyWheeledVehicle(entityId, vehicle, &error), error);
    const auto* appliedVehicle = world.registry().try_get<hbn::WheeledVehicle>(entity);
    REQUIRE(appliedVehicle != nullptr);
    CHECK(appliedVehicle->chassis == hbn::PersistentId(30));
    REQUIRE(appliedVehicle->wheels.size() == 2);
    CHECK(appliedVehicle->wheels[0].position == (hbn::Vec3{-0.8F, 0.0F, 1.0F}));
    CHECK(appliedVehicle->wheels[0].radius == doctest::Approx(0.3F));
    CHECK(appliedVehicle->wheels[0].steerable);
    CHECK(appliedVehicle->wheels[0].maxSteerAngle == doctest::Approx(28.0F));
    CHECK(appliedVehicle->wheels[0].brakeTorque == doctest::Approx(1200.0F));
    CHECK(appliedVehicle->wheels[0].handbrakeTorque == doctest::Approx(6000.0F));
    CHECK(appliedVehicle->wheels[0].suspensionFrequency == doctest::Approx(2.2F));
    CHECK(appliedVehicle->wheels[0].suspensionDamping == doctest::Approx(0.7F));
    CHECK(appliedVehicle->wheels[0].tireFriction == doctest::Approx(1.4F));
    CHECK(appliedVehicle->maxPitchRollAngle == doctest::Approx(0.5F));
    CHECK(appliedVehicle->maxEngineTorque == doctest::Approx(400.0F));
    CHECK(appliedVehicle->engineIdleRPM == doctest::Approx(900.0F));
    CHECK(appliedVehicle->engineMaxRPM == doctest::Approx(7200.0F));
    REQUIRE(appliedVehicle->engineTorqueCurve.size() == 2);
    CHECK(appliedVehicle->engineTorqueCurve[1].torqueRatio == doctest::Approx(1.0F));
    CHECK(appliedVehicle->differentialTorqueSplit == doctest::Approx(0.45F));
    CHECK(appliedVehicle->antiRollBarStiffness == doctest::Approx(1800.0F));
    hbn::editor::EditorWheeledVehicleSettings readVehicle;
    REQUIRE(inspector.readWheeledVehicle(entityId, readVehicle));
    CHECK(readVehicle.present);
    CHECK(readVehicle.wheels.size() == 2);
    CHECK(readVehicle.wheels[1].width == doctest::Approx(0.1F));
    CHECK(readVehicle.wheels[0].maxSteerAngle == doctest::Approx(28.0F));
    CHECK(readVehicle.wheels[0].tireFriction == doctest::Approx(1.4F));
    CHECK(readVehicle.engineMaxRPM == doctest::Approx(7200.0F));
    REQUIRE(readVehicle.engineTorqueCurve.size() == 2);
    CHECK(readVehicle.engineTorqueCurve[0].rpm == doctest::Approx(900.0F));
    CHECK(readVehicle.differentialTorqueSplit == doctest::Approx(0.45F));
    CHECK(readVehicle.antiRollBarStiffness == doctest::Approx(1800.0F));

    hbn::editor::EditorRagdollSettings ragdoll;
    REQUIRE(inspector.readRagdoll(entityId, ragdoll));
    CHECK_FALSE(ragdoll.present);
    ragdoll.present = true;
    ragdoll.active = false;
    ragdoll.useGravity = false;
    ragdoll.layer = 3;
    ragdoll.mask = 0x00ffU;
    ragdoll.bones.resize(1);
    ragdoll.bones[0].entity = entityId.value;
    ragdoll.bones[0].anchor = {1.0F, 2.0F, 3.0F};
    ragdoll.bones[0].radius = 0.1F;
    ragdoll.bones[0].halfHeight = 0.3F;
    ragdoll.bones[0].mass = 2.0F;
    REQUIRE_MESSAGE(inspector.applyRagdoll(entityId, ragdoll, &error), error);
    const auto* appliedRagdoll = world.registry().try_get<hbn::Ragdoll>(entity);
    REQUIRE(appliedRagdoll != nullptr);
    CHECK_FALSE(appliedRagdoll->active);
    CHECK_FALSE(appliedRagdoll->useGravity);
    CHECK(appliedRagdoll->layer == 3);
    CHECK(appliedRagdoll->mask == 0x00ffU);
    REQUIRE(appliedRagdoll->bones.size() == 1);
    CHECK(appliedRagdoll->bones[0].entity == entityId);
    CHECK(appliedRagdoll->bones[0].anchor == (hbn::Vec3{1.0F, 2.0F, 3.0F}));
    CHECK(appliedRagdoll->bones[0].halfHeight == doctest::Approx(0.3F));
    hbn::editor::EditorRagdollSettings readRagdoll;
    REQUIRE(inspector.readRagdoll(entityId, readRagdoll));
    CHECK(readRagdoll.present);
    REQUIRE(readRagdoll.bones.size() == 1);
    CHECK(readRagdoll.bones[0].mass == doctest::Approx(2.0F));
    CHECK_FALSE(readRagdoll.active);

    body.present = false;
    collider.present = false;
    compound.present = false;
    character.present = false;
    joint.present = false;
    vehicle.present = false;
    ragdoll.present = false;
    REQUIRE_MESSAGE(inspector.applyRigidBody(entityId, body, &error), error);
    REQUIRE_MESSAGE(inspector.applyCollider(entityId, collider, &error), error);
    REQUIRE_MESSAGE(inspector.applyCompoundCollider(entityId, compound, &error), error);
    REQUIRE_MESSAGE(inspector.applyCharacterController(entityId, character, &error), error);
    REQUIRE_MESSAGE(inspector.applyJoint(entityId, joint, &error), error);
    REQUIRE_MESSAGE(inspector.applyWheeledVehicle(entityId, vehicle, &error), error);
    REQUIRE_MESSAGE(inspector.applyRagdoll(entityId, ragdoll, &error), error);
    CHECK((world.registry().try_get<hbn::RigidBody>(entity) == nullptr));
    CHECK((world.registry().try_get<hbn::Collider>(entity) == nullptr));
    CHECK((world.registry().try_get<hbn::MeshCollisionSettings>(entity) == nullptr));
    CHECK((world.registry().try_get<hbn::CompoundCollider>(entity) == nullptr));
    CHECK((world.registry().try_get<hbn::CharacterController>(entity) == nullptr));
    CHECK((world.registry().try_get<hbn::Joint>(entity) == nullptr));
    CHECK((world.registry().try_get<hbn::WheeledVehicle>(entity) == nullptr));
    CHECK((world.registry().try_get<hbn::Ragdoll>(entity) == nullptr));
}

TEST_CASE("editor compound collider and single collider are mutually exclusive") {
    hbn::World world;
    const hbn::PersistentId entityId = world.commands().create();
    world.endFrame();
    hbn::editor::EditorInspector inspector(world);
    std::string error;
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "Collider", &error), error);
    const entt::entity entity = world.lookup(entityId);
    REQUIRE(world.registry().try_get<hbn::Collider>(entity) != nullptr);
    CHECK_FALSE(inspector.addComponent(entityId, "CompoundCollider", &error));
    CHECK(error.find("Collider") != std::string::npos);

    REQUIRE_MESSAGE(inspector.removeComponent(entityId, "Collider", &error), error);
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "CompoundCollider", &error), error);
    const auto* compound = world.registry().try_get<hbn::CompoundCollider>(entity);
    REQUIRE(compound != nullptr);
    REQUIRE(compound->parts.size() == 1);
    CHECK_FALSE(inspector.addComponent(entityId, "Collider", &error));
    CHECK(error.find("CompoundCollider") != std::string::npos);
    REQUIRE_MESSAGE(inspector.removeComponent(entityId, "CompoundCollider", &error), error);
    CHECK((world.registry().try_get<hbn::CompoundCollider>(entity) == nullptr));
}

TEST_CASE("editor inspector generates a ragdoll from the selected hierarchy") {
    hbn::World world;
    const hbn::PersistentId root = world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::LocalTransform>(
            entity, hbn::LocalTransform{{0.0F, 3.0F, 0.0F}, hbn::Quat{}, {1.0F, 1.0F, 1.0F}});
    });
    const hbn::PersistentId child =
        world.commands().create(root, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::LocalTransform>(
                entity, hbn::LocalTransform{{0.0F, 1.0F, 0.0F}, hbn::Quat{}, {1.0F, 1.0F, 1.0F}});
        });
    const hbn::PersistentId grand =
        world.commands().create(child, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::LocalTransform>(
                entity, hbn::LocalTransform{{0.0F, 1.0F, 0.0F}, hbn::Quat{}, {1.0F, 1.0F, 1.0F}});
        });
    world.endFrame();
    hbn::editor::EditorInspector inspector(world);
    std::string error;
    REQUIRE_MESSAGE(inspector.generateRagdollFromHierarchy(root, &error), error);
    const entt::entity rootEntity = world.lookup(root);
    const auto* ragdoll = world.registry().try_get<hbn::Ragdoll>(rootEntity);
    REQUIRE(ragdoll != nullptr);
    REQUIRE(ragdoll->bones.size() == 3);
    CHECK(ragdoll->bones[0].entity == root);
    CHECK(ragdoll->bones[1].entity == child);
    CHECK(ragdoll->bones[1].parent == root);
    CHECK(ragdoll->bones[1].anchor == (hbn::Vec3{0.0F, 4.0F, 0.0F}));
    CHECK(ragdoll->bones[2].entity == grand);
    CHECK(ragdoll->bones[2].parent == child);
    CHECK(ragdoll->bones[2].anchor == (hbn::Vec3{0.0F, 5.0F, 0.0F}));
    CHECK_FALSE(inspector.generateRagdollFromHierarchy(hbn::PersistentId(9999), &error));
}

TEST_CASE("editor inspector edits animation and morph settings") {
    hbn::World world;
    const hbn::PersistentId entityId = world.commands().create();
    world.endFrame();
    hbn::editor::EditorInspector inspector(world);

    hbn::editor::EditorAnimationSettings animation;
    REQUIRE(inspector.readAnimation(entityId, animation));
    CHECK_FALSE(animation.present);
    animation.present = true;
    animation.clipIndex = 0;
    animation.speed = 0.5F;
    animation.time = 1.25F;
    animation.fadeDuration = 0.2F;
    animation.fadeMode = hbn::AnimationFadeMode::FixedDuration;
    animation.sequenceMode = hbn::AnimationSequenceMode::Loop;
    animation.playing = false;
    animation.applyRootMotion = true;
    std::string error;
    REQUIRE_MESSAGE(inspector.applyAnimation(entityId, animation, &error), error);
    const entt::entity entity = world.lookup(entityId);
    REQUIRE((entity != entt::null));
    const auto* component = world.registry().try_get<hbn::AnimationPlayer>(entity);
    REQUIRE(component != nullptr);
    CHECK(component->speed == doctest::Approx(0.5F));
    CHECK(component->time == doctest::Approx(1.25F));
    CHECK(component->fadeDuration == doctest::Approx(0.2F));
    CHECK(component->fadeMode == hbn::AnimationFadeMode::FixedDuration);
    CHECK(component->sequenceMode == hbn::AnimationSequenceMode::Loop);
    CHECK_FALSE(component->playing);
    CHECK(component->applyRootMotion);

    hbn::editor::EditorMorphSettings morph;
    REQUIRE(inspector.readMorph(entityId, morph));
    CHECK_FALSE(morph.present);
    morph.present = true;
    morph.weights = {0.25F, 0.5F, 0.75F};
    REQUIRE_MESSAGE(inspector.applyMorph(entityId, morph, &error), error);
    const auto* appliedMorph = world.registry().try_get<hbn::MorphWeights>(entity);
    REQUIRE(appliedMorph != nullptr);
    REQUIRE(appliedMorph->weights.size() == 3);
    CHECK(appliedMorph->weights[2] == doctest::Approx(0.75F));

    hbn::editor::EditorMorphSettings readMorph;
    REQUIRE(inspector.readMorph(entityId, readMorph));
    CHECK(readMorph.weights.size() == 3);
    CHECK(readMorph.weights[0] == doctest::Approx(0.25F));

    animation.present = false;
    morph.present = false;
    REQUIRE_MESSAGE(inspector.applyAnimation(entityId, animation, &error), error);
    REQUIRE_MESSAGE(inspector.applyMorph(entityId, morph, &error), error);
    CHECK((world.registry().try_get<hbn::AnimationPlayer>(entity) == nullptr));
    CHECK((world.registry().try_get<hbn::MorphWeights>(entity) == nullptr));
}

TEST_CASE("editor inspector edits audio listener and reverb settings") {
    hbn::World world;
    const hbn::PersistentId entityId = world.commands().create();
    world.endFrame();
    hbn::editor::EditorInspector inspector(world);

    hbn::editor::EditorAudioListenerSettings listener;
    REQUIRE(inspector.readAudioListener(entityId, listener));
    CHECK_FALSE(listener.present);
    listener.present = true;
    listener.enabled = false;
    std::string error;
    REQUIRE_MESSAGE(inspector.applyAudioListener(entityId, listener, &error), error);
    const entt::entity entity = world.lookup(entityId);
    REQUIRE((entity != entt::null));
    const auto* listenerComponent = world.registry().try_get<hbn::AudioListener>(entity);
    REQUIRE(listenerComponent != nullptr);
    CHECK_FALSE(listenerComponent->enabled);

    hbn::editor::EditorAudioReverbSettings reverb;
    REQUIRE(inspector.readAudioReverb(entityId, reverb));
    CHECK_FALSE(reverb.present);
    reverb.present = true;
    reverb.halfExtents = {2.0F, 3.0F, 4.0F};
    reverb.preset = hbn::AudioReverbPreset::Cave;
    reverb.priority = 3;
    reverb.transitionSeconds = 0.75F;
    reverb.enabled = false;
    REQUIRE_MESSAGE(inspector.applyAudioReverb(entityId, reverb, &error), error);
    const auto* reverbComponent = world.registry().try_get<hbn::AudioReverbZone>(entity);
    REQUIRE(reverbComponent != nullptr);
    CHECK(reverbComponent->halfExtents.z == doctest::Approx(4.0F));
    CHECK(reverbComponent->preset == hbn::AudioReverbPreset::Cave);
    CHECK(reverbComponent->priority == 3);
    CHECK(reverbComponent->transitionSeconds == doctest::Approx(0.75F));
    CHECK_FALSE(reverbComponent->enabled);

    hbn::editor::EditorAudioReverbSettings read;
    REQUIRE(inspector.readAudioReverb(entityId, read));
    CHECK(read.present);
    CHECK(read.halfExtents.x == doctest::Approx(2.0F));
    listener.present = false;
    reverb.present = false;
    REQUIRE_MESSAGE(inspector.applyAudioListener(entityId, listener, &error), error);
    REQUIRE_MESSAGE(inspector.applyAudioReverb(entityId, reverb, &error), error);
    CHECK((world.registry().try_get<hbn::AudioListener>(entity) == nullptr));
    CHECK((world.registry().try_get<hbn::AudioReverbZone>(entity) == nullptr));
}

TEST_CASE("editor inspector edits vfx emitter settings") {
    hbn::World world;
    const hbn::PersistentId entityId = world.commands().create();
    world.endFrame();
    const entt::entity entity = world.lookup(entityId);
    world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
    hbn::editor::EditorInspector inspector(world);
    std::string error;
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "VfxEmitter", &error), error);
    hbn::editor::EditorVfxEmitterSettings settings;
    REQUIRE(inspector.readVfxEmitter(entityId, settings));
    CHECK(settings.present);
    settings.effectName = "embers";
    settings.assetPath = "embers.vfxb";
    settings.emissionRate = 40.0F;
    settings.lifetime = 2.5F;
    settings.startSpeed = 4.0F;
    settings.gravity = hbn::Vec3{0.0F, -5.0F, 0.0F};
    settings.size = 0.3F;
    settings.duration = 4.0F;
    settings.looping = false;
    settings.maxParticles = 128;
    settings.seed = 17;
    settings.color = hbn::Vec4{0.2F, 0.3F, 0.4F, 1.0F};
    settings.colorStart = hbn::Vec4{1.0F, 0.5F, 0.0F, 1.0F};
    settings.colorEnd = hbn::Vec4{0.0F, 0.2F, 1.0F, 0.0F};
    settings.sizeStart = 0.5F;
    settings.sizeEnd = 2.0F;
    settings.alphaStart = 1.0F;
    settings.alphaEnd = 0.1F;
    settings.emissionStart = 0.2F;
    settings.emissionEnd = 1.0F;
    settings.softParticles = false;
    settings.softDistance = 0.42F;
    settings.playing = false;
    settings.playOnAwake = false;
    settings.playRate = 0.5F;
    settings.gpuUseEffectDesc = true;
    settings.sortingLayer = 1;
    settings.sortingOrder = -2;
    settings.rendererPriority = 3;
    REQUIRE_MESSAGE(inspector.applyVfxEmitter(entityId, settings, &error), error);

    const auto* component = world.registry().try_get<hbn::vfx::VfxEmitter>(entity);
    REQUIRE(component != nullptr);
    CHECK(component->effect.name == "embers");
    CHECK(component->assetPath == "embers.vfxb");
    CHECK(component->effect.emissionRate == doctest::Approx(40.0F));
    CHECK_FALSE(component->effect.looping);
    CHECK_FALSE(component->effect.softParticles);
    CHECK(component->effect.softDistance == doctest::Approx(0.42F));
    CHECK_FALSE(component->playing);
    CHECK(component->playRate == doctest::Approx(0.5F));
    CHECK(component->sortingOrder == -2);
    CHECK(component->effect.colorOverLife.keys[1].color.w == doctest::Approx(0.0F));
    CHECK(component->effect.sizeOverLife.keys[1].value == doctest::Approx(2.0F));

    hbn::editor::EditorVfxEmitterSettings read;
    REQUIRE(inspector.readVfxEmitter(entityId, read));
    CHECK(read.present);
    CHECK(read.effectName == "embers");
    CHECK(read.colorEnd == (hbn::Vec4{0.0F, 0.2F, 1.0F, 0.0F}));
    CHECK(read.sizeEnd == doctest::Approx(2.0F));
    CHECK(read.emissionEnd == doctest::Approx(1.0F));
    CHECK(read.softDistance == doctest::Approx(0.42F));

    read.present = false;
    REQUIRE_MESSAGE(inspector.applyVfxEmitter(entityId, read, &error), error);
    CHECK(world.registry().try_get<hbn::vfx::VfxEmitter>(entity) == nullptr);
}

TEST_CASE("editor inspector edits animation blend trees") {
    hbn::World world;
    const hbn::PersistentId entityId = world.commands().create();
    world.endFrame();
    const entt::entity entity = world.lookup(entityId);
    world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
    hbn::editor::EditorInspector inspector(world);
    std::string error;
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "AnimationBlendTree", &error), error);

    hbn::editor::EditorAnimationBlendTreeSettings settings;
    REQUIRE(inspector.readAnimationBlendTree(entityId, settings));
    CHECK(settings.present);
    CHECK_FALSE(settings.enabled);
    settings.enabled = true;
    settings.mode = hbn::AnimationBlendMode::Linear1D;
    settings.parameterX = 0.3F;
    settings.parameterY = -0.2F;
    settings.synchronizePhase = false;
    settings.samples = {{0, 0.0F, 0.0F}, {1, 1.0F, 0.0F}};
    REQUIRE_MESSAGE(inspector.applyAnimationBlendTree(entityId, settings, &error), error);

    const auto* component = world.registry().try_get<hbn::AnimationBlendTree>(entity);
    REQUIRE(component != nullptr);
    CHECK(component->enabled);
    CHECK(component->mode == hbn::AnimationBlendMode::Linear1D);
    CHECK(component->parameterX == doctest::Approx(0.3F));
    CHECK_FALSE(component->synchronizePhase);
    REQUIRE(component->samples.size() == 2);
    CHECK(component->samples[1].clipIndex == 1);
    CHECK(component->samples[1].x == doctest::Approx(1.0F));

    hbn::editor::EditorAnimationBlendTreeSettings read;
    REQUIRE(inspector.readAnimationBlendTree(entityId, read));
    CHECK(read.present);
    CHECK(read.parameterY == doctest::Approx(-0.2F));
    CHECK(read.samples.size() == 2);

    read.present = false;
    REQUIRE_MESSAGE(inspector.applyAnimationBlendTree(entityId, read, &error), error);
    CHECK(world.registry().try_get<hbn::AnimationBlendTree>(entity) == nullptr);
}

TEST_CASE("editor inspector edits animation LOD settings") {
    hbn::World world;
    const hbn::PersistentId entityId = world.commands().create();
    world.endFrame();
    const entt::entity entity = world.lookup(entityId);
    world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
    hbn::editor::EditorInspector inspector(world);
    std::string error;
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "AnimationLOD", &error), error);

    hbn::editor::EditorAnimationLODSettings settings;
    REQUIRE(inspector.readAnimationLOD(entityId, settings));
    CHECK(settings.present);
    settings.lod.enabled = true;
    settings.lod.fullRateDistance = 15.0F;
    settings.lod.halfRateDistance = 30.0F;
    settings.lod.lowRateDistance = 60.0F;
    settings.lod.cullDistance = 100.0F;
    settings.lod.maxUpdateStride = 4;
    REQUIRE_MESSAGE(inspector.applyAnimationLOD(entityId, settings, &error), error);

    const auto* component = world.registry().try_get<hbn::AnimationLOD>(entity);
    REQUIRE(component != nullptr);
    CHECK(component->enabled);
    CHECK(component->fullRateDistance == doctest::Approx(15.0F));
    CHECK(component->halfRateDistance == doctest::Approx(30.0F));
    CHECK(component->lowRateDistance == doctest::Approx(60.0F));
    CHECK(component->cullDistance == doctest::Approx(100.0F));
    CHECK(component->maxUpdateStride == 4);

    hbn::editor::EditorAnimationLODSettings read;
    REQUIRE(inspector.readAnimationLOD(entityId, read));
    CHECK(read.present);
    CHECK(read.lod.cullDistance == doctest::Approx(100.0F));
    read.present = false;
    REQUIRE_MESSAGE(inspector.applyAnimationLOD(entityId, read, &error), error);
    CHECK(world.registry().try_get<hbn::AnimationLOD>(entity) == nullptr);
}

TEST_CASE("editor inspector edits animation IK settings") {
    hbn::World world;
    const hbn::PersistentId entityId = world.commands().create();
    world.endFrame();
    const entt::entity entity = world.lookup(entityId);
    world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
    hbn::editor::EditorInspector inspector(world);
    std::string error;
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "AnimationRig", &error), error);
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "AnimationFootIK", &error), error);
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "AnimationHandIK", &error), error);
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "AnimationLookAtIK", &error), error);

    hbn::editor::EditorAnimationIKSettings settings;
    REQUIRE(inspector.readAnimationIK(entityId, settings));
    CHECK(settings.rigPresent);
    CHECK(settings.footPresent);
    CHECK(settings.handPresent);
    CHECK(settings.lookAtPresent);
    settings.rig.bones = {{hbn::AnimationBoneRole::Head, "Head"},
                          {hbn::AnimationBoneRole::LeftEye, "LeftEye"}};
    settings.foot.left.space = hbn::AnimationIKSpace::World;
    settings.foot.left.position = hbn::Vec3{1.0F, 2.0F, 3.0F};
    settings.foot.weight = 0.75F;
    settings.hand.right.position = hbn::Vec3{4.0F, 5.0F, 6.0F};
    settings.lookAt.target.position = hbn::Vec3{0.0F, 1.0F, 0.0F};
    settings.lookAt.bodyWeight = 0.25F;
    settings.lookAt.eyesWeight = 0.5F;
    settings.lookAt.clampWeight = 0.75F;
    settings.lookAt.maxYawDegrees = 35.0F;
    REQUIRE_MESSAGE(inspector.applyAnimationIK(entityId, settings, &error), error);

    const auto* rig = world.registry().try_get<hbn::AnimationRig>(entity);
    REQUIRE(rig != nullptr);
    REQUIRE(rig->bones.size() == 2);
    CHECK(rig->bones[0].bone == "Head");
    CHECK(rig->bones[1].role == hbn::AnimationBoneRole::LeftEye);
    const auto* foot = world.registry().try_get<hbn::AnimationFootIK>(entity);
    REQUIRE(foot != nullptr);
    CHECK(foot->left.position.y == doctest::Approx(2.0F));
    CHECK(foot->weight == doctest::Approx(0.75F));
    const auto* hand = world.registry().try_get<hbn::AnimationHandIK>(entity);
    REQUIRE(hand != nullptr);
    CHECK(hand->right.position.z == doctest::Approx(6.0F));
    const auto* lookAt = world.registry().try_get<hbn::AnimationLookAtIK>(entity);
    REQUIRE(lookAt != nullptr);
    CHECK(lookAt->bodyWeight == doctest::Approx(0.25F));
    CHECK(lookAt->eyesWeight == doctest::Approx(0.5F));
    CHECK(lookAt->clampWeight == doctest::Approx(0.75F));
    CHECK(lookAt->maxYawDegrees == doctest::Approx(35.0F));

    hbn::editor::EditorAnimationIKSettings read;
    REQUIRE(inspector.readAnimationIK(entityId, read));
    CHECK(read.footPresent);
    CHECK(read.foot.left.position.x == doctest::Approx(1.0F));
    read.footPresent = false;
    REQUIRE_MESSAGE(inspector.applyAnimationIK(entityId, read, &error), error);
    CHECK(world.registry().try_get<hbn::AnimationFootIK>(entity) == nullptr);
    CHECK(world.registry().try_get<hbn::AnimationRig>(entity) != nullptr);
}

TEST_CASE("editor inspector adds and removes components") {
    hbn::World world;
    const hbn::PersistentId entityId = world.commands().create();
    world.endFrame();
    const entt::entity entity = world.lookup(entityId);
    world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
    hbn::editor::EditorInspector inspector(world);
    std::string error;
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "Camera", &error), error);
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "Light", &error), error);
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "RigidBody", &error), error);
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "CharacterController", &error), error);
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "Joint", &error), error);
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "WheeledVehicle", &error), error);
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "Ragdoll", &error), error);
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "AnimationPlayer", &error), error);
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "AnimationBlendTree", &error), error);
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "AnimationRig", &error), error);
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "AnimationFootIK", &error), error);
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "AnimationHandIK", &error), error);
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "AnimationLookAtIK", &error), error);
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "MorphWeights", &error), error);
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "SpriteMask", &error), error);
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "VideoPlayer", &error), error);
    REQUIRE_MESSAGE(inspector.addComponent(entityId, "VfxEmitter", &error), error);
    CHECK(world.registry().try_get<hbn::Camera>(entity) != nullptr);
    CHECK(world.registry().try_get<hbn::Light>(entity) != nullptr);
    CHECK(world.registry().try_get<hbn::RigidBody>(entity) != nullptr);
    CHECK(world.registry().try_get<hbn::CharacterController>(entity) != nullptr);
    CHECK(world.registry().try_get<hbn::Joint>(entity) != nullptr);
    const auto* vehicle = world.registry().try_get<hbn::WheeledVehicle>(entity);
    REQUIRE(vehicle != nullptr);
    CHECK(vehicle->wheels.size() == 4);
    CHECK(world.registry().try_get<hbn::Ragdoll>(entity) != nullptr);
    CHECK(world.registry().try_get<hbn::AnimationPlayer>(entity) != nullptr);
    CHECK(world.registry().try_get<hbn::AnimationBlendTree>(entity) != nullptr);
    CHECK(world.registry().try_get<hbn::AnimationRig>(entity) != nullptr);
    CHECK(world.registry().try_get<hbn::AnimationFootIK>(entity) != nullptr);
    CHECK(world.registry().try_get<hbn::AnimationHandIK>(entity) != nullptr);
    CHECK(world.registry().try_get<hbn::AnimationLookAtIK>(entity) != nullptr);
    CHECK(world.registry().try_get<hbn::MorphWeights>(entity) != nullptr);
    CHECK(world.registry().try_get<hbn::SpriteMask>(entity) != nullptr);
    CHECK(world.registry().try_get<hbn::VideoPlayer>(entity) != nullptr);
    CHECK(world.registry().try_get<hbn::vfx::VfxEmitter>(entity) != nullptr);

    error.clear();
    CHECK_FALSE(inspector.addComponent(entityId, "Camera", &error));
    CHECK(error.find("already has") != std::string::npos);
    error.clear();
    CHECK_FALSE(inspector.addComponent(entityId, "Unknown", &error));
    CHECK(error.find("unknown") != std::string::npos);

    REQUIRE_MESSAGE(inspector.removeComponent(entityId, "Camera", &error), error);
    CHECK(world.registry().try_get<hbn::Camera>(entity) == nullptr);
    REQUIRE_MESSAGE(inspector.removeComponent(entityId, "Ragdoll", &error), error);
    CHECK(world.registry().try_get<hbn::Ragdoll>(entity) == nullptr);
    error.clear();
    CHECK_FALSE(inspector.removeComponent(entityId, "Camera", &error));
    CHECK(error.find("has no") != std::string::npos);
}

TEST_CASE("editor inspector adds and removes script properties") {
    hbn::World world;
    const hbn::PersistentId entityId = world.commands().create();
    world.endFrame();
    const entt::entity entity = world.lookup(entityId);
    world.registry().emplace<hbn::Script>(entity);
    hbn::editor::EditorInspector inspector(world);
    std::string error;
    REQUIRE_MESSAGE(
        inspector.addScriptProperty(entityId, "speed", hbn::ScriptPropertyType::Float, &error),
        error);
    REQUIRE_MESSAGE(
        inspector.addScriptProperty(entityId, "label", hbn::ScriptPropertyType::String, &error),
        error);
    const auto* script = world.registry().try_get<hbn::Script>(entity);
    REQUIRE(script != nullptr);
    REQUIRE(script->properties.size() == 2);
    CHECK(script->properties[0].name == "speed");
    CHECK(script->properties[0].type == hbn::ScriptPropertyType::Float);
    CHECK(script->properties[1].name == "label");

    error.clear();
    CHECK_FALSE(
        inspector.addScriptProperty(entityId, "speed", hbn::ScriptPropertyType::Int, &error));
    CHECK(error.find("already exists") != std::string::npos);
    error.clear();
    CHECK_FALSE(inspector.addScriptProperty(entityId, "", hbn::ScriptPropertyType::Int, &error));
    CHECK(error.find("must not be empty") != std::string::npos);

    REQUIRE_MESSAGE(inspector.removeScriptProperty(entityId, "speed", &error), error);
    REQUIRE(script->properties.size() == 1);
    CHECK(script->properties[0].name == "label");
    error.clear();
    CHECK_FALSE(inspector.removeScriptProperty(entityId, "speed", &error));
    CHECK(error.find("not found") != std::string::npos);
}

TEST_CASE("editor inspector edits script properties") {
    hbn::World world;
    const hbn::PersistentId entityId = world.commands().create();
    world.endFrame();
    const entt::entity entity = world.lookup(entityId);
    hbn::Script script;
    script.className = "Demo.Counter";
    hbn::ScriptProperty boolProperty;
    boolProperty.name = "enabled";
    boolProperty.type = hbn::ScriptPropertyType::Bool;
    hbn::ScriptProperty intProperty;
    intProperty.name = "count";
    intProperty.type = hbn::ScriptPropertyType::Int;
    hbn::ScriptProperty vecProperty;
    vecProperty.name = "offset";
    vecProperty.type = hbn::ScriptPropertyType::Vec3;
    script.properties = {boolProperty, intProperty, vecProperty};
    world.registry().emplace<hbn::Script>(entity, std::move(script));

    hbn::editor::EditorInspector inspector(world);
    std::vector<hbn::ScriptProperty> properties;
    REQUIRE(inspector.readScriptProperties(entityId, properties));
    REQUIRE(properties.size() == 3);
    properties[0].boolValue = true;
    properties[1].intValue = 42;
    properties[2].vec3Value = {1.0F, 2.0F, 3.0F};
    std::string error;
    REQUIRE_MESSAGE(inspector.applyScriptProperties(entityId, properties, &error), error);
    const auto* applied = world.registry().try_get<hbn::Script>(entity);
    REQUIRE(applied != nullptr);
    REQUIRE(applied->properties.size() == 3);
    CHECK(applied->properties[0].boolValue);
    CHECK(applied->properties[1].intValue == 42);
    CHECK(applied->properties[2].vec3Value.z == doctest::Approx(3.0F));

    std::vector<hbn::ScriptProperty> read;
    REQUIRE(inspector.readScriptProperties(entityId, read));
    REQUIRE(read.size() == 3);
    CHECK(read[1].intValue == 42);
}

TEST_CASE("editor prefab instance apply appends child entities") {
    hbn::World world;
    const hbn::PersistentId root = world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::Name>(entity, hbn::Name{"PrefabRoot"});
        world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
    });
    world.endFrame();
    hbn::editor::EditorPrefabPanel panel;
    std::string error;
    REQUIRE_MESSAGE(panel.createFromSelection(world, root, &error), error);
    hbn::PersistentId instanceRoot;
    REQUIRE_MESSAGE(panel.instantiate(world, {}, {}, &error, &instanceRoot), error);

    const hbn::PersistentId added =
        world.commands().create(instanceRoot, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::Name>(entity, hbn::Name{"Added"});
            world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    world.endFrame();
    auto& children = world.registry().get_or_emplace<hbn::Children>(world.lookup(instanceRoot));
    children.value.push_back(world.lookup(added));

    const hbn::asset::AssetGuid prefabGuid =
        world.registry().get<hbn::PrefabSource>(world.lookup(instanceRoot)).guid;
    hbn::scene::PrefabOverrideStats stats;
    REQUIRE_MESSAGE(panel.applyInstanceOverrides(world, instanceRoot, &stats, &error), error);
    CHECK(stats.addedEntities == 1);
    const auto* addedSource = world.registry().try_get<hbn::PrefabSource>(world.lookup(added));
    REQUIRE(addedSource != nullptr);
    CHECK(addedSource->guid == prefabGuid);
    CHECK_FALSE(addedSource->root);
    const hbn::PersistentId addedTemplateId = addedSource->sourceId;

    REQUIRE_MESSAGE(panel.beginEdit(&error), error);
    hbn::World* prefabWorld = panel.editWorld();
    REQUIRE(prefabWorld != nullptr);
    CHECK((prefabWorld->lookup(addedSource->sourceId) != entt::null));
    const auto* addedTemplate =
        prefabWorld->registry().try_get<hbn::Name>(prefabWorld->lookup(addedSource->sourceId));
    REQUIRE(addedTemplate != nullptr);
    CHECK(addedTemplate->value == "Added");
    panel.endEdit();

    hbn::World target;
    REQUIRE_MESSAGE(panel.instantiate(target, {}, {}, &error), error);
    bool foundAdded = false;
    for (const auto [entity, name] : target.registry().view<const hbn::Name>().each()) {
        (void)entity;
        foundAdded = foundAdded || name.value == "Added";
    }
    CHECK(foundAdded);

    auto& liveChildren = world.registry().get<hbn::Children>(world.lookup(instanceRoot));
    liveChildren.value.erase(
        std::remove(liveChildren.value.begin(), liveChildren.value.end(), world.lookup(added)),
        liveChildren.value.end());
    world.commands().destroy(added);
    world.endFrame();
    const hbn::PersistentId removedTemplateId = addedTemplateId;
    REQUIRE_MESSAGE(panel.applyInstanceOverrides(world, instanceRoot, &stats, &error), error);
    CHECK(stats.removedEntities == 1);
    REQUIRE_MESSAGE(panel.beginEdit(&error), error);
    CHECK(panel.editWorld() != nullptr);
    CHECK((panel.editWorld()->lookup(removedTemplateId) == entt::null));
    panel.endEdit();

    hbn::World afterDelete;
    REQUIRE_MESSAGE(panel.instantiate(afterDelete, {}, {}, &error), error);
    for (const auto [entity, name] : afterDelete.registry().view<const hbn::Name>().each()) {
        (void)entity;
        CHECK(name.value != "Added");
    }
}

TEST_CASE("editor prefab instance rebuilds from template") {
    hbn::World templateWorld;
    const hbn::PersistentId templateRoot =
        templateWorld.commands().create({}, [&templateWorld](const entt::entity entity) {
            templateWorld.registry().emplace<hbn::Name>(entity, hbn::Name{"PrefabRoot"});
            templateWorld.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    templateWorld.endFrame();
    const hbn::PersistentId templateChild =
        templateWorld.commands().create(templateRoot, [&templateWorld](const entt::entity entity) {
            templateWorld.registry().emplace<hbn::Name>(entity, hbn::Name{"PrefabChild"});
            templateWorld.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    templateWorld.endFrame();
    auto& templateChildren =
        templateWorld.registry().get_or_emplace<hbn::Children>(templateWorld.lookup(templateRoot));
    templateChildren.value.push_back(templateWorld.lookup(templateChild));

    hbn::editor::EditorPrefabPanel panel;
    std::string error;
    REQUIRE_MESSAGE(panel.createFromSelection(templateWorld, templateRoot, &error), error);

    hbn::World world;
    const hbn::PersistentId sceneRoot =
        world.commands().create({}, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::Name>(entity, hbn::Name{"Scene"});
        });
    world.endFrame();
    hbn::LocalTransform instanceTransform;
    instanceTransform.position = {5.0F, 6.0F, 7.0F};
    hbn::PersistentId instanceRoot;
    REQUIRE_MESSAGE(panel.instantiate(world, sceneRoot, instanceTransform, &error, &instanceRoot),
                    error);
    const hbn::PersistentId extra =
        world.commands().create(instanceRoot, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::Name>(entity, hbn::Name{"Extra"});
            world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    world.endFrame();
    auto& instanceChildren =
        world.registry().get_or_emplace<hbn::Children>(world.lookup(instanceRoot));
    instanceChildren.value.push_back(world.lookup(extra));

    hbn::PersistentId rebuiltRoot;
    hbn::scene::PrefabInstanceStats stats;
    REQUIRE_MESSAGE(panel.rebuildInstance(world, instanceRoot, &rebuiltRoot, &stats, &error),
                    error);
    CHECK(rebuiltRoot.valid());
    CHECK(rebuiltRoot != instanceRoot);
    CHECK((world.lookup(instanceRoot) == entt::null));
    CHECK(stats.entities == 2);
    const auto* rootTransform =
        world.registry().try_get<hbn::LocalTransform>(world.lookup(rebuiltRoot));
    REQUIRE(rootTransform != nullptr);
    CHECK(rootTransform->position.x == doctest::Approx(5.0F));
    const auto* sceneChildren = world.registry().try_get<hbn::Children>(world.lookup(sceneRoot));
    REQUIRE(sceneChildren != nullptr);
    CHECK(std::find(sceneChildren->value.begin(), sceneChildren->value.end(),
                    world.lookup(rebuiltRoot)) != sceneChildren->value.end());
    CHECK(std::find(sceneChildren->value.begin(), sceneChildren->value.end(),
                    world.lookup(instanceRoot)) == sceneChildren->value.end());
    bool foundChild = false;
    bool foundExtra = false;
    for (const auto [entity, name] : world.registry().view<const hbn::Name>().each()) {
        (void)entity;
        foundChild = foundChild || name.value == "PrefabChild";
        foundExtra = foundExtra || name.value == "Extra";
    }
    CHECK(foundChild);
    CHECK_FALSE(foundExtra);
    CHECK(world.registry().view<hbn::PrefabSource>().size() == 2);
}

TEST_CASE("editor prefab refresh reloads nested instances by guid") {
    const std::filesystem::path assetsRoot =
        std::filesystem::temp_directory_path() / "hbn_editor_nested_refresh";
    std::error_code fsError;
    std::filesystem::remove_all(assetsRoot, fsError);
    std::filesystem::create_directories(assetsRoot);

    hbn::World innerWorld;
    hbn::PersistentId innerRoot;
    hbn::PersistentId innerChild;
    innerRoot = innerWorld.commands().create({}, [&innerWorld](const entt::entity entity) {
        innerWorld.registry().emplace<hbn::Name>(entity, hbn::Name{"InnerRoot"});
        innerWorld.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
    });
    innerWorld.endFrame();
    innerChild = innerWorld.commands().create(innerRoot, [&innerWorld](const entt::entity entity) {
        innerWorld.registry().emplace<hbn::Name>(entity, hbn::Name{"InnerOld"});
        innerWorld.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
    });
    innerWorld.endFrame();
    auto& innerChildren =
        innerWorld.registry().get_or_emplace<hbn::Children>(innerWorld.lookup(innerRoot));
    innerChildren.value.push_back(innerWorld.lookup(innerChild));

    hbn::asset::AssetGuid innerGuid;
    innerGuid.bytes[0] = 0x61;
    hbn::scene::SceneData innerScene;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(innerWorld, {}, innerScene, &error), error);
    hbn::scene::Prefab innerTemplate;
    REQUIRE_MESSAGE(
        hbn::scene::Prefab::create(innerScene, innerRoot, innerGuid, innerTemplate, &error), error);
    auto savePrefab = [](const hbn::scene::Prefab& prefab, const std::filesystem::path& path,
                         std::string* saveError) {
        std::vector<std::byte> bytes;
        if (!prefab.encode(bytes, saveError)) {
            return false;
        }
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        if (!output) {
            if (saveError != nullptr) {
                *saveError = "could not write prefab";
            }
            return false;
        }
        output.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
        return static_cast<bool>(output);
    };
    const std::filesystem::path nestedPath = assetsRoot / "inner.hbnprefab";
    REQUIRE_MESSAGE(savePrefab(innerTemplate, nestedPath, &error), error);

    hbn::World outerWorld;
    const hbn::PersistentId outerRoot =
        outerWorld.commands().create({}, [&outerWorld](const entt::entity entity) {
            outerWorld.registry().emplace<hbn::Name>(entity, hbn::Name{"OuterRoot"});
            outerWorld.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    outerWorld.endFrame();
    hbn::asset::AssetGuid outerGuid;
    outerGuid.bytes[0] = 0x62;
    hbn::scene::SceneData outerScene;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(outerWorld, {}, outerScene, &error), error);
    hbn::scene::Prefab outerTemplate;
    REQUIRE_MESSAGE(
        hbn::scene::Prefab::create(outerScene, outerRoot, outerGuid, outerTemplate, &error), error);
    REQUIRE(outerTemplate.world() != nullptr);
    hbn::PersistentId nestedRoot = hbn::PersistentId::invalid();
    REQUIRE_MESSAGE(innerTemplate.instantiate(*outerTemplate.world(), outerTemplate.rootSourceId(),
                                              {}, &error, nullptr, &nestedRoot),
                    error);
    hbn::World world;
    hbn::PersistentId outerInstance;
    REQUIRE_MESSAGE(outerTemplate.instantiate(world, {}, {}, &error, nullptr, &outerInstance),
                    error);

    entt::entity nestedEntity = entt::null;
    for (const auto [entity, source] : world.registry().view<const hbn::PrefabSource>().each()) {
        if (source.root && source.guid == innerGuid) {
            nestedEntity = entity;
        }
    }
    REQUIRE((nestedEntity != entt::null));

    innerWorld.registry().get<hbn::Name>(innerWorld.lookup(innerChild)).value = "InnerNew";
    hbn::scene::SceneData modifiedScene;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(innerWorld, {}, modifiedScene, &error), error);
    hbn::scene::Prefab modifiedTemplate;
    REQUIRE_MESSAGE(
        hbn::scene::Prefab::create(modifiedScene, innerRoot, innerGuid, modifiedTemplate, &error),
        error);
    REQUIRE_MESSAGE(savePrefab(modifiedTemplate, nestedPath, &error), error);

    hbn::editor::EditorPrefabPanel panel;
    hbn::editor::EditorPrefabRefreshStats stats;
    REQUIRE_MESSAGE(panel.refreshNested(world, outerInstance, assetsRoot.string(), &stats, &error),
                    error);
    CHECK(stats.nested == 1);
    CHECK(stats.entities == 2);
    bool foundNew = false;
    bool foundOld = false;
    for (const auto [entity, name] : world.registry().view<const hbn::Name>().each()) {
        (void)entity;
        foundNew = foundNew || name.value == "InnerNew";
        foundOld = foundOld || name.value == "InnerOld";
    }
    CHECK(foundNew);
    CHECK_FALSE(foundOld);
    std::filesystem::remove_all(assetsRoot, fsError);
}

#endif
TEST_CASE("editor viewport ray intersects mesh triangles") {
    hbn::editor::EditorViewportRay ray;
    ray.origin = {0.25F, 0.25F, 2.0F};
    ray.direction = {0.0F, 0.0F, -1.0F};
    float distance = 0.0F;
    REQUIRE(hbn::editor::rayIntersectsTriangle(ray, {0.0F, 0.0F, 0.0F}, {1.0F, 0.0F, 0.0F},
                                               {0.0F, 1.0F, 0.0F}, &distance));
    CHECK(distance == doctest::Approx(2.0F));

    ray.origin = {1.5F, 0.25F, 2.0F};
    CHECK_FALSE(hbn::editor::rayIntersectsTriangle(ray, {0.0F, 0.0F, 0.0F}, {1.0F, 0.0F, 0.0F},
                                                   {0.0F, 1.0F, 0.0F}));
    ray.origin = {0.25F, 0.25F, 2.0F};
    ray.direction = {1.0F, 0.0F, 0.0F};
    CHECK_FALSE(hbn::editor::rayIntersectsTriangle(ray, {0.0F, 0.0F, 0.0F}, {1.0F, 0.0F, 0.0F},
                                                   {0.0F, 1.0F, 0.0F}));
}

TEST_CASE("editor viewport ray intersects the ground plane") {
    hbn::editor::EditorViewportRay ray;
    ray.origin = {1.0F, 2.0F, 3.0F};
    ray.direction = {0.0F, -1.0F, 2.0F};
    hbn::Vec3 point{};
    REQUIRE(hbn::editor::groundPlaneHit(ray, 0.0F, point));
    CHECK(point.x == doctest::Approx(1.0F));
    CHECK(point.y == doctest::Approx(0.0F));
    CHECK(point.z == doctest::Approx(7.0F));

    ray.direction = {1.0F, 0.0F, 0.0F};
    CHECK_FALSE(hbn::editor::groundPlaneHit(ray, 0.0F, point));
    ray.direction = {0.0F, 1.0F, 0.0F};
    CHECK_FALSE(hbn::editor::groundPlaneHit(ray, 0.0F, point));
}

TEST_CASE("editor dependency tree recurses with cycle protection") {
    const auto lookup = [](std::string_view address) {
        if (address == "material") {
            return std::vector<hbn::asset::AssetDependency>{
                hbn::asset::AssetDependency{{}, "texture", "TextureAsset"},
                hbn::asset::AssetDependency{{}, "missing", "RawAsset"}};
        }
        if (address == "texture") {
            return std::vector<hbn::asset::AssetDependency>{
                hbn::asset::AssetDependency{{}, "material", "MaterialAsset"}};
        }
        return std::vector<hbn::asset::AssetDependency>{};
    };
    const auto tree = hbn::editor::EditorAssetBrowser::buildDependencyTree("material", lookup, 3);
    REQUIRE(tree.size() == 3);
    CHECK(tree[0].address == "texture");
    CHECK(tree[0].depth == 0);
    CHECK(tree[1].address == "material");
    CHECK(tree[1].depth == 1);
    CHECK(tree[2].address == "missing");
    CHECK(tree[2].depth == 0);

    const auto shallow =
        hbn::editor::EditorAssetBrowser::buildDependencyTree("material", lookup, 1);
    REQUIRE(shallow.size() == 2);
    CHECK(shallow[0].depth == 0);
    CHECK(shallow[1].depth == 0);
}

TEST_CASE("editor asset drop adds a mesh entity under the selection") {
    hbn::World world;
    const hbn::PersistentId root = world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::Name>(entity, hbn::Name{"Scene"});
    });
    world.endFrame();

    hbn::editor::EditorAssetView asset;
    asset.guid.bytes[0] = 1;
    asset.address = "meshes/cube";
    asset.path = "meshes/cube.prca";
    asset.type = "MeshAsset";

    hbn::editor::EditorAssetDrop drop(world);
    std::string error;
    const hbn::PersistentId id = drop.addMesh(asset, root, &error);
    REQUIRE_MESSAGE(id.valid(), error);
    const entt::entity entity = world.lookup(id);
    REQUIRE((entity != entt::null));
    CHECK(world.registry().get<hbn::Name>(entity).value == "meshes/cube");
    CHECK((world.registry().try_get<hbn::LocalTransform>(entity) != nullptr));
    const auto* renderer = world.registry().try_get<hbn::MeshRenderer>(entity);
    REQUIRE(renderer != nullptr);
    CHECK(renderer->mesh == asset.guid);
    const auto* children = world.registry().try_get<hbn::Children>(world.lookup(root));
    REQUIRE(children != nullptr);
    CHECK(std::find(children->value.begin(), children->value.end(), entity) !=
          children->value.end());

    const hbn::PersistentId placed = drop.addMeshAt(asset, root, {2.0F, 0.0F, 3.0F}, &error);
    REQUIRE(placed.valid());
    const auto* placedTransform =
        world.registry().try_get<hbn::LocalTransform>(world.lookup(placed));
    REQUIRE(placedTransform != nullptr);
    CHECK(placedTransform->position.x == doctest::Approx(2.0F));
    CHECK(placedTransform->position.z == doctest::Approx(3.0F));

    asset.type = "TextureAsset";
    CHECK_FALSE(drop.addMesh(asset, root, &error).valid());
    CHECK(error.find("MeshAsset") != std::string::npos);
}

#if defined(HBN_EDITOR_HAS_PARCEL)
TEST_CASE("editor asset drop adds a vfx emitter under the selection") {
    hbn::World world;
    const hbn::PersistentId root = world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::Name>(entity, hbn::Name{"Scene"});
    });
    world.endFrame();

    hbn::editor::EditorAssetView asset;
    asset.address = "effects/impact.vfx.json";
    asset.path = "effects/impact.vfx.json";
    asset.type = "VfxEffectAsset";

    hbn::editor::EditorAssetDrop drop(world);
    std::string error;
    const hbn::PersistentId id = drop.addVfx(asset, root, &error);
    REQUIRE_MESSAGE(id.valid(), error);
    const entt::entity entity = world.lookup(id);
    REQUIRE((entity != entt::null));
    const auto* emitter = world.registry().try_get<hbn::vfx::VfxEmitter>(entity);
    REQUIRE(emitter != nullptr);
    CHECK(emitter->assetPath == asset.address);
    CHECK(emitter->effect.name == asset.address);
    const auto* children = world.registry().try_get<hbn::Children>(world.lookup(root));
    REQUIRE(children != nullptr);
    CHECK(std::find(children->value.begin(), children->value.end(), entity) !=
          children->value.end());

    const hbn::PersistentId placed = drop.addVfxAt(asset, root, {3.0F, 0.0F, 4.0F}, &error);
    REQUIRE(placed.valid());
    const auto* placedTransform =
        world.registry().try_get<hbn::LocalTransform>(world.lookup(placed));
    REQUIRE(placedTransform != nullptr);
    CHECK(placedTransform->position.x == doctest::Approx(3.0F));
    CHECK(placedTransform->position.z == doctest::Approx(4.0F));

    asset.type = "TextureAsset";
    CHECK_FALSE(drop.addVfx(asset, root, &error).valid());
    CHECK(error.find("VfxEffectAsset") != std::string::npos);
}

#if defined(HBN_EDITOR_HAS_VFX)
TEST_CASE("vfx asset editor loads, edits, saves, and reverts") {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_editor_vfx_asset_editor";
    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root, fsError);
    const std::filesystem::path path = root / "effect.vfx.json";

    hbn::editor::EditorVfxAssetEditor editor;
    std::string error;
    const std::string json = R"({
  "name": "editor effect",
  "emissionRate": 12,
  "lifetime": 1.5,
  "maxParticles": 32
})";
    REQUIRE_MESSAGE(editor.openJson(json, path.string(), &error), error);
    CHECK(editor.isOpen());
    CHECK_FALSE(editor.dirty());
    CHECK(editor.effect().name == "editor effect");
    CHECK(editor.validate(&error));
    CHECK_FALSE(editor.canUndo());
    CHECK_FALSE(editor.canRedo());

    editor.recordUndo();
    editor.effect().emissionRate = 24.0F;
    CHECK(editor.canUndo());
    REQUIRE(editor.undo());
    CHECK(editor.effect().emissionRate == doctest::Approx(12.0F));
    CHECK_FALSE(editor.dirty());
    CHECK(editor.canRedo());
    REQUIRE(editor.redo());
    CHECK(editor.effect().emissionRate == doctest::Approx(24.0F));
    CHECK(editor.dirty());
    editor.recordUndo();
    editor.metadata().gpuAssetPath = "temporary.vfxb";
    REQUIRE(editor.undo());
    CHECK(editor.metadata().gpuAssetPath.empty());
    REQUIRE(editor.redo());
    CHECK(editor.metadata().gpuAssetPath == "temporary.vfxb");
    editor.recordUndo();
    editor.effect().name = "changed";
    CHECK_FALSE(editor.canRedo());
    editor.effect().emissionRate = 24.0F;
    editor.metadata().gpuAssetPath = "effects/effect.vfxb";
    CHECK(editor.dirty());
    REQUIRE_MESSAGE(editor.saveAs(path.string(), &error), error);
    CHECK_FALSE(editor.dirty());
    CHECK(editor.sourcePath() == path.string());

    editor.effect().name = "temporary";
    CHECK(editor.dirty());
    CHECK(editor.revert());
    CHECK_FALSE(editor.dirty());
    CHECK_FALSE(editor.canUndo());
    CHECK_FALSE(editor.canRedo());
    CHECK(editor.effect().name == "changed");
    CHECK(editor.metadata().gpuAssetPath == "effects/effect.vfxb");

    editor.effect().name = "reloaded";
    REQUIRE_MESSAGE(editor.reload(&error), error);
    CHECK(editor.effect().name == "changed");
    CHECK_FALSE(editor.dirty());

    editor.effect().lifetime = 0.0F;
    CHECK_FALSE(editor.validate(&error));
    CHECK_FALSE(editor.save(&error));
    editor.close();
    CHECK_FALSE(editor.isOpen());
    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("vfx asset audit reports invalid and missing companion assets") {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_editor_vfx_audit";
    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root / "effects", fsError);

    hbn::vfx::VfxEffectDesc effect;
    effect.name = "audit";
    std::string error;
    REQUIRE_MESSAGE(hbn::vfx::saveVfxEffectAssetFile((root / "effects" / "good.vfx.json").string(),
                                                     effect, {}, true, &error),
                    error);
    hbn::vfx::VfxEffectAssetMetadata metadata;
    metadata.gpuAssetPath = "missing.vfxb";
    REQUIRE_MESSAGE(hbn::vfx::saveVfxEffectAssetFile((root / "effects" / "bad.vfx.json").string(),
                                                     effect, metadata, true, &error),
                    error);

    const hbn::editor::VfxAssetAuditResult audit = hbn::editor::auditVfxAssets(root.string());
    CHECK(audit.scanned == 2);
    CHECK(audit.valid == 1);
    REQUIRE(audit.issues.size() == 1);
    CHECK(audit.issues.front().path.find("bad.vfx.json") != std::string::npos);
    CHECK(audit.issues.front().message.find("missing GPU companion") != std::string::npos);
    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("vfx asset editor starts a new effect") {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_editor_vfx_asset_new";
    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root, fsError);

    hbn::editor::EditorVfxAssetEditor editor;
    hbn::vfx::VfxEffectDesc effect;
    effect.name = "New VFX";
    std::string error;
    REQUIRE_MESSAGE(editor.open(effect, {}, {}, &error), error);
    CHECK(editor.isOpen());
    CHECK(editor.sourcePath().empty());
    CHECK_FALSE(editor.dirty());
    CHECK_FALSE(editor.canUndo());
    CHECK_FALSE(editor.save(&error));
    CHECK(error.find("saveAs") != std::string::npos);

    const std::filesystem::path path = root / "new.vfx.json";
    REQUIRE_MESSAGE(editor.saveAs(path.string(), &error), error);
    CHECK(editor.sourcePath() == path.string());
    CHECK_FALSE(editor.dirty());
    editor.close();
    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("editor saves selected emitter as a vfx asset") {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_editor_vfx_asset_save";
    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root, fsError);

    hbn::World world;
    const hbn::PersistentId id = world.commands().create({}, [&world](const entt::entity entity) {
        hbn::vfx::VfxEmitter emitter;
        emitter.effect.name = "Sparks & Fire";
        emitter.effect.emissionRate = 24.0F;
        emitter.assetPath = "effects/old.vfxb";
        world.registry().emplace<hbn::vfx::VfxEmitter>(entity, emitter);
    });
    world.endFrame(0.0F);

    hbn::editor::EditorAssetDrop drop(world);
    std::string relative;
    std::string error;
    REQUIRE_MESSAGE(drop.saveVfxAsset(id, root.string(), &relative, &error), error);
    CHECK(relative == "effects/Sparks___Fire.vfx.json");
    auto* emitter = world.registry().try_get<hbn::vfx::VfxEmitter>(world.lookup(id));
    REQUIRE(emitter != nullptr);
    CHECK(emitter->assetPath == relative);

    hbn::vfx::VfxEffectDesc loaded;
    hbn::vfx::VfxEffectAssetMetadata metadata;
    REQUIRE_MESSAGE(
        hbn::vfx::loadVfxEffectAssetFile((root / relative).string(), loaded, metadata, &error),
        error);
    CHECK(loaded == emitter->effect);
    CHECK(metadata.gpuAssetPath == "effects/old.vfxb");

    REQUIRE_MESSAGE(drop.assignVfxAsset(id, root.string(), (root / relative).string(), &error),
                    error);
    emitter = world.registry().try_get<hbn::vfx::VfxEmitter>(world.lookup(id));
    REQUIRE(emitter != nullptr);
    CHECK(emitter->assetPath == relative);
    CHECK(emitter->effect.name == "Sparks & Fire");
    CHECK_FALSE(
        drop.assignVfxAsset(id, root.string(), (root / "missing.vfx.json").string(), &error));
    CHECK_FALSE(error.empty());

    CHECK_FALSE(drop.saveVfxAsset(hbn::PersistentId::invalid(), root.string(), nullptr, &error));
    CHECK_FALSE(error.empty());
    std::filesystem::remove_all(root, fsError);
}
#endif

TEST_CASE("editor asset browser scans and drops prefab assets") {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_editor_prefab_assets";
    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root / "prefabs");

    hbn::World templateWorld;
    const hbn::PersistentId templateRoot =
        templateWorld.commands().create({}, [&templateWorld](const entt::entity entity) {
            templateWorld.registry().emplace<hbn::Name>(entity, hbn::Name{"Hero"});
            templateWorld.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    templateWorld.endFrame();
    const hbn::PersistentId templateChild =
        templateWorld.commands().create(templateRoot, [&templateWorld](const entt::entity entity) {
            templateWorld.registry().emplace<hbn::Name>(entity, hbn::Name{"HeroChild"});
            templateWorld.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    templateWorld.endFrame();
    auto& templateChildren =
        templateWorld.registry().get_or_emplace<hbn::Children>(templateWorld.lookup(templateRoot));
    templateChildren.value.push_back(templateWorld.lookup(templateChild));

    hbn::editor::EditorPrefabPanel panel;
    std::string error;
    REQUIRE_MESSAGE(panel.createFromSelection(templateWorld, templateRoot, &error), error);
    REQUIRE_MESSAGE(panel.save((root / "prefabs/hero.hbnprefab").string(), &error), error);

    const auto prefabs = hbn::editor::EditorAssetBrowser::scanPrefabAssets(root.string());
    REQUIRE(prefabs.size() == 1);
    CHECK(prefabs[0].address == "prefabs/hero.hbnprefab");
    CHECK(prefabs[0].type == "PrefabAsset");
    CHECK_FALSE(prefabs[0].path.empty());
    const hbn::editor::EditorAssetView selected = prefabs[0];

    hbn::World world;
    const hbn::PersistentId parent =
        world.commands().create({}, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::Name>(entity, hbn::Name{"Scene"});
        });
    world.endFrame();
    hbn::editor::EditorAssetDrop drop(world);
    const hbn::PersistentId instance =
        drop.addPrefabAt(selected, parent, {4.0F, 0.0F, 5.0F}, &error);
    REQUIRE_MESSAGE(instance.valid(), error);
    REQUIRE((world.lookup(instance) != entt::null));
    CHECK(world.registry().get<hbn::Name>(world.lookup(instance)).value == "Hero");
    const auto* transform = world.registry().try_get<hbn::LocalTransform>(world.lookup(instance));
    REQUIRE(transform != nullptr);
    CHECK(transform->position.x == doctest::Approx(4.0F));
    CHECK(transform->position.z == doctest::Approx(5.0F));
    CHECK(world.registry().view<hbn::PrefabSource>().size() == 2);

    hbn::editor::EditorAssetView texture = selected;
    texture.type = "TextureAsset";
    CHECK_FALSE(drop.addPrefab(texture, parent, &error).valid());
    CHECK(error.find("PrefabAsset") != std::string::npos);

    std::filesystem::remove_all(root, fsError);
}
#endif

TEST_CASE("editor asset browser scans vfx effect assets") {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_editor_vfx_assets";
    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root / "effects", fsError);
    REQUIRE_FALSE(fsError);

    const auto writeFile = [&root](const char* name) {
        std::ofstream file(root / name, std::ios::binary);
        file << "{}";
        return static_cast<bool>(file);
    };
    REQUIRE(writeFile("effects/impact.vfx.json"));
    REQUIRE(writeFile("effects/Upper.VFX.JSON"));
    REQUIRE(writeFile("effects/notes.json"));

    const auto items = hbn::editor::EditorAssetBrowser::scanVfxAssets(root.string());
    REQUIRE(items.size() == 2);
    CHECK(items[0].type == "VfxEffectAsset");
    CHECK(items[1].type == "VfxEffectAsset");
    const auto hasAddress = [&items](std::string_view address) {
        return std::any_of(items.begin(), items.end(),
                           [address](const auto& item) { return item.address == address; });
    };
    CHECK(hasAddress("effects/impact.vfx.json"));
    CHECK(hasAddress("effects/Upper.VFX.JSON"));
    CHECK_FALSE(hasAddress("effects/notes.json"));
    CHECK_FALSE(items[0].path.empty());

    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("editor asset browser scans timeline assets") {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_editor_timeline_assets";
    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root / "timelines", fsError);
    REQUIRE_FALSE(fsError);

    const auto writeFile = [&root](const char* name) {
        std::ofstream file(root / name, std::ios::binary);
        file << "{}";
        return static_cast<bool>(file);
    };
    REQUIRE(writeFile("timelines/hero.timeline.json"));
    REQUIRE(writeFile("timelines/Upper.TIMELINE.JSON"));
    REQUIRE(writeFile("timelines/hero.curves.json"));
    REQUIRE(writeFile("timelines/notes.json"));

    const auto items = hbn::editor::EditorAssetBrowser::scanTimelineAssets(root.string());
    REQUIRE(items.size() == 2);
    CHECK(items[0].type == "TimelineAsset");
    CHECK(items[1].type == "TimelineAsset");
    const auto hasAddress = [&items](std::string_view address) {
        return std::any_of(items.begin(), items.end(),
                           [address](const auto& item) { return item.address == address; });
    };
    CHECK(hasAddress("timelines/hero.timeline.json"));
    CHECK(hasAddress("timelines/Upper.TIMELINE.JSON"));
    CHECK_FALSE(hasAddress("timelines/hero.curves.json"));
    CHECK_FALSE(hasAddress("timelines/notes.json"));
    CHECK_FALSE(items[0].path.empty());

    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("editor asset browser promotes packaged timeline text assets") {
    std::vector<hbn::asset::AssetInfo> assets(4);
    assets[0].address = "timelines/hero.timeline.json";
    assets[0].type = "TextAsset";
    assets[1].address = "timelines/Upper.TIMELINE.JSON";
    assets[1].type = "TextAsset";
    assets[2].address = "timelines/hero.curves.json";
    assets[2].type = "TextAsset";
    assets[3].address = "timelines/hero.timeline.json#nested";
    assets[3].type = "TimelineAsset";

    hbn::editor::EditorAssetBrowser::promoteTimelineAssets(assets);
    CHECK(assets[0].type == "TimelineAsset");
    CHECK(assets[1].type == "TimelineAsset");
    CHECK(assets[2].type == "TextAsset");
    CHECK(assets[3].type == "TimelineAsset");
}

TEST_CASE("editor asset browser scans video and subtitle assets") {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_editor_video_assets";
    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root / "video", fsError);
    REQUIRE_FALSE(fsError);

    const auto writeFile = [&root](const char* name) {
        std::ofstream file(root / name, std::ios::binary);
        file << "data";
        return static_cast<bool>(file);
    };
    REQUIRE(writeFile("video/intro.webm"));
    REQUIRE(writeFile("video/Upper.WEBM"));
    REQUIRE(writeFile("video/intro.vtt"));
    REQUIRE(writeFile("video/notes.txt"));

    const auto items = hbn::editor::EditorAssetBrowser::scanVideoAssets(root.string());
    REQUIRE(items.size() == 3);
    const auto hasAddress = [&items](std::string_view address) {
        return std::any_of(items.begin(), items.end(),
                           [address](const auto& item) { return item.address == address; });
    };
    CHECK(hasAddress("video/intro.webm"));
    CHECK(hasAddress("video/Upper.WEBM"));
    CHECK(hasAddress("video/intro.vtt"));
    CHECK_FALSE(hasAddress("video/notes.txt"));
    const auto findAddress = [&items](std::string_view address) {
        return std::find_if(items.begin(), items.end(),
                            [address](const auto& item) { return item.address == address; });
    };
    REQUIRE(findAddress("video/intro.webm") != items.end());
    CHECK(findAddress("video/intro.webm")->type == "VideoAsset");
    REQUIRE(findAddress("video/Upper.WEBM") != items.end());
    CHECK(findAddress("video/Upper.WEBM")->type == "VideoAsset");
    REQUIRE(findAddress("video/intro.vtt") != items.end());
    CHECK(findAddress("video/intro.vtt")->type == "SubtitleAsset");
    CHECK_FALSE(items[0].path.empty());

    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("editor asset browser filters manifest entries") {
    std::vector<hbn::asset::AssetInfo> assets(3);
    assets[0].address = "textures/grid";
    assets[0].path = "textures/grid.prca";
    assets[0].type = "TextureAsset";
    assets[1].address = "meshes/cube";
    assets[1].path = "meshes/cube.prca";
    assets[1].type = "MeshAsset";
    assets[2].address = "materials/debug";
    assets[2].path = "materials/debug.prca";
    assets[2].type = "MaterialAsset";

    const auto all = hbn::editor::EditorAssetBrowser::filterItems(assets, "");
    REQUIRE(all.size() == 3);
    CHECK(all[0].address == "materials/debug");
    CHECK(all[1].address == "meshes/cube");
    CHECK(all[2].address == "textures/grid");

    const auto meshes = hbn::editor::EditorAssetBrowser::filterItems(assets, "MESH");
    REQUIRE(meshes.size() == 1);
    CHECK(meshes[0].address == "meshes/cube");
    CHECK(meshes[0].type == "MeshAsset");

    const auto paths = hbn::editor::EditorAssetBrowser::filterItems(assets, "materials/");
    REQUIRE(paths.size() == 1);
    CHECK(paths[0].address == "materials/debug");

    CHECK(hbn::editor::EditorAssetBrowser::filterItems(assets, "missing").empty());
}

TEST_CASE("editor asset browser groups generated sprite sub-assets by sheet") {
    std::vector<hbn::asset::AssetInfo> assets(4);
    assets[0].address = "sheets/hero.spritesheet";
    assets[0].type = "SpriteAsset";
    assets[1].address = "sheets/hero.spritesheet#frame_b";
    assets[1].type = "SpriteAsset";
    assets[2].address = "sheets/hero.spritesheet#frame_a";
    assets[2].type = "SpriteAsset";
    assets[3].address = "meshes/cube";
    assets[3].type = "MeshAsset";

    CHECK(hbn::editor::EditorAssetBrowser::sheetAddress("sheets/hero.spritesheet") ==
          "sheets/hero.spritesheet");
    CHECK(hbn::editor::EditorAssetBrowser::sheetAddress("sheets/hero.spritesheet#frame_a") ==
          "sheets/hero.spritesheet");
    CHECK(hbn::editor::EditorAssetBrowser::sheetAddress("meshes/cube").empty());

    const auto items = hbn::editor::EditorAssetBrowser::filterItems(assets, "");
    REQUIRE(items.size() == 4);
    CHECK(items[0].address == "meshes/cube");
    CHECK(items[0].sheet.empty());
    CHECK(items[1].address == "sheets/hero.spritesheet");
    CHECK(items[2].address == "sheets/hero.spritesheet#frame_a");
    CHECK(items[3].address == "sheets/hero.spritesheet#frame_b");
    CHECK(items[1].sheet == "sheets/hero.spritesheet");
    CHECK(items[2].sheet == "sheets/hero.spritesheet");
    CHECK(items[3].sheet == "sheets/hero.spritesheet");
}

TEST_CASE("editor asset browser scans spritesheet sources") {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_editor_spritesheet_sources";
    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root / "assets", fsError);
    {
        std::ofstream output(root / "assets" / "hero.spritesheet");
        output << "{\"texture\":\"hero.png\",\"sprites\":[]}\n";
    }
    const auto items = hbn::editor::EditorAssetBrowser::scanSpriteSheetAssets(root.string());
    REQUIRE(items.size() == 1);
    CHECK(items[0].address == "assets/hero.spritesheet");
    CHECK(items[0].type == "SpriteSheetAsset");
    CHECK(items[0].sheet == "assets/hero.spritesheet");
    CHECK(items[0].path.find("hero.spritesheet") != std::string::npos);
    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("sprite sheet document validates, edits, and resolves alignment pivots") {
    hbn::editor::SpriteSheetDocument document;
    document.texture = "hero.tga";
    document.pixelsPerUnit = 16.0F;

    hbn::editor::SpriteSheetEntry entry;
    entry.id = "frame_a";
    entry.name = "A";
    entry.rect = {0.0F, 0.0F, 2.0F, 2.0F};
    entry.alignment = hbn::editor::SpriteAlignment::TopLeft;
    entry.border = {1.0F, 0.0F, 1.0F, 0.0F};
    REQUIRE(document.addEntry(entry));
    CHECK(document.sprites[0].pivot == (hbn::Vec2{0.0F, 1.0F}));
    std::string error;
    CHECK(document.validate(&error));
    CHECK(error.empty());

    hbn::editor::SpriteSheetEntry second;
    second.name = "Frame B";
    second.rect = {2.0F, 0.0F, 2.0F, 2.0F};
    REQUIRE(document.addEntry(second));
    CHECK(document.sprites[1].id == "frame_b");
    CHECK(document.sprites[1].name == "Frame B");

    CHECK(document.renameEntry("frame_b", "B"));
    CHECK_FALSE(document.renameEntry("frame_b", "A"));
    CHECK(document.setPivot("frame_a", {0.25F, 0.75F}));
    CHECK(document.sprites[0].alignment == hbn::editor::SpriteAlignment::Custom);
    CHECK(document.sprites[0].pivot == (hbn::Vec2{0.25F, 0.75F}));
    CHECK(document.setAlignment("frame_a", hbn::editor::SpriteAlignment::BottomRight));
    CHECK(document.sprites[0].pivot == (hbn::Vec2{1.0F, 0.0F}));
    CHECK(document.setRect("frame_a", {0.0F, 0.0F, 4.0F, 4.0F}));
    CHECK(document.sprites[0].pivot == (hbn::Vec2{1.0F, 0.0F}));
    CHECK_FALSE(document.setBorder("frame_a", {3.0F, 0.0F, 3.0F, 0.0F}, &error));
    CHECK(error.find("border") != std::string::npos);
    CHECK(document.removeEntry("frame_b"));
    CHECK_FALSE(document.removeEntry("frame_b"));

    hbn::editor::SpriteSheetDocument duplicate;
    duplicate.texture = "hero.tga";
    duplicate.sprites.push_back(document.sprites[0]);
    duplicate.sprites.push_back(document.sprites[0]);
    CHECK_FALSE(duplicate.validate(&error));
}

TEST_CASE("sprite sheet grid slicing creates deterministic cells") {
    hbn::editor::SpriteSheetDocument document;
    document.texture = "hero.png";
    document.textureWidth = 16;
    document.textureHeight = 16;
    document.pixelsPerUnit = 16.0F;

    std::string error;
    REQUIRE(document.sliceGridByCellSize(4.0F, 4.0F));
    REQUIRE(document.sprites.size() == 16);
    CHECK(document.sprites.front().rect == (hbn::Vec4{0.0F, 0.0F, 4.0F, 4.0F}));
    CHECK(document.sprites.back().rect == (hbn::Vec4{12.0F, 12.0F, 4.0F, 4.0F}));
    CHECK(document.sprites.front().id == "sprite_0");
    CHECK(document.sprites.back().name == "sprite_15");
    CHECK(document.validate(&error));

    REQUIRE(document.sliceGridByCellCount(4, 4));
    REQUIRE(document.sprites.size() == 16);
    CHECK(document.sprites[5].rect == (hbn::Vec4{4.0F, 4.0F, 4.0F, 4.0F}));

    document.textureWidth = 4;
    document.textureHeight = 4;
    REQUIRE(document.sliceGridByCellCount(4, 4, "pixel"));
    REQUIRE(document.sprites.size() == 16);
    CHECK(document.sprites.front().rect == (hbn::Vec4{0.0F, 0.0F, 1.0F, 1.0F}));
    CHECK(document.sprites.back().rect == (hbn::Vec4{3.0F, 3.0F, 1.0F, 1.0F}));
    CHECK(document.validate(&error));

    document.textureWidth = 10;
    document.textureHeight = 16;
    CHECK_FALSE(document.sliceGridByCellSize(11.0F, 4.0F, "cell"));
    CHECK(document.sprites.size() == 16);

    document.textureWidth = 0;
    CHECK_FALSE(document.sliceGridByCellCount(4, 4, "cell", 0.0F, 0.0F, {}, true, &error));
    CHECK(error.find("texture size") != std::string::npos);
}

TEST_CASE("sprite sheet json round trips edits") {
    hbn::editor::SpriteSheetDocument document;
    document.texture = "assets/hero.png";
    document.pixelsPerUnit = 16.0F;
    document.textureWidth = 16;
    document.textureHeight = 16;
    REQUIRE(document.sliceGridByCellCount(4, 4));
    REQUIRE(document.setPivot("sprite_5", {0.25F, 0.75F}));
    REQUIRE(document.setBorder("sprite_5", {1.0F, 1.0F, 1.0F, 1.0F}));
    REQUIRE(document.setAlignment("sprite_6", hbn::editor::SpriteAlignment::TopRight));
    REQUIRE(document.renameEntry("sprite_7", "quoted \"name\""));

    std::string json;
    std::string error;
    REQUIRE(hbn::editor::saveSpriteSheetJson(document, json, true, &error));
    CHECK(json.find("\"texture\"") != std::string::npos);
    CHECK(json.find("quoted \\\"name\\\"") != std::string::npos);

    hbn::editor::SpriteSheetDocument loaded;
    REQUIRE(hbn::editor::loadSpriteSheetJson(json, loaded, &error));
    CHECK(loaded.texture == document.texture);
    CHECK(loaded.pixelsPerUnit == doctest::Approx(document.pixelsPerUnit));
    REQUIRE(loaded.sprites.size() == document.sprites.size());
    for (std::size_t index = 0; index < document.sprites.size(); ++index) {
        CHECK(loaded.sprites[index].id == document.sprites[index].id);
        CHECK(loaded.sprites[index].name == document.sprites[index].name);
        CHECK(loaded.sprites[index].rect == document.sprites[index].rect);
        CHECK(loaded.sprites[index].pivot == document.sprites[index].pivot);
        CHECK(loaded.sprites[index].alignment == document.sprites[index].alignment);
        CHECK(loaded.sprites[index].border == document.sprites[index].border);
    }

    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "hbn_editor_spritesheet_roundtrip.spritesheet";
    REQUIRE(hbn::editor::saveSpriteSheetFile(document, path.string(), true, &error));
    hbn::editor::SpriteSheetDocument fromFile;
    REQUIRE(hbn::editor::loadSpriteSheetFile(path.string(), fromFile, &error));
    CHECK(fromFile.sprites == document.sprites);
    std::error_code removeError;
    std::filesystem::remove(path, removeError);
}

TEST_CASE("sprite sheet stores versioned outline and physics polygons") {
    hbn::editor::SpriteSheetDocument document;
    document.texture = "hero.png";
    document.textureWidth = 16;
    document.textureHeight = 16;
    hbn::editor::SpriteSheetEntry entry;
    entry.id = "hero";
    entry.name = "Hero";
    entry.rect = {0.0F, 0.0F, 8.0F, 8.0F};
    REQUIRE(document.addEntry(entry));
    REQUIRE(document.setOutline("hero", {{0.0F, 0.0F}, {1.0F, 0.0F}, {1.0F, 1.0F}, {0.0F, 1.0F}}));
    REQUIRE(document.setPhysicsShape("hero", {{0.25F, 0.25F}, {0.75F, 0.25F}, {0.5F, 0.75F}}));
    std::string error;
    CHECK(document.validate(&error));

    std::string json;
    REQUIRE(hbn::editor::saveSpriteSheetJson(document, json, true, &error));
    CHECK(json.find("\"version\": 8") != std::string::npos);
    CHECK(json.find("\"outline\"") != std::string::npos);
    CHECK(json.find("\"physicsShape\"") != std::string::npos);

    hbn::editor::SpriteSheetDocument loaded;
    REQUIRE(hbn::editor::loadSpriteSheetJson(json, loaded, &error));
    REQUIRE(loaded.sprites.size() == 1);
    CHECK(loaded.sprites[0].outline == document.sprites[0].outline);
    CHECK(loaded.sprites[0].physicsShape == document.sprites[0].physicsShape);

    CHECK_FALSE(
        document.setPhysicsShape("hero", {{0.0F, 0.0F}, {2.0F, 0.0F}, {0.0F, 1.0F}}, &error));
    CHECK(error.find("normalized") != std::string::npos);

    const std::string legacy = R"({
        "version": 1,
        "texture": "hero.png",
        "sprites": [{"id": "hero", "name": "Hero", "rect": [0, 0, 8, 8]}]
    })";
    REQUIRE(hbn::editor::loadSpriteSheetJson(legacy, loaded, &error));
    REQUIRE(loaded.sprites.size() == 1);
    CHECK(loaded.sprites[0].outline.empty());
    CHECK(loaded.sprites[0].physicsShape.empty());
}

TEST_CASE("sprite sheet round-trips disconnected physics shapes") {
    hbn::editor::SpriteSheetDocument document;
    document.texture = "hero.png";
    document.textureWidth = 16;
    document.textureHeight = 16;
    hbn::editor::SpriteSheetEntry entry;
    entry.id = "hero";
    entry.name = "Hero";
    entry.rect = {0.0F, 0.0F, 8.0F, 8.0F};
    REQUIRE(document.addEntry(entry));
    const std::vector<std::vector<hbn::Vec2>> shapes = {
        {{0.1F, 0.1F}, {0.4F, 0.1F}, {0.4F, 0.4F}},
        {{0.6F, 0.6F}, {0.9F, 0.6F}, {0.9F, 0.9F}},
    };
    std::string error;
    REQUIRE_MESSAGE(document.setPhysicsShapes("hero", shapes, &error), error);
    CHECK(document.find("hero")->physicsShape == shapes.front());
    CHECK(document.find("hero")->physicsShapes == shapes);
    CHECK(document.validate(&error));

    std::string json;
    REQUIRE_MESSAGE(hbn::editor::saveSpriteSheetJson(document, json, true, &error), error);
    CHECK(json.find("\"version\": 8") != std::string::npos);
    CHECK(json.find("\"physicsShapes\"") != std::string::npos);
    CHECK(json.find("\"physicsShape\":") == std::string::npos);
    hbn::editor::SpriteSheetDocument loaded;
    REQUIRE_MESSAGE(hbn::editor::loadSpriteSheetJson(json, loaded, &error), error);
    REQUIRE(loaded.sprites.size() == 1U);
    CHECK(loaded.sprites[0].physicsShapes == shapes);
    CHECK(loaded.sprites[0].physicsShape == shapes.front());

    CHECK_FALSE(
        document.setPhysicsShapes("hero", {{{0.0F, 0.0F}, {2.0F, 0.0F}, {0.0F, 1.0F}}}, &error));
    CHECK(error.find("normalized") != std::string::npos);
    CHECK(document.find("hero")->physicsShapes == shapes);
}

TEST_CASE("sprite sheet stores secondary texture bindings") {
    hbn::editor::SpriteSheetDocument document;
    document.texture = "hero.png";
    document.textureWidth = 16;
    document.textureHeight = 16;
    hbn::editor::SpriteSheetEntry entry;
    entry.id = "hero";
    entry.name = "Hero";
    entry.rect = {0.0F, 0.0F, 8.0F, 8.0F};
    REQUIRE(document.addEntry(entry));

    hbn::editor::SpriteSecondaryTexture normal{"_NormalMap", "assets/hero_normal.png"};
    REQUIRE(document.addSecondaryTexture(normal));
    REQUIRE(document.addSecondaryTexture({"_MaskTex", "assets/hero_mask.png"}));
    REQUIRE(document.addSecondaryTexture({"_AlphaTex", "assets/hero_alpha.png"}));
    CHECK(document.secondaryTextures.size() == 3U);
    CHECK_FALSE(document.addSecondaryTexture({"_NormalMap", "assets/other.png"}));
    CHECK_FALSE(document.addSecondaryTexture({"_MainTex", "assets/main.png"}));
    CHECK_FALSE(document.addSecondaryTexture({"_Empty", ""}));
    CHECK(document.secondaryTextures.size() == 3U);

    std::string json;
    std::string error;
    REQUIRE(hbn::editor::saveSpriteSheetJson(document, json, true, &error));
    CHECK(json.find("\"version\": 8") != std::string::npos);
    CHECK(json.find("\"secondaryTextures\"") != std::string::npos);
    CHECK(json.find("\"_NormalMap\"") != std::string::npos);
    CHECK(json.find("\"_AlphaTex\"") != std::string::npos);

    hbn::editor::SpriteSheetDocument loaded;
    REQUIRE(hbn::editor::loadSpriteSheetJson(json, loaded, &error));
    CHECK(loaded.secondaryTextures == document.secondaryTextures);

    const std::string legacy = R"({
        "version": 2,
        "texture": "hero.png",
        "sprites": [{"id": "hero", "name": "Hero", "rect": [0, 0, 8, 8]}]
    })";
    REQUIRE(hbn::editor::loadSpriteSheetJson(legacy, loaded, &error));
    CHECK(loaded.secondaryTextures.empty());

    REQUIRE(document.removeSecondaryTexture(1));
    CHECK(document.secondaryTextures.size() == 2U);
    CHECK_FALSE(document.removeSecondaryTexture(3));

    REQUIRE(document.setSecondaryTextures({}));
    for (std::size_t index = 0; index < hbn::editor::kMaxSpriteSecondaryTextures; ++index) {
        REQUIRE(document.addSecondaryTexture(
            {"_Texture" + std::to_string(index), "assets/tex" + std::to_string(index) + ".png"}));
    }
    CHECK_FALSE(document.addSecondaryTexture({"_Overflow", "assets/overflow.png"}));
}

TEST_CASE("sprite sheet stores versioned bones and resolves local poses") {
    hbn::editor::SpriteSheetDocument document;
    document.texture = "hero.png";
    document.textureWidth = 16;
    document.textureHeight = 16;
    hbn::editor::SpriteSheetEntry entry;
    entry.id = "hero";
    entry.name = "Hero";
    entry.rect = {0.0F, 0.0F, 8.0F, 8.0F};
    REQUIRE(document.addEntry(entry));

    REQUIRE(document.addBone("hero", {"root", "Root", "", {2.0F, 2.0F}, 0.0F, 2.0F}));
    REQUIRE(document.addBone("hero", {"tip", "Tip", "root", {2.0F, 0.0F}, 90.0F, 1.0F}));
    const hbn::editor::SpriteSheetEntry* saved = document.find("hero");
    REQUIRE(saved != nullptr);
    REQUIRE(saved->bones.size() == 2U);

    std::vector<hbn::editor::SpriteBonePose> poses;
    std::string error;
    REQUIRE(hbn::editor::computeSpriteBonePoses(*saved, poses, &error));
    REQUIRE(poses.size() == 2U);
    CHECK(poses[0].head == (hbn::Vec2{2.0F, 2.0F}));
    CHECK(poses[0].tail.x == doctest::Approx(4.0F));
    CHECK(poses[0].tail.y == doctest::Approx(2.0F));
    CHECK(poses[1].head.x == doctest::Approx(4.0F));
    CHECK(poses[1].head.y == doctest::Approx(2.0F));
    CHECK(poses[1].tail.x == doctest::Approx(4.0F));
    CHECK(poses[1].tail.y == doctest::Approx(3.0F));

    CHECK_FALSE(document.addBone("hero", {"root", "Other", "", {0.0F, 0.0F}, 0.0F, 1.0F}));
    CHECK_FALSE(document.addBone("hero", {"other", "Other", "missing", {0.0F, 0.0F}, 0.0F, 1.0F}));
    CHECK_FALSE(document.addBone("hero", {"zero", "Zero", "", {0.0F, 0.0F}, 0.0F, 0.0F}));
    REQUIRE(document.addBone("hero", {"leaf", "Leaf", "tip", {0.0F, 0.0F}, 0.0F, 1.0F}));
    CHECK_FALSE(document.updateBone("hero", "root",
                                    {"root", "Root", "leaf", {2.0F, 2.0F}, 0.0F, 2.0F}, &error));

    std::string json;
    REQUIRE(hbn::editor::saveSpriteSheetJson(document, json, true, &error));
    CHECK(json.find("\"version\": 8") != std::string::npos);
    CHECK(json.find("\"bones\"") != std::string::npos);
    CHECK(json.find("\"parent\": \"root\"") != std::string::npos);
    hbn::editor::SpriteSheetDocument loaded;
    REQUIRE(hbn::editor::loadSpriteSheetJson(json, loaded, &error));
    REQUIRE(loaded.sprites.size() == 1U);
    CHECK(loaded.sprites[0].bones == saved->bones);

    const std::string legacy = R"({
        "version": 3,
        "texture": "hero.png",
        "sprites": [{"id": "hero", "name": "Hero", "rect": [0, 0, 8, 8]}]
    })";
    REQUIRE(hbn::editor::loadSpriteSheetJson(legacy, loaded, &error));
    CHECK(loaded.sprites[0].bones.empty());

    hbn::editor::EditorSpriteEditor editor;
    REQUIRE(editor.open(document, "hero.spritesheet", &error));
    std::vector<hbn::editor::SpriteBone> onlyRoot{saved->bones.front()};
    REQUIRE(editor.setBones("hero", onlyRoot, &error));
    CHECK(editor.document().find("hero")->bones.size() == 1U);
    REQUIRE(editor.undo());
    CHECK(editor.document().find("hero")->bones.size() == 3U);
    REQUIRE(editor.redo());
    CHECK(editor.document().find("hero")->bones.size() == 1U);
}

TEST_CASE("sprite sheet auto-weights and round-trips a skin lattice") {
    hbn::editor::SpriteSheetDocument document;
    document.texture = "hero.png";
    document.textureWidth = 32;
    document.textureHeight = 32;
    hbn::editor::SpriteSheetEntry entry;
    entry.id = "hero";
    entry.name = "Hero";
    entry.rect = hbn::Vec4{0.0F, 0.0F, 16.0F, 16.0F};
    entry.bones = {{"root", "Root", "", {4.0F, 8.0F}, 0.0F, 12.0F},
                   {"tip", "Tip", "root", {8.0F, 0.0F}, 45.0F, 4.0F}};
    REQUIRE_MESSAGE(document.addEntry(entry), "sprite entry was rejected");

    hbn::editor::SpriteSkin skin;
    std::string error;
    REQUIRE_MESSAGE(hbn::editor::autoWeightSpriteSkin(*document.find("hero"), 2, 2, skin, &error),
                    error);
    CHECK(skin.columns == 2U);
    CHECK(skin.rows == 2U);
    REQUIRE(skin.vertices.size() == 9U);
    for (const hbn::editor::SpriteSkinVertex& vertex : skin.vertices) {
        REQUIRE_FALSE(vertex.influences.empty());
        CHECK(vertex.influences.size() <= hbn::editor::kMaxSpriteSkinInfluences);
        float total = 0.0F;
        for (const hbn::editor::SpriteSkinWeight& influence : vertex.influences) {
            CHECK(influence.weight > 0.0F);
            CHECK((influence.boneId == "root" || influence.boneId == "tip"));
            total += influence.weight;
        }
        CHECK(total == doctest::Approx(1.0F));
    }
    REQUIRE_MESSAGE(document.setSkin("hero", skin, &error), error);
    REQUIRE_MESSAGE(document.validate(&error), error);

    std::string json;
    REQUIRE_MESSAGE(hbn::editor::saveSpriteSheetJson(document, json, true, &error), error);
    CHECK(json.find("\"version\": 8") != std::string::npos);
    CHECK(json.find("\"skin\"") != std::string::npos);
    hbn::editor::SpriteSheetDocument loaded;
    REQUIRE_MESSAGE(hbn::editor::loadSpriteSheetJson(json, loaded, &error), error);
    CHECK(loaded.sprites[0].skin == skin);

    hbn::editor::EditorSpriteEditor editor;
    REQUIRE_MESSAGE(editor.open(document, "hero.spritesheet", &error), error);
    REQUIRE(editor.select("hero"));
    const hbn::Vec4 heatmap =
        hbn::editor::spriteSkinHeatmapColor(*document.find("hero"), skin.vertices.front());
    CHECK(heatmap.w == 1.0F);
    CHECK(heatmap.x >= 0.0F);
    CHECK(heatmap.x <= 1.0F);
    REQUIRE_MESSAGE(editor.paintSelectedSkinWeight({0.0F, 0.0F}, "tip", 1.0F, 2.0F, &error), error);
    const hbn::editor::SpriteSkinVertex& painted =
        editor.document().find("hero")->skin.vertices.front();
    REQUIRE(painted.influences.size() == 1U);
    CHECK(painted.influences.front().boneId == "tip");
    CHECK(painted.influences.front().weight == doctest::Approx(1.0F));
    CHECK(editor.undo());
    CHECK(editor.document().find("hero")->skin == skin);
    CHECK_FALSE(editor.paintSelectedSkinWeight({0.0F, 0.0F}, "missing", 1.0F, 2.0F, &error));
    CHECK(editor.setSelectedSkin({}, &error));
    CHECK(editor.document().find("hero")->skin.empty());
    CHECK(editor.undo());
    CHECK(editor.document().find("hero")->skin == skin);
}

TEST_CASE("sprite editor generates a physics shape from alpha") {
    hbn::editor::SpriteSheetDocument document;
    document.texture = "hero.png";
    document.textureWidth = 8;
    document.textureHeight = 8;
    hbn::editor::SpriteSheetEntry entry;
    entry.id = "hero";
    entry.name = "Hero";
    entry.rect = {0.0F, 0.0F, 8.0F, 8.0F};
    REQUIRE_MESSAGE(document.addEntry(entry), "sprite entry was rejected");

    std::vector<std::uint8_t> rgba(8U * 8U * 4U, 0);
    for (int y = 2; y < 6; ++y) {
        for (int x = 2; x < 6; ++x) {
            rgba[(static_cast<std::size_t>(y) * 8U + x) * 4U + 3U] = 255;
        }
    }
    rgba[3U] = 255;

    hbn::editor::EditorSpriteEditor editor;
    std::string error;
    REQUIRE_MESSAGE(editor.open(document, "hero.spritesheet", &error), error);
    REQUIRE_MESSAGE(editor.setTextureImage(8, 8, std::move(rgba), &error), error);
    REQUIRE(editor.select("hero"));
    REQUIRE_MESSAGE(editor.generateSelectedPhysicsShapeFromAlpha(128, 0.5F, 256, &error), error);
    const hbn::editor::SpriteSheetEntry* generated = editor.selected();
    REQUIRE(generated != nullptr);
    CHECK(generated->physicsShape.size() == 4U);
    for (const hbn::Vec2& point : generated->physicsShape) {
        CHECK(point.x >= 0.25F);
        CHECK(point.x <= 0.75F);
        CHECK(point.y >= 0.25F);
        CHECK(point.y <= 0.75F);
    }
    REQUIRE(editor.undo());
    CHECK(editor.selected()->physicsShape.empty());

    REQUIRE_MESSAGE(editor.generateSelectedPhysicsShapesFromAlpha(128, 0.5F, 256, &error), error);
    const hbn::editor::SpriteSheetEntry* generatedAll = editor.selected();
    REQUIRE(generatedAll != nullptr);
    REQUIRE(generatedAll->physicsShapes.size() == 2U);
    CHECK(generatedAll->physicsShape == generatedAll->physicsShapes.front());
    CHECK(generatedAll->physicsShapes[0].size() == 4U);
    CHECK(generatedAll->physicsShapes[1].size() == 4U);
    REQUIRE(editor.undo());
    CHECK(editor.selected()->physicsShapes.empty());
    CHECK(editor.selected()->physicsShape.empty());

    REQUIRE_MESSAGE(
        editor.setSelectedPhysicsShape(
            {{0.0F, 0.0F}, {0.5F, 0.0F}, {1.0F, 0.0F}, {1.0F, 1.0F}, {0.5F, 1.0F}, {0.0F, 1.0F}},
            &error),
        error);
    REQUIRE_MESSAGE(editor.simplifySelectedPhysicsShape(0.0F, 256, &error), error);
    CHECK(editor.selected()->physicsShape.size() == 4U);
    REQUIRE(editor.undo());
    CHECK(editor.selected()->physicsShape.size() == 6U);

    REQUIRE_MESSAGE(editor.generateSelectedOutlineFromAlpha(128, 0.5F, 256, &error), error);
    CHECK(editor.selected()->outline.size() == 4U);
    REQUIRE(editor.undo());
    CHECK(editor.selected()->outline.empty());
}

TEST_CASE("sprite atlas packs deterministic pages and round trips settings") {
    hbn::editor::SpriteSheetDocument document;
    document.texture = "hero.png";
    document.textureWidth = 64;
    document.textureHeight = 64;
    REQUIRE(document.setAtlasSettings({16, 1}));
    CHECK(document.atlasSettings.mode == hbn::editor::SpriteAtlasMode::None);
    CHECK_FALSE(document.setAtlasSettings({8, 1}));
    CHECK_FALSE(document.setAtlasSettings({16, 8}));
    CHECK_FALSE(document.setAtlasSettings({16, 1, static_cast<hbn::editor::SpriteAtlasMode>(9)}));
    for (int index = 0; index < 4; ++index) {
        hbn::editor::SpriteSheetEntry entry;
        entry.id = "sprite_" + std::to_string(index);
        entry.name = "Sprite " + std::to_string(index);
        entry.rect = {static_cast<float>(index) * 8.0F, 0.0F, 8.0F, 8.0F};
        REQUIRE(document.addEntry(entry));
    }

    hbn::editor::SpriteAtlasLayout layout;
    std::string error;
    REQUIRE(hbn::editor::buildSpriteAtlasLayout(document, layout, &error));
    REQUIRE(layout.pages.size() == 4U);
    std::size_t entryCount = 0;
    for (const hbn::editor::SpriteAtlasPage& page : layout.pages) {
        CHECK(page.width == 16U);
        CHECK(page.height <= 16U);
        entryCount += page.entries.size();
        for (const hbn::editor::SpriteAtlasEntry& entry : page.entries) {
            CHECK(entry.rect.x >= 0.0F);
            CHECK(entry.rect.y >= 0.0F);
            CHECK(entry.rect.x + entry.rect.z <= static_cast<float>(page.width));
            CHECK(entry.rect.y + entry.rect.w <= static_cast<float>(page.height));
        }
    }
    CHECK(entryCount == 4U);

    std::string json;
    REQUIRE(hbn::editor::saveSpriteSheetJson(document, json, true, &error));
    CHECK(json.find("\"atlas\"") != std::string::npos);
    CHECK(json.find("\"mode\": \"none\"") != std::string::npos);
    CHECK(json.find("\"maxSize\": 16") != std::string::npos);
    hbn::editor::SpriteSheetDocument loaded;
    REQUIRE(hbn::editor::loadSpriteSheetJson(json, loaded, &error));
    CHECK(loaded.atlasSettings == document.atlasSettings);

    REQUIRE(hbn::editor::loadSpriteSheetJson(R"({
        "version": 6,
        "texture": "hero.png",
        "atlas": {"mode": "multi", "maxSize": 32, "padding": 1},
        "sprites": [{"id": "hero", "rect": [0, 0, 8, 8]}]
    })",
                                             loaded, &error));
    CHECK(loaded.atlasSettings ==
          (hbn::editor::SpriteAtlasSettings{32, 1, hbn::editor::SpriteAtlasMode::Multi}));
    REQUIRE(hbn::editor::loadSpriteSheetJson(R"({
        "version": 5,
        "texture": "hero.png",
        "atlas": {"maxSize": 32, "padding": 1},
        "sprites": [{"id": "hero", "rect": [0, 0, 8, 8]}]
    })",
                                             loaded, &error));
    CHECK(loaded.atlasSettings ==
          (hbn::editor::SpriteAtlasSettings{32, 1, hbn::editor::SpriteAtlasMode::None}));
    CHECK(hbn::editor::spriteAtlasModeName(hbn::editor::SpriteAtlasMode::Single) == "single");
    CHECK(hbn::editor::parseSpriteAtlasMode("MULTI") == hbn::editor::SpriteAtlasMode::Multi);
    CHECK_FALSE(hbn::editor::parseSpriteAtlasMode("invalid").has_value());
    CHECK_FALSE(hbn::editor::loadSpriteSheetJson(R"({
        "version": 6,
        "texture": "hero.png",
        "atlas": {"mode": "invalid"},
        "sprites": [{"id": "hero", "rect": [0, 0, 8, 8]}]
    })",
                                                 loaded, &error));
    CHECK(error.find("atlas.mode") != std::string::npos);

    hbn::editor::SpriteSheetEntry oversized;
    oversized.id = "oversized";
    oversized.name = "Oversized";
    oversized.rect = {0.0F, 0.0F, 20.0F, 20.0F};
    REQUIRE(document.addEntry(oversized));
    CHECK_FALSE(hbn::editor::buildSpriteAtlasLayout(document, layout, &error));
    CHECK(error.find("does not fit") != std::string::npos);
    REQUIRE(document.removeEntry("oversized"));

    hbn::editor::EditorSpriteEditor editor;
    REQUIRE(editor.open(document, "hero.spritesheet", &error));
    REQUIRE(editor.rebuildAtlas(&error));
    CHECK(editor.atlasLayoutValid());
    CHECK(editor.atlasLayout().pages.size() == 4U);
    REQUIRE(editor.setAtlasSettings({32, 0, hbn::editor::SpriteAtlasMode::Single}, &error));
    CHECK_FALSE(editor.atlasLayoutValid());
    REQUIRE(editor.undo());
    CHECK(editor.atlasSettings() == (hbn::editor::SpriteAtlasSettings{16, 1}));
}

TEST_CASE("editor sprite editor edits polygon shapes and round trips them") {
    hbn::editor::EditorSpriteEditor editor;
    REQUIRE(editor.openTexture("hero.png", 8, 8));
    REQUIRE(editor.addRect({0.0F, 0.0F, 4.0F, 4.0F}, "hero"));
    std::string error;
    REQUIRE(editor.addSelectedOutlinePoint({0.0F, 0.0F}, &error));
    REQUIRE(editor.addSelectedOutlinePoint({1.0F, 0.0F}, &error));
    REQUIRE(editor.addSelectedOutlinePoint({1.0F, 1.0F}, &error));
    CHECK(editor.selected()->outline.size() == 3);
    REQUIRE(editor.addSelectedPhysicsPoint({0.25F, 0.25F}, &error));
    REQUIRE(editor.addSelectedPhysicsPoint({0.75F, 0.25F}, &error));
    REQUIRE(editor.addSelectedPhysicsPoint({0.5F, 0.75F}, &error));
    REQUIRE(editor.moveSelectedPhysicsPoint(0, {0.2F, 0.2F}, &error));
    REQUIRE(editor.deleteSelectedPhysicsPoint(2, &error));
    CHECK(editor.selected()->physicsShape.size() == 2);
    REQUIRE(editor.addSelectedPhysicsPoint({0.5F, 0.7F}, &error));
    CHECK(editor.undo());
    CHECK(editor.selected()->physicsShape.size() == 2);
    CHECK(editor.redo());
    CHECK(editor.selected()->physicsShape.size() == 3);

    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "hbn_editor_sprite_polygon.spritesheet";
    REQUIRE(editor.saveFile(path.string(), true, &error));
    hbn::editor::EditorSpriteEditor reopened;
    REQUIRE(reopened.loadFile(path.string(), &error));
    const hbn::editor::SpriteSheetEntry* hero = reopened.document().find("hero");
    REQUIRE(hero != nullptr);
    CHECK(hero->outline.size() == 3);
    CHECK(hero->physicsShape.size() == 3);
    CHECK(hero->physicsShape[0] == (hbn::Vec2{0.2F, 0.2F}));
    std::error_code removeError;
    std::filesystem::remove(path, removeError);
}

TEST_CASE("editor sprite data provider exposes sprite rects and module lifecycle") {
    hbn::editor::EditorSpriteEditor editor;
    REQUIRE(editor.openTexture("hero.png", 8, 8));
    REQUIRE(editor.addRect({0.0F, 0.0F, 4.0F, 4.0F}, "hero"));

    hbn::editor::SpriteSheetDataProvider provider(editor);
    std::string error;
    REQUIRE(provider.initialize(&error));
    CHECK(provider.importMode() == hbn::editor::SpriteImportMode::Single);
    CHECK(provider.pixelsPerUnit() == doctest::Approx(100.0F));
    CHECK(provider.textureWidth() == 8U);
    CHECK(provider.textureHeight() == 8U);
    REQUIRE(provider.spriteRects().size() == 1U);
    CHECK(provider.hasDataProvider(hbn::editor::kSpriteSheetDataProviderId));
    CHECK(provider.hasDataProvider(hbn::editor::kSpriteSecondaryTextureDataProviderId));
    CHECK(provider.hasDataProvider(hbn::editor::kSpriteBoneDataProviderId));
    CHECK(provider.hasDataProvider(hbn::editor::kSpriteAtlasDataProviderId));
    CHECK(provider.dataProvider(hbn::editor::kEditorDataProviderId) == &editor);
    CHECK(provider.dataProvider("missing") == nullptr);
    auto* secondaryProvider = static_cast<hbn::editor::SpriteSecondaryTextureDataProvider*>(
        provider.dataProvider(hbn::editor::kSpriteSecondaryTextureDataProviderId));
    REQUIRE(secondaryProvider != nullptr);
    CHECK(secondaryProvider->secondaryTextures().empty());
    const std::array<hbn::editor::SpriteSecondaryTexture, 1> secondaryTextures{
        hbn::editor::SpriteSecondaryTexture{"_NormalMap", "assets/hero_normal.png"}};
    REQUIRE(secondaryProvider->setSecondaryTextures(secondaryTextures, &error));
    REQUIRE(secondaryProvider->secondaryTextures().size() == 1U);
    CHECK(secondaryProvider->secondaryTextures()[0].name == "_NormalMap");
    CHECK(editor.dirty());

    auto* boneProvider = static_cast<hbn::editor::SpriteBoneDataProvider*>(
        provider.dataProvider(hbn::editor::kSpriteBoneDataProviderId));
    REQUIRE(boneProvider != nullptr);
    CHECK(boneProvider->spriteBones("hero").empty());
    const std::array<hbn::editor::SpriteBone, 1> bones{
        hbn::editor::SpriteBone{"root", "Root", "", {2.0F, 2.0F}, 0.0F, 2.0F}};
    REQUIRE(boneProvider->setSpriteBones("hero", bones, &error));
    REQUIRE(boneProvider->spriteBones("hero").size() == 1U);
    CHECK(boneProvider->spriteBones("hero")[0].name == "Root");
    CHECK(boneProvider->spriteBones("missing").empty());

    auto* atlasProvider = static_cast<hbn::editor::SpriteAtlasDataProvider*>(
        provider.dataProvider(hbn::editor::kSpriteAtlasDataProviderId));
    REQUIRE(atlasProvider != nullptr);
    CHECK(atlasProvider->atlasSettings() == hbn::editor::SpriteAtlasSettings{});
    CHECK(atlasProvider->atlasLayout().pages.empty());
    REQUIRE(atlasProvider->setAtlasSettings({16, 0}, &error));
    REQUIRE(atlasProvider->rebuildAtlas(&error));
    CHECK(atlasProvider->atlasLayout().pages.size() == 1U);

    std::vector<hbn::editor::SpriteSheetEntry> replacements(provider.spriteRects().begin(),
                                                            provider.spriteRects().end());
    hbn::editor::SpriteSheetEntry second = replacements.front();
    second.id = "second";
    second.name = "Second";
    second.rect = {4.0F, 0.0F, 4.0F, 4.0F};
    replacements.push_back(second);
    REQUIRE(provider.setSpriteRects(replacements, &error));
    CHECK(provider.importMode() == hbn::editor::SpriteImportMode::Multiple);
    CHECK(provider.spriteRects().size() == 2U);
    CHECK(editor.dirty());

    std::vector<hbn::editor::SpriteSheetEntry> invalid = replacements;
    invalid[1].id = invalid[0].id;
    CHECK_FALSE(provider.setSpriteRects(invalid, &error));
    CHECK(error.find("duplicate") != std::string::npos);
    CHECK(provider.spriteRects().size() == 2U);

    REQUIRE(provider.apply(&error));
    CHECK_FALSE(editor.dirty());
    REQUIRE(provider.setSpriteRects(
        std::span<const hbn::editor::SpriteSheetEntry>(replacements.data(), 1U), &error));
    CHECK(provider.spriteRects().size() == 1U);
    REQUIRE(provider.revert(&error));
    CHECK(provider.spriteRects().size() == 2U);

    class TestModule final : public hbn::editor::SpriteEditorModule {
      public:
        explicit TestModule(std::string id, std::vector<std::string_view> required = {})
            : id_(std::move(id)), required_(std::move(required)) {}

        std::string_view id() const noexcept override { return id_; }
        std::string_view moduleName() const noexcept override { return id_; }
        std::vector<std::string_view> requiredDataProviders() const override { return required_; }
        bool activate(hbn::editor::SpriteEditorDataProvider&, std::string*) override {
            ++activations;
            return true;
        }
        void deactivate() noexcept override { ++deactivations; }
        bool apply(hbn::editor::SpriteEditorDataProvider&, std::string*) override {
            ++applies;
            return true;
        }
        bool revert(hbn::editor::SpriteEditorDataProvider&, std::string*) override {
            ++reverts;
            return true;
        }

        int activations = 0;
        int deactivations = 0;
        int applies = 0;
        int reverts = 0;

      private:
        std::string id_;
        std::vector<std::string_view> required_;
    };

    hbn::editor::SpriteEditorModuleRegistry registry;
    auto module = std::make_unique<TestModule>(
        "test", std::vector<std::string_view>{hbn::editor::kSpriteSheetDataProviderId});
    TestModule* modulePointer = module.get();
    REQUIRE(registry.registerModule(std::move(module), &error));
    CHECK(registry.size() == 1U);
    CHECK(registry.find("test") == modulePointer);
    CHECK(registry.canActivate("test", provider));
    CHECK_FALSE(registry.registerModule(std::make_unique<TestModule>("test"), &error));
    CHECK(error.find("already") != std::string::npos);

    auto needsMissing = std::make_unique<TestModule>(
        "needs", std::vector<std::string_view>{hbn::editor::kSpriteSheetDataProviderId, "weights"});
    REQUIRE(registry.registerModule(std::move(needsMissing), &error));
    CHECK_FALSE(registry.canActivate("needs", provider));
    std::string activateError;
    CHECK_FALSE(registry.activate("needs", provider, &activateError));
    CHECK(activateError.find("weights") != std::string::npos);

    REQUIRE(registry.activate("test", provider, &error));
    CHECK(registry.activeId() == "test");
    CHECK(modulePointer->activations == 1);
    REQUIRE(registry.applyActive(provider, &error));
    CHECK(modulePointer->applies == 1);
    REQUIRE(registry.revertActive(provider, &error));
    CHECK(modulePointer->reverts == 1);
    registry.deactivate();
    CHECK(modulePointer->deactivations == 1);
    CHECK(registry.activeId().empty());
    CHECK(registry.unregisterModule("test"));
    CHECK(registry.find("test") == nullptr);
    CHECK(registry.size() == 1U);
}

TEST_CASE("editor default sprite assets generate v6 sheets and textures") {
    namespace fs = std::filesystem;
    const fs::path root =
        fs::temp_directory_path() /
        ("hbn_editor_default_assets_" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code fsError;
    fs::remove_all(root, fsError);
    REQUIRE(fs::create_directories(root, fsError));

    hbn::editor::DefaultSpriteAssetOptions options;
    for (const hbn::editor::DefaultSpriteKind kind : hbn::editor::defaultSpriteKinds()) {
        hbn::editor::DefaultSpriteAssetResult result;
        std::string error;
        REQUIRE_MESSAGE(
            hbn::editor::createDefaultSpriteAsset(root.string(), kind, options, &result, &error),
            error);
        CHECK(fs::is_regular_file(result.texturePath));
        CHECK(fs::is_regular_file(result.sheetPath));
        CHECK(result.textureFile.ends_with(".tga"));
        CHECK(result.sheetFile.ends_with(".spritesheet"));

        hbn::editor::SpriteSheetDocument document;
        REQUIRE_MESSAGE(hbn::editor::loadSpriteSheetFile(result.sheetPath, document, &error),
                        error);
        REQUIRE(document.sprites.size() == 1U);
        CHECK(document.texture == result.textureFile);
        CHECK(document.sprites[0].id == hbn::editor::defaultSpriteKindId(kind));
        CHECK(document.sprites[0].name == hbn::editor::defaultSpriteKindName(kind));
        CHECK(document.sprites[0].rect.z == 128.0F);
        CHECK(!document.sprites[0].outline.empty());
        if (kind == hbn::editor::DefaultSpriteKind::SpriteMask) {
            CHECK(document.sprites[0].physicsShape.empty());
        } else {
            CHECK(document.sprites[0].physicsShape == document.sprites[0].outline);
        }
        if (kind == hbn::editor::DefaultSpriteKind::NineSliced) {
            CHECK(document.sprites[0].border == (hbn::Vec4{16.0F, 16.0F, 16.0F, 16.0F}));
        }

        std::ifstream texture(result.texturePath, std::ios::binary);
        std::array<unsigned char, 18> header{};
        REQUIRE(texture.read(reinterpret_cast<char*>(header.data()),
                             static_cast<std::streamsize>(header.size())));
        CHECK(header[2] == 2U);
        CHECK(header[12] == 128U);
        CHECK(header[13] == 0U);
        CHECK(header[14] == 128U);
        CHECK(header[15] == 0U);
        CHECK(header[16] == 32U);
    }

    hbn::editor::DefaultSpriteAssetResult first;
    hbn::editor::DefaultSpriteAssetResult second;
    std::string error;
    REQUIRE(hbn::editor::createDefaultSpriteAsset(
        root.string(), hbn::editor::DefaultSpriteKind::Square, options, &first, &error));
    REQUIRE(hbn::editor::createDefaultSpriteAsset(
        root.string(), hbn::editor::DefaultSpriteKind::Square, options, &second, &error));
    CHECK(first.sheetPath != second.sheetPath);
    CHECK(fs::is_regular_file(first.sheetPath));
    CHECK(fs::is_regular_file(second.sheetPath));

    hbn::editor::DefaultSpriteAssetOptions invalid;
    invalid.textureSize = 8U;
    hbn::editor::DefaultSpriteAssetResult ignored;
    CHECK_FALSE(hbn::editor::createDefaultSpriteAsset(
        root.string(), hbn::editor::DefaultSpriteKind::Circle, invalid, &ignored, &error));
    CHECK(error.find("between 16 and 1024") != std::string::npos);

    fs::remove_all(root, fsError);
}

TEST_CASE("editor sprite editor supports slicing edits undo redo apply and revert") {
    hbn::editor::EditorSpriteEditor editor;
    REQUIRE(editor.openTexture("hero.png", 16, 16));
    REQUIRE_FALSE(editor.dirty());

    std::string error;
    REQUIRE(editor.sliceGridByCellCount(4, 4, "cell", 0.0F, 0.0F, {}, true, &error));
    REQUIRE(editor.document().sprites.size() == 16);
    CHECK(editor.dirty());
    CHECK(editor.selectedId() == "cell_0");
    CHECK(editor.canUndo());

    REQUIRE(editor.select("cell_5"));
    REQUIRE(editor.setSelectedPivot({0.25F, 0.75F}, &error));
    CHECK(editor.selected()->pivot == (hbn::Vec2{0.25F, 0.75F}));
    REQUIRE(editor.setSelectedBorder({1.0F, 1.0F, 1.0F, 1.0F}, &error));
    CHECK(editor.selected()->border == (hbn::Vec4{1.0F, 1.0F, 1.0F, 1.0F}));
    CHECK(editor.undo());
    CHECK(editor.selected()->border == (hbn::Vec4{}));
    CHECK(editor.redo());
    CHECK(editor.selected()->border == (hbn::Vec4{1.0F, 1.0F, 1.0F, 1.0F}));

    REQUIRE(editor.setSelectedAlignment(hbn::editor::SpriteAlignment::TopLeft, &error));
    CHECK(editor.selected()->pivot == (hbn::Vec2{0.0F, 1.0F}));
    REQUIRE(editor.renameSelected("Hero", &error));
    CHECK_FALSE(editor.renameSelected("cell_1", &error));
    CHECK(error.find("already exists") != std::string::npos);

    REQUIRE(editor.duplicateSelected(&error));
    CHECK(editor.document().sprites.size() == 17);
    REQUIRE(editor.deleteSelected(&error));
    CHECK(editor.document().sprites.size() == 16);

    REQUIRE(editor.select("cell_5"));
    editor.beginGesture();
    REQUIRE(editor.setSelectedPivot({0.5F, 0.5F}, &error));
    REQUIRE(editor.setSelectedPivot({0.4F, 0.6F}, &error));
    editor.endGesture();
    CHECK(editor.canUndo());
    CHECK(editor.undo());
    CHECK(editor.selected()->pivot == (hbn::Vec2{0.0F, 1.0F}));
    CHECK(editor.redo());
    CHECK(editor.selected()->pivot == (hbn::Vec2{0.4F, 0.6F}));

    REQUIRE(editor.apply());
    CHECK_FALSE(editor.dirty());
    REQUIRE(editor.setSelectedPivot({0.0F, 0.0F}, &error));
    CHECK(editor.dirty());
    REQUIRE(editor.revert(&error));
    CHECK_FALSE(editor.dirty());
    CHECK(editor.selected()->pivot == (hbn::Vec2{0.4F, 0.6F}));
}

TEST_CASE("editor sprite editor saves and reloads a 4x4 sheet") {
    hbn::editor::EditorSpriteEditor editor;
    REQUIRE(editor.openTexture("hero.png", 16, 16));
    std::string error;
    REQUIRE(editor.sliceGridByCellCount(4, 4, "tile", 0.0F, 0.0F, {}, true, &error));
    REQUIRE(editor.select("tile_5"));
    REQUIRE(editor.setSelectedPivot({0.25F, 0.75F}, &error));
    REQUIRE(editor.setSelectedBorder({1.0F, 2.0F, 1.0F, 2.0F}, &error));

    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "hbn_editor_sprite_save.spritesheet";
    REQUIRE(editor.saveFile(path.string(), true, &error));
    CHECK_FALSE(editor.dirty());

    hbn::editor::EditorSpriteEditor reopened;
    REQUIRE(reopened.loadFile(path.string(), &error));
    REQUIRE(reopened.document().sprites.size() == 16);
    const hbn::editor::SpriteSheetEntry* tile5 = reopened.document().find("tile_5");
    REQUIRE(tile5 != nullptr);
    CHECK(tile5->pivot == (hbn::Vec2{0.25F, 0.75F}));
    CHECK(tile5->border == (hbn::Vec4{1.0F, 2.0F, 1.0F, 2.0F}));
    std::error_code removeError;
    std::filesystem::remove(path, removeError);
}

TEST_CASE("editor sprite editor slice is one undo step") {
    hbn::editor::EditorSpriteEditor editor;
    REQUIRE(editor.openTexture("hero.png", 16, 16));
    std::string error;
    REQUIRE(editor.sliceGridByCellCount(4, 4, "tile", 0.0F, 0.0F, {}, true, &error));
    REQUIRE(editor.document().sprites.size() == 16);
    REQUIRE(editor.undo());
    CHECK(editor.document().sprites.empty());
    REQUIRE(editor.redo());
    CHECK(editor.document().sprites.size() == 16);
    CHECK(editor.selectedId() == "tile_0");
}

TEST_CASE("editor HLOD bake panel builds a complete world bake command") {
    hbn::editor::EditorConsole console;
    hbn::editor::EditorHlodBakeConfig config;
    config.worldBakePath = "C:/build/hbn_world_bake.exe";
    config.scenePath = "C:/world/source.hbns";
    config.outputDirectory = "C:/world/bake";
    config.name = "open_world";
    config.gridX = 16;
    config.gridZ = 8;
    config.cellSize = 256.0f;
    config.hlodMeshDir = "C:/world/meshes";

    hbn::editor::EditorHlodBakePanel panel(console, config);
    REQUIRE(panel.configured());
    const std::string command = panel.commandLine();
    CHECK(command.find("\"C:/build/hbn_world_bake.exe\"") != std::string::npos);
    CHECK(command.find("--partition") != std::string::npos);
    CHECK(command.find("\"--scene=C:/world/source.hbns\"") != std::string::npos);
    CHECK(command.find("\"--output=C:/world/bake\"") != std::string::npos);
    CHECK(command.find("\"--grid=16,8\"") != std::string::npos);
    CHECK(command.find("\"--cell-size=256.000000\"") != std::string::npos);
    CHECK(command.find("--hlod") != std::string::npos);
    CHECK(command.find("\"--hlod-mesh-dir=C:/world/meshes\"") != std::string::npos);
}

TEST_CASE("editor HLOD bake panel publishes parsed bake stats") {
    hbn::editor::EditorConsole console;
    hbn::editor::EditorHlodBakeConfig config;
    config.worldBakePath = "hbn_world_bake";
    config.scenePath = "source.hbns";
    config.outputDirectory = "bake";
    int calls = 0;
    hbn::editor::EditorHlodBakePanel panel(console, config, [&](const std::string&) {
        ++calls;
        return hbn::editor::EditorHlodBakeProcessResult{
            true, 0, "baked 200 entities into 100 cells\nmanifest: bake/open_world.hbnworld\n"};
    });

    std::string error;
    REQUIRE(panel.start(&error));
    bool finished = false;
    for (int attempt = 0; attempt < 2000 && !finished; ++attempt) {
        finished = panel.poll();
        if (!finished) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    REQUIRE(finished);
    CHECK(calls == 1);
    CHECK(panel.lastResult().success);
    CHECK(panel.lastResult().entities == 200);
    CHECK(panel.lastResult().cells == 100);
    CHECK(panel.lastResult().manifestPath == "bake/open_world.hbnworld");
    CHECK_FALSE(panel.running());
}

TEST_CASE("editor HLOD bake panel reports failures and missing config") {
    hbn::editor::EditorConsole console;
    hbn::editor::EditorHlodBakePanel missing(console, {});
    std::string error;
    CHECK_FALSE(missing.start(&error));
    CHECK(error.find("not configured") != std::string::npos);

    hbn::editor::EditorHlodBakeConfig config;
    config.worldBakePath = "hbn_world_bake";
    config.scenePath = "source.hbns";
    config.outputDirectory = "bake";
    hbn::editor::EditorHlodBakePanel panel(console, config, [](const std::string&) {
        return hbn::editor::EditorHlodBakeProcessResult{true, 7, "error: bad scene\n"};
    });
    REQUIRE(panel.start(&error));
    bool finished = false;
    for (int attempt = 0; attempt < 2000 && !finished; ++attempt) {
        finished = panel.poll();
        if (!finished) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    REQUIRE(finished);
    CHECK_FALSE(panel.lastResult().success);
    CHECK(panel.lastResult().error.find("code 7") != std::string::npos);
}

TEST_CASE("editor pack panel builds a complete packager command") {
    hbn::editor::EditorConsole console;
    hbn::editor::EditorPackConfig config;
    config.packagerPath = "C:/build/hbn_packager.exe";
    config.gamePath = "C:/build/hobi_new_game.exe";
    config.assetsRoot = "C:/build/assets/windows/hbn_sample/1.0.0";
    config.outputDirectory = "C:/build/package/hbn_sample";
    config.package = "hbn_sample";
    config.scriptAssembly = "C:/build/scripts/Game.dll";
    config.scriptRuntimeConfig = "C:/build/scripts/Game.runtimeconfig.json";
    config.scriptBootstrap = "C:/build/scripts/Hobi.Scripting.dll";
    config.scriptClass = "Game.Player";

    hbn::editor::EditorPackPanel panel(console, config);
    REQUIRE(panel.configured());
    const std::string command = panel.commandLine();
    CHECK(command.find("\"C:/build/hbn_packager.exe\"") != std::string::npos);
    CHECK(command.find("\"--game=C:/build/hobi_new_game.exe\"") != std::string::npos);
    CHECK(command.find("\"--assets=C:/build/assets/windows/hbn_sample/1.0.0\"") !=
          std::string::npos);
    CHECK(command.find("\"--output=C:/build/package/hbn_sample\"") != std::string::npos);
    CHECK(command.find("\"--script-class=Game.Player\"") != std::string::npos);
    CHECK(command.find("--force") != std::string::npos);
}

TEST_CASE("editor pack panel reports packager success and output") {
    hbn::editor::EditorConsole console;
    hbn::editor::EditorPackConfig config;
    config.packagerPath = "hbn_packager";
    config.gamePath = "hobi_new_game.exe";
    config.assetsRoot = "assets";
    config.outputDirectory = "package";
    config.package = "sample";
    int calls = 0;
    std::string received;
    hbn::editor::EditorPackPanel panel(console, config, [&](const std::string& command) {
        ++calls;
        received = command;
        return hbn::editor::EditorPackProcessResult{true, 0, "packaged sample\n"};
    });

    std::string error = "unset";
    REQUIRE(panel.package(&error));
    CHECK(error.empty());
    CHECK(calls == 1);
    CHECK(received == panel.commandLine());
    CHECK(panel.lastResult().success);
    CHECK(panel.lastResult().exitCode == 0);
    CHECK(panel.lastResult().output == "packaged sample\n");
    CHECK(console.size() > 0);
}

TEST_CASE("editor pack panel reports packager failure") {
    hbn::editor::EditorConsole console;
    hbn::editor::EditorPackConfig config;
    config.packagerPath = "hbn_packager";
    config.gamePath = "hobi_new_game.exe";
    config.assetsRoot = "assets";
    config.outputDirectory = "package";
    config.package = "sample";
    hbn::editor::EditorPackPanel panel(console, config, [](const std::string&) {
        return hbn::editor::EditorPackProcessResult{true, 7, "error: missing asset\n"};
    });

    std::string error;
    CHECK_FALSE(panel.package(&error));
    CHECK(error.find("7") != std::string::npos);
    CHECK_FALSE(panel.lastResult().success);
    CHECK(panel.lastResult().exitCode == 7);
}

#if defined(HBN_EDITOR_PACKAGER_PATH)
TEST_CASE("editor pack panel invokes the packager executable") {
    namespace fs = std::filesystem;
    const fs::path root =
        fs::temp_directory_path() /
        ("hbn_editor_pack_" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code fsError;
    fs::create_directories(root / "assets" / "textures", fsError);
    REQUIRE_FALSE(fsError);
    {
        std::ofstream game(root / "game.exe", std::ios::binary);
        game << "fake executable";
    }
    {
        std::ofstream asset(root / "assets" / "textures" / "sample.prca", std::ios::binary);
        asset << "fake asset";
    }

    hbn::editor::EditorConsole console;
    hbn::editor::EditorPackConfig config;
    config.packagerPath = HBN_EDITOR_PACKAGER_PATH;
    config.gamePath = (root / "game.exe").string();
    config.assetsRoot = (root / "assets").string();
    config.outputDirectory = (root / "output").string();
    config.package = "sample";
    hbn::editor::EditorPackPanel panel(console, config);
    std::string error;
    const bool packaged = panel.package(&error);
    INFO(panel.lastResult().output);
    REQUIRE_MESSAGE(packaged, error);
    CHECK(panel.lastResult().success);
    CHECK(fs::is_regular_file(root / "output" / "package.json"));
    CHECK(fs::is_regular_file(root / "output" / "game.exe"));
    CHECK(fs::is_regular_file(root / "output" / "assets" / "textures" / "sample.prca"));
    fs::remove_all(root, fsError);
}
#endif

TEST_CASE("editor pack panel rejects missing configuration") {
    hbn::editor::EditorConsole console;
    hbn::editor::EditorPackPanel panel(console, hbn::editor::EditorPackConfig{});
    CHECK_FALSE(panel.configured());
    std::string error;
    CHECK_FALSE(panel.package(&error));
    CHECK(error.find("not configured") != std::string::npos);
}

TEST_CASE("editor hierarchy lists named entities with parent depth and selection") {
    hbn::World world;
    const hbn::PersistentId root = world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::Name>(entity, hbn::Name{"Root"});
    });
    world.endFrame();
    const hbn::PersistentId child =
        world.commands().create(root, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::Name>(entity, hbn::Name{"Child"});
        });
    const hbn::PersistentId grandchild =
        world.commands().create(root, [&world](const entt::entity entity) {
            hbn::Name name;
            name.value = "Grandchild";
            world.registry().emplace<hbn::Name>(entity, std::move(name));
        });
    world.endFrame();

    hbn::editor::EditorHierarchy hierarchy(world);
    auto items = hierarchy.items();
    REQUIRE(items.size() == 3);
    CHECK(items[0].id == root);
    CHECK(items[0].depth == 0);
    CHECK(items[1].id == child);
    CHECK(items[1].depth == 1);
    CHECK(items[2].id == grandchild);
    CHECK(items[2].depth == 1);

    REQUIRE(hierarchy.select(child));
    items = hierarchy.items();
    REQUIRE(items.size() == 3);
    CHECK(items[1].selected);
    CHECK_FALSE(items[0].selected);
    REQUIRE(hierarchy.selection().size() == 1);
    REQUIRE(hierarchy.toggleSelect(root));
    CHECK(hierarchy.selected() == root);
    CHECK(hierarchy.selection().size() == 2);
    CHECK(hierarchy.isSelected(child));
    CHECK(hierarchy.isSelected(root));
    items = hierarchy.items();
    CHECK(items[0].selected);
    CHECK(items[1].selected);
    REQUIRE(hierarchy.toggleSelect(root));
    CHECK(hierarchy.selected() == child);
    CHECK(hierarchy.selection().size() == 1);
    CHECK_FALSE(hierarchy.isSelected(root));
    auto& orderedChildren = world.registry().get_or_emplace<hbn::Children>(world.lookup(root));
    orderedChildren.value = {world.lookup(grandchild), world.lookup(child)};
    items = hierarchy.items();
    REQUIRE(items.size() == 3);
    CHECK(items[1].id == grandchild);
    CHECK(items[2].id == child);
    orderedChildren.value = {world.lookup(child), world.lookup(grandchild)};
    hierarchy.setFilter("GRAND");
    items = hierarchy.items();
    REQUIRE(items.size() == 2);
    CHECK(items[0].id == root);
    CHECK(items[1].id == grandchild);
    hierarchy.setFilter("missing");
    CHECK(hierarchy.items().empty());
    hierarchy.setFilter("");
    CHECK(hierarchy.items().size() == 3);
    CHECK_FALSE(hierarchy.select(hbn::PersistentId(9999)));
    hierarchy.clearSelection();
    CHECK(hierarchy.selection().empty());
    CHECK_FALSE(hierarchy.selected().valid());
}
TEST_CASE("editor hierarchy collapses and expands children") {
    hbn::World world;
    const hbn::PersistentId root = world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::Name>(entity, hbn::Name{"Root"});
    });
    world.endFrame();
    const hbn::PersistentId child =
        world.commands().create(root, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::Name>(entity, hbn::Name{"Child"});
        });
    const hbn::PersistentId grandchild =
        world.commands().create(child, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::Name>(entity, hbn::Name{"Grandchild"});
        });
    world.endFrame();

    hbn::editor::EditorHierarchy hierarchy(world);
    auto items = hierarchy.items();
    REQUIRE(items.size() == 3);
    CHECK(items[0].hasChildren);
    CHECK(items[1].hasChildren);
    CHECK_FALSE(items[2].hasChildren);
    CHECK(hierarchy.isExpanded(root));

    CHECK_FALSE(hierarchy.toggleExpanded(child));
    CHECK_FALSE(hierarchy.isExpanded(child));
    CHECK(hierarchy.toggleExpanded(child));
    CHECK(hierarchy.isExpanded(child));
    CHECK_FALSE(hierarchy.toggleExpanded(child));
    items = hierarchy.items();
    REQUIRE(items.size() == 2);
    CHECK(items[0].id == root);
    CHECK(items[1].id == child);

    (void)hierarchy.toggleExpanded(root);
    items = hierarchy.items();
    REQUIRE(items.size() == 1);
    CHECK(items[0].id == root);

    hierarchy.setFilter("GRAND");
    items = hierarchy.items();
    REQUIRE(items.size() == 3);
    CHECK(items[0].id == root);
    CHECK(items[1].id == child);
    CHECK(items[2].id == grandchild);
    hierarchy.setFilter("");
    CHECK(hierarchy.items().size() == 1);

    hierarchy.expandAll();
    CHECK(hierarchy.items().size() == 3);
    hierarchy.collapseAll();
    CHECK(hierarchy.items().size() == 1);
}

TEST_CASE("editor entity ops toggles hierarchy disabled state") {
    hbn::World world;
    const hbn::PersistentId id = world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::Name>(entity, hbn::Name{"Toggle"});
    });
    world.endFrame();
    hbn::editor::EditorHierarchy hierarchy(world);
    auto items = hierarchy.items();
    REQUIRE(items.size() == 1);
    CHECK_FALSE(items.front().disabled);

    hbn::editor::EditorEntityOps ops(world);
    std::string error;
    REQUIRE_MESSAGE(ops.setEnabled(id, false, &error), error);
    items = hierarchy.items();
    REQUIRE(items.size() == 1);
    CHECK(items.front().disabled);
    CHECK(world.registry().try_get<hbn::Disabled>(world.lookup(id)) != nullptr);

    REQUIRE_MESSAGE(ops.setEnabled(id, true, &error), error);
    items = hierarchy.items();
    REQUIRE(items.size() == 1);
    CHECK_FALSE(items.front().disabled);
    CHECK(world.registry().try_get<hbn::Disabled>(world.lookup(id)) == nullptr);

    error.clear();
    CHECK_FALSE(ops.setEnabled(hbn::PersistentId(9999), true, &error));
    CHECK(error.find("not in the editor world") != std::string::npos);
}

TEST_CASE("editor inspector reads and applies local transforms") {
    hbn::World world;
    const hbn::PersistentId id = world.commands().create({}, [&world](const entt::entity entity) {
        hbn::Name name;
        name.value = "Box";
        world.registry().emplace<hbn::Name>(entity, std::move(name));
        hbn::LocalTransform transform;
        transform.position = {1.0f, 2.0f, 3.0f};
        transform.scale = {2.0f, 2.0f, 2.0f};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
    });
    world.endFrame();

    hbn::editor::EditorInspector inspector(world);
    hbn::editor::EditorTransform transform;
    REQUIRE(inspector.read(id, transform));
    CHECK(transform.position.x == doctest::Approx(1.0f));
    CHECK(transform.position.y == doctest::Approx(2.0f));
    CHECK(transform.position.z == doctest::Approx(3.0f));
    CHECK(transform.rotation.w == doctest::Approx(1.0f));
    CHECK(transform.scale.x == doctest::Approx(2.0f));

    transform.position = {4.0f, 5.0f, 6.0f};
    transform.scale = {0.5f, 0.75f, 1.25f};
    transform.rotation = hbn::editor::eulerDegreesToQuaternion({30.0f, -45.0f, 60.0f});
    std::string error;
    REQUIRE(inspector.apply(id, transform, &error));
    CHECK(error.empty());
    REQUIRE(inspector.read(id, transform));
    CHECK(transform.position.x == doctest::Approx(4.0f));
    CHECK(transform.position.y == doctest::Approx(5.0f));
    CHECK(transform.position.z == doctest::Approx(6.0f));
    CHECK(transform.scale.z == doctest::Approx(1.25f));
    const hbn::Vec3 euler = hbn::editor::quaternionToEulerDegrees(transform.rotation);
    CHECK(euler.x == doctest::Approx(30.0f).epsilon(0.0001));
    CHECK(euler.y == doctest::Approx(-45.0f).epsilon(0.0001));
    CHECK(euler.z == doctest::Approx(60.0f).epsilon(0.0001));

    const hbn::Quat rotated = hbn::editor::rotateQuaternionAroundAxis(
        hbn::Quat::identity(), hbn::Vec3{0.0f, 1.0f, 0.0f}, 1.57079632679f);
    const hbn::Vec3 rotatedEuler = hbn::editor::quaternionToEulerDegrees(rotated);
    CHECK(rotatedEuler.y == doctest::Approx(90.0f).epsilon(0.0001));
    const hbn::Vec3 rotatedAxis = hbn::editor::rotateVector(rotated, hbn::Vec3{1.0f, 0.0f, 0.0f});
    CHECK(rotatedAxis.x == doctest::Approx(0.0f).epsilon(0.0001));
    CHECK(rotatedAxis.z == doctest::Approx(-1.0f).epsilon(0.0001));

    hbn::editor::EditorMetadata metadata;
    REQUIRE(inspector.readMetadata(id, metadata));
    CHECK(metadata.name == "Box");
    CHECK(metadata.layer == 0);
    CHECK_FALSE(metadata.disabled);
    metadata.name = "Renamed";
    metadata.layer = 3;
    metadata.disabled = true;
    REQUIRE(inspector.applyMetadata(id, metadata, &error));
    REQUIRE(inspector.readMetadata(id, metadata));
    CHECK(metadata.name == "Renamed");
    CHECK(metadata.layer == 3);
    CHECK(metadata.disabled);
    metadata.name.clear();
    CHECK_FALSE(inspector.applyMetadata(id, metadata, &error));
    CHECK_FALSE(error.empty());

    hbn::editor::EditorScriptSettings script;
    REQUIRE(inspector.readScript(id, script));
    CHECK_FALSE(script.present);
    script.className = "Demo.Counter";
    script.enabled = true;
    REQUIRE(inspector.applyScript(id, script, &error));
    REQUIRE(inspector.readScript(id, script));
    CHECK(script.present);
    CHECK(script.className == "Demo.Counter");
    CHECK(script.enabled);
    script.enabled = false;
    REQUIRE(inspector.applyScript(id, script, &error));
    REQUIRE(inspector.readScript(id, script));
    CHECK_FALSE(script.enabled);
    script.className.clear();
    REQUIRE(inspector.applyScript(id, script, &error));
    REQUIRE(inspector.readScript(id, script));
    CHECK_FALSE(script.present);

    transform.rotation = hbn::Quat{0.0f, 0.0f, 0.0f, 0.0f};
    CHECK_FALSE(inspector.apply(id, transform, &error));
    CHECK_FALSE(error.empty());

    transform.rotation = hbn::Quat::identity();
    transform.position.x = std::nanf("");
    CHECK_FALSE(inspector.apply(id, transform, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(inspector.read(hbn::PersistentId(9999), transform));

    const hbn::PersistentId noTransform =
        world.commands().create({}, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::Name>(entity, hbn::Name{"Root"});
        });
    world.endFrame();
    CHECK_FALSE(inspector.read(noTransform, transform));
    CHECK_FALSE(inspector.apply(noTransform, hbn::editor::EditorTransform{}, &error));
    CHECK_FALSE(inspector.addTransform(id, hbn::editor::EditorTransform{}, &error));
    CHECK_FALSE(error.empty());
    REQUIRE(inspector.addTransform(noTransform, hbn::editor::EditorTransform{}, &error));
    CHECK(inspector.read(noTransform, transform));
    CHECK(transform.position.x == doctest::Approx(0.0f));
    REQUIRE(inspector.removeTransform(noTransform, &error));
    CHECK_FALSE(inspector.read(noTransform, transform));
    CHECK_FALSE(inspector.removeTransform(noTransform, &error));
}
TEST_CASE("editor command stack supports undo redo clear and limit") {
    int value = 0;
    const auto command = [&value](const int before, const int after) {
        return hbn::editor::EditorCommand{[&value, before]() { value = before; },
                                          [&value, after]() { value = after; }};
    };

    hbn::editor::EditorCommandStack stack(2);
    stack.push(command(0, 1));
    value = 1;
    stack.push(command(1, 2));
    value = 2;
    CHECK(stack.undoSize() == 2);
    CHECK(stack.canUndo());
    CHECK_FALSE(stack.canRedo());

    REQUIRE(stack.undo());
    CHECK(value == 1);
    CHECK(stack.undoSize() == 1);
    CHECK(stack.redoSize() == 1);
    REQUIRE(stack.undo());
    CHECK(value == 0);
    CHECK_FALSE(stack.canUndo());

    REQUIRE(stack.redo());
    CHECK(value == 1);
    REQUIRE(stack.redo());
    CHECK(value == 2);
    CHECK_FALSE(stack.canRedo());

    REQUIRE(stack.undo());
    CHECK(value == 1);
    stack.push(command(1, 3));
    value = 3;
    CHECK_FALSE(stack.canRedo());

    stack.push(command(3, 4));
    stack.push(command(4, 5));
    CHECK(stack.undoSize() == 2);
    stack.clear();
    CHECK_FALSE(stack.canUndo());
    CHECK_FALSE(stack.canRedo());

    hbn::editor::EditorCommandStack invalid(2);
    invalid.push(hbn::editor::EditorCommand{});
    CHECK_FALSE(invalid.canUndo());
}
TEST_CASE("editor viewport camera orbits zooms and focuses") {
    hbn::editor::EditorViewportCamera camera;
    hbn::Vec3 position = camera.position();
    CHECK(position.x == doctest::Approx(0.0f));
    CHECK(position.y == doctest::Approx(3.0f * std::sin(0.35f)));
    CHECK(position.z == doctest::Approx(3.0f * std::cos(0.35f)));

    const hbn::editor::EditorViewportRay centerRay =
        camera.ray(0.5f, 0.5f, 16.0f / 9.0f, 1.0471975512f);
    CHECK(centerRay.origin.x == doctest::Approx(position.x));
    CHECK(centerRay.direction.y < 0.0f);
    const hbn::Vec3 cubeMin{-0.5f, -0.5f, -0.5f};
    const hbn::Vec3 cubeMax{0.5f, 0.5f, 0.5f};
    CHECK(hbn::editor::rayIntersectsAabb(centerRay, cubeMin, cubeMax));
    hbn::editor::EditorViewportRay away = centerRay;
    away.direction = {0.0f, 0.0f, 1.0f};
    CHECK_FALSE(hbn::editor::rayIntersectsAabb(away, cubeMin, cubeMax));

    camera.setTarget({1.0f, 2.0f, 3.0f});
    camera.setDistance(10.0f);
    camera.orbit(1.57079632679f, 0.0f);
    position = camera.position();
    CHECK(position.x == doctest::Approx(1.0f + 10.0f * std::cos(0.35f)));
    CHECK(position.y == doctest::Approx(2.0f + 10.0f * std::sin(0.35f)));
    CHECK(position.z == doctest::Approx(3.0f));
    CHECK(camera.distance() == doctest::Approx(10.0f));

    camera.setDistance(0.0f);
    CHECK(camera.distance() == doctest::Approx(hbn::editor::EditorViewportCamera::kMinDistance));
    camera.zoom(10000.0f);
    CHECK(camera.distance() == doctest::Approx(hbn::editor::EditorViewportCamera::kMaxDistance));
    camera.orbit(0.0f, 100.0f);
    CHECK(camera.pitch() == doctest::Approx(hbn::editor::EditorViewportCamera::kMaxPitch));
    camera.orbit(0.0f, -200.0f);
    CHECK(camera.pitch() == doctest::Approx(-hbn::editor::EditorViewportCamera::kMaxPitch));
    const float distance = camera.distance();
    camera.zoom(-1.0f);
    CHECK(camera.distance() == doctest::Approx(distance));

    camera.setView({1.0f, 2.0f, 3.0f}, {1.0f, 2.0f, 0.0f});
    position = camera.position();
    CHECK(position.x == doctest::Approx(1.0f));
    CHECK(position.y == doctest::Approx(2.0f));
    CHECK(position.z == doctest::Approx(3.0f));
    CHECK(camera.distance() == doctest::Approx(3.0f));
    const hbn::editor::EditorViewportRay viewRay = camera.ray(0.5f, 0.5f, 1.0f, 1.0471975512f);
    CHECK(viewRay.direction.z == doctest::Approx(-1.0f));
}
#if defined(HBN_EDITOR_HAS_PIE)
TEST_CASE("editor scene snapshot captures and restores the edit world") {
    hbn::World source;
    const hbn::PersistentId root =
        source.commands().create({}, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Scene"});
        });
    source.endFrame();
    const hbn::PersistentId child =
        source.commands().create(root, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Player"});
            hbn::LocalTransform transform;
            transform.position = {2.0f, 3.0f, 4.0f};
            source.registry().emplace<hbn::LocalTransform>(entity, transform);
            source.registry().emplace<hbn::Layer>(entity, hbn::Layer{6});
            source.registry().emplace<hbn::Disabled>(entity, hbn::Disabled{2});
            hbn::Script script;
            script.className = "Demo.Counter";
            script.enabled = false;
            source.registry().emplace<hbn::Script>(entity, script);
            hbn::PrefabSource prefabSource;
            prefabSource.guid.bytes[0] = 0x55;
            prefabSource.sourceId = hbn::PersistentId(77);
            prefabSource.root = true;
            source.registry().emplace<hbn::PrefabSource>(entity, prefabSource);
        });
    source.endFrame();

    std::vector<std::byte> bytes;
    std::string error;
    REQUIRE(hbn::editor::EditorSceneSnapshot::capture(source, bytes, &error));
    REQUIRE_FALSE(bytes.empty());
    CHECK(error.empty());

    hbn::World target;
    REQUIRE(hbn::editor::EditorSceneSnapshot::restore(bytes, target, &error));
    const entt::entity targetRoot = target.lookup(root);
    const entt::entity targetChild = target.lookup(child);
    REQUIRE((targetRoot != entt::null));
    REQUIRE((targetChild != entt::null));
    CHECK(target.registry().get<hbn::Name>(targetChild).value == "Player");
    CHECK(target.registry().get<hbn::LocalTransform>(targetChild).position.x ==
          doctest::Approx(2.0f));
    CHECK(target.registry().get<hbn::Layer>(targetChild).value == 6);
    CHECK(target.registry().get<hbn::Disabled>(targetChild).flags == 2);
    CHECK(target.registry().get<hbn::Script>(targetChild).className == "Demo.Counter");
    CHECK_FALSE(target.registry().get<hbn::Script>(targetChild).enabled);
    const auto& restoredSource = target.registry().get<hbn::PrefabSource>(targetChild);
    CHECK(restoredSource.guid.bytes[0] == 0x55);
    CHECK(restoredSource.sourceId == hbn::PersistentId(77));
    CHECK(restoredSource.root);
    const auto* parent = target.registry().try_get<hbn::Parent>(targetChild);
    REQUIRE(parent != nullptr);
    CHECK(parent->value == targetRoot);

    target.registry().get<hbn::Name>(targetChild).value = "Changed";
    target.registry().get<hbn::LocalTransform>(targetChild).position = {9.0f, 9.0f, 9.0f};
    REQUIRE(hbn::editor::EditorSceneSnapshot::restore(bytes, target, &error));
    const entt::entity reloadedChild = target.lookup(child);
    REQUIRE((reloadedChild != entt::null));
    CHECK(target.registry().get<hbn::Name>(reloadedChild).value == "Player");
    CHECK(target.registry().get<hbn::LocalTransform>(reloadedChild).position.x ==
          doctest::Approx(2.0f));

    const hbn::PersistentId appended =
        target.commands().create({}, [&target](const entt::entity entity) {
            target.registry().emplace<hbn::Name>(entity, hbn::Name{"Appended"});
        });
    target.endFrame();
    CHECK((target.lookup(appended) != entt::null));
    CHECK(appended.value > child.value);

    std::vector<std::byte> before;
    REQUIRE(hbn::editor::EditorSceneSnapshot::capture(source, before, &error));
    source.registry().get<hbn::Name>(source.lookup(child)).value = "UndoMe";
    std::vector<std::byte> after;
    REQUIRE(hbn::editor::EditorSceneSnapshot::capture(source, after, &error));
    hbn::editor::EditorCommandStack history;
    history.push(hbn::editor::EditorCommand{
        [&source, before]() {
            std::string restoreError;
            REQUIRE(hbn::editor::EditorSceneSnapshot::restore(before, source, &restoreError));
        },
        [&source, after]() {
            std::string restoreError;
            REQUIRE(hbn::editor::EditorSceneSnapshot::restore(after, source, &restoreError));
        }});
    REQUIRE(history.undo());
    const entt::entity undoChild = source.lookup(child);
    REQUIRE((undoChild != entt::null));
    CHECK(source.registry().get<hbn::Name>(undoChild).value == "Player");
    REQUIRE(history.redo());
    const entt::entity redoChild = source.lookup(child);
    REQUIRE((redoChild != entt::null));
    CHECK(source.registry().get<hbn::Name>(redoChild).value == "UndoMe");
}
#endif
#if defined(HBN_EDITOR_HAS_PIE)
TEST_CASE("editor pie clones an independent play world") {
    hbn::World editWorld;
    const hbn::PersistentId root =
        editWorld.commands().create({}, [&editWorld](const entt::entity entity) {
            editWorld.registry().emplace<hbn::Name>(entity, hbn::Name{"Scene"});
        });
    editWorld.endFrame();
    const hbn::PersistentId child =
        editWorld.commands().create(root, [&editWorld](const entt::entity entity) {
            editWorld.registry().emplace<hbn::Name>(entity, hbn::Name{"Player"});
            editWorld.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    editWorld.endFrame();

    hbn::editor::EditorPieSession pie;
    CHECK_FALSE(pie.active());
    std::string error;
    REQUIRE_MESSAGE(pie.start(editWorld, &error), error);
    CHECK(pie.active());
    hbn::World* playWorld = pie.playWorld();
    REQUIRE(playWorld != nullptr);
    CHECK(playWorld != &editWorld);
    CHECK((playWorld->lookup(root) != entt::null));
    const entt::entity playChild = playWorld->lookup(child);
    REQUIRE((playChild != entt::null));
    CHECK(playWorld->registry().get<hbn::Name>(playChild).value == "Player");

    auto* playTransform = playWorld->registry().try_get<hbn::LocalTransform>(playChild);
    REQUIRE(playTransform != nullptr);
    playTransform->position = {4.0f, 5.0f, 6.0f};
    const auto* editTransform =
        editWorld.registry().try_get<hbn::LocalTransform>(editWorld.lookup(child));
    REQUIRE(editTransform != nullptr);
    CHECK(editTransform->position.x == doctest::Approx(0.0f));

    pie.stop();
    CHECK_FALSE(pie.active());
    CHECK(pie.playWorld() == nullptr);
}

TEST_CASE("editor pie can start and stop ten times") {
    hbn::World editWorld;
    editWorld.commands().create({}, [&editWorld](const entt::entity entity) {
        editWorld.registry().emplace<hbn::Name>(entity, hbn::Name{"Scene"});
        editWorld.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
    });
    editWorld.endFrame();

    hbn::editor::EditorPieSession pie;
    hbn::editor::EditorPieConfig config;
    config.enablePhysics = false;
    config.enablePhysics2D = false;
    config.enableAnimation = false;
    config.enableAudio = false;
    config.enableTimeline = false;
    config.enableUi = false;
    for (int cycle = 0; cycle < 10; ++cycle) {
        std::string error;
        REQUIRE_MESSAGE(pie.start(editWorld, config, &error), error);
        CHECK(pie.active());
        CHECK(pie.playWorld() != nullptr);
#if defined(HBN_EDITOR_HAS_SESSION)
        CHECK(pie.sessionBacked());
#endif
        CHECK(pie.activeScriptCount() == 0);
        CHECK(pie.initializeScripts(&error));
        CHECK(pie.step(1.0F / 60.0F, &error));
        CHECK(error.empty());
        pie.stop();
        CHECK_FALSE(pie.active());
        CHECK(pie.playWorld() == nullptr);
    }
}

#if defined(HBN_EDITOR_HAS_SESSION)
TEST_CASE("editor pie scene requests run after the script frame and keep the old scene") {
    hbn::World editWorld;
    const hbn::PersistentId child =
        editWorld.commands().create({}, [&editWorld](const entt::entity entity) {
            editWorld.registry().emplace<hbn::Name>(entity, hbn::Name{"Player"});
            editWorld.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    editWorld.endFrame();

    hbn::editor::EditorPieSession pie;
    hbn::editor::EditorPieConfig config;
    config.scene = "missing_scene_for_pie.hbnscene";
    config.enablePhysics = false;
    config.enablePhysics2D = false;
    config.enableAnimation = false;
    config.enableAudio = false;
    config.enableTimeline = false;
    config.enableUi = false;
    std::string error;
    REQUIRE_MESSAGE(pie.start(editWorld, config, &error), error);
    CHECK(pie.sceneLoaded());
    hbn::World* playWorld = pie.playWorld();
    REQUIRE(playWorld != nullptr);
    REQUIRE((playWorld->lookup(child) != entt::null));

    REQUIRE(pie.requestSceneLoad(config.scene, &error));
    CHECK_FALSE(pie.requestSceneUnload(&error));
    CHECK(error.find("pending") != std::string::npos);
    CHECK(pie.step(1.0F / 60.0F, &error));
    CHECK(pie.sceneLoaded());
    CHECK((playWorld->lookup(child) != entt::null));
    CHECK(pie.lastError().find("missing_scene_for_pie.hbnscene") != std::string::npos);

    REQUIRE(pie.requestSceneUnload(&error));
    CHECK(pie.step(1.0F / 60.0F, &error));
    CHECK_FALSE(pie.sceneLoaded());
    CHECK(playWorld->registry().view<entt::entity>().size() == 0);
    pie.stop();
    CHECK_FALSE(pie.sceneLoaded());
}
#endif
#else
TEST_CASE("editor pie reports unavailable without parcel scene") {
    hbn::World editWorld;
    hbn::editor::EditorPieSession pie;
    std::string error;
    CHECK_FALSE(pie.start(editWorld, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(pie.active());
}
#endif
TEST_CASE("editor entity ops creates and destroys command-buffer entities") {
    hbn::World world;
    hbn::editor::EditorEntityOps ops(world);
    const hbn::PersistentId root = ops.addEntity(hbn::PersistentId::invalid(), "Scene");
    REQUIRE(root.valid());
    const hbn::PersistentId child = ops.addEntity(root, "Child");
    REQUIRE(child.valid());

    const entt::entity childEntity = world.lookup(child);
    REQUIRE((childEntity != entt::null));
    const auto* parent = world.registry().try_get<hbn::Parent>(childEntity);
    REQUIRE(parent != nullptr);
    CHECK(parent->value == world.lookup(root));
    CHECK(world.registry().get<hbn::Name>(childEntity).value == "Child");

    hbn::Script script;
    script.className = "Demo.Counter";
    script.enabled = false;
    world.registry().emplace<hbn::Script>(childEntity, script);
    std::string error;
    const hbn::PersistentId copy = ops.duplicate(child, &error);
    REQUIRE(copy.valid());
    CHECK(error.empty());
    const entt::entity copyEntity = world.lookup(copy);
    REQUIRE((copyEntity != entt::null));
    CHECK(world.registry().get<hbn::Name>(copyEntity).value == "Child Copy");
    const auto* copyParent = world.registry().try_get<hbn::Parent>(copyEntity);
    REQUIRE(copyParent != nullptr);
    CHECK(copyParent->value == world.lookup(root));
    const auto* originalTransform = world.registry().try_get<hbn::LocalTransform>(childEntity);
    const auto* copyTransform = world.registry().try_get<hbn::LocalTransform>(copyEntity);
    REQUIRE(originalTransform != nullptr);
    REQUIRE(copyTransform != nullptr);
    CHECK(copyTransform->position.x == doctest::Approx(originalTransform->position.x + 1.5F));
    const auto* copyScript = world.registry().try_get<hbn::Script>(copyEntity);
    REQUIRE(copyScript != nullptr);
    CHECK(copyScript->className == "Demo.Counter");
    CHECK_FALSE(copyScript->enabled);
    const auto* rootChildren = world.registry().try_get<hbn::Children>(world.lookup(root));
    REQUIRE(rootChildren != nullptr);
    CHECK(std::find(rootChildren->value.begin(), rootChildren->value.end(), copyEntity) !=
          rootChildren->value.end());

    REQUIRE(ops.moveSibling(copy, -1, &error));
    CHECK(error.empty());
    CHECK(rootChildren->value.front() == copyEntity);
    REQUIRE(ops.moveSibling(copy, -1, &error));
    CHECK(rootChildren->value.front() == copyEntity);
    CHECK_FALSE(ops.moveSibling(root, 1, &error));
    CHECK_FALSE(error.empty());

    REQUIRE(ops.destroy(child, &error));
    CHECK(error.empty());
    CHECK((world.lookup(child) == entt::null));
    CHECK_FALSE(ops.destroy(child, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("editor entity ops reparents and rejects hierarchy cycles") {
    hbn::World world;
    hbn::editor::EditorEntityOps ops(world);
    const hbn::PersistentId root = ops.addEntity(hbn::PersistentId::invalid(), "Scene");
    const hbn::PersistentId first = ops.addEntity(root, "First");
    const hbn::PersistentId second = ops.addEntity(root, "Second");
    REQUIRE(root.valid());
    REQUIRE(first.valid());
    REQUIRE(second.valid());

    std::string error;
    REQUIRE(ops.reparent(second, first, &error));
    const entt::entity secondEntity = world.lookup(second);
    const entt::entity firstEntity = world.lookup(first);
    REQUIRE((secondEntity != entt::null));
    REQUIRE((firstEntity != entt::null));
    const auto* parent = world.registry().try_get<hbn::Parent>(secondEntity);
    REQUIRE(parent != nullptr);
    CHECK(parent->value == firstEntity);
    const auto* children = world.registry().try_get<hbn::Children>(firstEntity);
    REQUIRE(children != nullptr);
    CHECK(std::find(children->value.begin(), children->value.end(), secondEntity) !=
          children->value.end());

    CHECK_FALSE(ops.reparent(first, second, &error));
    CHECK_FALSE(error.empty());

    REQUIRE(ops.reparent(second, hbn::PersistentId::invalid(), &error));
    CHECK((world.registry().try_get<hbn::Parent>(secondEntity) == nullptr));
    children = world.registry().try_get<hbn::Children>(firstEntity);
    REQUIRE(children != nullptr);
    CHECK(std::find(children->value.begin(), children->value.end(), secondEntity) ==
          children->value.end());

    REQUIRE(ops.reparent(second, first, &error));
    REQUIRE(ops.destroy(first, &error));
    CHECK((world.lookup(first) == entt::null));
    CHECK((world.lookup(second) == entt::null));
    const auto* rootChildren = world.registry().try_get<hbn::Children>(world.lookup(root));
    REQUIRE(rootChildren != nullptr);
    CHECK(std::find(rootChildren->value.begin(), rootChildren->value.end(), firstEntity) ==
          rootChildren->value.end());
}
