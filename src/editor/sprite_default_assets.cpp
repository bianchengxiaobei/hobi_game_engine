#include <hbn/editor/sprite_default_assets.hpp>

#include <hbn/editor/sprite_sheet.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>

namespace hbn::editor {
namespace {

constexpr float kPi = 3.14159265358979323846F;

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

std::string pathText(const std::filesystem::path& path) { return path.lexically_normal().string(); }

bool writeTga(const std::filesystem::path& path, const std::uint32_t width,
              const std::uint32_t height, const std::vector<std::uint8_t>& rgba,
              std::string* error) {
    if (width == 0 || height == 0 || rgba.size() != static_cast<std::size_t>(width) * height * 4U) {
        return fail(error, "default sprite texture dimensions are invalid");
    }
    std::array<std::uint8_t, 18> header{};
    header[2] = 2;
    header[12] = static_cast<std::uint8_t>(width & 0xffU);
    header[13] = static_cast<std::uint8_t>((width >> 8U) & 0xffU);
    header[14] = static_cast<std::uint8_t>(height & 0xffU);
    header[15] = static_cast<std::uint8_t>((height >> 8U) & 0xffU);
    header[16] = 32;
    header[17] = 0x28;

    std::vector<std::uint8_t> bgra(rgba.size());
    for (std::size_t index = 0; index < rgba.size(); index += 4U) {
        bgra[index] = rgba[index + 2U];
        bgra[index + 1U] = rgba[index + 1U];
        bgra[index + 2U] = rgba[index];
        bgra[index + 3U] = rgba[index + 3U];
    }

    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) {
        return fail(error, "could not create default sprite texture: " + pathText(path));
    }
    output.write(reinterpret_cast<const char*>(header.data()),
                 static_cast<std::streamsize>(header.size()));
    output.write(reinterpret_cast<const char*>(bgra.data()),
                 static_cast<std::streamsize>(bgra.size()));
    if (!output) {
        return fail(error, "could not write default sprite texture: " + pathText(path));
    }
    return true;
}

bool pointInPolygon(const std::vector<Vec2>& points, const float x, const float y) {
    bool inside = false;
    for (std::size_t index = 0, previous = points.size() - 1U; index < points.size();
         previous = index++) {
        const Vec2& current = points[index];
        const Vec2& last = points[previous];
        if (((current.y > y) != (last.y > y)) &&
            (x < (last.x - current.x) * (y - current.y) / (last.y - current.y) + current.x)) {
            inside = !inside;
        }
    }
    return inside;
}

std::vector<Vec2> circleOutline() {
    std::vector<Vec2> points;
    points.reserve(32);
    for (std::size_t index = 0; index < 32U; ++index) {
        const float angle = 2.0F * kPi * static_cast<float>(index) / 32.0F;
        points.push_back({0.5F + 0.5F * std::cos(angle), 0.5F + 0.5F * std::sin(angle)});
    }
    return points;
}

std::vector<Vec2> capsuleOutline() {
    std::vector<Vec2> points;
    points.reserve(16);
    constexpr float radius = 0.3F;
    constexpr float topCenter = 0.3F;
    constexpr float bottomCenter = 0.7F;
    for (std::size_t index = 0; index < 8U; ++index) {
        const float angle = kPi + kPi * static_cast<float>(index) / 7.0F;
        points.push_back({0.5F + radius * std::cos(angle), topCenter + radius * std::sin(angle)});
    }
    for (std::size_t index = 0; index < 8U; ++index) {
        const float angle = kPi * static_cast<float>(index) / 7.0F;
        points.push_back(
            {0.5F + radius * std::cos(angle), bottomCenter + radius * std::sin(angle)});
    }
    return points;
}

std::vector<Vec2> outlineForKind(const DefaultSpriteKind kind) {
    switch (kind) {
    case DefaultSpriteKind::Circle:
    case DefaultSpriteKind::DynamicSprite:
    case DefaultSpriteKind::SpriteMask:
        return circleOutline();
    case DefaultSpriteKind::Capsule:
        return capsuleOutline();
    case DefaultSpriteKind::HexagonFlatTop:
        return {{0.25F, 0.0F}, {0.75F, 0.0F}, {1.0F, 0.5F},
                {0.75F, 1.0F}, {0.25F, 1.0F}, {0.0F, 0.5F}};
    case DefaultSpriteKind::Square:
    case DefaultSpriteKind::NineSliced:
    case DefaultSpriteKind::StaticSprite:
        break;
    }
    return {{0.0F, 0.0F}, {1.0F, 0.0F}, {1.0F, 1.0F}, {0.0F, 1.0F}};
}

bool contains(const DefaultSpriteKind kind, const std::vector<Vec2>& polygon, const float x,
              const float y) {
    switch (kind) {
    case DefaultSpriteKind::Circle:
    case DefaultSpriteKind::DynamicSprite:
    case DefaultSpriteKind::SpriteMask: {
        const float dx = x - 0.5F;
        const float dy = y - 0.5F;
        return dx * dx + dy * dy <= 0.25F;
    }
    case DefaultSpriteKind::Capsule: {
        constexpr float radius = 0.3F;
        if (x < 0.2F || x > 0.8F) {
            return false;
        }
        if (y >= 0.3F && y <= 0.7F) {
            return true;
        }
        const float centerY = y < 0.3F ? 0.3F : 0.7F;
        const float dx = x - 0.5F;
        const float dy = y - centerY;
        return dx * dx + dy * dy <= radius * radius;
    }
    case DefaultSpriteKind::HexagonFlatTop:
        return pointInPolygon(polygon, x, y);
    case DefaultSpriteKind::Square:
    case DefaultSpriteKind::NineSliced:
    case DefaultSpriteKind::StaticSprite:
        return true;
    }
    return false;
}

std::vector<std::uint8_t> makeTexture(const DefaultSpriteKind kind, const std::uint32_t size) {
    const std::vector<Vec2> polygon = outlineForKind(kind);
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(size) * size * 4U, 0U);
    for (std::uint32_t y = 0; y < size; ++y) {
        for (std::uint32_t x = 0; x < size; ++x) {
            int covered = 0;
            for (std::uint32_t sampleY = 0; sampleY < 2U; ++sampleY) {
                for (std::uint32_t sampleX = 0; sampleX < 2U; ++sampleX) {
                    const float nx =
                        (static_cast<float>(x) + 0.25F + static_cast<float>(sampleX) * 0.5F) /
                        static_cast<float>(size);
                    const float ny =
                        (static_cast<float>(y) + 0.25F + static_cast<float>(sampleY) * 0.5F) /
                        static_cast<float>(size);
                    if (contains(kind, polygon, nx, ny)) {
                        ++covered;
                    }
                }
            }
            const std::size_t offset = (static_cast<std::size_t>(y) * size + x) * 4U;
            rgba[offset] = 255U;
            rgba[offset + 1U] = 255U;
            rgba[offset + 2U] = 255U;
            rgba[offset + 3U] = static_cast<std::uint8_t>(covered * 255 / 4);
        }
    }
    return rgba;
}

std::filesystem::path uniqueStem(const std::filesystem::path& directory,
                                 const std::string_view stem) {
    std::filesystem::path candidate = directory / (std::string(stem) + ".tga");
    for (int suffix = 1; suffix < 10000; ++suffix) {
        const std::filesystem::path sheet =
            directory / (std::string(stem) + (suffix == 1 ? "" : "_" + std::to_string(suffix)) +
                         ".spritesheet");
        if (!std::filesystem::exists(candidate) && !std::filesystem::exists(sheet)) {
            return candidate.stem();
        }
        candidate = directory / (std::string(stem) + "_" + std::to_string(suffix + 1) + ".tga");
    }
    return {};
}

} // namespace

std::string_view defaultSpriteKindName(const DefaultSpriteKind kind) noexcept {
    switch (kind) {
    case DefaultSpriteKind::Square:
        return "Square";
    case DefaultSpriteKind::Circle:
        return "Circle";
    case DefaultSpriteKind::Capsule:
        return "Capsule";
    case DefaultSpriteKind::HexagonFlatTop:
        return "Hexagon Flat-Top";
    case DefaultSpriteKind::NineSliced:
        return "9-Sliced";
    case DefaultSpriteKind::StaticSprite:
        return "Static Sprite";
    case DefaultSpriteKind::DynamicSprite:
        return "Dynamic Sprite";
    case DefaultSpriteKind::SpriteMask:
        return "Sprite Mask";
    }
    return "Sprite";
}

std::string_view defaultSpriteKindId(const DefaultSpriteKind kind) noexcept {
    switch (kind) {
    case DefaultSpriteKind::Square:
        return "square";
    case DefaultSpriteKind::Circle:
        return "circle";
    case DefaultSpriteKind::Capsule:
        return "capsule";
    case DefaultSpriteKind::HexagonFlatTop:
        return "hexagon_flat_top";
    case DefaultSpriteKind::NineSliced:
        return "nine_sliced";
    case DefaultSpriteKind::StaticSprite:
        return "static_sprite";
    case DefaultSpriteKind::DynamicSprite:
        return "dynamic_sprite";
    case DefaultSpriteKind::SpriteMask:
        return "sprite_mask";
    }
    return "sprite";
}

std::string_view defaultSpriteKindFileStem(const DefaultSpriteKind kind) noexcept {
    return defaultSpriteKindId(kind);
}

const std::vector<DefaultSpriteKind>& defaultSpriteKinds() {
    static const std::vector<DefaultSpriteKind> kinds = {
        DefaultSpriteKind::Square,        DefaultSpriteKind::Circle,
        DefaultSpriteKind::Capsule,       DefaultSpriteKind::HexagonFlatTop,
        DefaultSpriteKind::NineSliced,    DefaultSpriteKind::StaticSprite,
        DefaultSpriteKind::DynamicSprite, DefaultSpriteKind::SpriteMask,
    };
    return kinds;
}

bool createDefaultSpriteAsset(const std::string_view directory, const DefaultSpriteKind kind,
                              const DefaultSpriteAssetOptions& options,
                              DefaultSpriteAssetResult* result, std::string* error) {
    if (directory.empty()) {
        return fail(error, "default sprite asset directory is empty");
    }
    if (options.textureSize < 16U || options.textureSize > 1024U) {
        return fail(error, "default sprite texture size must be between 16 and 1024");
    }
    if (!std::isfinite(options.pixelsPerUnit) || options.pixelsPerUnit <= 0.0F) {
        return fail(error, "default sprite pixelsPerUnit must be greater than zero");
    }
    const std::filesystem::path directoryPath{std::string(directory)};
    std::error_code fsError;
    std::filesystem::create_directories(directoryPath, fsError);
    if (fsError) {
        return fail(error, "could not create default sprite directory: " + pathText(directoryPath));
    }
    const std::filesystem::path stem = uniqueStem(directoryPath, defaultSpriteKindFileStem(kind));
    if (stem.empty()) {
        return fail(error, "could not choose a unique default sprite file name");
    }
    const std::filesystem::path texturePath = directoryPath / (stem.string() + ".tga");
    const std::filesystem::path sheetPath = directoryPath / (stem.string() + ".spritesheet");

    std::uint32_t border = 0;
    if (kind == DefaultSpriteKind::NineSliced) {
        border = options.nineSliceBorder == 0U ? options.textureSize / 8U : options.nineSliceBorder;
        if (border == 0U || border * 2U >= options.textureSize) {
            return fail(error, "9-sliced border must fit inside the texture");
        }
    }

    const std::vector<std::uint8_t> pixels = makeTexture(kind, options.textureSize);
    if (!writeTga(texturePath, options.textureSize, options.textureSize, pixels, error)) {
        return false;
    }

    SpriteSheetDocument document;
    document.texture = texturePath.filename().string();
    document.textureWidth = options.textureSize;
    document.textureHeight = options.textureSize;
    document.pixelsPerUnit = options.pixelsPerUnit;

    SpriteSheetEntry entry;
    entry.id = std::string(defaultSpriteKindId(kind));
    entry.name = std::string(defaultSpriteKindName(kind));
    entry.rect = {0.0F, 0.0F, static_cast<float>(options.textureSize),
                  static_cast<float>(options.textureSize)};
    entry.pivot = {0.5F, 0.5F};
    entry.alignment = SpriteAlignment::Center;
    entry.border = kind == DefaultSpriteKind::NineSliced
                       ? Vec4{static_cast<float>(border), static_cast<float>(border),
                              static_cast<float>(border), static_cast<float>(border)}
                       : Vec4{};
    entry.outline = outlineForKind(kind);
    entry.physicsShape =
        kind == DefaultSpriteKind::SpriteMask ? std::vector<Vec2>{} : entry.outline;
    document.sprites.push_back(std::move(entry));

    std::string localError;
    if (!document.validate(&localError) ||
        !saveSpriteSheetFile(document, sheetPath.string(), true, &localError)) {
        std::filesystem::remove(texturePath, fsError);
        return fail(error, "could not write default sprite asset: " + localError);
    }

    if (result != nullptr) {
        result->texturePath = pathText(std::filesystem::absolute(texturePath));
        result->sheetPath = pathText(std::filesystem::absolute(sheetPath));
        result->textureFile = texturePath.filename().string();
        result->sheetFile = sheetPath.filename().string();
        result->spriteId = std::string(defaultSpriteKindId(kind));
        result->spriteName = std::string(defaultSpriteKindName(kind));
    }
    return true;
}

} // namespace hbn::editor
