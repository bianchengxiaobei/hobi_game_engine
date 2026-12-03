#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::lang_pack {

struct BuildOptions {
    std::filesystem::path basePackage;
    std::filesystem::path resourcesFile;
    std::filesystem::path catalogFile;
    std::filesystem::path sourceRoot;
    std::filesystem::path outputRoot;
    std::filesystem::path l10nFile;
    std::filesystem::path languagesManifest;
    std::string locale;
    std::string packageName;
    std::string name;
    std::string version = "1.0.0";
    std::string engine;
    std::string fallback;
    std::string defaultLocale = "zh-Hans";
    std::string baseUrl;
    std::vector<std::string> fonts;
    std::string target = "windows";
    std::uint32_t jobs = 1;
    bool force = false;
};

struct BuiltAsset {
    std::string address;
    std::string guid;
    std::string type;
};

struct BuildReport {
    std::filesystem::path languageRoot;
    std::filesystem::path assetsRoot;
    std::filesystem::path localeManifest;
    std::filesystem::path translationTable;
    std::filesystem::path filesManifest;
    std::filesystem::path languagesManifest;
    std::string packageName;
    std::uintmax_t packSize = 0;
    std::vector<BuiltAsset> assets;
    std::vector<std::string> skipped;
};

/// Builds a language Parcel package whose localized assets keep the base
/// package address and GUID. The output is <outputRoot>/<locale>/assets plus
/// locale.json, l10n.json and files.json. languages.json is written to
/// options.languagesManifest or outputRoot.parent_path()/languages.json.
bool buildLanguagePack(const BuildOptions& options, BuildReport& report,
                       std::string* error = nullptr);

std::string defaultPackageName(std::string_view locale);

} // namespace hbn::lang_pack