#pragma once

#include <hbn/editor/editor_command_stack.hpp>
#include <hbn/editor/sprite_sheet.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::editor {

// Authoring session for one .spritesheet. The ImGui window lives in the
// editor executable; this class stays headless so model, slicing, JSON, and
// undo behavior can be tested without a graphics device.
class EditorSpriteEditor {
  public:
    explicit EditorSpriteEditor(std::size_t historyLimit = 200);

    bool open(SpriteSheetDocument document, std::string sourcePath = {},
              std::string* error = nullptr);
    bool openTexture(std::string texture, std::uint32_t width, std::uint32_t height,
                     std::string sourcePath = {}, std::string* error = nullptr);
    void close();
    [[nodiscard]] bool isOpen() const noexcept;

    [[nodiscard]] const SpriteSheetDocument& document() const noexcept;
    [[nodiscard]] SpriteSheetDocument& document() noexcept;
    [[nodiscard]] const SpriteSheetDocument& appliedDocument() const noexcept;
    [[nodiscard]] const std::string& sourcePath() const noexcept;
    void setSourcePath(std::string path);
    [[nodiscard]] bool dirty() const noexcept;

    [[nodiscard]] const SpriteAtlasSettings& atlasSettings() const noexcept;
    bool setAtlasSettings(SpriteAtlasSettings settings, std::string* error = nullptr);
    [[nodiscard]] const SpriteAtlasLayout& atlasLayout() const noexcept;
    [[nodiscard]] bool atlasLayoutValid() const noexcept;
    void invalidateAtlasLayout() noexcept;
    bool rebuildAtlas(std::string* error = nullptr);

    bool loadJson(std::string_view json, std::string* error = nullptr);
    bool loadFile(std::string_view path, std::string* error = nullptr);
    bool saveJson(std::string& out, bool pretty = true, std::string* error = nullptr) const;
    bool saveFile(std::string_view path, bool pretty = true, std::string* error = nullptr);
    bool load(std::string_view path, std::string* error = nullptr);
    bool save(std::string_view path, bool pretty = true, std::string* error = nullptr);

    bool setTextureImage(std::uint32_t width, std::uint32_t height, std::vector<std::uint8_t> rgba,
                         std::string* error = nullptr);
    void clearTextureImage();
    [[nodiscard]] std::uint32_t textureWidth() const noexcept;
    [[nodiscard]] std::uint32_t textureHeight() const noexcept;
    [[nodiscard]] const std::vector<std::uint8_t>& texturePixels() const noexcept;

    bool select(std::string_view id);
    void clearSelection();
    [[nodiscard]] const std::string& selectedId() const noexcept;
    [[nodiscard]] const SpriteSheetEntry* selected() const noexcept;
    [[nodiscard]] SpriteSheetEntry* selected() noexcept;

    bool addEntry(SpriteSheetEntry entry, std::string* error = nullptr);
    bool addSprite(SpriteSheetEntry entry, std::string* error = nullptr);
    bool addRect(Vec4 rect, std::string name = {}, std::string* error = nullptr);
    bool duplicateSelected(std::string* error = nullptr);
    bool deleteSelected(std::string* error = nullptr);
    bool moveSelected(Vec2 delta, std::string* error = nullptr);
    bool removeEntry(std::string_view id, std::string* error = nullptr);
    bool renameEntry(std::string_view id, std::string name, std::string* error = nullptr);
    bool setRect(std::string_view id, Vec4 rect, std::string* error = nullptr);
    bool setPivot(std::string_view id, Vec2 pivot, std::string* error = nullptr);
    bool setAlignment(std::string_view id, SpriteAlignment alignment, std::string* error = nullptr);
    bool setBorder(std::string_view id, Vec4 border, std::string* error = nullptr);
    bool setSecondaryTextures(std::vector<SpriteSecondaryTexture> textures,
                              std::string* error = nullptr);
    bool setSecondaryTexture(std::size_t index, SpriteSecondaryTexture texture,
                             std::string* error = nullptr);
    bool addSecondaryTexture(SpriteSecondaryTexture texture, std::string* error = nullptr);
    bool removeSecondaryTexture(std::size_t index, std::string* error = nullptr);
    bool setBones(std::string_view spriteId, std::vector<SpriteBone> bones,
                  std::string* error = nullptr);
    bool setSelectedBones(std::vector<SpriteBone> bones, std::string* error = nullptr);
    bool addSelectedBone(SpriteBone bone, std::string* error = nullptr);
    bool updateSelectedBone(std::string_view boneId, SpriteBone bone, std::string* error = nullptr);
    bool setSelectedSkin(SpriteSkin skin, std::string* error = nullptr);
    bool paintSelectedSkinWeight(Vec2 texturePoint, std::string_view boneId, float weight,
                                 float radius, std::string* error = nullptr);
    bool removeSelectedBone(std::string_view boneId, std::string* error = nullptr);
    bool setSelectedRect(Vec4 rect, std::string* error = nullptr);
    bool setSelectedPivot(Vec2 pivot, std::string* error = nullptr);
    bool setSelectedAlignment(SpriteAlignment alignment, std::string* error = nullptr);
    bool setSelectedBorder(Vec4 border, std::string* error = nullptr);
    bool setSelectedOutline(std::vector<Vec2> points, std::string* error = nullptr);
    bool setSelectedPhysicsShape(std::vector<Vec2> points, std::string* error = nullptr);
    bool setSelectedPhysicsShapes(std::vector<std::vector<Vec2>> shapes,
                                  std::string* error = nullptr);
    bool simplifySelectedPhysicsShape(float tolerance, std::size_t maxPoints = 256,
                                      std::string* error = nullptr);
    bool generateSelectedOutlineFromAlpha(std::uint8_t alphaThreshold, float tolerance,
                                          std::size_t maxPoints = 256,
                                          std::string* error = nullptr,
                                          std::size_t componentIndex = 0);
    bool generateSelectedPhysicsShapeFromAlpha(std::uint8_t alphaThreshold, float tolerance,
                                               std::size_t maxPoints = 256,
                                               std::string* error = nullptr,
                                               std::size_t componentIndex = 0);
    bool generateSelectedPhysicsShapesFromAlpha(std::uint8_t alphaThreshold, float tolerance,
                                                std::size_t maxPoints = 256,
                                                std::string* error = nullptr);
    bool addSelectedOutlinePoint(Vec2 point, std::string* error = nullptr);
    bool addSelectedPhysicsPoint(Vec2 point, std::string* error = nullptr);
    bool moveSelectedOutlinePoint(std::size_t index, Vec2 point, std::string* error = nullptr);
    bool moveSelectedPhysicsPoint(std::size_t index, Vec2 point, std::string* error = nullptr);
    bool deleteSelectedOutlinePoint(std::size_t index, std::string* error = nullptr);
    bool deleteSelectedPhysicsPoint(std::size_t index, std::string* error = nullptr);
    bool clearSelectedOutline(std::string* error = nullptr);
    bool clearSelectedPhysicsShape(std::string* error = nullptr);
    bool renameSelected(std::string name, std::string* error = nullptr);

    bool sliceGridByCellSize(float cellWidth, float cellHeight, std::string namePrefix = "sprite",
                             float spacingX = 0.0F, float spacingY = 0.0F, Vec2 offset = {},
                             bool replace = true, std::string* error = nullptr);
    bool sliceGridByCellCount(int columns, int rows, std::string namePrefix = "sprite",
                              float spacingX = 0.0F, float spacingY = 0.0F, Vec2 offset = {},
                              bool replace = true, std::string* error = nullptr);

    void beginGesture() noexcept;
    void endGesture();
    [[nodiscard]] bool gestureActive() const noexcept;

    bool undo();
    bool redo();
    [[nodiscard]] bool canUndo() const noexcept;
    [[nodiscard]] bool canRedo() const noexcept;
    void clearHistory();

    bool apply();
    bool revert(std::string* error = nullptr);
    [[nodiscard]] const std::string& error() const noexcept;
    void clearError() noexcept;

  private:
    struct Snapshot {
        SpriteSheetDocument document;
        std::string selectedId;
    };

    [[nodiscard]] Snapshot snapshot() const;
    void restore(const Snapshot& snapshot);
    void record(const Snapshot& before);
    void normalizeSelection();
    void invalidateAtlas() const noexcept;
    bool fail(std::string message, std::string* error);
    void setError(std::string message);

    SpriteSheetDocument document_;
    SpriteSheetDocument applied_;
    mutable SpriteAtlasLayout atlasLayout_;
    mutable bool atlasLayoutValid_ = false;
    std::vector<std::uint8_t> texturePixels_;
    std::string sourcePath_;
    std::string selectedId_;
    std::string error_;
    EditorCommandStack history_;
    Snapshot gestureBefore_;
    bool open_ = false;
    bool gesture_ = false;
};

} // namespace hbn::editor
