#pragma once

#include <hbn/editor/editor_localization_project.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace hbn::editor {

struct LocalizationPanelConfig {
    std::string localizationRoot;
    std::string rmlRoot;
};

struct LocalizationPanelState {
    std::string filter;
    std::string newKey;
    std::string renameKey;
    std::string selectedKey;
    std::vector<std::string> editValues;
    std::string status;
};

void drawLocalizationPanel(LocalizationProject& project, LocalizationPanelState& state,
                           const LocalizationPanelConfig& config);

} // namespace hbn::editor