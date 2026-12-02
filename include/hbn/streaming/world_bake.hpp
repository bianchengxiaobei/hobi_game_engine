#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <hbn/asset/asset.hpp>
#include <hbn/core/math.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_settings.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/streaming/hlod.hpp>
#include <hbn/streaming/world_manifest.hpp>
#include <hbn/streaming/world_partition.hpp>

namespace hbn {

class World;

namespace streaming {

enum class CrossCellReferencePolicy : std::uint8_t {
    // Keep the reference and mark both cells alwaysLoaded so the target is
    // resident whenever the source is loaded.
    AlwaysLoaded = 0,
    // Reject scenes containing references between cells.
    Error,
};

enum class WorldBakeIssueKind : std::uint8_t {
    UnassignedEntity = 0,
    OversizedCell,
};

struct WorldBakeIssue {
    WorldBakeIssueKind kind = WorldBakeIssueKind::UnassignedEntity;
    PersistentId entity{};
    std::uint16_t slot = 0;
    std::size_t entityCount = 0;
    std::string message;
};

struct WorldBakeConfig {
    WorldPartitionConfig partition;
    WorldSettingsRefs sceneSettingsRefs;
    scene::SceneSettingsReferences sceneSettings;
    WorldStreamingSettings streaming;
    std::string name = "world";
    std::string cellScenePrefix = "world";
    float cellHeight = 512.0f;
    float terrainChunkSize = 64.0f;
    CrossCellReferencePolicy crossCellReferences = CrossCellReferencePolicy::AlwaysLoaded;
    // Slot for roots outside the partition grid. Zero keeps the hard error.
    std::uint16_t unassignedCell = 0;
    // Emit an issue when a cell exceeds this entity count. Zero disables it.
    std::uint32_t maxEntitiesPerCell = 0;
    // Emit a bounds-proxy .hbnhlod sidecar for every baked cell.
    bool bakeHlod = false;
};

struct HlodSourceInstance {
    asset::AssetGuid mesh{};
    asset::AssetGuid material{};
    Mat4 worldTransform = Mat4::identity();
};

struct BakedCell {
    CellDesc desc;
    scene::SceneData scene;
    scene::SceneSaveStats stats;
    std::string hlodAddress;
    HlodAsset hlod;
    std::vector<HlodSourceInstance> hlodInstances;
};

struct WorldBakeResult {
    WorldManifest manifest;
    std::vector<BakedCell> cells;
    std::vector<WorldBakeIssue> issues;
};

// Partition an unpartitioned scene World by top-level entity XZ position.
// Descendants follow their root's cell. Source ids are mapped to deterministic
// cell-local ids. Cross-cell component references are either rejected or kept
// with both cells marked alwaysLoaded, per config.crossCellReferences.
bool bakeWorldPartition(const World& source, const WorldBakeConfig& config,
                        WorldBakeResult& out, std::string* error = nullptr);

} // namespace streaming
} // namespace hbn
