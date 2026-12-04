#include "editor_variant_window.hpp"

#include <hbn/asset/asset_variant.hpp>
#include <hbn/editor/editor_project.hpp>

#include <imgui.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hbn::editor {
namespace {

template <std::size_t Size>
void copyText(std::array<char, Size>& buffer, const std::string_view value) {
    const std::size_t count = std::min(buffer.size() - 1U, value.size());
    if (count != 0U) {
        std::memcpy(buffer.data(), value.data(), count);
    }
    buffer[count] = '\0';
}

const char* stateName(const hbn::asset::VariantLoadState state) {
    switch (state) {
    case hbn::asset::VariantLoadState::Idle:
        return "Idle";
    case hbn::asset::VariantLoadState::Loading:
        return "Loading";
    case hbn::asset::VariantLoadState::Ready:
        return "Ready";
    case hbn::asset::VariantLoadState::Failed:
        return "Failed";
    }
    return "Unknown";
}

bool parseGuid(const std::string_view text, hbn::asset::AssetGuid& guid) {
    if (text.size() != 32U) {
        return false;
    }
    for (std::size_t index = 0; index < 16U; ++index) {
        const auto nibble = [](const char value) -> int {
            if (value >= '0' && value <= '9') {
                return value - '0';
            }
            if (value >= 'a' && value <= 'f') {
                return value - 'a' + 10;
            }
            if (value >= 'A' && value <= 'F') {
                return value - 'A' + 10;
            }
            return -1;
        };
        const int high = nibble(text[index * 2U]);
        const int low = nibble(text[index * 2U + 1U]);
        if (high < 0 || low < 0) {
            return false;
        }
        guid.bytes[index] = static_cast<std::uint8_t>((high << 4) | low);
    }
    return true;
}

} // namespace

void EditorVariantWindow::bindProject(ProjectConfig* config, std::string projectFile) {
    projectConfig_ = config;
    projectFile_ = std::move(projectFile);
    if (config != nullptr) {
        document_.reset(config->assets.variants, config->assets.variantGroups);
    } else {
        document_.reset({}, {});
    }
    selectedVariant_ = 0;
    selectedGroup_ = 0;
    status_.clear();
}

bool EditorVariantWindow::saveProject(std::string* error) {
    if (projectConfig_ == nullptr || projectFile_.empty()) {
        if (error != nullptr) {
            *error = "project file is not available";
        }
        return false;
    }
    document_.applyTo(projectConfig_->assets.variants, projectConfig_->assets.variantGroups);
    if (!projectConfig_->save(projectFile_, error)) {
        return false;
    }
    document_.markSaved();
    status_ = "Project variant settings saved";
    return true;
}

void EditorVariantWindow::bindRuntime(hbn::asset::AssetCatalogService* catalog,
                                      hbn::asset::AssetVariantService* variants) {
    catalog_ = catalog;
    variants_ = variants;
    selectedCatalogAsset_ = 0;
    selectedCatalogVariant_ = 0;
    selectedRuntimeGroup_ = 0;
}

void EditorVariantWindow::openAsset(const hbn::asset::AssetGuid logical) {
    if (catalog_ == nullptr) {
        return;
    }
    const auto assets = catalog_->assets();
    for (std::size_t index = 0; index < assets.size(); ++index) {
        if (assets[index].logical == logical) {
            selectedCatalogAsset_ = static_cast<int>(index);
            selectedCatalogVariant_ = 0;
            return;
        }
    }
}

void EditorVariantWindow::drawProjectVariants() {
    ImGui::TextUnformatted("Project variants (draft)");
    ImGui::SameLine();
    if (document_.dirty()) {
        ImGui::TextColored(ImVec4(1.0F, 0.75F, 0.25F, 1.0F), "unsaved");
    } else {
        ImGui::TextDisabled("saved");
    }
    ImGui::TextDisabled(
        "Project variants are not applied to the import database until Save and reimport.");
    ImGui::SetNextItemWidth(220.0F);
    ImGui::InputTextWithHint("##new-variant", "Variant name", newVariantName_.data(),
                             newVariantName_.size());
    ImGui::SameLine();
    if (ImGui::Button("Add")) {
        std::string error;
        if (!document_.addVariant(newVariantName_.data(), &error)) {
            status_ = std::move(error);
        } else {
            newVariantName_[0] = '\0';
            selectedVariant_ = static_cast<int>(document_.variants().size()) - 1;
            status_.clear();
        }
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(document_.variants().empty());
    if (ImGui::Button("Copy selected")) {
        if (selectedVariant_ < 0 ||
            static_cast<std::size_t>(selectedVariant_) >= document_.variants().size()) {
            status_ = "select a project variant to copy";
        } else if (newVariantName_[0] == '\0') {
            status_ = "enter a new variant name to copy into";
        } else {
            std::string error;
            const std::string source =
                document_.variants()[static_cast<std::size_t>(selectedVariant_)];
            if (!document_.copyVariant(source, newVariantName_.data(), &error)) {
                status_ = std::move(error);
            } else {
                newVariantName_[0] = '\0';
                selectedVariant_ = static_cast<int>(document_.variants().size()) - 1;
                status_.clear();
            }
        }
    }
    ImGui::EndDisabled();

    ImGui::BeginChild("##project-variant-list", ImVec2(0.0F, 120.0F), ImGuiChildFlags_Borders);
    if (document_.variants().empty()) {
        ImGui::TextDisabled("default (implicit)");
    }
    for (std::size_t index = 0; index < document_.variants().size(); ++index) {
        ImGui::PushID(static_cast<int>(index));
        const bool selected = selectedVariant_ == static_cast<int>(index);
        if (ImGui::Selectable(document_.variants()[index].c_str(), selected)) {
            selectedVariant_ = static_cast<int>(index);
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::BeginDisabled(selectedVariant_ < 0 ||
                         static_cast<std::size_t>(selectedVariant_) >= document_.variants().size());
    if (ImGui::Button("Remove selected")) {
        const std::string name = document_.variants()[static_cast<std::size_t>(selectedVariant_)];
        std::string error;
        if (!document_.removeVariant(name, &error)) {
            status_ = std::move(error);
        } else {
            selectedVariant_ =
                std::min(selectedVariant_, static_cast<int>(document_.variants().size()) - 1);
            status_.clear();
        }
    }
    ImGui::EndDisabled();
}

void EditorVariantWindow::drawProjectGroups() {
    ImGui::Separator();
    ImGui::TextUnformatted("Variant groups (draft)");
    ImGui::SetNextItemWidth(180.0F);
    ImGui::InputTextWithHint("##new-group", "Group name", newGroupName_.data(),
                             newGroupName_.size());
    ImGui::SameLine();
    if (ImGui::Button("Add group")) {
        std::string error;
        if (!document_.addGroup(newGroupName_.data(), &error)) {
            status_ = std::move(error);
        } else {
            newGroupName_[0] = '\0';
            selectedGroup_ = static_cast<int>(document_.groups().size()) - 1;
            status_.clear();
        }
    }

    ImGui::BeginChild("##project-group-list", ImVec2(0.0F, 100.0F), ImGuiChildFlags_Borders);
    for (std::size_t index = 0; index < document_.groups().size(); ++index) {
        ImGui::PushID(static_cast<int>(index));
        const bool selected = selectedGroup_ == static_cast<int>(index);
        const std::string label = document_.groups()[index].name + " (" +
                                  std::to_string(document_.groups()[index].members.size()) + ")";
        if (ImGui::Selectable(label.c_str(), selected)) {
            selectedGroup_ = static_cast<int>(index);
        }
        ImGui::PopID();
    }
    if (document_.groups().empty()) {
        ImGui::TextDisabled("no groups");
    }
    ImGui::EndChild();
    if (selectedGroup_ < 0 ||
        static_cast<std::size_t>(selectedGroup_) >= document_.groups().size()) {
        return;
    }

    const EditorVariantGroup& group = document_.groups()[static_cast<std::size_t>(selectedGroup_)];
    ImGui::Text("Group: %s", group.name.c_str());
    ImGui::SetNextItemWidth(260.0F);
    ImGui::InputTextWithHint("##group-member", "Assets/relative/source", newGroupMember_.data(),
                             newGroupMember_.size());
    ImGui::SameLine();
    if (ImGui::Button("Add member")) {
        std::string error;
        if (!document_.addGroupMember(group.name, newGroupMember_.data(), &error)) {
            status_ = std::move(error);
        } else {
            newGroupMember_[0] = '\0';
            status_.clear();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Remove group")) {
        std::string error;
        if (!document_.removeGroup(group.name, &error)) {
            status_ = std::move(error);
        } else {
            selectedGroup_ =
                std::min(selectedGroup_, static_cast<int>(document_.groups().size()) - 1);
            status_.clear();
        }
        return;
    }
    for (std::size_t index = 0; index < group.members.size(); ++index) {
        ImGui::PushID(static_cast<int>(index));
        ImGui::Text("%zu. %s", index + 1U, group.members[index].c_str());
        ImGui::SameLine();
        ImGui::BeginDisabled(index == 0U);
        if (ImGui::SmallButton("Up")) {
            std::string error;
            if (!document_.moveGroupMember(group.name, group.members[index], -1, &error)) {
                status_ = std::move(error);
            } else {
                status_.clear();
            }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(index + 1U >= group.members.size());
        if (ImGui::SmallButton("Down")) {
            std::string error;
            if (!document_.moveGroupMember(group.name, group.members[index], 1, &error)) {
                status_ = std::move(error);
            } else {
                status_.clear();
            }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::SmallButton("Remove")) {
            std::string error;
            if (!document_.removeGroupMember(group.name, group.members[index], &error)) {
                status_ = std::move(error);
            } else {
                status_.clear();
            }
            ImGui::PopID();
            break;
        }
        ImGui::PopID();
    }
}

void EditorVariantWindow::drawRuntimePreview() {
    ImGui::Separator();
    ImGui::TextUnformatted("Runtime preview");
    if (catalog_ == nullptr || variants_ == nullptr) {
        ImGui::TextDisabled("asset_catalog.json is not loaded");
        return;
    }

    const std::span<const hbn::asset::AssetVariantSet> assets = catalog_->assets();
    if (assets.empty()) {
        ImGui::TextDisabled("catalog contains no variant assets");
        return;
    }
    selectedCatalogAsset_ =
        std::clamp(selectedCatalogAsset_, 0, static_cast<int>(assets.size()) - 1);
    const hbn::asset::AssetVariantSet& asset =
        assets[static_cast<std::size_t>(selectedCatalogAsset_)];
    const std::string assetLabel = asset.logical.toHex() + "  " + asset.source;
    ImGui::SetNextItemWidth(420.0F);
    if (ImGui::BeginCombo("##catalog-asset", assetLabel.c_str())) {
        for (std::size_t index = 0; index < assets.size(); ++index) {
            const std::string label = assets[index].logical.toHex() + "  " + assets[index].source;
            if (ImGui::Selectable(label.c_str(),
                                  selectedCatalogAsset_ == static_cast<int>(index))) {
                selectedCatalogAsset_ = static_cast<int>(index);
                selectedCatalogVariant_ = 0;
            }
        }
        ImGui::EndCombo();
    }

    const std::vector<std::string> names = catalog_->variantNames(asset.logical);
    if (selectedCatalogVariant_ < 0 ||
        static_cast<std::size_t>(selectedCatalogVariant_) >= names.size()) {
        selectedCatalogVariant_ = 0;
    }
    if (!names.empty()) {
        ImGui::SetNextItemWidth(180.0F);
        if (ImGui::BeginCombo("##catalog-variant",
                              names[static_cast<std::size_t>(selectedCatalogVariant_)].c_str())) {
            for (std::size_t index = 0; index < names.size(); ++index) {
                if (ImGui::Selectable(names[index].c_str(),
                                      selectedCatalogVariant_ == static_cast<int>(index))) {
                    selectedCatalogVariant_ = static_cast<int>(index);
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Apply asset variant")) {
            std::string error;
            const std::string& name = names[static_cast<std::size_t>(selectedCatalogVariant_)];
            if (!variants_->setVariant(asset.logical, name, &error)) {
                status_ = std::move(error);
            } else {
                status_ = "variant switch requested: " + name;
            }
        }
        const std::string active = variants_->activeVariant(asset.logical);
        const hbn::asset::VariantStatus status = variants_->status(asset.logical);
        ImGui::SameLine();
        ImGui::Text("active: %s  state: %s", active.empty() ? "-" : active.c_str(),
                    stateName(status.state));
        if (!status.error.empty()) {
            ImGui::TextColored(ImVec4(1.0F, 0.45F, 0.45F, 1.0F), "%s", status.error.c_str());
        }
        if (!catalog_->hasVariant(asset.logical,
                                  names[static_cast<std::size_t>(selectedCatalogVariant_)])) {
            ImGui::TextDisabled("missing variant falls back to default");
        }
    }

    ImGui::Separator();
    const std::vector<std::string> groupNames = catalog_->groupNames();
    if (groupNames.empty()) {
        ImGui::TextDisabled("catalog contains no variant groups");
        return;
    }
    selectedRuntimeGroup_ =
        std::clamp(selectedRuntimeGroup_, 0, static_cast<int>(groupNames.size()) - 1);
    ImGui::SetNextItemWidth(220.0F);
    if (ImGui::BeginCombo("##catalog-group",
                          groupNames[static_cast<std::size_t>(selectedRuntimeGroup_)].c_str())) {
        for (std::size_t index = 0; index < groupNames.size(); ++index) {
            if (ImGui::Selectable(groupNames[index].c_str(),
                                  selectedRuntimeGroup_ == static_cast<int>(index))) {
                selectedRuntimeGroup_ = static_cast<int>(index);
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button("Apply group variant")) {
        if (names.empty()) {
            status_ = "selected asset has no variants";
        } else {
            std::string error;
            const std::string& name = names[static_cast<std::size_t>(selectedCatalogVariant_)];
            if (!variants_->setGroupVariant(
                    groupNames[static_cast<std::size_t>(selectedRuntimeGroup_)], name, &error)) {
                status_ = std::move(error);
            } else {
                status_ = "group variant switch requested: " + name;
            }
        }
    }
    const std::span<const std::string> members =
        catalog_->groupAssets(groupNames[static_cast<std::size_t>(selectedRuntimeGroup_)]);
    ImGui::Text("members: %zu", members.size());
    for (const std::string& member : members) {
        hbn::asset::AssetGuid guid;
        if (!parseGuid(member, guid)) {
            ImGui::BulletText("%s (invalid)", member.c_str());
            continue;
        }
        const bool has =
            names.empty() ||
            catalog_->hasVariant(guid, names[static_cast<std::size_t>(selectedCatalogVariant_)]);
        ImGui::BulletText("%s%s", member.c_str(), has ? "" : " (falls back to default)");
    }
}

void EditorVariantWindow::drawContent() {
    drawProjectVariants();
    drawProjectGroups();

    ImGui::Separator();
    ImGui::BeginDisabled(projectConfig_ == nullptr || projectFile_.empty());
    if (ImGui::Button("Save project")) {
        std::string error;
        if (!saveProject(&error)) {
            status_ = std::move(error);
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextDisabled("%s", projectFile_.empty() ? "no project file" : projectFile_.c_str());

    drawRuntimePreview();
    if (!status_.empty()) {
        ImGui::Separator();
        ImGui::TextWrapped("%s", status_.c_str());
    }
}

} // namespace hbn::editor
