#include <hbn/editor/editor_asset_import.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <set>
#include <system_error>
#include <utility>

#if defined(HBN_EDITOR_HAS_ASSET_IMPORT)
#include <hbn/asset_import/asset_import.hpp>
#endif

namespace hbn::editor {
namespace {

std::string lowerAscii(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](const unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });
    return value;
}

bool parseGuidHex(std::string_view text, hbn::asset::AssetGuid& guid) {
    if (text.size() != 32) {
        return false;
    }
    for (std::size_t index = 0; index < guid.bytes.size(); ++index) {
        unsigned int value = 0;
        for (std::size_t nibble = 0; nibble < 2; ++nibble) {
            const char character = text[index * 2 + nibble];
            unsigned int digit = 0;
            if (character >= '0' && character <= '9') {
                digit = static_cast<unsigned int>(character - '0');
            } else if (character >= 'a' && character <= 'f') {
                digit = static_cast<unsigned int>(character - 'a' + 10);
            } else if (character >= 'A' && character <= 'F') {
                digit = static_cast<unsigned int>(character - 'A' + 10);
            } else {
                return false;
            }
            value = (value << 4U) | digit;
        }
        guid.bytes[index] = static_cast<std::uint8_t>(value);
    }
    return true;
}

std::string absolutePath(std::string_view root, std::string_view path) {
    if (path.empty()) {
        return {};
    }
    std::filesystem::path result{std::string(path)};
    if (result.is_relative()) {
        result = std::filesystem::path(std::string(root)) / result;
    }
    return result.lexically_normal().string();
}

#if defined(HBN_EDITOR_HAS_ASSET_IMPORT)

EditorImportSourceState toEditorState(const asset_import::SourceState state) {
    switch (state) {
    case asset_import::SourceState::NotImported:
        return EditorImportSourceState::NotImported;
    case asset_import::SourceState::UpToDate:
        return EditorImportSourceState::UpToDate;
    case asset_import::SourceState::Outdated:
        return EditorImportSourceState::Outdated;
    case asset_import::SourceState::Failed:
        return EditorImportSourceState::Failed;
    case asset_import::SourceState::Unsupported:
        return EditorImportSourceState::Unsupported;
    }
    return EditorImportSourceState::Unsupported;
}

std::string_view settingOriginName(const asset_import::ImportSettingOrigin origin) {
    switch (origin) {
    case asset_import::ImportSettingOrigin::Default:
        return "Default";
    case asset_import::ImportSettingOrigin::Rule:
        return "Rule";
    case asset_import::ImportSettingOrigin::Meta:
        return "Meta";
    }
    return "Default";
}

EditorImportSettingsView toSettingsView(const asset_import::ImportSettingsResult& source) {
    EditorImportSettingsView result;
    result.importer = source.importer;
    result.settingsJson = source.settingsJson;
    result.matchedRule = source.matchedRule;
    result.error = source.error;
    result.settings.reserve(source.settings.size());
    for (const asset_import::ImportSetting& setting : source.settings) {
        result.settings.push_back(EditorImportSettingView{
            setting.name, setting.valueJson, std::string(settingOriginName(setting.origin))});
    }
    return result;
}

EditorImportSummaryView toSummaryView(const asset_import::ImportSummary& source) {
    EditorImportSummaryView result;
    result.imported = source.imported;
    result.skipped = source.skipped;
    result.failed = source.failed;
    result.warnings = source.warnings;
    result.elapsedMs = source.elapsedMs;
    result.error = source.error;
    result.entries.reserve(source.entries.size());
    for (const asset_import::ImportEntry& entry : source.entries) {
        result.entries.push_back(EditorImportEntryView{entry.source, entry.importer, entry.status,
                                                       entry.error, entry.warnings});
    }
    return result;
}

#endif

} // namespace

std::string_view editorImportSourceStateName(const EditorImportSourceState state) noexcept {
    switch (state) {
    case EditorImportSourceState::NotImported:
        return "Not imported";
    case EditorImportSourceState::UpToDate:
        return "Up to date";
    case EditorImportSourceState::Outdated:
        return "Outdated";
    case EditorImportSourceState::Failed:
        return "Failed";
    case EditorImportSourceState::Unsupported:
        return "Unsupported";
    }
    return "Unsupported";
}

struct EditorAssetImport::Impl {
    EditorConsole* console = nullptr;
    EditorAssetImportConfig config;
    std::vector<EditorImportSourceView> sources;
    EditorImportSettingsView settings;
    EditorImportRulesView rules;
    EditorImportGraphView graph;
    EditorImportProgressView progress;
    EditorImportSummaryView lastImport;
    hbn::asset::AssetHotReloadCoordinator hotReload;
    EditorAssetImport::ReloadCallback reloadCallback;
    std::string filter;
    std::string selectedPath;
    std::string status;
    std::string error;
    bool initialized = false;
#if defined(HBN_EDITOR_HAS_ASSET_IMPORT)
    asset_import::ImportRules nativeRules;
    asset_import::DependencyGraph nativeGraph;
    std::unique_ptr<asset_import::AssetJob> job;
#endif

    [[nodiscard]] const EditorImportSourceView* findSource(std::string_view path) const noexcept {
        for (const EditorImportSourceView& source : sources) {
            if (source.path == path) {
                return &source;
            }
        }
        return nullptr;
    }

    void refreshSelectedSettings() {
        settings = {};
        const EditorImportSourceView* source = findSource(selectedPath);
        if (source == nullptr) {
            return;
        }
        if (source->importer.empty()) {
            settings.error = "source is not supported by an importer";
            return;
        }
#if defined(HBN_EDITOR_HAS_ASSET_IMPORT)
        const std::string metaPath = absolutePath(config.projectRoot, source->metaPath);
        const asset_import::MetaDocument meta = asset_import::readMetaFile(metaPath);
        settings = toSettingsView(asset_import::resolveImportSettings(nativeRules, source->path,
                                                                      source->importer, meta.text));
#else
        settings.error = "asset import module is unavailable";
#endif
    }

    void selectFirstVisible() {
        const std::vector<EditorImportSourceView> visible = filteredSources();
        if (!visible.empty()) {
            selectedPath = visible.front().path;
        } else {
            selectedPath.clear();
        }
        refreshSelectedSettings();
    }

    [[nodiscard]] std::vector<EditorImportSourceView> filteredSources() const {
        if (filter.empty()) {
            return sources;
        }
        const std::string needle = lowerAscii(filter);
        std::vector<EditorImportSourceView> result;
        for (const EditorImportSourceView& source : sources) {
            if (lowerAscii(source.path).find(needle) != std::string::npos) {
                result.push_back(source);
            }
        }
        return result;
    }

    [[nodiscard]] bool configured() const noexcept {
        return !config.projectRoot.empty() && !config.sourceRoot.empty() &&
               !config.cookedRoot.empty();
    }
};

EditorAssetImport::EditorAssetImport(EditorConsole& console, EditorAssetImportConfig config)
    : impl_(std::make_unique<Impl>()) {
    impl_->console = &console;
    impl_->config = std::move(config);
}

EditorAssetImport::~EditorAssetImport() = default;

bool EditorAssetImport::configured() const noexcept { return impl_->configured(); }

bool EditorAssetImport::initialized() const noexcept { return impl_->initialized; }

bool EditorAssetImport::busy() const noexcept {
#if defined(HBN_EDITOR_HAS_ASSET_IMPORT)
    return impl_->job != nullptr && impl_->job->running();
#else
    return false;
#endif
}

bool EditorAssetImport::initialize(std::string* error) {
    impl_->initialized = false;
    if (!impl_->configured()) {
        const std::string message =
            "asset import requires project root, source root, and cooked root";
        impl_->error = message;
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }
#if !defined(HBN_EDITOR_HAS_ASSET_IMPORT)
    const std::string message = "asset import module is unavailable";
    impl_->error = message;
    if (error != nullptr) {
        *error = message;
    }
    return false;
#else
    if (!refresh(error)) {
        return false;
    }
    impl_->initialized = true;
    impl_->console->append(EditorLogSeverity::Info, "asset import panel initialized");
    return true;
#endif
}

bool EditorAssetImport::refresh(std::string* error) {
    if (!impl_->configured()) {
        const std::string message =
            "asset import requires project root, source root, and cooked root";
        impl_->error = message;
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }
#if !defined(HBN_EDITOR_HAS_ASSET_IMPORT)
    const std::string message = "asset import module is unavailable";
    impl_->error = message;
    if (error != nullptr) {
        *error = message;
    }
    return false;
#else
    impl_->error.clear();
    if (error != nullptr) {
        error->clear();
    }

    impl_->rules = {};
    impl_->nativeRules = {};
    if (!impl_->config.importRules.empty()) {
        impl_->nativeRules = asset_import::loadImportRules(
            absolutePath(impl_->config.projectRoot, impl_->config.importRules));
        impl_->rules.error = impl_->nativeRules.error;
        impl_->rules.defaults = impl_->nativeRules.defaults;
        impl_->rules.rules.reserve(impl_->nativeRules.rules.size());
        for (const asset_import::ImportRule& rule : impl_->nativeRules.rules) {
            impl_->rules.rules.push_back(
                EditorImportRuleView{rule.match, rule.importer, rule.settingsJson});
        }
    }

    asset_import::SourceScanOptions scanOptions;
    scanOptions.projectRoot = impl_->config.projectRoot;
    scanOptions.sourceRoot = impl_->config.sourceRoot;
    scanOptions.includeUnsupported = true;
    const asset_import::SourceScanResult scan = asset_import::scanSources(scanOptions);
    if (!scan.ok()) {
        impl_->error = scan.error;
        if (error != nullptr) {
            *error = scan.error;
        }
        impl_->console->append(EditorLogSeverity::Error, "asset import scan failed: " + scan.error);
        return false;
    }

    const std::string previousSelection = impl_->selectedPath;
    impl_->sources.clear();
    impl_->sources.reserve(scan.sources.size());
    std::uint32_t outdated = 0;
    std::uint32_t failed = 0;
    for (const asset_import::SourceRecord& record : scan.sources) {
        EditorImportSourceView view;
        view.path = record.path;
        view.metaPath = record.metaPath;
        view.importer = record.importer;
        view.state = toEditorState(record.state);
        view.error = record.error;
        if (view.state == EditorImportSourceState::Outdated) {
            ++outdated;
        } else if (view.state == EditorImportSourceState::Failed) {
            ++failed;
        }
        impl_->sources.push_back(std::move(view));
    }

    impl_->graph = {};
    impl_->nativeGraph = {};
    if (!impl_->config.database.empty()) {
        const std::string database =
            absolutePath(impl_->config.projectRoot, impl_->config.database);
        std::error_code filesystemError;
        if (!std::filesystem::exists(database, filesystemError) || filesystemError) {
            impl_->graph.error = "import database not found";
        } else {
            impl_->nativeGraph = asset_import::loadDependencyGraph(database);
            impl_->graph.error = impl_->nativeGraph.error;
            impl_->graph.dependencies = impl_->nativeGraph.dependencies;
            impl_->graph.dependents = impl_->nativeGraph.dependents;
            for (const asset_import::UnresolvedDependency& unresolved :
                 impl_->nativeGraph.unresolved) {
                impl_->graph.unresolved.push_back(unresolved.source + " -> " + unresolved.guid);
            }
            impl_->graph.cycles = impl_->nativeGraph.cycles;
        }
    }

    impl_->selectedPath.clear();
    if (!previousSelection.empty() && impl_->findSource(previousSelection) != nullptr) {
        impl_->selectedPath = previousSelection;
    } else if (!impl_->sources.empty()) {
        impl_->selectedPath = impl_->sources.front().path;
    }
    impl_->refreshSelectedSettings();

    impl_->status = std::to_string(impl_->sources.size()) + " sources";
    if (outdated != 0) {
        impl_->status += ", " + std::to_string(outdated) + " outdated";
    }
    if (failed != 0) {
        impl_->status += ", " + std::to_string(failed) + " failed";
    }
    if (!impl_->rules.error.empty()) {
        impl_->status += ", rules error";
    }
    if (!impl_->graph.error.empty()) {
        impl_->status += ", dependency graph unavailable";
    }
    return true;
#endif
}

void EditorAssetImport::update(double) {
    if (!busy()) {
        impl_->hotReload.update(std::chrono::steady_clock::now());
    }
#if defined(HBN_EDITOR_HAS_ASSET_IMPORT)
    if (impl_->job == nullptr) {
        return;
    }
    const asset_import::JobProgress progress = impl_->job->progress();
    impl_->progress.stage = progress.stage;
    impl_->progress.completed = progress.completed;
    impl_->progress.total = progress.total;
    impl_->progress.fraction = progress.fraction;
    impl_->progress.elapsedMs = progress.elapsedMs;
    impl_->progress.running = impl_->job->running();
    impl_->progress.error = progress.error;
    if (impl_->progress.running) {
        return;
    }

    impl_->lastImport = toSummaryView(impl_->job->importSummary());
    impl_->progress.running = false;
    impl_->job.reset();
    const std::string importError = impl_->lastImport.error;
    (void)refresh();
    if (impl_->lastImport.ok()) {
        impl_->status = "import finished";
        impl_->console->append(
            EditorLogSeverity::Info,
            "asset import finished: " + std::to_string(impl_->lastImport.imported) + " imported, " +
                std::to_string(impl_->lastImport.failed) + " failed");
    } else {
        impl_->status = "import failed";
        impl_->error = !impl_->lastImport.error.empty() ? impl_->lastImport.error
                                                        : "asset import failed; see import report";
        impl_->console->append(EditorLogSeverity::Error,
                               importError.empty() ? impl_->error
                                                   : "asset import failed: " + importError);
    }
#endif
}

void EditorAssetImport::setFilter(std::string filter) {
    impl_->filter = std::move(filter);
    if (impl_->findSource(impl_->selectedPath) == nullptr && !impl_->filter.empty()) {
        impl_->selectFirstVisible();
    }
}

const std::string& EditorAssetImport::filter() const noexcept { return impl_->filter; }

const std::vector<EditorImportSourceView>& EditorAssetImport::sources() const noexcept {
    return impl_->sources;
}

std::vector<EditorImportSourceView> EditorAssetImport::filteredSources() const {
    return impl_->filteredSources();
}

bool EditorAssetImport::select(std::string_view sourcePath) {
    if (impl_->findSource(sourcePath) == nullptr) {
        return false;
    }
    impl_->selectedPath = std::string(sourcePath);
    impl_->refreshSelectedSettings();
    return true;
}

const EditorImportSourceView* EditorAssetImport::selected() const noexcept {
    return impl_->findSource(impl_->selectedPath);
}

std::string EditorAssetImport::selectedAbsolutePath() const {
    const EditorImportSourceView* source = selected();
    return source != nullptr ? absolutePath(impl_->config.projectRoot, source->path)
                             : std::string{};
}

const EditorImportSettingsView& EditorAssetImport::settings() const noexcept {
    return impl_->settings;
}

const EditorImportRulesView& EditorAssetImport::rules() const noexcept { return impl_->rules; }

const EditorImportGraphView& EditorAssetImport::graph() const noexcept { return impl_->graph; }

EditorImportDependencyView EditorAssetImport::selectedDependencies() const {
    EditorImportDependencyView result;
    result.source = impl_->selectedPath;
    const auto dependencies = impl_->graph.dependencies.find(result.source);
    if (dependencies != impl_->graph.dependencies.end()) {
        result.dependencies = dependencies->second;
    }
    const auto dependents = impl_->graph.dependents.find(result.source);
    if (dependents != impl_->graph.dependents.end()) {
        result.dependents = dependents->second;
    }
    return result;
}

bool EditorAssetImport::applyRulesToSelected(std::string* error) {
    const EditorImportSourceView* source = selected();
    if (source == nullptr) {
        const std::string message = "select an asset source first";
        impl_->error = message;
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }
    if (source->importer.empty()) {
        const std::string message = "selected source is not supported by an importer";
        impl_->error = message;
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }
#if !defined(HBN_EDITOR_HAS_ASSET_IMPORT)
    const std::string message = "asset import module is unavailable";
    impl_->error = message;
    if (error != nullptr) {
        *error = message;
    }
    return false;
#else
    if (!impl_->nativeRules.ok()) {
        const std::string message = impl_->nativeRules.error.empty()
                                        ? "import rules are unavailable"
                                        : impl_->nativeRules.error;
        impl_->error = message;
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }
    const std::string metaPath = absolutePath(impl_->config.projectRoot, source->metaPath);
    const asset_import::ApplyImportRulesResult applied = asset_import::applyImportRulesToMetaFile(
        impl_->nativeRules, metaPath, source->path, source->importer);
    if (!applied.ok()) {
        impl_->error = applied.error.empty() ? applied.settings.error : applied.error;
        if (error != nullptr) {
            *error = impl_->error;
        }
        impl_->console->append(EditorLogSeverity::Error,
                               "apply import rules failed: " + impl_->error);
        return false;
    }
    const std::string selectedPath = impl_->selectedPath;
    if (!refresh()) {
        if (error != nullptr) {
            *error = impl_->error;
        }
        return false;
    }
    (void)select(selectedPath);
    impl_->status = "import rules applied";
    if (error != nullptr) {
        error->clear();
    }
    return true;
#endif
}

bool EditorAssetImport::setSelectedSetting(std::string_view name, std::string_view valueJson,
                                           std::string* error) {
    const EditorImportSourceView* source = selected();
    if (source == nullptr) {
        const std::string message = "select an asset source first";
        impl_->error = message;
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }
#if !defined(HBN_EDITOR_HAS_ASSET_IMPORT)
    const std::string message = "asset import module is unavailable";
    impl_->error = message;
    if (error != nullptr) {
        *error = message;
    }
    return false;
#else
    const std::string metaPath = absolutePath(impl_->config.projectRoot, source->metaPath);
    if (!asset_import::writeMetaSetting(metaPath, name, valueJson, &impl_->error)) {
        if (error != nullptr) {
            *error = impl_->error;
        }
        impl_->console->append(EditorLogSeverity::Error,
                               "write import setting failed: " + impl_->error);
        return false;
    }
    const std::string selectedPath = impl_->selectedPath;
    if (!refresh()) {
        if (error != nullptr) {
            *error = impl_->error;
        }
        return false;
    }
    (void)select(selectedPath);
    impl_->status = "import setting updated";
    if (error != nullptr) {
        error->clear();
    }
    return true;
#endif
}

bool EditorAssetImport::resetSelectedSetting(std::string_view name, std::string* error) {
    const EditorImportSourceView* source = selected();
    if (source == nullptr) {
        const std::string message = "select an asset source first";
        impl_->error = message;
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }
#if !defined(HBN_EDITOR_HAS_ASSET_IMPORT)
    const std::string message = "asset import module is unavailable";
    impl_->error = message;
    if (error != nullptr) {
        *error = message;
    }
    return false;
#else
    const std::string metaPath = absolutePath(impl_->config.projectRoot, source->metaPath);
    if (!asset_import::eraseMetaSetting(metaPath, name, &impl_->error)) {
        if (error != nullptr) {
            *error = impl_->error;
        }
        impl_->console->append(EditorLogSeverity::Error,
                               "reset import setting failed: " + impl_->error);
        return false;
    }
    const std::string selectedPath = impl_->selectedPath;
    if (!refresh()) {
        if (error != nullptr) {
            *error = impl_->error;
        }
        return false;
    }
    (void)select(selectedPath);
    impl_->status = "import setting reset";
    if (error != nullptr) {
        error->clear();
    }
    return true;
#endif
}

bool EditorAssetImport::reimportSelected(bool withDependents, std::string* error) {
    const EditorImportSourceView* source = selected();
    if (source == nullptr) {
        const std::string message = "select an asset source first";
        impl_->error = message;
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }
    if (source->importer.empty()) {
        const std::string message = "selected source is not supported by an importer";
        impl_->error = message;
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }
    if (busy()) {
        const std::string message = "an import job is already running";
        impl_->error = message;
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }
#if !defined(HBN_EDITOR_HAS_ASSET_IMPORT)
    const std::string message = "asset import module is unavailable";
    impl_->error = message;
    if (error != nullptr) {
        *error = message;
    }
    return false;
#else
    std::vector<std::string> explicitSources{source->path};
    if (withDependents) {
        if (!impl_->nativeGraph.ok()) {
            const std::string message = impl_->nativeGraph.error.empty()
                                            ? "dependency graph is unavailable"
                                            : impl_->nativeGraph.error;
            impl_->error = message;
            if (error != nullptr) {
                *error = message;
            }
            return false;
        }
        for (const std::string& affected :
             asset_import::affectedSources(impl_->nativeGraph, source->path)) {
            if (std::find(explicitSources.begin(), explicitSources.end(), affected) ==
                explicitSources.end()) {
                explicitSources.push_back(affected);
            }
        }
        std::sort(explicitSources.begin(), explicitSources.end());
    }

    asset_import::ImportJobOptions options;
    options.import.projectRoot = impl_->config.projectRoot;
    options.import.sourceRoot = impl_->config.sourceRoot;
    options.import.outputRoot = impl_->config.cookedRoot;
    options.import.database = impl_->config.database;
    options.import.target = impl_->config.target;
    options.import.jobs = impl_->config.jobs;
    options.import.force = true;
    options.explicitSources = std::move(explicitSources);
    impl_->job = std::make_unique<asset_import::AssetJob>(std::move(options));
    std::string startError;
    if (!impl_->job->start(&startError)) {
        impl_->job.reset();
        impl_->error = startError.empty() ? "import job could not start" : startError;
        if (error != nullptr) {
            *error = impl_->error;
        }
        impl_->console->append(EditorLogSeverity::Error, impl_->error);
        return false;
    }
    impl_->progress = {};
    impl_->progress.running = true;
    impl_->status = "import running";
    impl_->error.clear();
    if (error != nullptr) {
        error->clear();
    }
    return true;
#endif
}

bool EditorAssetImport::syncPackage(std::string* error) {
    if (busy()) {
        const std::string message = "an import job is already running";
        impl_->error = message;
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }
    if (impl_->config.packConfig.empty()) {
        const std::string message = "pack config is required for asset sync";
        impl_->error = message;
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }
#if !defined(HBN_EDITOR_HAS_ASSET_IMPORT)
    const std::string message = "asset import module is unavailable";
    impl_->error = message;
    if (error != nullptr) {
        *error = message;
    }
    return false;
#else
    asset_import::SyncOptions options;
    options.import.projectRoot = impl_->config.projectRoot;
    options.import.sourceRoot = impl_->config.sourceRoot;
    options.import.outputRoot = impl_->config.cookedRoot;
    options.import.database = impl_->config.database;
    options.import.target = impl_->config.target;
    options.import.jobs = impl_->config.jobs;
    options.pack.projectRoot = impl_->config.projectRoot;
    options.pack.configPath = impl_->config.packConfig;
    options.verify = true;
    const asset_import::SyncSummary summary = asset_import::runSync(options);
    impl_->lastImport = toSummaryView(summary.import);
    (void)refresh();
    if (!summary.ok()) {
        impl_->error =
            !summary.error.empty()
                ? summary.error
                : (!summary.import.error.empty()
                       ? summary.import.error
                       : (!summary.pack.error.empty() ? summary.pack.error : "asset sync failed"));
        impl_->status = "asset sync failed";
        if (error != nullptr) {
            *error = impl_->error;
        }
        impl_->console->append(EditorLogSeverity::Error, "asset sync failed: " + impl_->error);
        return false;
    }
    impl_->status = "asset sync finished";
    impl_->error.clear();
    if (error != nullptr) {
        error->clear();
    }
    impl_->console->append(EditorLogSeverity::Info,
                           "asset sync finished: " + std::to_string(summary.pack.assetCount) +
                               " assets");
    return true;
#endif
}

std::vector<std::string>
EditorAssetImport::expandedReloadSources(const std::vector<std::string>& sources) const {
    std::vector<std::string> result = sources;
#if defined(HBN_EDITOR_HAS_ASSET_IMPORT)
    if (sources.empty() || !impl_->nativeGraph.ok()) {
        return result;
    }
    const std::filesystem::path sourceRoot =
        std::filesystem::path(impl_->config.sourceRoot).lexically_normal();
    for (const std::string& source : sources) {
        const std::string projectSource =
            (sourceRoot / std::filesystem::path(source)).lexically_normal().generic_string();
        for (const std::string& affected :
             asset_import::affectedSources(impl_->nativeGraph, projectSource)) {
            const std::filesystem::path relative =
                std::filesystem::path(affected).lexically_relative(sourceRoot);
            if (relative.empty() || relative == "." ||
                relative.generic_string().starts_with("..")) {
                continue;
            }
            result.push_back(relative.generic_string());
        }
    }
#endif
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

bool EditorAssetImport::reimportChangedSources(const std::vector<std::string>& sources,
                                               std::string* error) {
    if (sources.empty()) {
        return true;
    }
    if (!impl_->configured()) {
        const std::string message = "asset import is not configured";
        impl_->error = message;
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }
#if !defined(HBN_EDITOR_HAS_ASSET_IMPORT)
    const std::string message = "asset import module is unavailable";
    impl_->error = message;
    if (error != nullptr) {
        *error = message;
    }
    return false;
#else
    asset_import::ImportOptions options;
    options.projectRoot = impl_->config.projectRoot;
    options.sourceRoot = impl_->config.sourceRoot;
    options.outputRoot = impl_->config.cookedRoot;
    options.database = impl_->config.database;
    options.target = impl_->config.target;
    options.jobs = impl_->config.jobs;
    options.force = true;
    const std::vector<std::string> expanded = expandedReloadSources(sources);
    std::vector<std::string> projectSources;
    projectSources.reserve(expanded.size());
    for (const std::string& source : expanded) {
        const std::filesystem::path path = std::filesystem::path(impl_->config.sourceRoot) / source;
        projectSources.push_back(path.generic_string());
    }
    const asset_import::ImportSummary summary = asset_import::runImport(options, projectSources);
    impl_->lastImport = toSummaryView(summary);
    (void)refresh();
    if (!summary.ok()) {
        impl_->error =
            !summary.error.empty() ? summary.error : "hot reload import failed; see import report";
        impl_->status = "hot reload failed";
        if (error != nullptr) {
            *error = impl_->error;
        }
        impl_->console->append(EditorLogSeverity::Error,
                               "hot reload import failed: " + impl_->error);
        return false;
    }
    impl_->status = "hot reload imported";
    impl_->error.clear();
    if (error != nullptr) {
        error->clear();
    }
    impl_->console->append(EditorLogSeverity::Info, "hot reload imported " +
                                                        std::to_string(summary.imported) +
                                                        " source(s)");
    return true;
#endif
}

std::vector<EditorReloadedAssetView>
EditorAssetImport::assetsForSources(const std::vector<std::string>& sources) const {
    std::vector<EditorReloadedAssetView> result;
#if defined(HBN_EDITOR_HAS_ASSET_IMPORT)
    std::set<std::string> seen;
    for (const std::string& source : sources) {
        const std::string projectSource =
            (std::filesystem::path(impl_->config.sourceRoot) / source).generic_string();
        const EditorImportSourceView* view = impl_->findSource(projectSource);
        const std::string metaPath =
            view != nullptr ? view->metaPath : asset_import::metaPathForSource(projectSource);
        const asset_import::MetaDocument document =
            asset_import::readMetaFile(absolutePath(impl_->config.projectRoot, metaPath));
        if (!document.summary.valid) {
            continue;
        }
        for (const asset_import::MetaAsset& asset : document.summary.assets) {
            hbn::asset::AssetGuid guid;
            if (!parseGuidHex(asset.guid, guid) || !seen.emplace(guid.toHex()).second) {
                continue;
            }
            result.push_back(EditorReloadedAssetView{guid, asset.type});
        }
    }
#else
    (void)sources;
#endif
    return result;
}

void EditorAssetImport::setReloadCallback(ReloadCallback callback) {
    impl_->reloadCallback = std::move(callback);
}

bool EditorAssetImport::startWatching(std::string* error) {
    if (!impl_->initialized) {
        const std::string message = "asset import is not initialized";
        impl_->error = message;
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }
    if (impl_->hotReload.running()) {
        return true;
    }
    hbn::asset::AssetReloadConfig reloadConfig;
    reloadConfig.sourceRoot = absolutePath(impl_->config.projectRoot, impl_->config.sourceRoot);
    reloadConfig.debounce = std::chrono::milliseconds(250);
    reloadConfig.retryBackoff = std::chrono::milliseconds(1000);
    const bool started = impl_->hotReload.start(
        std::move(reloadConfig),
        [this](const hbn::asset::AssetReloadBatch& batch, std::string* callbackError) {
            const std::vector<std::string> expanded = expandedReloadSources(batch.changedSources);
            if (!reimportChangedSources(batch.changedSources, callbackError)) {
                return false;
            }
            return impl_->reloadCallback ? impl_->reloadCallback(expanded, callbackError) : true;
        },
        error);
    if (started) {
        impl_->status = "watching source root";
    }
    return started;
}

void EditorAssetImport::stopWatching() {
    if (!impl_->hotReload.running()) {
        return;
    }
    impl_->hotReload.stop();
    impl_->status = "source watcher stopped";
}

bool EditorAssetImport::watching() const noexcept { return impl_->hotReload.running(); }

const hbn::asset::AssetReloadStatus& EditorAssetImport::reloadStatus() const noexcept {
    return impl_->hotReload.status();
}

bool EditorAssetImport::cancel() {
#if defined(HBN_EDITOR_HAS_ASSET_IMPORT)
    if (impl_->job == nullptr || !impl_->job->running()) {
        return false;
    }
    impl_->job->cancel();
    impl_->status = "canceling import";
    return true;
#else
    return false;
#endif
}

const EditorImportProgressView& EditorAssetImport::progress() const noexcept {
    return impl_->progress;
}

const EditorImportSummaryView& EditorAssetImport::lastImportSummary() const noexcept {
    return impl_->lastImport;
}

const EditorAssetImportConfig& EditorAssetImport::config() const noexcept { return impl_->config; }

const std::string& EditorAssetImport::status() const noexcept { return impl_->status; }

const std::string& EditorAssetImport::error() const noexcept { return impl_->error; }

} // namespace hbn::editor
