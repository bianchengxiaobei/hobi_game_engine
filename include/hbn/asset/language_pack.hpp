#pragma once

#include <hbn/asset/asset.hpp>

#include <cstdint>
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

} // namespace hbn::asset