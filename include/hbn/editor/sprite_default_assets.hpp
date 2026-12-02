#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::editor {

// Source-asset templates mirroring Unity's 2D sprite creation menu. Static and
// Dynamic Sprite are data templates here; their 2D physics objects are a later
// milestone. Sprite Mask currently provides the mask source sprite only.
enum class DefaultSpriteKind : std::uint8_t {
    Square,
    Circle,
    Capsule,
    HexagonFlatTop,
    NineSliced,
    StaticSprite,
    DynamicSprite,
    SpriteMask,
};

struct DefaultSpriteAssetOptions {
    std::uint32_t textureSize = 128;
    float pixelsPerUnit = 100.0F;
    // Used by NineSliced. Zero picks textureSize / 8.
    std::uint32_t nineSliceBorder = 0;
};

struct DefaultSpriteAssetResult {
    std::string texturePath;
    std::string sheetPath;
    std::string textureFile;
    std::string sheetFile;
    std::string spriteId;
    std::string spriteName;
};

[[nodiscard]] std::string_view defaultSpriteKindName(DefaultSpriteKind kind) noexcept;
[[nodiscard]] std::string_view defaultSpriteKindId(DefaultSpriteKind kind) noexcept;
[[nodiscard]] std::string_view defaultSpriteKindFileStem(DefaultSpriteKind kind) noexcept;
[[nodiscard]] const std::vector<DefaultSpriteKind>& defaultSpriteKinds();

// Writes an uncompressed 32-bit TGA and a matching v6 .spritesheet in directory.
// Existing files are preserved by adding a numeric suffix. The generated entry
// carries the shape outline and, except for SpriteMask, the same polygon as its
// physics shape. Returns the absolute paths in result.
bool createDefaultSpriteAsset(std::string_view directory, DefaultSpriteKind kind,
                              const DefaultSpriteAssetOptions& options,
                              DefaultSpriteAssetResult* result, std::string* error = nullptr);

} // namespace hbn::editor
