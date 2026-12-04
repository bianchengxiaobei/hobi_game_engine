#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include <hbn/water/water_asset.hpp>
#include <hbn/water/water_mesh.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_WATER_TEST_HAS_RENDER)
#include <hbn/asset/render_assets.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/water/water_system.hpp>
#endif

#if defined(HBN_WATER_HAS_STREAMING)
#include <hbn/water/water_cell_provider.hpp>
#endif

namespace {

constexpr const char* kWaterJson = R"({
  "schema": 1,
  "name": "lake",
  "settings": {
    "material": "water/mat",
    "reflectionResolution": 512,
    "flowScale": 2.0,
    "foamScale": 0.5,
    "defaultDepth": 3.0,
    "shallowColor": [0.2, 0.4, 0.6, 0.8],
    "deepColor": [0.0, 0.1, 0.2, 1.0],
    "reflections": false
  },
  "volumes": [
    {
      "name": "main",
      "bounds": [-10, 1, -20, 10, 5, 20],
      "surfaceHeight": 4.0,
      "depth": 6.0,
      "flow": [1.0, -2.0],
      "foam": 0.25,
      "reflection": true,
      "renderLayer": 3
    },
    {
      "name": "side",
      "center": [30, 0, 40],
      "extents": [5, 0, 7],
      "surfaceHeight": 2.0
    }
  ]
})";

hbn::water::WaterVolume makeVolume() {
    hbn::water::WaterVolume volume;
    volume.name = "test";
    volume.center = hbn::Vec3{0.0f, 0.0f, 0.0f};
    volume.extents = hbn::Vec3{10.0f, 0.0f, 10.0f};
    volume.surfaceHeight = 2.0f;
    volume.depth = 4.0f;
    volume.shallowColor = hbn::Vec4{0.2f, 0.4f, 0.6f, 0.8f};
    volume.deepColor = hbn::Vec4{0.0f, 0.1f, 0.2f, 1.0f};
    return volume;
}

} // namespace

TEST_CASE("water asset parses settings and both bounds forms") {
    hbn::water::WaterAsset asset;
    std::string error;
    REQUIRE_MESSAGE(hbn::water::parseWaterAsset(kWaterJson, asset, &error), error);
    CHECK(asset.schema == 1);
    CHECK(asset.name == "lake");
    CHECK(asset.settings.material == "water/mat");
    CHECK(asset.settings.reflectionResolution == 512);
    CHECK(asset.settings.reflections == false);
    REQUIRE(asset.volumes.size() == 2);
    CHECK(asset.volumes[0].name == "main");
    CHECK(asset.volumes[0].center.x == doctest::Approx(0.0f));
    CHECK(asset.volumes[0].center.z == doctest::Approx(0.0f));
    CHECK(asset.volumes[0].extents.x == doctest::Approx(10.0f));
    CHECK(asset.volumes[0].extents.z == doctest::Approx(20.0f));
    CHECK(asset.volumes[0].surfaceHeight == doctest::Approx(4.0f));
    CHECK(asset.volumes[0].depth == doctest::Approx(6.0f));
    CHECK(asset.volumes[0].flow.y == doctest::Approx(-2.0f));
    CHECK(asset.volumes[0].reflection);
    CHECK(asset.volumes[1].center.x == doctest::Approx(30.0f));
    CHECK(asset.volumes[1].extents.z == doctest::Approx(7.0f));
    CHECK(asset.volumes[1].depth == doctest::Approx(3.0f));

    const std::string serialized = hbn::water::serializeWaterAsset(asset);
    hbn::water::WaterAsset roundTrip;
    REQUIRE_MESSAGE(hbn::water::parseWaterAsset(serialized, roundTrip, &error), error);
    REQUIRE(roundTrip.volumes.size() == 2);
    CHECK(roundTrip.volumes[0].name == "main");
    CHECK(roundTrip.volumes[0].surfaceHeight == doctest::Approx(4.0f));
    CHECK(roundTrip.volumes[0].extents.z == doctest::Approx(20.0f));
    CHECK(roundTrip.volumes[1].flow.x == doctest::Approx(0.0f));
}

TEST_CASE("water asset inherits world default settings") {
    constexpr const char* json = R"({
  "schema": 1,
  "name": "lake",
  "volumes": [
    { "name": "main", "center": [0, 0, 0], "extents": [10, 0, 10], "surfaceHeight": 2.0 }
  ]
})";
    hbn::water::WaterSettings defaults;
    defaults.material = "settings/material";
    defaults.reflectionResolution = 1024;
    defaults.flowScale = 1.5f;
    defaults.foamScale = 0.25f;
    defaults.defaultDepth = 9.0f;
    defaults.shallowColor = hbn::Vec4{0.1f, 0.2f, 0.3f, 0.4f};
    defaults.deepColor = hbn::Vec4{0.5f, 0.6f, 0.7f, 0.8f};
    defaults.reflections = false;

    hbn::water::WaterAsset asset;
    std::string error;
    REQUIRE_MESSAGE(hbn::water::parseWaterAsset(json, asset, defaults, &error), error);
    CHECK(asset.settings.material == "settings/material");
    CHECK(asset.settings.reflectionResolution == 1024);
    CHECK(asset.settings.flowScale == doctest::Approx(1.5f));
    CHECK_FALSE(asset.settings.reflections);
    REQUIRE(asset.volumes.size() == 1);
    CHECK(asset.volumes[0].depth == doctest::Approx(9.0f));
    CHECK(asset.volumes[0].shallowColor == defaults.shallowColor);
    CHECK(asset.volumes[0].deepColor == defaults.deepColor);

    constexpr const char* settingsOnly = R"({
  "schema": 1,
  "name": "world_water",
  "settings": { "material": "override/material", "defaultDepth": 4.0 },
  "volumes": []
})";
    REQUIRE_MESSAGE(hbn::water::parseWaterAsset(settingsOnly, asset, defaults, &error), error);
    CHECK(asset.settings.material == "override/material");
    CHECK(asset.settings.defaultDepth == doctest::Approx(4.0f));
    CHECK(asset.settings.shallowColor == defaults.shallowColor);
    CHECK(asset.volumes.empty());
}

TEST_CASE("water asset rejects invalid volumes") {
    hbn::water::WaterAsset asset;
    std::string error;
    std::string text = kWaterJson;
    text.replace(text.find("\"extents\": [5, 0, 7]"), std::string("\"extents\": [5, 0, 7]").size(),
                 "\"extents\": [0, 0, 7]");
    CHECK_FALSE(hbn::water::parseWaterAsset(text, asset, &error));
    CHECK_FALSE(error.empty());

    error.clear();
    text = kWaterJson;
    text.replace(text.find("\"depth\": 6.0"), std::string("\"depth\": 6.0").size(),
                 "\"depth\": 0.0");
    CHECK_FALSE(hbn::water::parseWaterAsset(text, asset, &error));
    CHECK(error.find("depth") != std::string::npos);
}

TEST_CASE("water surface mesh clips dry terrain quads") {
    hbn::water::WaterVolume volume = makeVolume();
    hbn::water::WaterSurfaceConfig config;
    config.resolution = 4;
    hbn::water::WaterSurfaceMesh mesh;
    std::string error;
    const auto flat = [](hbn::Vec3) { return 0.0f; };
    REQUIRE_MESSAGE(hbn::water::buildWaterSurfaceMesh(volume, flat, config, mesh, &error), error);
    CHECK(mesh.vertices.size() == 25);
    CHECK(mesh.indices.size() == 96);
    CHECK(mesh.wetVertices == 25);
    CHECK(mesh.dryQuads == 0);
    CHECK(mesh.vertices.front().position.y == doctest::Approx(2.0f));
    CHECK(mesh.vertices.front().normal.y == doctest::Approx(1.0f));
    CHECK(mesh.vertices.front().uv.x == doctest::Approx(0.0f));

    const auto dryHalf = [](const hbn::Vec3 position) { return position.x >= 0.0f ? 10.0f : 0.0f; };
    REQUIRE_MESSAGE(hbn::water::buildWaterSurfaceMesh(volume, dryHalf, config, mesh, &error),
                    error);
    CHECK(mesh.dryQuads == 8);
    CHECK(mesh.indices.size() == 48);
    CHECK(mesh.wetVertices < mesh.vertices.size());

    const auto dry = [](hbn::Vec3) { return 10.0f; };
    REQUIRE_MESSAGE(hbn::water::buildWaterSurfaceMesh(volume, dry, config, mesh, &error), error);
    CHECK(mesh.dryQuads == 16);
    CHECK(mesh.indices.empty());
    CHECK(mesh.wetVertices == 0);
}

TEST_CASE("water surface texture fades at the shore and darkens with depth") {
    hbn::water::WaterVolume volume = makeVolume();
    std::vector<std::uint8_t> pixels;
    std::string error;
    const auto sloped = [&volume](const hbn::Vec3 position) {
        return position.x < 0.0f ? volume.surfaceHeight - volume.depth
                                 : volume.surfaceHeight - 0.02f;
    };
    REQUIRE_MESSAGE(hbn::water::buildWaterSurfaceTexture(volume, sloped, 4, 1, pixels, &error),
                    error);
    REQUIRE(pixels.size() == 16);
    CHECK(pixels[3] > pixels[15]);
    CHECK(pixels[3] > 100);
    CHECK(pixels[15] < 40);

    const auto flat = [](hbn::Vec3) { return 0.0f; };
    REQUIRE_MESSAGE(hbn::water::buildWaterSurfaceTexture(volume, flat, 1, 1, pixels, &error),
                    error);
    REQUIRE(pixels.size() == 4);
    CHECK(pixels[0] <= pixels[2]);
    CHECK(pixels[3] > 0);
}

#if defined(HBN_WATER_HAS_STREAMING)

TEST_CASE("water cell provider loads and releases local sidecars") {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_water_cell_provider_test";
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
    std::filesystem::create_directories(root, ignored);
    {
        std::ofstream output(root / "lake.hbnwater", std::ios::binary);
        output << kWaterJson;
    }

    hbn::World world;
    hbn::water::WaterCellContentProvider provider(nullptr, root.string(), false);
    std::size_t ready = 0;
    std::size_t deactivated = 0;
    provider.setReadyCallback([&ready](hbn::World&, const hbn::streaming::CellDesc&,
                                       const std::size_t index,
                                       const hbn::water::WaterAsset& asset) {
        ++ready;
        CHECK(index == 0);
        CHECK(asset.volumes.size() == 2);
    });
    provider.setDeactivatingCallback(
        [&deactivated](hbn::World&, const hbn::streaming::CellDesc&, hbn::CommandBuffer&,
                       const std::size_t, const hbn::water::WaterAsset&) { ++deactivated; });

    hbn::streaming::CellDesc cell;
    cell.slot = 3;
    cell.id = "cell_3";
    cell.water = {"lake.hbnwater"};
    provider.onCellActivating(world, cell, world.commands());
    CHECK(ready == 1);
    CHECK(provider.stats().cells == 1);
    CHECK(provider.stats().assets == 1);
    CHECK(provider.assetCount(3) == 1);
    REQUIRE(provider.asset(3) != nullptr);
    CHECK(provider.asset(3)->asset.volumes.size() == 2);

    provider.onCellDeactivating(world, cell, world.commands());
    CHECK(deactivated == 1);
    CHECK(provider.stats().cells == 0);
    CHECK(provider.stats().assets == 0);
    CHECK(provider.assetCount(3) == 0);
    provider.shutdown();
    std::filesystem::remove_all(root, ignored);
}

TEST_CASE("water cell provider applies world default settings") {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_water_cell_provider_defaults_test";
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
    std::filesystem::create_directories(root, ignored);
    {
        std::ofstream output(root / "lake.hbnwater", std::ios::binary);
        output << R"({
  "schema": 1,
  "name": "lake",
  "volumes": [
    { "center": [0, 0, 0], "extents": [2, 0, 2], "surfaceHeight": 1.0 }
  ]
})";
    }

    hbn::water::WaterSettings defaults;
    defaults.defaultDepth = 7.0f;
    defaults.shallowColor = hbn::Vec4{0.3f, 0.4f, 0.5f, 0.6f};
    defaults.deepColor = hbn::Vec4{0.1f, 0.2f, 0.3f, 0.9f};
    hbn::World world;
    hbn::water::WaterCellContentProvider provider(nullptr, root.string(), false, defaults);
    hbn::streaming::CellDesc cell;
    cell.slot = 5;
    cell.id = "cell_5";
    cell.water = {"lake.hbnwater"};
    provider.onCellActivating(world, cell, world.commands());
    REQUIRE(provider.asset(5) != nullptr);
    REQUIRE(provider.asset(5)->asset.volumes.size() == 1);
    const hbn::water::WaterVolume& volume = provider.asset(5)->asset.volumes.front();
    CHECK(volume.depth == doctest::Approx(7.0f));
    CHECK(volume.shallowColor == defaults.shallowColor);
    CHECK(volume.deepColor == defaults.deepColor);
    provider.shutdown();
    std::filesystem::remove_all(root, ignored);
}

TEST_CASE("water cell provider reports missing sidecars") {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_water_cell_provider_missing_test";
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
    std::filesystem::create_directories(root, ignored);

    hbn::World world;
    hbn::water::WaterCellContentProvider provider(nullptr, root.string(), false);
    std::size_t failed = 0;
    provider.setFailedCallback([&failed](hbn::World&, const hbn::streaming::CellDesc&,
                                         const std::size_t, const std::string& message) {
        ++failed;
        CHECK_FALSE(message.empty());
    });
    hbn::streaming::CellDesc cell;
    cell.slot = 4;
    cell.id = "cell_4";
    cell.water = {"missing.hbnwater"};
    provider.onCellActivating(world, cell, world.commands());
    CHECK(failed == 1);
    CHECK(provider.stats().failedAssets == 1);
    CHECK(provider.assetCount(4) == 0);
    CHECK_FALSE(provider.lastError().empty());
    provider.shutdown();
    std::filesystem::remove_all(root, ignored);
}

#endif

#if defined(HBN_WATER_TEST_HAS_RENDER)

TEST_CASE("water system registers mesh and removes its entity") {
    hbn::asset::RenderAssetRegistry renderAssets;
    hbn::World world;
    hbn::water::WaterSystemConfig config;
    config.surface.resolution = 2;
    config.surface.textureResolution = 2;
    hbn::water::WaterSystem system;
    std::string error;
    REQUIRE_MESSAGE(system.initialize(renderAssets, config, &error), error);

    std::uint64_t handle = 0;
    const auto flat = [](hbn::Vec3) { return 0.0f; };
    REQUIRE_MESSAGE(system.addVolume(world, makeVolume(), flat, &handle, &error), error);
    CHECK(handle != hbn::water::kInvalidWaterVolume);
    world.endFrame();

    auto view = world.registry().view<hbn::MeshRenderer>();
    REQUIRE(std::distance(view.begin(), view.end()) == 1);
    const entt::entity entity = *view.begin();
    const auto* renderer = world.registry().try_get<hbn::MeshRenderer>(entity);
    REQUIRE(renderer != nullptr);
    CHECK(renderer->mesh.valid());
    REQUIRE(renderer->materials.size() == 1);
    CHECK(renderer->materials[0].valid());
    CHECK(renderAssets.meshCount() == 1);
    CHECK(renderAssets.materialCount() == 1);
    CHECK(renderAssets.imageCount() == 1);
    CHECK(system.stats().entities == 1);

    CHECK(system.removeVolume(world, handle));
    world.endFrame();
    view = world.registry().view<hbn::MeshRenderer>();
    CHECK(std::distance(view.begin(), view.end()) == 0);
    CHECK(system.volumeCount() == 0);
}

TEST_CASE("texture_residency follows camera distance") {
    hbn::asset::RenderAssetRegistry renderAssets;
    hbn::World world;
    hbn::water::WaterSystemConfig config;
    config.surface.resolution = 2;
    config.surface.textureResolution = 8;
    config.fullDetailDistance = 0.0f;
    config.minimumDetailDistance = 100.0f;
    hbn::water::WaterSystem system;
    std::string error;
    REQUIRE_MESSAGE(system.initialize(renderAssets, config, &error), error);

    std::uint64_t handle = 0;
    const auto flat = [](hbn::Vec3) { return 0.0f; };
    REQUIRE_MESSAGE(system.addVolume(world, makeVolume(), flat, &handle, &error), error);
    const std::optional<hbn::asset::AssetGuid> image = system.image(handle);
    REQUIRE(image.has_value());
    REQUIRE(renderAssets.textureResidency().info(*image).has_value());
    CHECK(renderAssets.textureResidency().info(*image)->residentMip == 0);

    REQUIRE_MESSAGE(system.update(hbn::Vec3{1000.0f, 0.0f, 1000.0f}, &error), error);
    REQUIRE_MESSAGE(renderAssets.applyTextureResidency(&error), error);
    const auto farInfo = renderAssets.textureResidency().info(*image);
    REQUIRE(farInfo.has_value());
    CHECK(farInfo->residentMip > 0);
    CHECK(farInfo->usage == hbn::asset::TextureUsage::Water);

    REQUIRE_MESSAGE(system.update(hbn::Vec3{0.0f, 0.0f, 0.0f}, &error), error);
    REQUIRE_MESSAGE(renderAssets.applyTextureResidency(&error), error);
    const auto nearInfo = renderAssets.textureResidency().info(*image);
    REQUIRE(nearInfo.has_value());
    CHECK(nearInfo->residentMip == 0);
}

TEST_CASE("water system skips volumes fully above terrain") {
    hbn::asset::RenderAssetRegistry renderAssets;
    hbn::World world;
    hbn::water::WaterSystem system;
    std::string error;
    REQUIRE_MESSAGE(system.initialize(renderAssets, {}, &error), error);
    std::uint64_t handle = 1;
    const auto dry = [](hbn::Vec3) { return 10.0f; };
    REQUIRE_MESSAGE(system.addVolume(world, makeVolume(), dry, &handle, &error), error);
    CHECK(handle == hbn::water::kInvalidWaterVolume);
    CHECK(system.stats().dryVolumes == 1);
    CHECK(system.volumeCount() == 0);
}

#endif
