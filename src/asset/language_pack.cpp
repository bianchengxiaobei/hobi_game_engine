#include <hbn/asset/language_pack.hpp>

#if defined(HBN_ASSET_HAS_L10N)
#include <hbn/l10n/localization.hpp>
#endif

#if defined(HBN_HAS_PARCEL) && defined(HBN_HAS_PARCEL_SERIALIZE)
#include <parcel/serialize/manifest.hpp>
#endif

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <unordered_map>
#include <utility>

namespace hbn::asset {

namespace {

constexpr std::uintmax_t kMaxTextFileBytes = 64U * 1024U * 1024U;

std::filesystem::path pathFromUtf8(std::string_view text) {
    std::u8string utf8;
    utf8.resize(text.size());
    for (std::size_t index = 0; index < text.size(); ++index) {
        utf8[index] = static_cast<char8_t>(static_cast<unsigned char>(text[index]));
    }
    return std::filesystem::path(utf8);
}

std::string pathToUtf8(const std::filesystem::path& path) {
    const std::u8string utf8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
}

bool isValidLocaleTag(std::string_view tag) noexcept {
    if (tag.empty()) {
        return false;
    }
    for (const char value : tag) {
        const bool alphanumeric = (value >= 'a' && value <= 'z') ||
                                  (value >= 'A' && value <= 'Z') || (value >= '0' && value <= '9');
        if (!alphanumeric && value != '-' && value != '_') {
            return false;
        }
    }
    return true;
}

bool isSafeRelativePath(std::string_view text) {
    const std::filesystem::path path = pathFromUtf8(text);
    if (path.empty() || path.is_absolute() || path.has_root_name() || path.has_root_directory()) {
        return false;
    }
    for (const std::filesystem::path& component : path) {
        if (component == "..") {
            return false;
        }
    }
    return true;
}

void addIssue(LanguagePackScanResult& result, std::string locale, std::string path,
              std::string error) {
    result.issues.push_back(
        LanguagePackIssue{std::move(locale), std::move(path), std::move(error)});
}

bool readTextFile(const std::filesystem::path& path, std::string& out, std::string& error) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) {
        error = ec ? "cannot inspect file: " + ec.message() : "missing file: " + pathToUtf8(path);
        return false;
    }
    const std::uintmax_t size = std::filesystem::file_size(path, ec);
    if (ec) {
        error = "cannot read file size: " + ec.message();
        return false;
    }
    if (size > kMaxTextFileBytes) {
        error = "file is too large: " + pathToUtf8(path);
        return false;
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot open file: " + pathToUtf8(path);
        return false;
    }
    out.assign(static_cast<std::size_t>(size), '\0');
    if (!out.empty()) {
        file.read(out.data(), static_cast<std::streamsize>(out.size()));
    }
    if (!file) {
        error = "cannot read file: " + pathToUtf8(path);
        return false;
    }
    return true;
}

bool validateManifest(const std::filesystem::path& path, std::string_view package,
                      std::string& error) {
#if defined(HBN_HAS_PARCEL) && defined(HBN_HAS_PARCEL_SERIALIZE)
    const auto result = parcel::serialize::LoadManifestFile(pathToUtf8(path), false);
    if (!result) {
        error = "invalid manifest.bytes: " + result.GetError().ToString();
        return false;
    }
    if (result.Value().PackageName() != package) {
        error = "manifest package name does not match locale.json";
        return false;
    }
    return true;
#else
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) {
        error = "missing manifest.bytes";
        return false;
    }
    if (std::filesystem::file_size(path, ec) == 0 || ec) {
        error = "manifest.bytes is empty";
        return false;
    }
    (void)package;
    return true;
#endif
}

bool inspectLanguagePack(const std::filesystem::path& packDirectory, std::string_view locale,
                         LanguagePackSource source, LanguagePackInfo& info, std::string& error) {
#if !defined(HBN_ASSET_HAS_L10N)
    (void)packDirectory;
    (void)locale;
    (void)source;
    (void)info;
    error = "localization support is unavailable";
    return false;
#else
    std::string localeJson;
    if (!readTextFile(packDirectory / "locale.json", localeJson, error)) {
        return false;
    }

    l10n::LocaleManifest manifest;
    std::string parseError;
    if (!l10n::parseLocaleManifest(localeJson, manifest, &parseError)) {
        error = "invalid locale.json: " + parseError;
        return false;
    }
    if (manifest.tag != locale) {
        error = "locale.json tag does not match the directory name";
        return false;
    }
    if (!isSafeRelativePath(manifest.root)) {
        error = "locale.json root must be a relative path inside the pack";
        return false;
    }

    const std::filesystem::path parcelRoot = packDirectory / pathFromUtf8(manifest.root);
    if (!validateManifest(parcelRoot / "manifest.bytes", manifest.package, error)) {
        return false;
    }

    std::string tableJson;
    if (!readTextFile(packDirectory / "l10n.json", tableJson, error)) {
        return false;
    }
    l10n::TranslationTable table;
    if (!l10n::parseTranslationTable(manifest.tag, tableJson, table, &parseError)) {
        error = "invalid l10n.json: " + parseError;
        return false;
    }

    std::error_code packError;
    const std::filesystem::path absolutePack = std::filesystem::absolute(packDirectory, packError);
    std::error_code rootError;
    const std::filesystem::path absoluteRoot = std::filesystem::absolute(parcelRoot, rootError);
    info.locale = manifest.tag;
    info.name = manifest.name;
    info.version = manifest.version;
    info.fallback = manifest.fallback;
    info.package = manifest.package;
    info.path =
        pathToUtf8(packError ? packDirectory.lexically_normal() : absolutePack.lexically_normal());
    info.root =
        pathToUtf8(rootError ? parcelRoot.lexically_normal() : absoluteRoot.lexically_normal());
    info.fonts = manifest.fonts;
    info.source = source;
    return true;
#endif
}

} // namespace

const LanguagePackInfo* LanguagePackScanResult::find(std::string_view locale) const noexcept {
    for (const LanguagePackInfo& info : installed) {
        if (info.locale == locale) {
            return &info;
        }
    }
    return nullptr;
}

const LanguagePackIssue* LanguagePackScanResult::findIssue(std::string_view locale) const noexcept {
    for (const LanguagePackIssue& issue : issues) {
        if (issue.locale == locale) {
            return &issue;
        }
    }
    return nullptr;
}

LanguagePackScanResult scanLanguagePacks(std::span<const LanguagePackRoot> roots) {
    LanguagePackScanResult result;
    std::unordered_map<std::string, std::size_t> installedByLocale;

    for (const LanguagePackRoot& root : roots) {
        if (root.path.empty()) {
            continue;
        }
        const std::filesystem::path rootPath = pathFromUtf8(root.path);
        std::error_code ec;
        if (!std::filesystem::exists(rootPath, ec)) {
            continue;
        }
        if (!std::filesystem::is_directory(rootPath, ec)) {
            addIssue(result, {}, pathToUtf8(rootPath), "language pack root is not a directory");
            continue;
        }

        std::filesystem::directory_iterator iterator(rootPath, ec);
        const std::filesystem::directory_iterator end;
        if (ec) {
            addIssue(result, {}, pathToUtf8(rootPath),
                     "cannot scan language pack root: " + ec.message());
            continue;
        }
        for (; iterator != end; iterator.increment(ec)) {
            if (ec) {
                addIssue(result, {}, pathToUtf8(rootPath),
                         "cannot scan language pack root: " + ec.message());
                break;
            }
            std::error_code entryError;
            if (!iterator->is_directory(entryError) || entryError) {
                continue;
            }
            const std::string locale = pathToUtf8(iterator->path().filename());
            if (locale.empty() || locale.front() == '.') {
                continue;
            }
            if (!isValidLocaleTag(locale)) {
                addIssue(result, locale, pathToUtf8(iterator->path()),
                         "invalid language pack directory name");
                continue;
            }

            LanguagePackInfo info;
            std::string error;
            if (!inspectLanguagePack(iterator->path(), locale, root.source, info, error)) {
                addIssue(result, locale, pathToUtf8(iterator->path()), std::move(error));
                continue;
            }

            const auto existing = installedByLocale.find(locale);
            if (existing == installedByLocale.end()) {
                installedByLocale.emplace(locale, result.installed.size());
                result.installed.push_back(std::move(info));
                continue;
            }

            LanguagePackInfo& installed = result.installed[existing->second];
            if (installed.source == info.source) {
                addIssue(result, locale, info.path,
                         "duplicate language pack locale '" + locale + "'");
            } else if (info.source == LanguagePackSource::UserData) {
                installed = std::move(info);
            }
        }
    }

    std::sort(result.installed.begin(), result.installed.end(),
              [](const LanguagePackInfo& left, const LanguagePackInfo& right) {
                  return left.locale < right.locale;
              });
    std::sort(result.issues.begin(), result.issues.end(),
              [](const LanguagePackIssue& left, const LanguagePackIssue& right) {
                  if (left.locale != right.locale) {
                      return left.locale < right.locale;
                  }
                  if (left.path != right.path) {
                      return left.path < right.path;
                  }
                  return left.error < right.error;
              });
    return result;
}

} // namespace hbn::asset