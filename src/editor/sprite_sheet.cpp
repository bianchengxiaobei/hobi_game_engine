#include <hbn/editor/sprite_sheet.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

namespace hbn::editor {
namespace {

constexpr std::size_t kMaxSpritePhysicsShapeContours = 64;

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

bool finite(const Vec2& value) { return std::isfinite(value.x) && std::isfinite(value.y); }

bool finite(const Vec4& value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z) &&
           std::isfinite(value.w);
}

bool shapeError(const std::vector<Vec2>& points, std::string_view label, std::string* error) {
    if (points.size() > kMaxSpriteShapePoints) {
        return fail(error, std::string(label) + " has too many points");
    }
    for (const Vec2& point : points) {
        if (!finite(point) || point.x < 0.0F || point.x > 1.0F || point.y < 0.0F ||
            point.y > 1.0F) {
            return fail(error, std::string(label) + " points must be normalized to [0, 1]");
        }
    }
    return true;
}

bool hasControl(std::string_view text) {
    return std::any_of(text.begin(), text.end(),
                       [](unsigned char value) { return value < 0x20U || value == 0x7FU; });
}

bool atlasSettingsError(const SpriteAtlasSettings& settings, std::string* error) {
    if (static_cast<std::uint8_t>(settings.mode) >
        static_cast<std::uint8_t>(SpriteAtlasMode::Multi)) {
        return fail(error, "atlas mode is invalid");
    }
    if (settings.maxSize < 16U || settings.maxSize > 16384U) {
        return fail(error, "atlas maxSize must be between 16 and 16384");
    }
    if (settings.padding > 64U || settings.padding * 2U >= settings.maxSize) {
        return fail(error, "atlas padding must be at most 64 and smaller than half maxSize");
    }
    return true;
}

bool bonesError(const std::vector<SpriteBone>& bones, std::string* error) {
    if (bones.size() > kMaxSpriteBones) {
        return fail(error, "sprite supports at most " + std::to_string(kMaxSpriteBones) + " bones");
    }
    for (std::size_t index = 0; index < bones.size(); ++index) {
        const SpriteBone& bone = bones[index];
        const std::string context = "bones[" + std::to_string(index) + "]";
        if (!isValidSpriteId(bone.id)) {
            return fail(error, context + ".id must be a valid bone id");
        }
        if (bone.name.empty()) {
            return fail(error, context + ".name must not be empty");
        }
        if (bone.name.size() > 128U) {
            return fail(error, context + ".name must not exceed 128 characters");
        }
        if (hasControl(bone.name)) {
            return fail(error, context + ".name must not contain control characters");
        }
        if (!finite(bone.position) || !std::isfinite(bone.rotation) ||
            !std::isfinite(bone.length) || bone.length <= 0.0F) {
            return fail(error, context + " has an invalid transform or length");
        }
        if (!bone.parentId.empty() && !isValidSpriteId(bone.parentId)) {
            return fail(error, context + ".parent must be empty or a valid bone id");
        }
        if (bone.parentId == bone.id) {
            return fail(error, context + " cannot parent itself");
        }
        for (std::size_t other = 0; other < index; ++other) {
            if (bones[other].id == bone.id) {
                return fail(error, context + ": duplicate id '" + bone.id + "'");
            }
            if (bones[other].name == bone.name) {
                return fail(error, context + ": duplicate name '" + bone.name + "'");
            }
        }
        if (!bone.parentId.empty()) {
            const bool hasParent =
                std::any_of(bones.begin(), bones.end(), [&](const SpriteBone& candidate) {
                    return candidate.id == bone.parentId;
                });
            if (!hasParent) {
                return fail(error, context + " references missing parent '" + bone.parentId + "'");
            }
        }
    }
    for (std::size_t index = 0; index < bones.size(); ++index) {
        std::string_view parent = bones[index].parentId;
        std::size_t steps = 0;
        while (!parent.empty()) {
            if (parent == bones[index].id) {
                return fail(error, "bones[" + std::to_string(index) + "] forms a parent cycle");
            }
            const auto found =
                std::find_if(bones.begin(), bones.end(),
                             [&](const SpriteBone& candidate) { return candidate.id == parent; });
            if (found == bones.end()) {
                break;
            }
            parent = found->parentId;
            if (++steps > bones.size()) {
                return fail(error, "bones[" + std::to_string(index) + "] forms a parent cycle");
            }
        }
    }
    return true;
}

bool skinError(const SpriteSheetEntry& entry, std::string* error) {
    const SpriteSkin& skin = entry.skin;
    if (skin.empty()) {
        return true;
    }
    if (skin.columns < 1U || skin.columns > kMaxSpriteSkinColumns || skin.rows < 1U ||
        skin.rows > kMaxSpriteSkinRows) {
        return fail(error, "sprite skin columns/rows must be between 1 and 16");
    }
    const std::size_t pointCount = static_cast<std::size_t>(skin.columns + 1U) * (skin.rows + 1U);
    if (skin.vertices.size() != pointCount) {
        return fail(error, "sprite skin vertex count does not match its grid");
    }
    if (entry.bones.empty()) {
        return fail(error, "sprite skin requires at least one bone");
    }
    for (std::size_t index = 0; index < skin.vertices.size(); ++index) {
        const SpriteSkinVertex& vertex = skin.vertices[index];
        const std::string context = "skin.vertices[" + std::to_string(index) + "]";
        if (vertex.influences.empty() || vertex.influences.size() > kMaxSpriteSkinInfluences) {
            return fail(error, context + " must contain 1-4 influences");
        }
        float total = 0.0F;
        for (const SpriteSkinWeight& influence : vertex.influences) {
            const SpriteBone* bone = entry.findBone(influence.boneId);
            if (bone == nullptr) {
                return fail(error, context + " references missing bone '" + influence.boneId + "'");
            }
            if (!std::isfinite(influence.weight) || influence.weight <= 0.0F) {
                return fail(error, context + " has a non-positive or non-finite weight");
            }
            total += influence.weight;
        }
        if (std::abs(total - 1.0F) > 1.0e-4F) {
            return fail(error, context + " weights must sum to 1");
        }
    }
    return true;
}

float pointSegmentDistance(const Vec2& point, const Vec2& start, const Vec2& end) {
    const float dx = end.x - start.x;
    const float dy = end.y - start.y;
    const float lengthSquared = dx * dx + dy * dy;
    if (lengthSquared <= 1.0e-12F) {
        const float px = point.x - start.x;
        const float py = point.y - start.y;
        return std::sqrt(px * px + py * py);
    }
    const float t = std::clamp(
        ((point.x - start.x) * dx + (point.y - start.y) * dy) / lengthSquared, 0.0F, 1.0F);
    const float px = point.x - (start.x + t * dx);
    const float py = point.y - (start.y + t * dy);
    return std::sqrt(px * px + py * py);
}

bool entryError(const SpriteSheetEntry& entry, std::string* error) {
    if (!isValidSpriteId(entry.id)) {
        return fail(error, "sprite id must be a non-empty identifier of at most 128 letters, "
                           "digits, '.', '_' or '-'");
    }
    if (entry.name.empty()) {
        return fail(error, "sprite name must not be empty");
    }
    if (hasControl(entry.name)) {
        return fail(error, "sprite name must not contain control characters");
    }
    if (!finite(entry.rect) || entry.rect.z <= 0.0F || entry.rect.w <= 0.0F) {
        return fail(error, "sprite rect width and height must be greater than zero");
    }
    if (entry.rect.x < 0.0F || entry.rect.y < 0.0F) {
        return fail(error, "sprite rect origin must not be negative");
    }
    if (!finite(entry.pivot) || entry.pivot.x < 0.0F || entry.pivot.x > 1.0F ||
        entry.pivot.y < 0.0F || entry.pivot.y > 1.0F) {
        return fail(error, "sprite pivot must be between 0 and 1");
    }
    if (!finite(entry.border) || entry.border.x < 0.0F || entry.border.y < 0.0F ||
        entry.border.z < 0.0F || entry.border.w < 0.0F) {
        return fail(error, "sprite border must be non-negative");
    }
    if (entry.border.x + entry.border.z > entry.rect.z ||
        entry.border.y + entry.border.w > entry.rect.w) {
        return fail(error, "sprite border must fit inside the rect");
    }
    if (static_cast<std::uint8_t>(entry.alignment) >
        static_cast<std::uint8_t>(SpriteAlignment::Custom)) {
        return fail(error, "sprite alignment is invalid");
    }
    if (!shapeError(entry.outline, "sprite outline", error) ||
        !shapeError(entry.physicsShape, "sprite physics shape", error)) {
        return false;
    }
    if (entry.physicsShapes.size() > kMaxSpritePhysicsShapeContours) {
        return fail(error, "sprite has too many physics shape contours");
    }
    for (std::size_t index = 0; index < entry.physicsShapes.size(); ++index) {
        if (entry.physicsShapes[index].size() < 3U) {
            return fail(error, "sprite physics shape " + std::to_string(index) +
                                   " requires at least three points");
        }
        if (!shapeError(entry.physicsShapes[index],
                        "sprite physics shape " + std::to_string(index), error)) {
            return false;
        }
    }
    if (!bonesError(entry.bones, error) || !skinError(entry, error)) {
        return false;
    }
    return true;
}

bool secondaryTextureError(const SpriteSecondaryTexture& texture, const std::size_t index,
                           std::string* error) {
    const std::string context = "secondaryTextures[" + std::to_string(index) + "]";
    if (texture.name.empty()) {
        return fail(error, context + " name must not be empty");
    }
    if (texture.name.size() > 128U) {
        return fail(error, context + " name must not exceed 128 characters");
    }
    if (hasControl(texture.name)) {
        return fail(error, context + " name must not contain control characters");
    }
    if (texture.name == "_MainTex") {
        return fail(error, context + " name is reserved");
    }
    if (texture.texture.empty()) {
        return fail(error, context + " texture must not be empty");
    }
    if (texture.texture.size() > 1024U) {
        return fail(error, context + " texture path must not exceed 1024 characters");
    }
    if (hasControl(texture.texture)) {
        return fail(error, context + " texture path must not contain control characters");
    }
    return true;
}

bool secondaryTexturesError(const std::vector<SpriteSecondaryTexture>& textures,
                            std::string* error) {
    if (textures.size() > kMaxSpriteSecondaryTextures) {
        return fail(error, "spritesheet supports at most " +
                               std::to_string(kMaxSpriteSecondaryTextures) + " secondary textures");
    }
    for (std::size_t index = 0; index < textures.size(); ++index) {
        if (!secondaryTextureError(textures[index], index, error)) {
            return false;
        }
        for (std::size_t other = 0; other < index; ++other) {
            if (textures[other].name == textures[index].name) {
                return fail(error, "secondaryTextures[" + std::to_string(index) +
                                       "]: duplicate name '" + textures[index].name + "'");
            }
        }
    }
    return true;
}

bool textureBoundsError(const SpriteSheetEntry& entry, std::uint32_t textureWidth,
                        std::uint32_t textureHeight, std::string* error) {
    if (textureWidth == 0 || textureHeight == 0) {
        return true;
    }
    constexpr float epsilon = 0.001F;
    if (entry.rect.x + entry.rect.z > static_cast<float>(textureWidth) + epsilon ||
        entry.rect.y + entry.rect.w > static_cast<float>(textureHeight) + epsilon) {
        return fail(error, "sprite rect is outside the texture bounds");
    }
    return true;
}

std::string sanitizeId(std::string_view name) {
    std::string result;
    result.reserve(name.size());
    for (const unsigned char value : name) {
        if (std::isalnum(value) != 0 || value == '.' || value == '_' || value == '-') {
            result.push_back(static_cast<char>(std::tolower(value)));
        } else if (value == ' ' || value == '\t') {
            result.push_back('_');
        }
    }
    if (result.empty()) {
        result = "sprite";
    }
    if (result.size() > 128U) {
        result.resize(128U);
    }
    return result;
}

bool uniqueName(const SpriteSheetDocument& document, std::string_view name,
                std::string_view exceptId) {
    return std::none_of(
        document.sprites.begin(), document.sprites.end(),
        [&](const SpriteSheetEntry& entry) { return entry.id != exceptId && entry.name == name; });
}

bool uniqueInList(const SpriteSheetDocument& document,
                  const std::vector<SpriteSheetEntry>& generated, std::string_view id,
                  std::string_view name) {
    const auto matchesId = [&](const SpriteSheetEntry& entry) { return entry.id == id; };
    const auto matchesName = [&](const SpriteSheetEntry& entry) { return entry.name == name; };
    return std::none_of(document.sprites.begin(), document.sprites.end(), matchesId) &&
           std::none_of(document.sprites.begin(), document.sprites.end(), matchesName) &&
           std::none_of(generated.begin(), generated.end(), matchesId) &&
           std::none_of(generated.begin(), generated.end(), matchesName);
}

SpriteSheetEntry makeGridEntry(const SpriteSheetDocument& document,
                               const std::vector<SpriteSheetEntry>& generated,
                               std::string_view prefix, std::size_t index, Vec4 rect,
                               std::string* error) {
    const std::string label = prefix.empty() ? "sprite" : std::string(prefix);
    const std::string baseName = label + "_" + std::to_string(index);
    const std::string baseId = sanitizeId(baseName);
    std::string id = baseId;
    std::string name = baseName;
    int suffix = 2;
    while (!uniqueInList(document, generated, id, name)) {
        const std::string suffixText = "_" + std::to_string(suffix++);
        id = baseId + suffixText;
        name = baseName + suffixText;
        if (id.size() > 128U) {
            id.resize(128U);
        }
    }
    SpriteSheetEntry entry;
    entry.id = std::move(id);
    entry.name = std::move(name);
    entry.rect = rect;
    std::string entryErrorText;
    if (!entryError(entry, &entryErrorText) ||
        !textureBoundsError(entry, document.textureWidth, document.textureHeight,
                            &entryErrorText)) {
        fail(error, "grid cell " + std::to_string(index) + ": " + entryErrorText);
        return {};
    }
    return entry;
}

} // namespace

std::string_view spriteAlignmentName(SpriteAlignment alignment) noexcept {
    switch (alignment) {
    case SpriteAlignment::Center:
        return "center";
    case SpriteAlignment::TopLeft:
        return "top-left";
    case SpriteAlignment::TopCenter:
        return "top-center";
    case SpriteAlignment::TopRight:
        return "top-right";
    case SpriteAlignment::LeftCenter:
        return "left-center";
    case SpriteAlignment::RightCenter:
        return "right-center";
    case SpriteAlignment::BottomLeft:
        return "bottom-left";
    case SpriteAlignment::BottomCenter:
        return "bottom-center";
    case SpriteAlignment::BottomRight:
        return "bottom-right";
    case SpriteAlignment::Custom:
        return "custom";
    }
    return "custom";
}

std::optional<SpriteAlignment> parseSpriteAlignment(std::string_view text) noexcept {
    std::string normalized;
    normalized.reserve(text.size());
    for (const unsigned char value : text) {
        if (value == '-' || value == '_' || std::isspace(value) != 0) {
            continue;
        }
        normalized.push_back(static_cast<char>(std::tolower(value)));
    }
    if (normalized == "center") {
        return SpriteAlignment::Center;
    }
    if (normalized == "topleft") {
        return SpriteAlignment::TopLeft;
    }
    if (normalized == "topcenter") {
        return SpriteAlignment::TopCenter;
    }
    if (normalized == "topright") {
        return SpriteAlignment::TopRight;
    }
    if (normalized == "leftcenter") {
        return SpriteAlignment::LeftCenter;
    }
    if (normalized == "rightcenter") {
        return SpriteAlignment::RightCenter;
    }
    if (normalized == "bottomleft") {
        return SpriteAlignment::BottomLeft;
    }
    if (normalized == "bottomcenter") {
        return SpriteAlignment::BottomCenter;
    }
    if (normalized == "bottomright") {
        return SpriteAlignment::BottomRight;
    }
    if (normalized == "custom") {
        return SpriteAlignment::Custom;
    }
    return std::nullopt;
}

std::string_view spriteAtlasModeName(SpriteAtlasMode mode) noexcept {
    switch (mode) {
    case SpriteAtlasMode::None:
        return "none";
    case SpriteAtlasMode::Single:
        return "single";
    case SpriteAtlasMode::Multi:
        return "multi";
    }
    return "none";
}

std::optional<SpriteAtlasMode> parseSpriteAtlasMode(std::string_view text) noexcept {
    std::string normalized;
    normalized.reserve(text.size());
    for (const unsigned char value : text) {
        if (value == '-' || value == '_' || std::isspace(value) != 0) {
            continue;
        }
        normalized.push_back(static_cast<char>(std::tolower(value)));
    }
    if (normalized == "none" || normalized.empty()) {
        return SpriteAtlasMode::None;
    }
    if (normalized == "single") {
        return SpriteAtlasMode::Single;
    }
    if (normalized == "multi" || normalized == "multiple") {
        return SpriteAtlasMode::Multi;
    }
    return std::nullopt;
}

Vec2 spritePivotForAlignment(SpriteAlignment alignment) noexcept {
    switch (alignment) {
    case SpriteAlignment::Center:
        return Vec2{0.5F, 0.5F};
    case SpriteAlignment::TopLeft:
        return Vec2{0.0F, 1.0F};
    case SpriteAlignment::TopCenter:
        return Vec2{0.5F, 1.0F};
    case SpriteAlignment::TopRight:
        return Vec2{1.0F, 1.0F};
    case SpriteAlignment::LeftCenter:
        return Vec2{0.0F, 0.5F};
    case SpriteAlignment::RightCenter:
        return Vec2{1.0F, 0.5F};
    case SpriteAlignment::BottomLeft:
        return Vec2{0.0F, 0.0F};
    case SpriteAlignment::BottomCenter:
        return Vec2{0.5F, 0.0F};
    case SpriteAlignment::BottomRight:
        return Vec2{1.0F, 0.0F};
    case SpriteAlignment::Custom:
        break;
    }
    return Vec2{0.5F, 0.5F};
}

Vec2 spriteSheetPivot(const SpriteSheetEntry& entry) noexcept {
    return entry.alignment == SpriteAlignment::Custom ? entry.pivot
                                                      : spritePivotForAlignment(entry.alignment);
}

SpriteBone* SpriteSheetEntry::findBone(std::string_view boneId) noexcept {
    const auto found = std::find_if(bones.begin(), bones.end(),
                                    [&](const SpriteBone& bone) { return bone.id == boneId; });
    return found == bones.end() ? nullptr : &*found;
}

const SpriteBone* SpriteSheetEntry::findBone(std::string_view boneId) const noexcept {
    const auto found = std::find_if(bones.begin(), bones.end(),
                                    [&](const SpriteBone& bone) { return bone.id == boneId; });
    return found == bones.end() ? nullptr : &*found;
}

bool computeSpriteBonePoses(const SpriteSheetEntry& entry, std::vector<SpriteBonePose>& poses,
                            std::string* error) {
    poses.clear();
    if (!bonesError(entry.bones, error)) {
        return false;
    }
    poses.resize(entry.bones.size());
    std::vector<std::uint8_t> state(entry.bones.size(), 0);
    constexpr float kPi = 3.14159265358979323846F;

    const auto resolve = [&](auto&& self, const std::size_t index) -> bool {
        if (state[index] == 2U) {
            return true;
        }
        if (state[index] == 1U) {
            return fail(error, "bones[" + std::to_string(index) + "] forms a parent cycle");
        }
        state[index] = 1U;
        const SpriteBone& bone = entry.bones[index];
        float rotation = bone.rotation;
        Vec2 head = bone.position;
        if (!bone.parentId.empty()) {
            const auto parent = std::find_if(
                entry.bones.begin(), entry.bones.end(),
                [&](const SpriteBone& candidate) { return candidate.id == bone.parentId; });
            if (parent == entry.bones.end()) {
                return fail(error, "bones[" + std::to_string(index) +
                                       "] references missing parent '" + bone.parentId + "'");
            }
            const std::size_t parentIndex =
                static_cast<std::size_t>(std::distance(entry.bones.begin(), parent));
            if (!self(self, parentIndex)) {
                return false;
            }
            const SpriteBonePose& parentPose = poses[parentIndex];
            const float parentRadians = parentPose.rotation * kPi / 180.0F;
            const float cosine = std::cos(parentRadians);
            const float sine = std::sin(parentRadians);
            head = Vec2{parentPose.head.x + bone.position.x * cosine - bone.position.y * sine,
                        parentPose.head.y + bone.position.x * sine + bone.position.y * cosine};
            rotation += parentPose.rotation;
        }
        const float radians = rotation * kPi / 180.0F;
        poses[index] = SpriteBonePose{head,
                                      Vec2{head.x + std::cos(radians) * bone.length,
                                           head.y + std::sin(radians) * bone.length},
                                      rotation};
        state[index] = 2U;
        return true;
    };

    for (std::size_t index = 0; index < entry.bones.size(); ++index) {
        if (!resolve(resolve, index)) {
            poses.clear();
            return false;
        }
    }
    return true;
}

bool autoWeightSpriteSkin(const SpriteSheetEntry& entry, const std::uint32_t columns,
                          const std::uint32_t rows, SpriteSkin& skin, std::string* error) {
    skin = {};
    if (columns < 1U || columns > kMaxSpriteSkinColumns || rows < 1U || rows > kMaxSpriteSkinRows) {
        return fail(error, "sprite skin columns/rows must be between 1 and 16");
    }
    if (entry.bones.empty()) {
        return fail(error, "sprite skin requires at least one bone");
    }
    std::vector<SpriteBonePose> poses;
    if (!computeSpriteBonePoses(entry, poses, error)) {
        return false;
    }
    skin.columns = columns;
    skin.rows = rows;
    skin.vertices.resize(static_cast<std::size_t>(columns + 1U) * (rows + 1U));
    struct Candidate {
        std::size_t bone = 0;
        float distance = 0.0F;
    };
    std::vector<Candidate> candidates(poses.size());
    for (std::uint32_t row = 0; row <= rows; ++row) {
        for (std::uint32_t column = 0; column <= columns; ++column) {
            const Vec2 point{entry.rect.z * static_cast<float>(column) /
                                 static_cast<float>(columns),
                             entry.rect.w * static_cast<float>(row) / static_cast<float>(rows)};
            for (std::size_t index = 0; index < poses.size(); ++index) {
                candidates[index] = Candidate{
                    index, pointSegmentDistance(point, poses[index].head, poses[index].tail)};
            }
            const std::size_t influenceCount = std::min(kMaxSpriteSkinInfluences, poses.size());
            std::partial_sort(candidates.begin(), candidates.begin() + influenceCount,
                              candidates.end(), [](const Candidate& left, const Candidate& right) {
                                  return left.distance < right.distance;
                              });
            SpriteSkinVertex& vertex =
                skin.vertices[static_cast<std::size_t>(row) * (columns + 1U) + column];
            vertex.influences.reserve(influenceCount);
            float total = 0.0F;
            for (std::size_t index = 0; index < influenceCount; ++index) {
                const float distance = candidates[index].distance;
                const float weight = 1.0F / (distance * distance + 1.0e-4F);
                vertex.influences.push_back(
                    SpriteSkinWeight{entry.bones[candidates[index].bone].id, weight});
                total += weight;
            }
            for (SpriteSkinWeight& influence : vertex.influences) {
                influence.weight /= total;
            }
        }
    }
    return skinError(entry, error);
}

Vec4 spriteSkinHeatmapColor(const SpriteSheetEntry& entry, const SpriteSkinVertex& vertex) {
    constexpr Vec4 kPalette[8] = {{0.95F, 0.35F, 0.35F, 1.0F}, {0.35F, 0.75F, 0.95F, 1.0F},
                                  {0.55F, 0.90F, 0.45F, 1.0F}, {0.95F, 0.80F, 0.35F, 1.0F},
                                  {0.75F, 0.50F, 0.95F, 1.0F}, {0.35F, 0.90F, 0.80F, 1.0F},
                                  {0.95F, 0.55F, 0.75F, 1.0F}, {0.60F, 0.60F, 0.95F, 1.0F}};
    Vec4 result{};
    float total = 0.0F;
    for (const SpriteSkinWeight& influence : vertex.influences) {
        if (!std::isfinite(influence.weight) || influence.weight <= 0.0F) {
            continue;
        }
        const auto found = std::find_if(
            entry.bones.begin(), entry.bones.end(),
            [&](const SpriteBone& bone) { return bone.id == influence.boneId; });
        if (found == entry.bones.end()) {
            continue;
        }
        const std::size_t index =
            static_cast<std::size_t>(std::distance(entry.bones.begin(), found));
        const Vec4& color = kPalette[index % std::size(kPalette)];
        result.x += color.x * influence.weight;
        result.y += color.y * influence.weight;
        result.z += color.z * influence.weight;
        total += influence.weight;
    }
    if (total <= 1.0e-4F) {
        return Vec4{0.5F, 0.5F, 0.5F, 1.0F};
    }
    return Vec4{result.x / total, result.y / total, result.z / total, 1.0F};
}

bool isValidSpriteId(std::string_view id) noexcept {
    if (id.empty() || id.size() > 128U) {
        return false;
    }
    return std::all_of(id.begin(), id.end(), [](unsigned char value) {
        return std::isalnum(value) != 0 || value == '.' || value == '_' || value == '-';
    });
}

bool buildSpriteAtlasLayout(const SpriteSheetDocument& document, SpriteAtlasLayout& layout,
                            std::string* error) {
    layout.pages.clear();
    if (!atlasSettingsError(document.atlasSettings, error)) {
        return false;
    }
    if (!document.validate(error)) {
        return false;
    }
    if (document.sprites.empty()) {
        return true;
    }

    const std::uint32_t maxSize = document.atlasSettings.maxSize;
    const std::uint32_t padding = document.atlasSettings.padding;
    struct Item {
        const SpriteSheetEntry* sprite = nullptr;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
    };
    std::vector<Item> items;
    items.reserve(document.sprites.size());
    const float available = static_cast<float>(maxSize - padding * 2U);
    for (const SpriteSheetEntry& sprite : document.sprites) {
        if (!(sprite.rect.z <= available) || !(sprite.rect.w <= available)) {
            return fail(error, "sprite '" + sprite.id + "' does not fit in the atlas page");
        }
        const auto width = static_cast<std::uint32_t>(std::ceil(sprite.rect.z));
        const auto height = static_cast<std::uint32_t>(std::ceil(sprite.rect.w));
        if (width == 0U || height == 0U) {
            return fail(error, "sprite '" + sprite.id + "' has an empty atlas rect");
        }
        items.push_back(Item{&sprite, width, height});
    }
    std::sort(items.begin(), items.end(), [](const Item& left, const Item& right) {
        if (left.height != right.height) {
            return left.height > right.height;
        }
        if (left.width != right.width) {
            return left.width > right.width;
        }
        return left.sprite->id < right.sprite->id;
    });

    SpriteAtlasPage page;
    page.width = maxSize;
    std::uint32_t cursorX = padding;
    std::uint32_t cursorY = padding;
    std::uint32_t shelfHeight = 0;
    bool hasEntry = false;
    const auto finishPage = [&]() {
        if (!hasEntry) {
            return;
        }
        page.height = std::min(maxSize, cursorY + shelfHeight + padding);
        layout.pages.push_back(std::move(page));
        page = {};
        page.width = maxSize;
        cursorX = padding;
        cursorY = padding;
        shelfHeight = 0;
        hasEntry = false;
    };

    for (const Item& item : items) {
        std::uint32_t nextX = cursorX;
        std::uint32_t nextY = cursorY;
        bool newShelf = false;
        if (hasEntry && cursorX + item.width + padding > maxSize) {
            nextX = padding;
            nextY = cursorY + shelfHeight + padding;
            newShelf = true;
        }
        if (nextY + item.height + padding > maxSize) {
            finishPage();
            nextX = padding;
            nextY = padding;
            newShelf = true;
        }
        page.entries.push_back(SpriteAtlasEntry{
            item.sprite->id,
            Vec4{static_cast<float>(nextX), static_cast<float>(nextY),
                 static_cast<float>(item.width), static_cast<float>(item.height)}});
        hasEntry = true;
        cursorX = nextX + item.width + padding;
        cursorY = nextY;
        shelfHeight = newShelf ? item.height : std::max(shelfHeight, item.height);
    }
    finishPage();
    return true;
}

bool SpriteSheetDocument::validate(std::string* error) const {
    if (texture.empty()) {
        return fail(error, "spritesheet texture must not be empty");
    }
    if (!std::isfinite(pixelsPerUnit) || pixelsPerUnit <= 0.0F) {
        return fail(error, "spritesheet pixelsPerUnit must be greater than zero");
    }
    if (!atlasSettingsError(atlasSettings, error)) {
        return false;
    }
    if (!secondaryTexturesError(secondaryTextures, error)) {
        return false;
    }
    for (std::size_t index = 0; index < sprites.size(); ++index) {
        const SpriteSheetEntry& entry = sprites[index];
        std::string entryErrorText;
        if (!entryError(entry, &entryErrorText) ||
            !textureBoundsError(entry, textureWidth, textureHeight, &entryErrorText)) {
            return fail(error, "sprites[" + std::to_string(index) + "]: " + entryErrorText);
        }
        if (!uniqueName(*this, entry.name, entry.id)) {
            return fail(error, "sprites[" + std::to_string(index) + "]: duplicate name '" +
                                   entry.name + "'");
        }
        for (std::size_t other = 0; other < index; ++other) {
            if (sprites[other].id == entry.id) {
                return fail(error, "sprites[" + std::to_string(index) + "]: duplicate id '" +
                                       entry.id + "'");
            }
        }
    }
    return true;
}

SpriteSheetEntry* SpriteSheetDocument::find(std::string_view id) noexcept {
    const auto found = std::find_if(sprites.begin(), sprites.end(),
                                    [&](const SpriteSheetEntry& entry) { return entry.id == id; });
    return found == sprites.end() ? nullptr : &*found;
}

const SpriteSheetEntry* SpriteSheetDocument::find(std::string_view id) const noexcept {
    const auto found = std::find_if(sprites.begin(), sprites.end(),
                                    [&](const SpriteSheetEntry& entry) { return entry.id == id; });
    return found == sprites.end() ? nullptr : &*found;
}

bool SpriteSheetDocument::addEntry(SpriteSheetEntry entry, std::string* error) {
    if (entry.name.empty() && !entry.id.empty()) {
        entry.name = entry.id;
    }
    if (entry.id.empty()) {
        if (entry.name.empty()) {
            return fail(error, "sprite id or name is required");
        }
        std::string base = sanitizeId(entry.name);
        std::string candidate = base;
        int suffix = 2;
        while (find(candidate) != nullptr) {
            candidate = base + "_" + std::to_string(suffix++);
        }
        entry.id = std::move(candidate);
    }
    if (find(entry.id) != nullptr) {
        return fail(error, "sprite id '" + entry.id + "' already exists");
    }
    if (!uniqueName(*this, entry.name, entry.id)) {
        return fail(error, "sprite name '" + entry.name + "' already exists");
    }
    if (entry.alignment != SpriteAlignment::Custom) {
        entry.pivot = spritePivotForAlignment(entry.alignment);
    }
    if (!entryError(entry, error) ||
        !textureBoundsError(entry, textureWidth, textureHeight, error)) {
        return false;
    }
    sprites.push_back(std::move(entry));
    return true;
}

bool SpriteSheetDocument::removeEntry(std::string_view id) {
    const auto found = std::find_if(sprites.begin(), sprites.end(),
                                    [&](const SpriteSheetEntry& entry) { return entry.id == id; });
    if (found == sprites.end()) {
        return false;
    }
    sprites.erase(found);
    return true;
}

bool SpriteSheetDocument::renameEntry(std::string_view id, std::string name, std::string* error) {
    SpriteSheetEntry* entry = find(id);
    if (entry == nullptr) {
        return fail(error, "sprite id '" + std::string(id) + "' was not found");
    }
    if (name.empty()) {
        return fail(error, "sprite name must not be empty");
    }
    if (hasControl(name)) {
        return fail(error, "sprite name must not contain control characters");
    }
    if (!uniqueName(*this, name, id)) {
        return fail(error, "sprite name '" + name + "' already exists");
    }
    entry->name = std::move(name);
    return true;
}

bool SpriteSheetDocument::setRect(std::string_view id, Vec4 rect, std::string* error) {
    SpriteSheetEntry* entry = find(id);
    if (entry == nullptr) {
        return fail(error, "sprite id '" + std::string(id) + "' was not found");
    }
    SpriteSheetEntry candidate = *entry;
    candidate.rect = rect;
    if (candidate.alignment != SpriteAlignment::Custom) {
        candidate.pivot = spritePivotForAlignment(candidate.alignment);
    }
    if (!entryError(candidate, error) ||
        !textureBoundsError(candidate, textureWidth, textureHeight, error)) {
        return false;
    }
    *entry = std::move(candidate);
    return true;
}

bool SpriteSheetDocument::setPivot(std::string_view id, Vec2 pivot, std::string* error) {
    SpriteSheetEntry* entry = find(id);
    if (entry == nullptr) {
        return fail(error, "sprite id '" + std::string(id) + "' was not found");
    }
    SpriteSheetEntry candidate = *entry;
    candidate.alignment = SpriteAlignment::Custom;
    candidate.pivot = pivot;
    if (!entryError(candidate, error)) {
        return false;
    }
    *entry = std::move(candidate);
    return true;
}

bool SpriteSheetDocument::setBorder(std::string_view id, Vec4 border, std::string* error) {
    SpriteSheetEntry* entry = find(id);
    if (entry == nullptr) {
        return fail(error, "sprite id '" + std::string(id) + "' was not found");
    }
    SpriteSheetEntry candidate = *entry;
    candidate.border = border;
    if (!entryError(candidate, error)) {
        return false;
    }
    *entry = std::move(candidate);
    return true;
}

bool SpriteSheetDocument::setAtlasSettings(SpriteAtlasSettings settings, std::string* error) {
    if (!atlasSettingsError(settings, error)) {
        return false;
    }
    atlasSettings = settings;
    return true;
}

bool SpriteSheetDocument::setSecondaryTextures(std::vector<SpriteSecondaryTexture> textures,
                                               std::string* error) {
    if (!secondaryTexturesError(textures, error)) {
        return false;
    }
    secondaryTextures = std::move(textures);
    return true;
}

bool SpriteSheetDocument::setSecondaryTexture(const std::size_t index,
                                              SpriteSecondaryTexture secondaryTexture,
                                              std::string* error) {
    if (index >= secondaryTextures.size()) {
        return fail(error, "secondary texture index is out of range");
    }
    std::vector<SpriteSecondaryTexture> candidate = secondaryTextures;
    candidate[index] = std::move(secondaryTexture);
    return setSecondaryTextures(std::move(candidate), error);
}

bool SpriteSheetDocument::addSecondaryTexture(SpriteSecondaryTexture secondaryTexture,
                                              std::string* error) {
    if (secondaryTextures.size() >= kMaxSpriteSecondaryTextures) {
        return fail(error, "spritesheet supports at most " +
                               std::to_string(kMaxSpriteSecondaryTextures) + " secondary textures");
    }
    std::vector<SpriteSecondaryTexture> candidate = secondaryTextures;
    candidate.push_back(std::move(secondaryTexture));
    return setSecondaryTextures(std::move(candidate), error);
}

bool SpriteSheetDocument::removeSecondaryTexture(const std::size_t index) {
    if (index >= secondaryTextures.size()) {
        return false;
    }
    secondaryTextures.erase(secondaryTextures.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

bool SpriteSheetDocument::setBones(std::string_view spriteId, std::vector<SpriteBone> bones,
                                   std::string* error) {
    SpriteSheetEntry* entry = find(spriteId);
    if (entry == nullptr) {
        return fail(error, "sprite id '" + std::string(spriteId) + "' was not found");
    }
    SpriteSheetEntry candidate = *entry;
    candidate.bones = std::move(bones);
    if (!entryError(candidate, error)) {
        return false;
    }
    entry->bones = std::move(candidate.bones);
    return true;
}

bool SpriteSheetDocument::setSkin(std::string_view spriteId, SpriteSkin skin, std::string* error) {
    SpriteSheetEntry* entry = find(spriteId);
    if (entry == nullptr) {
        return fail(error, "sprite id '" + std::string(spriteId) + "' was not found");
    }
    SpriteSheetEntry candidate = *entry;
    candidate.skin = std::move(skin);
    if (!entryError(candidate, error)) {
        return false;
    }
    entry->skin = std::move(candidate.skin);
    return true;
}

bool SpriteSheetDocument::addBone(std::string_view spriteId, SpriteBone bone, std::string* error) {
    SpriteSheetEntry* entry = find(spriteId);
    if (entry == nullptr) {
        return fail(error, "sprite id '" + std::string(spriteId) + "' was not found");
    }
    if (bone.name.empty() && !bone.id.empty()) {
        bone.name = bone.id;
    }
    if (bone.id.empty()) {
        if (bone.name.empty()) {
            return fail(error, "bone id or name is required");
        }
        const std::string base = sanitizeId(bone.name);
        std::string candidate = base;
        int suffix = 2;
        while (entry->findBone(candidate) != nullptr) {
            candidate = base + "_" + std::to_string(suffix++);
        }
        bone.id = std::move(candidate);
    }
    if (entry->findBone(bone.id) != nullptr) {
        return fail(error, "bone id '" + bone.id + "' already exists");
    }
    SpriteSheetEntry candidate = *entry;
    candidate.bones.push_back(std::move(bone));
    if (!entryError(candidate, error)) {
        return false;
    }
    entry->bones = std::move(candidate.bones);
    return true;
}

bool SpriteSheetDocument::updateBone(std::string_view spriteId, std::string_view boneId,
                                     SpriteBone bone, std::string* error) {
    SpriteSheetEntry* entry = find(spriteId);
    if (entry == nullptr) {
        return fail(error, "sprite id '" + std::string(spriteId) + "' was not found");
    }
    if (bone.id != boneId) {
        return fail(error, "bone id cannot be changed");
    }
    const auto found =
        std::find_if(entry->bones.begin(), entry->bones.end(),
                     [&](const SpriteBone& candidate) { return candidate.id == boneId; });
    if (found == entry->bones.end()) {
        return fail(error, "bone id '" + std::string(boneId) + "' was not found");
    }
    SpriteSheetEntry candidate = *entry;
    const std::size_t index = static_cast<std::size_t>(std::distance(entry->bones.begin(), found));
    candidate.bones[index] = std::move(bone);
    if (!entryError(candidate, error)) {
        return false;
    }
    entry->bones = std::move(candidate.bones);
    return true;
}

bool SpriteSheetDocument::removeBone(std::string_view spriteId, std::string_view boneId) {
    SpriteSheetEntry* entry = find(spriteId);
    if (entry == nullptr) {
        return false;
    }
    const auto found = std::find_if(entry->bones.begin(), entry->bones.end(),
                                    [&](const SpriteBone& bone) { return bone.id == boneId; });
    if (found == entry->bones.end()) {
        return false;
    }
    const bool hasChild =
        std::any_of(entry->bones.begin(), entry->bones.end(),
                    [&](const SpriteBone& bone) { return bone.parentId == boneId; });
    if (hasChild) {
        return false;
    }
    const bool usedBySkin =
        std::any_of(entry->skin.vertices.begin(), entry->skin.vertices.end(),
                    [&](const SpriteSkinVertex& vertex) {
                        return std::any_of(vertex.influences.begin(), vertex.influences.end(),
                                           [&](const SpriteSkinWeight& influence) {
                                               return influence.boneId == boneId;
                                           });
                    });
    if (usedBySkin) {
        return false;
    }
    entry->bones.erase(found);
    return true;
}

bool SpriteSheetDocument::setOutline(std::string_view id, std::vector<Vec2> points,
                                     std::string* error) {
    SpriteSheetEntry* entry = find(id);
    if (entry == nullptr) {
        return fail(error, "sprite id '" + std::string(id) + "' was not found");
    }
    SpriteSheetEntry candidate = *entry;
    candidate.outline = std::move(points);
    if (!entryError(candidate, error)) {
        return false;
    }
    *entry = std::move(candidate);
    return true;
}

bool SpriteSheetDocument::setPhysicsShape(std::string_view id, std::vector<Vec2> points,
                                          std::string* error) {
    SpriteSheetEntry* entry = find(id);
    if (entry == nullptr) {
        return fail(error, "sprite id '" + std::string(id) + "' was not found");
    }
    SpriteSheetEntry candidate = *entry;
    candidate.physicsShape = std::move(points);
    if (!candidate.physicsShapes.empty()) {
        candidate.physicsShapes.front() = candidate.physicsShape;
    }
    if (!entryError(candidate, error)) {
        return false;
    }
    *entry = std::move(candidate);
    return true;
}

bool SpriteSheetDocument::setPhysicsShapes(std::string_view id,
                                           std::vector<std::vector<Vec2>> shapes,
                                           std::string* error) {
    SpriteSheetEntry* entry = find(id);
    if (entry == nullptr) {
        return fail(error, "sprite id '" + std::string(id) + "' was not found");
    }
    SpriteSheetEntry candidate = *entry;
    candidate.physicsShapes = std::move(shapes);
    candidate.physicsShape = candidate.physicsShapes.empty() ? std::vector<Vec2>{}
                                                             : candidate.physicsShapes.front();
    if (!entryError(candidate, error)) {
        return false;
    }
    *entry = std::move(candidate);
    return true;
}

bool SpriteSheetDocument::setAlignment(std::string_view id, SpriteAlignment alignment,
                                       std::string* error) {
    SpriteSheetEntry* entry = find(id);
    if (entry == nullptr) {
        return fail(error, "sprite id '" + std::string(id) + "' was not found");
    }
    SpriteSheetEntry candidate = *entry;
    candidate.alignment = alignment;
    if (alignment != SpriteAlignment::Custom) {
        candidate.pivot = spritePivotForAlignment(alignment);
    }
    if (!entryError(candidate, error)) {
        return false;
    }
    *entry = std::move(candidate);
    return true;
}

bool SpriteSheetDocument::sliceGridByCellSize(float cellWidth, float cellHeight,
                                              std::string namePrefix, float spacingX,
                                              float spacingY, Vec2 offset, bool replace,
                                              std::string* error) {
    if (textureWidth == 0 || textureHeight == 0) {
        return fail(error, "spritesheet texture size is not available");
    }
    if (!std::isfinite(cellWidth) || !std::isfinite(cellHeight) || cellWidth <= 0.0F ||
        cellHeight <= 0.0F) {
        return fail(error, "grid cell size must be greater than zero");
    }
    if (!std::isfinite(spacingX) || !std::isfinite(spacingY) || spacingX < 0.0F ||
        spacingY < 0.0F) {
        return fail(error, "grid spacing must be non-negative");
    }
    if (!finite(offset) || offset.x < 0.0F || offset.y < 0.0F) {
        return fail(error, "grid offset must be non-negative");
    }

    constexpr float epsilon = 0.001F;
    std::vector<float> columns;
    std::vector<float> rows;
    for (float x = offset.x; x + cellWidth <= static_cast<float>(textureWidth) + epsilon;
         x += cellWidth + spacingX) {
        columns.push_back(x);
        if (columns.size() > 100000U) {
            return fail(error, "grid has too many cells");
        }
        if (spacingX <= 0.0F && cellWidth <= 0.0F) {
            break;
        }
    }
    for (float y = offset.y; y + cellHeight <= static_cast<float>(textureHeight) + epsilon;
         y += cellHeight + spacingY) {
        rows.push_back(y);
        if (rows.size() > 100000U) {
            return fail(error, "grid has too many cells");
        }
        if (spacingY <= 0.0F && cellHeight <= 0.0F) {
            break;
        }
    }
    if (columns.empty() || rows.empty()) {
        return fail(error, "grid cell size does not fit inside the texture");
    }

    SpriteSheetDocument target = *this;
    if (replace) {
        target.sprites.clear();
    }
    std::vector<SpriteSheetEntry> generated;
    generated.reserve(columns.size() * rows.size());
    for (const float y : rows) {
        for (const float x : columns) {
            const SpriteSheetEntry entry =
                makeGridEntry(target, generated, namePrefix, generated.size(),
                              Vec4{x, y, cellWidth, cellHeight}, error);
            if (!entry.id.empty()) {
                generated.push_back(entry);
            } else {
                return false;
            }
        }
    }
    target.sprites.insert(target.sprites.end(), generated.begin(), generated.end());
    if (!target.validate(error)) {
        return false;
    }
    sprites = std::move(target.sprites);
    return true;
}

bool SpriteSheetDocument::sliceGridByCellCount(int columns, int rows, std::string namePrefix,
                                               float spacingX, float spacingY, Vec2 offset,
                                               bool replace, std::string* error) {
    if (textureWidth == 0 || textureHeight == 0) {
        return fail(error, "spritesheet texture size is not available");
    }
    if (columns <= 0 || rows <= 0) {
        return fail(error, "grid column and row counts must be greater than zero");
    }
    if (columns > 10000 || rows > 10000) {
        return fail(error, "grid has too many cells");
    }
    if (!std::isfinite(spacingX) || !std::isfinite(spacingY) || spacingX < 0.0F ||
        spacingY < 0.0F) {
        return fail(error, "grid spacing must be non-negative");
    }
    if (!finite(offset) || offset.x < 0.0F || offset.y < 0.0F) {
        return fail(error, "grid offset must be non-negative");
    }

    const float columnCount = static_cast<float>(columns);
    const float rowCount = static_cast<float>(rows);
    const float availableWidth = static_cast<float>(textureWidth) - offset.x;
    const float availableHeight = static_cast<float>(textureHeight) - offset.y;
    const float cellWidth = (availableWidth - spacingX * (columnCount - 1.0F)) / columnCount;
    const float cellHeight = (availableHeight - spacingY * (rowCount - 1.0F)) / rowCount;
    if (!std::isfinite(cellWidth) || !std::isfinite(cellHeight) || cellWidth <= 0.0F ||
        cellHeight <= 0.0F) {
        return fail(error, "grid cell count does not fit inside the texture");
    }

    SpriteSheetDocument target = *this;
    if (replace) {
        target.sprites.clear();
    }
    std::vector<SpriteSheetEntry> generated;
    generated.reserve(static_cast<std::size_t>(columns) * static_cast<std::size_t>(rows));
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            const float x = offset.x + static_cast<float>(column) * (cellWidth + spacingX);
            const float y = offset.y + static_cast<float>(row) * (cellHeight + spacingY);
            const SpriteSheetEntry entry =
                makeGridEntry(target, generated, namePrefix, generated.size(),
                              Vec4{x, y, cellWidth, cellHeight}, error);
            if (!entry.id.empty()) {
                generated.push_back(entry);
            } else {
                return false;
            }
        }
    }
    target.sprites.insert(target.sprites.end(), generated.begin(), generated.end());
    if (!target.validate(error)) {
        return false;
    }
    sprites = std::move(target.sprites);
    return true;
}

} // namespace hbn::editor
