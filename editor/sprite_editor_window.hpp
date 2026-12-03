#pragma once

#include <hbn/editor/editor_sprite_editor.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

struct ImTextureData;

namespace hbn::editor {

class EditorSpriteEditorWindow {
  public:
    bool openSheetFile(std::string_view path, std::string* error = nullptr);
    bool openTexture(std::string_view texturePath, std::string_view sourcePath, std::uint32_t width,
                     std::uint32_t height, std::string* error = nullptr);
    bool openDemo();
    void setVisible(bool visible) noexcept;
    [[nodiscard]] bool visible() const noexcept;
    void draw();

    [[nodiscard]] EditorSpriteEditor& editor() noexcept;
    [[nodiscard]] const EditorSpriteEditor& editor() const noexcept;

  private:
    enum class DragMode {
        None,
        Move,
        Resize,
        Pivot,
        Create,
        OutlineVertex,
        PhysicsVertex,
        BoneHead,
        SkinWeight,
    };
    enum class GridMode { CellSize, CellCount };

    void loadImageForDocument(std::string_view sourcePath);
    void uploadTexture();
    void syncNameBuffer();
    void drawToolbar();
    void drawSpriteList();
    void drawCanvas();
    void drawProperties();
    void drawBones();
    void drawSkin();
    void drawAtlas();
    void drawSecondaryTextures();
    void drawSlicing();
    void syncBoneNameBuffer();
    void syncSecondaryTextures();

    [[nodiscard]] std::uint32_t documentWidth() const noexcept;
    [[nodiscard]] std::uint32_t documentHeight() const noexcept;
    [[nodiscard]] bool screenToTexture(float x, float y, float& outX, float& outY) const;
    void requestFit() noexcept;
    void setStatus(std::string status);
    void setError(std::string error);

    EditorSpriteEditor editor_;
    ImTextureData* imageData_ = nullptr;
    std::vector<std::uint8_t> uploadedPixels_;
    std::uint32_t uploadedWidth_ = 0;
    std::uint32_t uploadedHeight_ = 0;

    std::string status_;
    std::string lastSelectedId_;
    std::string selectedBoneId_;
    std::string lastBoneId_;
    std::string savePath_;
    std::string textureLabel_;
    char nameBuffer_[256]{};
    char boneNameBuffer_[128]{};
    char savePathBuffer_[512]{};
    char gridPrefixBuffer_[128]{"sprite"};
    char secondaryNames_[kMaxSpriteSecondaryTextures][128]{};
    char secondaryTextures_[kMaxSpriteSecondaryTextures][512]{};
    std::size_t secondaryBufferCount_ = 0;

    bool visible_ = false;
    bool showGrid_ = true;
    bool showSkinHeatmap_ = false;
    bool fitRequested_ = true;
    int tool_ = 0;
    int gridMode_ = 1;
    int gridColumns_ = 4;
    int gridRows_ = 4;
    float cellWidth_ = 4.0F;
    float cellHeight_ = 4.0F;
    float spacingX_ = 0.0F;
    float spacingY_ = 0.0F;
    float offsetX_ = 0.0F;
    float offsetY_ = 0.0F;
    float gridStep_ = 4.0F;
    int alphaThreshold_ = 128;
    float contourTolerance_ = 0.5F;
    int alphaComponent_ = 0;
    float skinBrushRadius_ = 8.0F;
    float skinBrushWeight_ = 1.0F;
    float zoom_ = 8.0F;
    float panX_ = 0.0F;
    float panY_ = 0.0F;

    float canvasMinX_ = 0.0F;
    float canvasMinY_ = 0.0F;
    float canvasMaxX_ = 0.0F;
    float canvasMaxY_ = 0.0F;

    DragMode dragMode_ = DragMode::None;
    int dragHandle_ = -1;
    float dragStartX_ = 0.0F;
    float dragStartY_ = 0.0F;
    hbn::Vec4 dragStartRect_{};
    float createStartX_ = 0.0F;
    float createStartY_ = 0.0F;
    float createCurrentX_ = 0.0F;
    float createCurrentY_ = 0.0F;
};

} // namespace hbn::editor
