#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace hbn::test {

inline std::filesystem::path uniqueTempPath(std::string_view name) {
    static std::atomic<std::uint64_t> counter{0};
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
           (std::string(name) + "-" + std::to_string(stamp) + "-" +
            std::to_string(counter.fetch_add(1, std::memory_order_relaxed)));
}

} // namespace hbn::test