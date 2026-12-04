#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include <doctest/doctest.h>
#include <entt/signal/dispatcher.hpp>

#include <hbn/asset/render_assets.hpp>
#include <hbn/components/render.hpp>
#include <hbn/core/cell_id.hpp>
#include <hbn/platform/platform.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/streaming/cell_state.hpp>
#include <hbn/streaming/hlod.hpp>
#include <hbn/streaming/hlod_provider.hpp>
#include <hbn/streaming/hlod_proxy_system.hpp>
#include <hbn/streaming/local_cell_source.hpp>
#include <hbn/streaming/streaming_plan.hpp>
#include <hbn/streaming/streaming_service.hpp>
#include <hbn/streaming/world_bake.hpp>
#include <hbn/streaming/world_manifest.hpp>
#include <hbn/streaming/world_package.hpp>
#include <hbn/streaming/world_partition.hpp>
#include <hbn/streaming/world_partition_cell_editor.hpp>
#include <hbn/streaming/world_partition_panel.hpp>
#include <hbn/streaming/world_runtime.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_STREAMING_TEST_HAS_PARCEL)
#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/mesh_asset.hpp>
#include <parcel/assets/serializers.hpp>
#include <parcel/scene/component_codec.hpp>
#include <parcel/scene/scene_data.hpp>
#endif

#if defined(HBN_STREAMING_TEST_HAS_PACK)
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

#include <hbn/streaming/asset_cell_source.hpp>
#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/material_asset.hpp>
#include <parcel/assets/mesh_asset.hpp>
#include <parcel/assets/scene_asset.hpp>
#include <parcel/assets/serializers.hpp>
#include <parcel/core/hash.hpp>
#include <parcel/pack/pack.hpp>
#endif

namespace {

bool isNull(entt::entity entity) { return entity == entt::null; }

void configurePartition(hbn::streaming::WorldPartition& partition, std::uint32_t cellsX,
                        std::uint32_t cellsZ, float cellSize = 100.0f) {
    hbn::streaming::WorldPartitionConfig config;
    config.cellSize = cellSize;
    config.cellCountX = cellsX;
    config.cellCountZ = cellsZ;
    REQUIRE(partition.configure(config));
}

void fillScenes(hbn::streaming::WorldPartition& partition) {
    for (const hbn::streaming::CellDesc& cell : partition.cells()) {
        hbn::streaming::CellDesc desc = cell;
        desc.scene = "cell.scene";
        REQUIRE(partition.addCell(desc));
    }
}

} // namespace

TEST_CASE("world partition maps coordinates to slots and back") {
    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 4, 3);
    CHECK(partition.cellCount() == 12);
    CHECK_FALSE(partition.empty());

    const hbn::streaming::CellCoord coord{2, 1};
    const std::uint16_t slot = partition.slotFor(coord);
    CHECK(slot == 7);
    REQUIRE(partition.coordForSlot(slot).has_value());
    CHECK(partition.coordForSlot(slot).value() == coord);
    REQUIRE(partition.find(coord) != nullptr);
    CHECK(partition.find(coord)->slot == slot);

    CHECK(partition.slotFor({-1, 0}) == 0);
    CHECK(partition.slotFor({4, 0}) == 0);
    CHECK(partition.slotFor({0, 3}) == 0);
    CHECK_FALSE(partition.coordForSlot(0).has_value());
    CHECK_FALSE(partition.coordForSlot(13).has_value());
}

TEST_CASE("world partition maps world points to cells") {
    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 4, 3, 100.0f);
    REQUIRE(partition.coordForPoint(hbn::Vec3{250.0f, 0.0f, 150.0f}).has_value());
    CHECK(partition.coordForPoint(hbn::Vec3{250.0f, 0.0f, 150.0f}).value() ==
          (hbn::streaming::CellCoord{2, 1}));
    CHECK_FALSE(partition.coordForPoint(hbn::Vec3{-1.0f, 0.0f, 0.0f}).has_value());
    CHECK_FALSE(partition.coordForPoint(hbn::Vec3{400.0f, 0.0f, 0.0f}).has_value());
    CHECK_FALSE(partition.coordForPoint(hbn::Vec3{0.0f, 0.0f, 300.0f}).has_value());
}

TEST_CASE("world partition rejects invalid configuration and cells") {
    hbn::streaming::WorldPartition partition;
    std::string error;

    hbn::streaming::WorldPartitionConfig config;
    config.cellSize = 0.0f;
    CHECK_FALSE(partition.configure(config, &error));
    CHECK_FALSE(error.empty());

    config.cellSize = 100.0f;
    config.cellCountX = 300;
    config.cellCountZ = 300;
    CHECK_FALSE(partition.configure(config, &error));

    REQUIRE(partition.configure(hbn::streaming::WorldPartitionConfig{}, &error));
    hbn::streaming::CellDesc cell;
    cell.coord = {1, 0};
    cell.slot = 1;
    cell.scene = "bad.scene";
    CHECK_FALSE(partition.addCell(cell, &error));
    CHECK_FALSE(error.empty());

    cell.slot = partition.slotFor(cell.coord);
    REQUIRE(partition.addCell(cell, &error));
    CHECK(partition.find(cell.coord)->hasContent());
    CHECK_FALSE(partition.addCell(cell, &error));
}

TEST_CASE("world partition returns configured cells within a radius") {
    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 4, 4);

    hbn::streaming::CellDesc corner;
    corner.coord = {0, 0};
    corner.slot = partition.slotFor(corner.coord);
    corner.scene = "corner.scene";
    REQUIRE(partition.addCell(corner));

    hbn::streaming::CellDesc middle;
    middle.coord = {1, 1};
    middle.slot = partition.slotFor(middle.coord);
    middle.scene = "middle.scene";
    REQUIRE(partition.addCell(middle));

    const std::vector<std::uint16_t> slots =
        partition.slotsWithin(hbn::Vec3{150.0f, 0.0f, 150.0f}, 60.0f);
    REQUIRE(slots.size() == 1);
    CHECK(slots.front() == middle.slot);

    CHECK(partition.slotsWithin(hbn::Vec3{-1000.0f, 0.0f, -1000.0f}, 100.0f).empty());
    CHECK(partition.slotsWithin(hbn::Vec3{50.0f, 0.0f, 50.0f}, 0.0f).empty());
}

TEST_CASE("streaming plan loads desired cells and keeps hysteresis") {
    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 8, 8);
    fillScenes(partition);

    hbn::streaming::StreamingConfig config;
    config.loadRadius = 160.0f;
    config.unloadRadius = 260.0f;
    REQUIRE(hbn::streaming::validStreamingConfig(config));

    const std::uint16_t center = partition.slotFor({0, 0});
    const std::uint16_t neighbor = partition.slotFor({1, 0});
    const std::uint16_t hysteresis = partition.slotFor({2, 2});
    const std::uint16_t farCell = partition.slotFor({7, 7});
    const std::array<std::uint16_t, 4> active{center, neighbor, hysteresis, farCell};

    const hbn::streaming::StreamingPlan plan =
        hbn::streaming::planStreaming(partition, hbn::Vec3{50.0f, 0.0f, 50.0f}, active, config);
    CHECK(std::find(plan.load.begin(), plan.load.end(), center) == plan.load.end());
    CHECK(std::find(plan.load.begin(), plan.load.end(), neighbor) == plan.load.end());
    CHECK(std::find(plan.load.begin(), plan.load.end(), hysteresis) == plan.load.end());
    CHECK(std::find(plan.unload.begin(), plan.unload.end(), hysteresis) == plan.unload.end());
    REQUIRE(plan.unload.size() == 1);
    CHECK(plan.unload.front() == farCell);
    CHECK_FALSE(plan.load.empty());
}

TEST_CASE("streaming plan rejects invalid radii") {
    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 4, 4);
    fillScenes(partition);
    const std::array<std::uint16_t, 0> active{};

    hbn::streaming::StreamingConfig config;
    config.loadRadius = 100.0f;
    config.unloadRadius = 50.0f;
    CHECK_FALSE(hbn::streaming::validStreamingConfig(config));
    CHECK(hbn::streaming::planStreaming(partition, hbn::Vec3{0.0f, 0.0f, 0.0f}, active, config)
              .empty());
}

TEST_CASE("cell state transitions guard the streaming lifecycle") {
    using hbn::streaming::CellState;
    CHECK(hbn::streaming::canTransition(CellState::Unloaded, CellState::Queued));
    CHECK(hbn::streaming::canTransition(CellState::Queued, CellState::Loading));
    CHECK(hbn::streaming::canTransition(CellState::Loading, CellState::Ready));
    CHECK(hbn::streaming::canTransition(CellState::Ready, CellState::Committing));
    CHECK(hbn::streaming::canTransition(CellState::Committing, CellState::Active));
    CHECK(hbn::streaming::canTransition(CellState::Active, CellState::Evicting));
    CHECK(hbn::streaming::canTransition(CellState::Evicting, CellState::Unloaded));
    CHECK(hbn::streaming::canTransition(CellState::Loading, CellState::Failed));
    CHECK(hbn::streaming::canTransition(CellState::Failed, CellState::Queued));

    CHECK_FALSE(hbn::streaming::canTransition(CellState::Unloaded, CellState::Active));
    CHECK_FALSE(hbn::streaming::canTransition(CellState::Active, CellState::Ready));
    CHECK_FALSE(hbn::streaming::canTransition(CellState::Unloaded, CellState::Unloaded));

    CHECK(hbn::streaming::isResident(CellState::Ready));
    CHECK(hbn::streaming::isResident(CellState::Active));
    CHECK_FALSE(hbn::streaming::isResident(CellState::Loading));
    CHECK(hbn::streaming::isBusy(CellState::Loading));
    CHECK(hbn::streaming::isBusy(CellState::Evicting));
    CHECK_FALSE(hbn::streaming::isBusy(CellState::Active));
}

#if defined(HBN_STREAMING_TEST_HAS_PARCEL)

namespace {

std::vector<std::byte> encodeCellScene() {
    parcel::scene::SceneData source;
    parcel::scene::SceneEntityRecord record;
    record.id = parcel::scene::SceneEntityId{10};
    record.parent = parcel::scene::SceneEntityId{0};
    record.name = "cell_root";
    source.entities.push_back(record);
    auto encoded = parcel::scene::EncodeScene(source, parcel::scene::StandardComponentRegistry());
    if (!encoded) {
        return {};
    }
    return encoded.Value();
}

std::vector<std::byte> encodeCellScene(const std::uint32_t entityCount) {
    parcel::scene::SceneData source;
    source.entities.reserve(entityCount);
    for (std::uint32_t index = 0; index < entityCount; ++index) {
        parcel::scene::SceneEntityRecord record;
        record.id = parcel::scene::SceneEntityId{10 + index};
        record.parent = parcel::scene::SceneEntityId{0};
        record.name = "entity_" + std::to_string(index);
        source.entities.push_back(std::move(record));
    }
    auto encoded = parcel::scene::EncodeScene(source, parcel::scene::StandardComponentRegistry());
    if (!encoded) {
        return {};
    }
    return encoded.Value();
}

std::vector<std::byte> encodeHierarchyCellScene() {
    parcel::scene::SceneData source;
    const auto add = [&source](std::uint64_t id, std::uint64_t parent, const char* name) {
        parcel::scene::SceneEntityRecord record;
        record.id = parcel::scene::SceneEntityId{id};
        record.parent = parcel::scene::SceneEntityId{parent};
        record.name = name;
        source.entities.push_back(std::move(record));
    };
    add(10, 12, "child");
    add(11, 10, "grandchild");
    add(12, 0, "root");
    auto encoded = parcel::scene::EncodeScene(source, parcel::scene::StandardComponentRegistry());
    if (!encoded) {
        return {};
    }
    return encoded.Value();
}

bool migrateWorldZeroToOne(std::span<const std::byte> input, std::vector<std::byte>& output,
                           std::string* error) {
    std::string text(reinterpret_cast<const char*>(input.data()), input.size());
    const std::size_t position = text.find("\"schema\":0");
    if (position == std::string::npos) {
        if (error != nullptr) {
            *error = "missing schema 0";
        }
        return false;
    }
    text.replace(position, 10, "\"schema\":1");
    output.assign(reinterpret_cast<const std::byte*>(text.data()),
                  reinterpret_cast<const std::byte*>(text.data()) + text.size());
    return true;
}

class FakeCellSource final : public hbn::streaming::ICellSceneSource {
  public:
    explicit FakeCellSource(const std::vector<std::byte>& bytes) : bytes_(bytes) {}

    bool request(const hbn::streaming::CellDesc& cell, std::string* error) override {
        (void)error;
        requests_.push_back(cell.slot);
        polls_[cell.slot] = 0;
        return true;
    }

    hbn::streaming::CellSourceState poll(const hbn::streaming::CellDesc& cell,
                                         hbn::scene::SceneData& out, std::string* error) override {
        const int count = ++polls_[cell.slot];
        if (count < readyAfter) {
            return hbn::streaming::CellSourceState::Pending;
        }
        return hbn::scene::SceneLoader::decode(bytes_, out, error)
                   ? hbn::streaming::CellSourceState::Ready
                   : hbn::streaming::CellSourceState::Failed;
    }

    void release(const hbn::streaming::CellDesc& cell) noexcept override {
        released_.push_back(cell.slot);
    }

    int readyAfter = 1;
    std::vector<std::uint16_t> requests_;
    std::vector<std::uint16_t> released_;

  private:
    const std::vector<std::byte>& bytes_;
    std::unordered_map<std::uint16_t, int> polls_;
};

struct StreamingEventRecorder {
    int started = 0;
    int loaded = 0;
    int unloaded = 0;
    int failed = 0;
    std::vector<hbn::PersistentId> entities;

    void onStarted(hbn::streaming::CellLoadStarted&) { ++started; }
    void onLoaded(hbn::streaming::CellLoaded& event) {
        ++loaded;
        entities = event.entities;
    }
    void onUnloaded(hbn::streaming::CellUnloaded&) { ++unloaded; }
    void onFailed(hbn::streaming::CellFailed&) { ++failed; }
};

struct TestContentProvider final : hbn::streaming::ICellContentProvider {
    int activating = 0;
    int active = 0;
    int deactivating = 0;
    hbn::PersistentId entity;

    void onCellActivating(hbn::World&, const hbn::streaming::CellDesc&,
                          hbn::CommandBuffer& commands) override {
        ++activating;
        entity = commands.create();
    }
    void onCellActive(hbn::World&, const hbn::streaming::CellDesc&) override { ++active; }
    void onCellDeactivating(hbn::World&, const hbn::streaming::CellDesc&,
                            hbn::CommandBuffer& commands) override {
        ++deactivating;
        if (entity.valid()) {
            commands.destroy(entity);
            entity = {};
        }
    }
};

constexpr std::string_view kWorldManifest = R"json({
  "schema": 1,
  "name": "open_world",
  "origin": [10, 0, 20],
  "cellSize": 64,
  "grid": [2, 2],
  "terrainChunkSize": 32,
  "settings": {
    "pipeline": "settings/pipeline",
    "frame": "settings/frame",
    "postProcess": "settings/post",
    "shadow": "settings/shadow",
    "volumetricFog": "settings/fog"
  },
  "streaming": {
    "loadRadius": 1,
    "unloadRadius": 2,
    "hlodRadius": 4,
    "maxActiveCells": 9,
    "maxRequestsPerFrame": 2,
    "maxInstancesPerFrame": 64,
    "maxUnloadEntitiesPerUpdate": 128,
    "budgetMs": 1.5
  },
  "cells": [
    {
      "id": "cell_0_0",
      "slot": 1,
      "bounds": [10, 0, 20, 64, 512, 64],
      "scene": "world/c00",
      "terrain": "world/t00",
      "vegetation": ["world/v00", "world/v01"],
      "water": ["world/w00"],
      "hlod": "world/h00",
      "alwaysLoaded": true
    },
    {
      "id": "cell_1_1",
      "slot": 4,
      "scene": "world/c11"
    }
  ]
})json";

} // namespace

TEST_CASE("world manifest defaults to a flush-safe instance cap") {
    hbn::streaming::WorldStreamingSettings settings;
    CHECK(settings.maxInstancesPerFrame == 128);
    CHECK(settings.maxUnloadEntitiesPerUpdate == 128);
}

TEST_CASE("world manifest parses JSON and builds a partition") {
    hbn::streaming::WorldManifest manifest;
    std::string error;
    REQUIRE_MESSAGE(hbn::streaming::parseWorldManifest(kWorldManifest, manifest, &error), error);

    CHECK(manifest.schema == 1);
    CHECK(manifest.name == "open_world");
    CHECK(manifest.origin == (hbn::Vec3{10.0f, 0.0f, 20.0f}));
    CHECK(manifest.cellSize == 64.0f);
    CHECK(manifest.gridX == 2);
    CHECK(manifest.gridZ == 2);
    CHECK(manifest.terrainChunkSize == 32.0f);
    CHECK(manifest.settings.pipeline == "settings/pipeline");
    CHECK(manifest.streaming.loadRadius == 1);
    CHECK(manifest.streaming.unloadRadius == 2);
    CHECK(manifest.streaming.maxActiveCells == 9);
    CHECK(manifest.streaming.maxUnloadEntitiesPerUpdate == 128);
    CHECK(manifest.streaming.budgetMs == doctest::Approx(1.5f));
    REQUIRE(manifest.cells.size() == 2);

    const hbn::streaming::WorldCellDesc& first = manifest.cells[0];
    CHECK(first.id == "cell_0_0");
    CHECK(first.slot == 1);
    CHECK(first.boundsMin == (hbn::Vec3{10.0f, 0.0f, 20.0f}));
    CHECK(first.boundsSize == (hbn::Vec3{64.0f, 512.0f, 64.0f}));
    CHECK(first.scene == "world/c00");
    CHECK(first.terrain == "world/t00");
    REQUIRE(first.vegetation.size() == 2);
    CHECK(first.vegetation[1] == "world/v01");
    REQUIRE(first.water.size() == 1);
    CHECK(first.alwaysLoaded);

    hbn::streaming::WorldPartition partition;
    REQUIRE_MESSAGE(hbn::streaming::buildWorldPartition(manifest, partition, &error), error);
    CHECK(partition.config().origin == (hbn::Vec3{10.0f, 0.0f, 20.0f}));
    CHECK(partition.cellMin({1, 1}) == (hbn::Vec3{74.0f, 0.0f, 84.0f}));
    REQUIRE(partition.findBySlot(1) != nullptr);
    CHECK(partition.findBySlot(1)->alwaysLoaded);
    CHECK(partition.findBySlot(1)->vegetation.size() == 2);
    REQUIRE(partition.findBySlot(4) != nullptr);
    CHECK(partition.findBySlot(4)->coord == (hbn::streaming::CellCoord{1, 1}));
    CHECK(partition.slotsWithin(hbn::Vec3{42.0f, 0.0f, 52.0f}, 5.0f).size() == 1);
}

TEST_CASE("world manifest rejects malformed fields") {
    using hbn::streaming::parseWorldManifest;
    hbn::streaming::WorldManifest manifest;
    std::string error;

    CHECK_FALSE(parseWorldManifest(R"json({"schema":2,"cells":[]})json", manifest, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(parseWorldManifest(
        R"json({"schema":1,"grid":[2,2],"cells":[{"slot":1},{"slot":1}]})json", manifest, &error));
    CHECK_FALSE(parseWorldManifest(R"json({"schema":1,"grid":[2,2],"cells":[{"slot":5}]})json",
                                   manifest, &error));
    CHECK_FALSE(
        parseWorldManifest(R"json({"schema":1,"grid":[0,2],"cells":[]})json", manifest, &error));
    CHECK_FALSE(
        parseWorldManifest(R"json({"schema":1,"cellSize":0,"cells":[]})json", manifest, &error));
    CHECK_FALSE(parseWorldManifest(R"json({"schema":1,"cells":{}})json", manifest, &error));
    CHECK_FALSE(parseWorldManifest(
        R"json({"schema":1,"streaming":{"loadRadius":3,"unloadRadius":2},"cells":[]})json",
        manifest, &error));
    CHECK_FALSE(parseWorldManifest(
        R"json({"schema":1,"cells":[{"slot":1,"bounds":[0,0,0,1]}]})json", manifest, &error));
}

TEST_CASE("world manifest parses a byte span") {
    const std::string text(kWorldManifest);
    hbn::streaming::WorldManifest manifest;
    std::string error;
    const auto* data = reinterpret_cast<const std::byte*>(text.data());
    REQUIRE_MESSAGE(hbn::streaming::parseWorldManifest(
                        std::span<const std::byte>(data, text.size()), manifest, &error),
                    error);
    CHECK(manifest.cells.size() == 2);
}

TEST_CASE("world manifest migrates older schemas") {
    CHECK(hbn::streaming::registerWorldMigration(0, 1, &migrateWorldZeroToOne));
    CHECK_FALSE(hbn::streaming::registerWorldMigration(0, 1, &migrateWorldZeroToOne));
    CHECK_FALSE(hbn::streaming::registerWorldMigration(1, 1, &migrateWorldZeroToOne));

    const std::string text =
        R"json({"schema":0,"grid":[1,1],"cells":[{"slot":1,"scene":"world/cell"}]})json";
    hbn::streaming::WorldManifest manifest;
    std::string error;
    REQUIRE_MESSAGE(hbn::streaming::parseWorldManifest(text, manifest, &error), error);
    CHECK(manifest.schema == 1);
    REQUIRE(manifest.cells.size() == 1);
    CHECK(manifest.cells.front().scene == "world/cell");

    hbn::streaming::WorldManifest tooNew;
    CHECK_FALSE(
        hbn::streaming::parseWorldManifest(R"json({"schema":2,"cells":[]})json", tooNew, &error));
    CHECK(error.find("unsupported") != std::string::npos);
}

TEST_CASE("world manifest serializes and round trips") {
    hbn::streaming::WorldManifest source;
    std::string error;
    REQUIRE_MESSAGE(hbn::streaming::parseWorldManifest(kWorldManifest, source, &error), error);

    const std::string text = hbn::streaming::serializeWorldManifest(source);
    hbn::streaming::WorldManifest reloaded;
    REQUIRE_MESSAGE(hbn::streaming::parseWorldManifest(text, reloaded, &error), error);
    CHECK(reloaded.name == source.name);
    CHECK(reloaded.origin == source.origin);
    CHECK(reloaded.cellSize == source.cellSize);
    CHECK(reloaded.gridX == source.gridX);
    CHECK(reloaded.gridZ == source.gridZ);
    CHECK(reloaded.settings.pipeline == source.settings.pipeline);
    CHECK(reloaded.streaming.maxActiveCells == source.streaming.maxActiveCells);
    CHECK(reloaded.streaming.maxUnloadEntitiesPerUpdate ==
          source.streaming.maxUnloadEntitiesPerUpdate);
    REQUIRE(reloaded.cells.size() == source.cells.size());
    CHECK(reloaded.cells.front().scene == source.cells.front().scene);
    CHECK(reloaded.cells.front().boundsSize == source.cells.front().boundsSize);
    CHECK(reloaded.cells.front().alwaysLoaded);
}

TEST_CASE("world manifest binary cache round trips") {
    hbn::streaming::WorldManifest source;
    std::string error;
    REQUIRE_MESSAGE(hbn::streaming::parseWorldManifest(kWorldManifest, source, &error), error);
    source.cells.front().sceneMetadata = "world/meta/cell_0_0";

    const std::vector<std::byte> bytes = hbn::streaming::serializeWorldManifestBinary(source);
    REQUIRE_FALSE(bytes.empty());
    hbn::streaming::WorldManifest reloaded;
    REQUIRE_MESSAGE(hbn::streaming::parseWorldManifestBinary(bytes, reloaded, &error), error);
    CHECK(reloaded.name == source.name);
    CHECK(reloaded.origin == source.origin);
    CHECK(reloaded.cellSize == source.cellSize);
    CHECK(reloaded.gridX == source.gridX);
    CHECK(reloaded.gridZ == source.gridZ);
    CHECK(reloaded.terrainChunkSize == source.terrainChunkSize);
    CHECK(reloaded.settings.pipeline == source.settings.pipeline);
    CHECK(reloaded.streaming.loadRadius == source.streaming.loadRadius);
    CHECK(reloaded.streaming.maxActiveCells == source.streaming.maxActiveCells);
    CHECK(reloaded.streaming.maxUnloadEntitiesPerUpdate ==
          source.streaming.maxUnloadEntitiesPerUpdate);
    REQUIRE(reloaded.cells.size() == source.cells.size());
    CHECK(reloaded.cells.front().scene == source.cells.front().scene);
    CHECK(reloaded.cells.front().sceneMetadata == source.cells.front().sceneMetadata);
    CHECK(reloaded.cells.front().vegetation == source.cells.front().vegetation);
    CHECK(reloaded.cells.front().boundsSize == source.cells.front().boundsSize);
    CHECK(reloaded.cells.front().alwaysLoaded);

    hbn::streaming::WorldManifest autoParsed;
    REQUIRE_MESSAGE(hbn::streaming::parseWorldManifestAny(bytes, autoParsed, &error), error);
    CHECK(autoParsed.cells.front().sceneMetadata == source.cells.front().sceneMetadata);

    std::vector<std::byte> corrupted = bytes;
    corrupted[0] = std::byte{0};
    CHECK_FALSE(hbn::streaming::parseWorldManifestBinary(corrupted, reloaded, &error));
    CHECK_FALSE(hbn::streaming::parseWorldManifestBinary(
        std::span<const std::byte>(bytes.data(), bytes.size() - 1), reloaded, &error));
}

TEST_CASE("HLOD asset parses clusters and lods") {
    constexpr std::string_view text = R"json({
        "schema": 1,
        "cell": "cell_0_0",
        "clusters": [
            {
                "bounds": [0, 0, 0, 64, 128, 64],
                "lods": [
                    {"mesh": "mesh-a", "material": "mat-a", "maxDistance": 600.0},
                    {"mesh": "mesh-b", "material": "mat-a", "maxDistance": 1200.0}
                ]
            }
        ]
    })json";

    hbn::streaming::HlodAsset asset;
    std::string error;
    REQUIRE(hbn::streaming::parseHlodAsset(text, asset, &error));
    CHECK(error.empty());
    CHECK(asset.schema == hbn::streaming::kHlodSchema);
    CHECK(asset.cell == "cell_0_0");
    REQUIRE(asset.clusters.size() == 1);
    CHECK(asset.clusters[0].proxy == "mesh");
    CHECK(asset.clusters[0].bounds.max.y == doctest::Approx(128.0f));
    REQUIRE(asset.clusters[0].lods.size() == 2);
    CHECK(asset.clusters[0].lods[0].mesh == "mesh-a");
    CHECK(asset.clusters[0].lods[1].maxDistance == doctest::Approx(1200.0f));

    const std::string encoded = hbn::streaming::serializeHlodAsset(asset);
    hbn::streaming::HlodAsset reloaded;
    REQUIRE(hbn::streaming::parseHlodAsset(encoded, reloaded, &error));
    CHECK(reloaded.cell == asset.cell);
    REQUIRE(reloaded.clusters.size() == 1);
    REQUIRE(reloaded.clusters[0].lods.size() == 2);
    CHECK(reloaded.clusters[0].lods[1].mesh == "mesh-b");
}

TEST_CASE("HLOD asset rejects malformed clusters") {
    hbn::streaming::HlodAsset asset;
    std::string error;
    CHECK_FALSE(hbn::streaming::parseHlodAsset(
        R"json({"schema":1,"clusters":[{"bounds":[0,0,0,1,1,1],"lods":[]}]})json", asset, &error));
    CHECK_FALSE(hbn::streaming::parseHlodAsset(
        R"json({"schema":1,"clusters":[{"bounds":[0,0,0,1,1,1],"lods":[{"maxDistance":10},{"maxDistance":5}]}]})json",
        asset, &error));
    CHECK_FALSE(hbn::streaming::parseHlodAsset(
        R"json({"schema":1,"clusters":[{"bounds":[0,0,0,1,1,1],"proxy":"mesh","lods":[{"maxDistance":10}]}]})json",
        asset, &error));
    CHECK_FALSE(hbn::streaming::parseHlodAsset(
        R"json({"schema":1,"clusters":[{"bounds":[0,0,0,1,1,1],"proxy":"bounds","lods":[{"maxDistance":0}]}]})json",
        asset, &error));
}

TEST_CASE("HLOD selection hides active cells and chooses lod by distance") {
    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 3, 3, 10.0f);
    for (const std::uint16_t slot : {std::uint16_t{1}, std::uint16_t{2}}) {
        hbn::streaming::CellDesc cell = *partition.findBySlot(slot);
        cell.hlod = "hlod";
        REQUIRE(partition.addCell(cell));
    }

    std::unordered_map<std::uint16_t, hbn::streaming::HlodAsset> assets;
    hbn::streaming::HlodAsset first;
    first.clusters.push_back(hbn::streaming::HlodCluster{
        hbn::streaming::HlodBounds{{0.0f, 0.0f, 0.0f}, {10.0f, 10.0f, 10.0f}},
        {{"mesh-a", "mat", 50.0f}, {"mesh-b", "mat", 100.0f}},
        "mesh"});
    assets.emplace(1, first);
    hbn::streaming::HlodAsset second;
    second.clusters.push_back(hbn::streaming::HlodCluster{
        hbn::streaming::HlodBounds{{10.0f, 0.0f, 0.0f}, {20.0f, 10.0f, 10.0f}},
        {{"mesh-a", "mat", 3.0f}, {"mesh-b", "mat", 100.0f}},
        "mesh"});
    assets.emplace(2, second);

    std::vector<hbn::streaming::HlodProxy> proxies =
        hbn::streaming::selectHlodProxies(partition, assets, hbn::Vec3{5.0f, 0.0f, 5.0f}, 20.0f,
                                          [](const std::uint16_t slot) { return slot == 1; });
    REQUIRE(proxies.size() == 1);
    CHECK(proxies[0].slot == 2);
    CHECK(proxies[0].lod == 1);
    CHECK(proxies[0].distance == doctest::Approx(5.0f));

    proxies =
        hbn::streaming::selectHlodProxies(partition, assets, hbn::Vec3{5.0f, 0.0f, 5.0f}, 20.0f);
    REQUIRE(proxies.size() == 2);
    CHECK(proxies[0].slot == 1);
    CHECK(proxies[0].lod == 0);
    CHECK(proxies[1].slot == 2);
    CHECK(proxies[1].lod == 1);

    proxies =
        hbn::streaming::selectHlodProxies(partition, assets, hbn::Vec3{5.0f, 0.0f, 5.0f}, 5.0f);
    REQUIRE(proxies.size() == 2);
    CHECK(proxies[1].slot == 2);

    proxies = hbn::streaming::selectHlodProxies(partition, assets, hbn::Vec3{100.0f, 0.0f, 100.0f},
                                                10.0f);
    CHECK(proxies.empty());
    proxies =
        hbn::streaming::selectHlodProxies(partition, assets, hbn::Vec3{5.0f, 0.0f, 5.0f}, 0.0f);
    CHECK(proxies.empty());
}

TEST_CASE("HLOD provider loads evicts and reloads cell sidecars") {
    std::error_code fsError;
    const std::filesystem::path root = std::filesystem::temp_directory_path() / "hbn_hlod_provider";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root, fsError);
    REQUIRE_FALSE(fsError);

    const std::string hlod =
        R"json({"schema":1,"clusters":[{"bounds":[0,0,0,100,100,100],"proxy":"bounds","lods":[{"maxDistance":2000}]}]})json";
    for (const char* name : {"h1.hbnhlod", "h2.hbnhlod"}) {
        std::ofstream output(root / name, std::ios::binary | std::ios::trunc);
        REQUIRE(output);
        output.write(hlod.data(), static_cast<std::streamsize>(hlod.size()));
    }

    hbn::streaming::WorldManifest manifest;
    manifest.name = "hlod-provider";
    manifest.gridX = 2;
    manifest.gridZ = 1;
    manifest.cellSize = 100.0f;
    hbn::streaming::WorldCellDesc first;
    first.slot = 1;
    first.id = "c1";
    first.hlod = "h1.hbnhlod";
    manifest.cells.push_back(first);
    hbn::streaming::WorldCellDesc second;
    second.slot = 2;
    second.id = "c2";
    second.hlod = "h2.hbnhlod";
    manifest.cells.push_back(second);

    hbn::streaming::WorldPartition partition;
    std::string error;
    REQUIRE_MESSAGE(hbn::streaming::buildWorldPartition(manifest, partition, &error), error);

    hbn::streaming::HlodProviderConfig config;
    config.root = root.string();
    config.eager = true;
    hbn::streaming::HlodAssetProvider provider;
    REQUIRE_MESSAGE(provider.initialize(manifest, nullptr, config, &error), error);
    CHECK(provider.initialized());
    CHECK(provider.assets().size() == 2);
    CHECK(provider.asset(1) != nullptr);
    CHECK(provider.asset(2) != nullptr);
    CHECK(provider.stats().loaded == 2);
    CHECK(provider.stats().resident == 2);

    REQUIRE_MESSAGE(provider.update(partition, hbn::Vec3{50.0f, 0.0f, 50.0f}, 10.0f, &error),
                    error);
    CHECK(provider.assets().size() == 1);
    CHECK(provider.asset(1) != nullptr);
    CHECK(provider.asset(2) == nullptr);
    CHECK(provider.stats().released == 1);

    REQUIRE_MESSAGE(provider.update(partition, hbn::Vec3{150.0f, 0.0f, 50.0f}, 10.0f, &error),
                    error);
    CHECK(provider.assets().size() == 1);
    CHECK(provider.asset(1) == nullptr);
    CHECK(provider.asset(2) != nullptr);
    CHECK(provider.stats().loaded == 3);

    REQUIRE_MESSAGE(provider.update(partition, hbn::Vec3{50.0f, 0.0f, 50.0f}, 10.0f, &error),
                    error);
    CHECK(provider.assets().size() == 1);
    CHECK(provider.asset(1) != nullptr);
    CHECK(provider.asset(2) == nullptr);

    REQUIRE_MESSAGE(provider.update(partition, hbn::Vec3{50.0f, 0.0f, 50.0f}, 0.0f, &error), error);
    CHECK(provider.assets().empty());
    CHECK_FALSE(provider.release(1));
    provider.shutdown();
    CHECK_FALSE(provider.initialized());
    CHECK(provider.assets().empty());

    REQUIRE_MESSAGE(provider.initialize(manifest, nullptr, config, &error), error);
    CHECK(provider.assets().size() == 2);
    provider.shutdown();

    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("HLOD proxy system creates and hides bounds proxies") {
    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 2, 2, 10.0f);
    hbn::streaming::CellDesc cell = *partition.findBySlot(1);
    cell.hlod = "hlod";
    REQUIRE(partition.addCell(cell));

    hbn::streaming::HlodAsset asset;
    asset.cell = "cell_1";
    asset.clusters.push_back(hbn::streaming::HlodCluster{
        hbn::streaming::HlodBounds{{0.0f, 0.0f, 0.0f}, {10.0f, 10.0f, 10.0f}},
        {hbn::streaming::HlodLod{{}, {}, 100.0f}},
        "bounds"});
    std::unordered_map<std::uint16_t, hbn::streaming::HlodAsset> assets;
    assets.emplace(1, asset);

    hbn::asset::RenderAssetRegistry renderAssets;
    hbn::streaming::HlodProxySystem proxies;
    std::string error;
    REQUIRE_MESSAGE(proxies.initialize(renderAssets, &error), error);

    hbn::World world;
    bool active = false;
    const auto update = [&]() {
        REQUIRE_MESSAGE(proxies.update(
                            world, partition, assets, hbn::Vec3{5.0f, 5.0f, 5.0f}, 100.0f,
                            [&active](const std::uint16_t) { return active; }, &error),
                        error);
        world.endFrame();
    };

    update();
    CHECK(proxies.proxyCount() == 1);
    CHECK(proxies.stats().visible == 1);
    CHECK(world.registry().view<hbn::MeshRenderer>().size() == 1);
    CHECK(world.registry().view<hbn::Disabled>().size() == 0);

    REQUIRE_MESSAGE(proxies.resolve(world, renderAssets, &error), error);
    CHECK(error.empty());
    world.endFrame();

    active = true;
    update();
    CHECK(proxies.stats().visible == 0);
    REQUIRE(world.registry().view<hbn::Disabled>().size() == 1);

    active = false;
    update();
    CHECK(proxies.stats().visible == 1);
    CHECK(world.registry().view<hbn::Disabled>().size() == 0);

    proxies.shutdown(world);
    world.endFrame();
    CHECK(proxies.proxyCount() == 0);
    CHECK(world.registry().view<hbn::MeshRenderer>().size() == 0);
}

TEST_CASE("HLOD proxy system switches mesh LODs") {
    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 2, 2, 10.0f);
    hbn::streaming::CellDesc cell = *partition.findBySlot(1);
    cell.hlod = "hlod";
    REQUIRE(partition.addCell(cell));

    hbn::asset::AssetGuid materialGuid{};
    materialGuid.bytes[0] = 0x31;
    hbn::asset::AssetGuid nearMeshGuid{};
    nearMeshGuid.bytes[0] = 0x32;
    hbn::asset::AssetGuid farMeshGuid{};
    farMeshGuid.bytes[0] = 0x33;

    hbn::asset::RenderAssetRegistry renderAssets;
    hbn::asset::ProceduralMaterialDesc material;
    material.name = "hlod-test-material";
    std::string error;
    REQUIRE_MESSAGE(renderAssets.addProceduralMaterial(materialGuid, material, &error), error);

    const std::array<hbn::asset::ProceduralVertex, 3> vertices{{
        {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},
        {{1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f}},
        {{0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f}},
    }};
    const std::array<std::uint32_t, 3> indices{0, 1, 2};
    hbn::asset::ProceduralMeshDesc nearMesh;
    nearMesh.name = "hlod-near";
    nearMesh.vertices = vertices;
    nearMesh.indices = indices;
    nearMesh.material = materialGuid;
    REQUIRE_MESSAGE(renderAssets.addProceduralMesh(nearMeshGuid, nearMesh, &error), error);
    hbn::asset::ProceduralMeshDesc farMesh = nearMesh;
    farMesh.name = "hlod-far";
    REQUIRE_MESSAGE(renderAssets.addProceduralMesh(farMeshGuid, farMesh, &error), error);

    hbn::streaming::HlodAsset hlod;
    hbn::streaming::HlodCluster cluster;
    cluster.bounds = {{0.0f, 0.0f, 0.0f}, {10.0f, 10.0f, 10.0f}};
    cluster.proxy = "mesh";
    cluster.lods.push_back(
        hbn::streaming::HlodLod{nearMeshGuid.toHex(), materialGuid.toHex(), 20.0f});
    cluster.lods.push_back(
        hbn::streaming::HlodLod{farMeshGuid.toHex(), materialGuid.toHex(), 100.0f});
    hlod.clusters.push_back(std::move(cluster));
    std::unordered_map<std::uint16_t, hbn::streaming::HlodAsset> hlodAssets;
    hlodAssets.emplace(1, std::move(hlod));

    hbn::streaming::HlodProxySystem proxies;
    REQUIRE_MESSAGE(proxies.initialize(renderAssets, &error), error);

    hbn::World world;
    const auto update = [&](hbn::Vec3 camera) {
        REQUIRE_MESSAGE(proxies.update(world, partition, hlodAssets, camera, 100.0f, {}, &error),
                        error);
        world.endFrame();
    };

    update(hbn::Vec3{5.0f, 5.0f, 5.0f});
    auto& registry = world.registry();
    const auto view = registry.view<hbn::MeshRenderer>();
    REQUIRE(view.size() == 1);
    CHECK(registry.get<hbn::MeshRenderer>(*view.begin()).mesh == nearMeshGuid);

    update(hbn::Vec3{50.0f, 5.0f, 5.0f});
    CHECK(registry.get<hbn::MeshRenderer>(*view.begin()).mesh == farMeshGuid);

    proxies.shutdown(world);
    world.endFrame();
}

TEST_CASE("world partition panel lists cells and refreshes states") {
    hbn::streaming::WorldPartitionPanel panel;
    std::string error;
    REQUIRE_MESSAGE(panel.loadManifest(kWorldManifest, &error), error);
    CHECK(panel.loaded());
    CHECK(panel.manifest().name == "open_world");
    REQUIRE(panel.rows().size() == 2);
    CHECK(panel.rows()[0].slot == 1);
    CHECK(panel.rows()[0].id == "cell_0_0");
    CHECK(panel.rows()[0].scene == "world/c00");
    CHECK(panel.rows()[0].terrain == "world/t00");
    CHECK(panel.rows()[0].hlod == "world/h00");
    CHECK(panel.rows()[0].alwaysLoaded);
    CHECK(panel.rows()[0].state == hbn::streaming::CellState::Unloaded);
    CHECK_FALSE(panel.rows()[0].loaded());
    CHECK(panel.rows()[1].slot == 4);
    CHECK(panel.rows()[1].coord == (hbn::streaming::CellCoord{1, 1}));

    hbn::streaming::StreamingServiceConfig config;
    hbn::streaming::StreamingService service;
    REQUIRE_MESSAGE(service.configure(panel.partition(), config, &error), error);
    REQUIRE(service.setPinned(4, true));
    panel.refresh(service);
    for (const hbn::streaming::WorldPartitionPanelRow& row : panel.rows()) {
        CHECK(row.state == hbn::streaming::CellState::Unloaded);
        CHECK(row.pinned == (row.slot == 4));
    }
    REQUIRE(service.setPinned(4, false));
    panel.refresh(service);
    CHECK_FALSE(panel.rows()[1].pinned);

    REQUIRE(service.setPinned(4, true));
    panel.clearRuntimeState();
    CHECK(panel.loaded());
    for (const hbn::streaming::WorldPartitionPanelRow& row : panel.rows()) {
        CHECK(row.state == hbn::streaming::CellState::Unloaded);
        CHECK_FALSE(row.pinned);
    }

    panel.clear();
    CHECK_FALSE(panel.loaded());
    CHECK(panel.rows().empty());
}

TEST_CASE("world partition cell editor opens and saves an isolated cell") {
    hbn::World source;
    const hbn::PersistentId sourceId = source.commands().create();
    source.endFrame();
    hbn::scene::SceneData sourceScene;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(source, {}, sourceScene, &error), error);
    std::vector<std::byte> sourceBytes;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(sourceScene, sourceBytes, &error), error);

    const std::filesystem::path directory =
        std::filesystem::temp_directory_path() / "hbn_streaming_cell_editor";
    const std::filesystem::path scenePath = directory / "world" / "c00.hbns";
    std::filesystem::create_directories(scenePath.parent_path());
    {
        std::ofstream output(scenePath, std::ios::binary | std::ios::trunc);
        REQUIRE(output);
        output.write(reinterpret_cast<const char*>(sourceBytes.data()),
                     static_cast<std::streamsize>(sourceBytes.size()));
        REQUIRE(output);
    }

    hbn::streaming::WorldPartitionPanel panel;
    REQUIRE_MESSAGE(panel.loadManifest(kWorldManifest, &error), error);

    hbn::streaming::WorldPartitionCellEditor editor;
    REQUIRE_MESSAGE(editor.open(panel, 1, directory.string(), &error), error);
    CHECK(editor.editing());
    CHECK(editor.slot() == 1);
    CHECK(editor.path() == scenePath.string());
    REQUIRE(editor.world() != nullptr);
    CHECK_FALSE(isNull(editor.world()->lookup(hbn::makeCellEntityId(1, sourceId.value))));

    REQUIRE_MESSAGE(editor.save(&error), error);
    editor.close();
    CHECK_FALSE(editor.editing());
    CHECK(editor.world() == nullptr);

    std::vector<std::byte> savedBytes;
    {
        std::ifstream input(scenePath, std::ios::binary);
        REQUIRE(input);
        std::vector<char> chars;
        chars.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
        savedBytes.resize(chars.size());
        for (std::size_t index = 0; index < chars.size(); ++index) {
            savedBytes[index] = static_cast<std::byte>(chars[index]);
        }
    }
    hbn::scene::SceneData savedScene;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader::decode(savedBytes, savedScene, &error), error);
    hbn::World reloaded;
    hbn::scene::SceneLoader loader;
    REQUIRE_MESSAGE(loader.instantiate(savedScene, reloaded, &error), error);
    CHECK_FALSE(isNull(reloaded.lookup(sourceId)));

    hbn::streaming::WorldPartitionCellEditor missing;
    CHECK_FALSE(missing.open(panel, 4, directory.string(), &error));
    CHECK(error.find("could not read") != std::string::npos);

    const std::filesystem::path packagedSource = directory / "world" / "cell.hbns";
    {
        std::ofstream output(packagedSource, std::ios::binary | std::ios::trunc);
        REQUIRE(output);
        output.write(reinterpret_cast<const char*>(sourceBytes.data()),
                     static_cast<std::streamsize>(sourceBytes.size()));
        REQUIRE(output);
    }

    hbn::streaming::WorldPartitionPanel packaged;
    REQUIRE_MESSAGE(
        packaged.loadManifest(
            R"json({"schema":1,"grid":[1,1],"cells":[{"slot":1,"scene":"world/cell.prca"}]})json",
            &error),
        error);
    hbn::streaming::WorldPartitionCellEditor packagedEditor;
    REQUIRE_MESSAGE(packagedEditor.open(packaged, 1, directory.string(), &error), error);
    CHECK(packagedEditor.path() == packagedSource.string());
    CHECK_FALSE(packagedEditor.packaged());
    packagedEditor.close();

    std::filesystem::remove(packagedSource);
    hbn::streaming::WorldPartitionCellEditor packagedNoSource;
    CHECK_FALSE(packagedNoSource.open(packaged, 1, directory.string(), &error));
    CHECK(error.find("packaged cell has no .hbns source") != std::string::npos);

    std::error_code fsError;
    std::filesystem::remove_all(directory, fsError);
}

TEST_CASE("world package validation checks manifest and cell references") {
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_world_package_validation";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root / "world");

    hbn::World source;
    source.commands().createWithId(hbn::PersistentId(10));
    source.endFrame();
    hbn::scene::SceneData sourceScene;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(source, {}, sourceScene, &error), error);
    std::vector<std::byte> sceneBytes;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(sourceScene, sceneBytes, &error), error);
    {
        std::ofstream output(root / "world" / "c00.hbns", std::ios::binary | std::ios::trunc);
        REQUIRE(output);
        output.write(reinterpret_cast<const char*>(sceneBytes.data()),
                     static_cast<std::streamsize>(sceneBytes.size()));
        REQUIRE(output);
    }

    const auto writeManifest = [&](std::string_view scene) {
        const std::string text =
            std::string(
                R"json({"schema":1,"name":"test","grid":[1,1],"cells":[{"slot":1,"id":"c00","scene":")json") +
            std::string(scene) + R"json("}]})json";
        std::ofstream output(root / "test.hbnworld", std::ios::binary | std::ios::trunc);
        REQUIRE(output);
        output.write(text.data(), static_cast<std::streamsize>(text.size()));
        REQUIRE(output);
    };

    writeManifest("world/c00.hbns");
    hbn::streaming::WorldPackageInfo info;
    REQUIRE_MESSAGE(hbn::streaming::validateWorldPackage(root, &info, &error), error);
    CHECK(info.cells == 1);
    CHECK(info.manifest.filename() == "test.hbnworld");

    std::filesystem::remove(root / "world" / "c00.hbns");
    CHECK_FALSE(hbn::streaming::validateWorldPackage(root, nullptr, &error));
    CHECK(error.find("scene is missing") != std::string::npos);

    std::filesystem::create_directories(root / "cooked" / "world");
    {
        std::ofstream output(root / "cooked" / "world" / "cell.prca",
                             std::ios::binary | std::ios::trunc);
        REQUIRE(output);
        output << "prca";
    }
    writeManifest("world/cell.prca");
    CHECK_MESSAGE(hbn::streaming::validateWorldPackage(root, &info, &error), error);

    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("world runtime streams a local world") {
    std::error_code fsError;
    const std::filesystem::path root = std::filesystem::temp_directory_path() / "hbn_world_runtime";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root / "world");

    hbn::World source;
    const hbn::PersistentId sourceId(10);
    source.commands().createWithId(sourceId);
    source.endFrame();
    hbn::scene::SceneData document;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(source, {}, document, &error), error);
    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(document, bytes, &error), error);
    {
        std::ofstream output(root / "world" / "c00.hbns", std::ios::binary | std::ios::trunc);
        REQUIRE(output);
        output.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
        REQUIRE(output);
    }
    const std::string hlod =
        R"json({"schema":1,"cell":"c00","clusters":[{"bounds":[0,0,0,100,100,100],"proxy":"bounds","lods":[{"maxDistance":2000}]}]})json";
    {
        std::ofstream output(root / "world" / "h00.hbnhlod", std::ios::binary | std::ios::trunc);
        REQUIRE(output);
        output.write(hlod.data(), static_cast<std::streamsize>(hlod.size()));
        REQUIRE(output);
    }
    const std::string manifest =
        R"json({"schema":1,"name":"runtime","grid":[1,1],"cellSize":100,"streaming":{"maxUnloadEntitiesPerUpdate":64},"cells":[{"slot":1,"id":"c00","scene":"world/c00.hbns","hlod":"world/h00.hbnhlod"}]})json";
    {
        std::ofstream output(root / "runtime.hbnworld", std::ios::binary | std::ios::trunc);
        REQUIRE(output);
        output.write(manifest.data(), static_cast<std::streamsize>(manifest.size()));
        REQUIRE(output);
    }

    hbn::streaming::WorldRuntime runtime;
    REQUIRE_MESSAGE(runtime.initialize(root / "runtime.hbnworld", nullptr, &error), error);
    CHECK(runtime.initialized());
    CHECK_FALSE(runtime.packaged());
    CHECK(runtime.manifest().cells.size() == 1);
    CHECK(runtime.hlodAssets().size() == 1);
    CHECK(runtime.service().config().maxUnloadEntitiesPerUpdate == 64);

    hbn::World world;
    const hbn::Vec3 camera{50.0f, 0.0f, 50.0f};
    REQUIRE_MESSAGE(runtime.update(world, camera, &error), error);
    world.endFrame();
    REQUIRE(runtime.hlodProxies().size() == 1);
    CHECK(runtime.hlodProxies().front().slot == 1);
    for (int frame = 0; frame < 20 && runtime.service().activeCellCount() == 0; ++frame) {
        REQUIRE_MESSAGE(runtime.update(world, camera, &error), error);
        world.endFrame();
    }
    CHECK(runtime.service().activeCellCount() == 1);
    CHECK(runtime.hlodProxies().empty());
    CHECK_FALSE(isNull(world.lookup(hbn::makeCellEntityId(1, 10))));

    REQUIRE_MESSAGE(runtime.shutdown(world, &error), error);
    world.endFrame();
    CHECK(runtime.service().activeCellCount() == 0);
    CHECK(isNull(world.lookup(hbn::makeCellEntityId(1, 10))));

    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("world runtime applies the manifest commit budget") {
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_world_runtime_budget";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root / "world");

    const auto writeCell = [&root](const char* name, const hbn::PersistentId id,
                                   std::string& error) {
        hbn::World source;
        source.commands().createWithId(id);
        source.endFrame();
        hbn::scene::SceneData document;
        if (!hbn::scene::SceneWriter::write(source, {}, document, &error)) {
            return false;
        }
        std::vector<std::byte> bytes;
        if (!hbn::scene::SceneWriter::encode(document, bytes, &error)) {
            return false;
        }
        std::ofstream output(root / "world" / name, std::ios::binary | std::ios::trunc);
        if (!output) {
            error = "could not open cell scene for writing";
            return false;
        }
        output.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
        return static_cast<bool>(output);
    };

    std::string error;
    REQUIRE_MESSAGE(writeCell("cell_1.hbns", hbn::PersistentId(10), error), error);
    REQUIRE_MESSAGE(writeCell("cell_2.hbns", hbn::PersistentId(20), error), error);

    const std::string manifest =
        R"json({"schema":1,"name":"budget","grid":[2,1],"cellSize":100,"streaming":{"loadRadius":2,"unloadRadius":3,"maxRequestsPerFrame":8,"maxInstancesPerFrame":1,"budgetMs":1000.0},"cells":[{"slot":1,"scene":"world/cell_1.hbns"},{"slot":2,"scene":"world/cell_2.hbns"}]})json";
    {
        std::ofstream output(root / "budget.hbnworld", std::ios::binary | std::ios::trunc);
        REQUIRE(output);
        output.write(manifest.data(), static_cast<std::streamsize>(manifest.size()));
        REQUIRE(output);
    }

    hbn::streaming::WorldRuntime runtime;
    REQUIRE_MESSAGE(runtime.initialize(root / "budget.hbnworld", nullptr, &error), error);
    CHECK_FALSE(runtime.packaged());

    hbn::World world;
    const hbn::Vec3 camera{50.0f, 0.0f, 50.0f};
    REQUIRE_MESSAGE(runtime.update(world, camera, &error), error);
    world.endFrame();
    CHECK(runtime.service().stats().lastCommittedEntities == 1);
    CHECK(runtime.service().stats().deferredCommits == 1);
    CHECK(runtime.service().stats().committingCells == 1);
    CHECK(runtime.service().stats().loadingCells == 1);
    CHECK(runtime.service().activeCellCount() == 0);

    REQUIRE_MESSAGE(runtime.update(world, camera, &error), error);
    world.endFrame();
    CHECK(runtime.service().stats().lastCommittedEntities == 1);
    CHECK(runtime.service().stats().deferredCommits == 1);
    CHECK(runtime.service().stats().loadingCells == 0);
    CHECK(runtime.service().activeCellCount() == 1);

    REQUIRE_MESSAGE(runtime.update(world, camera, &error), error);
    world.endFrame();
    CHECK(runtime.service().activeCellCount() == 2);

    REQUIRE_MESSAGE(runtime.shutdown(world, &error), error);
    world.endFrame();
    CHECK(runtime.service().activeCellCount() == 0);

    const std::string timeManifest =
        R"json({"schema":1,"name":"time_budget","grid":[2,1],"cellSize":100,"streaming":{"loadRadius":2,"unloadRadius":3,"maxRequestsPerFrame":8,"maxInstancesPerFrame":512,"budgetMs":0.000001},"cells":[{"slot":1,"scene":"world/cell_1.hbns"},{"slot":2,"scene":"world/cell_2.hbns"}]})json";
    {
        std::ofstream output(root / "time.hbnworld", std::ios::binary | std::ios::trunc);
        REQUIRE(output);
        output.write(timeManifest.data(), static_cast<std::streamsize>(timeManifest.size()));
        REQUIRE(output);
    }

    hbn::streaming::WorldRuntime timed;
    REQUIRE_MESSAGE(timed.initialize(root / "time.hbnworld", nullptr, &error), error);
    hbn::World timedWorld;
    REQUIRE_MESSAGE(timed.update(timedWorld, camera, &error), error);
    timedWorld.endFrame();
    CHECK(timed.service().stats().lastCommittedEntities == 1);
    CHECK(timed.service().stats().committingCells == 1);
    CHECK(timed.service().stats().loadingCells == 1);
    CHECK(timed.service().stats().deferredCommits == 0);
    REQUIRE_MESSAGE(timed.shutdown(timedWorld, &error), error);
    timedWorld.endFrame();

    const std::string capManifest =
        R"json({"schema":1,"name":"active_cap","grid":[2,1],"cellSize":100,"streaming":{"loadRadius":2,"unloadRadius":3,"maxRequestsPerFrame":8,"maxInstancesPerFrame":512,"maxActiveCells":1,"budgetMs":1000.0},"cells":[{"slot":1,"scene":"world/cell_1.hbns"},{"slot":2,"scene":"world/cell_2.hbns"}]})json";
    {
        std::ofstream output(root / "cap.hbnworld", std::ios::binary | std::ios::trunc);
        REQUIRE(output);
        output.write(capManifest.data(), static_cast<std::streamsize>(capManifest.size()));
        REQUIRE(output);
    }

    hbn::streaming::WorldRuntime capped;
    REQUIRE_MESSAGE(capped.initialize(root / "cap.hbnworld", nullptr, &error), error);
    hbn::World cappedWorld;
    REQUIRE_MESSAGE(capped.update(cappedWorld, camera, &error), error);
    cappedWorld.endFrame();
    REQUIRE_MESSAGE(capped.update(cappedWorld, camera, &error), error);
    cappedWorld.endFrame();
    CHECK(capped.service().activeCellCount() == 1);
    CHECK(capped.service().state(1) == hbn::streaming::CellState::Active);
    CHECK(capped.service().state(2) == hbn::streaming::CellState::Unloaded);
    CHECK_FALSE(isNull(cappedWorld.lookup(hbn::makeCellEntityId(1, 10))));
    CHECK(isNull(cappedWorld.lookup(hbn::makeCellEntityId(2, 20))));
    REQUIRE_MESSAGE(capped.shutdown(cappedWorld, &error), error);
    cappedWorld.endFrame();

    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("local cell source streams an unpackaged cell") {
    hbn::World source;
    const hbn::PersistentId sourceId = source.commands().create();
    source.endFrame();
    hbn::scene::SceneData sourceScene;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(source, {}, sourceScene, &error), error);
    std::vector<std::byte> sceneBytes;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(sourceScene, sceneBytes, &error), error);

    const std::filesystem::path directory =
        std::filesystem::temp_directory_path() / "hbn_streaming_local_cell_source";
    std::error_code fsError;
    std::filesystem::remove_all(directory, fsError);
    const std::filesystem::path scenePath = directory / "world" / "cell_1.hbns";
    std::filesystem::create_directories(scenePath.parent_path());
    {
        std::ofstream output(scenePath, std::ios::binary | std::ios::trunc);
        REQUIRE(output);
        output.write(reinterpret_cast<const char*>(sceneBytes.data()),
                     static_cast<std::streamsize>(sceneBytes.size()));
        REQUIRE(output);
    }

    hbn::streaming::WorldPartition partition;
    hbn::streaming::WorldPartitionConfig partitionConfig;
    partitionConfig.cellCountX = 1;
    partitionConfig.cellCountZ = 1;
    partitionConfig.cellSize = 64.0f;
    REQUIRE_MESSAGE(partition.configure(partitionConfig, &error), error);
    hbn::streaming::CellDesc cell;
    cell.coord = {0, 0};
    cell.slot = partition.slotFor(cell.coord);
    cell.id = "cell_1";
    cell.scene = "world/cell_1.hbns";
    REQUIRE_MESSAGE(partition.addCell(cell, &error), error);

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 32.0f;
    config.plan.unloadRadius = 64.0f;
    config.maxLoadsPerUpdate = 4;
    config.maxUnloadsPerUpdate = 4;
    config.maxPollsPerUpdate = 4;
    hbn::streaming::StreamingService service;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);
    hbn::streaming::LocalCellSceneSource sourceLoader(directory.string());

    hbn::World world;
    hbn::scene::SceneLoader sceneLoader;
    REQUIRE_MESSAGE(
        service.updateAsync(world, sceneLoader, hbn::Vec3{0.0f, 0.0f, 0.0f}, sourceLoader, &error),
        error);
    CHECK(service.state(1) == hbn::streaming::CellState::Committing);
    world.endFrame();
    REQUIRE_MESSAGE(
        service.updateAsync(world, sceneLoader, hbn::Vec3{0.0f, 0.0f, 0.0f}, sourceLoader, &error),
        error);
    CHECK(service.state(1) == hbn::streaming::CellState::Active);
    CHECK_FALSE(isNull(world.lookup(hbn::makeCellEntityId(1, sourceId.value))));
    CHECK(service.stats().loadedBytes == sceneBytes.size());

    REQUIRE_MESSAGE(service.unloadAll(world, &error), error);
    world.endFrame();
    CHECK(service.activeCellCount() == 0);
    CHECK(service.stats().loadedBytes == 0);
    std::filesystem::remove_all(directory, fsError);
}

TEST_CASE("world bake partitions roots and remaps references") {
    hbn::World source;
    const hbn::PersistentId rootA(10);
    const hbn::PersistentId childA(20);
    const hbn::PersistentId rootB(30);
    source.commands().createWithId(rootA);
    source.commands().createWithId(childA, rootA);
    source.commands().createWithId(rootB);
    source.endFrame();

    const auto setTransform = [&source](hbn::PersistentId id, hbn::Vec3 position) {
        hbn::LocalTransform transform;
        transform.position = position;
        source.registry().emplace<hbn::LocalTransform>(source.lookup(id), transform);
    };
    setTransform(rootA, hbn::Vec3{150.0f, 0.0f, 150.0f});
    setTransform(childA, hbn::Vec3{1000.0f, 0.0f, 1000.0f});
    setTransform(rootB, hbn::Vec3{50.0f, 0.0f, 50.0f});
    source.registry().emplace<hbn::Name>(source.lookup(rootA), hbn::Name{"RootA"});
    hbn::Joint joint;
    joint.connected = childA;
    source.registry().emplace<hbn::Joint>(source.lookup(rootA), joint);
    hbn::PlanarLight planarLight;
    planarLight.shape = hbn::PlanarLightShape::Freeform;
    planarLight.cookie.bytes[0] = 0x71;
    planarLight.shapePath = {{0.0f, 0.0f}, {1.0f, 0.0f}};
    planarLight.targetSortingLayers[0] = 8;
    planarLight.targetSortingLayerCount = 1;
    source.registry().emplace<hbn::PlanarLight>(source.lookup(rootA), planarLight);
    hbn::PlanarShadowCaster planarCaster;
    planarCaster.shapePath = {{0.0f, 0.0f}};
    planarCaster.alphaCutoff = 0.2f;
    source.registry().emplace<hbn::PlanarShadowCaster>(source.lookup(rootA), planarCaster);
    hbn::PlanarLightSettings planarSettings;
    planarSettings.styles[2].enabled = false;
    source.registry().emplace<hbn::PlanarLightSettings>(source.lookup(rootB), planarSettings);

    hbn::streaming::WorldBakeConfig config;
    config.partition.cellSize = 100.0f;
    config.partition.cellCountX = 4;
    config.partition.cellCountZ = 4;
    config.name = "baked";
    config.cellScenePrefix = "cells";

    hbn::streaming::WorldBakeResult result;
    std::string error;
    REQUIRE_MESSAGE(hbn::streaming::bakeWorldPartition(source, config, result, &error), error);
    CHECK(result.manifest.name == "baked");
    CHECK(result.manifest.gridX == 4);
    CHECK(result.manifest.gridZ == 4);
    REQUIRE(result.cells.size() == 2);
    CHECK(result.manifest.cells.size() == 2);

    const hbn::streaming::BakedCell* cellA = nullptr;
    for (const hbn::streaming::BakedCell& cell : result.cells) {
        if (cell.desc.slot == 6) {
            cellA = &cell;
        } else {
            CHECK(cell.desc.slot == 1);
        }
    }
    REQUIRE(cellA != nullptr);
    CHECK(cellA->desc.scene == "cells/cell_6");
    CHECK(cellA->stats.entities == 2);

    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(cellA->scene, bytes, &error), error);
    hbn::scene::SceneData decoded;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader::decode(bytes, decoded, &error), error);
    hbn::World target;
    hbn::scene::SceneLoader loader;
    hbn::scene::SceneLoadOptions options;
    options.cellSlot = 6;
    REQUIRE_MESSAGE(loader.instantiate(decoded, target, options, &error), error);

    const entt::entity targetRoot = target.lookup(hbn::makeCellEntityId(6, 1));
    const entt::entity targetChild = target.lookup(hbn::makeCellEntityId(6, 2));
    REQUIRE_FALSE(isNull(targetRoot));
    REQUIRE_FALSE(isNull(targetChild));
    CHECK(target.registry().get<hbn::Parent>(targetChild).value == targetRoot);
    CHECK(target.registry().get<hbn::Joint>(targetRoot).connected ==
          target.persistentId(targetChild));
    REQUIRE(target.registry().all_of<hbn::PlanarLight>(targetRoot));
    const hbn::PlanarLight& savedLight = target.registry().get<hbn::PlanarLight>(targetRoot);
    CHECK(savedLight.shape == hbn::PlanarLightShape::Freeform);
    CHECK(savedLight.cookie.bytes[0] == 0x71);
    REQUIRE(savedLight.shapePath.size() == 2);
    CHECK(savedLight.targetSortingLayerCount == 1);
    CHECK(savedLight.targetSortingLayers[0] == 8);
    REQUIRE(target.registry().all_of<hbn::PlanarShadowCaster>(targetRoot));
    CHECK(target.registry().get<hbn::PlanarShadowCaster>(targetRoot).alphaCutoff ==
          doctest::Approx(0.2f));

    hbn::streaming::WorldBakeResult repeated;
    REQUIRE_MESSAGE(hbn::streaming::bakeWorldPartition(source, config, repeated, &error), error);
    REQUIRE(repeated.cells.size() == result.cells.size());
    for (std::size_t index = 0; index < result.cells.size(); ++index) {
        CHECK(repeated.cells[index].desc.slot == result.cells[index].desc.slot);
        CHECK(repeated.cells[index].desc.scene == result.cells[index].desc.scene);
        std::vector<std::byte> firstBytes;
        std::vector<std::byte> secondBytes;
        REQUIRE_MESSAGE(
            hbn::scene::SceneWriter::encode(result.cells[index].scene, firstBytes, &error), error);
        REQUIRE_MESSAGE(
            hbn::scene::SceneWriter::encode(repeated.cells[index].scene, secondBytes, &error),
            error);
        CHECK(firstBytes == secondBytes);
    }

    joint.connected = rootB;
    source.registry().emplace_or_replace<hbn::Joint>(source.lookup(rootA), joint);
    hbn::streaming::WorldBakeResult crossed;
    REQUIRE_MESSAGE(hbn::streaming::bakeWorldPartition(source, config, crossed, &error), error);
    REQUIRE(crossed.cells.size() == 2);
    for (const hbn::streaming::WorldCellDesc& cell : crossed.manifest.cells) {
        CHECK(cell.alwaysLoaded);
    }

    hbn::World crossTarget;
    for (const hbn::streaming::BakedCell& baked : crossed.cells) {
        hbn::scene::SceneLoadOptions cellOptions;
        cellOptions.cellSlot = baked.desc.slot;
        REQUIRE_MESSAGE(loader.instantiate(baked.scene, crossTarget, cellOptions, &error), error);
    }
    const entt::entity crossRootA = crossTarget.lookup(hbn::makeCellEntityId(6, 1));
    const entt::entity crossRootB = crossTarget.lookup(hbn::makeCellEntityId(1, 1));
    REQUIRE_FALSE(isNull(crossRootA));
    REQUIRE_FALSE(isNull(crossRootB));
    CHECK(crossTarget.registry().get<hbn::Joint>(crossRootA).connected ==
          crossTarget.persistentId(crossRootB));
    REQUIRE(crossTarget.registry().all_of<hbn::PlanarLightSettings>(crossRootB));
    CHECK_FALSE(crossTarget.registry().get<hbn::PlanarLightSettings>(crossRootB).styles[2].enabled);

    config.crossCellReferences = hbn::streaming::CrossCellReferencePolicy::Error;
    hbn::streaming::WorldBakeResult strict;
    CHECK_FALSE(hbn::streaming::bakeWorldPartition(source, config, strict, &error));
    CHECK(error.find("cross-cell") != std::string::npos);
}

TEST_CASE("world bake is deterministic for 200 cells") {
    hbn::World source;
    std::vector<hbn::PersistentId> roots;
    roots.reserve(200);
    for (std::uint32_t index = 0; index < 200; ++index) {
        roots.push_back(source.commands().create());
    }
    source.endFrame();
    for (std::uint32_t index = 0; index < 200; ++index) {
        hbn::LocalTransform transform;
        transform.position = hbn::Vec3{static_cast<float>(index % 20U) * 100.0f + 50.0f, 0.0f,
                                       static_cast<float>(index / 20U) * 100.0f + 50.0f};
        source.registry().emplace<hbn::LocalTransform>(source.lookup(roots[index]), transform);
    }

    hbn::streaming::WorldBakeConfig config;
    config.partition.cellSize = 100.0f;
    config.partition.cellCountX = 20;
    config.partition.cellCountZ = 10;
    config.name = "deterministic";
    config.bakeHlod = true;

    std::string error;
    hbn::streaming::WorldBakeResult first;
    hbn::streaming::WorldBakeResult second;
    REQUIRE_MESSAGE(hbn::streaming::bakeWorldPartition(source, config, first, &error), error);
    REQUIRE_MESSAGE(hbn::streaming::bakeWorldPartition(source, config, second, &error), error);
    REQUIRE(first.cells.size() == 200);
    REQUIRE(second.cells.size() == first.cells.size());
    CHECK(hbn::streaming::serializeWorldManifest(first.manifest) ==
          hbn::streaming::serializeWorldManifest(second.manifest));

    for (std::size_t index = 0; index < first.cells.size(); ++index) {
        const hbn::streaming::BakedCell& lhs = first.cells[index];
        const hbn::streaming::BakedCell& rhs = second.cells[index];
        CHECK(lhs.desc.slot == rhs.desc.slot);
        CHECK(lhs.desc.scene == rhs.desc.scene);
        CHECK(lhs.hlodAddress == rhs.hlodAddress);
        std::vector<std::byte> lhsBytes;
        std::vector<std::byte> rhsBytes;
        REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(lhs.scene, lhsBytes, &error), error);
        REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(rhs.scene, rhsBytes, &error), error);
        CHECK(lhsBytes == rhsBytes);
        CHECK(hbn::streaming::serializeHlodAsset(lhs.hlod) ==
              hbn::streaming::serializeHlodAsset(rhs.hlod));
    }
}

TEST_CASE("world bake reports unassigned and oversized entities") {
    hbn::World source;
    const hbn::PersistentId rootA(10);
    const hbn::PersistentId rootB(20);
    const hbn::PersistentId outside(30);
    source.commands().createWithId(rootA);
    source.commands().createWithId(rootB);
    source.commands().createWithId(outside);
    source.endFrame();

    const auto setTransform = [&source](hbn::PersistentId id, hbn::Vec3 position) {
        hbn::LocalTransform transform;
        transform.position = position;
        source.registry().emplace<hbn::LocalTransform>(source.lookup(id), transform);
    };
    setTransform(rootA, hbn::Vec3{10.0f, 0.0f, 10.0f});
    setTransform(rootB, hbn::Vec3{20.0f, 0.0f, 20.0f});
    setTransform(outside, hbn::Vec3{-50.0f, 0.0f, -50.0f});

    hbn::streaming::WorldBakeConfig config;
    config.partition.cellSize = 100.0f;
    config.partition.cellCountX = 2;
    config.partition.cellCountZ = 2;
    config.unassignedCell = 2;
    config.maxEntitiesPerCell = 1;

    hbn::streaming::WorldBakeResult result;
    std::string error;
    REQUIRE_MESSAGE(hbn::streaming::bakeWorldPartition(source, config, result, &error), error);
    REQUIRE(result.cells.size() == 2);
    REQUIRE(result.issues.size() == 2);
    CHECK(result.issues[0].kind == hbn::streaming::WorldBakeIssueKind::OversizedCell);
    CHECK(result.issues[0].slot == 1);
    CHECK(result.issues[0].entityCount == 2);
    CHECK(result.issues[1].kind == hbn::streaming::WorldBakeIssueKind::UnassignedEntity);
    CHECK(result.issues[1].slot == 2);
    CHECK(result.issues[1].entity.value == 30u);
    CHECK_FALSE(result.issues[1].message.empty());

    hbn::streaming::WorldBakeConfig fallback = config;
    fallback.maxEntitiesPerCell = 0;
    fallback.streaming.maxInstancesPerFrame = 1;
    hbn::streaming::WorldBakeResult budgetResult;
    REQUIRE_MESSAGE(hbn::streaming::bakeWorldPartition(source, fallback, budgetResult, &error),
                    error);
    bool budgetIssue = false;
    for (const hbn::streaming::WorldBakeIssue& issue : budgetResult.issues) {
        if (issue.kind == hbn::streaming::WorldBakeIssueKind::OversizedCell) {
            budgetIssue = true;
            break;
        }
    }
    CHECK(budgetIssue);

    config.unassignedCell = 0;
    hbn::streaming::WorldBakeResult strict;
    CHECK_FALSE(hbn::streaming::bakeWorldPartition(source, config, strict, &error));
    CHECK(error.find("outside the partition grid") != std::string::npos);
}

TEST_CASE("streaming service loads and evicts cells") {
    const std::vector<std::byte> sceneBytes = encodeCellScene();
    REQUIRE_FALSE(sceneBytes.empty());
    const auto provider = [&sceneBytes](const hbn::streaming::CellDesc&, hbn::scene::SceneData& out,
                                        std::string* providerError) {
        return hbn::scene::SceneLoader::decode(sceneBytes, out, providerError);
    };

    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 8, 8);
    fillScenes(partition);

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 160.0f;
    config.plan.unloadRadius = 260.0f;
    config.maxLoadsPerUpdate = 64;
    config.maxUnloadsPerUpdate = 64;

    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);

    hbn::World world;
    hbn::scene::SceneLoader loader;
    const hbn::Vec3 start{50.0f, 0.0f, 50.0f};
    REQUIRE_MESSAGE(service.update(world, loader, start, provider, &error), error);
    const std::vector<std::uint16_t> firstSlots = partition.slotsWithin(start, 160.0f);
    REQUIRE_FALSE(firstSlots.empty());
    CHECK(service.activeCellCount() == firstSlots.size());
    world.endFrame();

    for (const std::uint16_t slot : firstSlots) {
        CHECK(service.state(slot) == hbn::streaming::CellState::Active);
        CHECK_FALSE(isNull(world.lookup(hbn::makeCellEntityId(slot, 10))));
    }
    const std::uint16_t firstSlot = firstSlots.front();
    CHECK_FALSE(isNull(world.lookup(hbn::makeCellEntityId(firstSlot, 10))));

    const hbn::Vec3 farCamera{750.0f, 0.0f, 750.0f};
    REQUIRE_MESSAGE(service.update(world, loader, farCamera, provider, &error), error);
    const std::vector<std::uint16_t> secondSlots = partition.slotsWithin(farCamera, 160.0f);
    REQUIRE_FALSE(secondSlots.empty());
    CHECK(service.activeCellCount() == secondSlots.size());
    world.endFrame();

    CHECK(isNull(world.lookup(hbn::makeCellEntityId(firstSlot, 10))));
    CHECK_FALSE(isNull(world.lookup(hbn::makeCellEntityId(secondSlots.front(), 10))));

    REQUIRE(service.unloadAll(world, &error));
    world.endFrame();
    CHECK(service.activeCellCount() == 0);
    CHECK(isNull(world.lookup(hbn::makeCellEntityId(secondSlots.front(), 10))));
}

TEST_CASE("streaming service keeps always-loaded cells resident") {
    const std::vector<std::byte> sceneBytes = encodeCellScene();
    REQUIRE_FALSE(sceneBytes.empty());
    const auto provider = [&sceneBytes](const hbn::streaming::CellDesc&, hbn::scene::SceneData& out,
                                        std::string* providerError) {
        return hbn::scene::SceneLoader::decode(sceneBytes, out, providerError);
    };

    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 4, 4);
    fillScenes(partition);
    REQUIRE(partition.find({0, 0}) != nullptr);
    partition.find({0, 0})->alwaysLoaded = true;

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 10.0f;
    config.plan.unloadRadius = 20.0f;
    config.maxLoadsPerUpdate = 16;
    config.maxUnloadsPerUpdate = 16;

    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);

    hbn::World world;
    hbn::scene::SceneLoader loader;
    REQUIRE_MESSAGE(
        service.update(world, loader, hbn::Vec3{1000.0f, 0.0f, 1000.0f}, provider, &error), error);
    CHECK(service.activeCellCount() == 1);
    CHECK(service.state(1) == hbn::streaming::CellState::Active);
    CHECK_FALSE(isNull(world.lookup(hbn::makeCellEntityId(1, 10))));
    world.endFrame();

    REQUIRE(service.unloadAll(world, &error));
    world.endFrame();
    CHECK(service.activeCellCount() == 0);
    CHECK(isNull(world.lookup(hbn::makeCellEntityId(1, 10))));
}

TEST_CASE("streaming service pins cells outside the load radius") {
    const std::vector<std::byte> sceneBytes = encodeCellScene();
    REQUIRE_FALSE(sceneBytes.empty());
    const auto provider = [&sceneBytes](const hbn::streaming::CellDesc&, hbn::scene::SceneData& out,
                                        std::string* providerError) {
        return hbn::scene::SceneLoader::decode(sceneBytes, out, providerError);
    };

    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 8, 8);
    fillScenes(partition);

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 10.0f;
    config.plan.unloadRadius = 20.0f;
    config.maxLoadsPerUpdate = 64;
    config.maxUnloadsPerUpdate = 64;

    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);
    const hbn::Vec3 farCamera{750.0f, 0.0f, 750.0f};
    const std::vector<std::uint16_t> farSlots =
        partition.slotsWithin(farCamera, config.plan.loadRadius);
    REQUIRE(farSlots.size() == 1);
    const std::uint16_t farSlot = farSlots.front();
    const std::uint16_t pinnedSlot = partition.slotFor({0, 0});
    REQUIRE(service.setPinned(pinnedSlot, true));
    CHECK(service.isPinned(pinnedSlot));
    CHECK(service.pinnedCellCount() == 1);
    CHECK_FALSE(service.setPinned(0, true));

    hbn::World world;
    hbn::scene::SceneLoader loader;
    REQUIRE_MESSAGE(service.update(world, loader, farCamera, provider, &error), error);
    CHECK(service.activeCellCount() == 2);
    CHECK(service.state(pinnedSlot) == hbn::streaming::CellState::Active);
    CHECK(service.state(farSlot) == hbn::streaming::CellState::Active);

    world.endFrame();
    REQUIRE_MESSAGE(service.update(world, loader, farCamera, provider, &error), error);
    CHECK(service.activeCellCount() == 2);

    REQUIRE(service.setPinned(pinnedSlot, false));
    CHECK_FALSE(service.isPinned(pinnedSlot));
    REQUIRE_MESSAGE(service.update(world, loader, farCamera, provider, &error), error);
    CHECK(service.activeCellCount() == 1);
    CHECK(service.state(pinnedSlot) == hbn::streaming::CellState::Unloaded);
    CHECK(service.state(farSlot) == hbn::streaming::CellState::Active);
}

TEST_CASE("streaming service force load and unload bypass distance") {
    const std::vector<std::byte> sceneBytes = encodeCellScene();
    REQUIRE_FALSE(sceneBytes.empty());
    const auto provider = [&sceneBytes](const hbn::streaming::CellDesc&, hbn::scene::SceneData& out,
                                        std::string* providerError) {
        return hbn::scene::SceneLoader::decode(sceneBytes, out, providerError);
    };

    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 8, 8);
    fillScenes(partition);

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 10.0f;
    config.plan.unloadRadius = 20.0f;
    config.maxLoadsPerUpdate = 64;
    config.maxUnloadsPerUpdate = 64;

    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);
    const hbn::Vec3 farCamera{750.0f, 0.0f, 750.0f};
    const std::vector<std::uint16_t> farSlots =
        partition.slotsWithin(farCamera, config.plan.loadRadius);
    REQUIRE(farSlots.size() == 1);
    const std::uint16_t farSlot = farSlots.front();
    const std::uint16_t nearSlot = partition.slotFor({0, 0});

    hbn::World world;
    hbn::scene::SceneLoader loader;
    REQUIRE_MESSAGE(service.update(world, loader, farCamera, provider, &error), error);
    CHECK(service.activeCellCount() == 1);

    CHECK_FALSE(service.forceLoad(0));
    CHECK_FALSE(service.forceUnload(0));
    REQUIRE(service.forceLoad(nearSlot));
    REQUIRE_MESSAGE(service.update(world, loader, farCamera, provider, &error), error);
    CHECK(service.activeCellCount() == 2);
    CHECK(service.state(nearSlot) == hbn::streaming::CellState::Active);

    REQUIRE_MESSAGE(service.update(world, loader, farCamera, provider, &error), error);
    CHECK(service.activeCellCount() == 1);
    CHECK(service.state(nearSlot) == hbn::streaming::CellState::Unloaded);

    REQUIRE(service.forceUnload(farSlot));
    REQUIRE_MESSAGE(service.update(world, loader, farCamera, provider, &error), error);
    CHECK(service.activeCellCount() == 0);
    CHECK(service.state(farSlot) == hbn::streaming::CellState::Unloaded);
    world.endFrame();

    REQUIRE_MESSAGE(service.update(world, loader, farCamera, provider, &error), error);
    CHECK(service.activeCellCount() == 1);
    CHECK(service.state(farSlot) == hbn::streaming::CellState::Active);
}

TEST_CASE("streaming service applies pins asynchronously") {
    const std::vector<std::byte> sceneBytes = encodeCellScene();
    REQUIRE_FALSE(sceneBytes.empty());
    FakeCellSource source(sceneBytes);
    source.readyAfter = 1;

    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 8, 8);
    fillScenes(partition);

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 10.0f;
    config.plan.unloadRadius = 20.0f;
    config.maxLoadsPerUpdate = 64;
    config.maxUnloadsPerUpdate = 64;
    config.maxPollsPerUpdate = 64;

    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);
    const hbn::Vec3 farCamera{750.0f, 0.0f, 750.0f};
    const std::uint16_t pinnedSlot = partition.slotFor({0, 0});
    REQUIRE(service.setPinned(pinnedSlot, true));

    hbn::World world;
    hbn::scene::SceneLoader loader;
    REQUIRE_MESSAGE(service.updateAsync(world, loader, farCamera, source, &error), error);
    CHECK(service.state(pinnedSlot) == hbn::streaming::CellState::Committing);
    world.endFrame();
    REQUIRE_MESSAGE(service.updateAsync(world, loader, farCamera, source, &error), error);
    CHECK(service.activeCellCount() == 2);
    CHECK(service.state(pinnedSlot) == hbn::streaming::CellState::Active);

    REQUIRE(service.setPinned(pinnedSlot, false));
    REQUIRE_MESSAGE(service.updateAsync(world, loader, farCamera, source, &error), error);
    CHECK(service.activeCellCount() == 1);
    CHECK(service.state(pinnedSlot) == hbn::streaming::CellState::Unloaded);
}

TEST_CASE("streaming service reports debug stats and last error") {
    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 2, 2);
    fillScenes(partition);

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 200.0f;
    config.plan.unloadRadius = 300.0f;
    config.maxLoadsPerUpdate = 4;
    config.maxUnloadsPerUpdate = 4;

    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);
    hbn::streaming::StreamingStats stats = service.stats();
    CHECK(stats.activeCells == 0);
    CHECK(stats.pinnedCells == 0);
    CHECK(stats.loadRequests == 0);

    REQUIRE(service.setPinned(1, true));
    CHECK(service.stats().pinnedCells == 1);
    REQUIRE(service.forceLoad(2));
    CHECK(service.stats().pendingForceLoads == 1);
    REQUIRE(service.forceUnload(2));
    CHECK(service.stats().pendingForceLoads == 0);
    CHECK(service.stats().pendingForceUnloads == 1);

    hbn::World world;
    hbn::scene::SceneLoader loader;
    const auto provider = [](const hbn::streaming::CellDesc&, hbn::scene::SceneData&,
                             std::string* providerError) {
        if (providerError != nullptr) {
            *providerError = "no scene";
        }
        return false;
    };
    CHECK_FALSE(service.update(world, loader, hbn::Vec3{50.0f, 0.0f, 50.0f}, provider, &error));
    stats = service.stats();
    CHECK(stats.failedCells == 1);
    CHECK(stats.loadRequests == 1);
    CHECK(stats.failures == 1);
    CHECK(service.lastError() == "no scene");
}

TEST_CASE("streaming service marks provider failures") {
    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 2, 2);
    fillScenes(partition);

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 200.0f;
    config.plan.unloadRadius = 300.0f;
    config.maxLoadsPerUpdate = 4;
    config.maxUnloadsPerUpdate = 4;

    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);

    hbn::World world;
    hbn::scene::SceneLoader loader;
    const auto provider = [](const hbn::streaming::CellDesc&, hbn::scene::SceneData&,
                             std::string* providerError) {
        if (providerError != nullptr) {
            *providerError = "no scene";
        }
        return false;
    };
    CHECK_FALSE(service.update(world, loader, hbn::Vec3{50.0f, 0.0f, 50.0f}, provider, &error));
    CHECK(error.find("provider failed") != std::string::npos);
    CHECK(service.state(1) == hbn::streaming::CellState::Failed);
    CHECK(service.activeCellCount() == 0);
}

TEST_CASE("streaming service polls an async cell source") {
    const std::vector<std::byte> sceneBytes = encodeCellScene();
    REQUIRE_FALSE(sceneBytes.empty());
    FakeCellSource source(sceneBytes);
    source.readyAfter = 2;

    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 8, 8);
    fillScenes(partition);

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 160.0f;
    config.plan.unloadRadius = 260.0f;
    config.maxLoadsPerUpdate = 64;
    config.maxUnloadsPerUpdate = 64;
    config.maxPollsPerUpdate = 64;

    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);

    hbn::World world;
    hbn::scene::SceneLoader loader;
    const hbn::Vec3 start{50.0f, 0.0f, 50.0f};
    REQUIRE_MESSAGE(service.updateAsync(world, loader, start, source, &error), error);
    CHECK(service.activeCellCount() == 0);
    CHECK_FALSE(source.requests_.empty());

    REQUIRE_MESSAGE(service.updateAsync(world, loader, start, source, &error), error);
    const std::vector<std::uint16_t> firstSlots = partition.slotsWithin(start, 160.0f);
    REQUIRE_FALSE(firstSlots.empty());
    const std::uint16_t firstSlot = firstSlots.front();
    CHECK(service.state(firstSlot) == hbn::streaming::CellState::Committing);
    CHECK(service.activeCellCount() == 0);
    CHECK(isNull(world.lookup(hbn::makeCellEntityId(firstSlot, 10))));

    world.endFrame();
    REQUIRE_MESSAGE(service.updateAsync(world, loader, start, source, &error), error);
    CHECK(service.state(firstSlot) == hbn::streaming::CellState::Active);
    CHECK(service.activeCellCount() == firstSlots.size());
    CHECK_FALSE(isNull(world.lookup(hbn::makeCellEntityId(firstSlot, 10))));

    const hbn::Vec3 farCamera{750.0f, 0.0f, 750.0f};
    const std::vector<std::uint16_t> secondSlots = partition.slotsWithin(farCamera, 160.0f);
    REQUIRE_FALSE(secondSlots.empty());
    REQUIRE_MESSAGE(service.updateAsync(world, loader, farCamera, source, &error), error);
    CHECK(service.activeCellCount() == 0);
    CHECK_FALSE(source.released_.empty());
    world.endFrame();
    CHECK(isNull(world.lookup(hbn::makeCellEntityId(firstSlot, 10))));

    REQUIRE_MESSAGE(service.updateAsync(world, loader, farCamera, source, &error), error);
    CHECK(service.state(secondSlots.front()) == hbn::streaming::CellState::Committing);
    CHECK(service.activeCellCount() == 0);
    world.endFrame();
    REQUIRE_MESSAGE(service.updateAsync(world, loader, farCamera, source, &error), error);
    CHECK(service.activeCellCount() == secondSlots.size());
    CHECK_FALSE(isNull(world.lookup(hbn::makeCellEntityId(secondSlots.front(), 10))));
}

#endif

#if defined(HBN_STREAMING_TEST_HAS_PACK)

namespace {

std::string ToUtf8(const std::filesystem::path& path) {
    const std::u8string value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

parcel::core::AssetGuid GuidFrom(std::string_view name) {
    const parcel::core::Hash256 hash =
        parcel::core::Sha256("hbn.streaming.test:" + std::string(name));
    std::array<std::byte, 16> bytes{};
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        bytes[index] = static_cast<std::byte>(hash.bytes[index]);
    }
    return parcel::core::Guid128::FromBytes(std::span<const std::byte, 16>(bytes));
}

void WriteFile(const std::filesystem::path& path, std::span<const std::byte> data) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary);
    REQUIRE(file);
    file.write(reinterpret_cast<const char*>(data.data()),
               static_cast<std::streamsize>(data.size()));
    REQUIRE(file);
}

} // namespace

TEST_CASE("streaming service emits cell lifecycle events") {
    const std::vector<std::byte> sceneBytes = encodeCellScene();
    REQUIRE_FALSE(sceneBytes.empty());
    FakeCellSource source(sceneBytes);

    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 1, 1);
    fillScenes(partition);

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 200.0f;
    config.plan.unloadRadius = 300.0f;
    config.maxLoadsPerUpdate = 4;
    config.maxUnloadsPerUpdate = 4;
    config.maxPollsPerUpdate = 4;

    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);

    hbn::World world;
    hbn::scene::SceneLoader loader;
    StreamingEventRecorder recorder;
    world.events()
        .sink<hbn::streaming::CellLoadStarted>()
        .connect<&StreamingEventRecorder::onStarted>(recorder);
    world.events().sink<hbn::streaming::CellLoaded>().connect<&StreamingEventRecorder::onLoaded>(
        recorder);
    world.events()
        .sink<hbn::streaming::CellUnloaded>()
        .connect<&StreamingEventRecorder::onUnloaded>(recorder);
    world.events().sink<hbn::streaming::CellFailed>().connect<&StreamingEventRecorder::onFailed>(
        recorder);

    REQUIRE_MESSAGE(
        service.updateAsync(world, loader, hbn::Vec3{50.0f, 0.0f, 50.0f}, source, &error), error);
    world.endFrame();
    CHECK(recorder.started == 1);
    CHECK(recorder.loaded == 0);

    REQUIRE_MESSAGE(
        service.updateAsync(world, loader, hbn::Vec3{50.0f, 0.0f, 50.0f}, source, &error), error);
    world.endFrame();
    CHECK(recorder.loaded == 1);
    CHECK(recorder.entities.size() == 1);
    CHECK(service.activeCellCount() == 1);

    REQUIRE_MESSAGE(
        service.updateAsync(world, loader, hbn::Vec3{1000.0f, 0.0f, 1000.0f}, source, &error),
        error);
    world.endFrame();
    CHECK(recorder.unloaded == 1);
    CHECK(service.activeCellCount() == 0);
    CHECK(recorder.failed == 0);
}

TEST_CASE("streaming service budgets committed entities per update") {
    const std::vector<std::byte> sceneBytes = encodeCellScene(2);
    REQUIRE_FALSE(sceneBytes.empty());
    FakeCellSource source(sceneBytes);

    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 2, 1);
    fillScenes(partition);

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 1000.0f;
    config.plan.unloadRadius = 1100.0f;
    config.maxLoadsPerUpdate = 4;
    config.maxUnloadsPerUpdate = 4;
    config.maxPollsPerUpdate = 4;
    config.maxCommitEntitiesPerUpdate = 2;

    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);

    hbn::World world;
    hbn::scene::SceneLoader loader;
    const hbn::Vec3 camera{50.0f, 0.0f, 50.0f};

    REQUIRE_MESSAGE(service.updateAsync(world, loader, camera, source, &error), error);
    world.endFrame();
    CHECK(service.stats().lastCommittedEntities == 2);
    CHECK(service.stats().deferredCommits == 1);
    CHECK(service.stats().committingCells == 1);
    CHECK(service.stats().loadingCells == 1);
    CHECK(service.activeCellCount() == 0);

    REQUIRE_MESSAGE(service.updateAsync(world, loader, camera, source, &error), error);
    world.endFrame();
    CHECK(service.stats().lastCommittedEntities == 2);
    CHECK(service.stats().deferredCommits == 1);
    CHECK(service.stats().loadingCells == 0);
    CHECK(service.activeCellCount() == 1);

    REQUIRE_MESSAGE(service.updateAsync(world, loader, camera, source, &error), error);
    world.endFrame();
    CHECK(service.activeCellCount() == 2);
}

TEST_CASE("streaming service always commits one oversized cell") {
    const std::vector<std::byte> sceneBytes = encodeCellScene(3);
    REQUIRE_FALSE(sceneBytes.empty());
    FakeCellSource source(sceneBytes);

    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 1, 1);
    fillScenes(partition);

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 1000.0f;
    config.plan.unloadRadius = 1100.0f;
    config.maxLoadsPerUpdate = 1;
    config.maxUnloadsPerUpdate = 1;
    config.maxPollsPerUpdate = 1;
    config.maxCommitEntitiesPerUpdate = 1;

    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);

    hbn::World world;
    hbn::scene::SceneLoader loader;
    const hbn::Vec3 camera{50.0f, 0.0f, 50.0f};

    REQUIRE_MESSAGE(service.updateAsync(world, loader, camera, source, &error), error);
    world.endFrame();
    CHECK(service.stats().lastCommittedEntities == 3);
    CHECK(service.stats().deferredCommits == 0);
    CHECK(service.stats().committingCells == 1);
    CHECK(service.stats().oversizedCommits == 1);

    REQUIRE_MESSAGE(service.updateAsync(world, loader, camera, source, &error), error);
    world.endFrame();
    CHECK(service.activeCellCount() == 1);
    CHECK(service.stats().oversizedCommits == 1);
}

TEST_CASE("streaming service keeps cell ids stable across reload") {
    const std::vector<std::byte> sceneBytes = encodeCellScene(2);
    REQUIRE_FALSE(sceneBytes.empty());
    FakeCellSource source(sceneBytes);

    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 2, 1);
    fillScenes(partition);

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 30.0f;
    config.plan.unloadRadius = 40.0f;
    config.maxLoadsPerUpdate = 1;
    config.maxUnloadsPerUpdate = 1;
    config.maxPollsPerUpdate = 1;
    config.maxCommitEntitiesPerUpdate = 8;

    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);

    hbn::World world;
    hbn::scene::SceneLoader loader;
    const hbn::Vec3 first{50.0f, 0.0f, 50.0f};
    REQUIRE_MESSAGE(service.updateAsync(world, loader, first, source, &error), error);
    world.endFrame();
    REQUIRE_MESSAGE(service.updateAsync(world, loader, first, source, &error), error);
    world.endFrame();
    CHECK(service.state(1) == hbn::streaming::CellState::Active);
    REQUIRE_FALSE(isNull(world.lookup(hbn::makeCellEntityId(1, 10))));
    REQUIRE_FALSE(isNull(world.lookup(hbn::makeCellEntityId(1, 11))));

    const hbn::Vec3 second{150.0f, 0.0f, 50.0f};
    REQUIRE_MESSAGE(service.updateAsync(world, loader, second, source, &error), error);
    world.endFrame();
    REQUIRE_MESSAGE(service.updateAsync(world, loader, second, source, &error), error);
    world.endFrame();
    CHECK(service.state(1) == hbn::streaming::CellState::Unloaded);
    CHECK(isNull(world.lookup(hbn::makeCellEntityId(1, 10))));
    CHECK(service.activeCellCount() == 1);

    REQUIRE_MESSAGE(service.updateAsync(world, loader, first, source, &error), error);
    world.endFrame();
    REQUIRE_MESSAGE(service.updateAsync(world, loader, first, source, &error), error);
    world.endFrame();
    CHECK(service.state(1) == hbn::streaming::CellState::Active);
    CHECK_FALSE(isNull(world.lookup(hbn::makeCellEntityId(1, 10))));
    CHECK_FALSE(isNull(world.lookup(hbn::makeCellEntityId(1, 11))));
    CHECK(world.registry().view<hbn::PersistentId>().size() == 2);

    REQUIRE_MESSAGE(service.unloadAll(world, &error), error);
    world.endFrame();
    CHECK(service.activeCellCount() == 0);
    CHECK(world.registry().view<hbn::PersistentId>().size() == 0);
}

TEST_CASE("streaming service reloads a cell without id or entity leaks") {
    const std::vector<std::byte> sceneBytes = encodeCellScene(2);
    REQUIRE_FALSE(sceneBytes.empty());
    FakeCellSource source(sceneBytes);

    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 1, 1);
    fillScenes(partition);

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 30.0f;
    config.plan.unloadRadius = 40.0f;
    config.maxLoadsPerUpdate = 1;
    config.maxUnloadsPerUpdate = 1;
    config.maxPollsPerUpdate = 1;
    config.maxCommitEntitiesPerUpdate = 8;

    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);

    hbn::World world;
    hbn::scene::SceneLoader loader;
    const hbn::Vec3 nearCamera{50.0f, 0.0f, 50.0f};
    const hbn::Vec3 farCamera{1000.0f, 0.0f, 1000.0f};
    for (int cycle = 0; cycle < 1000; ++cycle) {
        REQUIRE_MESSAGE(service.updateAsync(world, loader, nearCamera, source, &error), error);
        world.endFrame();
        REQUIRE_MESSAGE(service.updateAsync(world, loader, nearCamera, source, &error), error);
        world.endFrame();
        REQUIRE(service.activeCellCount() == 1);
        REQUIRE_FALSE(isNull(world.lookup(hbn::makeCellEntityId(1, 10))));
        REQUIRE_FALSE(isNull(world.lookup(hbn::makeCellEntityId(1, 11))));

        REQUIRE_MESSAGE(service.updateAsync(world, loader, farCamera, source, &error), error);
        world.endFrame();
        REQUIRE(service.activeCellCount() == 0);
        REQUIRE(world.registry().view<hbn::PersistentId>().size() == 0);
    }
    CHECK(service.stats().loadRequests == 1000);
    CHECK(service.stats().unloads == 1000);
}

TEST_CASE("streaming service drops a queued commit when unloaded before flush") {
    const std::vector<std::byte> sceneBytes = encodeCellScene(2);
    REQUIRE_FALSE(sceneBytes.empty());
    FakeCellSource source(sceneBytes);

    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 1, 1);
    fillScenes(partition);

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 30.0f;
    config.plan.unloadRadius = 40.0f;
    config.maxLoadsPerUpdate = 1;
    config.maxUnloadsPerUpdate = 1;
    config.maxPollsPerUpdate = 1;
    config.maxCommitEntitiesPerUpdate = 8;

    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);

    hbn::World world;
    hbn::scene::SceneLoader loader;
    const hbn::Vec3 camera{50.0f, 0.0f, 50.0f};
    REQUIRE_MESSAGE(service.updateAsync(world, loader, camera, source, &error), error);
    CHECK(service.state(1) == hbn::streaming::CellState::Committing);
    CHECK(isNull(world.lookup(hbn::makeCellEntityId(1, 10))));

    REQUIRE_MESSAGE(
        service.updateAsync(world, loader, hbn::Vec3{1000.0f, 0.0f, 1000.0f}, source, &error),
        error);
    CHECK(service.state(1) == hbn::streaming::CellState::Unloaded);
    world.endFrame();
    CHECK(service.activeCellCount() == 0);
    CHECK(service.stats().unloads == 1);
    CHECK(world.registry().view<hbn::PersistentId>().size() == 0);
}

TEST_CASE("streaming service stops committing at the time budget") {
    const std::vector<std::byte> sceneBytes = encodeCellScene(5);
    REQUIRE_FALSE(sceneBytes.empty());
    FakeCellSource source(sceneBytes);

    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 2, 1);
    fillScenes(partition);

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 1000.0f;
    config.plan.unloadRadius = 1100.0f;
    config.maxLoadsPerUpdate = 4;
    config.maxUnloadsPerUpdate = 4;
    config.maxPollsPerUpdate = 4;
    config.maxCommitMsPerUpdate = 0.000001;

    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);

    hbn::World world;
    hbn::scene::SceneLoader loader;
    const hbn::Vec3 camera{50.0f, 0.0f, 50.0f};

    REQUIRE_MESSAGE(service.updateAsync(world, loader, camera, source, &error), error);
    world.endFrame();
    CHECK(service.stats().lastCommittedEntities > 0);
    CHECK(service.stats().lastCommittedEntities < 5);
    CHECK(service.stats().committingCells == 0);
    CHECK(service.stats().loadingCells == 2);
    CHECK(service.stats().lastCommitMs > 0.0);
    CHECK(service.stats().maxCommitMs >= service.stats().lastCommitMs);
    CHECK(world.registry().view<hbn::PersistentId>().size() ==
          service.stats().lastCommittedEntities);

    int updates = 1;
    while (service.activeCellCount() < 2 && updates < 40) {
        REQUIRE_MESSAGE(service.updateAsync(world, loader, camera, source, &error), error);
        world.endFrame();
        ++updates;
    }
    CHECK(service.activeCellCount() == 2);
    CHECK(service.stats().deferredCommits > 0);
}

TEST_CASE("streaming service splits one cell across updates") {
    const std::vector<std::byte> sceneBytes = encodeCellScene(5);
    REQUIRE_FALSE(sceneBytes.empty());
    FakeCellSource source(sceneBytes);

    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 1, 1);
    fillScenes(partition);

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 1000.0f;
    config.plan.unloadRadius = 1100.0f;
    config.maxLoadsPerUpdate = 1;
    config.maxUnloadsPerUpdate = 1;
    config.maxPollsPerUpdate = 1;
    config.maxCommitEntitiesPerUpdate = 2;
    config.maxCommitMsPerUpdate = 1000.0;

    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);

    hbn::World world;
    hbn::scene::SceneLoader loader;
    const hbn::Vec3 camera{50.0f, 0.0f, 50.0f};
    REQUIRE_MESSAGE(service.updateAsync(world, loader, camera, source, &error), error);
    world.endFrame();
    CHECK(service.stats().lastCommittedEntities == 2);
    CHECK(service.stats().loadingCells == 1);
    CHECK(service.stats().committingCells == 0);
    CHECK(service.stats().oversizedCommits == 1);
    CHECK(world.registry().view<hbn::PersistentId>().size() == 2);

    REQUIRE_MESSAGE(service.updateAsync(world, loader, camera, source, &error), error);
    world.endFrame();
    CHECK(service.stats().lastCommittedEntities == 2);
    CHECK(service.stats().loadingCells == 1);
    CHECK(world.registry().view<hbn::PersistentId>().size() == 4);

    REQUIRE_MESSAGE(service.updateAsync(world, loader, camera, source, &error), error);
    world.endFrame();
    CHECK(service.stats().lastCommittedEntities == 1);
    CHECK(service.stats().loadingCells == 0);
    CHECK(service.stats().committingCells == 1);
    CHECK(world.registry().view<hbn::PersistentId>().size() == 5);

    REQUIRE_MESSAGE(service.updateAsync(world, loader, camera, source, &error), error);
    world.endFrame();
    CHECK(service.activeCellCount() == 1);
    CHECK(service.state(1) == hbn::streaming::CellState::Active);
    for (std::uint64_t id = 10; id < 15; ++id) {
        CHECK_FALSE(isNull(world.lookup(hbn::makeCellEntityId(1, id))));
    }
    CHECK(world.registry().view<hbn::PersistentId>().size() == 5);
}

TEST_CASE("streaming service finalizes hierarchy across commit slices") {
    const std::vector<std::byte> sceneBytes = encodeHierarchyCellScene();
    REQUIRE_FALSE(sceneBytes.empty());
    FakeCellSource source(sceneBytes);

    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 1, 1);
    fillScenes(partition);

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 1000.0f;
    config.plan.unloadRadius = 1100.0f;
    config.maxLoadsPerUpdate = 1;
    config.maxUnloadsPerUpdate = 1;
    config.maxPollsPerUpdate = 1;
    config.maxCommitEntitiesPerUpdate = 1;
    config.maxCommitMsPerUpdate = 1000.0;

    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);

    hbn::World world;
    hbn::scene::SceneLoader loader;
    const hbn::Vec3 camera{50.0f, 0.0f, 50.0f};
    REQUIRE_MESSAGE(service.updateAsync(world, loader, camera, source, &error), error);
    world.endFrame();
    CHECK(service.state(1) == hbn::streaming::CellState::Loading);
    CHECK(world.registry().view<hbn::PersistentId>().size() == 1);
    CHECK_FALSE(isNull(world.lookup(hbn::makeCellEntityId(1, 10))));
    CHECK(isNull(world.lookup(hbn::makeCellEntityId(1, 12))));

    REQUIRE_MESSAGE(service.updateAsync(world, loader, camera, source, &error), error);
    world.endFrame();
    CHECK(world.registry().view<hbn::PersistentId>().size() == 2);
    CHECK(service.state(1) == hbn::streaming::CellState::Loading);

    REQUIRE_MESSAGE(service.updateAsync(world, loader, camera, source, &error), error);
    world.endFrame();
    CHECK(world.registry().view<hbn::PersistentId>().size() == 3);
    CHECK(service.state(1) == hbn::streaming::CellState::Committing);

    REQUIRE_MESSAGE(service.updateAsync(world, loader, camera, source, &error), error);
    world.endFrame();
    CHECK(service.state(1) == hbn::streaming::CellState::Active);

    const entt::entity entity10 = world.lookup(hbn::makeCellEntityId(1, 10));
    const entt::entity entity11 = world.lookup(hbn::makeCellEntityId(1, 11));
    const entt::entity entity12 = world.lookup(hbn::makeCellEntityId(1, 12));
    REQUIRE_FALSE(isNull(entity10));
    REQUIRE_FALSE(isNull(entity11));
    REQUIRE_FALSE(isNull(entity12));
    const auto* parent10 = world.registry().try_get<hbn::Parent>(entity10);
    const auto* parent11 = world.registry().try_get<hbn::Parent>(entity11);
    REQUIRE(parent10 != nullptr);
    REQUIRE(parent11 != nullptr);
    CHECK(parent10->value == entity12);
    CHECK(parent11->value == entity10);
    const auto* children10 = world.registry().try_get<hbn::Children>(entity10);
    const auto* children12 = world.registry().try_get<hbn::Children>(entity12);
    REQUIRE(children10 != nullptr);
    REQUIRE(children12 != nullptr);
    REQUIRE(children10->value.size() == 1);
    REQUIRE(children12->value.size() == 1);
    CHECK(children10->value.front() == entity11);
    CHECK(children12->value.front() == entity10);
}

TEST_CASE("streaming service slices unload destroys across updates") {
    const std::vector<std::byte> sceneBytes = encodeCellScene(10);
    REQUIRE_FALSE(sceneBytes.empty());
    FakeCellSource source(sceneBytes);
    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 1, 1);
    fillScenes(partition);
    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 30.0f;
    config.plan.unloadRadius = 40.0f;
    config.maxLoadsPerUpdate = 1;
    config.maxUnloadsPerUpdate = 1;
    config.maxPollsPerUpdate = 1;
    config.maxCommitEntitiesPerUpdate = 10;
    config.maxUnloadEntitiesPerUpdate = 4;
    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);
    hbn::World world;
    hbn::scene::SceneLoader loader;
    const hbn::Vec3 nearCamera{50.0f, 0.0f, 50.0f};
    for (int attempt = 0; attempt < 4 && service.state(1) != hbn::streaming::CellState::Active;
         ++attempt) {
        REQUIRE_MESSAGE(service.updateAsync(world, loader, nearCamera, source, &error), error);
        world.endFrame();
    }
    REQUIRE(service.state(1) == hbn::streaming::CellState::Active);
    REQUIRE(world.registry().view<hbn::PersistentId>().size() == 10);
    const hbn::Vec3 farCamera{150.0f, 0.0f, 50.0f};
    REQUIRE_MESSAGE(service.updateAsync(world, loader, farCamera, source, &error), error);
    world.endFrame();
    CHECK(service.state(1) == hbn::streaming::CellState::Evicting);
    CHECK(world.registry().view<hbn::PersistentId>().size() == 6);
    CHECK(service.stats().evictingCells == 1);
    CHECK(service.stats().pendingUnloadEntities == 6);
    REQUIRE_MESSAGE(service.updateAsync(world, loader, farCamera, source, &error), error);
    world.endFrame();
    CHECK(service.state(1) == hbn::streaming::CellState::Evicting);
    CHECK(world.registry().view<hbn::PersistentId>().size() == 2);
    CHECK(service.stats().pendingUnloadEntities == 2);
    REQUIRE_MESSAGE(service.updateAsync(world, loader, farCamera, source, &error), error);
    world.endFrame();
    CHECK(service.state(1) == hbn::streaming::CellState::Unloaded);
    CHECK(world.registry().view<hbn::PersistentId>().size() == 0);
    CHECK(service.stats().pendingUnloadEntities == 0);
    CHECK(service.stats().unloads == 1);
}

TEST_CASE("streaming service unloads a cell mid-slice") {
    const std::vector<std::byte> sceneBytes = encodeCellScene(5);
    REQUIRE_FALSE(sceneBytes.empty());
    FakeCellSource source(sceneBytes);

    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 1, 1);
    fillScenes(partition);

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 30.0f;
    config.plan.unloadRadius = 40.0f;
    config.maxLoadsPerUpdate = 1;
    config.maxUnloadsPerUpdate = 1;
    config.maxPollsPerUpdate = 1;
    config.maxCommitEntitiesPerUpdate = 2;
    config.maxCommitMsPerUpdate = 1000.0;

    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);

    hbn::World world;
    hbn::scene::SceneLoader loader;
    REQUIRE_MESSAGE(
        service.updateAsync(world, loader, hbn::Vec3{50.0f, 0.0f, 50.0f}, source, &error), error);
    world.endFrame();
    CHECK(service.state(1) == hbn::streaming::CellState::Loading);
    CHECK(world.registry().view<hbn::PersistentId>().size() == 2);

    REQUIRE_MESSAGE(
        service.updateAsync(world, loader, hbn::Vec3{1000.0f, 0.0f, 1000.0f}, source, &error),
        error);
    world.endFrame();
    CHECK(service.state(1) == hbn::streaming::CellState::Unloaded);
    CHECK(service.stats().loadingCells == 0);
    CHECK(service.stats().unloads == 1);
    CHECK(world.registry().view<hbn::PersistentId>().size() == 0);
}

TEST_CASE("streaming service caps resident cells by distance") {
    const std::vector<std::byte> sceneBytes = encodeCellScene();
    REQUIRE_FALSE(sceneBytes.empty());
    FakeCellSource source(sceneBytes);

    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 3, 3);
    fillScenes(partition);

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 1000.0f;
    config.plan.unloadRadius = 1100.0f;
    config.maxLoadsPerUpdate = 9;
    config.maxUnloadsPerUpdate = 9;
    config.maxPollsPerUpdate = 9;
    config.maxActiveCells = 2;

    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);

    hbn::World world;
    hbn::scene::SceneLoader loader;
    const hbn::Vec3 center{150.0f, 0.0f, 150.0f};
    REQUIRE_MESSAGE(service.updateAsync(world, loader, center, source, &error), error);
    world.endFrame();
    CHECK(service.stats().committingCells == 2);
    CHECK(service.stats().loadingCells == 0);
    CHECK(service.stats().residentCells == 2);

    REQUIRE_MESSAGE(service.updateAsync(world, loader, center, source, &error), error);
    world.endFrame();
    CHECK(service.activeCellCount() == 2);
    CHECK(service.state(5) == hbn::streaming::CellState::Active);
    CHECK(service.state(2) == hbn::streaming::CellState::Active);
    CHECK(service.state(4) == hbn::streaming::CellState::Unloaded);
    CHECK(service.state(6) == hbn::streaming::CellState::Unloaded);
    CHECK(service.state(8) == hbn::streaming::CellState::Unloaded);

    const hbn::Vec3 corner{250.0f, 0.0f, 250.0f};
    REQUIRE_MESSAGE(service.updateAsync(world, loader, corner, source, &error), error);
    world.endFrame();
    REQUIRE_MESSAGE(service.updateAsync(world, loader, corner, source, &error), error);
    world.endFrame();
    CHECK(service.activeCellCount() == 2);
    CHECK(service.state(9) == hbn::streaming::CellState::Active);
    CHECK(service.state(6) == hbn::streaming::CellState::Active);
    CHECK(service.state(5) == hbn::streaming::CellState::Unloaded);
    CHECK(service.state(2) == hbn::streaming::CellState::Unloaded);
    CHECK(world.registry().view<hbn::PersistentId>().size() == 2);
}

TEST_CASE("streaming service always loads mandatory cells beyond the cap") {
    const std::vector<std::byte> sceneBytes = encodeCellScene();
    REQUIRE_FALSE(sceneBytes.empty());
    FakeCellSource source(sceneBytes);

    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 3, 3);
    for (const hbn::streaming::CellDesc& cell : partition.cells()) {
        hbn::streaming::CellDesc desc = cell;
        desc.scene = "cell.scene";
        desc.alwaysLoaded = cell.slot == 8 || cell.slot == 9;
        REQUIRE(partition.addCell(std::move(desc)));
    }

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 1000.0f;
    config.plan.unloadRadius = 1100.0f;
    config.maxLoadsPerUpdate = 9;
    config.maxUnloadsPerUpdate = 9;
    config.maxPollsPerUpdate = 9;
    config.maxActiveCells = 1;

    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);

    hbn::World world;
    hbn::scene::SceneLoader loader;
    const hbn::Vec3 center{150.0f, 0.0f, 150.0f};
    REQUIRE_MESSAGE(service.updateAsync(world, loader, center, source, &error), error);
    world.endFrame();
    REQUIRE_MESSAGE(service.updateAsync(world, loader, center, source, &error), error);
    world.endFrame();
    CHECK(service.activeCellCount() == 2);
    CHECK(service.state(8) == hbn::streaming::CellState::Active);
    CHECK(service.state(9) == hbn::streaming::CellState::Active);
    CHECK(service.state(5) == hbn::streaming::CellState::Unloaded);
    CHECK(world.registry().view<hbn::PersistentId>().size() == 2);
}

TEST_CASE("streaming service runs registered cell content providers") {
    const std::vector<std::byte> sceneBytes = encodeCellScene();
    REQUIRE_FALSE(sceneBytes.empty());
    FakeCellSource source(sceneBytes);

    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 1, 1);
    fillScenes(partition);

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 200.0f;
    config.plan.unloadRadius = 300.0f;
    config.maxLoadsPerUpdate = 4;
    config.maxUnloadsPerUpdate = 4;
    config.maxPollsPerUpdate = 4;

    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);
    TestContentProvider provider;
    REQUIRE(service.registerProvider("test", &provider));
    CHECK_FALSE(service.registerProvider("test", &provider));

    hbn::World world;
    hbn::scene::SceneLoader loader;
    REQUIRE_MESSAGE(
        service.updateAsync(world, loader, hbn::Vec3{50.0f, 0.0f, 50.0f}, source, &error), error);
    CHECK(provider.activating == 1);
    CHECK(provider.active == 0);
    world.endFrame();
    CHECK_FALSE(isNull(world.lookup(provider.entity)));

    REQUIRE_MESSAGE(
        service.updateAsync(world, loader, hbn::Vec3{50.0f, 0.0f, 50.0f}, source, &error), error);
    CHECK(provider.active == 1);
    CHECK(service.activeCellCount() == 1);

    const hbn::PersistentId providerEntity = provider.entity;
    REQUIRE_MESSAGE(
        service.updateAsync(world, loader, hbn::Vec3{1000.0f, 0.0f, 1000.0f}, source, &error),
        error);
    CHECK(provider.deactivating == 1);
    world.endFrame();
    CHECK(isNull(world.lookup(providerEntity)));
    CHECK(service.unregisterProvider("test"));
    CHECK_FALSE(service.unregisterProvider("test"));
}

TEST_CASE("streaming service churns a 4x4 world without leaks") {
    const std::vector<std::byte> sceneBytes = encodeCellScene();
    REQUIRE_FALSE(sceneBytes.empty());
    FakeCellSource source(sceneBytes);

    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 4, 4, 100.0f);
    fillScenes(partition);

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 240.0f;
    config.plan.unloadRadius = 360.0f;
    config.maxLoadsPerUpdate = 32;
    config.maxUnloadsPerUpdate = 32;
    config.maxPollsPerUpdate = 32;

    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);

    hbn::World world;
    hbn::scene::SceneLoader loader;
    for (int frame = 0; frame < 1024; ++frame) {
        const std::uint32_t index = static_cast<std::uint32_t>(frame) % 16U;
        const hbn::streaming::CellCoord coord{static_cast<std::int32_t>(index % 4U),
                                              static_cast<std::int32_t>(index / 4U)};
        const hbn::Vec3 camera = partition.cellCenter(coord);
        REQUIRE_MESSAGE(service.updateAsync(world, loader, camera, source, &error), error);
        world.endFrame();
        REQUIRE_MESSAGE(service.updateAsync(world, loader, camera, source, &error), error);
        CHECK(world.registry().view<const hbn::PersistentId>().size() == service.activeCellCount());
        CHECK(source.released_.size() <= source.requests_.size());
    }

    REQUIRE_MESSAGE(service.unloadAll(world, &error), error);
    world.endFrame();
    CHECK(service.activeCellCount() == 0);
    CHECK(world.registry().view<const hbn::PersistentId>().size() == 0);
    CHECK(source.requests_.size() == source.released_.size());
}

TEST_CASE("streaming service cancels a deferred cell commit") {
    const std::vector<std::byte> sceneBytes = encodeCellScene();
    REQUIRE_FALSE(sceneBytes.empty());
    FakeCellSource source(sceneBytes);

    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 1, 1);
    fillScenes(partition);

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 200.0f;
    config.plan.unloadRadius = 300.0f;
    config.maxLoadsPerUpdate = 4;
    config.maxUnloadsPerUpdate = 4;
    config.maxPollsPerUpdate = 4;

    hbn::streaming::StreamingService service;
    std::string error;
    REQUIRE_MESSAGE(service.configure(partition, config, &error), error);

    hbn::World world;
    hbn::scene::SceneLoader loader;
    REQUIRE_MESSAGE(
        service.updateAsync(world, loader, hbn::Vec3{50.0f, 0.0f, 50.0f}, source, &error), error);
    REQUIRE(service.state(1) == hbn::streaming::CellState::Committing);
    CHECK(service.activeCellCount() == 0);
    CHECK(isNull(world.lookup(hbn::makeCellEntityId(1, 10))));

    REQUIRE_MESSAGE(service.unloadAll(world, &error), error);
    CHECK(service.activeCellCount() == 0);
    world.endFrame();
    CHECK(isNull(world.lookup(hbn::makeCellEntityId(1, 10))));
}

TEST_CASE("asset cell source streams a packaged scene") {
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_streaming_asset_cell";
    std::filesystem::remove_all(root, fsError);
    const std::filesystem::path project = root / "project";
    const std::filesystem::path cooked = project / "cooked";
    const std::filesystem::path output = root / "build";
    std::filesystem::create_directories(cooked);

    parcel::assets::TypeRegistry registry;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(registry));
    parcel::assets::SceneAsset asset;
    asset.name = "stream-cell";
    parcel::scene::SceneEntityRecord rootRecord;
    rootRecord.id = parcel::scene::SceneEntityId{10};
    rootRecord.name = "AssetCellRoot";
    asset.scene.entities.push_back(rootRecord);

    const parcel::core::AssetGuid guid = GuidFrom(asset.name);
    const auto encoded = parcel::assets::EncodeAssetBytes(asset, registry);
    REQUIRE(encoded);
    const std::string address = "scenes/" + guid.ToHex() + ".prca";
    WriteFile(cooked / "scenes" / (guid.ToHex() + ".prca"), encoded.Value());

    parcel::pack::PackConfig packConfig;
    packConfig.project_root = ToUtf8(project);
    packConfig.cooked_root = ToUtf8(cooked);
    packConfig.output_root = ToUtf8(output);
    packConfig.package_name = "hbn_streaming_asset_cell";
    packConfig.package_version = "1.0.0";
    packConfig.target = "windows";
    packConfig.jobs = 1;
    parcel::pack::CollectorConfig collector;
    collector.name = "scenes";
    collector.type = parcel::pack::CollectorType::Main;
    collector.path = "scenes";
    collector.address_rule = parcel::pack::AddressRule::AssetPath;
    collector.bundle = "scenes";
    packConfig.collectors.push_back(collector);
    const auto packResult = parcel::pack::RunPack(packConfig);
    REQUIRE(packResult);

    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 1, 1, 100.0f);
    hbn::streaming::CellDesc* cell = partition.find({0, 0});
    REQUIRE(cell != nullptr);
    CHECK(cell->slot == 1);
    cell->scene = address;

    hbn::streaming::StreamingServiceConfig config;
    config.plan.loadRadius = 200.0f;
    config.plan.unloadRadius = 300.0f;
    config.maxLoadsPerUpdate = 4;
    config.maxUnloadsPerUpdate = 4;
    config.maxPollsPerUpdate = 4;

    {
        hbn::asset::AssetConfig assetConfig;
        assetConfig.packageName = packConfig.package_name;
        assetConfig.root = packResult.Value().output_directory;
        assetConfig.workerThreads = 1;
        assetConfig.frameBudgetMs = 2.0;
        hbn::asset::AssetService assets;
        std::string error;
        REQUIRE_MESSAGE(assets.initialize(assetConfig, &error), error);

        hbn::streaming::AssetCellSceneSource source(assets);
        hbn::streaming::StreamingService service;
        REQUIRE_MESSAGE(service.configure(partition, config, &error), error);

        hbn::World world;
        hbn::scene::SceneLoader loader;
        const hbn::Vec3 camera{50.0f, 0.0f, 50.0f};
        REQUIRE_MESSAGE(service.updateAsync(world, loader, camera, source, &error), error);

        for (int frame = 0; frame < 2000 && service.state(1) == hbn::streaming::CellState::Loading;
             ++frame) {
            assets.update(1.0);
            REQUIRE_MESSAGE(service.updateAsync(world, loader, camera, source, &error), error);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        REQUIRE(service.state(1) == hbn::streaming::CellState::Committing);
        CHECK(isNull(world.lookup(hbn::makeCellEntityId(1, 10))));

        world.endFrame();
        REQUIRE_MESSAGE(service.updateAsync(world, loader, camera, source, &error), error);
        CHECK(service.state(1) == hbn::streaming::CellState::Active);
        CHECK(service.activeCellCount() == 1);
        CHECK_FALSE(isNull(world.lookup(hbn::makeCellEntityId(1, 10))));
        CHECK(service.stats().loadedBytes > 0);

        REQUIRE_MESSAGE(service.unloadAll(world, &error), error);
        world.endFrame();
        CHECK(service.activeCellCount() == 0);
        CHECK(service.stats().loadedBytes == 0);
        CHECK(isNull(world.lookup(hbn::makeCellEntityId(1, 10))));
        source.releaseAll();

        const std::string cellManifest =
            std::string(R"json({"schema":1,"grid":[1,1],"cells":[{"slot":1,"scene":")json") +
            address + R"json("}]})json";
        hbn::streaming::WorldPartitionPanel panel;
        REQUIRE_MESSAGE(panel.loadManifest(cellManifest, &error), error);

        std::filesystem::path sourcePath =
            root / std::filesystem::path(address).replace_extension(".hbns");
        sourcePath.make_preferred();
        hbn::streaming::WorldPartitionCellEditor cellEditor;
        REQUIRE_MESSAGE(cellEditor.open(panel, 1, root.string(), &error, &assets), error);
        CHECK(cellEditor.packaged());
        CHECK(cellEditor.path() == sourcePath.string());
        REQUIRE(cellEditor.world() != nullptr);
        CHECK_FALSE(isNull(cellEditor.world()->lookup(hbn::makeCellEntityId(1, 10))));
        REQUIRE_MESSAGE(cellEditor.save(&error), error);
        cellEditor.close();
        CHECK(std::filesystem::is_regular_file(sourcePath));

        const std::string runtimeManifest =
            std::string(
                R"json({"schema":1,"name":"runtime","grid":[1,1],"cellSize":100,"cells":[{"slot":1,"scene":")json") +
            address + R"json("}]})json";
        {
            std::ofstream manifestOutput(root / "runtime.hbnworld",
                                         std::ios::binary | std::ios::trunc);
            REQUIRE(manifestOutput);
            manifestOutput.write(runtimeManifest.data(),
                                 static_cast<std::streamsize>(runtimeManifest.size()));
            REQUIRE(manifestOutput);
        }
        hbn::streaming::WorldRuntime runtime;
        REQUIRE_MESSAGE(runtime.initialize(root / "runtime.hbnworld", &assets, &error), error);
        CHECK(runtime.packaged());
        for (int frame = 0; frame < 2000 && runtime.service().activeCellCount() == 0; ++frame) {
            REQUIRE_MESSAGE(runtime.update(world, camera, &error), error);
            world.endFrame();
            assets.update(1.0);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        CHECK(runtime.service().activeCellCount() == 1);
        CHECK_FALSE(isNull(world.lookup(hbn::makeCellEntityId(1, 10))));
        REQUIRE_MESSAGE(runtime.shutdown(world, &error), error);
        world.endFrame();
        CHECK(runtime.service().activeCellCount() == 0);

        assets.shutdown();
    }

    std::filesystem::remove_all(root, fsError);
}

#endif

#if defined(HBN_WORLD_BAKE_EXE)

TEST_CASE("world bake CLI writes cell files and manifest") {
    const auto files = hbn::platform::createFileSystem();
    REQUIRE(files != nullptr);
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path(fsError) / "hbn_world_bake_cli_test";
    REQUIRE_FALSE(fsError);
    std::filesystem::remove_all(root, fsError);
    fsError.clear();
    const std::filesystem::path inputDirectory = root / "input";
    const std::filesystem::path outputDirectory = root / "output";
    REQUIRE(files->createDirectories(inputDirectory.string()).hasValue());

    hbn::World source;
    const hbn::PersistentId rootId(10);
    source.commands().createWithId(rootId);
    source.endFrame();
    const entt::entity rootEntity = source.lookup(rootId);
    REQUIRE_FALSE(isNull(rootEntity));
    source.registry().emplace<hbn::Name>(rootEntity, hbn::Name{"CliRoot"});
    hbn::LocalTransform transform;
    transform.position = hbn::Vec3{50.0f, 0.0f, 50.0f};
    source.registry().emplace<hbn::LocalTransform>(rootEntity, transform);

    const std::filesystem::path inputPath = inputDirectory / "scene.hbns";
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::save(source, {}, inputPath.string(), *files, &error),
                    error);

    const std::string command = "\"" HBN_WORLD_BAKE_EXE "\" --scene=\"" + inputPath.string() +
                                "\" --output=\"" + outputDirectory.string() +
                                "\" --grid=1,1 --cell-size=100 --name=cli --manifest-cache";
    const auto process = hbn::platform::createProcess();
    REQUIRE(process != nullptr);
    const auto captured =
        process->runCapture(hbn::platform::ProcessDesc{command, inputDirectory.string()});
    REQUIRE_MESSAGE(captured.hasValue(), captured.error());
    CHECK_MESSAGE(captured.value().exitCode == 0, captured.value().output);
    CHECK(std::filesystem::exists(outputDirectory / "cli.hbnworld"));
    CHECK(std::filesystem::exists(outputDirectory / "world" / "cell_1.hbns"));

    const auto manifestBytes = files->readFile((outputDirectory / "cli.hbnworld").string());
    REQUIRE(manifestBytes.hasValue());
    const std::string_view manifestText(reinterpret_cast<const char*>(manifestBytes.value().data()),
                                        manifestBytes.value().size());
    hbn::streaming::WorldManifest manifest;
    REQUIRE_MESSAGE(hbn::streaming::parseWorldManifest(manifestText, manifest, &error), error);
    CHECK(manifest.name == "cli");
    REQUIRE(manifest.cells.size() == 1);
    CHECK(manifest.cells.front().slot == 1);
    CHECK(manifest.cells.front().scene == "world/cell_1.hbns");

    const auto cacheBytes = files->readFile((outputDirectory / "cli.hbnworldc").string());
    REQUIRE(cacheBytes.hasValue());
    hbn::streaming::WorldManifest cached;
    REQUIRE_MESSAGE(hbn::streaming::parseWorldManifestAny(cacheBytes.value(), cached, &error),
                    error);
    CHECK(cached.name == manifest.name);
    REQUIRE(cached.cells.size() == 1);
    CHECK(cached.cells.front().scene == manifest.cells.front().scene);

    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("world bake CLI demo generates a multi-cell world") {
    const auto files = hbn::platform::createFileSystem();
    REQUIRE(files != nullptr);
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path(fsError) / "hbn_world_bake_demo_cli";
    REQUIRE_FALSE(fsError);
    std::filesystem::remove_all(root, fsError);
    fsError.clear();
    std::filesystem::create_directories(root, fsError);
    REQUIRE_FALSE(fsError);
    const std::filesystem::path outputDirectory = root / "output";

    const std::string command = "\"" HBN_WORLD_BAKE_EXE "\" --demo --grid=2,2 --hlod " +
                                std::string("--cell-size=100 --name=demo --output=\"") +
                                outputDirectory.string() + "\"";
    const auto process = hbn::platform::createProcess();
    REQUIRE(process != nullptr);
    const auto captured = process->runCapture(hbn::platform::ProcessDesc{command, root.string()});
    REQUIRE_MESSAGE(captured.hasValue(), captured.error());
    CHECK_MESSAGE(captured.value().exitCode == 0, captured.value().output);

    const auto manifestBytes = files->readFile((outputDirectory / "demo.hbnworld").string());
    REQUIRE(manifestBytes.hasValue());
    const std::string_view manifestText(reinterpret_cast<const char*>(manifestBytes.value().data()),
                                        manifestBytes.value().size());
    hbn::streaming::WorldManifest manifest;
    std::string error;
    REQUIRE_MESSAGE(hbn::streaming::parseWorldManifest(manifestText, manifest, &error), error);
    CHECK(manifest.name == "demo");
    REQUIRE(manifest.cells.size() == 4);
    CHECK(std::filesystem::exists(outputDirectory / "world" / "cell_1.hbns"));
    CHECK(std::filesystem::exists(outputDirectory / "world" / "cell_4.hbns"));
    CHECK(manifest.cells.front().hlod == "world/hlod/cell_1.hbnhlod");
    const auto hlodBytes =
        files->readFile((outputDirectory / "world" / "hlod" / "cell_1.hbnhlod").string());
    REQUIRE(hlodBytes.hasValue());
    hbn::streaming::HlodAsset hlod;
    REQUIRE_MESSAGE(hbn::streaming::parseHlodAsset(hlodBytes.value(), hlod, &error), error);
    CHECK(hlod.cell == "cell_1");
    REQUIRE(hlod.clusters.size() == 1);
    CHECK(hlod.clusters.front().proxy == "bounds");
    REQUIRE(hlod.clusters.front().lods.size() == 1);
    CHECK(hlod.clusters.front().lods.front().maxDistance == doctest::Approx(1200.0f));

    std::filesystem::remove_all(root, fsError);
}

#if defined(HBN_STREAMING_TEST_HAS_PARCEL)
TEST_CASE("world bake CLI merges static meshes into HLOD proxies") {
    const auto files = hbn::platform::createFileSystem();
    REQUIRE(files != nullptr);
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path(fsError) / "hbn_world_bake_hlod_merge";
    REQUIRE_FALSE(fsError);
    std::filesystem::remove_all(root, fsError);
    fsError.clear();
    const std::filesystem::path inputDirectory = root / "input";
    const std::filesystem::path meshDirectory = root / "meshes-source";
    const std::filesystem::path outputDirectory = root / "output";
    REQUIRE(files->createDirectories(inputDirectory.string()).hasValue());
    REQUIRE(files->createDirectories(meshDirectory.string()).hasValue());

    hbn::asset::AssetGuid meshGuid{};
    meshGuid.bytes[0] = 0x51;
    meshGuid.bytes[15] = 1;
    hbn::asset::AssetGuid materialGuid{};
    materialGuid.bytes[0] = 0x52;
    materialGuid.bytes[15] = 1;

    hbn::World source;
    const hbn::PersistentId sourceId(10);
    source.commands().createWithId(sourceId);
    source.endFrame();
    const entt::entity entity = source.lookup(sourceId);
    REQUIRE_FALSE(isNull(entity));
    hbn::LocalTransform transform;
    transform.position = hbn::Vec3{20.0f, 0.0f, 20.0f};
    source.registry().emplace<hbn::LocalTransform>(entity, transform);
    hbn::MeshRenderer renderer;
    renderer.mesh = meshGuid;
    renderer.materials.push_back(materialGuid);
    source.registry().emplace<hbn::MeshRenderer>(entity, renderer);

    std::string error;
    const std::filesystem::path scenePath = inputDirectory / "scene.hbns";
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::save(source, {}, scenePath.string(), *files, &error),
                    error);

    parcel::assets::MeshAsset sourceMesh;
    sourceMesh.name = "hlod-source";
    sourceMesh.vertices.resize(3);
    sourceMesh.vertices[0].position = {0.0f, 0.0f, 0.0f};
    sourceMesh.vertices[1].position = {1.0f, 0.0f, 0.0f};
    sourceMesh.vertices[2].position = {0.0f, 1.0f, 0.0f};
    for (parcel::assets::MeshVertex& vertex : sourceMesh.vertices) {
        vertex.normal = {0.0f, 0.0f, 1.0f};
    }
    sourceMesh.indices = {0, 1, 2};
    sourceMesh.bounds.center = {0.0f, 0.0f, 0.0f};
    sourceMesh.bounds.extents = {0.5f, 0.5f, 0.0f};
    parcel::assets::SubMesh sourceSubmesh;
    sourceSubmesh.index_count = 3;
    sourceSubmesh.bounds = sourceMesh.bounds;
    sourceMesh.sub_meshes.push_back(sourceSubmesh);
    sourceMesh.has_normals = true;

    parcel::assets::TypeRegistry registry;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(registry));
    const auto meshBytes = parcel::assets::EncodeAssetBytes(sourceMesh, registry);
    REQUIRE(meshBytes);
    {
        std::ofstream meshOutput(meshDirectory / (meshGuid.toHex() + ".prca"),
                                 std::ios::binary | std::ios::trunc);
        REQUIRE(meshOutput);
        meshOutput.write(reinterpret_cast<const char*>(meshBytes.Value().data()),
                         static_cast<std::streamsize>(meshBytes.Value().size()));
        REQUIRE(meshOutput);
    }

    const std::string command = "\"" HBN_WORLD_BAKE_EXE "\" --scene=\"" + scenePath.string() +
                                "\" --output=\"" + outputDirectory.string() +
                                "\" --grid=1,1 --cell-size=100 --name=merged --hlod-mesh-dir=\"" +
                                meshDirectory.string() + "\"";
    const auto process = hbn::platform::createProcess();
    REQUIRE(process != nullptr);
    const auto captured =
        process->runCapture(hbn::platform::ProcessDesc{command, inputDirectory.string()});
    REQUIRE_MESSAGE(captured.hasValue(), captured.error());
    CHECK_MESSAGE(captured.value().exitCode == 0, captured.value().output);

    const auto hlodBytes =
        files->readFile((outputDirectory / "world" / "hlod" / "cell_1.hbnhlod").string());
    REQUIRE(hlodBytes.hasValue());
    hbn::streaming::HlodAsset hlod;
    REQUIRE_MESSAGE(hbn::streaming::parseHlodAsset(hlodBytes.value(), hlod, &error), error);
    REQUIRE(hlod.clusters.size() == 1);
    CHECK(hlod.clusters.front().proxy == "mesh");
    REQUIRE(hlod.clusters.front().lods.size() == 1);
    CHECK(hlod.clusters.front().lods.front().mesh.size() == 32);
    CHECK(hlod.clusters.front().lods.front().material == materialGuid.toHex());
    CHECK(hlod.clusters.front().bounds.min.x == doctest::Approx(20.0f));
    CHECK(hlod.clusters.front().bounds.max.y == doctest::Approx(1.0f));

    const auto mergedBytes = files->readFile((outputDirectory / "cooked" / "meshes" /
                                              (hlod.clusters.front().lods.front().mesh + ".prca"))
                                                 .string());
    REQUIRE(mergedBytes.hasValue());
    const auto decoded = parcel::assets::DecodeAssetBytes(mergedBytes.value(), registry);
    REQUIRE(decoded);
    REQUIRE(decoded.Value()->Type() == parcel::assets::kMeshAssetType);
    const auto mergedMesh = std::static_pointer_cast<parcel::assets::MeshAsset>(decoded.Value());
    CHECK(mergedMesh->vertices.size() == 3);
    CHECK(mergedMesh->indices.size() == 3);

    hbn::streaming::WorldPartition localPartition;
    configurePartition(localPartition, 1, 1, 100.0f);
    hbn::streaming::CellDesc localCell = *localPartition.findBySlot(1);
    localCell.hlod = "world/hlod/cell_1.hbnhlod";
    REQUIRE(localPartition.addCell(localCell));
    std::unordered_map<std::uint16_t, hbn::streaming::HlodAsset> localHlodAssets;
    localHlodAssets.emplace(1, hlod);
    hbn::asset::RenderAssetRegistry localAssets;
    hbn::streaming::HlodProxySystem localProxies;
    REQUIRE_MESSAGE(localProxies.initialize(localAssets, &error), error);
    localProxies.setLocalAssetRoot(outputDirectory.string());
    hbn::World localWorld;
    REQUIRE_MESSAGE(localProxies.update(localWorld, localPartition, localHlodAssets,
                                        hbn::Vec3{20.0f, 0.0f, 20.0f}, 1000.0f, {}, &error),
                    error);
    localWorld.endFrame();
    const auto localRenderers = localWorld.registry().view<hbn::MeshRenderer>();
    REQUIRE(localRenderers.size() == 1);
    CHECK(localWorld.registry().get<hbn::MeshRenderer>(*localRenderers.begin()).mesh.toHex() ==
          hlod.clusters.front().lods.front().mesh);
    localProxies.shutdown(localWorld);
    localWorld.endFrame();

    std::filesystem::remove_all(root, fsError);
}
#endif

#if defined(HBN_STREAMING_TEST_HAS_PACK)
TEST_CASE("HLOD proxy system auto-loads mesh and material assets") {
    const auto files = hbn::platform::createFileSystem();
    REQUIRE(files != nullptr);
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path(fsError) / "hbn_hlod_autoload_test";
    REQUIRE_FALSE(fsError);
    std::filesystem::remove_all(root, fsError);
    fsError.clear();
    const std::filesystem::path project = root / "project";
    const std::filesystem::path cooked = project / "cooked";
    const std::filesystem::path output = root / "package";
    REQUIRE(files->createDirectories((cooked / "materials").string()).hasValue());
    REQUIRE(files->createDirectories((cooked / "meshes").string()).hasValue());

    parcel::assets::TypeRegistry registry;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(registry));

    parcel::assets::MaterialAsset material;
    material.name = "hlod-autoload-material";
    material.base_color_factor = {0.8f, 0.8f, 0.8f, 1.0f};
    const parcel::core::AssetGuid materialParcelGuid = GuidFrom("hlod-autoload-material");
    const auto materialBytes = parcel::assets::EncodeAssetBytes(material, registry);
    REQUIRE(materialBytes);
    WriteFile(cooked / "materials" / (materialParcelGuid.ToHex() + ".prca"), materialBytes.Value());

    parcel::assets::MeshAsset mesh;
    mesh.name = "hlod-autoload-mesh";
    mesh.vertices.resize(3);
    mesh.vertices[0].position = {0.0f, 0.0f, 0.0f};
    mesh.vertices[1].position = {1.0f, 0.0f, 0.0f};
    mesh.vertices[2].position = {0.0f, 1.0f, 0.0f};
    for (parcel::assets::MeshVertex& vertex : mesh.vertices) {
        vertex.normal = {0.0f, 0.0f, 1.0f};
    }
    mesh.indices = {0, 1, 2};
    mesh.bounds.center = {0.5f, 0.5f, 0.0f};
    mesh.bounds.extents = {0.5f, 0.5f, 0.0f};
    parcel::assets::SubMesh submesh;
    submesh.index_count = 3;
    submesh.material_index = 0;
    submesh.bounds = mesh.bounds;
    mesh.sub_meshes.push_back(submesh);
    mesh.has_normals = true;
    const parcel::core::AssetGuid meshParcelGuid = GuidFrom("hlod-autoload-mesh");
    const auto meshBytes = parcel::assets::EncodeAssetBytes(mesh, registry);
    REQUIRE(meshBytes);
    WriteFile(cooked / "meshes" / (meshParcelGuid.ToHex() + ".prca"), meshBytes.Value());

    parcel::pack::PackConfig packConfig;
    packConfig.project_root = ToUtf8(project);
    packConfig.cooked_root = ToUtf8(cooked);
    packConfig.output_root = ToUtf8(output);
    packConfig.package_name = "hbn_hlod_autoload";
    packConfig.package_version = "1.0.0";
    packConfig.target = "windows";
    packConfig.jobs = 1;
    for (const auto& [name, path] : std::array<std::pair<const char*, const char*>, 2>{
             std::pair{"materials", "materials"}, std::pair{"meshes", "meshes"}}) {
        parcel::pack::CollectorConfig collector;
        collector.name = name;
        collector.type = parcel::pack::CollectorType::Main;
        collector.path = path;
        collector.address_rule = parcel::pack::AddressRule::AssetPath;
        collector.bundle = name;
        packConfig.collectors.push_back(std::move(collector));
    }
    const auto packed = parcel::pack::RunPack(packConfig);
    REQUIRE_MESSAGE(packed, packed.GetError().ToString());
    const std::filesystem::path packageRoot =
        std::filesystem::path(packed.Value().output_directory);

    hbn::asset::AssetConfig config;
    config.packageName = "hbn_hlod_autoload";
    config.root = packageRoot.string();
    config.workerThreads = 1;
    hbn::asset::AssetService assets;
    std::string error;
    REQUIRE_MESSAGE(assets.initialize(config, &error), error);

    const auto toEngineGuid = [](const parcel::core::AssetGuid& source) {
        hbn::asset::AssetGuid result;
        for (std::size_t index = 0; index < result.bytes.size(); ++index) {
            result.bytes[index] = source.bytes[index];
        }
        return result;
    };
    const hbn::asset::AssetGuid meshGuid = toEngineGuid(meshParcelGuid);
    const hbn::asset::AssetGuid materialGuid = toEngineGuid(materialParcelGuid);
    CHECK(assets.findByGuid(meshGuid).has_value());
    CHECK(assets.findByGuid(materialGuid).has_value());

    hbn::streaming::WorldPartition partition;
    configurePartition(partition, 2, 2, 10.0f);
    hbn::streaming::CellDesc cell = *partition.findBySlot(1);
    cell.hlod = "hlod";
    REQUIRE(partition.addCell(cell));
    hbn::streaming::HlodAsset hlod;
    hbn::streaming::HlodCluster cluster;
    cluster.bounds = {{0.0f, 0.0f, 0.0f}, {10.0f, 10.0f, 10.0f}};
    cluster.proxy = "mesh";
    cluster.lods.push_back(hbn::streaming::HlodLod{meshGuid.toHex(), materialGuid.toHex(), 100.0f});
    hlod.clusters.push_back(std::move(cluster));
    std::unordered_map<std::uint16_t, hbn::streaming::HlodAsset> hlodAssets;
    hlodAssets.emplace(1, std::move(hlod));

    hbn::asset::RenderAssetRegistry renderAssets;
    hbn::streaming::HlodProxySystem proxies;
    REQUIRE_MESSAGE(proxies.initialize(renderAssets, assets, &error), error);
    hbn::World world;
    bool meshLoaded = false;
    for (int frame = 0; frame < 2000; ++frame) {
        assets.update(1.0);
        REQUIRE_MESSAGE(renderAssets.update(&error), error);
        REQUIRE_MESSAGE(proxies.update(world, partition, hlodAssets, hbn::Vec3{5.0f, 5.0f, 5.0f},
                                       100.0f, {}, &error),
                        error);
        world.endFrame();
        const auto renderers = world.registry().view<hbn::MeshRenderer>();
        if (!renderers.empty() &&
            world.registry().get<hbn::MeshRenderer>(*renderers.begin()).mesh == meshGuid) {
            meshLoaded = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(meshLoaded);
    CHECK(renderAssets.meshIndex(meshGuid).has_value());
    CHECK(renderAssets.materialIndex(materialGuid).has_value());

    proxies.shutdown(world);
    world.endFrame();
    assets.shutdown();
    std::filesystem::remove_all(root, fsError);
}
#endif

#if defined(HBN_STREAMING_TEST_HAS_PACK)
TEST_CASE("world bake CLI packages cells for asset streaming") {
    const auto files = hbn::platform::createFileSystem();
    REQUIRE(files != nullptr);
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path(fsError) / "hbn_world_bake_package_test";
    REQUIRE_FALSE(fsError);
    std::filesystem::remove_all(root, fsError);
    fsError.clear();
    const std::filesystem::path inputDirectory = root / "input";
    const std::filesystem::path outputDirectory = root / "output";
    REQUIRE(files->createDirectories(inputDirectory.string()).hasValue());

    hbn::World source;
    const hbn::PersistentId rootId(10);
    source.commands().createWithId(rootId);
    source.endFrame();
    const entt::entity rootEntity = source.lookup(rootId);
    REQUIRE_FALSE(isNull(rootEntity));
    source.registry().emplace<hbn::Name>(rootEntity, hbn::Name{"PackagedCliRoot"});
    hbn::LocalTransform transform;
    transform.position = hbn::Vec3{50.0f, 0.0f, 50.0f};
    source.registry().emplace<hbn::LocalTransform>(rootEntity, transform);
    hbn::PrefabSource prefabSource;
    prefabSource.guid.bytes[0] = std::uint8_t{0x42};
    prefabSource.sourceId = hbn::PersistentId(77);
    prefabSource.root = true;
    source.registry().emplace<hbn::PrefabSource>(rootEntity, prefabSource);

    const std::filesystem::path inputPath = inputDirectory / "scene.hbns";
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::save(source, {}, inputPath.string(), *files, &error),
                    error);

    const std::string command = "\"" HBN_WORLD_BAKE_EXE "\" --scene=\"" + inputPath.string() +
                                "\" --output=\"" + outputDirectory.string() +
                                "\" --grid=1,1 --cell-size=100 --name=cli_pkg --package=cli_cells "
                                "--package-version=1.0.0 --hlod";
    const auto process = hbn::platform::createProcess();
    REQUIRE(process != nullptr);
    const auto captured =
        process->runCapture(hbn::platform::ProcessDesc{command, inputDirectory.string()});
    REQUIRE_MESSAGE(captured.hasValue(), captured.error());
    CHECK_MESSAGE(captured.value().exitCode == 0, captured.value().output);

    const std::filesystem::path packageRoot =
        outputDirectory / "package" / "windows" / "cli_cells" / "1.0.0";
    REQUIRE(std::filesystem::exists(packageRoot / "cli_pkg.hbnworld"));
    REQUIRE(std::filesystem::exists(packageRoot / "manifest.bytes"));

    const auto manifestBytes = files->readFile((packageRoot / "cli_pkg.hbnworld").string());
    REQUIRE(manifestBytes.hasValue());
    const std::string_view manifestText(reinterpret_cast<const char*>(manifestBytes.value().data()),
                                        manifestBytes.value().size());
    hbn::streaming::WorldManifest manifest;
    REQUIRE_MESSAGE(hbn::streaming::parseWorldManifest(manifestText, manifest, &error), error);
    REQUIRE(manifest.cells.size() == 1);
    CHECK(manifest.cells.front().scene.starts_with("world/"));
    CHECK(manifest.cells.front().scene.ends_with(".prca"));
    CHECK(manifest.cells.front().sceneMetadata.starts_with("world/meta/"));
    CHECK(manifest.cells.front().sceneMetadata.ends_with(".prca"));
    REQUIRE_FALSE(manifest.cells.front().hlod.empty());
    CHECK(manifest.cells.front().hlod.starts_with("world/hlod/"));
    CHECK(manifest.cells.front().hlod.ends_with(".prca"));

    hbn::streaming::WorldPartition partition;
    REQUIRE_MESSAGE(hbn::streaming::buildWorldPartition(manifest, partition, &error), error);
    const hbn::streaming::CellDesc* cell = partition.findBySlot(1);
    REQUIRE(cell != nullptr);
    REQUIRE_FALSE(cell->scene.empty());

    hbn::asset::AssetConfig config;
    config.packageName = "cli_cells";
    config.root = packageRoot.string();
    config.workerThreads = 1;
    hbn::asset::AssetService assets;
    REQUIRE_MESSAGE(assets.initialize(config, &error), error);

    hbn::streaming::WorldRuntime runtime;
    REQUIRE_MESSAGE(runtime.initialize(packageRoot / "cli_pkg.hbnworld", &assets, &error), error);
    CHECK(runtime.packaged());
    REQUIRE(runtime.hlodAssets().size() == 1);
    CHECK(runtime.hlodAssets().begin()->second.clusters.size() == 1);

    hbn::streaming::AssetCellSceneSource cellSource(assets);
    REQUIRE_MESSAGE(cellSource.request(*cell, &error), error);
    hbn::scene::SceneData document;
    hbn::streaming::CellSourceState sourceState = hbn::streaming::CellSourceState::Pending;
    for (int frame = 0; frame < 2000 && sourceState == hbn::streaming::CellSourceState::Pending;
         ++frame) {
        assets.update(1.0);
        sourceState = cellSource.poll(*cell, document, &error);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    REQUIRE_MESSAGE(sourceState == hbn::streaming::CellSourceState::Ready, error);
    REQUIRE(document.prefabSources().size() == 1);
    CHECK(document.prefabSources().front().sourceId.value == 77u);
    CHECK(document.prefabSources().front().root);

    hbn::World world;
    hbn::scene::SceneLoader loader;
    hbn::scene::SceneLoadStats stats;
    REQUIRE_MESSAGE(loader.instantiate(document, world, &error, &stats), error);
    CHECK(stats.entities == 1);
    cellSource.release(*cell);
    assets.shutdown();

    std::filesystem::remove_all(root, fsError);
}
#endif

#endif
