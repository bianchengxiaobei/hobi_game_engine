#pragma once

#include <hbn/editor/editor_material.hpp>

#include <array>
#include <string>
#include <string_view>

namespace hbn::platform {
class IFileSystem;
}

namespace hbn::editor {

class MaterialEditorWindow {
  public:
    void setVisible(bool visible) noexcept;
    [[nodiscard]] bool visible() const noexcept;
    void setFileSystem(platform::IFileSystem* files) noexcept;

    bool createNew();
    bool openFile(std::string_view path, platform::IFileSystem& files,
                  std::string* error = nullptr);
    bool saveToFile(std::string_view path, platform::IFileSystem& files,
                    std::string* error = nullptr);

    [[nodiscard]] MaterialDocument& document() noexcept;
    [[nodiscard]] const MaterialDocument& document() const noexcept;

    // Floating window wrapper used by the editor shell.
    void draw();
    // Embeddable content used by the Material tab.
    void drawContent();

  private:
    void drawToolbar();
    void drawIdentity();
    void drawSurface();
    void drawAdvanced();
    void drawTextures();
    void drawVariants();
    void drawValidation();
    void syncBuffers();
    void reportStatus(std::string message);

    MaterialDocument document_;
    platform::IFileSystem* files_ = nullptr;
    MaterialValidationReport validation_;
    std::string status_;
    bool visible_ = false;

    std::array<char, 512> pathBuffer_{};
    std::array<char, 128> nameBuffer_{"Material"};
    std::array<char, 256> parentBuffer_{};
    std::array<char, 128> diffusionBuffer_{};
    std::array<std::array<char, 256>, kMaterialTextureSlotCount> texturePaths_{};
    std::array<char, 128> newVariantName_{};
    int selectedVariant_ = -1;
};

} // namespace hbn::editor
