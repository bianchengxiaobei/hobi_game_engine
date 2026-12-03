#include <hbn/platform/process_memory.hpp>

// clang-format off
#include <windows.h>
#include <psapi.h>
// clang-format on

namespace hbn::platform {

ProcessMemoryStats processMemoryStats() noexcept {
    PROCESS_MEMORY_COUNTERS_EX counters{};
    if (GetProcessMemoryInfo(GetCurrentProcess(),
                             reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                             static_cast<DWORD>(sizeof(counters))) == FALSE) {
        return {};
    }
    return ProcessMemoryStats{static_cast<std::uint64_t>(counters.WorkingSetSize),
                              static_cast<std::uint64_t>(counters.PrivateUsage)};
}

} // namespace hbn::platform
