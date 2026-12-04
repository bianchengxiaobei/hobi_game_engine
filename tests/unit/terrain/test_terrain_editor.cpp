#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include <hbn/terrain/terrain_asset.hpp>
#include <hbn/terrain/terrain_editor.hpp>
#include <hbn/terrain/terrain_loader.hpp>

namespace {

hbn::terrain::TerrainAsset makeAsset(const std::uint32_t resolution,
                                     const std::string& heightAddress = {},
                                     const std::string& splatAddress = {}) {
    hbn::terrain::TerrainAsset asset;
    asset.name = "editor-test";
    asset.chunkSize = 64.0f;
    asset.resolution = resolution;
    asset.heightScale = 10.0f;
    asset.heightmapAddress = heightAddress;
    asset.heightmapFormat = hbn::terrain::TerrainHeightFormat::R16;
    asset.splatAddress = splatAddress;
    asset.layers = {{"layer-a", 1.0f}, {"layer-b", 1.0f}};
    return asset;
}

hbn::terrain::TerrainHeightfield flatHeightfield(const std::uint32_t resolution,
                                                 const float height = 0.0f) {
    hbn::terrain::TerrainHeightfield field;
    field.resolution = resolution;
    field.heights.assign(static_cast<std::size_t>(resolution) * resolution, height);
    return field;
}

hbn::terrain::TerrainSplatMap defaultSplatMap(const std::uint32_t resolution) {
    hbn::terrain::TerrainSplatMap splat;
    splat.resolution = resolution;
    splat.weights.assign(static_cast<std::size_t>(resolution) * resolution * 4U, 0);
    for (std::size_t texel = 0; texel < static_cast<std::size_t>(resolution) * resolution;
         ++texel) {
        splat.weights[texel * 4U] = 255;
    }
    return splat;
}

std::vector<std::byte> readBytes(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        return {};
    }
    std::vector<char> chars;
    chars.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    std::vector<std::byte> bytes(chars.size());
    for (std::size_t index = 0; index < chars.size(); ++index) {
        bytes[index] = static_cast<std::byte>(chars[index]);
    }
    return bytes;
}

} // namespace

TEST_CASE("terrain editor raises and undoes a height stroke") {
    constexpr std::uint32_t resolution = 5;
    hbn::terrain::TerrainEditor editor;
    std::string error;
    REQUIRE_MESSAGE(editor.load(makeAsset(resolution), flatHeightfield(resolution),
                                defaultSplatMap(resolution), hbn::Vec3{}, &error),
                    error);

    hbn::terrain::TerrainBrushSettings brush;
    brush.mode = hbn::terrain::TerrainBrushMode::Raise;
    brush.radius = 16.0f;
    brush.strength = 1.0f;
    brush.hardness = 1.0f;
    editor.setBrush(brush);

    editor.beginStroke();
    CHECK(editor.paint(32.0f, 32.0f));
    editor.endStroke();
    const auto& heights = editor.heightfield().heights;
    const std::size_t center = 2U * resolution + 2U;
    CHECK(heights[center] > 0.0f);
    CHECK(heights[0] == doctest::Approx(0.0f));
    CHECK(editor.stats().strokes == 1);
    CHECK(editor.dirty());

    REQUIRE(editor.undo());
    CHECK(heights[center] == doctest::Approx(0.0f));
    REQUIRE(editor.redo());
    CHECK(heights[center] > 0.0f);
}

TEST_CASE("terrain editor smooths, flattens and slopes heights") {
    constexpr std::uint32_t resolution = 5;
    hbn::terrain::TerrainEditor editor;
    std::string error;

    hbn::terrain::TerrainHeightfield spike = flatHeightfield(resolution);
    spike.heights[2U * resolution + 2U] = 1.0f;
    REQUIRE_MESSAGE(editor.load(makeAsset(resolution), std::move(spike),
                                defaultSplatMap(resolution), hbn::Vec3{}, &error),
                    error);

    hbn::terrain::TerrainBrushSettings brush;
    brush.radius = 40.0f;
    brush.strength = 1.0f;
    brush.hardness = 1.0f;
    brush.mode = hbn::terrain::TerrainBrushMode::Smooth;
    editor.setBrush(brush);
    editor.beginStroke();
    CHECK(editor.paint(32.0f, 32.0f));
    editor.endStroke();
    const std::size_t center = 2U * resolution + 2U;
    CHECK(editor.heightfield().heights[center] < 1.0f);
    CHECK(editor.heightfield().heights[center] >= 0.0f);

    brush.mode = hbn::terrain::TerrainBrushMode::Flatten;
    brush.targetHeight = 5.0f;
    editor.setBrush(brush);
    editor.beginStroke();
    CHECK(editor.paint(32.0f, 32.0f));
    editor.endStroke();
    CHECK(editor.heightfield().heights[center] == doctest::Approx(0.5f).epsilon(0.02));

    hbn::terrain::TerrainHeightfield flat = flatHeightfield(resolution, 0.5f);
    REQUIRE_MESSAGE(editor.load(makeAsset(resolution), std::move(flat), defaultSplatMap(resolution),
                                hbn::Vec3{}, &error),
                    error);
    brush.mode = hbn::terrain::TerrainBrushMode::Slope;
    brush.slopeAngleDegrees = 45.0f;
    brush.slopeDirectionRadians = 0.0f;
    editor.setBrush(brush);
    editor.beginStroke();
    CHECK(editor.paint(32.0f, 32.0f));
    editor.endStroke();
    CHECK(editor.heightfield().heights[2U * resolution + 4U] > 0.5f);
    CHECK(editor.heightfield().heights[2U * resolution] < 0.5f);
}

TEST_CASE("terrain editor paints normalized splat weights and undoes") {
    constexpr std::uint32_t resolution = 5;
    hbn::terrain::TerrainEditor editor;
    std::string error;
    REQUIRE_MESSAGE(editor.load(makeAsset(resolution), flatHeightfield(resolution),
                                defaultSplatMap(resolution), hbn::Vec3{}, &error),
                    error);

    hbn::terrain::TerrainBrushSettings brush;
    brush.mode = hbn::terrain::TerrainBrushMode::Splat;
    brush.radius = 32.0f;
    brush.strength = 1.0f;
    brush.hardness = 1.0f;
    brush.layer = 1;
    editor.setBrush(brush);
    editor.beginStroke();
    CHECK(editor.paint(32.0f, 32.0f));
    editor.endStroke();

    const auto& weights = editor.splatMap().weights;
    const std::size_t center = (2U * resolution + 2U) * 4U;
    CHECK(weights[center + 1U] > 0);
    CHECK(static_cast<int>(weights[center]) + static_cast<int>(weights[center + 1U]) +
              static_cast<int>(weights[center + 2U]) + static_cast<int>(weights[center + 3U]) ==
          255);
    CHECK(weights[0] == 255);

    REQUIRE(editor.undo());
    CHECK(editor.splatMap().weights[center] == 255);
    CHECK(editor.splatMap().weights[center + 1U] == 0);
}

TEST_CASE("terrain editor saves payloads and reloads the descriptor") {
    constexpr std::uint32_t resolution = 5;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_terrain_editor_test";
    std::error_code code;
    std::filesystem::remove_all(root, code);
    std::filesystem::create_directories(root, code);
    REQUIRE_FALSE(code);

    const std::filesystem::path descriptorPath = root / "terrain.hbnterrain";
    {
        std::ofstream descriptor(descriptorPath, std::ios::binary | std::ios::trunc);
        REQUIRE(descriptor);
        descriptor
            << R"json({"schema":1,"name":"editor","chunkSize":64,"resolution":5,"heightScale":10,"heightmap":{"address":"height.r16","format":"r16"},"splat":{"address":"splat.rgba8","format":"rgba8"},"layers":[{"material":"a"},{"material":"b"}]})json";
    }

    hbn::terrain::TerrainEditor editor;
    std::string error;
    REQUIRE_MESSAGE(editor.load(makeAsset(resolution, "height.r16", "splat.rgba8"),
                                flatHeightfield(resolution), defaultSplatMap(resolution),
                                hbn::Vec3{}, &error),
                    error);
    hbn::terrain::TerrainBrushSettings brush;
    brush.mode = hbn::terrain::TerrainBrushMode::Raise;
    brush.radius = 16.0f;
    brush.strength = 1.0f;
    brush.hardness = 1.0f;
    editor.setBrush(brush);
    editor.beginStroke();
    REQUIRE(editor.paint(32.0f, 32.0f));
    editor.endStroke();
    REQUIRE_MESSAGE(editor.save(descriptorPath, &error), error);

    const std::vector<std::byte> heightBytes = readBytes(root / "height.r16");
    const std::vector<std::byte> splatBytes = readBytes(root / "splat.rgba8");
    REQUIRE(heightBytes.size() == static_cast<std::size_t>(resolution) * resolution * 2U);
    REQUIRE(splatBytes.size() == static_cast<std::size_t>(resolution) * resolution * 4U);

    hbn::terrain::TerrainEditor reloaded;
    REQUIRE_MESSAGE(reloaded.load(descriptorPath, hbn::Vec3{}, &error), error);
    CHECK(reloaded.heightfield().heights[2U * resolution + 2U] > 0.0f);
    CHECK(reloaded.splatMap().weights[0] == 255);

    std::filesystem::remove_all(root, code);
}

TEST_CASE("terrain editor caps undo history at 200 strokes") {
    constexpr std::uint32_t resolution = 2;
    hbn::terrain::TerrainEditor editor;
    std::string error;
    REQUIRE_MESSAGE(editor.load(makeAsset(resolution), flatHeightfield(resolution),
                                defaultSplatMap(resolution), hbn::Vec3{}, &error),
                    error);

    hbn::terrain::TerrainBrushSettings brush;
    brush.mode = hbn::terrain::TerrainBrushMode::Raise;
    brush.radius = 0.0f;
    brush.strength = 0.001f;
    brush.hardness = 1.0f;
    editor.setBrush(brush);
    for (std::uint32_t index = 0; index < 205; ++index) {
        editor.beginStroke();
        CHECK(editor.paint(0.0f, 0.0f));
        editor.endStroke();
    }
    CHECK(editor.stats().strokes == 200);
    for (std::uint32_t index = 0; index < 200; ++index) {
        CHECK(editor.undo());
    }
    CHECK_FALSE(editor.canUndo());
    CHECK(editor.canRedo());
}
