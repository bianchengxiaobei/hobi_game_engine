#include "animator_editor_window.hpp"

#include <hbn/editor/editor_localization.hpp>
#include <hbn/platform/file_system.hpp>
#include <hbn/world/world.hpp>

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>

namespace hbn::editor {
namespace {

constexpr const char* kParameterTypes[] = {"Bool", "Float", "Trigger"};
constexpr const char* kBlendModes[] = {"Linear1D", "Directional2D", "Cartesian2D"};
constexpr const char* kTriggers[] = {"End", "Marker"};

hbn::asset::AssetGuid parseGuidText(const char* text) {
    hbn::asset::AssetGuid guid;
    if (text == nullptr) {
        return guid;
    }
    std::string value(text);
    if (value.starts_with("guid:")) {
        value.erase(0, 5);
    }
    for (std::size_t index = 0; index < 16 && index * 2 + 1 < value.size(); ++index) {
        const auto hex = [](const char character) -> int {
            if (character >= '0' && character <= '9') return character - '0';
            if (character >= 'a' && character <= 'f') return character - 'a' + 10;
            if (character >= 'A' && character <= 'F') return character - 'A' + 10;
            return 0;
        };
        guid.bytes[index] = static_cast<std::uint8_t>((hex(value[index * 2]) << 4) |
                                                      hex(value[index * 2 + 1]));
    }
    return guid;
}

const char* parameterTypeName(const AnimationParameterType type) {
    switch (type) {
    case AnimationParameterType::Bool: return kParameterTypes[0];
    case AnimationParameterType::Float: return kParameterTypes[1];
    case AnimationParameterType::Trigger: return kParameterTypes[2];
    }
    return kParameterTypes[1];
}

const char* blendModeName(const AnimationBlendMode mode) {
    switch (mode) {
    case AnimationBlendMode::Linear1D: return kBlendModes[0];
    case AnimationBlendMode::Directional2D: return kBlendModes[1];
    case AnimationBlendMode::Cartesian2D: return kBlendModes[2];
    }
    return kBlendModes[0];
}

} // namespace

void AnimatorEditorWindow::setVisible(const bool visible) noexcept { visible_ = visible; }

bool AnimatorEditorWindow::visible() const noexcept { return visible_; }

void AnimatorEditorWindow::setFileSystem(platform::IFileSystem* files) noexcept { files_ = files; }

void AnimatorEditorWindow::setTarget(World* world, const entt::entity entity) noexcept {
    world_ = world;
    target_ = entity;
}

bool AnimatorEditorWindow::createNew(std::vector<asset::AssetGuid> clips) {
    std::string error;
    if (!document_.createNew(std::move(clips), &error)) {
        reportStatus(std::move(error));
        return false;
    }
    selectedLayer_ = 0;
    selectedState_ = -1;
    selectedTransition_ = -1;
    status_.clear();
    syncNameBuffers();
    return true;
}

bool AnimatorEditorWindow::openFile(const std::string_view path, platform::IFileSystem& files,
                                    std::string* error) {
    std::string message;
    if (!document_.loadFromFile(path, files, &message)) {
        reportStatus(message);
        if (error != nullptr) {
            *error = std::move(message);
        }
        return false;
    }
    selectedLayer_ = 0;
    selectedState_ = -1;
    selectedTransition_ = -1;
    status_.clear();
    syncNameBuffers();
    std::snprintf(pathBuffer_.data(), pathBuffer_.size(), "%s", std::string(path).c_str());
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool AnimatorEditorWindow::saveToFile(const std::string_view path, platform::IFileSystem& files,
                                      std::string* error) {
    std::string message;
    if (!document_.saveToFile(path, files, &message)) {
        reportStatus(message);
        if (error != nullptr) {
            *error = std::move(message);
        }
        return false;
    }
    std::snprintf(pathBuffer_.data(), pathBuffer_.size(), "%s", std::string(path).c_str());
    reportStatus("Saved " + std::string(path));
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

AnimatorDocument& AnimatorEditorWindow::document() noexcept { return document_; }

const AnimatorDocument& AnimatorEditorWindow::document() const noexcept { return document_; }

void AnimatorEditorWindow::reportStatus(std::string message) { status_ = std::move(message); }

void AnimatorEditorWindow::syncNameBuffers() {
    const auto& layers = document_.asset().graph.layers;
    if (!layers.empty()) {
        selectedLayer_ = std::clamp(selectedLayer_, 0, static_cast<int>(layers.size()) - 1);
        std::snprintf(layerName_.data(), layerName_.size(), "%s", layers[0].name.c_str());
    }
}

void AnimatorEditorWindow::validate() {
    document_.validate(validation_);
    if (validation_.ok()) {
        reportStatus("Validation passed with " + std::to_string(validation_.warningCount()) +
                     " warning(s)");
    } else {
        reportStatus("Validation failed with " + std::to_string(validation_.errorCount()) +
                     " error(s)");
    }
}

void AnimatorEditorWindow::draw() {
    if (!visible_) {
        return;
    }
    ImGui::SetNextWindowSize(ImVec2(920.0F, 620.0F), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(trId("Animator", "Animator").c_str(), &visible_)) {
        ImGui::End();
        return;
    }
    drawToolbar();
    ImGui::Separator();
    if (ImGui::BeginTabBar("AnimatorDocument")) {
        if (ImGui::BeginTabItem(tr("Parameters"))) {
            drawParameters();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(tr("Layers"))) {
            drawLayers();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(tr("Validation"))) {
            drawValidation();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    if (!status_.empty()) {
        ImGui::Separator();
        ImGui::TextWrapped("%s", status_.c_str());
    }
    ImGui::End();
}

void AnimatorEditorWindow::drawToolbar() {
    if (ImGui::Button(tr("New"))) {
        std::vector<asset::AssetGuid> clips;
        if (clipGuid_[0] != '\0') {
            clips.push_back(parseGuidText(clipGuid_.data()));
        }
        createNew(std::move(clips));
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(360.0F);
    ImGui::InputText("##path", pathBuffer_.data(), pathBuffer_.size());
    ImGui::SameLine();
    if (ImGui::Button(tr("Open"))) {
        if (files_ == nullptr) {
            reportStatus("File system is unavailable");
        } else {
            std::string error;
            openFile(pathBuffer_.data(), *files_, &error);
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Save"))) {
        if (files_ == nullptr) {
            reportStatus("File system is unavailable");
        } else {
            std::string error;
            saveToFile(pathBuffer_.data(), *files_, &error);
        }
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!document_.canUndo());
    if (ImGui::Button(tr("Undo"))) {
        document_.undo();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!document_.canRedo());
    if (ImGui::Button(tr("Redo"))) {
        document_.redo();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(tr("Validate"))) {
        validate();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(world_ == nullptr || target_ == entt::null);
    if (ImGui::Button(tr("Apply"))) {
        std::string error;
        if (document_.applyBaked(*world_, target_, &error)) {
            reportStatus("Applied baked AnimationGraph");
        } else {
            reportStatus(std::move(error));
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Bake"))) {
        validate();
        if (validation_.ok()) {
            std::string error;
            if (document_.applyBaked(*world_, target_, &error)) {
                reportStatus("Baked AnimationGraph snapshot");
            } else {
                reportStatus(std::move(error));
            }
        }
    }
    ImGui::EndDisabled();
}

void AnimatorEditorWindow::drawParameters() {
    const auto& graph = document_.asset().graph;
    if (ImGui::BeginTable("parameters", 4,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                              ImGuiTableFlags_Resizable)) {
        ImGui::TableSetupColumn("Name");
        ImGui::TableSetupColumn("Type");
        ImGui::TableSetupColumn("Default");
        ImGui::TableSetupColumn("Actions");
        ImGui::TableHeadersRow();
        for (std::size_t index = 0; index < graph.parameters.size(); ++index) {
            const AnimationParameter& parameter = graph.parameters[index];
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted(parameter.name.c_str());
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(parameterTypeName(parameter.type));
            ImGui::TableSetColumnIndex(2);
            if (parameter.type == AnimationParameterType::Bool) {
                ImGui::TextUnformatted(parameter.defaultBool ? "true" : "false");
            } else {
                ImGui::Text("%.3f", static_cast<double>(parameter.defaultValue));
            }
            ImGui::TableSetColumnIndex(3);
            ImGui::PushID(static_cast<int>(index));
            if (ImGui::SmallButton("Remove")) {
                std::string error;
                if (!document_.removeParameter(static_cast<int>(index), &error)) {
                    reportStatus(std::move(error));
                }
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::Separator();
    ImGui::InputText("Name##parameter", parameterName_.data(), parameterName_.size());
    ImGui::InputInt("Type##parameter", &newParameterType_);
    newParameterType_ = std::clamp(newParameterType_, 0, 2);
    if (ImGui::Button(tr("Add Parameter"))) {
        std::string error;
        if (document_.addParameter(parameterName_.data(),
                                   static_cast<AnimationParameterType>(newParameterType_), 0.0F,
                                   false, &error) < 0) {
            reportStatus(std::move(error));
        }
    }
}

void AnimatorEditorWindow::drawLayers() {
    const auto& layers = document_.asset().graph.layers;
    if (layers.empty()) {
        ImGui::TextUnformatted(tr("No layers."));
        return;
    }
    selectedLayer_ = std::clamp(selectedLayer_, 0, static_cast<int>(layers.size()) - 1);
    if (ImGui::BeginTabBar("AnimatorLayers")) {
        for (std::size_t index = 0; index < layers.size(); ++index) {
            ImGui::PushID(static_cast<int>(index));
            if (ImGui::BeginTabItem(layers[index].name.c_str())) {
                selectedLayer_ = static_cast<int>(index);
                const AnimationGraphLayer& layer = layers[index];
                ImGui::Text("Weight %.3f / target %.3f / fade %.3f",
                            static_cast<double>(layer.weight),
                            static_cast<double>(layer.targetWeight),
                            static_cast<double>(layer.fadeSpeed));
                ImGui::Text("Default state %d / additive %s", layer.defaultState,
                            layer.additive ? "true" : "false");
                if (!layer.boneMask.empty()) {
                    ImGui::Text("Bone mask entries: %zu", layer.boneMask.size());
                }
                ImGui::Separator();
                for (std::size_t stateIndex = 0; stateIndex < layer.states.size();
                     ++stateIndex) {
                    const AnimationGraphState& state = layer.states[stateIndex];
                    ImGui::PushID(static_cast<int>(stateIndex));
                    if (ImGui::Selectable(state.name.c_str(),
                                          selectedState_ == static_cast<int>(stateIndex))) {
                        selectedState_ = static_cast<int>(stateIndex);
                        selectedTransition_ = -1;
                    }
                    ImGui::PopID();
                }
                ImGui::InputText("State name", stateName_.data(), stateName_.size());
                ImGui::InputInt("Clip index", &newStateClip_);
                if (ImGui::Button(tr("Add State"))) {
                    std::string error;
                    const int added = document_.addState(selectedLayer_, stateName_.data(),
                                                         newStateClip_, &error);
                    if (added < 0) {
                        reportStatus(std::move(error));
                    } else {
                        selectedState_ = added;
                    }
                }
                ImGui::Separator();
                if (selectedState_ >= 0 &&
                    static_cast<std::size_t>(selectedState_) < layer.states.size()) {
                    drawStateInspector();
                }
                ImGui::Separator();
                ImGui::TextUnformatted("Transitions");
                for (std::size_t transitionIndex = 0;
                     transitionIndex < layer.transitions.size(); ++transitionIndex) {
                    const AnimationGraphTransition& transition =
                        layer.transitions[transitionIndex];
                    ImGui::PushID(static_cast<int>(transitionIndex) + 10000);
                    char label[96];
                    std::snprintf(label, sizeof(label), "%d -> %d (%s)",
                                  transition.fromState, transition.toState,
                                  transition.trigger == AnimationStateTrigger::Marker ? "Marker"
                                                                                     : "End");
                    if (ImGui::Selectable(label,
                                          selectedTransition_ ==
                                              static_cast<int>(transitionIndex))) {
                        selectedTransition_ = static_cast<int>(transitionIndex);
                    }
                    ImGui::PopID();
                }
                if (ImGui::Button(tr("Add Transition"))) {
                    const int from = selectedState_ >= 0 ? selectedState_ : 0;
                    const int to = layer.states.empty() ? 0 : 0;
                    std::string error;
                    const int added = document_.addTransition(selectedLayer_, from, to, &error);
                    if (added < 0) {
                        reportStatus(std::move(error));
                    } else {
                        selectedTransition_ = added;
                    }
                }
                if (selectedTransition_ >= 0 &&
                    static_cast<std::size_t>(selectedTransition_) <
                        layer.transitions.size()) {
                    drawTransitionInspector();
                }
                ImGui::EndTabItem();
            }
            ImGui::PopID();
        }
        ImGui::EndTabBar();
    }
    ImGui::Separator();
    ImGui::InputText("Layer name", layerName_.data(), layerName_.size());
    if (ImGui::Button(tr("Add Layer"))) {
        std::string error;
        if (document_.addLayer(layerName_.data(), &error) < 0) {
            reportStatus(std::move(error));
        }
    }
}

void AnimatorEditorWindow::drawStateInspector() {
    const auto& layers = document_.asset().graph.layers;
    if (selectedLayer_ < 0 || static_cast<std::size_t>(selectedLayer_) >= layers.size()) {
        return;
    }
    const AnimationGraphLayer& layer = layers[static_cast<std::size_t>(selectedLayer_)];
    if (selectedState_ < 0 || static_cast<std::size_t>(selectedState_) >= layer.states.size()) {
        return;
    }
    const AnimationGraphState& state = layer.states[static_cast<std::size_t>(selectedState_)];
    ImGui::Text("State: %s", state.name.c_str());
    ImGui::Text("Speed %.3f / Loop %s / BlendTree %s", static_cast<double>(state.speed),
                state.loop ? "true" : "false", state.useBlendTree ? "true" : "false");
    if (state.useBlendTree) {
        ImGui::Text("Blend mode: %s", blendModeName(state.blendMode));
        if (ImGui::BeginTable("samples", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
            ImGui::TableSetupColumn("Clip");
            ImGui::TableSetupColumn("X");
            ImGui::TableSetupColumn("Y");
            ImGui::TableSetupColumn("Phase");
            ImGui::TableHeadersRow();
            for (const AnimationBlendSample& sample : state.samples) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::Text("%d", sample.clipIndex);
                ImGui::TableSetColumnIndex(1);
                ImGui::Text("%.3f", static_cast<double>(sample.x));
                ImGui::TableSetColumnIndex(2);
                ImGui::Text("%.3f", static_cast<double>(sample.y));
                ImGui::TableSetColumnIndex(3);
                ImGui::TextUnformatted(state.synchronizePhase ? "sync" : "free");
            }
            ImGui::EndTable();
        }
    } else {
        ImGui::Text("Clip index: %d", state.clipIndex);
    }
    if (ImGui::Button(tr("Set as default"))) {
        std::string error;
        if (!document_.setLayerDefaultState(selectedLayer_, selectedState_, &error)) {
            reportStatus(std::move(error));
        }
    }
}

void AnimatorEditorWindow::drawTransitionInspector() {
    const auto& layers = document_.asset().graph.layers;
    if (selectedLayer_ < 0 || static_cast<std::size_t>(selectedLayer_) >= layers.size()) {
        return;
    }
    const AnimationGraphLayer& layer = layers[static_cast<std::size_t>(selectedLayer_)];
    if (selectedTransition_ < 0 ||
        static_cast<std::size_t>(selectedTransition_) >= layer.transitions.size()) {
        return;
    }
    const AnimationGraphTransition& transition =
        layer.transitions[static_cast<std::size_t>(selectedTransition_)];
    ImGui::Text("Transition %d -> %d", transition.fromState, transition.toState);
    ImGui::Text("Trigger: %s / exit %.3f / sync %s",
                transition.trigger == AnimationStateTrigger::Marker ? "Marker" : "End",
                static_cast<double>(transition.exitTime),
                transition.synchronizePhase ? "true" : "false");
    ImGui::Text("Fade %.3f", static_cast<double>(transition.fadeDuration));
    for (const AnimationTransitionCondition& condition : transition.conditions) {
        ImGui::BulletText("parameter %d, op %d, threshold %.3f", condition.parameter,
                          static_cast<int>(condition.op),
                          static_cast<double>(condition.threshold));
    }
}

void AnimatorEditorWindow::drawValidation() {
    if (ImGui::Button(tr("Run Validation"))) {
        validate();
    }
    ImGui::Text("%zu error(s), %zu warning(s)", validation_.errorCount(),
                validation_.warningCount());
    for (const AnimatorValidationIssue& issue : validation_.issues) {
        ImGui::BulletText("[%s] %s: %s",
                          issue.severity == AnimatorIssueSeverity::Error ? "error" : "warning",
                          issue.code.c_str(), issue.message.c_str());
    }
}

} // namespace hbn::editor
