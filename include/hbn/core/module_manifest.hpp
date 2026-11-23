#pragma once

#include <cstddef>
#include <cstdint>

namespace hbn {

#define HBN_MODULE_API_VERSION 1u

inline constexpr std::uint32_t kModuleApiVersion = HBN_MODULE_API_VERSION;

struct GeneratedModuleDesc {
    const char* name;
    const char* target;
    std::uint32_t apiVersion;
    bool optional;
    const char* const* dependencies;
};

namespace detail {

extern const GeneratedModuleDesc kGeneratedModules[];
extern const std::size_t kGeneratedModuleCount;

} // namespace detail

} // namespace hbn
