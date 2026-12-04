#pragma once

#include <hbn/core/math.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::editor {

// Current .spritesheet source schema. Version 1 files have no shape arrays,
// version 2 added outline/physicsShape, version 3 added secondary textures,
// version 4 added per-sprite bones, version 5 added atlas settings, version 6
// added the atlas cook mode, version 7 adds the CPU skin lattice, and version 8
// adds disconnected physics shape arrays. Older versions remain readable;
// saving always writes the current version.
inline constexpr std::uint32_t kSpriteSheetFormatVersion = 8;
inline constexpr std::size_t kMaxSpriteShapePoints = 4096;
inline constexpr std::size_t kMaxSpriteSecondaryTextures = 8;
inline constexpr std::size_t kMaxSpriteBones = 256;
inline constexpr std::size_t kMaxSpriteSkinInfluences = 4;
inline constexpr std::uint32_t kMaxSpriteSkinColumns = 16;
inline constexpr std::uint32_t kMaxSpriteSkinRows = 16;

enum class SpriteAlignment : std::uint8_t {
    Center = 0,
    TopLeft = 1,
    TopCenter = 2,
    TopRight = 3,
    LeftCenter = 4,
    RightCenter = 5,
    BottomLeft = 6,
    BottomCenter = 7,
    BottomRight = 8,
    Custom = 9,
};

struct SpriteSecondaryTexture {
    // Shader property name. Entries are shared by every sprite in the sheet.
    std::string name;
    // Project-relative texture path resolved by the importer/editor.
    std::string texture;

    friend bool operator==(const SpriteSecondaryTexture&, const SpriteSecondaryTexture&) = default;
};

struct SpriteBone {
    // Stable per-sprite identifier; parent references use this id.
    std::string id;
    // Display name, unique within the sprite.
    std::string name;
    // Empty for a root bone; otherwise the id of another bone in this sprite.
    std::string parentId;
    // Local translation in sprite pixels. Root bones are relative to the
    // sprite rect's top-left corner; children are relative to the parent head
    // and rotate with the parent. x points right and y points down.
    Vec2 position{};
    // Local clockwise rotation in degrees relative to the parent. Root bones
    // use the sprite-local rotation.
    float rotation = 0.0F;
    // Bone length in sprite pixels; the tip is drawn along the bone direction.
    float length = 1.0F;

    friend bool operator==(const SpriteBone&, const SpriteBone&) = default;
};

// Resolved sprite-local bone pose in sprite pixels. Poses follow the source
// bone order and use the same y-down coordinate system as SpriteBone.
struct SpriteBonePose {
    Vec2 head{};
    Vec2 tail{};
    float rotation = 0.0F;
};

struct SpriteSkinWeight {
    // Id of a bone in the same SpriteSheetEntry.
    std::string boneId;
    float weight = 0.0F;

    friend bool operator==(const SpriteSkinWeight&, const SpriteSkinWeight&) = default;
};

struct SpriteSkinVertex {
    // One to four normalized influences, in source order.
    std::vector<SpriteSkinWeight> influences;

    friend bool operator==(const SpriteSkinVertex&, const SpriteSkinVertex&) = default;
};

// CPU control lattice. Vertices are row-major, top-left to bottom-right.
struct SpriteSkin {
    std::uint32_t columns = 0;
    std::uint32_t rows = 0;
    std::vector<SpriteSkinVertex> vertices;

    [[nodiscard]] bool empty() const noexcept {
        return columns == 0U && rows == 0U && vertices.empty();
    }

    friend bool operator==(const SpriteSkin&, const SpriteSkin&) = default;
};

enum class SpriteAtlasMode : std::uint8_t {
    // Authoring layout only; Parcel keeps the original sheet texture.
    None = 0,
    // Cook exactly one atlas page; fail if the sprites do not fit.
    Single = 1,
    // Cook as many pages as needed.
    Multi = 2,
};

struct SpriteAtlasSettings {
    // Maximum atlas page width in pixels and maximum shelf height.
    std::uint32_t maxSize = 2048;
    // Empty border around each sprite and between shelves.
    std::uint32_t padding = 2;
    // Runtime cook behavior. Authoring layouts still pack when None.
    SpriteAtlasMode mode = SpriteAtlasMode::None;

    friend bool operator==(const SpriteAtlasSettings&, const SpriteAtlasSettings&) = default;
};

// One packed sprite rect in page pixels. Source coordinates remain on the
// SpriteSheetEntry; this rect is the destination in the generated page.
struct SpriteAtlasEntry {
    std::string spriteId;
    Vec4 rect{};

    friend bool operator==(const SpriteAtlasEntry&, const SpriteAtlasEntry&) = default;
};

struct SpriteAtlasPage {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<SpriteAtlasEntry> entries;

    friend bool operator==(const SpriteAtlasPage&, const SpriteAtlasPage&) = default;
};

struct SpriteAtlasLayout {
    std::vector<SpriteAtlasPage> pages;

    friend bool operator==(const SpriteAtlasLayout&, const SpriteAtlasLayout&) = default;
};

struct SpriteSheetEntry {
    std::string id;
    std::string name;
    Vec4 rect{};
    Vec2 pivot{0.5F, 0.5F};
    SpriteAlignment alignment = SpriteAlignment::Custom;
    Vec4 border{};
    // Normalized sprite-local polygon points in [0, 1], origin top-left,
    // x-right/y-down. Contours close from the last point to the first.
    // Empty means "not authored"; physicsShape also accepts an empty fallback
    // rectangle when a planar sprite collider is baked.
    std::vector<Vec2> outline;
    // Primary contour retained for older files; physicsShapes, when non-empty,
    // is the authoritative set of disconnected collision contours.
    std::vector<Vec2> physicsShape;
    std::vector<std::vector<Vec2>> physicsShapes;
    // Optional per-sprite skeleton. Bone ids and names are unique within the
    // entry; parentId is empty for roots.
    std::vector<SpriteBone> bones;
    // Optional CPU skin lattice. Empty means the sprite stays static.
    SpriteSkin skin;

    [[nodiscard]] SpriteBone* findBone(std::string_view boneId) noexcept;
    [[nodiscard]] const SpriteBone* findBone(std::string_view boneId) const noexcept;

    friend bool operator==(const SpriteSheetEntry&, const SpriteSheetEntry&) = default;
};

[[nodiscard]] std::string_view spriteAlignmentName(SpriteAlignment alignment) noexcept;
[[nodiscard]] std::optional<SpriteAlignment> parseSpriteAlignment(std::string_view text) noexcept;
[[nodiscard]] std::string_view spriteAtlasModeName(SpriteAtlasMode mode) noexcept;
[[nodiscard]] std::optional<SpriteAtlasMode> parseSpriteAtlasMode(std::string_view text) noexcept;
[[nodiscard]] Vec2 spritePivotForAlignment(SpriteAlignment alignment) noexcept;
[[nodiscard]] Vec2 spriteSheetPivot(const SpriteSheetEntry& entry) noexcept;
[[nodiscard]] bool isValidSpriteId(std::string_view id) noexcept;
struct SpriteSheetDocument;
// Resolves the entry's bones into sprite-pixel poses. Returns false when the
// hierarchy is invalid (duplicate ids, missing parent, or a cycle).
bool computeSpriteBonePoses(const SpriteSheetEntry& entry, std::vector<SpriteBonePose>& poses,
                            std::string* error = nullptr);
// Builds a deterministic nearest-bone skin: each control point takes up to four
// bone segments, weighted by inverse squared distance and normalized. Existing
// weights are replaced. Used by the editor Skin panel and tests.
bool autoWeightSpriteSkin(const SpriteSheetEntry& entry, std::uint32_t columns, std::uint32_t rows,
                          SpriteSkin& skin, std::string* error = nullptr);
[[nodiscard]] Vec4 spriteSkinHeatmapColor(const SpriteSheetEntry& entry,
                                          const SpriteSkinVertex& vertex);
// Packs every visible sprite rect into deterministic atlas pages using a
// height-sorted shelf algorithm. The page rects are integer pixels in page
// space. The source texture is not copied here; this is the authoring layout
// and is built even when atlas.mode is None.
bool buildSpriteAtlasLayout(const SpriteSheetDocument& document, SpriteAtlasLayout& layout,
                            std::string* error = nullptr);

// Authoring model for one .spritesheet source. It does not own the texture;
// texture is a project-relative path resolved by the importer.
struct SpriteSheetDocument {
    std::string texture;
    float pixelsPerUnit = 100.0F;
    SpriteAtlasSettings atlasSettings;
    std::vector<SpriteSecondaryTexture> secondaryTextures;
    std::vector<SpriteSheetEntry> sprites;
    // Transient editor metadata. The source format derives these from the
    // texture; they are intentionally not serialized into .spritesheet.
    std::uint32_t textureWidth = 0;
    std::uint32_t textureHeight = 0;

    // textureWidth/textureHeight are transient editor metadata; equality is
    // based on the serializable .spritesheet fields only.
    friend bool operator==(const SpriteSheetDocument& left, const SpriteSheetDocument& right) {
        return left.texture == right.texture && left.pixelsPerUnit == right.pixelsPerUnit &&
               left.atlasSettings == right.atlasSettings &&
               left.secondaryTextures == right.secondaryTextures && left.sprites == right.sprites;
    }

    [[nodiscard]] bool validate(std::string* error = nullptr) const;
    [[nodiscard]] SpriteSheetEntry* find(std::string_view id) noexcept;
    [[nodiscard]] const SpriteSheetEntry* find(std::string_view id) const noexcept;

    bool addEntry(SpriteSheetEntry entry, std::string* error = nullptr);
    bool removeEntry(std::string_view id);
    bool renameEntry(std::string_view id, std::string name, std::string* error = nullptr);
    bool setRect(std::string_view id, Vec4 rect, std::string* error = nullptr);
    bool setPivot(std::string_view id, Vec2 pivot, std::string* error = nullptr);
    bool setBorder(std::string_view id, Vec4 border, std::string* error = nullptr);
    bool setAtlasSettings(SpriteAtlasSettings settings, std::string* error = nullptr);
    bool setSecondaryTextures(std::vector<SpriteSecondaryTexture> textures,
                              std::string* error = nullptr);
    bool setSecondaryTexture(std::size_t index, SpriteSecondaryTexture secondaryTexture,
                             std::string* error = nullptr);
    bool addSecondaryTexture(SpriteSecondaryTexture secondaryTexture, std::string* error = nullptr);
    bool removeSecondaryTexture(std::size_t index);
    bool setBones(std::string_view spriteId, std::vector<SpriteBone> bones,
                  std::string* error = nullptr);
    bool setSkin(std::string_view spriteId, SpriteSkin skin, std::string* error = nullptr);
    bool addBone(std::string_view spriteId, SpriteBone bone, std::string* error = nullptr);
    bool updateBone(std::string_view spriteId, std::string_view boneId, SpriteBone bone,
                    std::string* error = nullptr);
    bool removeBone(std::string_view spriteId, std::string_view boneId);
    bool setOutline(std::string_view id, std::vector<Vec2> points, std::string* error = nullptr);
    bool setPhysicsShape(std::string_view id, std::vector<Vec2> points,
                         std::string* error = nullptr);
    bool setPhysicsShapes(std::string_view id, std::vector<std::vector<Vec2>> shapes,
                          std::string* error = nullptr);
    bool setAlignment(std::string_view id, SpriteAlignment alignment, std::string* error = nullptr);

    bool sliceGridByCellSize(float cellWidth, float cellHeight, std::string namePrefix = "sprite",
                             float spacingX = 0.0F, float spacingY = 0.0F, Vec2 offset = {},
                             bool replace = true, std::string* error = nullptr);
    bool sliceGridByCellCount(int columns, int rows, std::string namePrefix = "sprite",
                              float spacingX = 0.0F, float spacingY = 0.0F, Vec2 offset = {},
                              bool replace = true, std::string* error = nullptr);
};

// .spritesheet text format. Version 1 files (without a version field) remain
// readable; version 2 adds normalized outline/physicsShape point arrays,
// version 3 adds secondary textures, version 4 adds per-sprite bones,
// version 5 adds atlas settings, version 6 adds atlas.mode, version 7 adds
// the per-sprite skin lattice, and version 8 adds physicsShapes. Unknown fields
// are ignored for backward compatibility.
bool loadSpriteSheetJson(std::string_view json, SpriteSheetDocument& document,
                         std::string* error = nullptr);
bool saveSpriteSheetJson(const SpriteSheetDocument& document, std::string& out, bool pretty = true,
                         std::string* error = nullptr);
bool loadSpriteSheetFile(std::string_view path, SpriteSheetDocument& document,
                         std::string* error = nullptr);
bool saveSpriteSheetFile(const SpriteSheetDocument& document, std::string_view path,
                         bool pretty = true, std::string* error = nullptr);

} // namespace hbn::editor
