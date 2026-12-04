#pragma once

#include <hbn/asset/asset.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::asset {

enum class LanguagePackSource : std::uint8_t {
    Package = 0,
    UserData,
};

/// `path` is the directory whose immediate children are locale directories
/// (normally `<package>/languages` or `<userdata>/languages`).
struct LanguagePackRoot {
    std::string path;
    LanguagePackSource source = LanguagePackSource::Package;
};

/// A validated locally installed language pack.
struct LanguagePackInfo {
    std::string locale;
    std::string name;
    std::string version;
    std::string fallback;
    std::string package;
    /// Directory containing locale.json, l10n.json and the Parcel root.
    std::string path;
    /// Parcel builtin root containing manifest.bytes.
    std::string root;
    std::vector<std::string> fonts;
    LanguagePackSource source = LanguagePackSource::Package;

    LanguagePackMount mount() const { return LanguagePackMount{package, root, locale}; }
};

struct LanguagePackIssue {
    std::string locale;
    std::string path;
    std::string error;
};

struct LanguagePackScanResult {
    std::vector<LanguagePackInfo> installed;
    std::vector<LanguagePackIssue> issues;

    const LanguagePackInfo* find(std::string_view locale) const noexcept;
    const LanguagePackIssue* findIssue(std::string_view locale) const noexcept;
};

/// Scans installed packs without opening Parcel packages. A pack is installed
/// only when locale.json, l10n.json and its Parcel manifest.bytes validate.
/// User-data packs take precedence over package packs with the same locale.
/// Invalid packs are reported in `issues`; missing roots are ignored.
LanguagePackScanResult scanLanguagePacks(std::span<const LanguagePackRoot> roots);

struct LanguagePackInstallProgress {
    /// Path relative to the language pack root, using '/'.
    std::string path;
    std::size_t completedFiles = 0;
    std::size_t totalFiles = 0;
    std::uint64_t completedBytes = 0;
    std::uint64_t totalBytes = 0;
};

struct LanguagePackInstallOptions {
    /// Additional attempts after the first fetch fails.
    int maxRetries = 3;
    std::function<bool()> shouldCancel;
    std::function<void(const LanguagePackInstallProgress&)> onProgress;
};

struct LanguagePackInstallResult {
    std::string locale;
    std::string path;
    std::size_t files = 0;
    std::uint64_t bytes = 0;
};

/// Fetches one file of a language pack. `path` is a validated relative path.
using LanguagePackFileFetcher =
    std::function<bool(std::string_view path, std::vector<std::byte>& bytes, std::string* error)>;

/// Installs a language pack from a fetcher into `<languagesRoot>/<tag>`.
/// Every file listed by files.json is size/SHA-256 checked before the staged
/// pack atomically replaces the previous installation. Cancellation and fetch
/// failures leave the previous pack and remove the staging directory.
bool installLanguagePackFromFetcher(const LanguagePackFileFetcher& fetcher,
                                    std::string_view languagesRoot,
                                    const LanguagePackInstallOptions& options = {},
                                    LanguagePackInstallResult* result = nullptr,
                                    std::string* error = nullptr);

/// Installs from a local directory containing locale.json, l10n.json and files.json.
bool installLanguagePackFromDirectory(std::string_view source, std::string_view languagesRoot,
                                      const LanguagePackInstallOptions& options = {},
                                      LanguagePackInstallResult* result = nullptr,
                                      std::string* error = nullptr);

/// Downloads `files.json` and all listed files from `baseUrl` using WinHTTP.
/// Returns an error on platforms without the remote transport.
bool installLanguagePackFromUrl(std::string_view baseUrl, std::string_view languagesRoot,
                                const LanguagePackInstallOptions& options = {},
                                LanguagePackInstallResult* result = nullptr,
                                std::string* error = nullptr);

} // namespace hbn::asset