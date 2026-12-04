#include "avatar_mask_editor_window.hpp"

#include <hbn/editor/editor_localization.hpp>
#include <hbn/platform/file_system.hpp>

#include <imgui.h>

#include <cstdio>
#include <string>
#include <utility>

namespace hbn::editor {

void AvatarMaskEditorWindow::setVisible(const bool visible) noexcept { visible_ = visible; }

bool AvatarMaskEditorWindow::visible() const noexcept { return visible_; }

void AvatarMaskEditorWindow::setFileSystem(platform::IFileSystem* files) noexcept {
    files_ = files;
}

void AvatarMaskEditorWindow::setTargetAnimator(AnimatorDocument* animator,
                                               const int layer) noexcept {
    animator_ = animator;
    layer_ = layer;
}

bool AvatarMaskEditorWindow::createNew() {
    std::string error;
    if (!document_.createNew(maskName_.data(), &error)) {
        reportStatus(std::move(error));
        return false;
    }
    status_.clear();
    return true;
}

bool AvatarMaskEditorWindow::openFile(const std::string_view path, platform::IFileSystem& files,
                                      std::string* error) {
    std::string message;
    if (!document_.loadFromFile(path, files, &message)) {
        reportStatus(message);
        if (error != nullptr) {
            *error = std::move(message);
        }
        return false;
    }
    std::snprintf(pathBuffer_.data(), pathBuffer_.size(), "%s", std::string(path).c_str());
    status_.clear();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool AvatarMaskEditorWindow::saveToFile(const std::string_view path, platform::IFileSystem& files,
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

bool AvatarMaskEditorWindow::applyToAnimatorLayer() {
    if (animator_ == nullptr || !animator_->isOpen()) {
        reportStatus("No Animator document target");
        return false;
    }
    const auto& layers = animator_->asset().graph.layers;
    if (layer_ < 0 || static_cast<std::size_t>(layer_) >= layers.size()) {
        reportStatus("Animator layer index is out of range");
        return false;
    }
    AnimationGraphLayer layer = layers[static_cast<std::size_t>(layer_)];
    std::string error;
    if (!animator_->updateLayer(layer_, layer.name, layer.additive, layer.weight,
                                layer.targetWeight, layer.fadeSpeed, document_.boneWeights(),
                                &error)) {
        reportStatus(std::move(error));
        return false;
    }
    reportStatus("Applied mask to Animator layer");
    return true;
}

AvatarMaskDocument& AvatarMaskEditorWindow::document() noexcept { return document_; }

const AvatarMaskDocument& AvatarMaskEditorWindow::document() const noexcept {
    return document_;
}

void AvatarMaskEditorWindow::reportStatus(std::string message) { status_ = std::move(message); }

void AvatarMaskEditorWindow::draw() {
    if (!visible_) {
        return;
    }
    ImGui::SetNextWindowSize(ImVec2(720.0F, 560.0F), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(trId("Avatar Mask", "AvatarMask").c_str(), &visible_)) {
        ImGui::End();
        return;
    }
    drawToolbar();
    ImGui::Separator();
    drawBones();
    ImGui::Separator();
    drawValidation();
    if (!status_.empty()) {
        ImGui::Separator();
        ImGui::TextWrapped("%s", status_.c_str());
    }
    ImGui::End();
}

void AvatarMaskEditorWindow::drawToolbar() {
    if (ImGui::Button(tr("New"))) {
        createNew();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(320.0F);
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
        document_.validate(validation_);
        reportStatus(validation_.ok() ? "Validation passed" : "Validation failed");
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Apply to Animator Layer"))) {
        applyToAnimatorLayer();
    }
    ImGui::BeginDisabled(animator_ == nullptr);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(80.0F);
    ImGui::InputInt("Layer", &layer_);
    ImGui::EndDisabled();
    ImGui::InputText("Mask name", maskName_.data(), maskName_.size());
    ImGui::SameLine();
    if (ImGui::Button(tr("Set Name"))) {
        std::string error;
        if (!document_.setName(maskName_.data(), &error)) {
            reportStatus(std::move(error));
        }
    }
    if (ImGui::Button(tr("Upper"))) {
        document_.applyUpperBodyPreset();
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Lower"))) {
        document_.applyLowerBodyPreset();
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Left"))) {
        document_.applyLeftSidePreset();
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Right"))) {
        document_.applyRightSidePreset();
    }
}

void AvatarMaskEditorWindow::drawBones() {
    if (ImGui::BeginTable("bones", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("Name");
        ImGui::TableSetupColumn("Weight");
        ImGui::TableSetupColumn("Actions");
        ImGui::TableHeadersRow();
        for (std::size_t index = 0; index < document_.bones().size(); ++index) {
            const AvatarMaskBone& bone = document_.bones()[index];
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted(bone.name.c_str());
            ImGui::TableSetColumnIndex(1);
            ImGui::PushID(static_cast<int>(index));
            float weight = bone.weight;
            if (ImGui::SliderFloat("##weight", &weight, 0.0F, 1.0F)) {
                std::string error;
                if (!document_.setBoneWeight(static_cast<int>(index), weight, &error)) {
                    reportStatus(std::move(error));
                }
            }
            ImGui::TableSetColumnIndex(2);
            if (ImGui::SmallButton("Remove")) {
                std::string error;
                if (!document_.removeBone(static_cast<int>(index), &error)) {
                    reportStatus(std::move(error));
                }
                ImGui::PopID();
                break;
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::InputText("Bone", boneName_.data(), boneName_.size());
    ImGui::InputFloat("Weight", &newWeight_);
    if (ImGui::Button(tr("Add Bone"))) {
        std::string error;
        if (document_.addBone(boneName_.data(), newWeight_, &error) < 0) {
            reportStatus(std::move(error));
        }
    }
}

void AvatarMaskEditorWindow::drawValidation() {
    ImGui::Text("%zu error(s), %zu warning(s)", validation_.errorCount(),
                validation_.warningCount());
    for (const AvatarMaskValidationIssue& issue : validation_.issues) {
        ImGui::BulletText("[%s] %s: %s",
                          issue.severity == AvatarMaskIssueSeverity::Error ? "error" : "warning",
                          issue.code.c_str(), issue.message.c_str());
    }
}

} // namespace hbn::editor
