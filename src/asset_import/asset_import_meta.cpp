#include <hbn/asset_import/asset_import.hpp>

#include <string>
#include <string_view>
#include <utility>

#if defined(HBN_ASSET_IMPORT_HAS_PARCEL)
#include "parcel/core/error.hpp"
#include "parcel/core/hash.hpp"
#include "parcel/core/path.hpp"
#include "parcel/core/platform_file.hpp"
#include "parcel/import/importers.hpp"
#include "parcel/import/meta.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#endif

namespace hbn::asset_import {
namespace {

void SetError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

} // namespace

std::string metaPathForSource(std::string_view sourcePath) {
    return std::string(sourcePath) + ".parcelmeta";
}

std::string_view sourceStateName(const SourceState state) noexcept {
    switch (state) {
    case SourceState::NotImported:
        return "not-imported";
    case SourceState::UpToDate:
        return "up-to-date";
    case SourceState::Outdated:
        return "outdated";
    case SourceState::Failed:
        return "failed";
    case SourceState::Unsupported:
        return "unsupported";
    }
    return "unknown";
}

#if defined(HBN_ASSET_IMPORT_HAS_PARCEL)
namespace {

using parcel::core::ErrorCode;

std::filesystem::path Utf8Path(std::string_view text) {
    if (text.empty()) {
        return {};
    }
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
}

std::string PathText(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

std::string LowerAscii(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](const unsigned char value) {
        return static_cast<char>(std::tolower(value));
    });
    return value;
}

bool IsMetaFile(std::string_view path) {
    const std::string_view name = parcel::core::path::FileName(path);
    return name.ends_with(".parcelmeta") || name.ends_with(".parcel.json");
}

std::string HashText(const parcel::core::Hash256& hash) {
    return hash.IsZero() ? std::string{} : "sha256:" + hash.ToHex();
}

std::optional<std::string> ProjectRelative(const std::filesystem::path& root,
                                           const std::filesystem::path& path, std::string* error) {
    std::error_code code;
    const std::filesystem::path relative = std::filesystem::relative(path, root, code);
    if (code) {
        SetError(error, "failed to resolve project-relative path: " + code.message());
        return std::nullopt;
    }
    const std::string normalized = parcel::core::path::Normalize(PathText(relative));
    if (normalized.empty() || normalized == ".." || normalized.starts_with("../")) {
        SetError(error, "path escapes the project root");
        return std::nullopt;
    }
    return normalized;
}

MetaSummary SummaryFromMeta(const parcel::import::AssetMeta& meta) {
    MetaSummary summary;
    summary.exists = true;
    summary.valid = true;
    summary.version = meta.version;
    summary.sourceGuid = meta.source_guid.ToHex();
    summary.importer = meta.importer;
    summary.importerVersion = meta.importer_version;
    summary.sourceHash = HashText(meta.source_hash);
    summary.settingsHash = HashText(meta.settings_hash);
    summary.assets.reserve(meta.assets.size());
    for (const parcel::import::MetaAsset& asset : meta.assets) {
        MetaAsset entry;
        entry.guid = asset.guid.ToHex();
        entry.type = asset.type;
        entry.role = asset.role;
        entry.localId = asset.local_id;
        summary.assets.push_back(std::move(entry));
    }
    summary.dependencies.reserve(meta.dependencies.size());
    for (const parcel::core::AssetGuid& dependency : meta.dependencies) {
        summary.dependencies.push_back(dependency.ToHex());
    }
    return summary;
}

std::string ParentDirectory(std::string_view path) {
    const std::string normalized = parcel::core::path::Normalize(path);
    const auto slash = normalized.find_last_of('/');
    if (slash == std::string::npos || slash == 0 || (slash == 2 && normalized[1] == ':')) {
        return {};
    }
    return normalized.substr(0, slash);
}

parcel::core::Result<void> WriteAtomic(std::string_view path, std::string_view text) {
    const std::string normalized = parcel::core::path::Normalize(path);
    const std::string parent = ParentDirectory(normalized);
    parcel::core::PlatformFile platform;
    if (!parent.empty()) {
        PARCEL_TRY(platform.CreateDirectories(parent));
    }
    const std::string temporary = normalized + ".tmp";
    PARCEL_TRY_DECL(std::unique_ptr<parcel::core::IFile>, file, platform.OpenWrite(temporary));
    PARCEL_TRY(parcel::core::WriteAll(*file, std::as_bytes(std::span(text.data(), text.size()))));
    PARCEL_TRY(file->Flush());
    file->Close();
    return platform.Rename(temporary, normalized, true);
}

} // namespace

SourceScanResult scanSources(const SourceScanOptions& options) {
    SourceScanResult result;
    if (options.projectRoot.empty()) {
        result.error = "project root is empty";
        return result;
    }
    if (options.sourceRoot.empty()) {
        result.error = "source root is empty";
        return result;
    }

    auto registry = parcel::import::CreateStandardImporterRegistry();
    if (!registry) {
        result.error = registry.GetError().message;
        return result;
    }

    std::error_code error;
    const std::filesystem::path root =
        std::filesystem::absolute(Utf8Path(options.projectRoot), error).lexically_normal();
    if (error) {
        result.error = "failed to resolve project root: " + error.message();
        return result;
    }
    std::filesystem::path source = Utf8Path(options.sourceRoot);
    if (source.is_relative()) {
        source = root / source;
    }
    source = std::filesystem::absolute(source, error).lexically_normal();
    if (error) {
        result.error = "failed to resolve source root: " + error.message();
        return result;
    }
    if (!std::filesystem::is_directory(source, error) || error) {
        result.error = "source root is not a directory: " + PathText(source);
        return result;
    }
    if (source != root) {
        std::string relative_error;
        if (!ProjectRelative(root, source, &relative_error)) {
            result.error = "source root must be inside the project: " + relative_error;
            return result;
        }
    }

    std::filesystem::recursive_directory_iterator iterator(
        source, std::filesystem::directory_options::skip_permission_denied, error);
    if (error) {
        result.error = "failed to scan source root: " + error.message();
        return result;
    }
    const std::filesystem::recursive_directory_iterator end;
    for (; iterator != end; iterator.increment(error)) {
        if (error) {
            result.error = "failed to scan source root: " + error.message();
            return result;
        }
        std::error_code type_error;
        if (!iterator->is_regular_file(type_error)) {
            continue;
        }
        const std::filesystem::path& file = iterator->path();
        if (IsMetaFile(PathText(file.filename()))) {
            continue;
        }

        std::string relative_error;
        const std::optional<std::string> relative = ProjectRelative(root, file, &relative_error);
        if (!relative) {
            result.error = relative_error;
            return result;
        }

        SourceRecord record;
        record.path = *relative;
        record.metaPath = metaPathForSource(record.path);
        const std::string extension =
            LowerAscii(std::string(parcel::core::path::Extension(record.path)));
        const parcel::import::IAssetImporter* importer =
            registry.Value().FindForExtension(extension);
        if (importer == nullptr) {
            record.state = SourceState::Unsupported;
            if (options.includeUnsupported) {
                result.sources.push_back(std::move(record));
            }
            continue;
        }
        record.importer = importer->Name();

        const std::filesystem::path meta_path = Utf8Path(record.metaPath);
        const std::filesystem::path absolute_meta = root / meta_path;
        const bool meta_exists = std::filesystem::exists(absolute_meta, error);
        if (error) {
            record.state = SourceState::Failed;
            record.error = "failed to stat .parcelmeta: " + error.message();
            result.sources.push_back(std::move(record));
            continue;
        }
        if (!meta_exists) {
            record.state = SourceState::NotImported;
            result.sources.push_back(std::move(record));
            continue;
        }

        auto meta = parcel::import::LoadAssetMetaFile(PathText(absolute_meta));
        if (!meta) {
            record.state = SourceState::Failed;
            record.error = meta.GetError().message;
            result.sources.push_back(std::move(record));
            continue;
        }
        record.recordedSourceHash = HashText(meta.Value().source_hash);

        auto source_hash = parcel::core::Sha256File(PathText(file));
        if (!source_hash) {
            record.state = SourceState::Failed;
            record.error = source_hash.GetError().message;
            result.sources.push_back(std::move(record));
            continue;
        }
        record.sourceHash = HashText(source_hash.Value());

        if (meta.Value().importer != importer->Name() ||
            meta.Value().importer_version != importer->Version() ||
            meta.Value().source_hash.IsZero() || meta.Value().source_hash != source_hash.Value()) {
            record.state = SourceState::Outdated;
        } else {
            record.state = SourceState::UpToDate;
        }
        result.sources.push_back(std::move(record));
    }

    std::sort(result.sources.begin(), result.sources.end(),
              [](const SourceRecord& lhs, const SourceRecord& rhs) { return lhs.path < rhs.path; });
    return result;
}

MetaDocument readMetaFile(std::string_view metaPath) {
    MetaDocument document;
    document.path = std::string(metaPath);
    if (metaPath.empty()) {
        document.summary.error = "meta path is empty";
        return document;
    }

    parcel::core::PlatformFile platform;
    auto file = platform.OpenRead(metaPath);
    if (!file) {
        if (file.GetError().code != ErrorCode::NotFound) {
            document.summary.exists = true;
            document.summary.error = file.GetError().message;
        }
        return document;
    }
    document.summary.exists = true;
    auto bytes = parcel::core::ReadAll(*file.Value());
    if (!bytes) {
        document.summary.error = bytes.GetError().message;
        return document;
    }
    document.text.assign(reinterpret_cast<const char*>(bytes.Value().data()), bytes.Value().size());

    auto meta = parcel::import::ParseAssetMeta(document.text);
    if (!meta) {
        document.summary.error = meta.GetError().message;
        return document;
    }
    document.summary = SummaryFromMeta(meta.Value());
    return document;
}

bool writeMetaFile(std::string_view metaPath, std::string_view text, std::string* error) {
    SetError(error, {});
    if (metaPath.empty()) {
        SetError(error, "meta path is empty");
        return false;
    }
    if (text.empty()) {
        SetError(error, "meta text is empty");
        return false;
    }
    auto meta = parcel::import::ParseAssetMeta(text);
    if (!meta) {
        SetError(error, meta.GetError().message);
        return false;
    }
    auto written = WriteAtomic(metaPath, text);
    if (!written) {
        SetError(error, written.GetError().message);
        return false;
    }
    return true;
}

#else

SourceScanResult scanSources(const SourceScanOptions&) {
    SourceScanResult result;
    result.error = "asset import source scan requires the Parcel backend";
    return result;
}

MetaDocument readMetaFile(std::string_view metaPath) {
    MetaDocument document;
    document.path = std::string(metaPath);
    document.summary.error = "asset import meta requires the Parcel backend";
    return document;
}

bool writeMetaFile(std::string_view, std::string_view, std::string* error) {
    SetError(error, "asset import meta requires the Parcel backend");
    return false;
}

#endif

} // namespace hbn::asset_import
