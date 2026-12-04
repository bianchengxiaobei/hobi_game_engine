#include "clip_editor_window.hpp"

#include <hbn/animation/animation.hpp>
#include <hbn/animation/humanoid.hpp>
#include <hbn/core/ids.hpp>
#include <hbn/editor/editor_localization.hpp>
#include <hbn/platform/file_system.hpp>
#include <hbn/scene/animator.hpp>
#include <hbn/world/skin.hpp>
#include <hbn/world/world.hpp>

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>

namespace hbn::editor {
namespace {

const char* componentName(const int component) {
    switch (component) {
    case 0: return "Position";
    case 1: return "Rotation";
    default: return "Scale";
    }
}

const char* axisName(const int component, const int axis) {
    if (component == 1) {
        static const char* kAxes[] = {"X", "Y", "Z", "W"};
        return kAxes[axis & 3];
    }
    static const char* kAxes[] = {"X", "Y", "Z"};
    return kAxes[axis % 3];
}

} // namespace

ClipEditorWindow::ClipEditorWindow() = default;

ClipEditorWindow::~ClipEditorWindow() { stopPreview(); }

void ClipEditorWindow::setVisible(const bool visible) noexcept { visible_ = visible; }

bool ClipEditorWindow::visible() const noexcept { return visible_; }

void ClipEditorWindow::setFileSystem(platform::IFileSystem* files) noexcept { files_ = files; }

void ClipEditorWindow::setTarget(hbn::World* world, const entt::entity entity) noexcept {
    if (world_ != world || target_ != entity) {
        stopPreview();
        world_ = world;
        target_ = entity;
        skeleton_.reset();
        pose_.reset();
        avatar_.reset();
    }
}

void ClipEditorWindow::stopPreview() {
    if (world_ != nullptr) {
        for (const PreviewJoint& saved : previewJoints_) {
            if (world_->registry().valid(saved.entity)) {
                world_->registry().emplace_or_replace<hbn::LocalTransform>(saved.entity,
                                                                           saved.transform);
            }
        }
    }
    previewJoints_.clear();
}

void ClipEditorWindow::applyPreview() {
    if (!previewEnabled_ || !visible_ || world_ == nullptr || target_ == entt::null ||
        !document_.isOpen()) {
        return;
    }
    const hbn::SkinBinding* binding = world_->registry().try_get<hbn::SkinBinding>(target_);
    if (binding == nullptr) {
        reportStatus("preview requires a SkinBinding on the selected entity");
        previewEnabled_ = false;
        stopPreview();
        return;
    }
    if (skeleton_ == nullptr) {
        auto skeleton = std::make_unique<hbn::animation::Skeleton>();
        std::string error;
        if (!hbn::scene::buildSkeleton(*world_, *binding, *skeleton, &error)) {
            reportStatus("preview skeleton failed: " + error);
            previewEnabled_ = false;
            return;
        }
        skeleton_ = std::move(skeleton);
        pose_ = std::make_unique<hbn::animation::Pose>();
    }
    if (pose_ == nullptr) {
        pose_ = std::make_unique<hbn::animation::Pose>();
    }
    if (document_.summary().humanoid && avatar_ == nullptr) {
        auto avatar = std::make_unique<hbn::animation::HumanoidAvatar>();
        std::string error;
        if (!hbn::scene::buildEntityAvatar(*world_, target_, *skeleton_, *avatar, &error)) {
            reportStatus("preview avatar failed: " + error);
            previewEnabled_ = false;
            stopPreview();
            return;
        }
        avatar_ = std::move(avatar);
    }
    std::string error;
    if (!document_.previewPose(*skeleton_, previewTime_, *pose_, avatar_.get(), &error)) {
        reportStatus("preview failed: " + error);
        previewEnabled_ = false;
        stopPreview();
        return;
    }
    if (previewJoints_.empty()) {
        previewJoints_.reserve(binding->joints.size());
        for (std::size_t index = 0; index < binding->joints.size(); ++index) {
            const entt::entity joint = world_->lookup(binding->joints[index]);
            if (joint == entt::null) {
                continue;
            }
            const hbn::LocalTransform* transform =
                world_->registry().try_get<hbn::LocalTransform>(joint);
            if (transform == nullptr) {
                continue;
            }
            previewJoints_.push_back(
                PreviewJoint{joint, static_cast<int>(index), *transform});
        }
    }
    for (const PreviewJoint& joint : previewJoints_) {
        if (joint.boneIndex < 0 ||
            static_cast<std::size_t>(joint.boneIndex) >= pose_->locals.size() ||
            !world_->registry().valid(joint.entity)) {
            continue;
        }
        const hbn::animation::Pose::Local& local =
            pose_->locals[static_cast<std::size_t>(joint.boneIndex)];
        hbn::LocalTransform transform =
            world_->registry().get<hbn::LocalTransform>(joint.entity);
        transform.position = local.translation;
        transform.rotation = local.rotation;
        transform.scale = local.scale;
        world_->registry().emplace_or_replace<hbn::LocalTransform>(joint.entity, transform);
    }
}

bool ClipEditorWindow::createNew() {
    stopPreview();
    previewTime_ = 0.0F;
    std::string error;
    if (!document_.createNew(1.0F, false, &error)) {
        reportStatus(std::move(error));
        return false;
    }
    selection_ = SelectionKind::None;
    selectedBone_ = -1;
    selectedProperty_ = -1;
    selectedMorph_ = -1;
    selectedKey_ = -1;
    selectedEvent_ = -1;
    status_.clear();
    return true;
}

bool ClipEditorWindow::openFile(const std::string_view path, platform::IFileSystem& files,
                                std::string* error) {
    stopPreview();
    previewTime_ = 0.0F;
    std::string message;
    if (!document_.loadFromFile(path, files, &compressed_, &message)) {
        reportStatus(message);
        if (error != nullptr) {
            *error = std::move(message);
        }
        return false;
    }
    std::snprintf(pathBuffer_.data(), pathBuffer_.size(), "%s", std::string(path).c_str());
    selection_ = SelectionKind::None;
    status_.clear();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool ClipEditorWindow::saveToFile(const std::string_view path, platform::IFileSystem& files,
                                  std::string* error) {
    std::string message;
    if (!document_.saveToFile(path, files, compressed_, &message)) {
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

ClipDocument& ClipEditorWindow::document() noexcept { return document_; }

const ClipDocument& ClipEditorWindow::document() const noexcept { return document_; }

void ClipEditorWindow::reportStatus(std::string message) { status_ = std::move(message); }

void ClipEditorWindow::draw() {
    if (!visible_) {
        stopPreview();
        return;
    }
    ImGui::SetNextWindowSize(ImVec2(980.0F, 640.0F), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(trId("Clip", "Clip").c_str(), &visible_)) {
        stopPreview();
        ImGui::End();
        return;
    }
    drawToolbar();
    if (previewEnabled_) {
        const float length = std::max(0.001F, document_.summary().length);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(160.0F);
        ImGui::SliderFloat("##preview-time", &previewTime_, 0.0F, length, "%.3f s");
    }
    applyPreview();
    if (!visible_) {
        stopPreview();
    }
    ImGui::Separator();
    if (ImGui::BeginChild("clipTree", ImVec2(300.0F, 0.0F), true)) {
        drawChannelTree();
    }
    ImGui::EndChild();
    ImGui::SameLine();
    if (ImGui::BeginChild("clipEditor", ImVec2(0.0F, 0.0F), true)) {
        drawCurveEditor();
        ImGui::Separator();
        drawEvents();
        ImGui::Separator();
        drawValidation();
        if (!status_.empty()) {
            ImGui::Separator();
            ImGui::TextWrapped("%s", status_.c_str());
        }
    }
    ImGui::EndChild();
    ImGui::End();
}

void ClipEditorWindow::drawToolbar() {
    if (ImGui::Button(tr("New"))) {
        createNew();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(380.0F);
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
    ImGui::Checkbox(tr("Compress"), &compressed_);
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
    if (ImGui::Checkbox(tr("Preview"), &previewEnabled_) && !previewEnabled_) {
        stopPreview();
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Validate"))) {
        document_.validate(validation_);
        reportStatus(validation_.ok() ? "Validation passed" : "Validation failed");
    }
    ImGui::SameLine();
    bool looping = document_.clip().looping;
    if (ImGui::Checkbox(tr("Loop"), &looping)) {
        std::string error;
        if (!document_.setLooping(looping, &error)) {
            reportStatus(std::move(error));
        }
    }
}

void ClipEditorWindow::drawChannelTree() {
    const animation::AuthoringClip& clip = document_.clip();
    ImGui::Text("Bones (%zu)", clip.bones.size());
    for (std::size_t index = 0; index < clip.bones.size(); ++index) {
        const animation::AuthoringBoneChannel& bone = clip.bones[index];
        ImGui::PushID(static_cast<int>(index));
        if (ImGui::Selectable(("Bone " + std::to_string(bone.boneIndex)).c_str(),
                              selection_ == SelectionKind::Bone &&
                                  selectedBone_ == static_cast<int>(index))) {
            selection_ = SelectionKind::Bone;
            selectedBone_ = static_cast<int>(index);
            selectedProperty_ = -1;
            selectedMorph_ = -1;
            selectedKey_ = -1;
        }
        ImGui::PopID();
    }
    ImGui::Separator();
    ImGui::Text("Properties (%zu)", clip.properties.size());
    for (std::size_t index = 0; index < clip.properties.size(); ++index) {
        ImGui::PushID(1000 + static_cast<int>(index));
        if (ImGui::Selectable(("Property " + std::to_string(clip.properties[index].path)).c_str(),
                              selection_ == SelectionKind::Property &&
                                  selectedProperty_ == static_cast<int>(index))) {
            selection_ = SelectionKind::Property;
            selectedProperty_ = static_cast<int>(index);
            selectedBone_ = -1;
            selectedMorph_ = -1;
            selectedKey_ = -1;
        }
        ImGui::PopID();
    }
    ImGui::Separator();
    ImGui::Text("Morphs (%zu)", clip.morphs.size());
    for (std::size_t index = 0; index < clip.morphs.size(); ++index) {
        ImGui::PushID(2000 + static_cast<int>(index));
        if (ImGui::Selectable(("Morph " + std::to_string(clip.morphs[index].morphIndex)).c_str(),
                              selection_ == SelectionKind::Morph &&
                                  selectedMorph_ == static_cast<int>(index))) {
            selection_ = SelectionKind::Morph;
            selectedMorph_ = static_cast<int>(index);
            selectedBone_ = -1;
            selectedProperty_ = -1;
            selectedKey_ = -1;
        }
        ImGui::PopID();
    }
    ImGui::Separator();
    if (ImGui::Selectable(tr("Humanoid"), selection_ == SelectionKind::Humanoid)) {
        selection_ = SelectionKind::Humanoid;
    }
    if (ImGui::Button(tr("Add Bone"))) {
        std::string error;
        const int added = document_.addBoneChannel(static_cast<int>(clip.bones.size()), true,
                                                   true, false, &error);
        if (added < 0) {
            reportStatus(std::move(error));
        } else {
            selection_ = SelectionKind::Bone;
            selectedBone_ = added;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Add Property"))) {
        std::string error;
        if (document_.addPropertyChannel(1, 1, &error) < 0) {
            reportStatus(std::move(error));
        }
    }
}

const animation::AuthoringCurve* ClipEditorWindow::selectedCurve() const {
    const animation::AuthoringClip& clip = document_.clip();
    if (selection_ == SelectionKind::Bone && selectedBone_ >= 0 &&
        static_cast<std::size_t>(selectedBone_) < clip.bones.size()) {
        const animation::AuthoringBoneChannel& bone =
            clip.bones[static_cast<std::size_t>(selectedBone_)];
        switch (selectedComponent_) {
        case 0: return &bone.position[selectedAxis_ % 3];
        case 1: return &bone.rotation[selectedAxis_ % 4];
        default: return &bone.scale[selectedAxis_ % 3];
        }
    }
    if (selection_ == SelectionKind::Property && selectedProperty_ >= 0 &&
        static_cast<std::size_t>(selectedProperty_) < clip.properties.size()) {
        return &clip.properties[static_cast<std::size_t>(selectedProperty_)].curve;
    }
    if (selection_ == SelectionKind::Morph && selectedMorph_ >= 0 &&
        static_cast<std::size_t>(selectedMorph_) < clip.morphs.size()) {
        return &clip.morphs[static_cast<std::size_t>(selectedMorph_)].curve;
    }
    return nullptr;
}

bool ClipEditorWindow::applySelectedCurve(animation::AuthoringCurve curve) {
    std::string error;
    const animation::AuthoringClip& clip = document_.clip();
    if (selection_ == SelectionKind::Bone && selectedBone_ >= 0 &&
        static_cast<std::size_t>(selectedBone_) < clip.bones.size()) {
        auto bone = clip.bones[static_cast<std::size_t>(selectedBone_)];
        switch (selectedComponent_) {
        case 0: bone.position[selectedAxis_ % 3] = std::move(curve); break;
        case 1: bone.rotation[selectedAxis_ % 4] = std::move(curve); break;
        default: bone.scale[selectedAxis_ % 3] = std::move(curve); break;
        }
        if (!document_.setBoneChannel(selectedBone_, std::move(bone), &error)) {
            reportStatus(std::move(error));
            return false;
        }
        return true;
    }
    if (selection_ == SelectionKind::Property && selectedProperty_ >= 0 &&
        static_cast<std::size_t>(selectedProperty_) < clip.properties.size()) {
        auto property = clip.properties[static_cast<std::size_t>(selectedProperty_)];
        property.curve = std::move(curve);
        if (!document_.setPropertyChannel(selectedProperty_, std::move(property), &error)) {
            reportStatus(std::move(error));
            return false;
        }
        return true;
    }
    if (selection_ == SelectionKind::Morph && selectedMorph_ >= 0 &&
        static_cast<std::size_t>(selectedMorph_) < clip.morphs.size()) {
        auto morph = clip.morphs[static_cast<std::size_t>(selectedMorph_)];
        morph.curve = std::move(curve);
        if (!document_.setMorphChannel(selectedMorph_, std::move(morph), &error)) {
            reportStatus(std::move(error));
            return false;
        }
        return true;
    }
    return false;
}

void ClipEditorWindow::drawCurveEditor() {
    if (selection_ == SelectionKind::Humanoid) {
        ImGui::Text("Humanoid muscles: %zu", document_.summary().muscles);
        ImGui::TextUnformatted(tr("Humanoid curve editing is exposed through the preview/bake pass."));
        return;
    }
    const animation::AuthoringCurve* curve = selectedCurve();
    if (curve == nullptr) {
        ImGui::TextUnformatted(tr("Select a bone/property/morph channel."));
        return;
    }
    if (selection_ == SelectionKind::Bone) {
        ImGui::Combo("Component", &selectedComponent_, "Position\0Rotation\0Scale\0");
        ImGui::SliderInt("Axis", &selectedAxis_, 0, selectedComponent_ == 1 ? 3 : 2);
        curve = selectedCurve();
        if (curve == nullptr) {
            return;
        }
    }
    ImGui::Text("Keys: %zu", curve->keys.size());
    if (ImGui::BeginTable("keys", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("Time");
        ImGui::TableSetupColumn("Value");
        ImGui::TableSetupColumn("Actions");
        ImGui::TableHeadersRow();
        for (std::size_t index = 0; index < curve->keys.size(); ++index) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            if (ImGui::Selectable(std::to_string(curve->keys[index].time).c_str(),
                                  selectedKey_ == static_cast<int>(index))) {
                selectedKey_ = static_cast<int>(index);
            }
            ImGui::TableSetColumnIndex(1);
            ImGui::Text("%.4f", static_cast<double>(curve->keys[index].value));
            ImGui::TableSetColumnIndex(2);
            ImGui::PushID(static_cast<int>(index));
            if (ImGui::SmallButton("Delete")) {
                auto edited = *curve;
                edited.keys.erase(edited.keys.begin() + index);
                applySelectedCurve(std::move(edited));
                selectedKey_ = -1;
                ImGui::PopID();
                break;
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::InputFloat("Time##key", &newKeyTime_);
    ImGui::InputFloat("Value##key", &newKeyValue_);
    if (ImGui::Button(tr("Add Key"))) {
        auto edited = *curve;
        animation::AuthoringKeyframe key;
        key.time = newKeyTime_;
        key.value = newKeyValue_;
        edited.keys.push_back(key);
        std::sort(edited.keys.begin(), edited.keys.end(),
                  [](const auto& lhs, const auto& rhs) { return lhs.time < rhs.time; });
        applySelectedCurve(std::move(edited));
    }
}

void ClipEditorWindow::drawEvents() {
    ImGui::TextUnformatted(tr("Events"));
    const animation::AuthoringClip& clip = document_.clip();
    if (ImGui::BeginTable("events", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("Normalized");
        ImGui::TableSetupColumn("Hash");
        ImGui::TableSetupColumn("Actions");
        ImGui::TableHeadersRow();
        for (std::size_t index = 0; index < clip.events.size(); ++index) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::Text("%.3f", static_cast<double>(clip.events[index].normalizedTime));
            ImGui::TableSetColumnIndex(1);
            ImGui::Text("0x%llx",
                        static_cast<unsigned long long>(clip.events[index].nameHash));
            ImGui::TableSetColumnIndex(2);
            ImGui::PushID(3000 + static_cast<int>(index));
            if (ImGui::SmallButton("Delete")) {
                std::string error;
                if (!document_.removeEvent(static_cast<int>(index), &error)) {
                    reportStatus(std::move(error));
                }
                ImGui::PopID();
                break;
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::InputFloat("Time##event", &newEventTime_);
    ImGui::InputText("Name##event", eventName_.data(), eventName_.size());
    if (ImGui::Button(tr("Add Event"))) {
        std::string error;
        if (document_.addEvent(newEventTime_, hbn::fnv1a64(eventName_.data()), &error) < 0) {
            reportStatus(std::move(error));
        }
    }
}

void ClipEditorWindow::drawValidation() {
    ImGui::Text("%zu error(s), %zu warning(s)", validation_.errorCount(),
                validation_.warningCount());
    for (const ClipValidationIssue& issue : validation_.issues) {
        ImGui::BulletText("[%s] %s: %s",
                          issue.severity == ClipIssueSeverity::Error ? "error" : "warning",
                          issue.code.c_str(), issue.message.c_str());
    }
}

} // namespace hbn::editor
