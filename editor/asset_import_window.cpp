#include "asset_import_window.hpp"

#include <hbn/editor/editor_localization.hpp>
#include <hbn/platform/platform.hpp>

#include <imgui.h>

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hbn::editor {
namespace {

void copyText(std::array<char, 256>& buffer, std::string_view value) {
    const std::size_t count = std::min(buffer.size() - 1U, value.size());
    std::memcpy(buffer.data(), value.data(), count);
    buffer[count] = '\0';
}

std::string unquoteJsonString(std::string_view json) {
    if (json.size() < 2 || json.front() != '"' || json.back() != '"') {
        return std::string(json);
    }
    std::string result;
    result.reserve(json.size() - 2);
    for (std::size_t index = 1; index + 1 < json.size(); ++index) {
        if (json[index] == '\\' && index + 1 < json.size() - 1) {
            const char escaped = json[++index];
            switch (escaped) {
            case 'b':
                result.push_back('\b');
                break;
            case 'f':
                result.push_back('\f');
                break;
            case 'n':
                result.push_back('\n');
                break;
            case 'r':
                result.push_back('\r');
                break;
            case 't':
                result.push_back('\t');
                break;
            default:
                result.push_back(escaped);
                break;
            }
        } else {
            result.push_back(json[index]);
        }
    }
    return result;
}

std::string quoteJsonString(std::string_view text) {
    std::string result;
    result.reserve(text.size() + 2);
    result.push_back('"');
    for (const char character : text) {
        switch (character) {
        case '"':
            result += "\\\"";
            break;
        case '\\':
            result += "\\\\";
            break;
        case '\b':
            result += "\\b";
            break;
        case '\f':
            result += "\\f";
            break;
        case '\n':
            result += "\\n";
            break;
        case '\r':
            result += "\\r";
            break;
        case '\t':
            result += "\\t";
            break;
        default:
            if (static_cast<unsigned char>(character) < 0x20U) {
                char escaped[7]{};
                std::snprintf(escaped, sizeof(escaped), "\\u%04x",
                              static_cast<unsigned int>(static_cast<unsigned char>(character)));
                result += escaped;
            } else {
                result.push_back(character);
            }
            break;
        }
    }
    result.push_back('"');
    return result;
}

bool parseJsonNumber(std::string_view json, double& value) {
    const std::string text(json);
    if (text.empty()) {
        return false;
    }
    char* end = nullptr;
    errno = 0;
    value = std::strtod(text.c_str(), &end);
    return end == text.c_str() + text.size() && errno == 0 && std::isfinite(value);
}

bool isJsonNumber(std::string_view json) {
    if (json.empty()) {
        return false;
    }
    return (json.front() >= '0' && json.front() <= '9') || json.front() == '-';
}

} // namespace

void EditorAssetImportWindow::draw(EditorAssetImport& model) {
    model.update(0.0);
    if (!filterInitialized_) {
        copyText(filter_, model.filter());
        filterInitialized_ = true;
    }

    ImGui::Text(tr("Target: %s  Cooked: %s"), tr(model.config().target.c_str()),
                model.config().cookedRoot.c_str());
    ImGui::TextUnformatted(tr(model.status().c_str()));
    if (!model.error().empty()) {
        ImGui::TextColored(ImVec4(1.0F, 0.45F, 0.45F, 1.0F), "%s", model.error().c_str());
    }

    if (ImGui::Button(tr("Refresh"))) {
        std::string error;
        actionStatus_ = model.refresh(&error) ? tr("Sources refreshed") : error;
    }
    ImGui::SameLine();
    const EditorImportSourceView* selected = model.selected();
    const std::string selectedPath = selected != nullptr ? selected->path : std::string{};
    ImGui::BeginDisabled(selected == nullptr || model.busy());
    if (ImGui::Button(tr("Reimport selected"))) {
        std::string error;
        actionStatus_ = model.reimportSelected(false, &error) ? tr("Import started") : error;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!model.graph().ok());
    if (ImGui::Button(tr("Reimport + dependents"))) {
        std::string error;
        actionStatus_ = model.reimportSelected(true, &error) ? tr("Import started") : error;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(tr("Apply rules"))) {
        std::string error;
        actionStatus_ = model.applyRulesToSelected(&error) ? tr("Rules applied") : error;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(model.busy());
    if (ImGui::Button(tr("Cancel import"))) {
        actionStatus_ = model.cancel() ? tr("Cancel requested") : tr("No import is running");
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(tr("Reveal in Explorer"))) {
        const std::string path = model.selectedAbsolutePath();
        std::unique_ptr<hbn::platform::IProcess> process = hbn::platform::createProcess();
        if (path.empty() || !process) {
            actionStatus_ = tr("Reveal failed");
        } else {
            hbn::platform::ProcessDesc desc;
#if defined(_WIN32)
            desc.commandLine = "explorer /select,\"" + path + "\"";
#elif defined(__APPLE__)
            desc.commandLine = "open -R \"" + path + "\"";
#else
            desc.commandLine = "xdg-open \"" + path + "\"";
#endif
            const hbn::Result<int> opened = process->run(desc);
            actionStatus_ = opened ? tr("Revealed source") : tr("Reveal failed");
        }
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!model.configured() || model.busy());
    const char* watchLabel = model.watching() ? tr("Stop watching") : tr("Watch source root");
    if (ImGui::Button(watchLabel)) {
        std::string error;
        if (model.watching()) {
            model.stopWatching();
            actionStatus_ = tr("Source watcher stopped");
        } else {
            actionStatus_ = model.startWatching(&error) ? tr("Watching source root") : error;
        }
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !model.configured()) {
        ImGui::SetTooltip("%s", tr("source root is required"));
    }
    if (model.watching()) {
        const hbn::asset::AssetReloadStatus& reload = model.reloadStatus();
        ImGui::Text(tr("Hot reload: applied %llu  failed %llu"),
                    static_cast<unsigned long long>(reload.applied),
                    static_cast<unsigned long long>(reload.failed));
        if (!reload.lastError.empty()) {
            ImGui::TextWrapped("%s", reload.lastError.c_str());
        }
    }
    ImGui::SameLine();
    const bool canSync = !model.config().packConfig.empty() && !model.busy();
    ImGui::BeginDisabled(!canSync);
    if (ImGui::Button(tr("Sync package"))) {
        std::string error;
        actionStatus_ = model.syncPackage(&error) ? tr("Sync finished") : error;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !canSync) {
        ImGui::SetTooltip("%s", tr("pack config is required"));
    }
    if (!actionStatus_.empty()) {
        ImGui::TextWrapped("%s", actionStatus_.c_str());
    }

    const EditorImportProgressView& progress = model.progress();
    if (progress.running || !progress.stage.empty()) {
        ImGui::ProgressBar(static_cast<float>(progress.fraction), ImVec2(-1.0F, 0.0F));
        ImGui::Text(tr("Import stage: %s  %u/%u  %.1f ms"),
                    progress.stage.empty() ? tr("working") : progress.stage.c_str(),
                    progress.completed, progress.total, static_cast<double>(progress.elapsedMs));
    }

    ImGui::InputTextWithHint("##asset-import-filter", tr("Filter sources"), filter_.data(),
                             filter_.size());
    model.setFilter(filter_.data());

    const float available = ImGui::GetContentRegionAvail().x;
    ImGui::BeginChild("##asset-import-sources", ImVec2(available * 0.34F, 260.0F),
                      ImGuiChildFlags_Borders);
    const std::vector<EditorImportSourceView> sources = model.filteredSources();
    ImGui::Text(tr("Sources (%zu)"), sources.size());
    for (std::size_t index = 0; index < sources.size(); ++index) {
        ImGui::PushID(static_cast<int>(index));
        const std::string label =
            "[" + std::string(tr(editorImportSourceStateName(sources[index].state).data())) + "] " +
            sources[index].path;
        const bool isSelected = selectedPath == sources[index].path;
        if (ImGui::Selectable(label.c_str(), isSelected)) {
            (void)model.select(sources[index].path);
        }
        if (ImGui::IsItemHovered() && !sources[index].error.empty()) {
            ImGui::SetTooltip("%s", sources[index].error.c_str());
        }
        ImGui::PopID();
    }
    if (sources.empty()) {
        ImGui::TextDisabled("%s", tr("No matching sources"));
    }
    ImGui::EndChild();

    ImGui::SameLine();
    ImGui::BeginChild("##asset-import-settings", ImVec2(0.0F, 260.0F), ImGuiChildFlags_Borders);
    selected = model.selected();
    if (selected == nullptr) {
        ImGui::TextDisabled("%s", tr("Select a source to edit its import settings."));
    } else {
        ImGui::TextWrapped("%s", selected->path.c_str());
        ImGui::Text(tr("Importer: %s"),
                    selected->importer.empty() ? tr("none") : selected->importer.c_str());
        ImGui::Text(tr("State: %s"), tr(editorImportSourceStateName(selected->state).data()));
        if (!selected->error.empty()) {
            ImGui::TextColored(ImVec4(1.0F, 0.45F, 0.45F, 1.0F), "%s", selected->error.c_str());
        }
        ImGui::Separator();
        const EditorImportSettingsView settings = model.settings();
        if (!settings.error.empty()) {
            ImGui::TextWrapped("%s", settings.error.c_str());
        } else if (settings.settings.empty()) {
            ImGui::TextDisabled("%s", tr("No import settings"));
        } else {
            std::string pendingName;
            std::string pendingValue;
            bool pendingReset = false;
            for (const EditorImportSettingView& setting : settings.settings) {
                ImGui::PushID(setting.name.c_str());
                if (setting.valueJson == "true" || setting.valueJson == "false") {
                    bool value = setting.valueJson == "true";
                    if (ImGui::Checkbox(setting.name.c_str(), &value)) {
                        pendingName = setting.name;
                        pendingValue = value ? "true" : "false";
                    }
                } else if (isJsonNumber(setting.valueJson)) {
                    double number = 0.0;
                    if (parseJsonNumber(setting.valueJson, number)) {
                        ImGui::SetNextItemWidth(180.0F);
                        const bool integer =
                            setting.valueJson.find_first_of(".eE") == std::string::npos;
                        if (integer && std::abs(number) <= static_cast<double>(INT_MAX)) {
                            int value = static_cast<int>(number);
                            if (ImGui::InputInt(setting.name.c_str(), &value)) {
                                pendingName = setting.name;
                                pendingValue = std::to_string(value);
                            }
                        } else {
                            if (ImGui::InputDouble(setting.name.c_str(), &number, 0.0, 0.0,
                                                   "%.17g")) {
                                char text[64]{};
                                std::snprintf(text, sizeof(text), "%.17g", number);
                                pendingName = setting.name;
                                pendingValue = text;
                            }
                        }
                    } else {
                        ImGui::TextWrapped("%s = %s", setting.name.c_str(),
                                           setting.valueJson.c_str());
                    }
                } else if (setting.valueJson.size() >= 2 && setting.valueJson.front() == '"' &&
                           setting.valueJson.back() == '"') {
                    const std::string key = selectedPath + "\n" + setting.name;
                    auto [buffer, inserted] = settingBuffers_.try_emplace(key);
                    if (inserted) {
                        copyText(buffer->second, unquoteJsonString(setting.valueJson));
                    }
                    ImGui::SetNextItemWidth(180.0F);
                    ImGui::InputText(setting.name.c_str(), buffer->second.data(),
                                     buffer->second.size());
                    ImGui::SameLine();
                    if (ImGui::Button(tr("Apply"))) {
                        pendingName = setting.name;
                        pendingValue = quoteJsonString(buffer->second.data());
                    }
                } else {
                    ImGui::TextWrapped("%s = %s", setting.name.c_str(), setting.valueJson.c_str());
                }
                ImGui::SameLine();
                ImGui::TextDisabled("[%s]", tr(setting.origin.c_str()));
                if (setting.origin == "Meta") {
                    ImGui::SameLine();
                    if (ImGui::Button(tr("Reset"))) {
                        pendingName = setting.name;
                        pendingReset = true;
                    }
                }
                ImGui::PopID();
            }
            if (!pendingName.empty()) {
                std::string error;
                const bool ok = pendingReset
                                    ? model.resetSelectedSetting(pendingName, &error)
                                    : model.setSelectedSetting(pendingName, pendingValue, &error);
                actionStatus_ = ok ? tr(pendingReset ? "Setting reset" : "Setting updated") : error;
                if (ok) {
                    settingBuffers_.erase(selectedPath + "\n" + pendingName);
                }
            }
        }
        if (!settings.matchedRule.empty()) {
            ImGui::Text(tr("Rule: %s"), settings.matchedRule.c_str());
        }
        ImGui::Separator();
        ImGui::Text(tr("Variants"));
        if (model.config().variants.empty()) {
            ImGui::TextDisabled("%s", tr("default only"));
        } else {
            for (const std::string& variant : model.config().variants) {
                ImGui::SameLine();
                ImGui::TextUnformatted(variant.c_str());
            }
        }
        ImGui::Text(tr("Rules: %zu"), model.rules().rules.size());
        if (!model.rules().error.empty()) {
            ImGui::TextWrapped("%s", model.rules().error.c_str());
        }
    }
    ImGui::EndChild();

    ImGui::BeginChild("##asset-import-dependencies", ImVec2(0.0F, 150.0F), ImGuiChildFlags_Borders);
    const EditorImportDependencyView dependencies = model.selectedDependencies();
    ImGui::Text(tr("Dependencies (%zu)"), dependencies.dependencies.size());
    for (const std::string& dependency : dependencies.dependencies) {
        ImGui::BulletText("%s", dependency.c_str());
    }
    ImGui::Text(tr("Dependents (%zu)"), dependencies.dependents.size());
    for (const std::string& dependent : dependencies.dependents) {
        ImGui::BulletText("%s", dependent.c_str());
    }
    if (!model.graph().error.empty()) {
        ImGui::TextDisabled("%s", model.graph().error.c_str());
    }
    if (!model.graph().unresolved.empty()) {
        ImGui::Text(tr("Unresolved dependencies: %zu"), model.graph().unresolved.size());
    }
    if (!model.graph().cycles.empty()) {
        ImGui::TextColored(ImVec4(1.0F, 0.45F, 0.45F, 1.0F), "%s",
                           tr("Dependency cycles detected"));
    }
    ImGui::EndChild();

    const EditorImportSummaryView& summary = model.lastImportSummary();
    ImGui::Text(tr("Last import: imported %u  skipped %u  failed %u  warnings %u  %.1f ms"),
                summary.imported, summary.skipped, summary.failed, summary.warnings,
                static_cast<double>(summary.elapsedMs));
    if (!summary.error.empty()) {
        ImGui::TextWrapped("%s", summary.error.c_str());
    }
    for (const EditorImportEntryView& entry : summary.entries) {
        ImGui::BulletText("%s [%s] %s", entry.source.c_str(), entry.status.c_str(),
                          entry.error.c_str());
        for (const std::string& warning : entry.warnings) {
            ImGui::TextDisabled("%s", warning.c_str());
        }
    }
}

} // namespace hbn::editor
