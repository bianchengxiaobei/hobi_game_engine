#include <hbn/editor/editor_sprite_editor.hpp>

#include <hbn/scene/sprite_alpha_contour.hpp>
#include <hbn/scene/sprite_collision.hpp>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace hbn::editor {
namespace {

std::string defaultName(std::size_t index) { return "Sprite " + std::to_string(index + 1U); }

std::string uniqueCopyName(const SpriteSheetDocument& document, std::string base) {
    if (base.empty()) {
        base = "Sprite Copy";
    }
    std::string candidate = base;
    int suffix = 2;
    while (std::any_of(document.sprites.begin(), document.sprites.end(),
                       [&](const SpriteSheetEntry& entry) { return entry.name == candidate; })) {
        candidate = base + " " + std::to_string(suffix++);
    }
    return candidate;
}

} // namespace

EditorSpriteEditor::EditorSpriteEditor(const std::size_t historyLimit) : history_(historyLimit) {}

bool EditorSpriteEditor::open(SpriteSheetDocument document, std::string sourcePath,
                              std::string* error) {
    std::string validationError;
    if (!document.validate(&validationError)) {
        return fail(std::move(validationError), error);
    }
    document_ = std::move(document);
    applied_ = document_;
    invalidateAtlas();
    sourcePath_ = std::move(sourcePath);
    selectedId_.clear();
    texturePixels_.clear();
    history_.clear();
    gesture_ = false;
    open_ = true;
    error_.clear();
    return true;
}

bool EditorSpriteEditor::openTexture(std::string texture, const std::uint32_t width,
                                     const std::uint32_t height, std::string sourcePath,
                                     std::string* error) {
    SpriteSheetDocument document;
    document.texture = std::move(texture);
    document.textureWidth = width;
    document.textureHeight = height;
    return open(std::move(document), std::move(sourcePath), error);
}

void EditorSpriteEditor::close() {
    document_ = {};
    applied_ = {};
    invalidateAtlas();
    sourcePath_.clear();
    selectedId_.clear();
    clearTextureImage();
    history_.clear();
    gesture_ = false;
    open_ = false;
    error_.clear();
}

bool EditorSpriteEditor::isOpen() const noexcept { return open_; }

const SpriteSheetDocument& EditorSpriteEditor::document() const noexcept { return document_; }

SpriteSheetDocument& EditorSpriteEditor::document() noexcept { return document_; }

const SpriteSheetDocument& EditorSpriteEditor::appliedDocument() const noexcept { return applied_; }

const std::string& EditorSpriteEditor::sourcePath() const noexcept { return sourcePath_; }

void EditorSpriteEditor::setSourcePath(std::string path) { sourcePath_ = std::move(path); }

bool EditorSpriteEditor::dirty() const noexcept { return document_ != applied_; }

const SpriteAtlasSettings& EditorSpriteEditor::atlasSettings() const noexcept {
    return document_.atlasSettings;
}

bool EditorSpriteEditor::setAtlasSettings(SpriteAtlasSettings settings, std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    const Snapshot before = snapshot();
    if (!document_.setAtlasSettings(settings, error)) {
        return false;
    }
    invalidateAtlas();
    record(before);
    error_.clear();
    return true;
}

const SpriteAtlasLayout& EditorSpriteEditor::atlasLayout() const noexcept { return atlasLayout_; }

bool EditorSpriteEditor::atlasLayoutValid() const noexcept { return atlasLayoutValid_; }

void EditorSpriteEditor::invalidateAtlasLayout() noexcept { invalidateAtlas(); }

bool EditorSpriteEditor::rebuildAtlas(std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    atlasLayoutValid_ = false;
    if (!buildSpriteAtlasLayout(document_, atlasLayout_, error)) {
        atlasLayout_ = {};
        return false;
    }
    atlasLayoutValid_ = true;
    error_.clear();
    return true;
}

void EditorSpriteEditor::invalidateAtlas() const noexcept {
    atlasLayoutValid_ = false;
    atlasLayout_ = {};
}

bool EditorSpriteEditor::loadJson(std::string_view json, std::string* error) {
    SpriteSheetDocument document;
    if (!loadSpriteSheetJson(json, document, error)) {
        return false;
    }
    return open(std::move(document), sourcePath_, error);
}

bool EditorSpriteEditor::loadFile(std::string_view path, std::string* error) {
    SpriteSheetDocument document;
    if (!loadSpriteSheetFile(path, document, error)) {
        return false;
    }
    return open(std::move(document), std::string(path), error);
}

bool EditorSpriteEditor::saveJson(std::string& out, const bool pretty, std::string* error) const {
    return saveSpriteSheetJson(document_, out, pretty, error);
}

bool EditorSpriteEditor::saveFile(std::string_view path, const bool pretty, std::string* error) {
    if (!saveSpriteSheetFile(document_, path, pretty, error)) {
        return false;
    }
    sourcePath_ = std::string(path);
    applied_ = document_;
    error_.clear();
    return true;
}

bool EditorSpriteEditor::load(std::string_view path, std::string* error) {
    return loadFile(path, error);
}

bool EditorSpriteEditor::save(std::string_view path, const bool pretty, std::string* error) {
    return saveFile(path, pretty, error);
}

bool EditorSpriteEditor::setTextureImage(const std::uint32_t width, const std::uint32_t height,
                                         std::vector<std::uint8_t> rgba, std::string* error) {
    if (width == 0 || height == 0) {
        return fail("texture dimensions must be greater than zero", error);
    }
    const std::uint64_t expected =
        static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height) * 4U;
    if (rgba.size() != expected) {
        return fail("texture pixels must be tightly packed RGBA8", error);
    }
    const std::uint32_t previousWidth = document_.textureWidth;
    const std::uint32_t previousHeight = document_.textureHeight;
    document_.textureWidth = width;
    document_.textureHeight = height;
    if (!document_.validate(error)) {
        document_.textureWidth = previousWidth;
        document_.textureHeight = previousHeight;
        return false;
    }
    texturePixels_ = std::move(rgba);
    error_.clear();
    return true;
}

void EditorSpriteEditor::clearTextureImage() {
    texturePixels_.clear();
    document_.textureWidth = 0;
    document_.textureHeight = 0;
}

std::uint32_t EditorSpriteEditor::textureWidth() const noexcept { return document_.textureWidth; }

std::uint32_t EditorSpriteEditor::textureHeight() const noexcept { return document_.textureHeight; }

const std::vector<std::uint8_t>& EditorSpriteEditor::texturePixels() const noexcept {
    return texturePixels_;
}

bool EditorSpriteEditor::select(std::string_view id) {
    if (id.empty()) {
        selectedId_.clear();
        return true;
    }
    if (document_.find(id) == nullptr) {
        return false;
    }
    selectedId_ = std::string(id);
    return true;
}

void EditorSpriteEditor::clearSelection() { selectedId_.clear(); }

const std::string& EditorSpriteEditor::selectedId() const noexcept { return selectedId_; }

const SpriteSheetEntry* EditorSpriteEditor::selected() const noexcept {
    return document_.find(selectedId_);
}

SpriteSheetEntry* EditorSpriteEditor::selected() noexcept { return document_.find(selectedId_); }

bool EditorSpriteEditor::addEntry(SpriteSheetEntry entry, std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    const Snapshot before = snapshot();
    if (!document_.addEntry(std::move(entry), error)) {
        return false;
    }
    selectedId_ = document_.sprites.back().id;
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::addSprite(SpriteSheetEntry entry, std::string* error) {
    return addEntry(std::move(entry), error);
}

bool EditorSpriteEditor::removeEntry(std::string_view id, std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    if (document_.find(id) == nullptr) {
        return fail("sprite id '" + std::string(id) + "' was not found", error);
    }
    const Snapshot before = snapshot();
    document_.removeEntry(id);
    normalizeSelection();
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::renameEntry(std::string_view id, std::string name, std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    const Snapshot before = snapshot();
    if (!document_.renameEntry(id, std::move(name), error)) {
        return false;
    }
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::setRect(std::string_view id, Vec4 rect, std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    const Snapshot before = snapshot();
    if (!document_.setRect(id, rect, error)) {
        return false;
    }
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::setPivot(std::string_view id, Vec2 pivot, std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    const Snapshot before = snapshot();
    if (!document_.setPivot(id, pivot, error)) {
        return false;
    }
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::setAlignment(std::string_view id, SpriteAlignment alignment,
                                      std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    const Snapshot before = snapshot();
    if (!document_.setAlignment(id, alignment, error)) {
        return false;
    }
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::setBorder(std::string_view id, Vec4 border, std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    const Snapshot before = snapshot();
    if (!document_.setBorder(id, border, error)) {
        return false;
    }
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::setSecondaryTextures(std::vector<SpriteSecondaryTexture> textures,
                                              std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    const Snapshot before = snapshot();
    if (!document_.setSecondaryTextures(std::move(textures), error)) {
        return false;
    }
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::setSecondaryTexture(const std::size_t index,
                                             SpriteSecondaryTexture texture, std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    const Snapshot before = snapshot();
    if (!document_.setSecondaryTexture(index, std::move(texture), error)) {
        return false;
    }
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::addSecondaryTexture(SpriteSecondaryTexture texture, std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    const Snapshot before = snapshot();
    if (!document_.addSecondaryTexture(std::move(texture), error)) {
        return false;
    }
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::removeSecondaryTexture(const std::size_t index, std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    const Snapshot before = snapshot();
    if (!document_.removeSecondaryTexture(index)) {
        return fail("secondary texture index is out of range", error);
    }
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::setBones(std::string_view spriteId, std::vector<SpriteBone> bones,
                                  std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    const Snapshot before = snapshot();
    if (!document_.setBones(spriteId, std::move(bones), error)) {
        return false;
    }
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::setSelectedBones(std::vector<SpriteBone> bones, std::string* error) {
    if (selected() == nullptr) {
        return fail("select a sprite first", error);
    }
    return setBones(selectedId_, std::move(bones), error);
}

bool EditorSpriteEditor::addSelectedBone(SpriteBone bone, std::string* error) {
    if (selected() == nullptr) {
        return fail("select a sprite first", error);
    }
    const Snapshot before = snapshot();
    if (!document_.addBone(selectedId_, std::move(bone), error)) {
        return false;
    }
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::updateSelectedBone(std::string_view boneId, SpriteBone bone,
                                            std::string* error) {
    if (selected() == nullptr) {
        return fail("select a sprite first", error);
    }
    const Snapshot before = snapshot();
    if (!document_.updateBone(selectedId_, boneId, std::move(bone), error)) {
        return false;
    }
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::setSelectedSkin(SpriteSkin skin, std::string* error) {
    if (selected() == nullptr) {
        return fail("select a sprite first", error);
    }
    const Snapshot before = snapshot();
    if (!document_.setSkin(selectedId_, std::move(skin), error)) {
        return false;
    }
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::paintSelectedSkinWeight(const Vec2 texturePoint,
                                                 const std::string_view boneId,
                                                 const float weight, const float radius,
                                                 std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    const SpriteSheetEntry* entry = selected();
    if (entry == nullptr) {
        return fail("select a sprite first", error);
    }
    if (entry->skin.empty()) {
        return fail("generate skin weights before painting", error);
    }
    if (entry->findBone(boneId) == nullptr) {
        return fail("bone id '" + std::string(boneId) + "' was not found", error);
    }
    if (!std::isfinite(texturePoint.x) || !std::isfinite(texturePoint.y) ||
        !std::isfinite(weight) || !std::isfinite(radius) || radius <= 0.0F) {
        return fail("skin brush position, weight and radius must be finite", error);
    }

    SpriteSkin skin = entry->skin;
    const float target = std::clamp(weight, 0.0F, 1.0F);
    const float radiusSquared = radius * radius;
    const std::uint32_t columns = skin.columns;
    const std::uint32_t rows = skin.rows;
    bool changed = false;
    for (std::uint32_t row = 0; row <= rows; ++row) {
        for (std::uint32_t column = 0; column <= columns; ++column) {
            const Vec2 point{entry->rect.x + entry->rect.z * static_cast<float>(column) /
                                               static_cast<float>(columns),
                             entry->rect.y + entry->rect.w * static_cast<float>(row) /
                                               static_cast<float>(rows)};
            const float dx = point.x - texturePoint.x;
            const float dy = point.y - texturePoint.y;
            const float distanceSquared = dx * dx + dy * dy;
            if (distanceSquared > radiusSquared) {
                continue;
            }
            const float falloff = 1.0F - std::sqrt(distanceSquared) / radius;
            const float blend = falloff * falloff * (3.0F - 2.0F * falloff);
            SpriteSkinVertex& vertex =
                skin.vertices[static_cast<std::size_t>(row) * (columns + 1U) + column];
            float current = 0.0F;
            std::vector<SpriteSkinWeight> others;
            others.reserve(vertex.influences.size());
            for (const SpriteSkinWeight& influence : vertex.influences) {
                if (influence.boneId == boneId) {
                    current = influence.weight;
                } else {
                    others.push_back(influence);
                }
            }
            if (current <= 1.0e-4F && target <= 1.0e-4F) {
                continue;
            }
            float painted = current + (target - current) * blend;
            if (painted >= 1.0F - 1.0e-4F) {
                vertex.influences = {SpriteSkinWeight{std::string(boneId), 1.0F}};
                changed = true;
                continue;
            }
            if (painted <= 1.0e-4F) {
                if (others.empty()) {
                    continue;
                }
                float total = 0.0F;
                for (const SpriteSkinWeight& influence : others) {
                    total += influence.weight;
                }
                if (total <= 1.0e-4F) {
                    continue;
                }
                for (SpriteSkinWeight& influence : others) {
                    influence.weight /= total;
                }
                vertex.influences = std::move(others);
                changed = true;
                continue;
            }
            if (others.empty()) {
                vertex.influences = {SpriteSkinWeight{std::string(boneId), 1.0F}};
                changed = true;
                continue;
            }
            std::sort(others.begin(), others.end(),
                      [](const SpriteSkinWeight& left, const SpriteSkinWeight& right) {
                          return left.weight > right.weight;
                      });
            if (others.size() >= kMaxSpriteSkinInfluences) {
                others.resize(kMaxSpriteSkinInfluences - 1U);
            }
            float otherTotal = 0.0F;
            for (const SpriteSkinWeight& influence : others) {
                otherTotal += influence.weight;
            }
            if (otherTotal <= 1.0e-4F) {
                vertex.influences = {SpriteSkinWeight{std::string(boneId), 1.0F}};
                changed = true;
                continue;
            }
            const float scale = (1.0F - painted) / otherTotal;
            vertex.influences.clear();
            vertex.influences.push_back(SpriteSkinWeight{std::string(boneId), painted});
            for (SpriteSkinWeight influence : others) {
                influence.weight *= scale;
                vertex.influences.push_back(std::move(influence));
            }
            changed = true;
        }
    }
    if (!changed) {
        return true;
    }
    return setSelectedSkin(std::move(skin), error);
}

bool EditorSpriteEditor::removeSelectedBone(std::string_view boneId, std::string* error) {
    if (selected() == nullptr) {
        return fail("select a sprite first", error);
    }
    const Snapshot before = snapshot();
    const auto found = selected()->findBone(boneId);
    if (found == nullptr) {
        return fail("bone id '" + std::string(boneId) + "' was not found", error);
    }
    const bool hasChild =
        std::any_of(selected()->bones.begin(), selected()->bones.end(),
                    [&](const SpriteBone& bone) { return bone.parentId == boneId; });
    if (hasChild) {
        return fail("remove child bones before removing their parent", error);
    }
    const bool usedBySkin =
        std::any_of(selected()->skin.vertices.begin(), selected()->skin.vertices.end(),
                    [&](const SpriteSkinVertex& vertex) {
                        return std::any_of(vertex.influences.begin(), vertex.influences.end(),
                                           [&](const SpriteSkinWeight& influence) {
                                               return influence.boneId == boneId;
                                           });
                    });
    if (usedBySkin) {
        return fail("clear or rebuild skin weights before removing this bone", error);
    }
    if (!document_.removeBone(selectedId_, boneId)) {
        return fail("bone id '" + std::string(boneId) + "' was not found", error);
    }
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::addRect(Vec4 rect, std::string name, std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    if (name.empty()) {
        name = uniqueCopyName(document_, defaultName(document_.sprites.size()));
    }
    SpriteSheetEntry entry;
    entry.name = std::move(name);
    entry.rect = rect;
    return addEntry(std::move(entry), error);
}

bool EditorSpriteEditor::duplicateSelected(std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    const SpriteSheetEntry* source = selected();
    if (source == nullptr) {
        return fail("select a sprite to duplicate", error);
    }
    SpriteSheetEntry copy = *source;
    copy.id.clear();
    copy.name = uniqueCopyName(document_, source->name + " Copy");
    if (document_.textureWidth != 0 && document_.textureHeight != 0 &&
        copy.rect.x + copy.rect.z + 1.0F <= static_cast<float>(document_.textureWidth) &&
        copy.rect.y + copy.rect.w + 1.0F <= static_cast<float>(document_.textureHeight)) {
        copy.rect.x += 1.0F;
        copy.rect.y += 1.0F;
    }
    return addEntry(std::move(copy), error);
}

bool EditorSpriteEditor::deleteSelected(std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    const auto found =
        std::find_if(document_.sprites.begin(), document_.sprites.end(),
                     [&](const SpriteSheetEntry& entry) { return entry.id == selectedId_; });
    if (found == document_.sprites.end()) {
        return fail("select a sprite to delete", error);
    }
    const Snapshot before = snapshot();
    const std::size_t index =
        static_cast<std::size_t>(std::distance(document_.sprites.begin(), found));
    document_.sprites.erase(found);
    if (document_.sprites.empty()) {
        selectedId_.clear();
    } else {
        selectedId_ = document_.sprites[std::min(index, document_.sprites.size() - 1U)].id;
    }
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::moveSelected(const Vec2 delta, std::string* error) {
    const SpriteSheetEntry* entry = selected();
    if (entry == nullptr) {
        return fail("select a sprite to move", error);
    }
    Vec4 rect = entry->rect;
    rect.x += delta.x;
    rect.y += delta.y;
    if (document_.textureWidth != 0 && document_.textureHeight != 0) {
        rect.x = std::clamp(rect.x, 0.0F, static_cast<float>(document_.textureWidth) - rect.z);
        rect.y = std::clamp(rect.y, 0.0F, static_cast<float>(document_.textureHeight) - rect.w);
    }
    return setSelectedRect(rect, error);
}

bool EditorSpriteEditor::setSelectedRect(Vec4 rect, std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    if (selected() == nullptr) {
        return fail("select a sprite first", error);
    }
    const Snapshot before = snapshot();
    if (!document_.setRect(selectedId_, rect, error)) {
        return false;
    }
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::setSelectedPivot(Vec2 pivot, std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    if (selected() == nullptr) {
        return fail("select a sprite first", error);
    }
    const Snapshot before = snapshot();
    if (!document_.setPivot(selectedId_, pivot, error)) {
        return false;
    }
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::setSelectedAlignment(SpriteAlignment alignment, std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    if (selected() == nullptr) {
        return fail("select a sprite first", error);
    }
    const Snapshot before = snapshot();
    if (!document_.setAlignment(selectedId_, alignment, error)) {
        return false;
    }
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::setSelectedBorder(Vec4 border, std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    if (selected() == nullptr) {
        return fail("select a sprite first", error);
    }
    const Snapshot before = snapshot();
    if (!document_.setBorder(selectedId_, border, error)) {
        return false;
    }
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::setSelectedOutline(std::vector<Vec2> points, std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    if (selected() == nullptr) {
        return fail("select a sprite first", error);
    }
    const Snapshot before = snapshot();
    if (!document_.setOutline(selectedId_, std::move(points), error)) {
        return false;
    }
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::setSelectedPhysicsShape(std::vector<Vec2> points, std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    if (selected() == nullptr) {
        return fail("select a sprite first", error);
    }
    const Snapshot before = snapshot();
    if (!document_.setPhysicsShape(selectedId_, std::move(points), error)) {
        return false;
    }
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::setSelectedPhysicsShapes(std::vector<std::vector<Vec2>> shapes,
                                                  std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    if (selected() == nullptr) {
        return fail("select a sprite first", error);
    }
    const Snapshot before = snapshot();
    if (!document_.setPhysicsShapes(selectedId_, std::move(shapes), error)) {
        return false;
    }
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::simplifySelectedPhysicsShape(const float tolerance,
                                                     const std::size_t maxPoints,
                                                     std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    const SpriteSheetEntry* entry = selected();
    if (entry == nullptr) {
        return fail("select a sprite first", error);
    }
    if (entry->physicsShapes.empty() && entry->physicsShape.empty()) {
        return fail("sprite has no physics shape to simplify", error);
    }
    std::vector<std::vector<Vec2>> shapes =
        entry->physicsShapes.empty() ? std::vector<std::vector<Vec2>>{entry->physicsShape}
                                     : entry->physicsShapes;
    for (std::vector<Vec2>& shape : shapes) {
        std::vector<Vec2> simplified;
        if (!hbn::scene::simplifySpritePhysicsShape(shape, tolerance, maxPoints, simplified,
                                                    error)) {
            return false;
        }
        shape = std::move(simplified);
    }
    if (entry->physicsShapes.empty()) {
        return setSelectedPhysicsShape(std::move(shapes.front()), error);
    }
    return setSelectedPhysicsShapes(std::move(shapes), error);
}

bool EditorSpriteEditor::generateSelectedOutlineFromAlpha(
    const std::uint8_t alphaThreshold, const float tolerance, const std::size_t maxPoints,
    std::string* error, const std::size_t componentIndex) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    const SpriteSheetEntry* entry = selected();
    if (entry == nullptr) {
        return fail("select a sprite first", error);
    }
    if (texturePixels_.empty() || document_.textureWidth == 0U || document_.textureHeight == 0U) {
        return fail("load the sprite texture before generating an outline", error);
    }
    hbn::scene::SpriteAlphaContourOptions options;
    options.alphaThreshold = alphaThreshold;
    options.simplificationTolerance = tolerance;
    options.maxPoints = maxPoints;
    options.componentIndex = componentIndex;
    std::vector<Vec2> points;
    if (!hbn::scene::extractSpriteAlphaContour(texturePixels_, document_.textureWidth,
                                               document_.textureHeight, entry->rect, options,
                                               points, nullptr, error)) {
        return false;
    }
    return setSelectedOutline(std::move(points), error);
}

bool EditorSpriteEditor::generateSelectedPhysicsShapeFromAlpha(
    const std::uint8_t alphaThreshold, const float tolerance, const std::size_t maxPoints,
    std::string* error, const std::size_t componentIndex) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    const SpriteSheetEntry* entry = selected();
    if (entry == nullptr) {
        return fail("select a sprite first", error);
    }
    if (texturePixels_.empty() || document_.textureWidth == 0U || document_.textureHeight == 0U) {
        return fail("load the sprite texture before generating a physics shape", error);
    }
    hbn::scene::SpriteAlphaContourOptions options;
    options.alphaThreshold = alphaThreshold;
    options.simplificationTolerance = tolerance;
    options.maxPoints = maxPoints;
    options.componentIndex = componentIndex;
    std::vector<Vec2> points;
    if (!hbn::scene::extractSpriteAlphaContour(texturePixels_, document_.textureWidth,
                                               document_.textureHeight, entry->rect, options,
                                               points, nullptr, error)) {
        return false;
    }
    return setSelectedPhysicsShape(std::move(points), error);
}

bool EditorSpriteEditor::generateSelectedPhysicsShapesFromAlpha(
    const std::uint8_t alphaThreshold, const float tolerance, const std::size_t maxPoints,
    std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    const SpriteSheetEntry* entry = selected();
    if (entry == nullptr) {
        return fail("select a sprite first", error);
    }
    if (texturePixels_.empty() || document_.textureWidth == 0U || document_.textureHeight == 0U) {
        return fail("load the sprite texture before generating a physics shape", error);
    }
    hbn::scene::SpriteAlphaContourOptions options;
    options.alphaThreshold = alphaThreshold;
    options.simplificationTolerance = tolerance;
    options.maxPoints = maxPoints;
    options.componentIndex = 0;
    hbn::scene::SpriteAlphaContourInfo info;
    std::vector<std::vector<Vec2>> shapes;
    std::vector<Vec2> points;
    if (!hbn::scene::extractSpriteAlphaContour(texturePixels_, document_.textureWidth,
                                               document_.textureHeight, entry->rect, options,
                                               points, &info, error)) {
        return false;
    }
    shapes.push_back(std::move(points));
    if (info.componentCount > hbn::scene::kMaxSpritePhysicsShapes) {
        return fail("sprite has too many alpha components for physics shapes", error);
    }
    for (std::size_t component = 1U; component < info.componentCount; ++component) {
        options.componentIndex = component;
        points.clear();
        if (!hbn::scene::extractSpriteAlphaContour(texturePixels_, document_.textureWidth,
                                                   document_.textureHeight, entry->rect, options,
                                                   points, nullptr, error)) {
            return false;
        }
        shapes.push_back(std::move(points));
    }
    return setSelectedPhysicsShapes(std::move(shapes), error);
}

bool EditorSpriteEditor::addSelectedOutlinePoint(const Vec2 point, std::string* error) {
    const SpriteSheetEntry* entry = selected();
    if (entry == nullptr) {
        return fail("select a sprite first", error);
    }
    std::vector<Vec2> points = entry->outline;
    points.push_back(point);
    return setSelectedOutline(std::move(points), error);
}

bool EditorSpriteEditor::addSelectedPhysicsPoint(const Vec2 point, std::string* error) {
    const SpriteSheetEntry* entry = selected();
    if (entry == nullptr) {
        return fail("select a sprite first", error);
    }
    std::vector<Vec2> points = entry->physicsShape;
    points.push_back(point);
    return setSelectedPhysicsShape(std::move(points), error);
}

bool EditorSpriteEditor::moveSelectedOutlinePoint(const std::size_t index, const Vec2 point,
                                                  std::string* error) {
    const SpriteSheetEntry* entry = selected();
    if (entry == nullptr) {
        return fail("select a sprite first", error);
    }
    if (index >= entry->outline.size()) {
        return fail("outline point index is out of range", error);
    }
    std::vector<Vec2> points = entry->outline;
    points[index] = point;
    return setSelectedOutline(std::move(points), error);
}

bool EditorSpriteEditor::moveSelectedPhysicsPoint(const std::size_t index, const Vec2 point,
                                                  std::string* error) {
    const SpriteSheetEntry* entry = selected();
    if (entry == nullptr) {
        return fail("select a sprite first", error);
    }
    if (index >= entry->physicsShape.size()) {
        return fail("physics shape point index is out of range", error);
    }
    std::vector<Vec2> points = entry->physicsShape;
    points[index] = point;
    return setSelectedPhysicsShape(std::move(points), error);
}

bool EditorSpriteEditor::deleteSelectedOutlinePoint(const std::size_t index, std::string* error) {
    const SpriteSheetEntry* entry = selected();
    if (entry == nullptr) {
        return fail("select a sprite first", error);
    }
    if (index >= entry->outline.size()) {
        return fail("outline point index is out of range", error);
    }
    std::vector<Vec2> points = entry->outline;
    points.erase(points.begin() + static_cast<std::ptrdiff_t>(index));
    return setSelectedOutline(std::move(points), error);
}

bool EditorSpriteEditor::deleteSelectedPhysicsPoint(const std::size_t index, std::string* error) {
    const SpriteSheetEntry* entry = selected();
    if (entry == nullptr) {
        return fail("select a sprite first", error);
    }
    if (index >= entry->physicsShape.size()) {
        return fail("physics shape point index is out of range", error);
    }
    std::vector<Vec2> points = entry->physicsShape;
    points.erase(points.begin() + static_cast<std::ptrdiff_t>(index));
    return setSelectedPhysicsShape(std::move(points), error);
}

bool EditorSpriteEditor::clearSelectedOutline(std::string* error) {
    return setSelectedOutline({}, error);
}

bool EditorSpriteEditor::clearSelectedPhysicsShape(std::string* error) {
    return setSelectedPhysicsShapes({}, error);
}

bool EditorSpriteEditor::renameSelected(std::string name, std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    if (selected() == nullptr) {
        return fail("select a sprite first", error);
    }
    const Snapshot before = snapshot();
    if (!document_.renameEntry(selectedId_, std::move(name), error)) {
        return false;
    }
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::sliceGridByCellSize(const float cellWidth, const float cellHeight,
                                             std::string namePrefix, const float spacingX,
                                             const float spacingY, const Vec2 offset,
                                             const bool replace, std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    const Snapshot before = snapshot();
    if (!document_.sliceGridByCellSize(cellWidth, cellHeight, std::move(namePrefix), spacingX,
                                       spacingY, offset, replace, error)) {
        return false;
    }
    selectedId_ = document_.sprites.empty() ? std::string{} : document_.sprites.front().id;
    record(before);
    error_.clear();
    return true;
}

bool EditorSpriteEditor::sliceGridByCellCount(const int columns, const int rows,
                                              std::string namePrefix, const float spacingX,
                                              const float spacingY, const Vec2 offset,
                                              const bool replace, std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    const Snapshot before = snapshot();
    if (!document_.sliceGridByCellCount(columns, rows, std::move(namePrefix), spacingX, spacingY,
                                        offset, replace, error)) {
        return false;
    }
    selectedId_ = document_.sprites.empty() ? std::string{} : document_.sprites.front().id;
    record(before);
    error_.clear();
    return true;
}

void EditorSpriteEditor::beginGesture() noexcept {
    if (!open_ || gesture_) {
        return;
    }
    gestureBefore_ = snapshot();
    gesture_ = true;
}

void EditorSpriteEditor::endGesture() {
    if (!gesture_) {
        return;
    }
    gesture_ = false;
    record(gestureBefore_);
}

bool EditorSpriteEditor::gestureActive() const noexcept { return gesture_; }

bool EditorSpriteEditor::undo() {
    if (!open_ || !history_.undo()) {
        return false;
    }
    normalizeSelection();
    error_.clear();
    return true;
}

bool EditorSpriteEditor::redo() {
    if (!open_ || !history_.redo()) {
        return false;
    }
    normalizeSelection();
    error_.clear();
    return true;
}

bool EditorSpriteEditor::canUndo() const noexcept { return history_.canUndo(); }

bool EditorSpriteEditor::canRedo() const noexcept { return history_.canRedo(); }

void EditorSpriteEditor::clearHistory() { history_.clear(); }

bool EditorSpriteEditor::apply() {
    if (!open_) {
        return false;
    }
    applied_ = document_;
    error_.clear();
    return true;
}

bool EditorSpriteEditor::revert(std::string* error) {
    if (!open_) {
        return fail("sprite editor is not open", error);
    }
    const Snapshot before = snapshot();
    document_ = applied_;
    normalizeSelection();
    if (before.document != document_) {
        record(before);
    }
    error_.clear();
    return true;
}

const std::string& EditorSpriteEditor::error() const noexcept { return error_; }

void EditorSpriteEditor::clearError() noexcept { error_.clear(); }

EditorSpriteEditor::Snapshot EditorSpriteEditor::snapshot() const {
    return Snapshot{document_, selectedId_};
}

void EditorSpriteEditor::restore(const Snapshot& snapshot) {
    document_ = snapshot.document;
    selectedId_ = snapshot.selectedId;
    invalidateAtlas();
    normalizeSelection();
}

void EditorSpriteEditor::record(const Snapshot& before) {
    if (gesture_) {
        return;
    }
    Snapshot after = snapshot();
    if (before.document == after.document && before.selectedId == after.selectedId) {
        return;
    }
    invalidateAtlas();
    history_.push(
        EditorCommand{[this, before]() { restore(before); }, [this, after]() { restore(after); }});
}

void EditorSpriteEditor::normalizeSelection() {
    if (selectedId_.empty() || document_.find(selectedId_) == nullptr) {
        selectedId_ = document_.sprites.empty() ? std::string{} : document_.sprites.front().id;
    }
}

bool EditorSpriteEditor::fail(std::string message, std::string* error) {
    setError(message);
    if (error != nullptr) {
        *error = message;
    }
    return false;
}

void EditorSpriteEditor::setError(std::string message) { error_ = std::move(message); }

} // namespace hbn::editor
