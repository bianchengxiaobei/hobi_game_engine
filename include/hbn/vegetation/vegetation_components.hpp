#pragma once

#include <cstdint>

namespace hbn::vegetation {

// Marks the standalone static-body entity created for a gameplay-sized
// vegetation instance. The merged vegetation render chunk stays visual-only.
struct VegetationGameplayTag {
    std::uint16_t cellSlot = 0;
    std::uint32_t layer = 0;
    std::uint32_t species = 0;
};

} // namespace hbn::vegetation
