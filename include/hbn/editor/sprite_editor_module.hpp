#pragma once

#include <hbn/editor/editor_sprite_editor.hpp>
#include <hbn/editor/sprite_sheet.hpp>

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::editor {

inline constexpr std::string_view kSpriteSheetDataProviderId = "spriteSheet";
inline constexpr std::string_view kSpriteSecondaryTextureDataProviderId = "secondaryTextures";
inline constexpr std::string_view kSpriteBoneDataProviderId = "bones";
inline constexpr std::string_view kSpriteAtlasDataProviderId = "atlas";
inline constexpr std::string_view kEditorDataProviderId = "editor";

enum class SpriteImportMode : std::uint8_t { None, Single, Multiple };

// Headless counterpart of Unity's ISpriteEditorDataProvider. Modules edit the
// selected source through this interface instead of owning the document.
class SpriteEditorDataProvider {
  public:
    virtual ~SpriteEditorDataProvider() = default;

    virtual bool initialize(std::string* error = nullptr) = 0;
    [[nodiscard]] virtual SpriteImportMode importMode() const noexcept = 0;
    [[nodiscard]] virtual float pixelsPerUnit() const noexcept = 0;
    [[nodiscard]] virtual std::uint32_t textureWidth() const noexcept = 0;
    [[nodiscard]] virtual std::uint32_t textureHeight() const noexcept = 0;
    [[nodiscard]] virtual std::span<const SpriteSheetEntry> spriteRects() const noexcept = 0;
    virtual bool setSpriteRects(std::span<const SpriteSheetEntry> rects,
                                std::string* error = nullptr) = 0;
    virtual bool apply(std::string* error = nullptr) = 0;
    virtual bool revert(std::string* error = nullptr) = 0;

    [[nodiscard]] virtual bool hasDataProvider(std::string_view id) const noexcept = 0;
    [[nodiscard]] virtual void* dataProvider(std::string_view id) noexcept = 0;
    [[nodiscard]] virtual const void* dataProvider(std::string_view id) const noexcept = 0;
};

// Unity-style secondary texture data provider. The editor exposes its document
// through this interface so modules can read/write shader bindings without
// touching the window.
class SpriteSecondaryTextureDataProvider {
  public:
    virtual ~SpriteSecondaryTextureDataProvider() = default;

    [[nodiscard]] virtual std::span<const SpriteSecondaryTexture>
    secondaryTextures() const noexcept = 0;
    virtual bool setSecondaryTextures(std::span<const SpriteSecondaryTexture> textures,
                                      std::string* error = nullptr) = 0;
};

// Per-sprite bone authoring provider. A missing sprite returns an empty span;
// callers can use spriteRects() to enumerate valid ids.
class SpriteBoneDataProvider {
  public:
    virtual ~SpriteBoneDataProvider() = default;

    [[nodiscard]] virtual std::span<const SpriteBone>
    spriteBones(std::string_view spriteId) const noexcept = 0;
    virtual bool setSpriteBones(std::string_view spriteId, std::span<const SpriteBone> bones,
                                std::string* error = nullptr) = 0;
};

// Atlas authoring provider. The layout is derived from the current document;
// call rebuildAtlas after changing atlas settings or sprite rects.
class SpriteAtlasDataProvider {
  public:
    virtual ~SpriteAtlasDataProvider() = default;

    [[nodiscard]] virtual const SpriteAtlasSettings& atlasSettings() const noexcept = 0;
    virtual bool setAtlasSettings(SpriteAtlasSettings settings, std::string* error = nullptr) = 0;
    [[nodiscard]] virtual const SpriteAtlasLayout& atlasLayout() const noexcept = 0;
    virtual bool rebuildAtlas(std::string* error = nullptr) = 0;
};

// Sprite Editor module lifecycle. This intentionally mirrors the data-facing
// part of Unity's SpriteEditorModuleBase; drawing remains in the editor window.
class SpriteEditorModule {
  public:
    virtual ~SpriteEditorModule() = default;

    [[nodiscard]] virtual std::string_view id() const noexcept = 0;
    [[nodiscard]] virtual std::string_view moduleName() const noexcept = 0;

    [[nodiscard]] virtual std::vector<std::string_view> requiredDataProviders() const { return {}; }
    [[nodiscard]] virtual bool
    canBeActivated(const SpriteEditorDataProvider& provider) const noexcept {
        (void)provider;
        return true;
    }
    virtual bool activate(SpriteEditorDataProvider& provider, std::string* error = nullptr) {
        (void)provider;
        (void)error;
        return true;
    }
    virtual void deactivate() noexcept {}
    virtual bool apply(SpriteEditorDataProvider& provider, std::string* error = nullptr) {
        (void)provider;
        (void)error;
        return true;
    }
    virtual bool revert(SpriteEditorDataProvider& provider, std::string* error = nullptr) {
        (void)provider;
        (void)error;
        return true;
    }
};

class SpriteEditorModuleRegistry {
  public:
    bool registerModule(std::unique_ptr<SpriteEditorModule> module, std::string* error = nullptr);
    bool unregisterModule(std::string_view id);
    void clear();

    [[nodiscard]] const SpriteEditorModule* find(std::string_view id) const noexcept;
    [[nodiscard]] std::vector<const SpriteEditorModule*> modules() const;
    [[nodiscard]] std::size_t size() const noexcept;
    [[nodiscard]] const std::string& activeId() const noexcept;
    [[nodiscard]] bool canActivate(std::string_view id,
                                   const SpriteEditorDataProvider& provider) const;
    bool activate(std::string_view id, SpriteEditorDataProvider& provider,
                  std::string* error = nullptr);
    void deactivate();
    bool applyActive(SpriteEditorDataProvider& provider, std::string* error = nullptr);
    bool revertActive(SpriteEditorDataProvider& provider, std::string* error = nullptr);

  private:
    [[nodiscard]] SpriteEditorModule* findMutable(std::string_view id) noexcept;

    std::vector<std::unique_ptr<SpriteEditorModule>> modules_;
    std::string activeId_;
};

// Adapter that exposes the existing EditorSpriteEditor as a data provider.
class SpriteSheetDataProvider final : public SpriteEditorDataProvider,
                                      public SpriteSecondaryTextureDataProvider,
                                      public SpriteBoneDataProvider,
                                      public SpriteAtlasDataProvider {
  public:
    explicit SpriteSheetDataProvider(EditorSpriteEditor& editor);

    bool initialize(std::string* error = nullptr) override;
    [[nodiscard]] SpriteImportMode importMode() const noexcept override;
    [[nodiscard]] float pixelsPerUnit() const noexcept override;
    [[nodiscard]] std::uint32_t textureWidth() const noexcept override;
    [[nodiscard]] std::uint32_t textureHeight() const noexcept override;
    [[nodiscard]] std::span<const SpriteSheetEntry> spriteRects() const noexcept override;
    bool setSpriteRects(std::span<const SpriteSheetEntry> rects,
                        std::string* error = nullptr) override;
    [[nodiscard]] std::span<const SpriteSecondaryTexture>
    secondaryTextures() const noexcept override;
    bool setSecondaryTextures(std::span<const SpriteSecondaryTexture> textures,
                              std::string* error = nullptr) override;
    [[nodiscard]] std::span<const SpriteBone>
    spriteBones(std::string_view spriteId) const noexcept override;
    bool setSpriteBones(std::string_view spriteId, std::span<const SpriteBone> bones,
                        std::string* error = nullptr) override;
    [[nodiscard]] const SpriteAtlasSettings& atlasSettings() const noexcept override;
    bool setAtlasSettings(SpriteAtlasSettings settings, std::string* error = nullptr) override;
    [[nodiscard]] const SpriteAtlasLayout& atlasLayout() const noexcept override;
    bool rebuildAtlas(std::string* error = nullptr) override;
    bool apply(std::string* error = nullptr) override;
    bool revert(std::string* error = nullptr) override;

    [[nodiscard]] bool hasDataProvider(std::string_view id) const noexcept override;
    [[nodiscard]] void* dataProvider(std::string_view id) noexcept override;
    [[nodiscard]] const void* dataProvider(std::string_view id) const noexcept override;

    [[nodiscard]] EditorSpriteEditor& editor() noexcept;
    [[nodiscard]] const EditorSpriteEditor& editor() const noexcept;

  private:
    EditorSpriteEditor* editor_ = nullptr;
};

} // namespace hbn::editor
