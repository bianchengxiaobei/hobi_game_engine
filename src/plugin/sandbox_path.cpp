#include <hbn/plugin/sandbox_path.hpp>

#include "utf8_path.hpp"

#include <filesystem>
#include <string>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace hbn::plugin::sandbox {
namespace {

#if defined(_WIN32)
bool isReparsePoint(const std::filesystem::path& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
}

bool samePathComponent(const std::filesystem::path& left, const std::filesystem::path& right) {
    return _wcsicmp(left.c_str(), right.c_str()) == 0;
}
#else
bool samePathComponent(const std::filesystem::path& left, const std::filesystem::path& right) {
    return left == right;
}
#endif

Result<std::string> canonicalizePath(std::string_view path, const bool requireDirectory) {
    if (path.empty()) {
        return Result<std::string>::failure("sandbox path is empty");
    }

    const std::filesystem::path input = utf8::fromString(path);
    if (!input.is_absolute()) {
        return Result<std::string>::failure("sandbox path must be absolute");
    }
    if (input.root_name().wstring().starts_with(L"\\\\")) {
        return Result<std::string>::failure("sandbox path must not be a UNC path");
    }

#if defined(_WIN32)
    std::filesystem::path current = input.root_path();
    for (const std::filesystem::path& component : input.relative_path()) {
        if (component == L"." || component == L"..") {
            return Result<std::string>::failure("sandbox path contains a traversal");
        }
        current /= component;
        if (isReparsePoint(current)) {
            return Result<std::string>::failure("sandbox path contains a reparse point");
        }
    }
#endif

    std::error_code error;
    const std::filesystem::path canonical = std::filesystem::canonical(input, error);
    if (error) {
        return Result<std::string>::failure("sandbox path cannot be canonicalized");
    }
    const bool matchesType = requireDirectory ? std::filesystem::is_directory(canonical, error)
                                              : std::filesystem::is_regular_file(canonical, error);
    if (error || !matchesType) {
        return Result<std::string>::failure(requireDirectory
                                                ? "sandbox path is not a directory"
                                                : "sandbox path is not a regular file");
    }
    return Result<std::string>::success(utf8::toString(canonical));
}

} // namespace

Result<std::string> canonicalizeSandboxFilePath(std::string_view path) {
    return canonicalizePath(path, false);
}

Result<std::string> canonicalizeSandboxDirectory(std::string_view path) {
    return canonicalizePath(path, true);
}

Result<std::string> canonicalizeSandboxPluginPath(std::string_view path) {
    return canonicalizeSandboxFilePath(path);
}

bool isSandboxPathWithinRoots(std::string_view path, std::span<const std::string> roots) {
    if (path.empty() || roots.empty()) {
        return false;
    }
    std::error_code error;
    const std::filesystem::path candidate =
        std::filesystem::canonical(utf8::fromString(path), error);
    if (error) {
        return false;
    }
    for (const std::string& rootText : roots) {
        if (rootText.empty()) {
            continue;
        }
        const std::filesystem::path root =
            std::filesystem::canonical(utf8::fromString(rootText), error);
        if (error) {
            continue;
        }
        auto rootIt = root.begin();
        auto candidateIt = candidate.begin();
        for (; rootIt != root.end(); ++rootIt, ++candidateIt) {
            if (candidateIt == candidate.end() || !samePathComponent(*rootIt, *candidateIt)) {
                break;
            }
        }
        if (rootIt == root.end()) {
            return true;
        }
    }
    return false;
}

} // namespace hbn::plugin::sandbox
