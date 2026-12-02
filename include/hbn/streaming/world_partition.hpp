#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <hbn/core/math.hpp>

namespace hbn::streaming {

struct CellCoord {
    std::int32_t x = 0;
    std::int32_t z = 0;

    friend constexpr bool operator==(const CellCoord&, const CellCoord&) = default;
};

struct WorldPartitionConfig {
    Vec3 origin{};
    float cellSize = 128.0f;
    std::uint32_t cellCountX = 32;
    std::uint32_t cellCountZ = 32;
};

// Cell content references. Empty fields mean the cell has no content of that
// kind; the streaming runtime treats such cells as empty and does not request
// their scene.
struct CellDesc {
    CellCoord coord{};
    std::uint16_t slot = 0;
    std::string id;
    std::string scene;
    std::string sceneMetadata;
    std::string terrain;
    std::vector<std::string> vegetation;
    std::vector<std::string> water;
    std::string hlod;
    bool alwaysLoaded = false;

    bool hasContent() const noexcept {
        return !scene.empty() || !sceneMetadata.empty() || !terrain.empty() ||
               !vegetation.empty() || !water.empty() || !hlod.empty();
    }
};

class WorldPartition {
  public:
    bool configure(const WorldPartitionConfig& config, std::string* error = nullptr);

    const WorldPartitionConfig& config() const noexcept { return config_; }
    bool empty() const noexcept { return cells_.empty(); }
    std::size_t cellCount() const noexcept { return cells_.size(); }

    bool contains(CellCoord coord) const noexcept;
    std::uint16_t slotFor(CellCoord coord) const noexcept;
    // Computes the cell containing a world-space XZ point. Returns nullopt
    // when the point is outside the configured grid or not finite.
    std::optional<CellCoord> coordForPoint(Vec3 point) const noexcept;
    std::optional<CellCoord> coordForSlot(std::uint16_t slot) const noexcept;

    const CellDesc* find(CellCoord coord) const noexcept;
    CellDesc* find(CellCoord coord) noexcept;
    const CellDesc* findBySlot(std::uint16_t slot) const noexcept;
    std::span<const CellDesc> cells() const noexcept { return cells_; }

    bool addCell(CellDesc cell, std::string* error = nullptr);

    Vec3 cellMin(CellCoord coord) const noexcept;
    Vec3 cellMax(CellCoord coord) const noexcept;
    Vec3 cellCenter(CellCoord coord) const noexcept;

    // Returns configured (non-empty scene) cells whose XZ bounds intersect the
    // circle. Slots are returned in ascending order.
    std::vector<std::uint16_t> slotsWithin(Vec3 point, float radius) const;

  private:
    WorldPartitionConfig config_{};
    std::vector<CellDesc> cells_;
};

} // namespace hbn::streaming
