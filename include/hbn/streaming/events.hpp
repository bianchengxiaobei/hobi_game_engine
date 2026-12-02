#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <hbn/core/ids.hpp>
#include <hbn/streaming/world_partition.hpp>

namespace hbn::streaming {

struct CellLoadStarted {
    std::uint16_t slot = 0;
    CellCoord coord{};
};

struct CellLoaded {
    std::uint16_t slot = 0;
    CellCoord coord{};
    std::vector<PersistentId> entities;
};

struct CellUnloaded {
    std::uint16_t slot = 0;
};

struct CellFailed {
    std::uint16_t slot = 0;
    std::string error;
};

} // namespace hbn::streaming
