#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <hbn/core/math.hpp>
#include <hbn/streaming/cell_state.hpp>
#include <hbn/streaming/streaming_service.hpp>
#include <hbn/streaming/world_manifest.hpp>
#include <hbn/streaming/world_partition.hpp>

namespace hbn::streaming {

// Headless data model for the editor World Partition panel. The editor owns
// presentation; this type only validates/loads a manifest and snapshots cell
// state from a StreamingService.
struct WorldPartitionPanelRow {
    std::string id;
    std::uint16_t slot = 0;
    CellCoord coord{};
    Vec3 boundsMin{};
    Vec3 boundsSize{};
    std::string scene;
    std::string terrain;
    std::string hlod;
    bool alwaysLoaded = false;
    bool pinned = false;
    CellState state = CellState::Unloaded;

    bool loaded() const noexcept { return state != CellState::Unloaded; }
};

class WorldPartitionPanel {
  public:
    bool loadManifest(std::string_view text, std::string* error = nullptr);
    bool loadManifestBytes(std::span<const std::byte> bytes, std::string* error = nullptr);
    bool setManifest(WorldManifest manifest, std::string* error = nullptr);

    void clear() noexcept;
    bool loaded() const noexcept { return loaded_; }

    const WorldManifest& manifest() const noexcept { return manifest_; }
    const WorldPartition& partition() const noexcept { return partition_; }
    std::span<const WorldPartitionPanelRow> rows() const noexcept { return rows_; }

    // Updates row states from the service. Cells not present in the service
    // resolve to Unloaded.
    void refresh(const StreamingService& service) noexcept;
    void clearRuntimeState() noexcept;

  private:
    WorldManifest manifest_;
    WorldPartition partition_;
    std::vector<WorldPartitionPanelRow> rows_;
    bool loaded_ = false;
};

} // namespace hbn::streaming
