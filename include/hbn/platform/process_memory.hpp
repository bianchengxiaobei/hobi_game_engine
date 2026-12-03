#pragma once

#include <cstdint>

namespace hbn::platform {

struct ProcessMemoryStats {
    std::uint64_t workingSetBytes = 0;
    std::uint64_t privateBytes = 0;
};

ProcessMemoryStats processMemoryStats() noexcept;

} // namespace hbn::platform
