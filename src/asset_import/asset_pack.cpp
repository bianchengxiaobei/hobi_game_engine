#include <hbn/asset_import/asset_catalog.hpp>
#include <hbn/asset_import/asset_import.hpp>

#include <chrono>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(HBN_ASSET_IMPORT_HAS_PARCEL)
#include "parcel/pack/pack.hpp"
#endif

namespace hbn::asset_import {
namespace {

#if defined(HBN_ASSET_IMPORT_HAS_PARCEL)

std::filesystem::path Utf8Path(const std::string_view text) {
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

std::string AbsolutePath(const std::string_view value) {
    if (value.empty()) {
        return {};
    }
    std::error_code error;
    const std::filesystem::path path = std::filesystem::absolute(Utf8Path(value), error);
    return PathText(error ? Utf8Path(value) : path.lexically_normal());
}

std::string ResolvePath(const std::string_view projectRoot, const std::string_view value) {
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

std::uint64_t ElapsedMs(const std::chrono::steady_clock::time_point start) {
    const auto elapsed = std::chrono::steady_clock::now() - start;
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count());
}

bool ParseCompression(const std::string_view text, parcel::serialize::CompressionCodec* codec,
                      std::string* error) {
    if (text == "none") {
        *codec = parcel::serialize::CompressionCodec::None;
        return true;
    }
    if (text == "lz4") {
        *codec = parcel::serialize::CompressionCodec::Lz4;
        return true;
    }
    if (text == "zstd") {
        *codec = parcel::serialize::CompressionCodec::Zstd;
        return true;
    }
    *error = "unknown compression codec '" + std::string(text) + "'";
    return false;
}

void CopyReport(const parcel::pack::PackReport& report, PackSummary& result) {
    result.packageName = report.package_name;
    result.packageVersion = report.package_version;
    result.target = report.target;
    result.compression = report.compression;
    result.blockSize = report.block_size;
    result.compressionLevel = report.compression_level;
    result.assetCount = report.asset_count;
    result.mainAssetCount = report.main_asset_count;
    result.bundleCount = report.bundle_count;
    result.reusedBundleCount = report.reused_bundle_count;
    result.reusedAssetCount = report.reused_asset_count;
    result.verifiedBundleCount = report.verified_bundle_count;
    result.totalAssetBytes = report.total_asset_bytes;
    result.totalBundleBytes = report.total_bundle_bytes;
    result.manifestBytes = report.manifest_bytes;
    result.catalogBytes = report.builtin_catalog_bytes;
    result.outputVerified = report.output_verified;
    result.assetTypes.reserve(report.asset_types.size());
    for (const auto& [type, count] : report.asset_types) {
        result.assetTypes.push_back({type, count});
    }
    result.assets.reserve(report.assets.size());
    for (const parcel::pack::PackAssetReport& asset : report.assets) {
        result.assets.push_back(PackAssetSummary{asset.guid.ToHex(), asset.logical_guid.ToHex(),
                                                 asset.variant, asset.path, asset.source_path,
                                                 asset.type, asset.address, asset.main});
    }
    result.unusedAssets = report.unused_assets;
    result.zeroReferenceAssets = report.zero_reference_assets;
    result.duplicateAssets = report.duplicate_assets;
    result.warnings = report.warnings;
    result.errors = report.errors;
}

#endif

} // namespace

PackSummary runPack(const PackOptions& options) {
    PackSummary result;
    if (options.projectRoot.empty()) {
        result.error = "project root is empty";
        return result;
    }

#if defined(HBN_ASSET_IMPORT_HAS_PARCEL)
    const auto start = std::chrono::steady_clock::now();
    const std::string projectRoot = AbsolutePath(options.projectRoot);
    const std::string configPath =
        ResolvePath(projectRoot, options.configPath.empty() ? std::string_view("pack.json")
                                                            : std::string_view(options.configPath));

    auto loaded = parcel::pack::LoadPackConfig(configPath);
    if (!loaded) {
        result.error = "failed to load pack config: " + loaded.GetError().ToString();
        result.elapsedMs = ElapsedMs(start);
        return result;
    }

    parcel::pack::PackConfig config = std::move(loaded).Value();
    config.project_root = projectRoot;
    if (!options.cookedRoot.empty()) {
        config.cooked_root = ResolvePath(projectRoot, options.cookedRoot);
    }
    if (!options.outputRoot.empty()) {
        config.output_root = ResolvePath(projectRoot, options.outputRoot);
    }
    if (!options.packageName.empty()) {
        config.package_name = options.packageName;
    }
    if (!options.packageVersion.empty()) {
        config.package_version = options.packageVersion;
    }
    if (!options.target.empty()) {
        config.target = options.target;
    }
    if (!options.compression.empty() &&
        !ParseCompression(options.compression, &config.compression, &result.error)) {
        result.elapsedMs = ElapsedMs(start);
        return result;
    }
    if (options.blockSize != 0) {
        config.block_size = options.blockSize;
    }
    if (options.jobs != 0) {
        config.jobs = options.jobs;
    }
    config.clean_output = config.clean_output || options.clean;
    config.verify_output_hashes = config.verify_output_hashes || options.verifyOutput;

    auto packed = parcel::pack::RunPack(config);
    if (!packed) {
        result.error = "pack failed: " + packed.GetError().ToString();
        result.elapsedMs = ElapsedMs(start);
        return result;
    }

    result.outputDirectory = packed.Value().output_directory;
    CopyReport(packed.Value().report, result);
    if (!result.errors.empty()) {
        result.error = result.errors.front();
    } else {
        std::vector<AssetCatalogSourceAsset> catalogAssets;
        catalogAssets.reserve(result.assets.size());
        for (const PackAssetSummary& asset : result.assets) {
            catalogAssets.push_back(AssetCatalogSourceAsset{
                asset.guid, asset.sourcePath.empty() ? asset.path : asset.sourcePath, asset.address,
                asset.logicalGuid, asset.variant});
        }
        std::string catalogError;
        const std::filesystem::path catalogPath =
            Utf8Path(result.outputDirectory) / kAssetCatalogFileName;
        if (!writeAssetCatalogFile(PathText(catalogPath), buildDefaultAssetCatalog(catalogAssets),
                                   &catalogError)) {
            result.warnings.push_back("asset catalog generation failed: " + catalogError);
        }
    }
    result.elapsedMs = ElapsedMs(start);
#else
    (void)options;
    result.error = "asset pack requires the Parcel backend";
#endif
    return result;
}

VerifySummary runVerify(const VerifyOptions& options) {
    VerifySummary result;
    if (options.outputRoot.empty()) {
        result.error = "verify output root is empty";
        return result;
    }

#if defined(HBN_ASSET_IMPORT_HAS_PARCEL)
    const auto start = std::chrono::steady_clock::now();
    auto verified = parcel::pack::VerifyPackOutput(AbsolutePath(options.outputRoot));
    if (!verified) {
        result.error = "verify failed: " + verified.GetError().ToString();
    } else {
        result.bundleCount = verified.Value().bundle_count;
        result.catalogVerified = verified.Value().catalog_verified;
    }
    result.elapsedMs = ElapsedMs(start);
#else
    (void)options;
    result.error = "asset verify requires the Parcel backend";
#endif
    return result;
}

SyncSummary runSync(const SyncOptions& options) {
    SyncSummary result;
    if (options.import.dryRun) {
        result.error = "asset sync does not support dry-run";
        return result;
    }

    const auto start = std::chrono::steady_clock::now();
    result.import = runImport(options.import, options.explicitSources);
    if (!result.import.ok()) {
        result.elapsedMs = ElapsedMs(start);
        return result;
    }

    PackOptions pack = options.pack;
    pack.projectRoot = options.import.projectRoot;
    pack.cookedRoot = options.import.outputRoot;
    result.pack = runPack(pack);
    if (!result.pack.ok()) {
        result.elapsedMs = ElapsedMs(start);
        return result;
    }

    if (options.verify) {
        VerifyOptions verify;
        verify.outputRoot = result.pack.outputDirectory;
        result.verify = runVerify(verify);
        result.verifyExecuted = true;
    }
    result.elapsedMs = ElapsedMs(start);
    return result;
}

} // namespace hbn::asset_import
