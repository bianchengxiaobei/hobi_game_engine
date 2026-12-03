#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace hbn::plugin::utf8 {

inline std::filesystem::path fromString(std::string_view text) {
    const auto* begin = reinterpret_cast<const char8_t*>(text.data());
    return std::filesystem::path(std::u8string(begin, begin + text.size()));
}

inline std::string toString(const std::filesystem::path& path) {
    const std::u8string encoded = path.u8string();
    return std::string(reinterpret_cast<const char*>(encoded.data()), encoded.size());
}

} // namespace hbn::plugin::utf8
