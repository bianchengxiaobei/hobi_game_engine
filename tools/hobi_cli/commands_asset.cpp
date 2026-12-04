#include "commands.hpp"

#if defined(HBN_CLI_HAS_ASSET_IMPORT)
#include <hbn/asset_import/asset_import.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hobi::cli {
namespace {

Response relabel(Response response, const std::string& command) {
    if (JsonValue* value = mutableMember(response.json, "command"); value != nullptr) {
        *value = makeString(command);
    }
    return response;
}

std::optional<std::uint32_t> parseJobs(const std::string_view text) {
    const std::optional<int> parsed = parseInt(text);
    if (!parsed.has_value() || *parsed <= 0) {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(*parsed);
}

std::string resolveOptional(const hbn::editor::ProjectConfig& project, const std::string& value) {
    return value.empty() ? std::string{} : project.resolve(value);
}

bool hasShaderBuildOptions(const Options& options) {
    return options.has("shader-build-python") || options.has("shader-build-script") ||
           options.has("shader-build-shaderc") || options.has("shader-build-bgfx-src") ||
           options.has("shader-build-root");
}

JsonValue importEntryJson(const hbn::asset_import::ImportEntry& entry) {
    JsonValue result = makeObject();
    addMember(result, "source", makeString(entry.source));
    addMember(result, "importer", makeString(entry.importer));
    addMember(result, "importerVersion", makeNumber(entry.importerVersion));
    addMember(result, "settingsHash", makeString(entry.settingsHash));
    addMember(result, "status", makeString(entry.status));
    if (!entry.error.empty()) {
        addMember(result, "error", makeString(entry.error));
    }
    JsonValue assets = makeArray();
    for (const std::string& asset : entry.assets) {
        addElement(assets, makeString(asset));
    }
    addMember(result, "assets", std::move(assets));
    JsonValue warnings = makeArray();
    for (const std::string& warning : entry.warnings) {
        addElement(warnings, makeString(warning));
    }
    addMember(result, "warnings", std::move(warnings));
    return result;
}

JsonValue importSummaryJson(const hbn::asset_import::ImportSummary& summary,
                            const hbn::asset_import::ImportOptions& options) {
    JsonValue result = makeObject();
    addMember(result, "schema", makeNumber(1));
    addMember(result, "imported", makeNumber(summary.imported));
    addMember(result, "skipped", makeNumber(summary.skipped));
    addMember(result, "failed", makeNumber(summary.failed));
    addMember(result, "warnings", makeNumber(summary.warnings));
    addMember(result, "elapsedMs", makeNumber(static_cast<double>(summary.elapsedMs)));
    addMember(result, "source", makeString(options.sourceRoot));
    addMember(result, "output", makeString(options.outputRoot));
    addMember(result, "database", makeString(options.database));
    addMember(result, "target", makeString(options.target));
    addMember(result, "dryRun", makeBool(options.dryRun));
    JsonValue entries = makeArray();
    for (const hbn::asset_import::ImportEntry& entry : summary.entries) {
        addElement(entries, importEntryJson(entry));
    }
    addMember(result, "entries", std::move(entries));
    return result;
}

JsonValue packTypeJson(const hbn::asset_import::PackAssetTypeCount& entry) {
    JsonValue result = makeObject();
    addMember(result, "type", makeString(entry.type));
    addMember(result, "count", makeNumber(entry.count));
    return result;
}

JsonValue stringArray(const std::vector<std::string>& values) {
    JsonValue result = makeArray();
    for (const std::string& value : values) {
        addElement(result, makeString(value));
    }
    return result;
}

JsonValue packSummaryJson(const hbn::asset_import::PackSummary& summary) {
    JsonValue result = makeObject();
    addMember(result, "schema", makeNumber(1));
    addMember(result, "output", makeString(summary.outputDirectory));
    addMember(result, "package", makeString(summary.packageName));
    addMember(result, "version", makeString(summary.packageVersion));
    addMember(result, "target", makeString(summary.target));
    addMember(result, "compression", makeString(summary.compression));
    addMember(result, "blockSize", makeNumber(summary.blockSize));
    addMember(result, "compressionLevel", makeNumber(summary.compressionLevel));
    addMember(result, "assetCount", makeNumber(summary.assetCount));
    addMember(result, "mainAssetCount", makeNumber(summary.mainAssetCount));
    addMember(result, "bundleCount", makeNumber(summary.bundleCount));
    addMember(result, "reusedBundleCount", makeNumber(summary.reusedBundleCount));
    addMember(result, "reusedAssetCount", makeNumber(summary.reusedAssetCount));
    addMember(result, "verifiedBundleCount", makeNumber(summary.verifiedBundleCount));
    addMember(result, "totalAssetBytes", makeNumber(static_cast<double>(summary.totalAssetBytes)));
    addMember(result, "totalBundleBytes",
              makeNumber(static_cast<double>(summary.totalBundleBytes)));
    addMember(result, "manifestBytes", makeNumber(static_cast<double>(summary.manifestBytes)));
    addMember(result, "catalogBytes", makeNumber(static_cast<double>(summary.catalogBytes)));
    addMember(result, "outputVerified", makeBool(summary.outputVerified));
    JsonValue types = makeArray();
    for (const hbn::asset_import::PackAssetTypeCount& entry : summary.assetTypes) {
        addElement(types, packTypeJson(entry));
    }
    addMember(result, "assetTypes", std::move(types));
    addMember(result, "unusedAssets", stringArray(summary.unusedAssets));
    addMember(result, "zeroReferenceAssets", stringArray(summary.zeroReferenceAssets));
    addMember(result, "duplicateAssets", stringArray(summary.duplicateAssets));
    addMember(result, "warnings", stringArray(summary.warnings));
    addMember(result, "errors", stringArray(summary.errors));
    addMember(result, "elapsedMs", makeNumber(static_cast<double>(summary.elapsedMs)));
    return result;
}

JsonValue verifySummaryJson(const hbn::asset_import::VerifySummary& summary,
                            const std::string& root) {
    JsonValue result = makeObject();
    addMember(result, "schema", makeNumber(1));
    addMember(result, "root", makeString(root));
    addMember(result, "bundleCount", makeNumber(summary.bundleCount));
    addMember(result, "catalogVerified", makeBool(summary.catalogVerified));
    addMember(result, "elapsedMs", makeNumber(static_cast<double>(summary.elapsedMs)));
    return result;
}

bool fillImportOptions(const hbn::editor::ProjectConfig& project, const Options& options,
                       hbn::asset_import::ImportOptions& importOptions,
                       std::vector<std::string>& explicitSources, Response& error) {
    std::string sourceValue = options.value("source");
    if (sourceValue.empty()) {
        sourceValue = project.assets.source;
    }
    std::string outputValue = options.value("output");
    if (outputValue.empty()) {
        outputValue = project.assets.cooked;
    }
    if (sourceValue.empty() || outputValue.empty()) {
        error = failure("asset.import", "invalid_project",
                        "project must configure assets.source and assets.cooked",
                        static_cast<int>(ExitCode::Invalid));
        return false;
    }

    importOptions.projectRoot = project.projectRoot;
    importOptions.sourceRoot = project.resolve(sourceValue);
    importOptions.outputRoot = project.resolve(outputValue);
    std::string databaseValue = options.value("db");
    if (databaseValue.empty()) {
        databaseValue = options.value("database");
    }
    if (databaseValue.empty()) {
        databaseValue = project.assets.database;
    }
    importOptions.database = resolveOptional(project, databaseValue);
    importOptions.target = options.value("target", project.parcel.importConfig.target);
    if (importOptions.target.empty()) {
        importOptions.target = "windows";
    }
    importOptions.force = options.flag("force");
    importOptions.dryRun = options.dryRun();
    importOptions.shaderManifest = resolveOptional(
        project, options.value("shader-manifest", project.parcel.importConfig.shaderManifest));

    if (options.has("jobs")) {
        const std::optional<std::uint32_t> jobs = parseJobs(options.value("jobs"));
        if (!jobs.has_value()) {
            error = failure("asset.import", "invalid_argument", "--jobs must be a positive integer",
                            static_cast<int>(ExitCode::Usage));
            return false;
        }
        importOptions.jobs = *jobs;
    } else {
        importOptions.jobs =
            static_cast<std::uint32_t>(std::max(project.parcel.importConfig.jobs, 1));
    }

    if (hasShaderBuildOptions(options)) {
        hbn::asset_import::ShaderBuildOptions shaderBuild;
        shaderBuild.pythonExecutable = options.value("shader-build-python");
        shaderBuild.script = options.value("shader-build-script");
        shaderBuild.shaderc = options.value("shader-build-shaderc");
        shaderBuild.bgfxSource = options.value("shader-build-bgfx-src");
        shaderBuild.root = options.value("shader-build-root");
        if (options.has("shader-build-jobs")) {
            const std::optional<std::uint32_t> jobs = parseJobs(options.value("shader-build-jobs"));
            if (!jobs.has_value()) {
                error = failure("asset.import", "invalid_argument",
                                "--shader-build-jobs must be a positive integer",
                                static_cast<int>(ExitCode::Usage));
                return false;
            }
            shaderBuild.jobs = *jobs;
        }
        if (options.has("shader-build-timeout")) {
            const std::optional<int> timeout = parseInt(options.value("shader-build-timeout"));
            if (!timeout.has_value() || *timeout <= 0) {
                error = failure("asset.import", "invalid_argument",
                                "--shader-build-timeout must be a positive integer",
                                static_cast<int>(ExitCode::Usage));
                return false;
            }
            shaderBuild.timeoutSeconds = static_cast<std::uint32_t>(*timeout);
        }
        shaderBuild.force = options.flag("shader-build-force");
        importOptions.shaderBuild = std::move(shaderBuild);
    }

    explicitSources = options.repeatedValues("source-file");
    for (std::string& source : explicitSources) {
        source = project.resolve(source);
    }
    return true;
}

bool fillPackOptions(const hbn::editor::ProjectConfig& project, const Options& options,
                     const bool useOutputOverride, hbn::asset_import::PackOptions& packOptions,
                     Response& error) {
    std::string configValue = options.value("config");
    if (configValue.empty()) {
        configValue = project.assets.packConfig;
    }
    if (configValue.empty()) {
        configValue = project.parcel.packConfig.config;
    }
    if (configValue.empty()) {
        configValue = "pack.json";
    }

    packOptions.projectRoot = project.projectRoot;
    packOptions.configPath = project.resolve(configValue);
    if (options.has("cooked")) {
        packOptions.cookedRoot = project.resolve(options.value("cooked"));
    }
    if (useOutputOverride && options.has("output")) {
        packOptions.outputRoot = project.resolve(options.value("output"));
    }
    packOptions.packageName = options.value("package");
    packOptions.packageVersion = options.value("version");
    packOptions.target = options.value("target");
    packOptions.compression = options.value("compression");
    packOptions.clean = options.flag("clean");
    packOptions.verifyOutput = options.flag("verify-output");

    if (options.has("block-size")) {
        const std::optional<int> blockSize = parseInt(options.value("block-size"));
        if (!blockSize.has_value() || *blockSize <= 0) {
            error =
                failure("asset.pack", "invalid_argument", "--block-size must be a positive integer",
                        static_cast<int>(ExitCode::Usage));
            return false;
        }
        packOptions.blockSize = static_cast<std::uint32_t>(*blockSize);
    }
    if (options.has("jobs")) {
        const std::optional<std::uint32_t> jobs = parseJobs(options.value("jobs"));
        if (!jobs.has_value()) {
            error = failure("asset.pack", "invalid_argument", "--jobs must be a positive integer",
                            static_cast<int>(ExitCode::Usage));
            return false;
        }
        packOptions.jobs = *jobs;
    }
    return true;
}

Response importAssets(const Options& options) {
    hbn::editor::ProjectConfig project;
    Response error;
    if (!loadProject(options, project, error)) {
        return relabel(std::move(error), "asset.import");
    }

    hbn::asset_import::ImportOptions importOptions;
    std::vector<std::string> explicitSources;
    if (!fillImportOptions(project, options, importOptions, explicitSources, error)) {
        return relabel(std::move(error), "asset.import");
    }
    const hbn::asset_import::ImportSummary summary =
        hbn::asset_import::runImport(importOptions, explicitSources);
    if (!summary.error.empty()) {
        return failure("asset.import", "asset_import_failed", summary.error,
                       static_cast<int>(ExitCode::Runtime));
    }

    JsonValue result = importSummaryJson(summary, importOptions);
    Response response =
        success("asset.import", std::move(result),
                "imported " + std::to_string(summary.imported) + ", skipped " +
                    std::to_string(summary.skipped) + ", failed " + std::to_string(summary.failed));
    if (summary.failed != 0) {
        markFailure(response, "asset_import_failed",
                    std::to_string(summary.failed) + " source(s) failed to import",
                    static_cast<int>(ExitCode::Invalid));
    }
    return response;
}

Response packAssets(const Options& options) {
    hbn::editor::ProjectConfig project;
    Response error;
    if (!loadProject(options, project, error)) {
        return relabel(std::move(error), "asset.pack");
    }

    hbn::asset_import::PackOptions packOptions;
    if (!fillPackOptions(project, options, true, packOptions, error)) {
        return relabel(std::move(error), "asset.pack");
    }

    const hbn::asset_import::PackSummary summary = hbn::asset_import::runPack(packOptions);
    JsonValue result = packSummaryJson(summary);
    Response response = success("asset.pack", std::move(result),
                                "packed " + std::to_string(summary.assetCount) + " asset(s) into " +
                                    std::to_string(summary.bundleCount) + " bundle(s)");
    if (!summary.ok()) {
        markFailure(response, "asset_pack_failed",
                    summary.error.empty() ? "asset pack reported errors" : summary.error,
                    static_cast<int>(ExitCode::Invalid));
    }
    return response;
}

Response verifyAssets(const Options& options) {
    const std::string root = options.value("root");
    if (root.empty()) {
        return failure("asset.verify", "invalid_argument", "--root is required",
                       static_cast<int>(ExitCode::Usage));
    }

    hbn::asset_import::VerifyOptions verifyOptions;
    verifyOptions.outputRoot = root;
    const hbn::asset_import::VerifySummary summary = hbn::asset_import::runVerify(verifyOptions);
    JsonValue result = verifySummaryJson(summary, root);
    Response response = success("asset.verify", std::move(result),
                                "verified " + std::to_string(summary.bundleCount) + " bundle(s)");
    if (!summary.ok()) {
        markFailure(response, "asset_verify_failed", summary.error,
                    static_cast<int>(ExitCode::Invalid));
    }
    return response;
}

Response syncAssets(const Options& options) {
    hbn::editor::ProjectConfig project;
    Response error;
    if (!loadProject(options, project, error)) {
        return relabel(std::move(error), "asset.sync");
    }

    hbn::asset_import::SyncOptions syncOptions;
    if (!fillImportOptions(project, options, syncOptions.import, syncOptions.explicitSources,
                           error) ||
        !fillPackOptions(project, options, false, syncOptions.pack, error)) {
        return relabel(std::move(error), "asset.sync");
    }

    const hbn::asset_import::SyncSummary summary = hbn::asset_import::runSync(syncOptions);
    JsonValue result = makeObject();
    addMember(result, "schema", makeNumber(1));
    addMember(result, "import", importSummaryJson(summary.import, syncOptions.import));
    addMember(result, "pack", packSummaryJson(summary.pack));
    addMember(result, "verify", verifySummaryJson(summary.verify, summary.pack.outputDirectory));
    addMember(result, "verifyExecuted", makeBool(summary.verifyExecuted));
    addMember(result, "elapsedMs", makeNumber(static_cast<double>(summary.elapsedMs)));

    Response response =
        success("asset.sync", std::move(result),
                "synced " + std::to_string(summary.import.imported) + " imported, " +
                    std::to_string(summary.pack.assetCount) + " packed");
    if (!summary.error.empty()) {
        markFailure(response, "asset_sync_failed", summary.error,
                    static_cast<int>(ExitCode::Invalid));
    } else if (!summary.import.ok()) {
        markFailure(response, "asset_import_failed",
                    summary.import.error.empty() ? "asset import failed" : summary.import.error,
                    static_cast<int>(ExitCode::Invalid));
    } else if (!summary.pack.ok()) {
        markFailure(response, "asset_pack_failed",
                    summary.pack.error.empty() ? "asset pack failed" : summary.pack.error,
                    static_cast<int>(ExitCode::Invalid));
    } else if (summary.verifyExecuted && !summary.verify.ok()) {
        markFailure(response, "asset_verify_failed", summary.verify.error,
                    static_cast<int>(ExitCode::Invalid));
    }
    return response;
}

} // namespace

Response runAsset(const Options& options) {
    if (options.positionals.size() < 2U) {
        return failure("asset", "invalid_argument",
                       "asset requires a subcommand (import, pack, verify, sync)",
                       static_cast<int>(ExitCode::Usage));
    }
    const std::string& command = options.positionals[1];
    if (command == "import") {
        return importAssets(options);
    }
    if (command == "pack") {
        return packAssets(options);
    }
    if (command == "verify") {
        return verifyAssets(options);
    }
    if (command == "sync") {
        return syncAssets(options);
    }
    return failure("asset", "unknown_command", "unknown asset command: " + command,
                   static_cast<int>(ExitCode::Usage));
}

} // namespace hobi::cli

#else

namespace hobi::cli {

Response runAsset(const Options&) {
    return failure("asset", "unavailable",
                   "hbn_asset_import is not enabled in this build "
                   "(HBN_ENABLE_ASSET_IMPORT=OFF)",
                   static_cast<int>(ExitCode::Environment));
}

} // namespace hobi::cli

#endif
