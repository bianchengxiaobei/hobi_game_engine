#include <hbn/asset/language_pack.hpp>

#if defined(HBN_ASSET_HAS_L10N)
#include <hbn/l10n/localization.hpp>
#endif

#if defined(HBN_HAS_PARCEL) && defined(HBN_HAS_PARCEL_SERIALIZE)
#include <parcel/assets/json.hpp>
#include <parcel/core/hash.hpp>
#include <parcel/runtime/download.hpp>
#include <parcel/serialize/manifest.hpp>
#endif

#if defined(HBN_ASSET_HAS_REMOTE)
#include <parcel/remote/win_http.hpp>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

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

#if defined(HBN_HAS_PARCEL) && defined(HBN_HAS_PARCEL_SERIALIZE)

namespace {

constexpr std::uint64_t kMaxInstallFileBytes = 1ULL << 30;
constexpr std::uint64_t kMaxInstallTotalBytes = 4ULL << 30;
constexpr std::size_t kMaxInstallFiles = 4096;
constexpr std::uintmax_t kMaxInstallManifestBytes = 8U * 1024U * 1024U;

struct InstallFile {
    std::string path;
    std::uint64_t size = 0;
    std::string sha256;
};

std::string lowerAscii(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (const char value : text) {
        const auto byte = static_cast<unsigned char>(value);
        result.push_back(byte >= 'A' && byte <= 'Z' ? static_cast<char>(byte - 'A' + 'a')
                                                    : static_cast<char>(byte));
    }
    return result;
}

bool isHexSha256(std::string_view text) {
    if (text.size() != 64) {
        return false;
    }
    for (const char value : text) {
        const bool digit = value >= '0' && value <= '9';
        const bool lower = value >= 'a' && value <= 'f';
        const bool upper = value >= 'A' && value <= 'F';
        if (!digit && !lower && !upper) {
            return false;
        }
    }
    return true;
}

bool isRejectedInstallExtension(const std::filesystem::path& path) {
    const std::string extension = lowerAscii(path.extension().string());
    static constexpr std::string_view kRejected[] = {
        ".exe", ".dll", ".so",  ".dylib", ".bat", ".cmd",
        ".com", ".msi", ".ps1", ".scr",   ".cpl", ".sys",
    };
    for (const std::string_view value : kRejected) {
        if (extension == value) {
            return true;
        }
    }
    return false;
}

bool isSafeInstallPath(std::string_view text) {
    if (text.empty() || text.back() == '/') {
        return false;
    }
    if (text.find('\\') != std::string_view::npos || text.find(':') != std::string_view::npos) {
        return false;
    }
    for (const char value : text) {
        const auto byte = static_cast<unsigned char>(value);
        if (byte < 0x20U) {
            return false;
        }
    }
    const std::filesystem::path path = pathFromUtf8(text);
    if (path.empty() || path.is_absolute() || path.has_root_name() || path.has_root_directory()) {
        return false;
    }
    for (const std::filesystem::path& component : path) {
        if (component == "." || component == "..") {
            return false;
        }
    }
    return !isRejectedInstallExtension(path);
}

bool parseInstallManifest(std::string_view text, std::vector<InstallFile>& files,
                          std::uint64_t& totalBytes, std::string& error) {
    const auto parsed = parcel::assets::ParseJson(text);
    if (!parsed) {
        error = "invalid files.json: " + parsed.GetError().ToString();
        return false;
    }
    const parcel::assets::JsonValue& root = parsed.Value();
    const parcel::assets::JsonValue* list = root.IsObject() ? root.Find("files") : nullptr;
    if (list == nullptr || !list->IsArray()) {
        error = "files.json field 'files' must be an array";
        return false;
    }
    if (list->array_value.size() > kMaxInstallFiles) {
        error = "files.json contains too many files";
        return false;
    }

    std::unordered_set<std::string> seen;
    totalBytes = 0;
    for (const parcel::assets::JsonValue& item : list->array_value) {
        if (!item.IsObject()) {
            error = "files.json entries must be objects";
            return false;
        }
        const parcel::assets::JsonValue* pathValue = item.Find("path");
        const parcel::assets::JsonValue* sizeValue = item.Find("size");
        const parcel::assets::JsonValue* hashValue = item.Find("sha256");
        if (pathValue == nullptr || !pathValue->IsString()) {
            error = "files.json entry path is invalid";
            return false;
        }
        if (!isSafeInstallPath(pathValue->string_value)) {
            error = "files.json entry path is unsafe: " + pathValue->string_value;
            return false;
        }
        if (pathValue->string_value == "files.json") {
            error = "files.json must not list itself";
            return false;
        }
        if (!seen.insert(pathValue->string_value).second) {
            error = "duplicate files.json entry: " + pathValue->string_value;
            return false;
        }
        if (sizeValue == nullptr || !sizeValue->IsNumber() ||
            !std::isfinite(sizeValue->number_value) || sizeValue->number_value < 0.0 ||
            std::floor(sizeValue->number_value) != sizeValue->number_value) {
            error = "files.json entry size is invalid";
            return false;
        }
        if (sizeValue->number_value > static_cast<double>(kMaxInstallFileBytes)) {
            error = "files.json entry is too large: " + pathValue->string_value;
            return false;
        }
        if (hashValue == nullptr || !hashValue->IsString() ||
            !isHexSha256(hashValue->string_value)) {
            error = "files.json entry sha256 is invalid: " + pathValue->string_value;
            return false;
        }
        const auto size = static_cast<std::uint64_t>(sizeValue->number_value);
        if (size > kMaxInstallTotalBytes - totalBytes) {
            error = "files.json total size is too large";
            return false;
        }
        totalBytes += size;
        files.push_back(
            InstallFile{pathValue->string_value, size, lowerAscii(hashValue->string_value)});
    }
    if (files.empty()) {
        error = "files.json contains no files";
        return false;
    }
    const auto hasPath = [&files](std::string_view path) {
        return std::any_of(files.begin(), files.end(),
                           [path](const InstallFile& file) { return file.path == path; });
    };
    if (!hasPath("locale.json")) {
        error = "files.json is missing locale.json";
        return false;
    }
    if (!hasPath("l10n.json")) {
        error = "files.json is missing l10n.json";
        return false;
    }
    return true;
}

bool parseLocaleTag(std::string_view text, std::string& tag, std::string& error) {
    const auto parsed = parcel::assets::ParseJson(text);
    if (!parsed) {
        error = "invalid locale.json: " + parsed.GetError().ToString();
        return false;
    }
    const parcel::assets::JsonValue& root = parsed.Value();
    const parcel::assets::JsonValue* value = root.IsObject() ? root.Find("tag") : nullptr;
    if (value == nullptr || !value->IsString() || !isValidLocaleTag(value->string_value)) {
        error = "locale.json tag is invalid";
        return false;
    }
    tag = value->string_value;
    return true;
}

bool readFileBytes(const std::filesystem::path& path, std::vector<std::byte>& bytes,
                   std::string& error) {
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
    if (size > kMaxInstallFileBytes) {
        error = "file is too large: " + pathToUtf8(path);
        return false;
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot open file: " + pathToUtf8(path);
        return false;
    }
    bytes.resize(static_cast<std::size_t>(size));
    if (!bytes.empty()) {
        file.read(reinterpret_cast<char*>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
    }
    if (!file) {
        error = "cannot read file: " + pathToUtf8(path);
        return false;
    }
    return true;
}

bool writeFileBytes(const std::filesystem::path& path, std::span<const std::byte> bytes,
                    std::string& error) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) {
        error = "cannot create directory: " + ec.message();
        return false;
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        error = "cannot open file for writing: " + pathToUtf8(path);
        return false;
    }
    if (!bytes.empty()) {
        file.write(reinterpret_cast<const char*>(bytes.data()),
                   static_cast<std::streamsize>(bytes.size()));
    }
    if (!file) {
        error = "cannot write file: " + pathToUtf8(path);
        return false;
    }
    return true;
}

bool verifyInstallFile(const InstallFile& file, std::span<const std::byte> bytes,
                       std::string& error) {
    if (bytes.size() != file.size) {
        error = "size mismatch for " + file.path;
        return false;
    }
    const parcel::core::Hash256 hash = parcel::core::Sha256(bytes);
    if (lowerAscii(hash.ToHex()) != file.sha256) {
        error = "sha256 mismatch for " + file.path;
        return false;
    }
    return true;
}

bool fetchWithRetries(const LanguagePackFileFetcher& fetcher, std::string_view path,
                      const LanguagePackInstallOptions& options, std::vector<std::byte>& bytes,
                      std::string& error) {
    const int retries = std::clamp(options.maxRetries, 0, 10);
    std::string lastError;
    for (int attempt = 0; attempt <= retries; ++attempt) {
        if (options.shouldCancel && options.shouldCancel()) {
            error = "language pack install canceled";
            return false;
        }
        bytes.clear();
        std::string fetchError;
        if (fetcher(path, bytes, &fetchError)) {
            return true;
        }
        lastError = fetchError.empty() ? "cannot fetch " + std::string(path) : fetchError;
        if (options.shouldCancel && options.shouldCancel()) {
            error = "language pack install canceled";
            return false;
        }
    }
    error = "failed to fetch " + std::string(path) + " after " + std::to_string(retries + 1) +
            " attempts: " + lastError;
    return false;
}

std::string nextInstallId() {
    static std::atomic<std::uint64_t> sequence{0};
    const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::to_string(now) + "-" + std::to_string(sequence.fetch_add(1));
}

void reportInstallProgress(const LanguagePackInstallOptions& options, std::string_view path,
                           std::size_t completedFiles, std::size_t totalFiles,
                           std::uint64_t completedBytes, std::uint64_t totalBytes) {
    if (!options.onProgress) {
        return;
    }
    options.onProgress(LanguagePackInstallProgress{std::string(path), completedFiles, totalFiles,
                                                   completedBytes, totalBytes});
}

std::string joinDownloadUrl(std::string_view baseUrl, std::string_view relativePath) {
    std::string result(baseUrl);
    while (!result.empty() && result.back() == '/') {
        result.pop_back();
    }
    result.push_back('/');
    constexpr char kHex[] = "0123456789ABCDEF";
    for (const char value : relativePath) {
        const auto byte = static_cast<unsigned char>(value);
        const bool unreserved = (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
                                (byte >= '0' && byte <= '9') || byte == '-' || byte == '_' ||
                                byte == '.' || byte == '~' || byte == '/';
        if (unreserved) {
            result.push_back(value);
            continue;
        }
        result.push_back('%');
        result.push_back(kHex[byte >> 4U]);
        result.push_back(kHex[byte & 0x0fU]);
    }
    return result;
}

} // namespace

bool installLanguagePackFromFetcher(const LanguagePackFileFetcher& fetcher,
                                    std::string_view languagesRoot,
                                    const LanguagePackInstallOptions& options,
                                    LanguagePackInstallResult* result, std::string* error) {
    if (result != nullptr) {
        *result = {};
    }
    if (error != nullptr) {
        error->clear();
    }
    const auto fail = [error](std::string message) {
        if (error != nullptr) {
            *error = std::move(message);
        }
        return false;
    };

    if (!fetcher) {
        return fail("language pack fetcher is empty");
    }
    if (languagesRoot.empty()) {
        return fail("language pack destination is empty");
    }

    const std::filesystem::path root = pathFromUtf8(languagesRoot);
    std::error_code ec;
    if (std::filesystem::exists(root, ec) && !std::filesystem::is_directory(root, ec)) {
        return fail("language pack destination is not a directory");
    }
    std::filesystem::create_directories(root, ec);
    if (ec) {
        return fail("cannot create language pack destination: " + ec.message());
    }

    std::vector<std::byte> filesBytes;
    std::string fetchError;
    if (!fetchWithRetries(fetcher, "files.json", options, filesBytes, fetchError)) {
        return fail(std::move(fetchError));
    }
    if (filesBytes.size() > kMaxInstallManifestBytes) {
        return fail("files.json is too large");
    }
    const std::string filesText(reinterpret_cast<const char*>(filesBytes.data()),
                                filesBytes.size());
    std::vector<InstallFile> files;
    std::uint64_t totalBytes = 0;
    if (!parseInstallManifest(filesText, files, totalBytes, fetchError)) {
        return fail(std::move(fetchError));
    }
    if (totalBytes > kMaxInstallTotalBytes - filesBytes.size()) {
        return fail("language pack total size is too large");
    }
    totalBytes += filesBytes.size();
    const std::size_t totalFiles = files.size() + 1;

    const auto localeEntry = std::find_if(files.begin(), files.end(), [](const InstallFile& file) {
        return file.path == "locale.json";
    });
    if (localeEntry == files.end()) {
        return fail("files.json is missing locale.json");
    }

    std::vector<std::byte> localeBytes;
    if (!fetchWithRetries(fetcher, "locale.json", options, localeBytes, fetchError)) {
        return fail(std::move(fetchError));
    }
    if (!verifyInstallFile(*localeEntry, localeBytes, fetchError)) {
        return fail(std::move(fetchError));
    }
    std::string tag;
    if (!parseLocaleTag(
            std::string_view(reinterpret_cast<const char*>(localeBytes.data()), localeBytes.size()),
            tag, fetchError)) {
        return fail(std::move(fetchError));
    }

    const std::string id = nextInstallId();
    const std::filesystem::path stagingParent = root / (".installing-" + id);
    const std::filesystem::path stagedPack = stagingParent / tag;
    std::filesystem::create_directories(stagedPack, ec);
    if (ec) {
        return fail("cannot create language pack staging directory: " + ec.message());
    }

    bool movedPrevious = false;
    const std::filesystem::path target = root / tag;
    const std::filesystem::path backup = root / (".backup-" + id);
    const auto cleanup = [&]() {
        std::string restoreError;
        if (movedPrevious) {
            std::error_code renameError;
            std::filesystem::rename(backup, target, renameError);
            if (renameError) {
                restoreError = "cannot restore previous language pack: " + renameError.message();
            }
        }
        std::error_code cleanupError;
        std::filesystem::remove_all(stagingParent, cleanupError);
        return restoreError;
    };
    const auto failStaged = [&](std::string message) {
        const std::string restoreError = cleanup();
        if (!restoreError.empty()) {
            message += "; " + restoreError;
        }
        return fail(std::move(message));
    };

    if (!writeFileBytes(stagedPack / "locale.json", localeBytes, fetchError)) {
        return failStaged(std::move(fetchError));
    }
    reportInstallProgress(options, "files.json", 1, totalFiles, filesBytes.size(), totalBytes);
    std::size_t completedFiles = 2;
    std::uint64_t completedBytes = filesBytes.size() + localeBytes.size();
    reportInstallProgress(options, "locale.json", completedFiles, totalFiles, completedBytes,
                          totalBytes);

    for (const InstallFile& file : files) {
        if (file.path == "locale.json") {
            continue;
        }
        std::vector<std::byte> bytes;
        if (!fetchWithRetries(fetcher, file.path, options, bytes, fetchError)) {
            return failStaged(std::move(fetchError));
        }
        if (!verifyInstallFile(file, bytes, fetchError)) {
            return failStaged(std::move(fetchError));
        }
        if (!writeFileBytes(stagedPack / pathFromUtf8(file.path), bytes, fetchError)) {
            return failStaged(std::move(fetchError));
        }
        ++completedFiles;
        completedBytes += bytes.size();
        reportInstallProgress(options, file.path, completedFiles, totalFiles, completedBytes,
                              totalBytes);
    }

    if (!writeFileBytes(stagedPack / "files.json", filesBytes, fetchError)) {
        return failStaged(std::move(fetchError));
    }
    if (options.shouldCancel && options.shouldCancel()) {
        return failStaged("language pack install canceled");
    }

    LanguagePackInfo info;
    std::string inspectError;
    if (!inspectLanguagePack(stagedPack, tag, LanguagePackSource::UserData, info, inspectError)) {
        return failStaged("installed language pack is invalid: " + inspectError);
    }
    if (options.shouldCancel && options.shouldCancel()) {
        return failStaged("language pack install canceled");
    }

    const bool targetExists = std::filesystem::exists(target, ec);
    if (ec) {
        return failStaged("cannot inspect existing language pack: " + ec.message());
    }
    if (targetExists) {
        std::filesystem::rename(target, backup, ec);
        if (ec) {
            return failStaged("cannot replace existing language pack: " + ec.message());
        }
        movedPrevious = true;
    }
    std::filesystem::rename(stagedPack, target, ec);
    if (ec) {
        return failStaged("cannot activate installed language pack: " + ec.message());
    }
    movedPrevious = false;
    std::error_code ignored;
    std::filesystem::remove_all(backup, ignored);
    std::filesystem::remove_all(stagingParent, ignored);

    if (result != nullptr) {
        result->locale = tag;
        result->path = pathToUtf8(target);
        result->files = totalFiles;
        result->bytes = totalBytes;
    }
    return true;
}

bool installLanguagePackFromDirectory(std::string_view source, std::string_view languagesRoot,
                                      const LanguagePackInstallOptions& options,
                                      LanguagePackInstallResult* result, std::string* error) {
    if (source.empty()) {
        if (error != nullptr) {
            *error = "language pack source is empty";
        }
        return false;
    }
    const std::filesystem::path sourceRoot = pathFromUtf8(source);
    std::error_code ec;
    if (!std::filesystem::is_directory(sourceRoot, ec)) {
        if (error != nullptr) {
            *error = "language pack source is not a directory";
        }
        return false;
    }
    const LanguagePackFileFetcher fetcher = [sourceRoot](std::string_view path,
                                                         std::vector<std::byte>& bytes,
                                                         std::string* fetchError) {
        std::string readError;
        if (!readFileBytes(sourceRoot / pathFromUtf8(path), bytes, readError)) {
            if (fetchError != nullptr) {
                *fetchError = std::move(readError);
            }
            return false;
        }
        return true;
    };
    return installLanguagePackFromFetcher(fetcher, languagesRoot, options, result, error);
}

bool installLanguagePackFromUrl(std::string_view baseUrl, std::string_view languagesRoot,
                                const LanguagePackInstallOptions& options,
                                LanguagePackInstallResult* result, std::string* error) {
#if defined(HBN_ASSET_HAS_REMOTE)
    if (baseUrl.empty()) {
        if (error != nullptr) {
            *error = "language pack base URL is empty";
        }
        return false;
    }
    auto transport = std::make_unique<parcel::remote::WinHttpTransport>(false);
    const std::string base(baseUrl);
    const LanguagePackFileFetcher fetcher =
        [&transport, &options, base](std::string_view path, std::vector<std::byte>& bytes,
                                     std::string* fetchError) {
            parcel::runtime::HttpRequest request;
            request.url = joinDownloadUrl(base, path);
            request.timeout = std::chrono::milliseconds(30000);
            request.should_abort = [&options] {
                return options.shouldCancel && options.shouldCancel();
            };
            auto response = transport->Send(request);
            if (!response) {
                if (fetchError != nullptr) {
                    *fetchError = "HTTP request failed: " + response.GetError().ToString();
                }
                return false;
            }
            const parcel::runtime::HttpResponse& value = response.Value();
            if (!value.IsSuccess()) {
                if (fetchError != nullptr) {
                    *fetchError =
                        "HTTP status " + std::to_string(value.status) + " for " + std::string(path);
                }
                return false;
            }
            if (value.body.size() > kMaxInstallFileBytes) {
                if (fetchError != nullptr) {
                    *fetchError = "HTTP file is too large: " + std::string(path);
                }
                return false;
            }
            bytes = value.body;
            return true;
        };
    return installLanguagePackFromFetcher(fetcher, languagesRoot, options, result, error);
#else
    (void)baseUrl;
    (void)languagesRoot;
    (void)options;
    if (result != nullptr) {
        *result = {};
    }
    if (error != nullptr) {
        *error = "remote language pack installation is unavailable on this platform";
    }
    return false;
#endif
}

#else

bool installLanguagePackFromFetcher(const LanguagePackFileFetcher&, std::string_view,
                                    const LanguagePackInstallOptions&,
                                    LanguagePackInstallResult* result, std::string* error) {
    if (result != nullptr) {
        *result = {};
    }
    if (error != nullptr) {
        *error = "language pack installation requires Parcel assets";
    }
    return false;
}

bool installLanguagePackFromDirectory(std::string_view, std::string_view,
                                      const LanguagePackInstallOptions&,
                                      LanguagePackInstallResult* result, std::string* error) {
    if (result != nullptr) {
        *result = {};
    }
    if (error != nullptr) {
        *error = "language pack installation requires Parcel assets";
    }
    return false;
}

bool installLanguagePackFromUrl(std::string_view, std::string_view,
                                const LanguagePackInstallOptions&,
                                LanguagePackInstallResult* result, std::string* error) {
    if (result != nullptr) {
        *result = {};
    }
    if (error != nullptr) {
        *error = "language pack installation requires Parcel assets";
    }
    return false;
}

#endif

} // namespace hbn::asset
