#include "localization_panel_ui.hpp"

#include <hbn/editor/editor_localization.hpp>

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hbn::editor {
namespace {

int resizeCallback(ImGuiInputTextCallbackData* data) {
    if ((data->EventFlag & ImGuiInputTextFlags_CallbackResize) != 0) {
        auto* value = static_cast<std::string*>(data->UserData);
        value->resize(static_cast<std::size_t>(data->BufSize));
        data->Buf = value->data();
    }
    return 0;
}

bool inputTextString(const char* label, std::string& value, float width = 0.0F) {
    if (width > 0.0F) {
        ImGui::SetNextItemWidth(width);
    }
    value.reserve(std::max<std::size_t>(value.capacity(), 64U));
    return ImGui::InputText(label, value.data(), value.capacity() + 1U,
                            ImGuiInputTextFlags_CallbackResize, resizeCallback, &value);
}

bool inputTextMultilineString(const char* label, std::string& value, ImVec2 size) {
    value.reserve(std::max<std::size_t>(value.capacity(), 256U));
    return ImGui::InputTextMultiline(label, value.data(), value.capacity() + 1U, size,
                                     ImGuiInputTextFlags_CallbackResize, resizeCallback, &value);
}

std::string lowercase(std::string_view value);

ImVec4 resourceStatusColor(LocalizationResourceStatus status) {
    switch (status) {
    case LocalizationResourceStatus::Ok:
        return ImVec4(0.62F, 0.86F, 0.62F, 1.0F);
    case LocalizationResourceStatus::Missing:
    case LocalizationResourceStatus::MissingDefault:
        return ImVec4(0.96F, 0.52F, 0.52F, 1.0F);
    case LocalizationResourceStatus::Fallback:
        return ImVec4(0.96F, 0.72F, 0.40F, 1.0F);
    case LocalizationResourceStatus::UnknownType:
        return ImVec4(0.72F, 0.62F, 0.96F, 1.0F);
    }
    return ImGui::GetStyleColorVec4(ImGuiCol_Text);
}

bool resourceMatchesFilter(const LocalizationResourceRow& row, std::string_view filter) {
    const std::string loweredFilter = lowercase(filter);
    if (loweredFilter.empty()) {
        return true;
    }
    if (lowercase(row.address).find(loweredFilter) != std::string::npos) {
        return true;
    }
    if (lowercase(row.defaultSource).find(loweredFilter) != std::string::npos) {
        return true;
    }
    for (const std::string& source : row.sources) {
        if (lowercase(source).find(loweredFilter) != std::string::npos) {
            return true;
        }
    }
    return false;
}

bool inputTextMultilineStringReadOnly(const char* label, std::string& value, ImVec2 size) {
    value.reserve(std::max<std::size_t>(value.capacity(), 256U));
    return ImGui::InputTextMultiline(
        label, value.data(), value.capacity() + 1U, size,
        ImGuiInputTextFlags_CallbackResize | ImGuiInputTextFlags_ReadOnly, resizeCallback, &value);
}

std::string lowercase(std::string_view value) {
    std::string result(value);
    std::transform(result.begin(), result.end(), result.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });
    return result;
}

bool rowMatchesFilter(const LocalizationRow& row, std::string_view filter) {
    const std::string loweredFilter = lowercase(filter);
    if (loweredFilter.empty()) {
        return true;
    }
    if (lowercase(row.key).find(loweredFilter) != std::string::npos) {
        return true;
    }
    for (const std::string& value : row.values) {
        if (lowercase(value).find(loweredFilter) != std::string::npos) {
            return true;
        }
    }
    return false;
}

ImVec4 statusColor(LocalizationStatus status) {
    switch (status) {
    case LocalizationStatus::Translated:
        return ImVec4(0.62F, 0.86F, 0.62F, 1.0F);
    case LocalizationStatus::Missing:
        return ImVec4(0.96F, 0.52F, 0.52F, 1.0F);
    case LocalizationStatus::Extra:
        return ImVec4(0.96F, 0.72F, 0.40F, 1.0F);
    case LocalizationStatus::PlaceholderMismatch:
        return ImVec4(0.96F, 0.90F, 0.48F, 1.0F);
    }
    return ImGui::GetStyleColorVec4(ImGuiCol_Text);
}

void drawResourcesPanel(LocalizationProject& project, LocalizationPanelState& state,
                        const LocalizationPanelConfig& config) {
    const auto setStatus = [&](std::string message) { state.status = tr(message.c_str()); };

    if (!project.loaded()) {
        ImGui::TextDisabled(tr("Localization project is not loaded"));
        return;
    }

    if (ImGui::Button(tr("Reload resources"))) {
        std::string error;
        if (!project.loadResources(config.rmlRoot, &error)) {
            setStatus(std::move(error));
        } else {
            state.selectedResource.clear();
            setStatus("resources loaded");
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Save resources"))) {
        std::string error;
        setStatus(project.saveResources(&error) ? std::string("resources saved") : error);
    }
    if (!project.resourcesLoaded()) {
        ImGui::TextDisabled(tr("Resources are not loaded"));
        ImGui::TextDisabled(
            "%s",
            (std::filesystem::path(config.localizationRoot) / "resources.json").string().c_str());
        return;
    }

    LocalizationResourceValidation validation;
    project.validateResources(validation, config.assetExists);
    ImGui::Text(tr("missing default %zu  missing source %zu  fallback %zu  unknown type %zu  "
                   "missing address %zu"),
                validation.missingDefaults, validation.missingSources, validation.fallbackSources,
                validation.unknownTypes, validation.missingAddresses);
    if (!state.status.empty()) {
        ImGui::TextWrapped("%s", state.status.c_str());
    }

    ImGui::TextUnformatted(tr("filter"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(240.0F);
    inputTextString("##localization-resource-filter", state.resourceFilter);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120.0F);
    if (state.buildLocale.empty()) {
        state.buildLocale = std::string(project.defaultLocale());
    }
    inputTextString("##localization-build-locale", state.buildLocale);
    ImGui::SameLine();
    if (ImGui::Button(tr("Build language pack"))) {
        LocalizationBuildOptions options;
        options.toolPath = config.languagePackTool;
        options.basePackage = config.basePackage;
        options.outputRoot = config.languageOutput;
        options.sourceRoot = config.rmlRoot;
        options.target = config.target;
        options.jobs = config.jobs;
        options.force = config.force;
        std::string error;
        state.buildCommand = project.buildCommand(state.buildLocale, options, &error);
        if (state.buildCommand.empty()) {
            state.buildStatus = std::move(error);
            setStatus(state.buildStatus);
        } else if (!config.runBuild) {
            state.buildStatus = "language pack build runner is not configured";
            setStatus(state.buildStatus);
        } else {
            const LocalizationBuildResult result = config.runBuild(state.buildCommand);
            state.buildStatus = result.error;
            if (!result.started) {
                if (state.buildStatus.empty()) {
                    state.buildStatus = "language pack build did not start";
                }
            } else if (result.exitCode != 0) {
                if (state.buildStatus.empty()) {
                    state.buildStatus =
                        "language pack build exited with code " + std::to_string(result.exitCode);
                }
            } else if (state.buildStatus.empty()) {
                state.buildStatus = "language pack build succeeded";
            }
            if (!result.output.empty()) {
                state.buildStatus += "\n" + result.output;
            }
            setStatus(state.buildStatus);
        }
    }

    if (!state.buildCommand.empty()) {
        ImGui::TextUnformatted(tr("CLI command"));
        ImGui::SameLine();
        if (ImGui::Button(tr("Copy"))) {
            ImGui::SetClipboardText(state.buildCommand.c_str());
            setStatus("CLI command copied");
        }
        inputTextMultilineStringReadOnly("##localization-build-command", state.buildCommand,
                                         ImVec2(-1.0F, 64.0F));
    }

    const std::span<const LocalizationLocale> locales = project.locales();
    const int columnCount = 3 + static_cast<int>(locales.size()) + 1;
    constexpr ImGuiTableFlags tableFlags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                                           ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY |
                                           ImGuiTableFlags_SizingStretchProp;
    if (ImGui::BeginTable("##localization-resources", columnCount, tableFlags,
                          ImVec2(0.0F, 260.0F))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn(tr("Address"), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(tr("Type"), ImGuiTableColumnFlags_WidthFixed, 80.0F);
        ImGui::TableSetupColumn(tr("Default"), ImGuiTableColumnFlags_WidthStretch);
        for (const LocalizationLocale& locale : locales) {
            ImGui::TableSetupColumn(locale.tag.c_str(), ImGuiTableColumnFlags_WidthStretch);
        }
        ImGui::TableSetupColumn(tr("Status"), ImGuiTableColumnFlags_WidthFixed, 110.0F);
        ImGui::TableHeadersRow();

        for (const LocalizationResourceRow& row : project.resources()) {
            if (!resourceMatchesFilter(row, state.resourceFilter)) {
                continue;
            }
            ImGui::PushID(row.address.c_str());
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            if (ImGui::Selectable(row.address.c_str(), state.selectedResource == row.address,
                                  ImGuiSelectableFlags_SpanAllColumns)) {
                state.selectedResource = row.address;
            }
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(row.typeName.c_str());
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(row.defaultSource.c_str());
            std::size_t issues = 0;
            for (std::size_t index = 0; index < locales.size(); ++index) {
                ImGui::TableSetColumnIndex(static_cast<int>(index) + 3);
                ImGui::PushStyleColor(ImGuiCol_Text, resourceStatusColor(row.statuses[index]));
                ImGui::TextUnformatted(row.sources[index].empty() ? "-"
                                                                  : row.sources[index].c_str());
                ImGui::PopStyleColor();
                if (row.statuses[index] != LocalizationResourceStatus::Ok &&
                    row.statuses[index] != LocalizationResourceStatus::Fallback) {
                    ++issues;
                }
            }
            ImGui::TableSetColumnIndex(static_cast<int>(locales.size()) + 3);
            if (issues == 0) {
                ImGui::TextColored(ImVec4(0.62F, 0.86F, 0.62F, 1.0F), "%s", tr("ok"));
            } else {
                ImGui::Text(tr("%zu issue(s)"), issues);
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    if (state.selectedResource.empty()) {
        return;
    }
    const auto found = std::find_if(
        project.resources().begin(), project.resources().end(),
        [&](const LocalizationResourceRow& row) { return row.address == state.selectedResource; });
    if (found == project.resources().end()) {
        state.selectedResource.clear();
        return;
    }

    ImGui::Separator();
    ImGui::Text(tr("Selected resource: %s"), found->address.c_str());
    ImGui::Text(tr("Type: %s"), found->typeName.c_str());
    ImGui::Text(tr("Default source: %s"),
                found->defaultSource.empty() ? "-" : found->defaultSource.c_str());
    for (std::size_t index = 0; index < locales.size(); ++index) {
        ImGui::Text("%s: %s", locales[index].tag.c_str(),
                    found->sources[index].empty() ? "-" : found->sources[index].c_str());
    }
    if (config.previewResource) {
        if (ImGui::Button(tr("Preview"))) {
            std::string error;
            setStatus(config.previewResource(*found, &error)
                          ? std::string("resource preview opened")
                          : error);
        }
    } else {
        ImGui::TextDisabled(tr("Preview is not available"));
    }
}

} // namespace

void drawLocalizationPanel(LocalizationProject& project, LocalizationPanelState& state,
                           const LocalizationPanelConfig& config) {
    bool showResources = false;
    if (ImGui::BeginTabBar("##localization-tabs")) {
        if (ImGui::BeginTabItem(tr("Strings"))) {
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(tr("Resources"))) {
            showResources = true;
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    if (showResources) {
        drawResourcesPanel(project, state, config);
        return;
    }

    const auto setStatus = [&](std::string message) { state.status = tr(message.c_str()); };
    const auto clearSelection = [&]() {
        state.selectedKey.clear();
        state.renameKey.clear();
        state.editValues.clear();
    };
    const auto syncSelection = [&]() {
        const LocalizationRow* row = project.findRow(state.selectedKey);
        if (row == nullptr) {
            clearSelection();
            return;
        }
        state.renameKey = row->key;
        state.editValues = row->values;
    };
    const auto loadProject = [&]() {
        clearSelection();
        std::string error;
        if (!project.load(config.localizationRoot, &error)) {
            setStatus(std::move(error));
            return;
        }
        std::string scanError;
        if (!project.scanRmlUsage(config.rmlRoot, &scanError)) {
            setStatus("loaded; " + scanError);
            return;
        }
        setStatus("localization loaded");
    };
    const auto scanUsage = [&]() {
        std::string error;
        if (!project.scanRmlUsage(config.rmlRoot, &error)) {
            setStatus(std::move(error));
            return;
        }
        setStatus("RML usage scanned");
    };

    if (ImGui::Button(tr("Load localization"))) {
        loadProject();
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Save localization"))) {
        std::string error;
        setStatus(project.save(&error) ? std::string("localization saved") : error);
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Scan RML"))) {
        scanUsage();
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Undo")) && project.undo()) {
        clearSelection();
        setStatus("localization undo");
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Redo")) && project.redo()) {
        clearSelection();
        setStatus("localization redo");
    }

    if (!state.status.empty()) {
        ImGui::TextWrapped("%s", state.status.c_str());
    }
    if (!project.loaded()) {
        ImGui::TextDisabled(tr("Localization project is not loaded"));
        ImGui::TextDisabled("%s", config.localizationRoot.c_str());
        return;
    }
    if (project.dirty()) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.96F, 0.72F, 0.40F, 1.0F), "%s", tr("unsaved changes"));
    }

    LocalizationValidation validation;
    project.validate(validation);
    ImGui::Text(tr("missing %zu  extra %zu  placeholder %zu  unused %zu"), validation.missing,
                validation.extra, validation.placeholderMismatches, validation.unusedKeys);
    if (!validation.usageScanned) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", tr("RML usage not scanned"));
    }

    ImGui::TextUnformatted(tr("filter"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(240.0F);
    inputTextString("##localization-filter", state.filter);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(180.0F);
    inputTextString("##localization-new-key", state.newKey);
    ImGui::SameLine();
    if (ImGui::Button(tr("Add key"))) {
        std::string error;
        if (!project.addKey(state.newKey, &error)) {
            setStatus(std::move(error));
        } else {
            state.selectedKey = state.newKey;
            state.newKey.clear();
            syncSelection();
            setStatus("localization key added");
        }
    }

    const std::span<const LocalizationLocale> locales = project.locales();
    const int columnCount = 3 + static_cast<int>(locales.size());
    constexpr ImGuiTableFlags tableFlags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                                           ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY |
                                           ImGuiTableFlags_SizingStretchProp;
    if (ImGui::BeginTable("##localization-rows", columnCount, tableFlags, ImVec2(0.0F, 260.0F))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn(tr("Key"), ImGuiTableColumnFlags_WidthStretch);
        for (const LocalizationLocale& locale : locales) {
            ImGui::TableSetupColumn(locale.tag.c_str(), ImGuiTableColumnFlags_WidthStretch);
        }
        ImGui::TableSetupColumn(tr("Status"), ImGuiTableColumnFlags_WidthFixed, 110.0F);
        ImGui::TableSetupColumn(tr("Used"), ImGuiTableColumnFlags_WidthFixed, 60.0F);
        ImGui::TableHeadersRow();

        bool anyVisible = false;
        for (const LocalizationRow& row : project.rows()) {
            if (!rowMatchesFilter(row, state.filter)) {
                continue;
            }
            anyVisible = true;
            ImGui::PushID(row.key.c_str());
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            const bool selected = state.selectedKey == row.key;
            if (ImGui::Selectable(row.key.c_str(), selected, ImGuiSelectableFlags_SpanAllColumns)) {
                state.selectedKey = row.key;
                state.renameKey = row.key;
                state.editValues = row.values;
            }
            for (std::size_t index = 0; index < locales.size(); ++index) {
                ImGui::TableSetColumnIndex(static_cast<int>(index) + 1);
                ImGui::PushStyleColor(ImGuiCol_Text, statusColor(row.statuses[index]));
                if (row.values[index].empty()) {
                    ImGui::TextUnformatted("-");
                } else {
                    ImGui::TextUnformatted(row.values[index].c_str());
                }
                ImGui::PopStyleColor();
            }
            ImGui::TableSetColumnIndex(static_cast<int>(locales.size()) + 1);
            std::size_t issues = 0;
            for (const LocalizationStatus status : row.statuses) {
                if (status != LocalizationStatus::Translated) {
                    ++issues;
                }
            }
            if (issues == 0) {
                ImGui::TextColored(ImVec4(0.62F, 0.86F, 0.62F, 1.0F), "%s", tr("ok"));
            } else {
                ImGui::Text(tr("%zu issue(s)"), issues);
            }
            ImGui::TableSetColumnIndex(static_cast<int>(locales.size()) + 2);
            if (!validation.usageScanned) {
                ImGui::TextDisabled("-");
            } else if (row.usedInRml) {
                ImGui::TextUnformatted(tr("yes"));
            } else {
                ImGui::TextColored(ImVec4(0.96F, 0.52F, 0.52F, 1.0F), "%s", tr("no"));
            }
            ImGui::PopID();
        }
        if (!anyVisible) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextDisabled("%s", tr("no localization keys"));
        }
        ImGui::EndTable();
    }

    if (state.selectedKey.empty()) {
        return;
    }
    const LocalizationRow* selectedRow = project.findRow(state.selectedKey);
    if (selectedRow == nullptr) {
        clearSelection();
        return;
    }
    if (state.editValues.size() != locales.size()) {
        state.editValues = selectedRow->values;
    }

    ImGui::Separator();
    ImGui::Text(tr("Selected key: %s"), state.selectedKey.c_str());
    ImGui::SetNextItemWidth(220.0F);
    inputTextString("##localization-rename", state.renameKey);
    ImGui::SameLine();
    if (ImGui::Button(tr("Rename key"))) {
        std::string error;
        if (!project.renameKey(state.selectedKey, state.renameKey, &error)) {
            setStatus(std::move(error));
        } else {
            state.selectedKey = state.renameKey;
            syncSelection();
            setStatus("localization key renamed");
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Delete key"))) {
        std::string error;
        if (!project.removeKey(state.selectedKey, &error)) {
            setStatus(std::move(error));
        } else {
            clearSelection();
            setStatus("localization key deleted");
        }
    }

    for (std::size_t index = 0; index < locales.size(); ++index) {
        ImGui::PushID(locales[index].tag.c_str());
        ImGui::Text("%s (%s)", locales[index].tag.c_str(), locales[index].name.c_str());
        if (!locales[index].isDefault) {
            ImGui::SameLine();
            if (ImGui::SmallButton(tr("Copy default"))) {
                std::string error;
                if (!project.copyDefaultTo(locales[index].tag, &error)) {
                    setStatus(std::move(error));
                } else {
                    syncSelection();
                    setStatus("default locale copied");
                }
            }
        }
        inputTextMultilineString("##localization-value", state.editValues[index],
                                 ImVec2(-1.0F, 54.0F));
        ImGui::PopID();
    }

    if (ImGui::Button(tr("Apply"))) {
        std::string error;
        if (!project.setRowValues(state.selectedKey, state.editValues, &error)) {
            setStatus(std::move(error));
        } else {
            syncSelection();
            setStatus(project.findRow(state.selectedKey) == nullptr
                          ? std::string("localization row removed")
                          : std::string("localization row updated"));
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Revert"))) {
        syncSelection();
        setStatus("localization edits reverted");
    }

    ImGui::TextDisabled("%.*s", static_cast<int>(project.directory().size()),
                        project.directory().data());
}

} // namespace hbn::editor
