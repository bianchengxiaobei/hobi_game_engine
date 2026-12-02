#pragma once

#include <cstdint>

namespace hbn::streaming {

enum class CellState : std::uint8_t {
    Unloaded = 0,
    Queued,
    Loading,
    Ready,
    Committing,
    Active,
    Evicting,
    Failed,
};

constexpr bool canTransition(CellState from, CellState to) noexcept {
    switch (from) {
    case CellState::Unloaded:
        return to == CellState::Queued;
    case CellState::Queued:
        return to == CellState::Loading || to == CellState::Unloaded;
    case CellState::Loading:
        return to == CellState::Ready || to == CellState::Failed ||
               to == CellState::Queued;
    case CellState::Ready:
        return to == CellState::Committing || to == CellState::Evicting;
    case CellState::Committing:
        return to == CellState::Active || to == CellState::Failed ||
               to == CellState::Evicting;
    case CellState::Active:
        return to == CellState::Evicting;
    case CellState::Evicting:
        return to == CellState::Unloaded;
    case CellState::Failed:
        return to == CellState::Queued || to == CellState::Unloaded;
    }
    return false;
}

constexpr bool isResident(CellState state) noexcept {
    return state == CellState::Ready || state == CellState::Committing ||
           state == CellState::Active;
}

constexpr bool isBusy(CellState state) noexcept {
    return state == CellState::Queued || state == CellState::Loading ||
           state == CellState::Committing || state == CellState::Evicting;
}

} // namespace hbn::streaming
