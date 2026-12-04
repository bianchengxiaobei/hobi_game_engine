#include <hbn/asset_import/asset_import.hpp>

#include <cstdio>
#include <utility>

#if defined(HBN_ASSET_IMPORT_HAS_PARCEL)
#include "parcel/import/import_db.hpp"
#include "parcel/import/importers.hpp"
#include "parcel/import/pipeline.hpp"

#include <algorithm>
#include <filesystem>
#include <set>
#include <span>
#include <string>
#endif

namespace hbn::asset_import {
namespace {

#if defined(HBN_ASSET_IMPORT_HAS_PARCEL)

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

std::string AbsolutePath(std::string_view value) {
    if (value.empty()) {
        return {};
    }
    std::error_code error;
    const std::filesystem::path path = std::filesystem::absolute(Utf8Path(value), error);
    return PathText(error ? Utf8Path(value) : path.lexically_normal());
}

std::string ResolvePath(std::string_view projectRoot, std::string_view value) {
    if (value.empty()) {
        return {};
    }
    std::error_code error;
    std::filesystem::path path = Utf8Path(value);
    if (path.is_relative()) {
        path = Utf8Path(projectRoot) / path;
    }
    path = std::filesystem::absolute(path, error);
    return PathText(error ? Utf8Path(value) : path.lexically_normal());
}

ImportEntry ConvertEntry(const parcel::import::ImportReportEntry& source) {
    ImportEntry entry;
    entry.source = source.source;
    entry.importer = source.importer;
    entry.importerVersion = source.importer_version;
    entry.settingsHash = source.settings_hash;
    entry.status = source.status;
    entry.error = source.error;
    entry.assets = source.assets;
    entry.warnings = source.warnings;
    return entry;
}

bool MergeExplicitImportDB(const std::vector<parcel::import::ImportDBRecord>& previous,
                           std::string_view database, std::string* error) {
    if (previous.empty()) {
        return true;
    }
    auto current = parcel::import::LoadImportDB(database);
    if (!current) {
        *error = current.GetError().ToString();
        return false;
    }

    std::vector<parcel::import::ImportDBRecord> merged = current.Value().records;
    for (const parcel::import::ImportDBRecord& record : previous) {
        if (current.Value().FindSource(record.source_path) == nullptr) {
            merged.push_back(record);
        }
    }
    if (merged.size() == current.Value().records.size()) {
        return true;
    }
    auto saved = parcel::import::SaveImportDB(database, merged);
    if (!saved) {
        *error = saved.GetError().ToString();
        return false;
    }
    return true;
}

#endif

} // namespace

ImportSummary runImport(const ImportOptions& options,
                        const std::vector<std::string>& explicitSources) {
    ImportSummary result;
    if (options.projectRoot.empty()) {
        result.error = "project root is empty";
        return result;
    }
    if (options.sourceRoot.empty()) {
        result.error = "source root is empty";
        return result;
    }
    if (options.outputRoot.empty()) {
        result.error = "output root is empty";
        return result;
    }
    if (options.jobs == 0) {
        result.error = "jobs must be greater than zero";
        return result;
    }

#if defined(HBN_ASSET_IMPORT_HAS_PARCEL)
    const std::string projectRoot = AbsolutePath(options.projectRoot);
    parcel::import::ImportOptions native;
    native.project_root = projectRoot;
    native.source_root = ResolvePath(projectRoot, options.sourceRoot);
    native.output_root = ResolvePath(projectRoot, options.outputRoot);
    native.target = options.target;
    native.jobs = options.jobs;
    native.force = options.force;
    native.dry_run = options.dryRun;
    native.shader_manifest = ResolvePath(projectRoot, options.shaderManifest);

    const std::string database = options.database.empty()
                                     ? PathText(Utf8Path(native.output_root) / "import.db")
                                     : ResolvePath(projectRoot, options.database);
    native.db_path = database;

    if (options.shaderBuild.has_value()) {
        const ShaderBuildOptions& source = *options.shaderBuild;
        parcel::import::ShaderBuildOptions shaderBuild;
        shaderBuild.python_executable = ResolvePath(projectRoot, source.pythonExecutable);
        shaderBuild.script = ResolvePath(projectRoot, source.script);
        shaderBuild.shaderc = ResolvePath(projectRoot, source.shaderc);
        shaderBuild.bgfx_src = ResolvePath(projectRoot, source.bgfxSource);
        shaderBuild.root = ResolvePath(projectRoot, source.root);
        shaderBuild.jobs = source.jobs;
        shaderBuild.timeout_seconds = source.timeoutSeconds;
        shaderBuild.force = source.force;
        native.shader_build = std::move(shaderBuild);
    }

    std::vector<parcel::import::ImportDBRecord> previous;
    if (!options.dryRun && !explicitSources.empty()) {
        auto previousDb = parcel::import::LoadImportDB(database);
        if (!previousDb) {
            result.error = previousDb.GetError().ToString();
            return result;
        }
        previous = std::move(previousDb.Value().records);
    }
    auto registry = parcel::import::CreateStandardImporterRegistry();
    if (!registry) {
        result.error = registry.GetError().ToString();
        return result;
    }

    std::vector<std::string> sources;
    sources.reserve(explicitSources.size());
    for (const std::string& source : explicitSources) {
        sources.push_back(ResolvePath(projectRoot, source));
    }
    auto imported =
        parcel::import::RunImport(native, std::span<const std::string>(sources), registry.Value());
    if (!imported) {
        result.error = imported.GetError().ToString();
        return result;
    }

    result.imported = imported.Value().imported;
    result.skipped = imported.Value().skipped;
    result.failed = imported.Value().failed;
    result.elapsedMs = imported.Value().elapsed_ms;
    result.entries.reserve(imported.Value().entries.size());
    for (const parcel::import::ImportReportEntry& entry : imported.Value().entries) {
        result.warnings += static_cast<std::uint32_t>(entry.warnings.size());
        result.entries.push_back(ConvertEntry(entry));
    }

    if (!options.dryRun && !explicitSources.empty()) {
        std::string mergeError;
        if (!MergeExplicitImportDB(previous, database, &mergeError)) {
            result.error = mergeError;
            return result;
        }
    }
#else
    (void)explicitSources;
    result.error = "asset import requires the Parcel backend";
#endif
    return result;
}

} // namespace hbn::asset_import
