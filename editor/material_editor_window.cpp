#include "material_editor_window.hpp"

#include <hbn/platform/file_system.hpp>

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cstdio>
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
    if (count != 0) {
        std::memcpy(buffer.data(), value.data(), count);
    }
    buffer[count] = '\0';
}

const char* textureSlotLabel(const MaterialTextureSlot slot) {
    switch (slot) {
    case MaterialTextureSlot::BaseColor:
        return "Base color";
    case MaterialTextureSlot::MetallicRoughness:
        return "Metallic roughness";
    case MaterialTextureSlot::Normal:
        return "Normal";
    case MaterialTextureSlot::Occlusion:
        return "Occlusion";
    case MaterialTextureSlot::Emissive:
        return "Emissive";
    case MaterialTextureSlot::Count:
        break;
    }
    return "Texture";
}

bool editWrapMode(const char* label, MaterialWrapMode& value) {
    int current = static_cast<int>(value);
    const char* items[] = {"Clamp", "Repeat", "Mirror"};
    if (!ImGui::Combo(label, &current, items, 3)) {
        return false;
    }
    value = static_cast<MaterialWrapMode>(current);
    return true;
}

bool editFilterMode(const char* label, MaterialFilterMode& value) {
    int current = static_cast<int>(value);
    const char* items[] = {"Linear", "Nearest"};
    if (!ImGui::Combo(label, &current, items, 2)) {
        return false;
    }
    value = static_cast<MaterialFilterMode>(current);
    return true;
}

} // namespace

void MaterialEditorWindow::setVisible(const bool visible) noexcept { visible_ = visible; }

bool MaterialEditorWindow::visible() const noexcept { return visible_; }

void MaterialEditorWindow::setFileSystem(platform::IFileSystem* files) noexcept { files_ = files; }

bool MaterialEditorWindow::createNew() {
    std::string error;
    if (!document_.createNew(nameBuffer_.data(), &error)) {
        reportStatus(std::move(error));
        return false;
    }
    syncBuffers();
    reportStatus("New material document");
    return true;
}

bool MaterialEditorWindow::openFile(const std::string_view path, platform::IFileSystem& files,
                                    std::string* error) {
    std::string message;
    if (!document_.loadFromFile(path, files, &message)) {
        reportStatus(message);
        if (error != nullptr) {
            *error = std::move(message);
        }
        return false;
    }
    syncBuffers();
    status_.clear();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool MaterialEditorWindow::saveToFile(const std::string_view path, platform::IFileSystem& files,
                                      std::string* error) {
    std::string message;
    if (!document_.saveToFile(path, files, &message)) {
        reportStatus(message);
        if (error != nullptr) {
            *error = std::move(message);
        }
        return false;
    }
    syncBuffers();
    reportStatus("Saved " + std::string(path));
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

MaterialDocument& MaterialEditorWindow::document() noexcept { return document_; }

const MaterialDocument& MaterialEditorWindow::document() const noexcept { return document_; }

void MaterialEditorWindow::reportStatus(std::string message) { status_ = std::move(message); }

void MaterialEditorWindow::syncBuffers() {
    if (!document_.isOpen()) {
        return;
    }
    copyText(pathBuffer_, document_.path());
    copyText(nameBuffer_, document_.source().name);
    copyText(parentBuffer_, document_.source().parent);
    copyText(diffusionBuffer_, document_.source().diffusionProfile);
    for (std::size_t slot = 0; slot < kMaterialTextureSlotCount; ++slot) {
        const auto& texture = document_.source().textures[slot];
        copyText(texturePaths_[slot], texture ? texture->path : std::string_view{});
    }
    if (document_.source().variants.empty()) {
        selectedVariant_ = -1;
    } else if (selectedVariant_ < 0 ||
               static_cast<std::size_t>(selectedVariant_) >= document_.source().variants.size()) {
        selectedVariant_ = 0;
    }
}

void MaterialEditorWindow::draw() {
    if (!visible_) {
        return;
    }
    ImGui::SetNextWindowSize(ImVec2(920.0F, 720.0F), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Material", &visible_)) {
        ImGui::End();
        return;
    }
    drawContent();
    ImGui::End();
}

void MaterialEditorWindow::drawContent() {
    if (!document_.isOpen()) {
        createNew();
    }
    drawToolbar();
    ImGui::Separator();
    drawIdentity();
    ImGui::Separator();
    drawSurface();
    ImGui::Separator();
    drawAdvanced();
    ImGui::Separator();
    drawTextures();
    ImGui::Separator();
    drawVariants();
    ImGui::Separator();
    drawValidation();
    if (!status_.empty()) {
        ImGui::Separator();
        ImGui::TextWrapped("%s", status_.c_str());
    }
}

void MaterialEditorWindow::drawToolbar() {
    if (ImGui::Button("New")) {
        createNew();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(360.0F);
    ImGui::InputText("##material-path", pathBuffer_.data(), pathBuffer_.size());
    ImGui::SameLine();
    ImGui::BeginDisabled(files_ == nullptr);
    if (ImGui::Button("Open")) {
        std::string error;
        openFile(pathBuffer_.data(), *files_, &error);
    }
    ImGui::SameLine();
    if (ImGui::Button("Save")) {
        std::string error;
        saveToFile(pathBuffer_.data(), *files_, &error);
    }
    ImGui::EndDisabled();
    if (files_ == nullptr) {
        ImGui::SameLine();
        ImGui::TextDisabled("File system unavailable");
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!document_.canUndo());
    if (ImGui::Button("Undo")) {
        document_.undo();
        syncBuffers();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!document_.canRedo());
    if (ImGui::Button("Redo")) {
        document_.redo();
        syncBuffers();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Validate")) {
        document_.validate(validation_);
        reportStatus(validation_.ok() ? "Validation passed" : "Validation failed");
    }
    ImGui::SameLine();
    ImGui::TextDisabled("schema 1  %s", document_.isDirty() ? "dirty" : "saved");
}

void MaterialEditorWindow::drawIdentity() {
    ImGui::TextUnformatted("Identity");
    ImGui::SetNextItemWidth(320.0F);
    ImGui::InputText("Name", nameBuffer_.data(), nameBuffer_.size());
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        std::string error;
        if (!document_.setName(nameBuffer_.data(), &error)) {
            reportStatus(std::move(error));
        }
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(320.0F);
    ImGui::InputText("Parent", parentBuffer_.data(), parentBuffer_.size());
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        std::string error;
        if (!document_.setParent(parentBuffer_.data(), &error)) {
            reportStatus(std::move(error));
        }
    }

    const MaterialSource& source = document_.source();
    int type = static_cast<int>(source.type);
    const char* types[] = {"Lit", "Unlit"};
    ImGui::SetNextItemWidth(160.0F);
    if (ImGui::Combo("Type", &type, types, 2)) {
        std::string error;
        if (!document_.setType(static_cast<MaterialSourceType>(type), &error)) {
            reportStatus(std::move(error));
        }
    }
    ImGui::SameLine();
    int alpha = static_cast<int>(source.alphaMode);
    const char* alphas[] = {"Opaque", "Mask", "Blend"};
    ImGui::SetNextItemWidth(160.0F);
    if (ImGui::Combo("Alpha mode", &alpha, alphas, 3)) {
        std::string error;
        if (!document_.setAlphaMode(static_cast<MaterialAlphaMode>(alpha), &error)) {
            reportStatus(std::move(error));
        }
    }
    ImGui::SameLine();
    bool doubleSided = source.doubleSided;
    if (ImGui::Checkbox("Double sided", &doubleSided)) {
        std::string error;
        if (!document_.setDoubleSided(doubleSided, &error)) {
            reportStatus(std::move(error));
        }
    }
    int renderQueue = source.renderQueue;
    ImGui::SetNextItemWidth(160.0F);
    if (ImGui::InputInt("Render queue", &renderQueue)) {
        std::string error;
        if (!document_.setRenderQueue(renderQueue, &error)) {
            reportStatus(std::move(error));
        }
    }
}

void MaterialEditorWindow::drawSurface() {
    const MaterialSource& source = document_.source();
    ImGui::TextUnformatted("Surface");
    float color[4] = {source.baseColor.x, source.baseColor.y, source.baseColor.z,
                      source.baseColor.w};
    if (ImGui::ColorEdit4("Base color", color, ImGuiColorEditFlags_Float)) {
        std::string error;
        if (!document_.setBaseColor(Vec4{color[0], color[1], color[2], color[3]}, &error)) {
            reportStatus(std::move(error));
        }
    }
    float emissive[3] = {source.emissive.x, source.emissive.y, source.emissive.z};
    if (ImGui::ColorEdit3("Emissive", emissive, ImGuiColorEditFlags_Float)) {
        std::string error;
        if (!document_.setEmissive(Vec3{emissive[0], emissive[1], emissive[2]}, &error)) {
            reportStatus(std::move(error));
        }
    }

    auto slider = [&](const char* label, const float value, const float minimum,
                      const float maximum, auto&& apply) {
        float edited = value;
        if (ImGui::SliderFloat(label, &edited, minimum, maximum)) {
            std::string error;
            if (!apply(edited, &error)) {
                reportStatus(std::move(error));
            }
        }
    };
    slider("Metallic", source.metallic, 0.0F, 1.0F, [this](const float value, std::string* error) {
        return document_.setMetallic(value, error);
    });
    slider("Roughness", source.roughness, 0.0F, 1.0F,
           [this](const float value, std::string* error) {
               return document_.setRoughness(value, error);
           });
    slider("Occlusion", source.occlusionStrength, 0.0F, 1.0F,
           [this](const float value, std::string* error) {
               return document_.setOcclusionStrength(value, error);
           });
    slider("Alpha cutoff", source.alphaCutoff, 0.0F, 1.0F,
           [this](const float value, std::string* error) {
               return document_.setAlphaCutoff(value, error);
           });

    auto drag = [&](const char* label, const float value, const float speed, auto&& apply) {
        float edited = value;
        if (ImGui::DragFloat(label, &edited, speed)) {
            std::string error;
            if (!apply(edited, &error)) {
                reportStatus(std::move(error));
            }
        }
    };
    drag("Emissive strength", source.emissiveStrength, 0.01F,
         [this](const float value, std::string* error) {
             return document_.setEmissiveStrength(value, error);
         });
    drag("Normal scale", source.normalScale, 0.01F, [this](const float value, std::string* error) {
        return document_.setNormalScale(value, error);
    });
}

void MaterialEditorWindow::drawAdvanced() {
    if (!ImGui::CollapsingHeader("Advanced")) {
        return;
    }
    const MaterialSource& source = document_.source();
    auto feature = [&](const MaterialFeature value, const char* label) {
        bool enabled = (source.features & featureMask(value)) != 0;
        if (ImGui::Checkbox(label, &enabled)) {
            std::string error;
            if (!document_.setFeature(value, enabled, &error)) {
                reportStatus(std::move(error));
            }
        }
    };
    feature(MaterialFeature::ClearCoat, "Clear coat##feature");
    ImGui::SameLine();
    feature(MaterialFeature::Transmission, "Transmission##feature");
    ImGui::SameLine();
    feature(MaterialFeature::Ior, "IOR##feature");
    feature(MaterialFeature::Iridescence, "Iridescence##feature");
    ImGui::SameLine();
    feature(MaterialFeature::Anisotropy, "Anisotropy##feature");
    ImGui::SameLine();
    feature(MaterialFeature::EmissiveStrength, "Emissive strength##feature");
    feature(MaterialFeature::Subsurface, "Subsurface##feature");

    auto drag = [&](const char* label, const float value, const float speed, auto&& apply) {
        float edited = value;
        if (ImGui::DragFloat(label, &edited, speed)) {
            std::string error;
            if (!apply(edited, &error)) {
                reportStatus(std::move(error));
            }
        }
    };
    drag("Clear coat", source.clearCoat, 0.01F, [this](const float value, std::string* error) {
        return document_.setClearCoat(value, error);
    });
    drag("Clear coat roughness", source.clearCoatRoughness, 0.01F,
         [this](const float value, std::string* error) {
             return document_.setClearCoatRoughness(value, error);
         });
    drag("Clear coat normal scale", source.clearCoatNormalScale, 0.01F,
         [this](const float value, std::string* error) {
             return document_.setClearCoatNormalScale(value, error);
         });
    drag("Transmission", source.transmission, 0.01F, [this](const float value, std::string* error) {
        return document_.setTransmission(value, error);
    });
    drag("Thickness", source.thickness, 0.001F, [this](const float value, std::string* error) {
        return document_.setThickness(value, error);
    });
    drag("IOR", source.ior, 0.01F,
         [this](const float value, std::string* error) { return document_.setIor(value, error); });
    drag("Iridescence", source.iridescence, 0.01F, [this](const float value, std::string* error) {
        return document_.setIridescence(value, error);
    });
    drag("Iridescence IOR", source.iridescenceIor, 0.01F,
         [this](const float value, std::string* error) {
             return document_.setIridescenceIor(value, error);
         });
    drag("Iridescence thickness", source.iridescenceThickness, 1.0F,
         [this](const float value, std::string* error) {
             return document_.setIridescenceThickness(value, error);
         });
    drag("Anisotropy", source.anisotropy, 0.01F, [this](const float value, std::string* error) {
        return document_.setAnisotropy(value, error);
    });
    drag("Anisotropy rotation", source.anisotropyRotation, 0.01F,
         [this](const float value, std::string* error) {
             return document_.setAnisotropyRotation(value, error);
         });
    drag("Subsurface mask", source.subsurfaceMask, 0.01F,
         [this](const float value, std::string* error) {
             return document_.setSubsurfaceMask(value, error);
         });

    bool packed = source.maskMapPacked;
    if (ImGui::Checkbox("Mask map packed", &packed)) {
        std::string error;
        if (!document_.setMaskMapPacked(packed, &error)) {
            reportStatus(std::move(error));
        }
    }
    ImGui::SetNextItemWidth(240.0F);
    ImGui::InputText("Diffusion profile", diffusionBuffer_.data(), diffusionBuffer_.size());
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        std::string error;
        if (!document_.setDiffusionProfile(diffusionBuffer_.data(), &error)) {
            reportStatus(std::move(error));
        }
    }
}

void MaterialEditorWindow::drawTextures() {
    if (!ImGui::CollapsingHeader("Textures", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    const MaterialSource& source = document_.source();
    for (std::size_t slot = 0; slot < kMaterialTextureSlotCount; ++slot) {
        ImGui::PushID(static_cast<int>(slot));
        ImGui::TextUnformatted(textureSlotLabel(static_cast<MaterialTextureSlot>(slot)));
        ImGui::SetNextItemWidth(420.0F);
        ImGui::InputText("Path", texturePaths_[slot].data(), texturePaths_[slot].size());
        ImGui::SameLine();
        if (ImGui::Button("Set")) {
            std::string error;
            if (texturePaths_[slot].data()[0] == '\0') {
                reportStatus("Texture path must not be empty");
            } else {
                MaterialTextureSource texture;
                if (source.textures[slot]) {
                    texture = *source.textures[slot];
                }
                texture.path = texturePaths_[slot].data();
                if (!document_.setTexture(static_cast<MaterialTextureSlot>(slot), texture,
                                          &error)) {
                    reportStatus(std::move(error));
                }
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Clear")) {
            std::string error;
            if (!document_.setTexture(static_cast<MaterialTextureSlot>(slot), std::nullopt,
                                      &error)) {
                reportStatus(std::move(error));
            } else {
                texturePaths_[slot][0] = '\0';
            }
        }
        if (source.textures[slot]) {
            MaterialTextureSource texture = *source.textures[slot];
            int uvSet = static_cast<int>(texture.uvSet);
            ImGui::SetNextItemWidth(80.0F);
            bool changed = false;
            if (ImGui::InputInt("UV set", &uvSet)) {
                if (uvSet >= 0 && uvSet <= 15) {
                    texture.uvSet = static_cast<std::uint32_t>(uvSet);
                    changed = true;
                }
            }
            ImGui::SameLine();
            changed |= editWrapMode("Wrap S", texture.sampler.wrapS);
            ImGui::SameLine();
            changed |= editWrapMode("Wrap T", texture.sampler.wrapT);
            changed |= editFilterMode("Min filter", texture.sampler.minFilter);
            ImGui::SameLine();
            changed |= editFilterMode("Mag filter", texture.sampler.magFilter);
            ImGui::SameLine();
            changed |= editFilterMode("Mip filter", texture.sampler.mipFilter);
            if (changed) {
                std::string error;
                if (!document_.setTexture(static_cast<MaterialTextureSlot>(slot), texture,
                                          &error)) {
                    reportStatus(std::move(error));
                }
            }
        } else {
            ImGui::TextDisabled("empty slot");
        }
        ImGui::Separator();
        ImGui::PopID();
    }
}

void MaterialEditorWindow::drawVariants() {
    if (!ImGui::CollapsingHeader("Variants", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    const MaterialSource& source = document_.source();
    ImGui::BeginChild("##variant-list", ImVec2(220.0F, 110.0F), ImGuiChildFlags_Borders);
    for (std::size_t index = 0; index < source.variants.size(); ++index) {
        ImGui::PushID(static_cast<int>(index));
        if (ImGui::Selectable(source.variants[index].first.c_str(),
                              selectedVariant_ == static_cast<int>(index))) {
            selectedVariant_ = static_cast<int>(index);
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginGroup();
    ImGui::SetNextItemWidth(180.0F);
    ImGui::InputText("New variant", newVariantName_.data(), newVariantName_.size());
    ImGui::SameLine();
    if (ImGui::Button("Add")) {
        std::string error;
        if (!document_.setVariant(newVariantName_.data(), MaterialVariant{}, &error)) {
            reportStatus(std::move(error));
        } else {
            selectedVariant_ = static_cast<int>(document_.source().variants.size()) - 1;
            newVariantName_[0] = '\0';
        }
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(selectedVariant_ < 0);
    if (ImGui::Button("Remove") && selectedVariant_ >= 0) {
        const std::string name = source.variants[static_cast<std::size_t>(selectedVariant_)].first;
        std::string error;
        if (!document_.removeVariant(name, &error)) {
            reportStatus(std::move(error));
        } else {
            selectedVariant_ = -1;
        }
    }
    ImGui::EndDisabled();
    ImGui::EndGroup();

    if (selectedVariant_ < 0 ||
        static_cast<std::size_t>(selectedVariant_) >= source.variants.size()) {
        return;
    }
    ImGui::PushID("variant-editor");
    const std::string variantName =
        source.variants[static_cast<std::size_t>(selectedVariant_)].first;
    MaterialVariant variant = source.variants[static_cast<std::size_t>(selectedVariant_)].second;
    bool changed = false;

    auto optionalFloat = [&](const char* id, std::optional<float>& value, const float minimum,
                             const float maximum) {
        bool override = value.has_value();
        const std::string checkbox = std::string("##override-") + id;
        if (ImGui::Checkbox(checkbox.c_str(), &override)) {
            value = override ? std::optional<float>{0.0F} : std::nullopt;
            changed = true;
        }
        ImGui::SameLine();
        if (value) {
            float edited = *value;
            if (ImGui::SliderFloat(id, &edited, minimum, maximum)) {
                value = edited;
                changed = true;
            }
        } else {
            ImGui::TextDisabled("%s (inherit)", id);
        }
        ImGui::SameLine();
    };
    optionalFloat("Metallic", variant.metallic, 0.0F, 1.0F);
    optionalFloat("Roughness", variant.roughness, 0.0F, 1.0F);
    optionalFloat("Occlusion", variant.occlusionStrength, 0.0F, 1.0F);
    optionalFloat("Alpha cutoff", variant.alphaCutoff, 0.0F, 1.0F);
    optionalFloat("Normal scale", variant.normalScale, -10.0F, 10.0F);
    optionalFloat("Emissive strength", variant.emissiveStrength, 0.0F, 100.0F);

    bool hasType = variant.type.has_value();
    if (ImGui::Checkbox("Override type", &hasType)) {
        variant.type =
            hasType ? std::optional<MaterialSourceType>{MaterialSourceType::Lit} : std::nullopt;
        changed = true;
    }
    if (variant.type) {
        ImGui::SameLine();
        int type = static_cast<int>(*variant.type);
        const char* types[] = {"Lit", "Unlit"};
        ImGui::SetNextItemWidth(120.0F);
        if (ImGui::Combo("##variant-type", &type, types, 2)) {
            variant.type = static_cast<MaterialSourceType>(type);
            changed = true;
        }
    }
    bool hasAlpha = variant.alphaMode.has_value();
    if (ImGui::Checkbox("Override alpha", &hasAlpha)) {
        variant.alphaMode =
            hasAlpha ? std::optional<MaterialAlphaMode>{MaterialAlphaMode::Opaque} : std::nullopt;
        changed = true;
    }
    if (variant.alphaMode) {
        ImGui::SameLine();
        int alpha = static_cast<int>(*variant.alphaMode);
        const char* alphas[] = {"Opaque", "Mask", "Blend"};
        ImGui::SetNextItemWidth(120.0F);
        if (ImGui::Combo("##variant-alpha", &alpha, alphas, 3)) {
            variant.alphaMode = static_cast<MaterialAlphaMode>(alpha);
            changed = true;
        }
    }
    bool hasDouble = variant.doubleSided.has_value();
    if (ImGui::Checkbox("Override double sided", &hasDouble)) {
        variant.doubleSided = hasDouble ? std::optional<bool>{false} : std::nullopt;
        changed = true;
    }
    if (variant.doubleSided) {
        ImGui::SameLine();
        bool value = *variant.doubleSided;
        if (ImGui::Checkbox("##variant-double", &value)) {
            variant.doubleSided = value;
            changed = true;
        }
    }
    bool hasQueue = variant.renderQueue.has_value();
    if (ImGui::Checkbox("Override queue", &hasQueue)) {
        variant.renderQueue = hasQueue ? std::optional<std::int32_t>{2000} : std::nullopt;
        changed = true;
    }
    if (variant.renderQueue) {
        ImGui::SameLine();
        int queue = *variant.renderQueue;
        ImGui::SetNextItemWidth(100.0F);
        if (ImGui::InputInt("##variant-queue", &queue)) {
            variant.renderQueue = queue;
            changed = true;
        }
    }

    bool hasColor = variant.baseColor.has_value();
    if (ImGui::Checkbox("Override base color", &hasColor)) {
        variant.baseColor =
            hasColor ? std::optional<Vec4>{Vec4{1.0F, 1.0F, 1.0F, 1.0F}} : std::nullopt;
        changed = true;
    }
    if (variant.baseColor) {
        float color[4] = {variant.baseColor->x, variant.baseColor->y, variant.baseColor->z,
                          variant.baseColor->w};
        if (ImGui::ColorEdit4("##variant-base-color", color, ImGuiColorEditFlags_Float)) {
            variant.baseColor = Vec4{color[0], color[1], color[2], color[3]};
            changed = true;
        }
    }

    if (changed) {
        std::string error;
        if (!document_.setVariant(variantName, variant, &error)) {
            reportStatus(std::move(error));
        }
    }
    ImGui::PopID();
}

void MaterialEditorWindow::drawValidation() {
    document_.validate(validation_);
    if (validation_.ok()) {
        ImGui::TextDisabled("Validation: ok (%zu warnings)", validation_.warningCount());
        return;
    }
    ImGui::TextColored(ImVec4(1.0F, 0.45F, 0.45F, 1.0F), "Validation: %zu errors, %zu warnings",
                       validation_.errorCount(), validation_.warningCount());
    for (const MaterialValidationIssue& issue : validation_.issues) {
        ImGui::BulletText("%s: %s", issue.code.c_str(), issue.message.c_str());
    }
}

} // namespace hbn::editor
