#include <hbn/platform/paths.hpp>

#include <climits>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include <mach-o/dyld.h>

namespace hbn::platform {

namespace {

Result<std::string> homeDirectory() {
    const char* home = std::getenv("HOME");
    if (home == nullptr || *home == '\0') {
        return Result<std::string>::failure("HOME is not set");
    }
    return Result<std::string>::success(home);
}

} // namespace

Result<std::string> userDataDirectory(std::string_view appName) {
    Result<std::string> home = homeDirectory();
    if (!home.hasValue()) {
        return home;
    }

    std::filesystem::path path(home.value());
    path /= "Library";
    path /= "Application Support";
    path /= std::string(appName);
    return Result<std::string>::success(path.string());
}

Result<std::string> executablePath() {
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    if (size == 0) {
        return Result<std::string>::failure("_NSGetExecutablePath failed");
    }

    std::vector<char> buffer(size);
    if (_NSGetExecutablePath(buffer.data(), &size) != 0) {
        return Result<std::string>::failure("_NSGetExecutablePath failed");
    }

    std::vector<char> resolved(PATH_MAX);
    if (realpath(buffer.data(), resolved.data()) == nullptr) {
        return Result<std::string>::failure("realpath failed");
    }
    return Result<std::string>::success(resolved.data());
}

Result<std::string> executableDirectory() {
    Result<std::string> executable = executablePath();
    if (!executable.hasValue()) {
        return executable;
    }

    const std::filesystem::path parent = std::filesystem::path(executable.value()).parent_path();
    if (parent.empty()) {
        return Result<std::string>::failure("executable has no parent directory");
    }
    return Result<std::string>::success(parent.string());
}

std::string systemLocale() {
    const char* value = std::getenv("LC_ALL");
    if (value == nullptr || *value == '\0') {
        value = std::getenv("LC_MESSAGES");
    }
    if (value == nullptr || *value == '\0') {
        value = std::getenv("LANG");
    }
    const std::string locale(value != nullptr ? value : "");
    return locale.size() >= 2 && (locale[0] == 'z' || locale[0] == 'Z') &&
                   (locale[1] == 'h' || locale[1] == 'H')
               ? "zh-Hans"
               : "en";
}

std::string systemCjkFontPath() {
    const char* candidates[] = {
        "/System/Library/Fonts/PingFang.ttc",
        "/System/Library/Fonts/STHeiti Medium.ttc",
        "/System/Library/Fonts/Hiragino Sans GB.ttc",
    };
    for (const char* candidate : candidates) {
        std::error_code error;
        const std::filesystem::path path(candidate);
        if (std::filesystem::is_regular_file(path, error) && !error) {
            return path.string();
        }
    }
    return {};
}

} // namespace hbn::platform
