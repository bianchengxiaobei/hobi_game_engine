#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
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
    bool importRules = false;
    bool dependencyGraph = false;
    bool pack = false;
    bool packVerify = false;
    bool assetSync = false;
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

struct ShaderBuildOptions {
    std::string pythonExecutable;
    std::string script;
    std::string shaderc;
    std::string bgfxSource;
    std::string root;
    std::uint32_t jobs = 0;
    std::uint32_t timeoutSeconds = 1800;
    bool force = false;
};

// Paths may be absolute or relative to projectRoot. Explicit sources are
// resolved by the backend and override the default recursive source scan.
struct ImportOptions {
    std::string projectRoot;
    std::string sourceRoot;
    std::string outputRoot;
    std::string database;
    std::string target = "windows";
    std::string shaderManifest;
    std::optional<ShaderBuildOptions> shaderBuild;
    std::uint32_t jobs = 1;
    bool force = false;
    bool dryRun = false;
};

struct ImportEntry {
    std::string source; // Project-relative, forward-slash UTF-8.
    std::string importer;
    std::uint32_t importerVersion = 0;
    std::string settingsHash;
    std::string status;
    std::string error;
    std::vector<std::string> assets;
    std::vector<std::string> warnings;
};

struct ImportSummary {
    std::uint32_t imported = 0;
    std::uint32_t skipped = 0;
    std::uint32_t failed = 0;
    std::uint32_t warnings = 0;
    std::uint64_t elapsedMs = 0;
    std::vector<ImportEntry> entries;
    std::string error; // Fatal import error; per-source failures use entries.

    [[nodiscard]] bool ok() const noexcept { return error.empty() && failed == 0; }
};

ImportSummary runImport(const ImportOptions& options,
                        const std::vector<std::string>& explicitSources = {});

enum class JobKind : std::uint8_t { Import, Pack };
enum class JobState : std::uint8_t { Idle, Running, Succeeded, Failed, Cancelled };

struct JobProgress {
    JobKind kind = JobKind::Import;
    JobState state = JobState::Idle;
    std::string stage; // Stable stage name for UI/tests.
    std::uint32_t completed = 0;
    std::uint32_t total = 0;
    double fraction = 0.0;
    std::uint64_t elapsedMs = 0;
    std::string message;
    std::string error;
};

struct ImportJobOptions {
    ImportOptions import;
    std::vector<std::string> explicitSources;
    std::string lockPath; // Optional; defaults to <projectRoot>/.hbn_import.lock.
};

struct PackJobOptions {
    std::string projectRoot;
    std::string configPath; // Project-relative or absolute pack config.
    std::string lockPath;   // Optional; defaults to <projectRoot>/.hbn_import.lock.
};

// Empty override fields keep the value loaded from `configPath`.
struct PackOptions {
    std::string projectRoot;
    std::string configPath; // Project-relative or absolute pack config.
    std::string cookedRoot;
    std::string outputRoot;
    std::string packageName;
    std::string packageVersion;
    std::string target;
    std::string compression; // None/lz4/zstd.
    std::uint32_t blockSize = 0;
    std::uint32_t jobs = 0;
    bool clean = false;
    bool verifyOutput = false;
};

struct PackAssetTypeCount {
    std::string type;
    std::uint32_t count = 0;
};

struct PackAssetSummary {
    std::string guid;
    std::string logicalGuid;
    std::string variant;
    std::string path;
    std::string sourcePath;
    std::string type;
    std::string address;
    bool main = false;
};

struct PackSummary {
    std::string outputDirectory;
    std::string packageName;
    std::string packageVersion;
    std::string target;
    std::string compression;
    std::uint32_t blockSize = 0;
    int compressionLevel = 0;
    std::uint32_t assetCount = 0;
    std::uint32_t mainAssetCount = 0;
    std::uint32_t bundleCount = 0;
    std::uint32_t reusedBundleCount = 0;
    std::uint32_t reusedAssetCount = 0;
    std::uint32_t verifiedBundleCount = 0;
    std::uint64_t totalAssetBytes = 0;
    std::uint64_t totalBundleBytes = 0;
    std::uint64_t manifestBytes = 0;
    std::uint64_t catalogBytes = 0;
    bool outputVerified = false;
    std::vector<PackAssetTypeCount> assetTypes;
    std::vector<PackAssetSummary> assets;
    std::vector<std::string> unusedAssets;
    std::vector<std::string> zeroReferenceAssets;
    std::vector<std::string> duplicateAssets;
    std::vector<std::string> warnings;
    std::vector<std::string> errors;
    std::uint64_t elapsedMs = 0;
    std::string error; // Fatal pack error.
    [[nodiscard]] bool ok() const noexcept { return error.empty() && errors.empty(); }
};

PackSummary runPack(const PackOptions& options);

struct VerifyOptions {
    std::string outputRoot;
};

struct VerifySummary {
    std::uint32_t bundleCount = 0;
    bool catalogVerified = false;
    std::uint64_t elapsedMs = 0;
    std::string error; // Fatal verify error.
    [[nodiscard]] bool ok() const noexcept { return error.empty(); }
};

VerifySummary runVerify(const VerifyOptions& options);

struct SyncOptions {
    ImportOptions import;
    std::vector<std::string> explicitSources;
    PackOptions pack;
    bool verify = true;
};

struct SyncSummary {
    ImportSummary import;
    PackSummary pack;
    VerifySummary verify;
    bool verifyExecuted = false;
    std::uint64_t elapsedMs = 0;
    std::string error; // Invalid sync options; stage failures live in nested summaries.
    [[nodiscard]] bool ok() const noexcept {
        return error.empty() && import.ok() && pack.ok() && (!verifyExecuted || verify.ok());
    }
};

// Import, pack, then verify the freshly written package. Import failures stop
// before pack; pack failures stop before verify. `import.dryRun` is rejected.
SyncSummary runSync(const SyncOptions& options);

std::string_view jobKindName(JobKind kind) noexcept;
std::string_view jobStateName(JobState state) noexcept;

// Runs one import or pack job on a worker thread. The object is single-use;
// progress/result accessors are thread-safe. cancel() is best effort: Parcel
// import/pack is not interrupted mid-operation, so work already written remains.
class AssetJob {
  public:
    explicit AssetJob(ImportJobOptions options);
    explicit AssetJob(PackJobOptions options);
    ~AssetJob();

    AssetJob(const AssetJob&) = delete;
    AssetJob& operator=(const AssetJob&) = delete;
    AssetJob(AssetJob&&) = delete;
    AssetJob& operator=(AssetJob&&) = delete;

    // Acquires the project lock and starts the worker. Returns false for a held
    // lock, invalid options, or a previously started job.
    bool start(std::string* error = nullptr);
    bool cancel() noexcept;
    void wait();
    [[nodiscard]] bool running() const noexcept;
    [[nodiscard]] JobKind kind() const noexcept;
    [[nodiscard]] JobProgress progress() const;
    [[nodiscard]] ImportSummary importSummary() const;
    [[nodiscard]] PackSummary packSummary() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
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

enum class ImportSettingOrigin : std::uint8_t { Default, Rule, Meta };

struct ImportSetting {
    std::string name;
    std::string valueJson; // Canonical JSON value.
    ImportSettingOrigin origin = ImportSettingOrigin::Default;
};

struct ImportRule {
    std::string match; // Project-relative glob, forward slashes.
    std::string importer;
    std::string settingsJson;
};

struct ImportRules {
    std::uint32_t schema = 1;
    std::map<std::string, std::string> defaults; // importer -> settings object JSON.
    std::vector<ImportRule> rules;
    std::string error;

    [[nodiscard]] bool ok() const noexcept { return error.empty(); }
};

struct ImportSettingsResult {
    std::string importer;
    std::string settingsJson;
    std::vector<ImportSetting> settings;
    std::optional<std::size_t> matchedRuleIndex; // Most specific applied rule.
    std::string matchedRule;
    std::string error;

    [[nodiscard]] bool ok() const noexcept { return error.empty(); }
};

struct ApplyImportRulesResult {
    ImportSettingsResult settings;
    bool applied = false;
    std::string error;

    [[nodiscard]] bool ok() const noexcept { return applied && error.empty(); }
};

// Source-level graph input. GUIDs are backend-neutral hex strings; callers
// normally obtain them from ImportDB or `.parcelmeta`.
struct SourceDependencies {
    std::string source;                    // Project-relative, forward-slash UTF-8.
    std::vector<std::string> outputs;      // Asset GUIDs owned by this source.
    std::vector<std::string> dependencies; // Asset GUIDs referenced by this source.
};

struct UnresolvedDependency {
    std::string source;
    std::string guid;
};

struct DependencyGraph {
    std::vector<std::string> sources;                             // Sorted known source paths.
    std::map<std::string, std::vector<std::string>> dependencies; // source -> source
    std::map<std::string, std::vector<std::string>> dependents;   // source -> reverse
    std::vector<UnresolvedDependency> unresolved; // Referenced GUIDs with no known owner.
    std::vector<std::vector<std::string>> cycles; // Strongly connected components.
    std::string error;                            // Fatal graph construction/loading error.

    [[nodiscard]] bool ok() const noexcept { return error.empty(); }
    [[nodiscard]] bool hasCycles() const noexcept { return !cycles.empty(); }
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

// Matching rules are merged least->most specific (later wins ties); meta settings override rules,
// and rules override importer defaults. Glob syntax supports `*`, `?`, and `**`.
ImportRules parseImportRules(std::string_view text);
ImportRules loadImportRules(std::string_view path);
ImportSettingsResult resolveImportSettings(const ImportRules& rules, std::string_view sourcePath,
                                           std::string_view importer,
                                           std::string_view metaText = {});
// Patches only the meta `settings` object; unknown top-level fields are preserved.
ApplyImportRulesResult applyImportRulesToMetaFile(const ImportRules& rules,
                                                  std::string_view metaPath,
                                                  std::string_view sourcePath,
                                                  std::string_view importer);
// Replaces or removes one key in the meta `settings` object. `valueJson` must be a
// valid JSON value. Existing meta files must already satisfy the Parcel schema.
bool writeMetaSetting(std::string_view metaPath, std::string_view name, std::string_view valueJson,
                      std::string* error = nullptr);
bool eraseMetaSetting(std::string_view metaPath, std::string_view name,
                      std::string* error = nullptr);

// Dependency edges are resolved by mapping dependency GUIDs to output owners. Unknown
// GUIDs are reported in `unresolved` and do not become synthetic source nodes.
DependencyGraph buildDependencyGraph(const std::vector<SourceDependencies>& sources);
// Loads Parcel ImportDB records and builds the same source-level graph.
DependencyGraph loadDependencyGraph(std::string_view importDbPath);

// Query results are sorted and exclude the queried source. Cycle traversal is bounded.
std::vector<std::string> directDependencies(const DependencyGraph& graph, std::string_view source);
std::vector<std::string> transitiveDependencies(const DependencyGraph& graph,
                                                std::string_view source);
std::vector<std::string> affectedSources(const DependencyGraph& graph, std::string_view source);

} // namespace hbn::asset_import
