#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

namespace hbn::streaming {

struct WorldPackageInfo {
    std::filesystem::path manifest;
    std::filesystem::path root;
    std::size_t cells = 0;
};

// Validates a baked world directory or manifest before it is copied into a
// package. Local .hbns scenes are decoded; packaged .prca references only need
// to exist under the world root or its cooked/ directory.
bool validateWorldPackage(const std::filesystem::path& path, WorldPackageInfo* info = nullptr,
                          std::string* error = nullptr);

} // namespace hbn::streaming
