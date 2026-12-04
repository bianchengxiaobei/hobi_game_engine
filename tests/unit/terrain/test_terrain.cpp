#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include <hbn/asset/asset.hpp>
#include <hbn/asset/render_assets.hpp>
#include <hbn/core/jobs.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/terrain/terrain_asset.hpp>
#include <hbn/terrain/terrain_atlas.hpp>
#include <hbn/terrain/terrain_chunk.hpp>
#include <hbn/terrain/terrain_height_sampler.hpp>
#include <hbn/terrain/terrain_loader.hpp>
#include <hbn/terrain/terrain_render.hpp>
#include <hbn/terrain/terrain_render_system.hpp>
#include <hbn/terrain/terrain_service.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_TERRAIN_TEST_HAS_PARCEL_PACK)
#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/raw_file_asset.hpp>
#include <parcel/assets/serializers.hpp>
#include <parcel/core/hash.hpp>
#include <parcel/pack/pack.hpp>
#endif

namespace {

constexpr std::string_view kTerrainJson = R"json({
  "schema": 1,
  "name": "open-chunk",
  "chunkSize": 64.0,
  "resolution": 3,
  "heightScale": 300.0,
  "heightmap": { "address": "world/open/terrain_0_0_height", "format": "r16" },
  "splat": { "address": "world/open/terrain_0_0_splat", "format": "rgba8" },
  "layers": [
    { "material": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "tiling": 8.0 },
    { "material": "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", "tiling": 16.0 }
  ],
  "lodLevels": 4,
  "collision": { "layer": 1, "mask": 4294967295 }
})json";

void appendU16(std::vector<std::byte>& bytes, const std::uint16_t value) {
    bytes.push_back(static_cast<std::byte>(value & 0xffU));
    bytes.push_back(static_cast<std::byte>((value >> 8U) & 0xffU));
}

void appendF32(std::vector<std::byte>& bytes, const float value) {
    const std::uint32_t bits = std::bit_cast<std::uint32_t>(value);
    bytes.push_back(static_cast<std::byte>(bits & 0xffU));
    bytes.push_back(static_cast<std::byte>((bits >> 8U) & 0xffU));
    bytes.push_back(static_cast<std::byte>((bits >> 16U) & 0xffU));
    bytes.push_back(static_cast<std::byte>((bits >> 24U) & 0xffU));
}

std::vector<std::byte> makeHeightfieldR16(std::initializer_list<std::uint16_t> values) {
    std::vector<std::byte> bytes;
    for (const std::uint16_t value : values) {
        appendU16(bytes, value);
    }
    return bytes;
}

} // namespace

#if defined(HBN_TERRAIN_TEST_HAS_PARCEL)
TEST_CASE("terrain asset parses and round trips") {
    hbn::terrain::TerrainAsset asset;
    std::string error;
    REQUIRE_MESSAGE(hbn::terrain::parseTerrainAsset(kTerrainJson, asset, &error), error);
    CHECK(asset.schema == hbn::terrain::kTerrainSchema);
    CHECK(asset.name == "open-chunk");
    CHECK(asset.chunkSize == doctest::Approx(64.0f));
    CHECK(asset.resolution == 3);
    CHECK(asset.heightScale == doctest::Approx(300.0f));
    CHECK(asset.heightmapAddress == "world/open/terrain_0_0_height");
    CHECK(asset.heightmapFormat == hbn::terrain::TerrainHeightFormat::R16);
    CHECK(asset.splatAddress == "world/open/terrain_0_0_splat");
    REQUIRE(asset.layers.size() == 2);
    CHECK(asset.layers[1].material == "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
    CHECK(asset.layers[1].tiling == doctest::Approx(16.0f));
    CHECK(asset.lodLevels == 4);
    CHECK(asset.collisionLayer == 1);
    CHECK(asset.collisionMask == 0xffffffffU);

    const std::string serialized = hbn::terrain::serializeTerrainAsset(asset);
    hbn::terrain::TerrainAsset roundTrip;
    REQUIRE_MESSAGE(hbn::terrain::parseTerrainAsset(serialized, roundTrip, &error), error);
    CHECK(roundTrip.name == asset.name);
    CHECK(roundTrip.resolution == asset.resolution);
    CHECK(roundTrip.heightmapFormat == asset.heightmapFormat);
    REQUIRE(roundTrip.layers.size() == asset.layers.size());
    CHECK(roundTrip.layers[0].material == asset.layers[0].material);
    CHECK(roundTrip.collisionMask == asset.collisionMask);

    const std::span<const std::byte> bytes(reinterpret_cast<const std::byte*>(kTerrainJson.data()),
                                           kTerrainJson.size());
    hbn::terrain::TerrainAsset fromBytes;
    REQUIRE_MESSAGE(hbn::terrain::parseTerrainAsset(bytes, fromBytes, &error), error);
    CHECK(fromBytes.resolution == 3);
}

TEST_CASE("terrain asset rejects malformed input") {
    hbn::terrain::TerrainAsset asset;
    std::string error;

    const std::string unsupported =
        R"json({"schema":2,"chunkSize":64,"resolution":3,"heightScale":1,"heightmap":{"address":"h","format":"r16"},"splat":{"address":"s","format":"rgba8"},"layers":[]})json";
    CHECK_FALSE(hbn::terrain::parseTerrainAsset(unsupported, asset, &error));
    CHECK_FALSE(error.empty());

    const std::string small =
        R"json({"schema":1,"chunkSize":64,"resolution":1,"heightScale":1,"heightmap":{"address":"h","format":"r16"},"splat":{"address":"s","format":"rgba8"},"layers":[]})json";
    CHECK_FALSE(hbn::terrain::parseTerrainAsset(small, asset, &error));

    const std::string tooManyLayers =
        R"json({"schema":1,"chunkSize":64,"resolution":3,"heightScale":1,"heightmap":{"address":"h","format":"r16"},"splat":{"address":"s","format":"rgba8"},"layers":[{"material":"a"},{"material":"b"},{"material":"c"},{"material":"d"},{"material":"e"}]})json";
    CHECK_FALSE(hbn::terrain::parseTerrainAsset(tooManyLayers, asset, &error));

    const std::string badHeightFormat =
        R"json({"schema":1,"chunkSize":64,"resolution":3,"heightScale":1,"heightmap":{"address":"h","format":"r8"},"splat":{"address":"s","format":"rgba8"},"layers":[]})json";
    CHECK_FALSE(hbn::terrain::parseTerrainAsset(badHeightFormat, asset, &error));

    const std::string badTiling =
        R"json({"schema":1,"chunkSize":64,"resolution":3,"heightScale":1,"heightmap":{"address":"h","format":"r16"},"splat":{"address":"s","format":"rgba8"},"layers":[{"material":"a","tiling":0}]})json";
    CHECK_FALSE(hbn::terrain::parseTerrainAsset(badTiling, asset, &error));

    const std::string badMask =
        R"json({"schema":1,"chunkSize":64,"resolution":3,"heightScale":1,"heightmap":{"address":"h","format":"r16"},"splat":{"address":"s","format":"rgba8"},"layers":[],"collision":{"mask":-1}})json";
    CHECK_FALSE(hbn::terrain::parseTerrainAsset(badMask, asset, &error));
}
#endif

TEST_CASE("terrain heightfield decodes and samples") {
    const std::vector<std::byte> bytes = makeHeightfieldR16({0, 65535, 65535, 0});
    hbn::terrain::TerrainHeightfield field;
    std::string error;
    REQUIRE_MESSAGE(hbn::terrain::decodeTerrainHeightfield(
                        bytes, hbn::terrain::TerrainHeightFormat::R16, 2, field, &error),
                    error);
    REQUIRE(field.resolution == 2);
    REQUIRE(field.heights.size() == 4);
    CHECK(field.heights[0] == doctest::Approx(0.0f));
    CHECK(field.heights[1] == doctest::Approx(1.0f));
    CHECK(field.sample(0.0f, 0.0f) == doctest::Approx(0.0f));
    CHECK(field.sample(1.0f, 0.0f) == doctest::Approx(1.0f));
    CHECK(field.sample(0.5f, 0.5f) == doctest::Approx(0.5f));
    CHECK(field.sample(0.25f, 0.5f) == doctest::Approx(0.5f));

    std::vector<std::byte> r32;
    appendF32(r32, -2.0f);
    appendF32(r32, 4.0f);
    appendF32(r32, 8.0f);
    appendF32(r32, 16.0f);
    REQUIRE_MESSAGE(hbn::terrain::decodeTerrainHeightfield(
                        r32, hbn::terrain::TerrainHeightFormat::R32, 2, field, &error),
                    error);
    CHECK(field.heights[0] == doctest::Approx(-2.0f));
    CHECK(field.sample(0.5f, 0.5f) == doctest::Approx(6.5f));

    std::vector<std::byte> truncated = bytes;
    truncated.pop_back();
    CHECK_FALSE(hbn::terrain::decodeTerrainHeightfield(
        truncated, hbn::terrain::TerrainHeightFormat::R16, 2, field, &error));
    CHECK_FALSE(hbn::terrain::decodeTerrainHeightfield(
        bytes, hbn::terrain::TerrainHeightFormat::R16, 3, field, &error));

    std::vector<std::byte> nonFinite;
    appendF32(nonFinite, std::numeric_limits<float>::quiet_NaN());
    appendF32(nonFinite, 0.0f);
    appendF32(nonFinite, 0.0f);
    appendF32(nonFinite, 0.0f);
    CHECK_FALSE(hbn::terrain::decodeTerrainHeightfield(
        nonFinite, hbn::terrain::TerrainHeightFormat::R32, 2, field, &error));
}

TEST_CASE("terrain chunk builds LOD meshes and skirts") {
    hbn::terrain::TerrainHeightfield flat;
    flat.resolution = 3;
    flat.heights.assign(9, 0.5f);

    hbn::terrain::TerrainChunkMesh mesh;
    std::string error;
    hbn::terrain::TerrainChunkBuildDesc desc;
    desc.chunkSize = 100.0f;
    desc.heightScale = 10.0f;
    desc.skirtDepth = 0.0f;
    desc.origin = hbn::Vec3{10.0f, 20.0f, 30.0f};
    REQUIRE_MESSAGE(hbn::terrain::buildTerrainChunkMesh(flat, desc, mesh, &error), error);
    CHECK(mesh.lod == 0);
    CHECK(mesh.gridResolution == 3);
    CHECK(mesh.vertices.size() == 9);
    CHECK(mesh.indices.size() == 24);
    CHECK(mesh.vertices.front().position.x == doctest::Approx(10.0f));
    CHECK(mesh.vertices.front().position.y == doctest::Approx(25.0f));
    CHECK(mesh.vertices.front().position.z == doctest::Approx(30.0f));
    CHECK(mesh.vertices.front().normal.y == doctest::Approx(1.0f));

    desc.lod = 1;
    REQUIRE_MESSAGE(hbn::terrain::buildTerrainChunkMesh(flat, desc, mesh, &error), error);
    CHECK(mesh.gridResolution == 2);
    CHECK(mesh.vertices.size() == 4);
    CHECK(mesh.indices.size() == 6);
    CHECK(mesh.vertices.back().position.x == doctest::Approx(110.0f));
    CHECK(mesh.vertices.back().position.z == doctest::Approx(130.0f));

    desc.lod = 0;
    desc.skirtDepth = 2.0f;
    REQUIRE_MESSAGE(hbn::terrain::buildTerrainChunkMesh(flat, desc, mesh, &error), error);
    CHECK(mesh.vertices.size() == 25);
    CHECK(mesh.indices.size() == 72);
    float lowest = mesh.vertices.front().position.y;
    for (const hbn::terrain::TerrainVertex& vertex : mesh.vertices) {
        lowest = std::min(lowest, vertex.position.y);
    }
    CHECK(lowest == doctest::Approx(23.0f));

    hbn::terrain::TerrainHeightfield coarse;
    coarse.resolution = 129;
    coarse.heights.assign(129 * 129, 0.0f);
    const std::array<std::uint32_t, 4> expectedGrid{129, 65, 33, 17};
    for (std::uint32_t lod = 0; lod < 4; ++lod) {
        desc.lod = lod;
        desc.skirtDepth = 0.0f;
        REQUIRE_MESSAGE(hbn::terrain::buildTerrainChunkMesh(coarse, desc, mesh, &error), error);
        CHECK(mesh.gridResolution == expectedGrid[lod]);
        CHECK(mesh.vertices.size() ==
              static_cast<std::size_t>(expectedGrid[lod]) * expectedGrid[lod]);
    }

    hbn::terrain::TerrainHeightfield indivisible;
    indivisible.resolution = 4;
    indivisible.heights.assign(16, 0.0f);
    desc.lod = 1;
    CHECK_FALSE(hbn::terrain::buildTerrainChunkMesh(indivisible, desc, mesh, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("terrain seam skirt depth covers lod deviation") {
    hbn::terrain::TerrainHeightfield field;
    field.resolution = 5;
    field.heights.assign(25, 0.0f);
    field.heights[1] = 1.0f;

    CHECK(hbn::terrain::terrainSeamSkirtDepth(field, 10.0f, 0) == doctest::Approx(10.0f));
    CHECK(hbn::terrain::terrainSeamSkirtDepth(field, 10.0f, 1) == doctest::Approx(10.0f));
    CHECK(hbn::terrain::terrainSeamSkirtDepth(field, 10.0f, 2) == doctest::Approx(10.0f));

    hbn::terrain::TerrainHeightfield slope;
    slope.resolution = 5;
    slope.heights.resize(25);
    for (std::uint32_t z = 0; z < 5; ++z) {
        for (std::uint32_t x = 0; x < 5; ++x) {
            slope.heights[z * 5 + x] = static_cast<float>(x) * 0.25f;
        }
    }
    CHECK(hbn::terrain::terrainSeamSkirtDepth(slope, 10.0f, 2) == doctest::Approx(0.0f));

    hbn::terrain::TerrainChunkBuildDesc desc;
    desc.chunkSize = 100.0f;
    desc.heightScale = 10.0f;
    desc.lod = 2;
    desc.skirtDepth = hbn::terrain::terrainSeamSkirtDepth(field, desc.heightScale, desc.lod);
    hbn::terrain::TerrainChunkMesh coarse;
    std::string error;
    REQUIRE_MESSAGE(hbn::terrain::buildTerrainChunkMesh(field, desc, coarse, &error), error);
    float lowest = coarse.vertices.front().position.y;
    for (const hbn::terrain::TerrainVertex& vertex : coarse.vertices) {
        lowest = std::min(lowest, vertex.position.y);
    }
    CHECK(coarse.skirtDepth == doctest::Approx(10.0f));
    CHECK(lowest == doctest::Approx(-10.0f));

    desc.lod = 0;
    desc.skirtDepth = hbn::terrain::terrainSeamSkirtDepth(field, desc.heightScale, desc.lod);
    hbn::terrain::TerrainChunkMesh fine;
    REQUIRE_MESSAGE(hbn::terrain::buildTerrainChunkMesh(field, desc, fine, &error), error);
    lowest = fine.vertices.front().position.y;
    for (const hbn::terrain::TerrainVertex& vertex : fine.vertices) {
        lowest = std::min(lowest, vertex.position.y);
    }
    CHECK(fine.skirtDepth == doctest::Approx(10.0f));
    CHECK(lowest == doctest::Approx(-10.0f));
}

TEST_CASE("terrain chunk mesh is identical with parallel jobs") {
    struct JobsGuard {
        ~JobsGuard() { hbn::jobs::shutdown(); }
    };

    hbn::terrain::TerrainHeightfield field;
    field.resolution = 129;
    field.heights.resize(129 * 129);
    for (std::size_t index = 0; index < field.heights.size(); ++index) {
        field.heights[index] = static_cast<float>((index * 37) % 97) * 0.01f - 0.5f;
    }

    hbn::terrain::TerrainChunkBuildDesc desc;
    desc.chunkSize = 512.0f;
    desc.heightScale = 8.0f;
    desc.skirtDepth = 1.5f;
    desc.origin = hbn::Vec3{-16.0f, 3.0f, 9.0f};

    std::string error;
    hbn::terrain::TerrainChunkMesh serialMesh;
    {
        JobsGuard guard;
        REQUIRE_MESSAGE(hbn::jobs::initialize(hbn::jobs::Config{1}, &error), error);
        REQUIRE_MESSAGE(hbn::terrain::buildTerrainChunkMesh(field, desc, serialMesh, &error),
                        error);
    }

    hbn::terrain::TerrainChunkMesh parallelMesh;
    {
        JobsGuard guard;
        REQUIRE_MESSAGE(hbn::jobs::initialize(hbn::jobs::Config{4}, &error), error);
        hbn::jobs::resetStats();
        REQUIRE_MESSAGE(hbn::terrain::buildTerrainChunkMesh(field, desc, parallelMesh, &error),
                        error);
        if (hbn::jobs::compiledIn()) {
            CHECK(hbn::jobs::stats().parallelCalls == 2);
        }
    }

    REQUIRE(parallelMesh.vertices.size() == serialMesh.vertices.size());
    REQUIRE(parallelMesh.indices.size() == serialMesh.indices.size());
    bool verticesMatch = true;
    for (std::size_t index = 0; index < serialMesh.vertices.size(); ++index) {
        const hbn::terrain::TerrainVertex& expected = serialMesh.vertices[index];
        const hbn::terrain::TerrainVertex& actual = parallelMesh.vertices[index];
        if (expected.position.x != actual.position.x || expected.position.y != actual.position.y ||
            expected.position.z != actual.position.z || expected.normal.x != actual.normal.x ||
            expected.normal.y != actual.normal.y || expected.normal.z != actual.normal.z ||
            expected.uv.x != actual.uv.x || expected.uv.y != actual.uv.y) {
            verticesMatch = false;
            break;
        }
    }
    CHECK(verticesMatch);
    CHECK(parallelMesh.indices == serialMesh.indices);
    CHECK(parallelMesh.gridResolution == serialMesh.gridResolution);
    CHECK(parallelMesh.stride == serialMesh.stride);
}

TEST_CASE("terrain service samples height and selects lod") {
    hbn::terrain::TerrainHeightfield field;
    field.resolution = 2;
    field.heights = {0.0f, 1.0f, 1.0f, 0.0f};
    hbn::terrain::TerrainAsset asset;
    asset.name = "test";
    asset.chunkSize = 100.0f;
    asset.resolution = 2;
    asset.heightScale = 10.0f;

    hbn::terrain::TerrainService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(asset, field, hbn::Vec3{100.0f, 0.0f, 200.0f}, &error),
                    error);
    CHECK(service.ready());
    CHECK(service.sampleHeight(0.0f, 0.0f) == doctest::Approx(0.0f));
    CHECK(service.sampleHeight(50.0f, 50.0f) == doctest::Approx(5.0f));
    CHECK(service.sampleHeightWorld(hbn::Vec3{150.0f, 0.0f, 250.0f}) == doctest::Approx(5.0f));
    CHECK(service.sampleHeightWorld(hbn::Vec3{250.0f, 0.0f, 350.0f}) == doctest::Approx(0.0f));

    hbn::terrain::TerrainChunkMesh mesh;
    REQUIRE_MESSAGE(service.buildChunkMesh(0, 0.0f, mesh, &error), error);
    CHECK(mesh.vertices.size() == 4);

    hbn::terrain::TerrainAsset mismatch = asset;
    mismatch.resolution = 3;
    hbn::terrain::TerrainService invalid;
    CHECK_FALSE(invalid.configure(mismatch, field, {}, &error));
    CHECK_FALSE(error.empty());

    const std::array<float, 4> distances{10.0f, 20.0f, 40.0f, 80.0f};
    CHECK(hbn::terrain::selectTerrainLod(5.0f, distances, 0) == 0);
    CHECK(hbn::terrain::selectTerrainLod(15.0f, distances, 0) == 1);
    CHECK(hbn::terrain::selectTerrainLod(30.0f, distances, 0) == 2);
    CHECK(hbn::terrain::selectTerrainLod(70.0f, distances, 0) == 3);
    CHECK(hbn::terrain::selectTerrainLod(12.0f, distances, 0, 2.0f) == 0);
    CHECK(hbn::terrain::selectTerrainLod(13.0f, distances, 0, 2.0f) == 1);
    CHECK(hbn::terrain::selectTerrainLod(8.0f, distances, 1, 2.0f) == 0);
    CHECK(hbn::terrain::selectTerrainLod(9.0f, distances, 1, 2.0f) == 1);
    CHECK(hbn::terrain::selectTerrainLod(5.0f, {}, 2) == 0);
}

TEST_CASE("terrain height sampler crosses configured chunk bounds") {
    hbn::terrain::TerrainAsset asset;
    asset.chunkSize = 10.0f;
    asset.resolution = 2;
    asset.heightScale = 2.0f;

    hbn::terrain::TerrainHeightfield field;
    field.resolution = 2;
    field.heights = {1.0f, 1.0f, 1.0f, 1.0f};

    hbn::terrain::TerrainService first;
    std::string error;
    REQUIRE_MESSAGE(first.configure(asset, field, hbn::Vec3{100.0f, 0.0f, 200.0f}, &error), error);
    hbn::terrain::TerrainService second;
    asset.heightScale = 3.0f;
    REQUIRE_MESSAGE(second.configure(asset, field, hbn::Vec3{110.0f, 0.0f, 200.0f}, &error), error);

    hbn::terrain::TerrainHeightSampler sampler;
    REQUIRE_MESSAGE(sampler.addChunk(std::move(first), &error), error);
    REQUIRE_MESSAGE(sampler.addChunk(std::move(second), &error), error);
    CHECK(sampler.chunkCount() == 2);
    CHECK(sampler.sampleHeightWorld(hbn::Vec3{105.0f, 40.0f, 205.0f}) == doctest::Approx(2.0f));
    CHECK(sampler.sampleHeightWorld(hbn::Vec3{115.0f, 0.0f, 205.0f}) == doctest::Approx(3.0f));
    CHECK(sampler.sampleHeightWorld(hbn::Vec3{99.0f, 0.0f, 205.0f}) == doctest::Approx(0.0f));
    CHECK(sampler.sampleHeightWorld(hbn::Vec3{121.0f, 0.0f, 205.0f}) == doctest::Approx(0.0f));

    hbn::terrain::TerrainService empty;
    CHECK_FALSE(sampler.addChunk(std::move(empty), &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("terrain loader configures service from descriptor and payloads") {
    hbn::terrain::TerrainAsset asset;
    asset.name = "loaded";
    asset.chunkSize = 30.0f;
    asset.resolution = 3;
    asset.heightScale = 2.0f;
    asset.heightmapAddress = "height.raw";
    asset.heightmapFormat = hbn::terrain::TerrainHeightFormat::R16;
    asset.splatAddress = "splat.raw";
    const std::string descriptor = hbn::terrain::serializeTerrainAsset(asset);

    std::vector<std::byte> heightBytes(9 * 2);
    for (std::size_t index = 0; index < 9; ++index) {
        const std::uint16_t sample = index == 4 ? 0x8000 : 0;
        heightBytes[index * 2] = static_cast<std::byte>(sample & 0xff);
        heightBytes[index * 2 + 1] = static_cast<std::byte>((sample >> 8) & 0xff);
    }
    std::vector<std::byte> splatBytes(9 * 4, std::byte{0xff});
    const hbn::Vec3 origin{100.0f, 0.0f, 200.0f};
    hbn::terrain::TerrainService service;
    std::string error;
    REQUIRE_MESSAGE(hbn::terrain::configureTerrainService(
                        descriptor,
                        std::span<const std::byte>(heightBytes.data(), heightBytes.size()),
                        std::span<const std::byte>(splatBytes.data(), splatBytes.size()), origin,
                        service, &error),
                    error);
    CHECK(service.ready());
    CHECK(service.asset().name == "loaded");
    REQUIRE(service.hasSplatMap());
    CHECK(service.splatMap().resolution == 3);
    REQUIRE(service.splatMap().weights.size() == 36);
    CHECK(service.splatMap().weights[0] == 255);
    CHECK(service.sampleHeight(15.0f, 15.0f) == doctest::Approx(1.0f).epsilon(0.001));
    CHECK(service.sampleHeightWorld({115.0f, 0.0f, 215.0f}) ==
          doctest::Approx(1.0f).epsilon(0.001));

    hbn::terrain::TerrainSplatMap malformedSplat;
    malformedSplat.resolution = 3;
    malformedSplat.weights.resize(4);
    CHECK_FALSE(service.setSplatMap(std::move(malformedSplat), &error));
    CHECK_FALSE(error.empty());
    CHECK(service.splatMap().resolution == 3);

    hbn::terrain::TerrainService invalid;
    CHECK_FALSE(hbn::terrain::configureTerrainService(
        "not json", std::span<const std::byte>(heightBytes.data(), heightBytes.size()), {}, origin,
        invalid, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(hbn::terrain::configureTerrainService(
        descriptor, std::span<const std::byte>(heightBytes.data(), 4),
        std::span<const std::byte>(splatBytes.data(), splatBytes.size()), origin, invalid, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(hbn::terrain::configureTerrainService(
        descriptor, std::span<const std::byte>(heightBytes.data(), heightBytes.size()),
        std::span<const std::byte>(splatBytes.data(), 4), origin, invalid, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("terrain file loader resolves relative payloads") {
    const std::filesystem::path directory =
        std::filesystem::temp_directory_path() / "hbn_terrain_file_loader_test";
    std::error_code fsError;
    std::filesystem::remove_all(directory, fsError);
    REQUIRE(std::filesystem::create_directories(directory, fsError));

    hbn::terrain::TerrainAsset asset;
    asset.name = "file-loaded";
    asset.chunkSize = 30.0f;
    asset.resolution = 3;
    asset.heightScale = 2.0f;
    asset.heightmapAddress = "height.raw";
    asset.heightmapFormat = hbn::terrain::TerrainHeightFormat::R16;
    asset.splatAddress = "splat.raw";

    std::vector<std::byte> heightBytes(9 * 2);
    for (std::size_t index = 0; index < 9; ++index) {
        const std::uint16_t sample = index == 4 ? 0x8000 : 0;
        heightBytes[index * 2] = static_cast<std::byte>(sample & 0xff);
        heightBytes[index * 2 + 1] = static_cast<std::byte>((sample >> 8) & 0xff);
    }
    const std::vector<std::byte> splatBytes(9 * 4, std::byte{0xff});
    const auto writeFile = [](const std::filesystem::path& path, std::span<const std::byte> bytes) {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file.write(reinterpret_cast<const char*>(bytes.data()),
                   static_cast<std::streamsize>(bytes.size()));
        return static_cast<bool>(file);
    };
    REQUIRE(writeFile(directory / "height.raw",
                      std::span<const std::byte>(heightBytes.data(), heightBytes.size())));
    REQUIRE(writeFile(directory / "splat.raw",
                      std::span<const std::byte>(splatBytes.data(), splatBytes.size())));
    const std::string descriptor = hbn::terrain::serializeTerrainAsset(asset);
    REQUIRE(
        writeFile(directory / "terrain.hbnterrain",
                  std::span<const std::byte>(reinterpret_cast<const std::byte*>(descriptor.data()),
                                             descriptor.size())));

    hbn::terrain::TerrainService service;
    std::string error;
    REQUIRE_MESSAGE(hbn::terrain::loadTerrainService(directory / "terrain.hbnterrain",
                                                     {10.0f, 0.0f, 20.0f}, service, &error),
                    error);
    CHECK(service.ready());
    CHECK(service.asset().name == "file-loaded");
    REQUIRE(service.hasSplatMap());
    CHECK(service.splatMap().resolution == 3);
    CHECK(service.sampleHeight(15.0f, 15.0f) == doctest::Approx(1.0f).epsilon(0.001));

    hbn::terrain::TerrainAsset missing = asset;
    missing.heightmapAddress = "missing.raw";
    const std::string missingDescriptor = hbn::terrain::serializeTerrainAsset(missing);
    REQUIRE(writeFile(
        directory / "missing.hbnterrain",
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(missingDescriptor.data()),
                                   missingDescriptor.size())));
    hbn::terrain::TerrainService invalid;
    CHECK_FALSE(
        hbn::terrain::loadTerrainService(directory / "missing.hbnterrain", {}, invalid, &error));
    CHECK_FALSE(error.empty());

    std::filesystem::remove_all(directory, fsError);
}

TEST_CASE("terrain package loader reads raw assets relative to descriptor") {
#if !defined(HBN_TERRAIN_TEST_HAS_PARCEL_PACK)
    MESSAGE("Parcel pack runtime is unavailable");
#else
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_terrain_package_loader_test";
    std::filesystem::remove_all(root, fsError);
    const std::filesystem::path project = root / "project";
    const std::filesystem::path cooked = project / "cooked";
    const std::filesystem::path output = root / "build";
    std::filesystem::create_directories(cooked);

    const auto guidFrom = [](const std::string_view name) {
        const parcel::core::Hash256 hash =
            parcel::core::Sha256("hbn.terrain.test:" + std::string(name));
        std::array<std::byte, 16> bytes{};
        for (std::size_t index = 0; index < bytes.size(); ++index) {
            bytes[index] = static_cast<std::byte>(hash.bytes[index]);
        }
        return parcel::core::Guid128::FromBytes(std::span<const std::byte, 16>(bytes));
    };
    parcel::assets::TypeRegistry registry;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(registry));
    const auto addRaw = [&](const std::string_view directoryName, const std::string_view name,
                            const std::span<const std::byte> bytes) {
        parcel::assets::RawFileAsset raw;
        raw.name = std::string(name);
        raw.data.assign(bytes.begin(), bytes.end());
        const parcel::core::AssetGuid guid = guidFrom(name);
        const auto encoded = parcel::assets::EncodeAssetBytes(raw, registry);
        if (!encoded) {
            return std::string{};
        }
        const std::string file = guid.ToHex() + ".prca";
        const std::filesystem::path path = cooked / std::string(directoryName) / file;
        std::filesystem::create_directories(path.parent_path());
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        if (!stream) {
            return std::string{};
        }
        const auto& encodedBytes = encoded.Value();
        stream.write(reinterpret_cast<const char*>(encodedBytes.data()),
                     static_cast<std::streamsize>(encodedBytes.size()));
        if (!stream) {
            return std::string{};
        }
        return std::string(directoryName) + "/" + file;
    };

    std::vector<std::byte> heightBytes(9 * 2);
    for (std::size_t index = 0; index < 9; ++index) {
        const std::uint16_t sample = index == 4 ? 0x8000 : 0;
        heightBytes[index * 2] = static_cast<std::byte>(sample & 0xff);
        heightBytes[index * 2 + 1] = static_cast<std::byte>((sample >> 8) & 0xff);
    }
    const std::vector<std::byte> splatBytes(9 * 4, std::byte{0xff});
    const auto heightGuid = guidFrom("height");
    const auto splatGuid = guidFrom("splat");
    hbn::terrain::TerrainAsset asset;
    asset.name = "package-loaded";
    asset.chunkSize = 30.0f;
    asset.resolution = 3;
    asset.heightScale = 2.0f;
    asset.heightmapFormat = hbn::terrain::TerrainHeightFormat::R16;
    asset.heightmapAddress = "height/" + heightGuid.ToHex() + ".prca";
    asset.splatAddress = "splat/" + splatGuid.ToHex() + ".prca";
    const std::string descriptor = hbn::terrain::serializeTerrainAsset(asset);
    REQUIRE_FALSE(addRaw("height", "height",
                         std::span<const std::byte>(heightBytes.data(), heightBytes.size()))
                      .empty());
    REQUIRE_FALSE(
        addRaw("splat", "splat", std::span<const std::byte>(splatBytes.data(), splatBytes.size()))
            .empty());
    const std::string descriptorAddress =
        addRaw("terrain", "terrain",
               std::span<const std::byte>(reinterpret_cast<const std::byte*>(descriptor.data()),
                                          descriptor.size()));
    REQUIRE_FALSE(descriptorAddress.empty());

    parcel::pack::PackConfig packConfig;
    packConfig.project_root = project.string();
    packConfig.cooked_root = cooked.string();
    packConfig.output_root = output.string();
    packConfig.package_name = "hbn_terrain_pack";
    packConfig.package_version = "1.0.0";
    packConfig.target = "windows";
    packConfig.jobs = 1;
    for (const char* directoryName : {"height", "splat", "terrain"}) {
        parcel::pack::CollectorConfig collector;
        collector.name = directoryName;
        collector.type = parcel::pack::CollectorType::Main;
        collector.path = directoryName;
        collector.address_rule = parcel::pack::AddressRule::AssetPath;
        collector.bundle = directoryName;
        packConfig.collectors.push_back(collector);
    }
    const auto packResult = parcel::pack::RunPack(packConfig);
    std::string packError;
    if (!packResult) {
        packError = packResult.GetError().ToString();
    }
    REQUIRE_MESSAGE(packResult, packError);

    hbn::asset::AssetConfig config;
    config.packageName = packConfig.package_name;
    config.root = packResult.Value().output_directory;
    config.workerThreads = 1;
    hbn::asset::AssetService assets;
    std::string error;
    REQUIRE_MESSAGE(assets.initialize(config, &error), error);

    hbn::terrain::TerrainService service;
    REQUIRE_MESSAGE(hbn::terrain::loadTerrainService(assets, descriptorAddress,
                                                     {100.0f, 0.0f, 200.0f}, service, &error),
                    error);
    CHECK(service.ready());
    CHECK(service.asset().name == "package-loaded");
    REQUIRE(service.hasSplatMap());
    CHECK(service.splatMap().resolution == 3);
    CHECK(service.sampleHeightWorld({115.0f, 0.0f, 215.0f}) ==
          doctest::Approx(1.0f).epsilon(0.001));

    assets.shutdown();
    std::filesystem::remove_all(root, fsError);
#endif
}

TEST_CASE("terrain chunk meshes register for rendering") {
    hbn::terrain::TerrainHeightfield field;
    field.resolution = 3;
    field.heights.assign(9, 0.5f);
    hbn::terrain::TerrainAsset asset;
    asset.chunkSize = 100.0f;
    asset.resolution = 3;
    asset.heightScale = 10.0f;
    hbn::terrain::TerrainService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(asset, field, {}, &error), error);

    hbn::asset::RenderAssetRegistry renderAssets;
    hbn::asset::AssetGuid materialGuid{};
    materialGuid.bytes[0] = 0x61;
    hbn::asset::ProceduralMaterialDesc material;
    material.name = "terrain-material";
    REQUIRE_MESSAGE(renderAssets.addProceduralMaterial(materialGuid, material, &error), error);

    std::array<hbn::asset::AssetGuid, 2> meshGuids{};
    meshGuids[0].bytes[0] = 0x71;
    meshGuids[1].bytes[0] = 0x72;
    REQUIRE_MESSAGE(hbn::terrain::registerTerrainChunkLods(renderAssets, service, meshGuids,
                                                           materialGuid, 0.5f, &error),
                    error);
    CHECK(renderAssets.meshCount() == 2);
    CHECK(renderAssets.meshIndex(meshGuids[0]).has_value());
    CHECK(renderAssets.meshIndex(meshGuids[1]).has_value());
    CHECK(renderAssets.meshId(meshGuids[0]) != 0);

    CHECK(renderAssets.removeProceduralMesh(meshGuids[0], &error));
    CHECK(renderAssets.meshCount() == 1);
    CHECK_FALSE(renderAssets.meshIndex(meshGuids[0]).has_value());
    CHECK(renderAssets.meshIndex(meshGuids[1]) == 0);
    CHECK(renderAssets.removeProceduralMesh(meshGuids[0], &error));

    std::array<hbn::asset::AssetGuid, 2> duplicate = meshGuids;
    duplicate[1] = duplicate[0];
    CHECK_FALSE(hbn::terrain::registerTerrainChunkLods(renderAssets, service, duplicate,
                                                       materialGuid, 0.0f, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("terrain chunk render cache budgets lod builds") {
    hbn::terrain::TerrainHeightfield field;
    field.resolution = 9;
    field.heights.assign(81, 0.5f);
    hbn::terrain::TerrainAsset asset;
    asset.chunkSize = 100.0f;
    asset.resolution = 9;
    asset.heightScale = 10.0f;
    hbn::terrain::TerrainService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(asset, field, {}, &error), error);

    hbn::asset::RenderAssetRegistry renderAssets;
    hbn::asset::AssetGuid materialGuid{};
    materialGuid.bytes[0] = 0x61;
    hbn::asset::ProceduralMaterialDesc material;
    material.name = "terrain-material";
    REQUIRE_MESSAGE(renderAssets.addProceduralMaterial(materialGuid, material, &error), error);

    hbn::terrain::TerrainChunkRenderConfig config;
    config.lodDistances = {10.0f, 20.0f, 30.0f, 40.0f};
    config.hysteresis = 0.0f;
    config.maxActiveChunks = 1;
    config.maxMeshBuildsPerUpdate = 1;
    hbn::terrain::TerrainChunkRenderCache cache;
    REQUIRE_MESSAGE(cache.initialize(renderAssets, materialGuid, config, &error), error);

    hbn::asset::AssetGuid baseGuid{};
    baseGuid.bytes[0] = 0x71;
    const hbn::terrain::TerrainChunkKey key{0, 0};
    REQUIRE_MESSAGE(cache.addChunk(key, std::move(service), baseGuid, &error), error);
    CHECK(cache.chunkCount() == 1);
    CHECK(cache.stats().chunks == 1);
    CHECK_FALSE(cache.activeMesh(key).has_value());
    CHECK(renderAssets.meshCount() == 0);

    REQUIRE_MESSAGE(cache.update({50.0f, 0.0f, 50.0f}, &error), error);
    CHECK(cache.activeLod(key) == 0);
    CHECK(cache.activeMesh(key) == cache.meshGuid(key, 0));
    CHECK(renderAssets.meshCount() == 1);

    REQUIRE_MESSAGE(cache.update({0.0f, 0.0f, 0.0f}, &error), error);
    CHECK(cache.activeLod(key) == 3);
    CHECK(cache.activeMesh(key) == cache.meshGuid(key, 3));
    CHECK(renderAssets.meshCount() == 2);

    REQUIRE_MESSAGE(cache.update({50.0f, 0.0f, 50.0f}, &error), error);
    CHECK(cache.activeLod(key) == 0);
    CHECK(renderAssets.meshCount() == 2);
    CHECK(cache.stats().builtMeshes == 2);
    CHECK(cache.stats().lodSwitches == 3);

    hbn::terrain::TerrainService secondService;
    REQUIRE_MESSAGE(secondService.configure(asset, field, {100.0f, 0.0f, 0.0f}, &error), error);
    hbn::asset::AssetGuid secondBase{};
    secondBase.bytes[0] = 0x72;
    CHECK_FALSE(cache.addChunk({1, 0}, std::move(secondService), secondBase, &error));
    CHECK_FALSE(error.empty());

    CHECK(cache.removeChunk(key));
    CHECK(cache.chunkCount() == 0);
    CHECK_FALSE(cache.activeMesh(key).has_value());
    CHECK(cache.stats().deferredReleases == 2);
    REQUIRE_MESSAGE(renderAssets.update(&error), error);
    CHECK(renderAssets.meshCount() == 0);
}

TEST_CASE("terrain chunk cache builds and reuses atlas material") {
    hbn::terrain::TerrainHeightfield field;
    field.resolution = 3;
    field.heights.assign(9, 0.5f);
    hbn::terrain::TerrainAsset asset;
    asset.chunkSize = 100.0f;
    asset.resolution = 3;
    asset.heightScale = 10.0f;

    hbn::terrain::TerrainSplatMap splat;
    splat.resolution = 3;
    splat.weights.assign(36, 0);
    for (std::size_t index = 0; index < 9; ++index) {
        splat.weights[index * 4] = 255;
    }
    const auto makeService = [&](const hbn::Vec3 origin) {
        hbn::terrain::TerrainService service;
        std::string localError;
        REQUIRE_MESSAGE(service.configure(asset, field, origin, &localError), localError);
        REQUIRE_MESSAGE(service.setSplatMap(splat, &localError), localError);
        return service;
    };

    hbn::terrain::TerrainChunkAtlasConfig atlas;
    atlas.baseGuid.bytes[0] = 0x81;
    atlas.resolution = 2;
    hbn::terrain::TerrainAtlasLayerSource layer;
    layer.width = 1;
    layer.height = 1;
    layer.albedo = {40, 50, 60, 255};
    layer.normal = {128, 128, 255, 255};
    atlas.layers.push_back(std::move(layer));

    hbn::asset::RenderAssetRegistry renderAssets;
    hbn::terrain::TerrainChunkRenderConfig config;
    config.lodDistances = {10.0f, 20.0f, 30.0f, 40.0f};
    config.hysteresis = 0.0f;
    config.maxActiveChunks = 1;
    config.maxMeshBuildsPerUpdate = 1;
    hbn::terrain::TerrainChunkRenderCache cache;
    std::string error;
    REQUIRE_MESSAGE(cache.initializeAtlas(renderAssets, atlas, config, &error), error);
    CHECK(renderAssets.imageCount() == 0);
    CHECK(renderAssets.materialCount() == 0);

    hbn::asset::AssetGuid baseGuid;
    baseGuid.bytes[0] = 0x82;
    const hbn::terrain::TerrainChunkKey key{0, 0};
    REQUIRE_MESSAGE(cache.addChunk(key, makeService({}), baseGuid, &error), error);
    const std::optional<hbn::asset::AssetGuid> atlasMaterial = cache.material(key);
    REQUIRE(atlasMaterial.has_value());
    CHECK(renderAssets.imageCount() == 2);
    CHECK(renderAssets.materialCount() == 1);
    CHECK(renderAssets.materialIndex(*atlasMaterial).has_value());
    CHECK(cache.stats().atlasUpdates == 1);

    REQUIRE_MESSAGE(cache.update({50.0f, 0.0f, 50.0f}, &error), error);
    CHECK(renderAssets.meshCount() == 1);
    CHECK(cache.removeChunk(key));
    REQUIRE_MESSAGE(renderAssets.update(&error), error);

    hbn::asset::AssetGuid secondBase;
    secondBase.bytes[0] = 0x83;
    const hbn::terrain::TerrainChunkKey secondKey{1, 0};
    REQUIRE_MESSAGE(
        cache.addChunk(secondKey, makeService({100.0f, 0.0f, 0.0f}), secondBase, &error), error);
    CHECK(cache.material(secondKey) == atlasMaterial);
    CHECK(renderAssets.imageCount() == 2);
    CHECK(renderAssets.materialCount() == 1);
    CHECK(cache.stats().atlasUpdates == 2);
    REQUIRE_MESSAGE(cache.update({150.0f, 0.0f, 50.0f}, &error), error);
    CHECK(renderAssets.meshCount() == 1);
    CHECK(cache.removeChunk(secondKey));
}

TEST_CASE("terrain atlas residency drops mips with distance") {
    hbn::terrain::TerrainHeightfield field;
    field.resolution = 9;
    field.heights.assign(81, 0.5f);
    hbn::terrain::TerrainAsset asset;
    asset.chunkSize = 100.0f;
    asset.resolution = 9;
    asset.heightScale = 10.0f;

    hbn::terrain::TerrainSplatMap splat;
    splat.resolution = 9;
    splat.weights.assign(324, 0);
    for (std::size_t index = 0; index < 81; ++index) {
        splat.weights[index * 4] = 255;
    }
    hbn::terrain::TerrainService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(asset, field, {}, &error), error);
    REQUIRE_MESSAGE(service.setSplatMap(splat, &error), error);

    hbn::terrain::TerrainChunkAtlasConfig atlas;
    atlas.baseGuid.bytes[0] = 0x85;
    atlas.resolution = 2;
    hbn::terrain::TerrainAtlasLayerSource layer;
    layer.width = 1;
    layer.height = 1;
    layer.albedo = {60, 50, 40, 255};
    layer.normal = {128, 128, 255, 255};
    atlas.layers.push_back(std::move(layer));

    hbn::asset::RenderAssetRegistry renderAssets;
    hbn::terrain::TerrainChunkRenderConfig config;
    config.lodDistances = {10.0f, 20.0f, 30.0f, 40.0f};
    config.hysteresis = 0.0f;
    config.maxActiveChunks = 1;
    hbn::terrain::TerrainChunkRenderCache cache;
    REQUIRE_MESSAGE(cache.initializeAtlas(renderAssets, atlas, config, &error), error);

    hbn::asset::AssetGuid baseGuid;
    baseGuid.bytes[0] = 0x86;
    const hbn::terrain::TerrainChunkKey key{0, 0};
    REQUIRE_MESSAGE(cache.addChunk(key, std::move(service), baseGuid, &error), error);
    const auto images = cache.atlasImages(key);
    REQUIRE(images.has_value());
    auto albedoInfo = renderAssets.textureResidency().info(images->albedo);
    auto normalInfo = renderAssets.textureResidency().info(images->normal);
    REQUIRE(albedoInfo.has_value());
    REQUIRE(normalInfo.has_value());
    CHECK(albedoInfo->mipCount == 2);
    CHECK(normalInfo->mipCount == 2);
    CHECK(albedoInfo->residentMip == 0);
    CHECK(normalInfo->residentMip == 0);

    REQUIRE_MESSAGE(cache.update({50.0f, 0.0f, 50.0f}, &error), error);
    REQUIRE_MESSAGE(renderAssets.update(&error), error);
    CHECK(renderAssets.textureResidency().info(images->albedo)->residentMip == 0);

    REQUIRE_MESSAGE(cache.update({5000.0f, 0.0f, 5000.0f}, &error), error);
    REQUIRE_MESSAGE(renderAssets.update(&error), error);
    CHECK(renderAssets.textureResidency().info(images->albedo)->residentMip == 1);
    CHECK(renderAssets.textureResidency().info(images->normal)->residentMip == 1);

    REQUIRE_MESSAGE(cache.update({50.0f, 0.0f, 50.0f}, &error), error);
    REQUIRE_MESSAGE(renderAssets.update(&error), error);
    CHECK(renderAssets.textureResidency().info(images->albedo)->residentMip == 0);
    CHECK(renderAssets.textureResidency().info(images->normal)->residentMip == 0);
}

TEST_CASE("terrain render system uses per chunk atlas material") {
    hbn::terrain::TerrainHeightfield field;
    field.resolution = 3;
    field.heights.assign(9, 0.5f);
    hbn::terrain::TerrainAsset asset;
    asset.chunkSize = 100.0f;
    asset.resolution = 3;
    asset.heightScale = 10.0f;
    hbn::terrain::TerrainSplatMap splat;
    splat.resolution = 3;
    splat.weights.assign(36, 0);
    for (std::size_t index = 0; index < 9; ++index) {
        splat.weights[index * 4] = 255;
    }
    hbn::terrain::TerrainService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(asset, field, {}, &error), error);
    REQUIRE_MESSAGE(service.setSplatMap(splat, &error), error);

    hbn::terrain::TerrainChunkAtlasConfig atlas;
    atlas.baseGuid.bytes[0] = 0x84;
    atlas.resolution = 2;
    hbn::terrain::TerrainAtlasLayerSource layer;
    layer.width = 1;
    layer.height = 1;
    layer.albedo = {40, 50, 60, 255};
    atlas.layers.push_back(std::move(layer));

    hbn::asset::RenderAssetRegistry renderAssets;
    hbn::World world;
    hbn::terrain::TerrainChunkRenderConfig config;
    config.lodDistances = {10.0f, 20.0f, 30.0f, 40.0f};
    config.hysteresis = 0.0f;
    config.maxActiveChunks = 1;
    config.maxMeshBuildsPerUpdate = 1;
    hbn::terrain::TerrainChunkRenderSystem system;
    REQUIRE_MESSAGE(system.initializeAtlas(renderAssets, atlas, config, &error), error);
    hbn::asset::AssetGuid baseGuid;
    baseGuid.bytes[0] = 0x85;
    const hbn::terrain::TerrainChunkKey key{0, 0};
    REQUIRE_MESSAGE(system.addChunk(world, key, std::move(service), baseGuid, &error), error);
    REQUIRE_MESSAGE(system.update(world, {50.0f, 0.0f, 50.0f}, &error), error);
    world.endFrame();
    const std::optional<hbn::asset::AssetGuid> material = system.material(key);
    REQUIRE(material.has_value());
    const auto view = world.registry().view<hbn::MeshRenderer>();
    REQUIRE(view.begin() != view.end());
    const auto* renderer = world.registry().try_get<hbn::MeshRenderer>(*view.begin());
    REQUIRE(renderer != nullptr);
    REQUIRE(renderer->materials.size() == 1);
    CHECK(renderer->materials.front() == *material);
    CHECK(renderAssets.materialIndex(*material).has_value());
}

TEST_CASE("terrain render system mirrors lod into mesh renderer") {
    hbn::terrain::TerrainHeightfield field;
    field.resolution = 9;
    field.heights.assign(81, 0.5f);
    hbn::terrain::TerrainAsset asset;
    asset.chunkSize = 100.0f;
    asset.resolution = 9;
    asset.heightScale = 10.0f;
    hbn::terrain::TerrainService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(asset, field, {}, &error), error);

    hbn::asset::RenderAssetRegistry renderAssets;
    hbn::asset::AssetGuid materialGuid{};
    materialGuid.bytes[0] = 0x61;
    hbn::asset::ProceduralMaterialDesc material;
    material.name = "terrain-material";
    REQUIRE_MESSAGE(renderAssets.addProceduralMaterial(materialGuid, material, &error), error);

    hbn::terrain::TerrainChunkRenderConfig config;
    config.lodDistances = {10.0f, 20.0f, 30.0f, 40.0f};
    config.hysteresis = 0.0f;
    config.maxActiveChunks = 1;
    config.maxMeshBuildsPerUpdate = 1;

    hbn::World world;
    hbn::terrain::TerrainChunkRenderSystem system;
    REQUIRE_MESSAGE(system.initialize(renderAssets, materialGuid, config, &error), error);

    hbn::asset::AssetGuid baseGuid{};
    baseGuid.bytes[0] = 0x71;
    const hbn::terrain::TerrainChunkKey key{0, 0};
    REQUIRE_MESSAGE(system.addChunk(world, key, std::move(service), baseGuid, &error), error);

    REQUIRE_MESSAGE(system.update(world, {50.0f, 0.0f, 50.0f}, &error), error);
    world.endFrame();
    auto view = world.registry().view<hbn::MeshRenderer>();
    CHECK(std::distance(view.begin(), view.end()) == 1);
    REQUIRE(view.begin() != view.end());
    const entt::entity entity = *view.begin();
    const auto* renderer = world.registry().try_get<hbn::MeshRenderer>(entity);
    REQUIRE(renderer != nullptr);
    CHECK(renderer->mesh == system.activeMesh(key));
    CHECK(renderer->materials.size() == 1);
    CHECK(renderer->materials[0] == materialGuid);
    CHECK(system.stats().entities == 1);
    const auto* collision = world.registry().try_get<hbn::HeightFieldCollider>(entity);
    REQUIRE(collision != nullptr);
    CHECK(collision->sampleCount == 9);
    CHECK(collision->heights.size() == 81);
    CHECK(collision->scale.x == doctest::Approx(12.5f));
    CHECK(collision->scale.y == doctest::Approx(10.0f));
    CHECK(collision->scale.z == doctest::Approx(12.5f));
    const std::optional<hbn::asset::AssetGuid> firstMesh = system.activeMesh(key);

    REQUIRE_MESSAGE(system.update(world, {0.0f, 0.0f, 0.0f}, &error), error);
    world.endFrame();
    const auto* updated = world.registry().try_get<hbn::MeshRenderer>(entity);
    REQUIRE(updated != nullptr);
    CHECK(updated->mesh == system.activeMesh(key));
    CHECK(system.activeMesh(key) != firstMesh);
    CHECK(system.stats().meshUpdates == 2);

    CHECK(system.removeChunk(world, key));
    world.endFrame();
    const auto emptyView = world.registry().view<hbn::MeshRenderer>();
    CHECK(emptyView.begin() == emptyView.end());
    CHECK(system.chunkCount() == 0);
    CHECK(system.stats().entities == 0);
    REQUIRE_MESSAGE(renderAssets.update(&error), error);
    CHECK(renderAssets.meshCount() == 0);
}

TEST_CASE("terrain splat decodes rgba8 weights") {
    std::vector<std::byte> bytes(2 * 2 * 4);
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        bytes[index] = static_cast<std::byte>(index);
    }
    hbn::terrain::TerrainSplatMap splat;
    std::string error;
    REQUIRE_MESSAGE(hbn::terrain::decodeTerrainSplatMap(bytes, 2, splat, &error), error);
    CHECK(splat.resolution == 2);
    REQUIRE(splat.weights.size() == 16);
    CHECK(splat.weights[0] == 0);
    CHECK(splat.weights[15] == 15);

    bytes.pop_back();
    CHECK_FALSE(hbn::terrain::decodeTerrainSplatMap(bytes, 2, splat, &error));
}

TEST_CASE("terrain atlas blends splat layers and normals") {
    hbn::terrain::TerrainSplatMap splat;
    splat.resolution = 2;
    splat.weights.assign(16, 0);
    for (std::size_t index = 0; index < 4; ++index) {
        splat.weights[index * 4] = 255;
    }

    const std::array<std::uint8_t, 4> red{255, 0, 0, 255};
    const std::array<std::uint8_t, 4> green{0, 255, 0, 255};
    const std::array<std::uint8_t, 4> upNormal{128, 128, 255, 255};
    const std::array<std::uint8_t, 4> sideNormal{128, 255, 128, 255};
    std::array<hbn::terrain::TerrainAtlasLayer, 2> layers{};
    layers[0].width = 1;
    layers[0].height = 1;
    layers[0].albedo = red;
    layers[0].normal = upNormal;
    layers[1].width = 1;
    layers[1].height = 1;
    layers[1].albedo = green;
    layers[1].normal = sideNormal;

    hbn::terrain::TerrainAtlasImage atlas;
    std::string error;
    REQUIRE_MESSAGE(hbn::terrain::buildTerrainAtlas(splat, layers, 2, atlas, &error), error);
    CHECK(atlas.width == 2);
    CHECK(atlas.height == 2);
    CHECK(atlas.albedo.size() == 16);
    CHECK(atlas.normal.size() == 16);
    CHECK(atlas.albedo[0] == 255);
    CHECK(atlas.albedo[1] == 0);
    CHECK(atlas.albedo[2] == 0);
    CHECK(atlas.albedo[3] == 255);
    CHECK(atlas.normal[0] == 128);
    CHECK(atlas.normal[1] == 128);
    CHECK(atlas.normal[2] == 255);

    for (std::size_t index = 0; index < 4; ++index) {
        splat.weights[index * 4] = 128;
        splat.weights[index * 4 + 1] = 128;
    }
    REQUIRE_MESSAGE(hbn::terrain::buildTerrainAtlas(splat, layers, 2, atlas, &error), error);
    CHECK(atlas.albedo[0] == 128);
    CHECK(atlas.albedo[1] == 128);
    CHECK(atlas.albedo[2] == 0);
    CHECK(atlas.normal[1] > 170);
    CHECK(atlas.normal[2] > 170);

    layers[0].normal = {};
    layers[1].normal = {};
    REQUIRE_MESSAGE(hbn::terrain::buildTerrainAtlas(splat, layers, 2, atlas, &error), error);
    CHECK_FALSE(atlas.hasNormal());
    CHECK(atlas.normal.empty());

    CHECK_FALSE(hbn::terrain::buildTerrainAtlas(splat, layers, 0, atlas, &error));
    CHECK_FALSE(error.empty());
    layers[0].albedo = {};
    CHECK_FALSE(hbn::terrain::buildTerrainAtlas(splat, layers, 2, atlas, &error));
}

TEST_CASE("terrain atlas registers a lit material") {
    hbn::terrain::TerrainSplatMap splat;
    splat.resolution = 1;
    splat.weights = {255, 0, 0, 0};
    const std::array<std::uint8_t, 4> albedo{10, 20, 30, 255};
    const std::array<std::uint8_t, 4> normal{128, 128, 255, 255};
    const std::array<hbn::terrain::TerrainAtlasLayer, 1> layers{{
        {1, 1, albedo, normal, 1.0f},
    }};
    hbn::terrain::TerrainAtlasImage atlas;
    std::string error;
    REQUIRE_MESSAGE(hbn::terrain::buildTerrainAtlas(splat, layers, 1, atlas, &error), error);

    hbn::asset::RenderAssetRegistry assets;
    hbn::asset::AssetGuid albedoGuid;
    albedoGuid.bytes[0] = 0x31;
    hbn::asset::AssetGuid normalGuid;
    normalGuid.bytes[0] = 0x32;
    hbn::asset::AssetGuid materialGuid;
    materialGuid.bytes[0] = 0x33;
    REQUIRE_MESSAGE(hbn::terrain::registerTerrainAtlasMaterial(assets, atlas, albedoGuid,
                                                               normalGuid, materialGuid, &error),
                    error);
    CHECK(assets.imageCount() == 2);
    CHECK(assets.materialIndex(materialGuid).has_value());
    CHECK_FALSE(hbn::terrain::registerTerrainAtlasMaterial(assets, atlas, albedoGuid, {},
                                                           materialGuid, &error));
}
