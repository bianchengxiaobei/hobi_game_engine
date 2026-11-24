#include <hbn/platform/paths.hpp>

#include <array>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <unistd.h>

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
    const char* xdg = std::getenv("XDG_DATA_HOME");
    std::filesystem::path base;
    if (xdg != nullptr && *xdg != '\0') {
        base = xdg;
    } else {
        Result<std::string> home = homeDirectory();
        if (!home.hasValue()) {
            return home;
        }
        base = std::filesystem::path(home.value()) / ".local" / "share";
    }
    base /= std::string(appName);
    return Result<std::string>::success(base.string());
}

Result<std::string> executablePath() {
    std::array<char, 4096> buffer{};
    const ssize_t length = readlink("/proc/self/exe", buffer.data(), buffer.size() - 1);
    if (length <= 0) {
        return Result<std::string>::failure("readlink /proc/self/exe failed");
    }
    return Result<std::string>::success(
        std::string(buffer.data(), static_cast<std::size_t>(length)));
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

} // namespace hbn::platform
