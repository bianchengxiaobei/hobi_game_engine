#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <hbn/core/result.hpp>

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

struct ModuleManifestEntry {
    std::string name;
    std::string target;
    bool optional = false;
    std::vector<std::string> dependencies;
};

Result<std::vector<ModuleManifestEntry>> parseModuleManifest(std::string_view json);

namespace detail {

extern const GeneratedModuleDesc kGeneratedModules[];
extern const std::size_t kGeneratedModuleCount;

} // namespace detail

} // namespace hbn
