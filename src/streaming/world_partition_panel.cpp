#include <hbn/streaming/world_partition_panel.hpp>

#include <algorithm>
#include <utility>

namespace hbn::streaming {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

} // namespace

bool WorldPartitionPanel::loadManifest(std::string_view text, std::string* error) {
    return loadManifestBytes(
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(text.data()),
                                   text.size()),
        error);
}

bool WorldPartitionPanel::loadManifestBytes(std::span<const std::byte> bytes,
                                            std::string* error) {
    WorldManifest manifest;
    if (!parseWorldManifestAny(bytes, manifest, error)) {
        return false;
    }
    return setManifest(std::move(manifest), error);
}

bool WorldPartitionPanel::setManifest(WorldManifest manifest, std::string* error) {
    WorldPartition partition;
    if (!buildWorldPartition(manifest, partition, error)) {
        return false;
    }

    std::vector<WorldPartitionPanelRow> rows;
    rows.reserve(manifest.cells.size());
    for (const WorldCellDesc& cell : manifest.cells) {
        const CellDesc* desc = partition.findBySlot(cell.slot);
        if (desc == nullptr) {
            return fail(error, "world manifest cell is missing from the partition");
        }
        WorldPartitionPanelRow row;
        row.id = cell.id;
        row.slot = cell.slot;
        row.coord = desc->coord;
        row.boundsMin = cell.boundsMin;
        row.boundsSize = cell.boundsSize;
        row.scene = cell.scene;
        row.terrain = cell.terrain;
        row.hlod = cell.hlod;
        row.alwaysLoaded = cell.alwaysLoaded;
        rows.push_back(std::move(row));
    }
    std::sort(rows.begin(), rows.end(), [](const auto& left, const auto& right) {
        return left.slot < right.slot;
    });

    manifest_ = std::move(manifest);
    partition_ = std::move(partition);
    rows_ = std::move(rows);
    loaded_ = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void WorldPartitionPanel::clear() noexcept {
    manifest_ = {};
    partition_ = {};
    rows_.clear();
    loaded_ = false;
}

void WorldPartitionPanel::refresh(const StreamingService& service) noexcept {
    for (WorldPartitionPanelRow& row : rows_) {
        row.state = service.state(row.slot);
        row.pinned = service.isPinned(row.slot);
    }
}

void WorldPartitionPanel::clearRuntimeState() noexcept {
    for (WorldPartitionPanelRow& row : rows_) {
        row.state = CellState::Unloaded;
        row.pinned = false;
    }
}

} // namespace hbn::streaming
