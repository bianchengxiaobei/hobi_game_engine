#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include <hbn/asset/asset.hpp>
#include <hbn/asset/render_assets.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/vegetation/vegetation_asset.hpp>
#include <hbn/vegetation/vegetation_density_editor.hpp>
#include <hbn/vegetation/vegetation_loader.hpp>

#if defined(HBN_VEGETATION_TEST_HAS_PACK)
#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/raw_file_asset.hpp>
#include <parcel/assets/serializers.hpp>
#include <parcel/core/hash.hpp>
#include <parcel/pack/pack.hpp>
#endif
#include <hbn/vegetation/vegetation_mesh.hpp>
#include <hbn/vegetation/vegetation_placement.hpp>
#include <hbn/vegetation/vegetation_render_system.hpp>
#if defined(HBN_VEGETATION_HAS_STREAMING)
#include <hbn/vegetation/vegetation_cell_renderer.hpp>
#include <hbn/vegetation/vegetation_components.hpp>
#include <hbn/vegetation/vegetation_streaming_provider.hpp>
#endif
#include <hbn/world/world.hpp>

namespace {

using hbn::Vec2;
using hbn::Vec3;
using namespace hbn::vegetation;

VegetationAsset makeAsset() {
    VegetationAsset asset;
    asset.name = "open_vegetation";
    asset.cell = "cell_0_0";
    asset.seed = 12345;
    VegetationLayer layer;
    layer.density.address = "world/open/veg_0_0_density";
    layer.density.format = VegetationDensityFormat::R8;
    VegetationSpecies species;
    species.mesh = "mesh-guid";
    species.material = "material-guid";
    species.densityPerSquareMeter = 1.0f;
    species.scale = Vec2{0.8f, 1.3f};
    species.maxSlopeDegrees = 45.0f;
    species.heightRange = Vec2{-100.0f, 100.0f};
    species.lodDistances = {40.0f, 120.0f};
    species.wind.strength = 0.5f;
    species.wind.speed = 2.0f;
    layer.species.push_back(species);
    asset.layers.push_back(layer);
    return asset;
}

VegetationDensity makeDensity(const std::uint8_t value,
                              const VegetationDensityFormat format = VegetationDensityFormat::R8) {
    VegetationDensity density;
    density.width = 4;
    density.height = 4;
    density.format = format;
    density.texels.assign(16 * (format == VegetationDensityFormat::RGBA8 ? 4 : 1), 0);
    for (std::size_t index = 0; index < 16; ++index) {
        const std::size_t stride = format == VegetationDensityFormat::RGBA8 ? 4 : 1;
        density.texels[index * stride + (stride == 4 ? 3 : 0)] = value;
    }
    return density;
}

VegetationPlacementConfig makeConfig(const float extent = 32.0f, const float chunkSize = 16.0f) {
    VegetationPlacementConfig config;
    config.origin = Vec2{0.0f, 0.0f};
    config.extent = extent;
    config.chunkSize = chunkSize;
    config.cellSlot = 7;
    config.maxInstances = 100'000;
    return config;
}

std::size_t instanceCount(const std::vector<VegetationChunk>& chunks) {
    std::size_t count = 0;
    for (const VegetationChunk& chunk : chunks) {
        count += chunk.instances.size();
    }
    return count;
}

const VegetationInstance* firstInstance(const std::vector<VegetationChunk>& chunks) {
    for (const VegetationChunk& chunk : chunks) {
        if (!chunk.instances.empty()) {
            return &chunk.instances.front();
        }
    }
    return nullptr;
}

#if defined(HBN_VEGETATION_TEST_HAS_PACK)
std::string toUtf8(const std::filesystem::path& path) {
    const std::u8string value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

parcel::core::AssetGuid guidFrom(const std::string_view name) {
    const parcel::core::Hash256 hash =
        parcel::core::Sha256("hbn.vegetation.test:" + std::string(name));
    std::array<std::byte, 16> bytes{};
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        bytes[index] = static_cast<std::byte>(hash.bytes[index]);
    }
    return parcel::core::Guid128::FromBytes(std::span<const std::byte, 16>(bytes));
}

void writeBytes(const std::filesystem::path& path, const std::span<const std::byte> data) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary);
    REQUIRE(file.good());
    file.write(reinterpret_cast<const char*>(data.data()),
               static_cast<std::streamsize>(data.size()));
    REQUIRE(file.good());
}

std::string packRaw(const parcel::assets::TypeRegistry& registry,
                    const std::filesystem::path& cooked, const std::string_view name,
                    const std::span<const std::byte> data) {
    parcel::assets::RawFileAsset raw;
    raw.name = std::string(name);
    raw.data.assign(data.begin(), data.end());
    const parcel::core::AssetGuid guid = guidFrom(name);
    const auto encoded = parcel::assets::EncodeAssetBytes(raw, registry);
    REQUIRE(encoded);
    const std::string address = "assets/" + guid.ToHex() + ".prca";
    writeBytes(cooked / address, encoded.Value());
    return address;
}
#endif

} // namespace

TEST_CASE("vegetation asset JSON round trips") {
#if defined(HBN_VEGETATION_TEST_HAS_PARCEL)
    const std::string text = R"({
  "schema": 1,
  "name": "open_vegetation",
  "cell": "cell_0_0",
  "seed": 12345,
  "layers": [
    {
      "density": { "address": "world/open/veg_0_0_density", "format": "r8" },
      "species": [
        {
          "mesh": "mesh-guid",
          "material": "material-guid",
          "densityPerSquareMeter": 0.2,
          "scale": [0.8, 1.3],
          "maxSlopeDegrees": 35.0,
          "heightRange": [0.0, 250.0],
          "lodDistances": [40.0, 120.0],
          "wind": { "strength": 0.5, "speed": 2.0 }
        }
      ]
    }
  ]
})";
    VegetationAsset parsed;
    std::string error;
    REQUIRE(parseVegetationAsset(text, parsed, &error));
    CHECK(parsed.name == "open_vegetation");
    CHECK(parsed.cell == "cell_0_0");
    CHECK(parsed.seed == 12345);
    REQUIRE(parsed.layers.size() == 1);
    CHECK(parsed.layers[0].density.address == "world/open/veg_0_0_density");
    CHECK(parsed.layers[0].density.format == VegetationDensityFormat::R8);
    REQUIRE(parsed.layers[0].species.size() == 1);
    CHECK(parsed.layers[0].species[0].mesh == "mesh-guid");
    CHECK(parsed.layers[0].species[0].material == "material-guid");
    CHECK(parsed.layers[0].species[0].densityPerSquareMeter == doctest::Approx(0.2f));
    CHECK(parsed.layers[0].species[0].maxSlopeDegrees == doctest::Approx(35.0f));
    CHECK(parsed.layers[0].species[0].scale.y == doctest::Approx(1.3f));
    CHECK(parsed.layers[0].species[0].heightRange.y == doctest::Approx(250.0f));
    REQUIRE(parsed.layers[0].species[0].lodDistances.size() == 2);
    CHECK(parsed.layers[0].species[0].lodDistances[1] == doctest::Approx(120.0f));
    CHECK(parsed.layers[0].species[0].wind.strength == doctest::Approx(0.5f));
    CHECK(parsed.layers[0].species[0].wind.speed == doctest::Approx(2.0f));

    const std::string serialized = serializeVegetationAsset(parsed);
    VegetationAsset roundTripped;
    REQUIRE(parseVegetationAsset(serialized, roundTripped, &error));
    CHECK(roundTripped.seed == parsed.seed);
    REQUIRE(roundTripped.layers.size() == parsed.layers.size());
    REQUIRE(roundTripped.layers[0].species.size() == parsed.layers[0].species.size());
    CHECK(roundTripped.layers[0].species[0].mesh == parsed.layers[0].species[0].mesh);
    CHECK(roundTripped.layers[0].species[0].densityPerSquareMeter ==
          doctest::Approx(parsed.layers[0].species[0].densityPerSquareMeter));
    CHECK(roundTripped.layers[0].species[0].lodDistances[0] ==
          doctest::Approx(parsed.layers[0].species[0].lodDistances[0]));
    CHECK(roundTripped.layers[0].species[0].wind.strength == doctest::Approx(0.5f));
    CHECK(roundTripped.layers[0].species[0].wind.speed == doctest::Approx(2.0f));
#else
    CHECK(true);
#endif
}

TEST_CASE("vegetation density decodes R8 and RGBA8 alpha") {
    const std::vector<std::uint8_t> r8 = {0, 64, 128, 255};
    VegetationDensity decoded;
    std::string error;
    REQUIRE(decodeVegetationDensity(std::as_bytes(std::span(r8)), 2, 2, VegetationDensityFormat::R8,
                                    decoded, &error));
    CHECK(decoded.sample(0.0f, 0.0f) == doctest::Approx(0.0f));
    CHECK(decoded.sample(1.0f, 0.0f) == doctest::Approx(64.0f / 255.0f));
    CHECK(decoded.sample(1.0f, 1.0f) == doctest::Approx(1.0f));

    const std::vector<std::uint8_t> rgba = {10, 20, 30, 0,   40,  50,  60,  64,
                                            70, 80, 90, 128, 100, 110, 120, 255};
    REQUIRE(decodeVegetationDensity(std::as_bytes(std::span(rgba)), 2, 2,
                                    VegetationDensityFormat::RGBA8, decoded, &error));
    CHECK(decoded.sample(0.0f, 0.0f) == doctest::Approx(0.0f));
    CHECK(decoded.sample(0.0f, 1.0f) == doctest::Approx(128.0f / 255.0f));
    CHECK(decoded.sample(1.0f, 1.0f) == doctest::Approx(1.0f));

    const std::vector<std::uint8_t> wrongSize = {1, 2, 3};
    CHECK_FALSE(decodeVegetationDensity(std::as_bytes(std::span(wrongSize)), 2, 2,
                                        VegetationDensityFormat::R8, decoded, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("vegetation placement is deterministic for the same seed") {
    const VegetationAsset asset = makeAsset();
    const VegetationDensity density = makeDensity(255);
    const VegetationHeightSampler flat = [](float, float) { return 0.0f; };
    const VegetationPlacementConfig config = makeConfig();

    std::vector<VegetationChunk> first;
    std::vector<VegetationChunk> second;
    VegetationPlacementStats firstStats;
    REQUIRE(generateVegetationPlacement(asset, std::span(&density, 1), flat, config, first,
                                        &firstStats));
    REQUIRE(generateVegetationPlacement(asset, std::span(&density, 1), flat, config, second));
    REQUIRE(first.size() == 4);
    REQUIRE(instanceCount(first) > 100);
    REQUIRE(instanceCount(first) == instanceCount(second));
    CHECK(firstStats.placed == instanceCount(first));

    bool allEqual = true;
    for (std::size_t chunkIndex = 0; chunkIndex < first.size(); ++chunkIndex) {
        REQUIRE(first[chunkIndex].instances.size() == second[chunkIndex].instances.size());
        for (std::size_t instanceIndex = 0; instanceIndex < first[chunkIndex].instances.size();
             ++instanceIndex) {
            const VegetationInstance& a = first[chunkIndex].instances[instanceIndex];
            const VegetationInstance& b = second[chunkIndex].instances[instanceIndex];
            allEqual = allEqual && a.position.x == b.position.x && a.position.y == b.position.y &&
                       a.position.z == b.position.z && a.yawRadians == b.yawRadians &&
                       a.scale == b.scale && a.layer == b.layer && a.species == b.species;
        }
    }
    CHECK(allEqual);

    VegetationAsset otherSeed = asset;
    otherSeed.seed += 1;
    std::vector<VegetationChunk> third;
    REQUIRE(generateVegetationPlacement(otherSeed, std::span(&density, 1), flat, config, third));
    const VegetationInstance* firstOther = firstInstance(first);
    const VegetationInstance* firstChanged = firstInstance(third);
    REQUIRE(firstOther != nullptr);
    REQUIRE(firstChanged != nullptr);
    CHECK(firstChanged->position.x != firstOther->position.x);
}

TEST_CASE("vegetation placement applies density and terrain filters") {
    const VegetationAsset asset = makeAsset();
    const VegetationPlacementConfig config = makeConfig();
    const VegetationHeightSampler flat = [](float, float) { return 0.0f; };

    const VegetationDensity empty = makeDensity(0);
    std::vector<VegetationChunk> chunks;
    VegetationPlacementStats stats;
    REQUIRE(generateVegetationPlacement(asset, std::span(&empty, 1), flat, config, chunks, &stats));
    CHECK(stats.placed == 0);
    CHECK(instanceCount(chunks) == 0);
    CHECK(stats.candidates > 0);
    CHECK(stats.rejectedDensity + stats.rejectedOutside == stats.candidates);

    const VegetationDensity full = makeDensity(255);
    const VegetationHeightSampler high = [](float, float) { return 150.0f; };
    REQUIRE(generateVegetationPlacement(asset, std::span(&full, 1), high, config, chunks, &stats));
    CHECK(stats.placed == 0);
    CHECK(stats.rejectedHeight > 0);

    const VegetationHeightSampler steep = [](float x, float) { return x * 1.7320508f; };
    REQUIRE(generateVegetationPlacement(asset, std::span(&full, 1), steep, config, chunks, &stats));
    CHECK(stats.placed == 0);
    CHECK(stats.rejectedSlope > 0);
}

TEST_CASE("vegetation placement enforces the instance budget") {
    VegetationAsset asset = makeAsset();
    const VegetationDensity density = makeDensity(255);
    const VegetationHeightSampler flat = [](float, float) { return 0.0f; };
    VegetationPlacementConfig config = makeConfig();
    config.maxInstances = 10;

    std::vector<VegetationChunk> chunks;
    VegetationPlacementStats stats;
    REQUIRE(
        generateVegetationPlacement(asset, std::span(&density, 1), flat, config, chunks, &stats));
    CHECK(stats.placed == 10);
    CHECK(instanceCount(chunks) == 10);
    CHECK(stats.skippedBudget > 0);
}

TEST_CASE("vegetation placement assigns instances to their chunk") {
    const VegetationAsset asset = makeAsset();
    const VegetationDensity density = makeDensity(255);
    const VegetationHeightSampler flat = [](float, float) { return 0.0f; };
    const VegetationPlacementConfig config = makeConfig(32.0f, 16.0f);

    std::vector<VegetationChunk> chunks;
    REQUIRE(generateVegetationPlacement(asset, std::span(&density, 1), flat, config, chunks));
    REQUIRE(instanceCount(chunks) > 0);
    for (const VegetationChunk& chunk : chunks) {
        REQUIRE(chunk.x < 2);
        REQUIRE(chunk.z < 2);
        for (const VegetationInstance& instance : chunk.instances) {
            const float localX = instance.position.x;
            const float localZ = instance.position.z;
            CHECK(localX >= static_cast<float>(chunk.x) * config.chunkSize);
            CHECK(localX < static_cast<float>(chunk.x + 1) * config.chunkSize);
            CHECK(localZ >= static_cast<float>(chunk.z) * config.chunkSize);
            CHECK(localZ < static_cast<float>(chunk.z + 1) * config.chunkSize);
        }
    }
}

TEST_CASE("vegetation placement rejects mismatched inputs") {
    const VegetationAsset asset = makeAsset();
    const VegetationDensity density = makeDensity(255);
    const VegetationHeightSampler flat = [](float, float) { return 0.0f; };
    const VegetationPlacementConfig config = makeConfig();
    std::vector<VegetationChunk> chunks;
    std::string error;

    CHECK_FALSE(generateVegetationPlacement(asset, std::span<const VegetationDensity>{}, flat,
                                            config, chunks, nullptr, &error));
    CHECK_FALSE(error.empty());

    error.clear();
    CHECK_FALSE(generateVegetationPlacement(
        asset, std::span(&density, 1), VegetationHeightSampler{}, config, chunks, nullptr, &error));
    CHECK_FALSE(error.empty());
}

VegetationPrototype makeTrianglePrototype() {
    VegetationPrototype prototype;
    prototype.vertices = {
        {Vec3{0.0f, 0.0f, 0.0f}, Vec3{0.0f, 1.0f, 0.0f}, Vec2{0.0f, 0.0f}},
        {Vec3{0.0f, 1.0f, 0.0f}, Vec3{0.0f, 1.0f, 0.0f}, Vec2{0.5f, 1.0f}},
        {Vec3{1.0f, 0.0f, 0.0f}, Vec3{0.0f, 1.0f, 0.0f}, Vec2{1.0f, 0.0f}},
    };
    prototype.indices = {0, 1, 2};
    return prototype;
}

VegetationChunk makeRenderChunk(const std::uint32_t x, const std::uint32_t z,
                                const std::uint32_t count) {
    VegetationChunk chunk;
    chunk.x = x;
    chunk.z = z;
    chunk.boundsMin = Vec3{static_cast<float>(x) * 16.0f, 0.0f, static_cast<float>(z) * 16.0f};
    chunk.boundsMax =
        Vec3{static_cast<float>(x + 1) * 16.0f, 0.0f, static_cast<float>(z + 1) * 16.0f};
    for (std::uint32_t index = 0; index < count; ++index) {
        VegetationInstance instance;
        instance.position =
            Vec3{chunk.boundsMin.x + 2.0f + static_cast<float>(index), static_cast<float>(index),
                 chunk.boundsMin.z + 2.0f + static_cast<float>(index)};
        chunk.instances.push_back(instance);
    }
    return chunk;
}

hbn::asset::AssetGuid makeGuid(const std::uint8_t value) {
    hbn::asset::AssetGuid guid;
    guid.bytes[0] = value;
    return guid;
}
TEST_CASE("vegetation chunk mesh merges prototypes with transform and lod stride") {
    VegetationChunk chunk = makeRenderChunk(0, 0, 4);
    chunk.instances[0].position = Vec3{10.0f, 5.0f, 20.0f};
    chunk.instances[0].yawRadians = 1.57079632679f;
    chunk.instances[0].scale = 2.0f;
    VegetationPrototypeTable prototypes(1);
    prototypes[0].push_back(makeTrianglePrototype());
    std::string error;

    VegetationChunkMesh mesh;
    REQUIRE_MESSAGE(buildVegetationChunkMesh(chunk, prototypes, 0, 1, mesh, &error), error);
    CHECK(mesh.sourceInstances == 4);
    CHECK(mesh.emittedInstances == 4);
    CHECK(mesh.vertices.size() == 12);
    CHECK(mesh.indices.size() == 12);
    REQUIRE(mesh.vertices.size() >= 3);
    CHECK(mesh.vertices[2].position.x == doctest::Approx(10.0f));
    CHECK(mesh.vertices[2].position.y == doctest::Approx(5.0f));
    CHECK(mesh.vertices[2].position.z == doctest::Approx(22.0f));

    VegetationChunkMesh coarse;
    REQUIRE_MESSAGE(buildVegetationChunkMesh(chunk, prototypes, 2, 4, coarse, &error), error);
    CHECK(coarse.emittedInstances == 1);
    CHECK(coarse.vertices.size() == 3);

    VegetationPrototypeTable missing(1);
    error.clear();
    CHECK_FALSE(buildVegetationChunkMesh(chunk, missing, 0, 1, mesh, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("vegetation prototype lods decimate triangles deterministically") {
    VegetationPrototype prototype = makeTrianglePrototype();
    prototype.lodDistances = {12.0f, 24.0f};
    prototype.windStrengthScale = 0.5f;
    prototype.windSpeedScale = 2.0f;
    VegetationPrototype lod0;
    VegetationPrototype lod1;
    std::string error;
    REQUIRE_MESSAGE(buildVegetationPrototypeLod(prototype, 0, lod0, &error), error);
    REQUIRE_MESSAGE(buildVegetationPrototypeLod(prototype, 1, lod1, &error), error);
    CHECK(lod0.indices == prototype.indices);
    CHECK(lod0.lodDistances == prototype.lodDistances);
    CHECK(lod1.lodDistances == prototype.lodDistances);
    CHECK(lod0.windStrengthScale == prototype.windStrengthScale);
    CHECK(lod1.windStrengthScale == prototype.windStrengthScale);
    CHECK(lod0.windSpeedScale == prototype.windSpeedScale);
    CHECK(lod1.windSpeedScale == prototype.windSpeedScale);
    CHECK(lod1.vertices.size() == prototype.vertices.size());
    CHECK(lod1.indices.size() == prototype.indices.size());

    VegetationPrototype twoTriangles = prototype;
    twoTriangles.indices.insert(twoTriangles.indices.end(), prototype.indices.begin(),
                                prototype.indices.end());
    VegetationPrototype decimated;
    REQUIRE_MESSAGE(buildVegetationPrototypeLod(twoTriangles, 1, decimated, &error), error);
    CHECK(decimated.indices.size() == 3);
    CHECK(decimated.indices[0] == twoTriangles.indices[0]);

    VegetationPrototype empty;
    CHECK_FALSE(buildVegetationPrototypeLod(empty, 0, decimated, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("vegetation wind requires the instanced render path") {
    hbn::asset::RenderAssetRegistry renderAssets;
    VegetationRenderConfig config;
    config.wind = true;
    config.instancing = false;
    VegetationChunkRenderSystem system;
    std::string error;
    CHECK_FALSE(system.initialize(renderAssets, makeGuid(0x74), makeGuid(0x64), config, &error));
    CHECK(error.find("instanced") != std::string::npos);
}

TEST_CASE("vegetation prototypes reject invalid lod distances") {
    hbn::asset::RenderAssetRegistry renderAssets;
    VegetationRenderConfig config;
    config.instancing = true;
    VegetationChunkRenderSystem system;
    std::string error;
    REQUIRE_MESSAGE(system.initialize(renderAssets, makeGuid(0x75), makeGuid(0x65), config, &error),
                    error);

    VegetationPrototype prototype = makeTrianglePrototype();
    prototype.lodDistances = {0.0f};
    CHECK_FALSE(system.setPrototype(0, 0, prototype, &error));
    CHECK(error.find("lodDistances") != std::string::npos);

    prototype.lodDistances = {20.0f, 10.0f};
    CHECK_FALSE(system.setPrototype(0, 0, prototype, &error));
    CHECK(error.find("lodDistances") != std::string::npos);

    prototype.lodDistances = {1.0f, 2.0f, 3.0f, 4.0f, 5.0f};
    CHECK_FALSE(system.setPrototype(0, 0, prototype, &error));
    CHECK(error.find("lodDistances") != std::string::npos);

    prototype.lodDistances = {10.0f, 20.0f};
    CHECK_MESSAGE(system.setPrototype(0, 0, prototype, &error), error);
}

TEST_CASE("vegetation render system builds lod meshes and culls by distance") {
    hbn::asset::RenderAssetRegistry renderAssets;
    hbn::World world;
    const hbn::asset::AssetGuid materialGuid = makeGuid(0x61);
    const hbn::asset::AssetGuid baseGuid = makeGuid(0x71);
    std::string error;

    hbn::asset::ProceduralMaterialDesc material;
    material.name = "vegetation-material";
    REQUIRE_MESSAGE(renderAssets.addProceduralMaterial(materialGuid, material, &error), error);

    VegetationRenderConfig config;
    config.lodDistances = {10.0f, 20.0f, 40.0f};
    config.drawDistance = 100.0f;
    config.hysteresis = 0.0f;
    config.maxMeshBuildsPerUpdate = 2;

    VegetationChunkRenderSystem system;
    REQUIRE_MESSAGE(system.initialize(renderAssets, baseGuid, materialGuid, config, &error), error);
    REQUIRE_MESSAGE(system.setPrototype(0, 0, makeTrianglePrototype(), &error), error);
    const VegetationChunkKey key{0, 0};
    REQUIRE_MESSAGE(system.addChunk(world, makeRenderChunk(0, 0, 4), &error), error);
    CHECK(system.chunkCount() == 1);

    REQUIRE_MESSAGE(system.update(world, Vec3{8.0f, 0.0f, 8.0f}, &error), error);
    world.endFrame();
    auto view = world.registry().view<hbn::MeshRenderer>();
    REQUIRE(std::distance(view.begin(), view.end()) == 1);
    const entt::entity entity = *view.begin();
    const auto* renderer = world.registry().try_get<hbn::MeshRenderer>(entity);
    REQUIRE(renderer != nullptr);
    REQUIRE(system.activeMesh(key).has_value());
    CHECK(renderer->mesh == *system.activeMesh(key));
    CHECK(renderer->materials.size() == 1);
    CHECK(renderer->materials[0] == materialGuid);
    CHECK(system.activeLod(key) == 0);
    CHECK(system.stats().entities == 1);
    CHECK(system.stats().visibleChunks == 1);
    CHECK(system.stats().builtMeshes == 1);
    const hbn::asset::AssetGuid lod0Mesh = *system.activeMesh(key);
    CHECK(renderAssets.meshIndex(lod0Mesh).has_value());

    REQUIRE_MESSAGE(system.update(world, Vec3{30.0f, 0.0f, 0.0f}, &error), error);
    world.endFrame();
    CHECK(system.activeLod(key) == 2);
    REQUIRE(system.activeMesh(key).has_value());
    CHECK(*system.activeMesh(key) != lod0Mesh);
    CHECK(system.stats().builtMeshes == 2);
    CHECK(system.stats().meshUpdates == 2);
    CHECK(system.stats().lodSwitches == 2);

    REQUIRE_MESSAGE(system.update(world, Vec3{500.0f, 0.0f, 500.0f}, &error), error);
    world.endFrame();
    CHECK(system.stats().culled == 1);
    CHECK(world.registry().try_get<hbn::Disabled>(entity) != nullptr);

    REQUIRE_MESSAGE(system.update(world, Vec3{8.0f, 0.0f, 8.0f}, &error), error);
    world.endFrame();
    CHECK(world.registry().try_get<hbn::Disabled>(entity) == nullptr);
    CHECK(system.activeLod(key) == 0);
    CHECK(system.stats().visibleChunks == 1);

    CHECK(system.removeChunk(world, key));
    world.endFrame();
    const auto emptyView = world.registry().view<hbn::MeshRenderer>();
    CHECK(emptyView.begin() == emptyView.end());
    CHECK(system.chunkCount() == 0);
}

TEST_CASE("vegetation render system budgets mesh builds per update") {
    hbn::asset::RenderAssetRegistry renderAssets;
    hbn::World world;
    const hbn::asset::AssetGuid materialGuid = makeGuid(0x62);
    const hbn::asset::AssetGuid baseGuid = makeGuid(0x72);
    std::string error;

    hbn::asset::ProceduralMaterialDesc material;
    material.name = "vegetation-material";
    REQUIRE_MESSAGE(renderAssets.addProceduralMaterial(materialGuid, material, &error), error);

    VegetationRenderConfig config;
    config.lodDistances = {64.0f, 128.0f};
    config.drawDistance = 200.0f;
    config.maxMeshBuildsPerUpdate = 1;

    VegetationChunkRenderSystem system;
    REQUIRE_MESSAGE(system.initialize(renderAssets, baseGuid, materialGuid, config, &error), error);
    REQUIRE_MESSAGE(system.setPrototype(0, 0, makeTrianglePrototype(), &error), error);
    REQUIRE_MESSAGE(system.addChunk(world, makeRenderChunk(0, 0, 4), &error), error);
    REQUIRE_MESSAGE(system.addChunk(world, makeRenderChunk(1, 0, 4), &error), error);

    REQUIRE_MESSAGE(system.update(world, Vec3{8.0f, 0.0f, 8.0f}, &error), error);
    world.endFrame();
    CHECK(system.stats().builtMeshes == 1);
    CHECK(system.stats().entities == 1);

    REQUIRE_MESSAGE(system.update(world, Vec3{8.0f, 0.0f, 8.0f}, &error), error);
    world.endFrame();
    CHECK(system.stats().builtMeshes == 2);
    CHECK(system.stats().entities == 2);
}
#if defined(HBN_VEGETATION_TEST_HAS_RENDER)
TEST_CASE("vegetation merged chunks fade in switched lods") {
    hbn::asset::RenderAssetRegistry renderAssets;
    hbn::World world;
    const hbn::asset::AssetGuid materialGuid = makeGuid(0x66);
    const hbn::asset::AssetGuid baseGuid = makeGuid(0x76);
    std::string error;
    hbn::asset::ProceduralMaterialDesc material;
    material.name = "vegetation-fade-material";
    REQUIRE_MESSAGE(renderAssets.addProceduralMaterial(materialGuid, material, &error), error);

    VegetationRenderConfig config;
    config.lodDistances = {10.0f, 20.0f};
    config.drawDistance = 100.0f;
    config.hysteresis = 0.0f;
    config.lodFadeSeconds = 0.5f;
    VegetationChunkRenderSystem system;
    REQUIRE_MESSAGE(system.initialize(renderAssets, baseGuid, materialGuid, config, &error), error);
    REQUIRE_MESSAGE(system.setPrototype(0, 0, makeTrianglePrototype(), &error), error);
    const VegetationChunkKey key{0, 0};
    REQUIRE_MESSAGE(system.addChunk(world, makeRenderChunk(0, 0, 1), &error), error);

    REQUIRE_MESSAGE(system.update(world, Vec3{8.0f, 0.0f, 8.0f}, 0.1f, &error), error);
    world.endFrame();
    REQUIRE(system.activeLod(key) == 0);
    auto fadeView = world.registry().view<hbn::RenderLodFade>();
    REQUIRE(std::distance(fadeView.begin(), fadeView.end()) == 1);

    REQUIRE_MESSAGE(system.update(world, Vec3{20.0f, 0.0f, 8.0f}, 0.1f, &error), error);
    world.endFrame();
    REQUIRE(system.activeLod(key) == 1);
    CHECK(system.stats().fadingInstances == 1);
    for (const entt::entity entity : world.registry().view<hbn::RenderLodFade>()) {
        const auto* fade = world.registry().try_get<hbn::RenderLodFade>(entity);
        REQUIRE(fade != nullptr);
        CHECK(fade->value.x == doctest::Approx(0.2f));
    }

    REQUIRE_MESSAGE(system.update(world, Vec3{20.0f, 0.0f, 8.0f}, 0.2f, &error), error);
    world.endFrame();
    CHECK(system.stats().fadingInstances == 1);
    REQUIRE_MESSAGE(system.update(world, Vec3{20.0f, 0.0f, 8.0f}, 0.2f, &error), error);
    world.endFrame();
    CHECK(system.stats().fadingInstances == 0);
}

TEST_CASE("material textures follow chunk residency") {
    hbn::asset::RenderAssetRegistry renderAssets;
    hbn::World world;
    const hbn::asset::AssetGuid materialGuid = makeGuid(0x68);
    const hbn::asset::AssetGuid baseGuid = makeGuid(0x78);
    const hbn::asset::AssetGuid baseColorGuid = makeGuid(0x28);
    const hbn::asset::AssetGuid normalGuid = makeGuid(0x29);
    std::string error;

    std::vector<std::uint8_t> pixels(8 * 8 * 4, 255);
    for (const hbn::asset::AssetGuid imageGuid : {baseColorGuid, normalGuid}) {
        hbn::asset::ProceduralImageDesc image;
        image.name = "vegetation.texture";
        image.width = 8;
        image.height = 8;
        image.pixels = pixels;
        REQUIRE_MESSAGE(renderAssets.addProceduralImage(imageGuid, image, &error), error);
    }
    hbn::asset::ProceduralMaterialDesc material;
    material.name = "vegetation-textured";
    material.baseColorTexture = baseColorGuid;
    material.normalTexture = normalGuid;
    REQUIRE_MESSAGE(renderAssets.addProceduralMaterial(materialGuid, material, &error), error);

    const std::vector<hbn::asset::AssetGuid> textures = renderAssets.materialTextures(materialGuid);
    REQUIRE(textures.size() == 2);
    CHECK(textures[0] == baseColorGuid);
    CHECK(textures[1] == normalGuid);

    VegetationRenderConfig config;
    config.lodDistances = {16.0f, 32.0f};
    config.drawDistance = 200.0f;
    config.textureFullDetailDistance = 16.0f;
    config.textureMinimumDetailDistance = 128.0f;
    VegetationChunkRenderSystem system;
    REQUIRE_MESSAGE(system.initialize(renderAssets, baseGuid, materialGuid, config, &error), error);
    REQUIRE_MESSAGE(system.setPrototype(0, 0, makeTrianglePrototype(), &error), error);
    REQUIRE_MESSAGE(system.addChunk(world, makeRenderChunk(0, 0, 4), &error), error);

    REQUIRE_MESSAGE(system.update(world, Vec3{8.0f, 0.0f, 8.0f}, &error), error);
    for (const hbn::asset::AssetGuid imageGuid : {baseColorGuid, normalGuid}) {
        const auto info = renderAssets.textureResidency().info(imageGuid);
        REQUIRE(info.has_value());
        CHECK(info->usage == hbn::asset::TextureUsage::Vegetation);
        CHECK(info->cell.has_value());
        CHECK(*info->cell == 0);
        CHECK(info->requestedMip == 0);
    }

    REQUIRE_MESSAGE(system.update(world, Vec3{140.0f, 0.0f, 8.0f}, &error), error);
    REQUIRE_MESSAGE(renderAssets.applyTextureResidency(&error), error);
    for (const hbn::asset::AssetGuid imageGuid : {baseColorGuid, normalGuid}) {
        const auto info = renderAssets.textureResidency().info(imageGuid);
        REQUIRE(info.has_value());
        CHECK(info->residentMip > 0);
    }

    REQUIRE_MESSAGE(system.update(world, Vec3{8.0f, 0.0f, 8.0f}, &error), error);
    REQUIRE_MESSAGE(renderAssets.applyTextureResidency(&error), error);
    for (const hbn::asset::AssetGuid imageGuid : {baseColorGuid, normalGuid}) {
        const auto info = renderAssets.textureResidency().info(imageGuid);
        REQUIRE(info.has_value());
        CHECK(info->residentMip == 0);
    }
}
#endif

TEST_CASE("vegetation render system enforces the nearest-first instance budget") {
    hbn::asset::RenderAssetRegistry renderAssets;
    hbn::World world;
    const hbn::asset::AssetGuid materialGuid = makeGuid(0x63);
    const hbn::asset::AssetGuid baseGuid = makeGuid(0x73);
    std::string error;

    hbn::asset::ProceduralMaterialDesc material;
    material.name = "vegetation-budget-material";
    REQUIRE_MESSAGE(renderAssets.addProceduralMaterial(materialGuid, material, &error), error);

    VegetationRenderConfig config;
    config.lodDistances = {64.0f};
    config.drawDistance = 200.0f;
    config.maxVisibleInstances = 4;
    config.maxMeshBuildsPerUpdate = 2;
    VegetationChunkRenderSystem system;
    REQUIRE_MESSAGE(system.initialize(renderAssets, baseGuid, materialGuid, config, &error), error);
    REQUIRE_MESSAGE(system.setPrototype(0, 0, makeTrianglePrototype(), &error), error);
    REQUIRE_MESSAGE(system.addChunk(world, makeRenderChunk(0, 0, 4), &error), error);
    REQUIRE_MESSAGE(system.addChunk(world, makeRenderChunk(1, 0, 4), &error), error);

    REQUIRE_MESSAGE(system.update(world, Vec3{8.0f, 0.0f, 8.0f}, &error), error);
    world.endFrame();
    CHECK(system.stats().visibleInstances == 4);
    CHECK(system.stats().budgetCulled == 1);

    REQUIRE_MESSAGE(system.update(world, Vec3{30.0f, 0.0f, 8.0f}, &error), error);
    world.endFrame();
    CHECK(system.stats().visibleInstances == 4);
    CHECK(system.stats().budgetCulled == 1);
}

#if defined(HBN_VEGETATION_TEST_HAS_RENDER)
TEST_CASE("vegetation instanced renderer creates batched entities with wind and lod fade") {
    hbn::asset::RenderAssetRegistry renderAssets;
    hbn::World world;
    const hbn::asset::AssetGuid materialGuid = makeGuid(0x65);
    const hbn::asset::AssetGuid baseGuid = makeGuid(0x75);
    std::string error;

    hbn::asset::ProceduralMaterialDesc material;
    material.name = "vegetation-instanced-material";
    REQUIRE_MESSAGE(renderAssets.addProceduralMaterial(materialGuid, material, &error), error);

    VegetationRenderConfig config;
    config.instancing = true;
    config.lodDistances = {25.0f, 50.0f};
    config.drawDistance = 100.0f;
    config.hysteresis = 0.0f;
    config.lodFadeSeconds = 0.5f;
    config.wind = true;
    config.windStrength = 0.2f;
    config.windSpeed = 1.0f;

    VegetationChunkRenderSystem system;
    REQUIRE_MESSAGE(system.initialize(renderAssets, baseGuid, materialGuid, config, &error), error);
    REQUIRE_MESSAGE(system.setPrototype(0, 0, makeTrianglePrototype(), &error), error);
    VegetationChunk chunk = makeRenderChunk(0, 0, 2);
    chunk.instances[0].position = Vec3{2.0f, 0.0f, 0.0f};
    chunk.instances[1].position = Vec3{20.0f, 0.0f, 0.0f};
    const VegetationChunkKey key{0, 0};
    REQUIRE_MESSAGE(system.addChunk(world, std::move(chunk), key, &error), error);

    const auto rotationAt = [&world](const float x) {
        for (const entt::entity entity : world.registry().view<hbn::LocalTransform>()) {
            const auto* transform = world.registry().try_get<hbn::LocalTransform>(entity);
            if (transform != nullptr && std::abs(transform->position.x - x) < 0.01f) {
                return transform->rotation;
            }
        }
        return hbn::Quat{};
    };

    REQUIRE_MESSAGE(system.update(world, Vec3{0.0f, 0.0f, 0.0f}, 0.0f, &error), error);
    world.endFrame();
    CHECK(system.instanced());
    CHECK(system.stats().instanceEntities == 2);
    CHECK(system.stats().entities == 2);
    CHECK(system.stats().windInstances == 2);
    auto meshView = world.registry().view<hbn::MeshRenderer>();
    CHECK(std::distance(meshView.begin(), meshView.end()) == 2);
    auto fadeView = world.registry().view<hbn::RenderLodFade>();
    CHECK(std::distance(fadeView.begin(), fadeView.end()) == 2);
    REQUIRE(system.activeLod(key) == 0);

    const hbn::Quat beforeWind = rotationAt(2.0f);
    REQUIRE_MESSAGE(system.update(world, Vec3{70.0f, 0.0f, 0.0f}, 0.25f, &error), error);
    world.endFrame();
    const hbn::Quat afterWind = rotationAt(2.0f);
    CHECK_FALSE(beforeWind == afterWind);
    CHECK(system.stats().lodSwitches >= 2);
    CHECK(system.stats().fadingInstances == 2);
    REQUIRE(system.activeLod(key) == 1);
    CHECK(system.activeMesh(key).has_value());

    for (const entt::entity entity : world.registry().view<hbn::RenderLodFade>()) {
        const auto* fade = world.registry().try_get<hbn::RenderLodFade>(entity);
        REQUIRE(fade != nullptr);
        CHECK(fade->value.x == doctest::Approx(0.5f));
    }

    REQUIRE_MESSAGE(system.update(world, Vec3{70.0f, 0.0f, 0.0f}, 0.25f, &error), error);
    world.endFrame();
    CHECK(system.stats().fadingInstances == 0);
    for (const entt::entity entity : world.registry().view<hbn::RenderLodFade>()) {
        const auto* fade = world.registry().try_get<hbn::RenderLodFade>(entity);
        REQUIRE(fade != nullptr);
        CHECK(fade->value.x == doctest::Approx(1.0f));
    }

    CHECK(system.removeChunk(world, key));
    world.endFrame();
    CHECK(world.registry().view<hbn::MeshRenderer>().empty());
    CHECK(system.stats().entities == 0);
}

TEST_CASE("vegetation instanced wind honors the species strength scale") {
    hbn::asset::RenderAssetRegistry renderAssets;
    hbn::World world;
    const hbn::asset::AssetGuid materialGuid = makeGuid(0x68);
    const hbn::asset::AssetGuid baseGuid = makeGuid(0x78);
    std::string error;

    hbn::asset::ProceduralMaterialDesc material;
    material.name = "vegetation-instanced-wind-scale";
    REQUIRE_MESSAGE(renderAssets.addProceduralMaterial(materialGuid, material, &error), error);

    VegetationRenderConfig config;
    config.instancing = true;
    config.lodDistances = {100.0f};
    config.drawDistance = 100.0f;
    config.wind = true;
    config.windStrength = 0.2f;

    VegetationChunkRenderSystem system;
    REQUIRE_MESSAGE(system.initialize(renderAssets, baseGuid, materialGuid, config, &error), error);
    VegetationPrototype prototype = makeTrianglePrototype();
    prototype.windStrengthScale = 0.0f;
    REQUIRE_MESSAGE(system.setPrototype(0, 0, std::move(prototype), &error), error);
    REQUIRE_MESSAGE(
        system.addChunk(world, makeRenderChunk(0, 0, 1), VegetationChunkKey{0, 0}, &error), error);

    REQUIRE_MESSAGE(system.update(world, Vec3{0.0f, 0.0f, 0.0f}, 0.5f, &error), error);
    world.endFrame();
    REQUIRE(system.stats().instanceEntities == 1);
    const auto* transform = world.registry().try_get<hbn::LocalTransform>(
        world.registry().view<hbn::MeshRenderer>().front());
    REQUIRE(transform != nullptr);
    CHECK(transform->rotation == hbn::Quat{0.0f, 0.0f, 0.0f, 1.0f});
}

TEST_CASE("vegetation instanced renderer chooses lod per instance") {
    hbn::asset::RenderAssetRegistry renderAssets;
    hbn::World world;
    const hbn::asset::AssetGuid materialGuid = makeGuid(0x66);
    const hbn::asset::AssetGuid baseGuid = makeGuid(0x76);
    std::string error;

    hbn::asset::ProceduralMaterialDesc material;
    material.name = "vegetation-instanced-per-instance-lod";
    REQUIRE_MESSAGE(renderAssets.addProceduralMaterial(materialGuid, material, &error), error);

    VegetationRenderConfig config;
    config.instancing = true;
    config.lodDistances = {1000.0f};
    config.drawDistance = 100.0f;
    config.hysteresis = 0.0f;

    VegetationChunkRenderSystem system;
    REQUIRE_MESSAGE(system.initialize(renderAssets, baseGuid, materialGuid, config, &error), error);
    VegetationPrototype prototype = makeTrianglePrototype();
    prototype.lodDistances = {8.0f, 80.0f};
    REQUIRE_MESSAGE(system.setPrototype(0, 0, std::move(prototype), &error), error);
    VegetationChunk chunk = makeRenderChunk(0, 0, 2);
    chunk.instances[0].position = Vec3{2.0f, 0.0f, 2.0f};
    chunk.instances[1].position = Vec3{14.0f, 0.0f, 2.0f};
    const VegetationChunkKey key{0, 0};
    REQUIRE_MESSAGE(system.addChunk(world, std::move(chunk), key, &error), error);

    REQUIRE_MESSAGE(system.update(world, Vec3{0.0f, 0.0f, 0.0f}, 0.0f, &error), error);
    world.endFrame();
    CHECK(system.stats().instanceEntities == 2);
    REQUIRE(system.activeLod(key) == 0);

    const auto meshAt = [&world](const float x) {
        for (const entt::entity entity : world.registry().view<hbn::MeshRenderer>()) {
            const auto* transform = world.registry().try_get<hbn::LocalTransform>(entity);
            const auto* renderer = world.registry().try_get<hbn::MeshRenderer>(entity);
            if (transform != nullptr && renderer != nullptr &&
                std::abs(transform->position.x - x) < 0.01f) {
                return renderer->mesh;
            }
        }
        return hbn::asset::AssetGuid{};
    };

    const hbn::asset::AssetGuid nearMesh = meshAt(2.0f);
    const hbn::asset::AssetGuid farMesh = meshAt(14.0f);
    REQUIRE(nearMesh.valid());
    REQUIRE(farMesh.valid());
    CHECK(nearMesh.bytes != farMesh.bytes);
}

TEST_CASE("vegetation instanced renderer honors the 100k instance budget") {
    hbn::asset::RenderAssetRegistry renderAssets;
    hbn::World world;
    const hbn::asset::AssetGuid materialGuid = makeGuid(0x67);
    const hbn::asset::AssetGuid baseGuid = makeGuid(0x77);
    std::string error;

    hbn::asset::ProceduralMaterialDesc material;
    material.name = "vegetation-instanced-100k";
    REQUIRE_MESSAGE(renderAssets.addProceduralMaterial(materialGuid, material, &error), error);

    VegetationRenderConfig config;
    config.instancing = true;
    config.lodDistances = {4000.0f};
    config.drawDistance = 4000.0f;
    config.maxVisibleInstances = 100'000;
    config.hysteresis = 0.0f;

    VegetationChunkRenderSystem system;
    REQUIRE_MESSAGE(system.initialize(renderAssets, baseGuid, materialGuid, config, &error), error);
    REQUIRE_MESSAGE(system.setPrototype(0, 0, makeTrianglePrototype(), &error), error);

    constexpr std::uint32_t chunkCount = 100;
    constexpr std::uint32_t instancesPerChunk = 1000;
    for (std::uint32_t chunkIndex = 0; chunkIndex < chunkCount; ++chunkIndex) {
        VegetationChunk chunk;
        chunk.x = chunkIndex;
        chunk.z = 0;
        chunk.boundsMin = Vec3{static_cast<float>(chunkIndex) * 32.0f, 0.0f, 0.0f};
        chunk.boundsMax = Vec3{chunk.boundsMin.x + 32.0f, 3.0f, 32.0f};
        chunk.instances.reserve(instancesPerChunk);
        for (std::uint32_t index = 0; index < instancesPerChunk; ++index) {
            VegetationInstance instance;
            instance.position = Vec3{chunk.boundsMin.x + static_cast<float>(index % 32U) * 0.9f,
                                     0.0f, static_cast<float>(index / 32U) * 0.9f};
            chunk.instances.push_back(instance);
        }
        REQUIRE_MESSAGE(
            system.addChunk(world, std::move(chunk), VegetationChunkKey{chunkIndex, 0}, &error),
            error);
    }

    REQUIRE_MESSAGE(system.update(world, Vec3{0.0f, 0.0f, 0.0f}, 0.0f, &error), error);
    world.endFrame();
    CHECK(system.stats().visibleChunks == chunkCount);
    CHECK(system.stats().visibleInstances == 100'000);
    CHECK(system.stats().instanceEntities == 100'000);
    CHECK(system.stats().entities == 100'000);
    CHECK(system.stats().budgetCulled == 0);
    CHECK(world.registry().view<hbn::MeshRenderer>().size() == 100'000);
}
#endif

TEST_CASE("vegetation density editor paints, undoes and saves") {
    VegetationDensity density;
    density.width = 8;
    density.height = 8;
    density.format = VegetationDensityFormat::R8;
    density.texels.assign(64, 0);

    VegetationDensityEditor editor;
    REQUIRE(editor.loadDensity(density, "test-density"));
    VegetationBrushSettings brush;
    brush.radius = 2.0f;
    brush.strength = 1.0f;
    brush.hardness = 1.0f;
    brush.density = 1.0f;
    editor.setBrush(brush);
    editor.beginStroke();
    REQUIRE(editor.paint(0.5f, 0.5f));
    editor.endStroke();
    CHECK(editor.dirty());
    CHECK(editor.stats().paintedTexels > 0);
    CHECK(editor.canUndo());
    CHECK(editor.density().sample(0.5f, 0.5f) > 0.9f);

    REQUIRE(editor.undo());
    CHECK(editor.density().sample(0.5f, 0.5f) == doctest::Approx(0.0f));
    REQUIRE(editor.redo());
    CHECK(editor.density().sample(0.5f, 0.5f) > 0.9f);

    const std::filesystem::path output =
        std::filesystem::temp_directory_path() / "hbn_vegetation_density_editor_test.r8";
    REQUIRE_MESSAGE(editor.save(output, nullptr), "density save failed");
    CHECK_FALSE(editor.dirty());
    CHECK(std::filesystem::file_size(output) == 64);
    std::filesystem::remove(output);
}
TEST_CASE("vegetation density editor maps world brush positions") {
    VegetationDensity density;
    density.width = 8;
    density.height = 8;
    density.format = VegetationDensityFormat::R8;
    density.texels.assign(64, 0);

    VegetationDensityEditor editor;
    REQUIRE(editor.loadDensity(density, "test-density"));
    VegetationBrushSettings brush;
    brush.radius = 1.0f;
    brush.strength = 1.0f;
    brush.hardness = 1.0f;
    brush.density = 1.0f;
    editor.setBrush(brush);

    editor.beginStroke();
    REQUIRE(editor.paintWorld(4.0f, 4.0f, Vec2{0.0f, 0.0f}, 8.0f, false));
    editor.endStroke();
    CHECK(editor.density().sample(0.5f, 0.5f) > 0.9f);
    CHECK_FALSE(editor.paintWorld(-1.0f, 4.0f, Vec2{0.0f, 0.0f}, 8.0f, false));
    CHECK_FALSE(editor.paintWorld(4.0f, 4.0f, Vec2{0.0f, 0.0f}, 0.0f, false));

    editor.beginStroke();
    REQUIRE(editor.paintWorld(4.0f, 4.0f, Vec2{0.0f, 0.0f}, 8.0f, true));
    editor.endStroke();
    CHECK(editor.density().sample(0.5f, 0.5f) < 0.1f);
}
TEST_CASE("vegetation render system groups chunk entities by prototype material") {
    hbn::asset::RenderAssetRegistry renderAssets;
    hbn::World world;
    const hbn::asset::AssetGuid materialA = makeGuid(0xA1);
    const hbn::asset::AssetGuid materialB = makeGuid(0xB1);
    const hbn::asset::AssetGuid baseGuid = makeGuid(0xC1);
    std::string error;

    hbn::asset::ProceduralMaterialDesc materialDesc;
    materialDesc.name = "vegetation-material";
    REQUIRE_MESSAGE(renderAssets.addProceduralMaterial(materialA, materialDesc, &error), error);
    REQUIRE_MESSAGE(renderAssets.addProceduralMaterial(materialB, materialDesc, &error), error);

    VegetationRenderConfig config;
    config.lodDistances = {64.0f};
    config.drawDistance = 128.0f;
    VegetationChunkRenderSystem system;
    REQUIRE_MESSAGE(system.initialize(renderAssets, baseGuid, materialA, config, &error), error);

    VegetationPrototype prototypeA = makeTrianglePrototype();
    prototypeA.material = materialA;
    REQUIRE_MESSAGE(system.setPrototype(0, 0, std::move(prototypeA), &error), error);
    VegetationPrototype prototypeB = makeTrianglePrototype();
    prototypeB.material = materialB;
    REQUIRE_MESSAGE(system.setPrototype(1, 0, std::move(prototypeB), &error), error);

    VegetationChunk chunk;
    chunk.boundsMin = Vec3{0.0f, 0.0f, 0.0f};
    chunk.boundsMax = Vec3{16.0f, 0.0f, 16.0f};
    VegetationInstance first;
    first.position = Vec3{4.0f, 0.0f, 4.0f};
    first.layer = 0;
    first.species = 0;
    VegetationInstance second = first;
    second.position = Vec3{8.0f, 0.0f, 8.0f};
    second.layer = 1;
    chunk.instances = {first, second};

    const VegetationChunkKey key{0, 0};
    REQUIRE_MESSAGE(system.addChunk(world, chunk, key, &error), error);
    CHECK(system.groupCount(key) == 2);

    REQUIRE_MESSAGE(system.update(world, Vec3{8.0f, 0.0f, 8.0f}, &error), error);
    world.endFrame();
    CHECK(system.stats().entities == 2);
    CHECK(system.stats().builtMeshes == 2);
    CHECK(system.stats().visibleChunks == 1);
    REQUIRE(system.activeMesh(key, 0).has_value());
    REQUIRE(system.activeMesh(key, 1).has_value());
    CHECK(*system.activeMesh(key, 0) != *system.activeMesh(key, 1));

    bool sawA = false;
    bool sawB = false;
    for (const entt::entity entity : world.registry().view<hbn::MeshRenderer>()) {
        const auto* renderer = world.registry().try_get<hbn::MeshRenderer>(entity);
        REQUIRE(renderer != nullptr);
        REQUIRE(renderer->materials.size() == 1);
        sawA = sawA || renderer->materials[0] == materialA;
        sawB = sawB || renderer->materials[0] == materialB;
    }
    CHECK(sawA);
    CHECK(sawB);

    CHECK(system.removeChunk(world, key));
    world.endFrame();
    CHECK(world.registry().view<hbn::MeshRenderer>().begin() ==
          world.registry().view<hbn::MeshRenderer>().end());
}

TEST_CASE("vegetation prototypes load from registered mesh GUIDs") {
    hbn::asset::RenderAssetRegistry renderAssets;
    const hbn::asset::AssetGuid materialGuid = makeGuid(0x63);
    const hbn::asset::AssetGuid meshGuid = makeGuid(0x93);
    std::string error;

    hbn::asset::ProceduralMaterialDesc material;
    material.name = "vegetation-material";
    REQUIRE_MESSAGE(renderAssets.addProceduralMaterial(materialGuid, material, &error), error);

    const VegetationPrototype triangle = makeTrianglePrototype();
    hbn::asset::ProceduralMeshDesc mesh;
    mesh.name = "vegetation-species";
    mesh.vertices = triangle.vertices;
    mesh.indices = triangle.indices;
    mesh.material = materialGuid;
    REQUIRE_MESSAGE(renderAssets.addProceduralMesh(meshGuid, mesh, &error), error);

    VegetationAsset asset = makeAsset();
    asset.layers[0].species[0].mesh = meshGuid.toHex();
    VegetationPrototypeTable prototypes;
    REQUIRE_MESSAGE(buildVegetationPrototypes(renderAssets, asset, prototypes, &error), error);
    REQUIRE(prototypes.size() == 1);
    REQUIRE(prototypes[0].size() == 1);
    CHECK(prototypes[0][0].vertices.size() == triangle.vertices.size());
    CHECK(prototypes[0][0].indices.size() == triangle.indices.size());
    CHECK(prototypes[0][0].lodDistances == asset.layers[0].species[0].lodDistances);
    CHECK(prototypes[0][0].windStrengthScale ==
          doctest::Approx(asset.layers[0].species[0].wind.strength));
    CHECK(prototypes[0][0].windSpeedScale ==
          doctest::Approx(asset.layers[0].species[0].wind.speed));
    CHECK(prototypes[0][0].vertices[2].position.x == doctest::Approx(1.0f));

    const hbn::asset::AssetGuid missingGuid = makeGuid(0x94);
    asset.layers[0].species[0].mesh = missingGuid.toHex();
    error.clear();
    CHECK_FALSE(buildVegetationPrototypes(renderAssets, asset, prototypes, &error));
    CHECK_FALSE(error.empty());

    asset.layers[0].species[0].mesh = "not-a-guid";
    error.clear();
    CHECK_FALSE(buildVegetationPrototypes(renderAssets, asset, prototypes, &error));
    CHECK_FALSE(error.empty());
}
TEST_CASE("vegetation loader decodes density payloads from memory and files") {
#if defined(HBN_VEGETATION_TEST_HAS_PARCEL)
    const std::string descriptor = R"({
  "schema": 1,
  "cell": "cell_0_0",
  "seed": 7,
  "layers": [
    {
      "density": { "address": "density.bin", "format": "r8" },
      "species": [
        {
          "mesh": "__MESH__",
          "densityPerSquareMeter": 1.0,
          "scale": [1.0, 1.0],
          "heightRange": [0.0, 10.0],
          "lodDistances": [10.0, 20.0],
          "gameplay": { "enabled": true, "colliderRadius": 0.4, "colliderHeight": 2.0 }
        }
      ]
    }
  ]
})";
    const std::vector<std::uint8_t> densityBytes = {0, 64, 128, 255};
    const std::span<const std::byte> payload = std::as_bytes(std::span(densityBytes));
    const std::span<const std::span<const std::byte>> payloads(&payload, 1);

    VegetationData data;
    std::string error;
    REQUIRE_MESSAGE(configureVegetation(descriptor, payloads, 2, 2, data, &error), error);
    REQUIRE(data.densityMaps.size() == 1);
    CHECK(data.asset.seed == 7);
    CHECK(data.densityMaps[0].sample(1.0f, 1.0f) == doctest::Approx(1.0f));

    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_vegetation_loader_test";
    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
    REQUIRE(std::filesystem::create_directories(root, fsError));
    {
        std::ofstream descriptorFile(root / "vegetation.hbnveg", std::ios::binary);
        REQUIRE(descriptorFile.good());
        descriptorFile.write(descriptor.data(), static_cast<std::streamsize>(descriptor.size()));
        std::ofstream densityFile(root / "density.bin", std::ios::binary);
        REQUIRE(densityFile.good());
        densityFile.write(reinterpret_cast<const char*>(densityBytes.data()),
                          static_cast<std::streamsize>(densityBytes.size()));
    }
    VegetationData loaded;
    REQUIRE_MESSAGE(loadVegetation(root / "vegetation.hbnveg", 2, 2, loaded, &error), error);
    REQUIRE(loaded.densityMaps.size() == 1);
    CHECK(loaded.densityMaps[0].sample(0.0f, 0.0f) == doctest::Approx(0.0f));
    std::filesystem::remove_all(root, fsError);
#else
    CHECK(true);
#endif
}
TEST_CASE("vegetation async loader rejects uninitialized requests") {
    VegetationAsyncLoader loader;
    VegetationData data;
    std::string error;
    CHECK_FALSE(loader.initialized());
    CHECK(loader.request("assets/vegetation.prca", &error) == 0);
    CHECK_FALSE(error.empty());
    CHECK(loader.poll(1, data, &error) == VegetationLoadState::Unknown);
}

#if defined(HBN_VEGETATION_TEST_HAS_PACK)
TEST_CASE("vegetation async loader, streaming provider and cell renderer") {
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_vegetation_async_pack";
    std::filesystem::remove_all(root, fsError);
    const std::filesystem::path project = root / "project";
    const std::filesystem::path cooked = project / "cooked";
    const std::filesystem::path output = root / "build";
    std::filesystem::create_directories(cooked);

    parcel::assets::TypeRegistry registry;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(registry));
    const std::vector<std::byte> densityBytes = {std::byte{0}, std::byte{64}, std::byte{128},
                                                 std::byte{255}};
    const std::string densityAddress = packRaw(registry, cooked, "density", densityBytes);
    const hbn::asset::AssetGuid meshGuid = makeGuid(0xE1);
    std::string descriptor = R"({
  "schema": 1,
  "cell": "cell_0_0",
  "seed": 7,
  "layers": [
    {
      "density": { "address": "__DENSITY__", "format": "r8" },
      "species": [
        {
          "mesh": "__MESH__",
          "densityPerSquareMeter": 1.0,
          "scale": [1.0, 1.0],
          "heightRange": [0.0, 10.0],
          "lodDistances": [10.0, 20.0],
          "gameplay": { "enabled": true, "colliderRadius": 0.4, "colliderHeight": 2.0 }
        }
      ]
    }
  ]
})";
    const std::string marker = "__DENSITY__";
    const std::size_t markerPosition = descriptor.find(marker);
    REQUIRE(markerPosition != std::string::npos);
    descriptor.replace(markerPosition, marker.size(), densityAddress);
    const std::string meshMarker = "__MESH__";
    const std::size_t meshMarkerPosition = descriptor.find(meshMarker);
    REQUIRE(meshMarkerPosition != std::string::npos);
    descriptor.replace(meshMarkerPosition, meshMarker.size(), meshGuid.toHex());
    const std::span<const std::byte> descriptorBytes(
        reinterpret_cast<const std::byte*>(descriptor.data()), descriptor.size());
    const std::string descriptorAddress = packRaw(registry, cooked, "vegetation", descriptorBytes);

    parcel::pack::PackConfig packConfig;
    packConfig.project_root = toUtf8(project);
    packConfig.cooked_root = toUtf8(cooked);
    packConfig.output_root = toUtf8(output);
    packConfig.package_name = "hbn_vegetation_async_pack";
    packConfig.package_version = "1.0.0";
    packConfig.target = "windows";
    packConfig.jobs = 1;
    const auto addRawCollector = [&](std::string name, std::string file, std::string address) {
        parcel::pack::CollectorConfig collector;
        collector.name = std::move(name);
        collector.type = parcel::pack::CollectorType::Main;
        collector.path = "assets";
        collector.files = {std::move(file)};
        collector.address_rule = parcel::pack::AddressRule::Address;
        collector.address = std::move(address);
        collector.bundle = collector.name;
        packConfig.collectors.push_back(std::move(collector));
    };
    addRawCollector("density", guidFrom("density").ToHex() + ".prca", densityAddress);
    addRawCollector("vegetation", guidFrom("vegetation").ToHex() + ".prca", descriptorAddress);
    const auto packResult = parcel::pack::RunPack(packConfig);
    if (!packResult) {
        MESSAGE("pack failed: " << packResult.GetError().ToString());
    }
    REQUIRE(packResult);

    hbn::asset::AssetConfig config;
    config.packageName = packConfig.package_name;
    config.root = packResult.Value().output_directory;
    config.workerThreads = 1;
    config.frameBudgetMs = 2.0;
    hbn::asset::AssetService service;
    std::string error;
    REQUIRE_MESSAGE(service.initialize(config, &error), error);

    VegetationAsyncLoader loader;
    REQUIRE_MESSAGE(loader.initialize(service, 2, 2, &error), error);
    const VegetationRequestId request = loader.request(descriptorAddress, &error);
    REQUIRE_MESSAGE(request != 0, error);

    VegetationData data;
    VegetationLoadState state = VegetationLoadState::Pending;
    for (int attempt = 0; attempt < 2000 && state == VegetationLoadState::Pending; ++attempt) {
        service.update(1.0);
        state = loader.poll(request, data, &error);
        if (state == VegetationLoadState::Pending) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    REQUIRE_MESSAGE(state == VegetationLoadState::Ready, error);
    REQUIRE(data.densityMaps.size() == 1);
    CHECK(data.asset.seed == 7);
    CHECK(data.densityMaps[0].sample(1.0f, 1.0f) == doctest::Approx(1.0f));
    CHECK(loader.stats().requests == 1);
    CHECK(loader.stats().completed == 1);
    CHECK(loader.stats().pending == 0);
    CHECK(loader.stats().inFlightAssets == 0);

    loader.release(request);
    CHECK(service.handleCount() == 0);

    const VegetationRequestId cancelled = loader.request(descriptorAddress, &error);
    REQUIRE_MESSAGE(cancelled != 0, error);
    CHECK(loader.stats().pending == 1);
    loader.release(cancelled);
    CHECK(loader.stats().pending == 0);
    CHECK(service.handleCount() == 0);

#if defined(HBN_VEGETATION_HAS_STREAMING)
    hbn::World world;
    VegetationCellContentProvider provider(loader);
    hbn::streaming::StreamingService runtime;
    REQUIRE(runtime.registerProvider("vegetation", &provider));
    CHECK(runtime.unregisterProvider("vegetation"));
    std::size_t readyCells = 0;
    std::size_t failedCells = 0;
    std::size_t unloadedCells = 0;
    int readySeed = 0;
    provider.setReadyCallback([&](hbn::World&, const hbn::streaming::CellDesc&, std::size_t,
                                  const VegetationData& value) {
        ++readyCells;
        readySeed = static_cast<int>(value.asset.seed);
    });
    provider.setFailedCallback([&](hbn::World&, const hbn::streaming::CellDesc&, std::size_t,
                                   const std::string&) { ++failedCells; });
    provider.setDeactivatingCallback([&](hbn::World&, const hbn::streaming::CellDesc&,
                                         hbn::CommandBuffer&, std::size_t,
                                         const VegetationData&) { ++unloadedCells; });

    hbn::streaming::CellDesc cell;
    cell.slot = 3;
    cell.id = "cell_3_3";
    cell.vegetation = {descriptorAddress};
    provider.onCellActivating(world, cell, world.commands());
    CHECK(provider.assetCount(3) == 1);
    for (int attempt = 0;
         attempt < 2000 && provider.asset(3) == nullptr && provider.stats().failedAssets == 0;
         ++attempt) {
        service.update(1.0);
        provider.update(world, &error);
        if (provider.asset(3) == nullptr && provider.stats().failedAssets == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    REQUIRE_MESSAGE(provider.asset(3) != nullptr, error);
    CHECK(readyCells == 1);
    CHECK(failedCells == 0);
    CHECK(readySeed == 7);
    CHECK(provider.stats().cells == 1);
    CHECK(provider.stats().readyAssets == 1);

    provider.onCellDeactivating(world, cell, world.commands());
    CHECK(unloadedCells == 1);
    CHECK(provider.assetCount(3) == 0);
    CHECK(provider.stats().cells == 0);
    world.endFrame();

    hbn::asset::RenderAssetRegistry renderAssets;
    const hbn::asset::AssetGuid materialGuid = makeGuid(0xE2);
    const hbn::asset::AssetGuid baseGuid = makeGuid(0xE3);
    hbn::asset::ProceduralMaterialDesc materialDesc;
    materialDesc.name = "vegetation-cell-material";
    REQUIRE_MESSAGE(renderAssets.addProceduralMaterial(materialGuid, materialDesc, &error), error);
    const VegetationPrototype triangle = makeTrianglePrototype();
    hbn::asset::ProceduralMeshDesc meshDesc;
    meshDesc.name = "vegetation-cell-species";
    meshDesc.vertices = triangle.vertices;
    meshDesc.indices = triangle.indices;
    meshDesc.material = materialGuid;
    REQUIRE_MESSAGE(renderAssets.addProceduralMesh(meshGuid, meshDesc, &error), error);

    VegetationRenderConfig renderConfig;
    renderConfig.lodDistances = {64.0f};
    renderConfig.drawDistance = 128.0f;
    VegetationChunkRenderSystem renderSystem;
    REQUIRE_MESSAGE(
        renderSystem.initialize(renderAssets, baseGuid, materialGuid, renderConfig, &error), error);

    hbn::streaming::WorldPartitionConfig partitionConfig;
    partitionConfig.cellSize = 64.0f;
    partitionConfig.cellCountX = 2;
    partitionConfig.cellCountZ = 2;
    hbn::streaming::WorldPartition partition;
    REQUIRE_MESSAGE(partition.configure(partitionConfig, &error), error);
    hbn::streaming::CellDesc partitionCell;
    partitionCell.coord = hbn::streaming::CellCoord{0, 0};
    partitionCell.slot = 1;
    partitionCell.id = "cell_0_0";
    partitionCell.vegetation = {descriptorAddress};
    REQUIRE_MESSAGE(partition.addCell(partitionCell, &error), error);

    VegetationCellRenderer renderer(provider, renderSystem, renderAssets, partition,
                                    [](float, float) { return 0.0f; });
    REQUIRE_MESSAGE(renderer.connect(&error), error);
    provider.onCellActivating(world, partitionCell, world.commands());
    for (int attempt = 0;
         attempt < 2000 && renderer.stats().chunks == 0 && renderer.stats().failures == 0;
         ++attempt) {
        service.update(1.0);
        provider.update(world, &error);
        if (renderer.stats().chunks == 0 && renderer.stats().failures == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    REQUIRE_MESSAGE(renderer.stats().chunks > 0, renderer.lastError());
    CHECK(renderer.stats().assets == 1);
    REQUIRE_MESSAGE(renderSystem.update(world, Vec3{32.0f, 0.0f, 32.0f}, &error), error);
    world.endFrame();
    CHECK(renderer.stats().chunks == 4);
    CHECK(renderSystem.chunkCount() == 4);
    CHECK(renderSystem.stats().entities > 0);
    CHECK(renderer.stats().gameplayEntities > 0);
    CHECK(world.registry().view<hbn::vegetation::VegetationGameplayTag>().size() > 0);

    provider.onCellDeactivating(world, partitionCell, world.commands());
    world.endFrame();
    CHECK(renderer.stats().chunks == 0);
    CHECK(renderSystem.chunkCount() == 0);
    CHECK(world.registry().view<hbn::vegetation::VegetationGameplayTag>().empty());

    provider.onCellActivating(world, partitionCell, world.commands());
    for (int attempt = 0;
         attempt < 2000 && renderer.stats().chunks == 0 && renderer.stats().failures == 0;
         ++attempt) {
        service.update(1.0);
        provider.update(world, &error);
        if (renderer.stats().chunks == 0 && renderer.stats().failures == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    CHECK(renderer.stats().chunks == 4);
    REQUIRE_MESSAGE(renderSystem.update(world, Vec3{32.0f, 0.0f, 32.0f}, &error), error);
    world.endFrame();
    CHECK(renderSystem.chunkCount() == 4);
    CHECK(renderer.stats().gameplayEntities > 0);
    provider.onCellDeactivating(world, partitionCell, world.commands());
    world.endFrame();
    renderer.shutdown(world);
    provider.shutdown();
#endif

    loader.shutdown();
    service.shutdown();
    std::filesystem::remove_all(root, fsError);
}
#endif
