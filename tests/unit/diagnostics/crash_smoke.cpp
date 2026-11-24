#include <cstdlib>
#include <string>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <hbn/diagnostics/diagnostics.hpp>
#include <hbn/platform/platform.hpp>

int main() {
    char* buffer = nullptr;
    std::size_t bufferSize = 0;
    if (_dupenv_s(&buffer, &bufferSize, "HBN_DIAGNOSTICS_CRASH_DIR") != 0 || buffer == nullptr) {
        return 2;
    }
    const std::string root(buffer);
    std::free(buffer);
    if (root.empty()) {
        return 2;
    }

    hbn::platform::Platform platform;
    hbn::platform::PlatformConfig platformConfig;
    platformConfig.headless = true;
    if (!platform.initialize(platformConfig)) {
        return 3;
    }

    hbn::diagnostics::DiagnosticsConfig config;
    config.appName = "hbn_diagnostics_crash_smoke";
    config.logDirectory = std::string(root) + "\\logs";
    config.crashDirectory = std::string(root) + "\\crashes";
    config.enableTracy = false;

    hbn::diagnostics::Diagnostics diagnostics;
    if (!diagnostics.initialize(config, platform.services())) {
        return 4;
    }

    RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
    return 5;
}
