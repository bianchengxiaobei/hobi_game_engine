#pragma once

#include <span>
#include <string>
#include <string_view>

#include <hbn/core/result.hpp>

namespace hbn::plugin::sandbox {

Result<std::string> canonicalizeSandboxFilePath(std::string_view path);
Result<std::string> canonicalizeSandboxDirectory(std::string_view path);
Result<std::string> canonicalizeSandboxPluginPath(std::string_view path);
bool isSandboxPathWithinRoots(std::string_view path, std::span<const std::string> roots);

} // namespace hbn::plugin::sandbox
