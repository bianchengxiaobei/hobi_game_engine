#include <hbn/platform/paths.hpp>

#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "win32_util.hpp"

namespace hbn::platform {

namespace {

Result<std::string> environmentDirectory(const wchar_t* name) {
    DWORD length = GetEnvironmentVariableW(name, nullptr, 0);
    if (length == 0) {
        return Result<std::string>::failure("environment variable is not set");
    }

    std::vector<wchar_t> buffer(length);
    const DWORD written = GetEnvironmentVariableW(name, buffer.data(), length);
    if (written == 0 || written >= length) {
        return Result<std::string>::failure("failed to read environment variable");
    }
    buffer.resize(written);
    return Result<std::string>::success(win32::toUtf8(buffer.data()));
}

} // namespace

Result<std::string> userDataDirectory(std::string_view appName) {
    Result<std::string> base = environmentDirectory(L"LOCALAPPDATA");
    if (!base.hasValue()) {
        return base;
    }

    std::filesystem::path path(win32::toWide(base.value()));
    path /= win32::toWide(appName);
    return Result<std::string>::success(win32::toUtf8(path.native()));
}

Result<std::string> executablePath() {
    std::vector<wchar_t> buffer(1024);
    for (;;) {
        const DWORD length =
            GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) {
            return Result<std::string>::failure("GetModuleFileName failed");
        }
        if (length < buffer.size()) {
            buffer.resize(length);
            return Result<std::string>::success(win32::toUtf8(buffer.data()));
        }
        if (buffer.size() >= 32768) {
            return Result<std::string>::failure("executable path is too long");
        }
        buffer.resize(buffer.size() * 2);
    }
}

Result<std::string> executableDirectory() {
    Result<std::string> executable = executablePath();
    if (!executable.hasValue()) {
        return executable;
    }

    std::filesystem::path path(win32::toWide(executable.value()));
    const std::filesystem::path parent = path.parent_path();
    if (parent.empty()) {
        return Result<std::string>::failure("executable has no parent directory");
    }
    return Result<std::string>::success(win32::toUtf8(parent.native()));
}

} // namespace hbn::platform
