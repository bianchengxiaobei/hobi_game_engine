#pragma once

#include <cstdint>

#include <hbn/core/ids.hpp>

namespace hbn {

// Cell-scoped persistent ids use the high 16 bits as the cell slot and the low
// 48 bits as the cell-local entity id. Slot 0 is reserved for global/scene ids
// that are not owned by a streamed cell.
inline constexpr std::uint16_t kCellSlotBits = 16;
inline constexpr std::uint16_t kCellLocalBits = 48;
inline constexpr std::uint16_t kGlobalCellSlot = 0;
inline constexpr std::uint64_t kMaxCellLocalId = (1ull << kCellLocalBits) - 1ull;

constexpr bool isValidCellSlot(std::uint16_t slot) noexcept { return slot != kGlobalCellSlot; }

constexpr bool isValidCellLocalId(std::uint64_t localId) noexcept {
    return localId != 0 && localId <= kMaxCellLocalId;
}

constexpr PersistentId makeCellEntityId(std::uint16_t slot, std::uint64_t localId) noexcept {
    if (!isValidCellSlot(slot) || !isValidCellLocalId(localId)) {
        return PersistentId::invalid();
    }
    return PersistentId((static_cast<std::uint64_t>(slot) << kCellLocalBits) | localId);
}

constexpr std::uint16_t cellSlotOf(PersistentId id) noexcept {
    return static_cast<std::uint16_t>(id.value >> kCellLocalBits);
}

constexpr std::uint64_t cellLocalIdOf(PersistentId id) noexcept {
    return id.value & kMaxCellLocalId;
}

constexpr PersistentId toCellEntityId(PersistentId source, std::uint16_t slot) noexcept {
    return makeCellEntityId(slot, source.value);
}

} // namespace hbn
