#pragma once

#include <hbn/editor/editor_localization_project.hpp>

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::editor {

struct LocalizationBuildResult {
    bool started = true;
    int exitCode = -1;
    std::string output;
    std::string error;
};

using LocalizationBuildRunner = std::function<LocalizationBuildResult(const std::string& command)>;
using LocalizationResourcePreview =
    std::function<bool(const LocalizationResourceRow& row, std::string* error)>;

struct LocalizationPanelConfig {
    std::string localizationRoot;
    std::string rmlRoot;
    std::string basePackage;
    std::string languageOutput;
    std::string languagePackTool = "hbn_lang_pack";
    std::string target = "windows";
    int jobs = 1;
    bool force = true;
    LocalizationBuildRunner runBuild;
    LocalizationResourcePreview previewResource;
    LocalizationAddressLookup assetExists;
};

struct LocalizationPanelState {
    std::string filter;
    std::string newKey;
    std::string renameKey;
    std::string selectedKey;
    std::vector<std::string> editValues;
    std::string status;
    std::string resourceFilter;
    std::string selectedResource;
    std::string buildLocale;
    std::string buildCommand;
    std::string buildStatus;
};

void drawLocalizationPanel(LocalizationProject& project, LocalizationPanelState& state,
                           const LocalizationPanelConfig& config);

} // namespace hbn::editor