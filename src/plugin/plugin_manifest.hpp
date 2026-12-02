#pragma once

#include <string>
#include <string_view>
#include <vector>

#include <hbn/core/result.hpp>

namespace hbn::plugin::detail {

struct ManifestPlugin {
    std::string path;
    bool enabled = true;
};

Result<std::vector<ManifestPlugin>> parsePluginManifest(std::string_view text);

} // namespace hbn::plugin::detail
