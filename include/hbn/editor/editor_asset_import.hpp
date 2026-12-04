#pragma once

#include <hbn/asset/asset.hpp>
#include <hbn/asset/asset_reload.hpp>
#include <hbn/editor/editor_console.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::editor {

enum class EditorImportSourceState : std::uint8_t {
    NotImported,
    UpToDate,
    Outdated,
    Failed,
    Unsupported,
};

struct EditorImportSourceView {
    std::string path;
    std::string metaPath;
    std::string importer;
    EditorImportSourceState state = EditorImportSourceState::Unsupported;
    std::string error;
};

struct EditorImportSettingView {
    std::string name;
    std::string valueJson;
    std::string origin; // Default / Rule / Meta
};

struct EditorImportSettingsView {
    std::string importer;
    std::string settingsJson;
    std::vector<EditorImportSettingView> settings;
    std::string matchedRule;
    std::string error;

    [[nodiscard]] bool ok() const noexcept { return error.empty(); }
};

struct EditorImportRuleView {
    std::string match;
    std::string importer;
    std::string settingsJson;
};

struct EditorImportRulesView {
    std::map<std::string, std::string> defaults;
    std::vector<EditorImportRuleView> rules;
    std::string error;

    [[nodiscard]] bool ok() const noexcept { return error.empty(); }
};

struct EditorImportDependencyView {
    std::string source;
    std::vector<std::string> dependencies;
    std::vector<std::string> dependents;
};

struct EditorImportGraphView {
    std::map<std::string, std::vector<std::string>> dependencies;
    std::map<std::string, std::vector<std::string>> dependents;
    std::vector<std::string> unresolved;
    std::vector<std::vector<std::string>> cycles;
    std::string error;

    [[nodiscard]] bool ok() const noexcept { return error.empty(); }
};

struct EditorImportProgressView {
    std::string stage;
    std::uint32_t completed = 0;
    std::uint32_t total = 0;
    double fraction = 0.0;
    std::uint64_t elapsedMs = 0;
    bool running = false;
    std::string error;
};

struct EditorImportEntryView {
    std::string source;
    std::string importer;
    std::string status;
    std::string error;
    std::vector<std::string> warnings;
};

struct EditorImportSummaryView {
    std::uint32_t imported = 0;
    std::uint32_t skipped = 0;
    std::uint32_t failed = 0;
    std::uint32_t warnings = 0;
    std::uint64_t elapsedMs = 0;
    std::vector<EditorImportEntryView> entries;
    std::string error;

    [[nodiscard]] bool ok() const noexcept { return error.empty() && failed == 0; }
};

struct EditorReloadedAssetView {
    hbn::asset::AssetGuid guid;
    std::string type;
};

struct EditorAssetImportConfig {
    std::string projectRoot;
    std::string sourceRoot;
    std::string cookedRoot;
    std::string database;
    std::string importRules;
    std::string packConfig;
    std::string target = "windows";
    std::uint32_t jobs = 1;
    std::vector<std::string> variants;
    std::map<std::string, std::vector<std::string>> variantGroups;
};

[[nodiscard]] std::string_view editorImportSourceStateName(EditorImportSourceState state) noexcept;

class EditorAssetImport {
  public:
    explicit EditorAssetImport(EditorConsole& console, EditorAssetImportConfig config);
    ~EditorAssetImport();

    EditorAssetImport(const EditorAssetImport&) = delete;
    EditorAssetImport& operator=(const EditorAssetImport&) = delete;
    EditorAssetImport(EditorAssetImport&&) = delete;
    EditorAssetImport& operator=(EditorAssetImport&&) = delete;

    bool initialize(std::string* error = nullptr);
    bool refresh(std::string* error = nullptr);
    void update(double budgetMs = 0.0);

    [[nodiscard]] bool configured() const noexcept;
    [[nodiscard]] bool initialized() const noexcept;
    [[nodiscard]] bool busy() const noexcept;

    void setFilter(std::string filter);
    [[nodiscard]] const std::string& filter() const noexcept;
    [[nodiscard]] const std::vector<EditorImportSourceView>& sources() const noexcept;
    [[nodiscard]] std::vector<EditorImportSourceView> filteredSources() const;

    bool select(std::string_view sourcePath);
    [[nodiscard]] const EditorImportSourceView* selected() const noexcept;
    [[nodiscard]] std::string selectedAbsolutePath() const;
    [[nodiscard]] const EditorImportSettingsView& settings() const noexcept;
    [[nodiscard]] const EditorImportRulesView& rules() const noexcept;
    [[nodiscard]] const EditorImportGraphView& graph() const noexcept;
    [[nodiscard]] EditorImportDependencyView selectedDependencies() const;

    bool applyRulesToSelected(std::string* error = nullptr);
    // Writes a typed JSON value into the selected source's `.parcelmeta`
    // settings, or removes the meta override so rules/defaults apply again.
    bool setSelectedSetting(std::string_view name, std::string_view valueJson,
                            std::string* error = nullptr);
    bool resetSelectedSetting(std::string_view name, std::string* error = nullptr);
    bool reimportSelected(bool withDependents, std::string* error = nullptr);
    // Imports all sources, packs, and verifies. This is synchronous; the
    // editor calls it from the Import action and reports the result inline.
    bool syncPackage(std::string* error = nullptr);
    // `sources` are source-root-relative paths as produced by the watcher.
    bool reimportChangedSources(const std::vector<std::string>& sources,
                                std::string* error = nullptr);
    [[nodiscard]] std::vector<EditorReloadedAssetView>
    assetsForSources(const std::vector<std::string>& sources) const;
    bool cancel();

    using ReloadCallback =
        std::function<bool(const std::vector<std::string>& changedSources, std::string*)>;
    void setReloadCallback(ReloadCallback callback);
    // Starts the main-thread source watcher. Changed sources are imported
    // synchronously, then ReloadCallback runs (for manifest/registry reload).
    bool startWatching(std::string* error = nullptr);
    void stopWatching();
    [[nodiscard]] bool watching() const noexcept;
    [[nodiscard]] const hbn::asset::AssetReloadStatus& reloadStatus() const noexcept;

    [[nodiscard]] const EditorImportProgressView& progress() const noexcept;
    [[nodiscard]] const EditorImportSummaryView& lastImportSummary() const noexcept;

    [[nodiscard]] const EditorAssetImportConfig& config() const noexcept;
    [[nodiscard]] const std::string& status() const noexcept;
    [[nodiscard]] const std::string& error() const noexcept;

  private:
    std::vector<std::string> expandedReloadSources(const std::vector<std::string>& sources) const;

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::editor
