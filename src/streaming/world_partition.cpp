#include <hbn/streaming/world_partition.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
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

bool WorldPartition::configure(const WorldPartitionConfig& config, std::string* error) {
    if (!(config.cellSize > 0.0f) || !std::isfinite(config.cellSize)) {
        return fail(error, "cell size must be finite and positive");
    }
    const std::uint64_t count = static_cast<std::uint64_t>(config.cellCountX) *
                                static_cast<std::uint64_t>(config.cellCountZ);
    if (count == 0 || count > 65535) {
        return fail(error, "cell count must be between 1 and 65535");
    }

    config_ = config;
    cells_.assign(static_cast<std::size_t>(count), CellDesc{});
    for (std::uint32_t z = 0; z < config.cellCountZ; ++z) {
        for (std::uint32_t x = 0; x < config.cellCountX; ++x) {
            CellDesc& cell =
                cells_[static_cast<std::size_t>(z) * config.cellCountX + x];
            cell.coord = CellCoord{static_cast<std::int32_t>(x), static_cast<std::int32_t>(z)};
            cell.slot = static_cast<std::uint16_t>(
                static_cast<std::uint32_t>(z) * config.cellCountX + x + 1);
        }
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool WorldPartition::contains(CellCoord coord) const noexcept {
    return coord.x >= 0 && coord.z >= 0 &&
           static_cast<std::uint32_t>(coord.x) < config_.cellCountX &&
           static_cast<std::uint32_t>(coord.z) < config_.cellCountZ;
}

std::uint16_t WorldPartition::slotFor(CellCoord coord) const noexcept {
    if (!contains(coord)) {
        return 0;
    }
    const std::uint64_t index = static_cast<std::uint64_t>(coord.z) * config_.cellCountX +
                                static_cast<std::uint64_t>(coord.x);
    return static_cast<std::uint16_t>(index + 1);
}

std::optional<CellCoord> WorldPartition::coordForPoint(Vec3 point) const noexcept {
    if (!std::isfinite(point.x) || !std::isfinite(point.z) || !(config_.cellSize > 0.0f)) {
        return std::nullopt;
    }
    const std::int64_t x = static_cast<std::int64_t>(
        std::floor((point.x - config_.origin.x) / config_.cellSize));
    const std::int64_t z = static_cast<std::int64_t>(
        std::floor((point.z - config_.origin.z) / config_.cellSize));
    if (x < 0 || z < 0 || x >= static_cast<std::int64_t>(config_.cellCountX) ||
        z >= static_cast<std::int64_t>(config_.cellCountZ)) {
        return std::nullopt;
    }
    return CellCoord{static_cast<std::int32_t>(x), static_cast<std::int32_t>(z)};
}

std::optional<CellCoord> WorldPartition::coordForSlot(std::uint16_t slot) const noexcept {
    if (slot == 0 || static_cast<std::size_t>(slot) > cells_.size()) {
        return std::nullopt;
    }
    const std::uint32_t index = static_cast<std::uint32_t>(slot - 1);
    if (config_.cellCountX == 0) {
        return std::nullopt;
    }
    const std::uint32_t x = index % config_.cellCountX;
    const std::uint32_t z = index / config_.cellCountX;
    if (z >= config_.cellCountZ) {
        return std::nullopt;
    }
    return CellCoord{static_cast<std::int32_t>(x), static_cast<std::int32_t>(z)};
}

const CellDesc* WorldPartition::find(CellCoord coord) const noexcept {
    return findBySlot(slotFor(coord));
}

CellDesc* WorldPartition::find(CellCoord coord) noexcept {
    const std::uint16_t slot = slotFor(coord);
    if (slot == 0 || static_cast<std::size_t>(slot) > cells_.size()) {
        return nullptr;
    }
    return &cells_[static_cast<std::size_t>(slot - 1)];
}

const CellDesc* WorldPartition::findBySlot(std::uint16_t slot) const noexcept {
    if (slot == 0 || static_cast<std::size_t>(slot) > cells_.size()) {
        return nullptr;
    }
    return &cells_[static_cast<std::size_t>(slot - 1)];
}

bool WorldPartition::addCell(CellDesc cell, std::string* error) {
    if (cell.slot == 0) {
        return fail(error, "cell slot must not be zero");
    }
    if (slotFor(cell.coord) != cell.slot) {
        return fail(error, "cell slot does not match its coordinate");
    }
    CellDesc& target = cells_[static_cast<std::size_t>(cell.slot - 1)];
    if (target.hasContent()) {
        return fail(error, "cell already has content");
    }
    cell.coord = target.coord;
    target = std::move(cell);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

Vec3 WorldPartition::cellMin(CellCoord coord) const noexcept {
    return Vec3{config_.origin.x + static_cast<float>(coord.x) * config_.cellSize,
                config_.origin.y,
                config_.origin.z + static_cast<float>(coord.z) * config_.cellSize};
}

Vec3 WorldPartition::cellMax(CellCoord coord) const noexcept {
    const Vec3 min = cellMin(coord);
    return Vec3{min.x + config_.cellSize, min.y, min.z + config_.cellSize};
}

Vec3 WorldPartition::cellCenter(CellCoord coord) const noexcept {
    return Vec3{config_.origin.x + (static_cast<float>(coord.x) + 0.5f) * config_.cellSize,
                config_.origin.y,
                config_.origin.z + (static_cast<float>(coord.z) + 0.5f) * config_.cellSize};
}

std::vector<std::uint16_t> WorldPartition::slotsWithin(Vec3 point, float radius) const {
    std::vector<std::uint16_t> result;
    if (cells_.empty() || !(radius > 0.0f) || !std::isfinite(radius)) {
        return result;
    }

    const float minWorldX = config_.origin.x;
    const float minWorldZ = config_.origin.z;
    const float maxWorldX =
        minWorldX + static_cast<float>(config_.cellCountX) * config_.cellSize;
    const float maxWorldZ =
        minWorldZ + static_cast<float>(config_.cellCountZ) * config_.cellSize;
    if (point.x + radius < minWorldX || point.z + radius < minWorldZ ||
        point.x - radius > maxWorldX || point.z - radius > maxWorldZ) {
        return result;
    }

    const auto floorCell = [this](float value, float origin) {
        return static_cast<std::int64_t>(
            std::floor((value - origin) / config_.cellSize));
    };
    const std::int64_t maxX = static_cast<std::int64_t>(config_.cellCountX) - 1;
    const std::int64_t maxZ = static_cast<std::int64_t>(config_.cellCountZ) - 1;
    const std::int64_t minCellX =
        std::max<std::int64_t>(0, floorCell(point.x - radius, minWorldX));
    const std::int64_t maxCellX =
        std::min<std::int64_t>(maxX, floorCell(point.x + radius, minWorldX));
    const std::int64_t minCellZ =
        std::max<std::int64_t>(0, floorCell(point.z - radius, minWorldZ));
    const std::int64_t maxCellZ =
        std::min<std::int64_t>(maxZ, floorCell(point.z + radius, minWorldZ));
    if (minCellX > maxCellX || minCellZ > maxCellZ) {
        return result;
    }

    const float radiusSquared = radius * radius;
    for (std::int64_t z = minCellZ; z <= maxCellZ; ++z) {
        for (std::int64_t x = minCellX; x <= maxCellX; ++x) {
            const CellDesc& cell = cells_[static_cast<std::size_t>(z) * config_.cellCountX +
                                         static_cast<std::size_t>(x)];
            if (!cell.hasContent()) {
                continue;
            }
            const Vec3 min = cellMin(cell.coord);
            const Vec3 max = cellMax(cell.coord);
            const float clampedX = std::clamp(point.x, min.x, max.x);
            const float clampedZ = std::clamp(point.z, min.z, max.z);
            const float dx = point.x - clampedX;
            const float dz = point.z - clampedZ;
            if (dx * dx + dz * dz <= radiusSquared) {
                result.push_back(cell.slot);
            }
        }
    }
    return result;
}

} // namespace hbn::streaming
