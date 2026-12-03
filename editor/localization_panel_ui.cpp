#include "localization_panel_ui.hpp"

#include <hbn/editor/editor_localization.hpp>

#include <imgui.h>

#include <algorithm>
#include <cctype>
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

} // namespace

void drawLocalizationPanel(LocalizationProject& project, LocalizationPanelState& state,
                           const LocalizationPanelConfig& config) {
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
