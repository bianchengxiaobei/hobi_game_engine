#pragma once

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <hbn/core/result.hpp>

namespace hbn::plugin::sandbox {

struct SandboxHostProcessOptions {
    std::string pluginPath;
    std::vector<std::string> allowedPluginRoots;
};

Result<SandboxHostProcessOptions>
parseSandboxHostProcessArgs(std::span<const std::string_view> arguments);

int runSandboxHostProcess(const SandboxHostProcessOptions& options);
int runSandboxHostProcessCommandLine(std::span<const std::string_view> arguments);

} // namespace hbn::plugin::sandbox
