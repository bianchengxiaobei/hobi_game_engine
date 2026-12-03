#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::asset_import {

inline constexpr std::uint32_t kApiVersion = 1;

enum class Backend : std::uint8_t { Stub, Parcel };

struct ModuleInfo {
    std::uint32_t apiVersion = kApiVersion;
    Backend backend = Backend::Stub;
};

// Capabilities are opt-in as AIP tasks land. Public headers must not expose Parcel.
struct Capabilities {
    bool parcel = false;
    bool sourceScan = false;
    bool sourceImport = false;
    bool dependencyGraph = false;
    bool pack = false;
    bool assetCatalog = false;
};

enum class SourceState : std::uint8_t { NotImported, UpToDate, Outdated, Failed, Unsupported };

struct SourceRecord {
    std::string path;     // Project-relative, forward-slash UTF-8.
    std::string metaPath; // Project-relative sibling `.parcelmeta`.
    std::string importer;
    SourceState state = SourceState::Unsupported;
    std::string sourceHash;
    std::string recordedSourceHash;
    std::string error;
};

struct SourceScanOptions {
    std::string projectRoot;
    std::string sourceRoot;
    bool includeUnsupported = true;
};

struct SourceScanResult {
    std::vector<SourceRecord> sources;
    std::string error; // Fatal scan error; per-source failures use SourceRecord::error.

    [[nodiscard]] bool ok() const noexcept { return error.empty(); }
};

struct MetaAsset {
    std::string guid;
    std::string type;
    std::string role;
    std::string localId;
};

struct MetaSummary {
    bool exists = false;
    bool valid = false;
    std::uint32_t version = 0;
    std::string sourceGuid;
    std::string importer;
    std::uint32_t importerVersion = 0;
    std::string sourceHash;   // Canonical `sha256:<hex>` form when present.
    std::string settingsHash; // Canonical `sha256:<hex>` form when present.
    std::vector<MetaAsset> assets;
    std::vector<std::string> dependencies;
    std::string error;
};

// `text` is the raw UTF-8 JSON so callers can preserve unknown fields.
struct MetaDocument {
    std::string path;
    std::string text;
    MetaSummary summary;
};

ModuleInfo moduleInfo() noexcept;
Capabilities capabilities() noexcept;
std::string_view backendName(Backend backend) noexcept;
std::string_view sourceStateName(SourceState state) noexcept;

std::string metaPathForSource(std::string_view sourcePath);
SourceScanResult scanSources(const SourceScanOptions& options);
// Missing files return exists=false and no error. Malformed files keep their raw text.
MetaDocument readMetaFile(std::string_view metaPath);
// Validates the current Parcel meta schema and replaces the file atomically.
bool writeMetaFile(std::string_view metaPath, std::string_view text, std::string* error = nullptr);

} // namespace hbn::asset_import
