#pragma once

#include <hbn/asset/asset.hpp>
#include <hbn/editor/editor_variant.hpp>

#include <array>
#include <string>
#include <string_view>

namespace hbn::asset {
class AssetCatalogService;
class AssetVariantService;
} // namespace hbn::asset

namespace hbn::editor {

class ProjectConfig;

class EditorVariantWindow {
  public:
    void bindProject(ProjectConfig* config, std::string projectFile);
    bool saveProject(std::string* error = nullptr);
    void bindRuntime(hbn::asset::AssetCatalogService* catalog,
                     hbn::asset::AssetVariantService* variants);
    void openAsset(hbn::asset::AssetGuid logical);

    void drawContent();

    [[nodiscard]] EditorVariantDocument& document() noexcept { return document_; }
    [[nodiscard]] const EditorVariantDocument& document() const noexcept { return document_; }

  private:
    void drawProjectVariants();
    void drawProjectGroups();
    void drawRuntimePreview();

    ProjectConfig* projectConfig_ = nullptr;
    hbn::asset::AssetCatalogService* catalog_ = nullptr;
    hbn::asset::AssetVariantService* variants_ = nullptr;
    EditorVariantDocument document_;
    std::string projectFile_;
    std::string status_;
    std::array<char, 128> newVariantName_{};
    std::array<char, 128> newGroupName_{};
    std::array<char, 256> newGroupMember_{};
    int selectedVariant_ = 0;
    int selectedGroup_ = 0;
    int selectedCatalogAsset_ = 0;
    int selectedCatalogVariant_ = 0;
    int selectedRuntimeGroup_ = 0;
};

} // namespace hbn::editor
