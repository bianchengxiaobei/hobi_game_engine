#include "sprite_editor_window.hpp"

#include <hbn/editor/editor_localization.hpp>
#include <hbn/scene/sprite_collision.hpp>

#include <imgui.h>
#include <imgui_internal.h>

#include <asset/texture_loader.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace hbn::editor {
namespace {

constexpr ImU32 kCanvasBackground = IM_COL32(28, 30, 34, 255);
constexpr ImU32 kCheckerLight = IM_COL32(72, 76, 84, 255);
constexpr ImU32 kCheckerDark = IM_COL32(52, 56, 63, 255);
constexpr ImU32 kSpriteFill = IM_COL32(86, 156, 214, 26);
constexpr ImU32 kSpriteOutline = IM_COL32(145, 180, 210, 190);
constexpr ImU32 kSelectedFill = IM_COL32(255, 203, 92, 48);
constexpr ImU32 kSelectedOutline = IM_COL32(255, 203, 92, 255);
constexpr ImU32 kPivotColor = IM_COL32(255, 90, 90, 255);
constexpr ImU32 kBorderColor = IM_COL32(82, 220, 210, 220);
constexpr ImU32 kOutlineColor = IM_COL32(92, 214, 255, 255);
constexpr ImU32 kPhysicsColor = IM_COL32(255, 116, 220, 255);
constexpr ImU32 kBoneColor = IM_COL32(126, 231, 160, 255);
constexpr ImU32 kSelectedBoneColor = IM_COL32(255, 226, 112, 255);
constexpr float kHandleRadius = 7.0F;

int alignmentIndex(const SpriteAlignment alignment) {
    return std::clamp(static_cast<int>(alignment), 0, 9);
}

std::array<const char*, 10> alignmentItems() {
    return {tr("center"),       tr("top-left"),     tr("top-center"),  tr("top-right"),
            tr("left-center"),  tr("right-center"), tr("bottom-left"), tr("bottom-center"),
            tr("bottom-right"), tr("custom")};
}

SpriteAlignment alignmentAt(const int index) {
    return static_cast<SpriteAlignment>(static_cast<std::uint8_t>(std::clamp(index, 0, 9)));
}

std::vector<std::uint8_t> checkerboard(std::uint32_t width, std::uint32_t height) {
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * height * 4U);
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const bool light = ((x / 4U) + (y / 4U)) % 2U == 0;
            const std::uint8_t value = light ? 196U : 150U;
            const std::size_t index = (static_cast<std::size_t>(y) * width + x) * 4U;
            pixels[index] = value;
            pixels[index + 1] = value;
            pixels[index + 2] = value;
            pixels[index + 3] = 255;
        }
    }
    return pixels;
}

std::string pathText(const std::filesystem::path& path) {
    const std::u8string utf8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
}

void copyText(char* destination, const std::size_t size, std::string_view text) {
    if (size == 0) {
        return;
    }
    const std::size_t count = std::min(size - 1U, text.size());
    std::memcpy(destination, text.data(), count);
    destination[count] = '\0';
}

hbn::Vec2 shapePointToTexture(const SpriteSheetEntry& entry, const hbn::Vec2 point) {
    return hbn::Vec2{entry.rect.x + point.x * entry.rect.z, entry.rect.y + point.y * entry.rect.w};
}

hbn::Vec2 textureToShapePoint(const SpriteSheetEntry& entry, const float x, const float y) {
    return hbn::Vec2{std::clamp((x - entry.rect.x) / std::max(1.0F, entry.rect.z), 0.0F, 1.0F),
                     std::clamp((y - entry.rect.y) / std::max(1.0F, entry.rect.w), 0.0F, 1.0F)};
}

int nearestShapePoint(const std::vector<hbn::Vec2>& points, const SpriteSheetEntry& entry,
                      const float mouseX, const float mouseY, const float canvasX,
                      const float canvasY, const float panX, const float panY, const float zoom) {
    int nearest = -1;
    float nearestDistance = 9.0F;
    for (std::size_t index = 0; index < points.size(); ++index) {
        const hbn::Vec2 texture = shapePointToTexture(entry, points[index]);
        const float screenX = canvasX + panX + texture.x * zoom;
        const float screenY = canvasY + panY + texture.y * zoom;
        const float distance = std::hypot(mouseX - screenX, mouseY - screenY);
        if (distance <= nearestDistance) {
            nearest = static_cast<int>(index);
            nearestDistance = distance;
        }
    }
    return nearest;
}

hbn::Vec2 rotateBoneOffset(const hbn::Vec2 value, const float degrees) {
    constexpr float kPi = 3.14159265358979323846F;
    const float radians = degrees * kPi / 180.0F;
    const float cosine = std::cos(radians);
    const float sine = std::sin(radians);
    return hbn::Vec2{value.x * cosine - value.y * sine, value.x * sine + value.y * cosine};
}

int nearestBoneHead(const SpriteSheetEntry& entry, const std::vector<hbn::Vec2>& heads,
                    const float mouseX, const float mouseY, const float canvasX,
                    const float canvasY, const float panX, const float panY, const float zoom) {
    int nearest = -1;
    float nearestDistance = 10.0F;
    for (std::size_t index = 0; index < heads.size(); ++index) {
        const float screenX = canvasX + panX + (entry.rect.x + heads[index].x) * zoom;
        const float screenY = canvasY + panY + (entry.rect.y + heads[index].y) * zoom;
        const float distance = std::hypot(mouseX - screenX, mouseY - screenY);
        if (distance <= nearestDistance) {
            nearest = static_cast<int>(index);
            nearestDistance = distance;
        }
    }
    return nearest;
}

} // namespace

bool EditorSpriteEditorWindow::openSheetFile(std::string_view path, std::string* error) {
    SpriteSheetDocument document;
    if (!loadSpriteSheetFile(path, document, error)) {
        return false;
    }
    const std::string source(path);
    if (!editor_.open(document, source, error)) {
        return false;
    }
    savePath_ = source;
    copyText(savePathBuffer_, sizeof(savePathBuffer_), source);
    textureLabel_ = editor_.document().texture;
    if (!editor_.document().sprites.empty()) {
        (void)editor_.select(editor_.document().sprites.front().id);
    }
    loadImageForDocument(path);
    uploadedPixels_.clear();
    uploadTexture();
    visible_ = true;
    requestFit();
    lastSelectedId_.clear();
    selectedBoneId_.clear();
    lastBoneId_.clear();
    setStatus("opened " + source);
    return true;
}

bool EditorSpriteEditorWindow::openTexture(std::string_view texturePath,
                                           std::string_view sourcePath, const std::uint32_t width,
                                           const std::uint32_t height, std::string* error) {
    SpriteSheetDocument document;
    document.texture = std::string(texturePath);
    document.textureWidth = width;
    document.textureHeight = height;
    if (!editor_.open(std::move(document), std::string(sourcePath), error)) {
        return false;
    }
    savePath_ = std::string(sourcePath);
    copyText(savePathBuffer_, sizeof(savePathBuffer_), savePath_);
    textureLabel_ = std::string(texturePath);
    loadImageForDocument(sourcePath);
    uploadedPixels_.clear();
    uploadTexture();
    visible_ = true;
    requestFit();
    lastSelectedId_.clear();
    selectedBoneId_.clear();
    lastBoneId_.clear();
    setStatus("texture ready: " + textureLabel_);
    return true;
}

bool EditorSpriteEditorWindow::openDemo() {
    SpriteSheetDocument document;
    document.texture = "demo_checker.png";
    document.textureWidth = 16;
    document.textureHeight = 16;
    document.pixelsPerUnit = 16.0F;
    if (!document.sliceGridByCellCount(4, 4, "tile", 0.0F, 0.0F, {}, true, nullptr)) {
        return false;
    }
    document.setAlignment("tile_5", SpriteAlignment::TopLeft);
    document.setBorder("tile_5", {1.0F, 1.0F, 1.0F, 1.0F});
    document.setOutline("tile_5", {{0.1F, 0.1F}, {0.9F, 0.1F}, {0.9F, 0.9F}, {0.1F, 0.9F}});
    document.setPhysicsShape("tile_5", {{0.2F, 0.2F}, {0.8F, 0.2F}, {0.8F, 0.8F}, {0.2F, 0.8F}});
    document.addSecondaryTexture({"_NormalMap", "demo_normal.png"});
    document.addSecondaryTexture({"_MaskTex", "demo_mask.png"});
    document.setAtlasSettings({64, 1});
    document.setBones("tile_5", {{"root", "Root", "", {2.0F, 2.0F}, 0.0F, 1.5F},
                                 {"tip", "Tip", "root", {1.5F, 0.0F}, 20.0F, 1.25F}});
    if (!editor_.open(std::move(document), "demo.spritesheet", nullptr)) {
        return false;
    }
    savePath_ = "demo.spritesheet";
    copyText(savePathBuffer_, sizeof(savePathBuffer_), savePath_);
    textureLabel_ = "demo_checker.png";
    if (!editor_.setTextureImage(16, 16, checkerboard(16, 16), nullptr)) {
        return false;
    }
    (void)editor_.rebuildAtlas(nullptr);
    (void)editor_.select("tile_5");
    uploadedPixels_.clear();
    uploadTexture();
    visible_ = true;
    requestFit();
    lastSelectedId_.clear();
    selectedBoneId_.clear();
    lastBoneId_.clear();
    setStatus("sprite editor demo: 4x4 grid");
    return true;
}

void EditorSpriteEditorWindow::setVisible(const bool visible) noexcept { visible_ = visible; }

bool EditorSpriteEditorWindow::visible() const noexcept { return visible_; }

EditorSpriteEditor& EditorSpriteEditorWindow::editor() noexcept { return editor_; }

const EditorSpriteEditor& EditorSpriteEditorWindow::editor() const noexcept { return editor_; }

void EditorSpriteEditorWindow::loadImageForDocument(std::string_view sourcePath) {
    const std::filesystem::path sheetPath{std::string(sourcePath)};
    const std::filesystem::path texturePath(editor_.document().texture);
    std::vector<std::filesystem::path> candidates;
    if (texturePath.is_absolute()) {
        candidates.push_back(texturePath);
    } else {
        if (!sheetPath.parent_path().empty()) {
            candidates.push_back(sheetPath.parent_path() / texturePath);
            candidates.push_back(sheetPath.parent_path().parent_path() / texturePath);
        }
        candidates.push_back(std::filesystem::current_path() / texturePath);
        candidates.push_back(texturePath);
    }
    for (const std::filesystem::path& candidate : candidates) {
        std::error_code fsError;
        if (!std::filesystem::is_regular_file(candidate, fsError)) {
            continue;
        }
        hbg::asset::ImageAsset image;
        std::string decodeError;
        if (!hbg::asset::TextureLoader::loadFromFile(candidate, image, &decodeError)) {
            continue;
        }
        if (image.width == 0 || image.height == 0 || image.pixels.empty()) {
            continue;
        }
        if (editor_.setTextureImage(image.width, image.height, std::move(image.pixels),
                                    &decodeError)) {
            textureLabel_ = pathText(candidate);
            return;
        }
    }

    std::uint32_t width = editor_.document().textureWidth;
    std::uint32_t height = editor_.document().textureHeight;
    if (width == 0) {
        for (const SpriteSheetEntry& entry : editor_.document().sprites) {
            width =
                std::max(width, static_cast<std::uint32_t>(std::ceil(entry.rect.x + entry.rect.z)));
            height = std::max(height,
                              static_cast<std::uint32_t>(std::ceil(entry.rect.y + entry.rect.w)));
        }
    }
    if (width == 0) {
        width = 64;
    }
    if (height == 0) {
        height = 64;
    }
    editor_.setTextureImage(width, height, checkerboard(width, height), nullptr);
    textureLabel_ = "checkerboard (texture unavailable)";
}

void EditorSpriteEditorWindow::uploadTexture() {
    if (ImGui::GetCurrentContext() == nullptr) {
        return;
    }
    const std::vector<std::uint8_t>& pixels = editor_.texturePixels();
    if (pixels.empty() || editor_.textureWidth() == 0 || editor_.textureHeight() == 0) {
        return;
    }
    const std::uint32_t width = editor_.textureWidth();
    const std::uint32_t height = editor_.textureHeight();
    if (imageData_ == nullptr || width != uploadedWidth_ || height != uploadedHeight_) {
        auto* data = IM_NEW(ImTextureData)();
        data->Create(ImTextureFormat_RGBA32, static_cast<int>(width), static_cast<int>(height));
        std::memcpy(data->Pixels, pixels.data(), pixels.size());
        ImGui::RegisterUserTexture(data);
        imageData_ = data;
    } else if (pixels != uploadedPixels_) {
        std::memcpy(imageData_->Pixels, pixels.data(), pixels.size());
        if (imageData_->Status == ImTextureStatus_OK) {
            ImTextureRect update{};
            update.x = 0;
            update.y = 0;
            update.w = static_cast<unsigned short>(width);
            update.h = static_cast<unsigned short>(height);
            imageData_->Updates.push_back(update);
            imageData_->UpdateRect = update;
            imageData_->SetStatus(ImTextureStatus_WantUpdates);
        }
    }
    uploadedPixels_ = pixels;
    uploadedWidth_ = width;
    uploadedHeight_ = height;
}

void EditorSpriteEditorWindow::syncNameBuffer() {
    const SpriteSheetEntry* selected = editor_.selected();
    if (selected == nullptr) {
        nameBuffer_[0] = '\0';
        lastSelectedId_.clear();
        return;
    }
    if (ImGui::GetActiveID() == 0U &&
        (selected->id != lastSelectedId_ || selected->name != nameBuffer_)) {
        copyText(nameBuffer_, sizeof(nameBuffer_), selected->name);
        lastSelectedId_ = selected->id;
    }
}

void EditorSpriteEditorWindow::draw() {
    if (!visible_) {
        return;
    }
    syncNameBuffer();
    ImGui::SetNextWindowSize(ImVec2(980.0F, 720.0F), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(trId("Sprite Editor", "Sprite Editor").c_str(), &visible_)) {
        ImGui::End();
        return;
    }
    if (!editor_.isOpen()) {
        ImGui::TextUnformatted(tr("No sprite sheet is open."));
        if (ImGui::Button(tr("Load demo 4x4"))) {
            openDemo();
        }
        ImGui::End();
        return;
    }

    uploadTexture();
    drawToolbar();
    ImGui::Separator();

    ImGui::BeginChild("##sprite-list-column", ImVec2(225.0F, 250.0F), ImGuiChildFlags_Borders);
    drawSpriteList();
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("##sprite-canvas-column", ImVec2(0.0F, 250.0F), ImGuiChildFlags_Borders,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    drawCanvas();
    ImGui::EndChild();
    ImGui::BeginChild("##sprite-properties", ImVec2(0.0F, 0.0F), ImGuiChildFlags_Borders);
    drawProperties();
    ImGui::EndChild();

    if (!status_.empty()) {
        ImGui::TextDisabled("%s", tr(status_.c_str()));
    }
    if (!editor_.error().empty()) {
        ImGui::TextColored(ImVec4(1.0F, 0.45F, 0.35F, 1.0F), "%s", tr(editor_.error().c_str()));
    }
    ImGui::End();
}

void EditorSpriteEditorWindow::drawToolbar() {
    const bool dirty = editor_.dirty();
    if (ImGui::Button(tr("Apply"))) {
        if (editor_.apply()) {
            setStatus("applied");
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Revert"))) {
        std::string error;
        if (editor_.revert(&error)) {
            setStatus("reverted");
        } else {
            setError(error);
        }
    }
    ImGui::SameLine();
    if (dirty) {
        ImGui::TextColored(ImVec4(1.0F, 0.78F, 0.25F, 1.0F), tr("modified"));
    } else {
        ImGui::TextDisabled(tr("saved"));
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(300.0F);
    ImGui::InputText("##save-path", savePathBuffer_, sizeof(savePathBuffer_));
    ImGui::SameLine();
    if (ImGui::Button(tr("Save"))) {
        std::string error;
        if (savePathBuffer_[0] == '\0') {
            setError("save path is empty");
        } else if (editor_.saveFile(savePathBuffer_, true, &error)) {
            savePath_ = savePathBuffer_;
            setStatus("saved " + savePath_);
        } else {
            setError(error);
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Undo")) && editor_.undo()) {
        setStatus("undo");
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Redo")) && editor_.redo()) {
        setStatus("redo");
    }
    ImGui::SameLine();
    ImGui::Checkbox(tr("Grid"), &showGrid_);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(155.0F);
    const char* tools[] = {tr("Select"), tr("Create rect"), tr("Outline polygon"),
                           tr("Physics polygon"), tr("Bone"), tr("Skin weight")};
    ImGui::Combo("##tool", &tool_, tools, static_cast<int>(std::size(tools)));
    ImGui::SameLine();
    if (ImGui::Button(tr("Fit"))) {
        requestFit();
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("1:1"))) {
        zoom_ = 1.0F;
        panX_ = 0.0F;
        panY_ = 0.0F;
    }
    ImGui::SameLine();
    ImGui::TextDisabled(tr("texture: %s"), textureLabel_.c_str());
}

void EditorSpriteEditorWindow::drawSpriteList() {
    if (ImGui::Button(tr("Add rect"))) {
        const float width = static_cast<float>(documentWidth());
        const float height = static_cast<float>(documentHeight());
        const float cell = std::min(16.0F, std::min(width, height));
        std::string error;
        if (!editor_.addRect({0.0F, 0.0F, cell, cell}, {}, &error)) {
            setError(error);
        } else {
            requestFit();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Copy"))) {
        std::string error;
        if (!editor_.duplicateSelected(&error)) {
            setError(error);
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Delete"))) {
        std::string error;
        if (!editor_.deleteSelected(&error)) {
            setError(error);
        }
    }
    ImGui::Separator();
    ImGui::BeginChild("##sprite-list", ImVec2(0.0F, 0.0F));
    for (const SpriteSheetEntry& entry : editor_.document().sprites) {
        ImGui::PushID(entry.id.c_str());
        const std::string label = entry.name + "  (" + entry.id + ")";
        if (ImGui::Selectable(label.c_str(), entry.id == editor_.selectedId())) {
            editor_.select(entry.id);
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
}

void EditorSpriteEditorWindow::drawCanvas() {
    const std::uint32_t textureWidth = documentWidth();
    const std::uint32_t textureHeight = documentHeight();
    ImVec2 size = ImGui::GetContentRegionAvail();
    if (size.x < 32.0F || size.y < 32.0F) {
        return;
    }
    ImGui::InvisibleButton("##sprite-canvas", size,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle |
                               ImGuiButtonFlags_MouseButtonRight);
    const ImVec2 canvasMin = ImGui::GetItemRectMin();
    const ImVec2 canvasMax = ImGui::GetItemRectMax();
    canvasMinX_ = canvasMin.x;
    canvasMinY_ = canvasMin.y;
    canvasMaxX_ = canvasMax.x;
    canvasMaxY_ = canvasMax.y;

    if (fitRequested_) {
        const float fitX = (size.x - 24.0F) / static_cast<float>(textureWidth);
        const float fitY = (size.y - 24.0F) / static_cast<float>(textureHeight);
        zoom_ = std::clamp(std::min(fitX, fitY), 0.05F, 64.0F);
        panX_ = (size.x - static_cast<float>(textureWidth) * zoom_) * 0.5F;
        panY_ = (size.y - static_cast<float>(textureHeight) * zoom_) * 0.5F;
        fitRequested_ = false;
    }

    const bool hovered = ImGui::IsItemHovered();
    ImGuiIO& io = ImGui::GetIO();
    if (hovered && io.MouseWheel != 0.0F) {
        const float oldZoom = zoom_;
        zoom_ = std::clamp(zoom_ * std::pow(1.15F, io.MouseWheel), 0.05F, 64.0F);
        const float scale = zoom_ / oldZoom;
        const ImVec2 mouse = io.MousePos;
        panX_ = mouse.x - canvasMin.x - (mouse.x - canvasMin.x - panX_) * scale;
        panY_ = mouse.y - canvasMin.y - (mouse.y - canvasMin.y - panY_) * scale;
    }
    if (hovered && ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
        panX_ += io.MouseDelta.x;
        panY_ += io.MouseDelta.y;
    }

    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(canvasMin, canvasMax, kCanvasBackground);
    draw->PushClipRect(canvasMin, canvasMax, true);

    const ImVec2 imageMin(canvasMin.x + panX_, canvasMin.y + panY_);
    const ImVec2 imageMax(imageMin.x + static_cast<float>(textureWidth) * zoom_,
                          imageMin.y + static_cast<float>(textureHeight) * zoom_);
    const float checkerSize = std::max(4.0F, zoom_ * 4.0F);
    for (float y = imageMin.y; y < imageMax.y; y += checkerSize) {
        for (float x = imageMin.x; x < imageMax.x; x += checkerSize) {
            const int column = static_cast<int>((x - imageMin.x) / checkerSize);
            const int row = static_cast<int>((y - imageMin.y) / checkerSize);
            const ImU32 color = ((column + row) & 1) == 0 ? kCheckerLight : kCheckerDark;
            draw->AddRectFilled(ImVec2(x, y),
                                ImVec2(std::min(x + checkerSize, imageMax.x),
                                       std::min(y + checkerSize, imageMax.y)),
                                color);
        }
    }
    if (imageData_ != nullptr) {
        draw->AddImage(imageData_->GetTexRef(), imageMin, imageMax);
    }
    draw->AddRect(imageMin, imageMax, IM_COL32(120, 126, 136, 255));

    if (showGrid_ && zoom_ * std::max(1.0F, gridStep_) >= 4.0F) {
        for (float x = gridStep_; x < static_cast<float>(textureWidth); x += gridStep_) {
            const float screenX = imageMin.x + x * zoom_;
            draw->AddLine(ImVec2(screenX, imageMin.y), ImVec2(screenX, imageMax.y),
                          IM_COL32(255, 255, 255, 28));
        }
        for (float y = gridStep_; y < static_cast<float>(textureHeight); y += gridStep_) {
            const float screenY = imageMin.y + y * zoom_;
            draw->AddLine(ImVec2(imageMin.x, screenY), ImVec2(imageMax.x, screenY),
                          IM_COL32(255, 255, 255, 28));
        }
    }

    float mouseTextureX = 0.0F;
    float mouseTextureY = 0.0F;
    const bool hasMouse =
        hovered && screenToTexture(io.MousePos.x, io.MousePos.y, mouseTextureX, mouseTextureY);

    const SpriteSheetEntry* selected = editor_.selected();
    if (hasMouse && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && tool_ == 0) {
        dragMode_ = DragMode::None;
        dragHandle_ = -1;
        if (selected != nullptr) {
            const ImVec2 min(canvasMin.x + panX_ + selected->rect.x * zoom_,
                             canvasMin.y + panY_ + selected->rect.y * zoom_);
            const ImVec2 max(min.x + selected->rect.z * zoom_, min.y + selected->rect.w * zoom_);
            const float pivotX = min.x + selected->pivot.x * (max.x - min.x);
            const float pivotY = max.y - selected->pivot.y * (max.y - min.y);
            if (std::hypot(io.MousePos.x - pivotX, io.MousePos.y - pivotY) <= 9.0F) {
                dragMode_ = DragMode::Pivot;
            } else {
                const ImVec2 handles[8] = {ImVec2(min.x, min.y),
                                           ImVec2((min.x + max.x) * 0.5F, min.y),
                                           ImVec2(max.x, min.y),
                                           ImVec2(min.x, (min.y + max.y) * 0.5F),
                                           ImVec2(max.x, (min.y + max.y) * 0.5F),
                                           ImVec2(min.x, max.y),
                                           ImVec2((min.x + max.x) * 0.5F, max.y),
                                           ImVec2(max.x, max.y)};
                for (int index = 0; index < 8; ++index) {
                    if (std::hypot(io.MousePos.x - handles[index].x,
                                   io.MousePos.y - handles[index].y) <= kHandleRadius) {
                        dragMode_ = DragMode::Resize;
                        dragHandle_ = index;
                        break;
                    }
                }
                if (dragMode_ == DragMode::None && io.MousePos.x >= min.x &&
                    io.MousePos.x <= max.x && io.MousePos.y >= min.y && io.MousePos.y <= max.y) {
                    dragMode_ = DragMode::Move;
                }
            }
            if (dragMode_ != DragMode::None) {
                dragStartRect_ = selected->rect;
                dragStartX_ = mouseTextureX;
                dragStartY_ = mouseTextureY;
                editor_.beginGesture();
            }
        }
        if (dragMode_ == DragMode::None) {
            const auto found =
                std::find_if(editor_.document().sprites.rbegin(), editor_.document().sprites.rend(),
                             [&](const SpriteSheetEntry& entry) {
                                 return mouseTextureX >= entry.rect.x &&
                                        mouseTextureX <= entry.rect.x + entry.rect.z &&
                                        mouseTextureY >= entry.rect.y &&
                                        mouseTextureY <= entry.rect.y + entry.rect.w;
                             });
            if (found != editor_.document().sprites.rend()) {
                editor_.select(found->id);
                dragMode_ = DragMode::Move;
                dragStartRect_ = found->rect;
                dragStartX_ = mouseTextureX;
                dragStartY_ = mouseTextureY;
                editor_.beginGesture();
            } else {
                editor_.clearSelection();
            }
        }
    }
    if (hasMouse && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && tool_ == 1) {
        dragMode_ = DragMode::Create;
        createStartX_ = mouseTextureX;
        createStartY_ = mouseTextureY;
        createCurrentX_ = mouseTextureX;
        createCurrentY_ = mouseTextureY;
    }
    if (hasMouse && (tool_ == 2 || tool_ == 3) && selected != nullptr) {
        const std::vector<hbn::Vec2>& points =
            tool_ == 2 ? selected->outline : selected->physicsShape;
        const int nearest = nearestShapePoint(points, *selected, io.MousePos.x, io.MousePos.y,
                                              canvasMin.x, canvasMin.y, panX_, panY_, zoom_);
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            if (nearest >= 0) {
                dragMode_ = tool_ == 2 ? DragMode::OutlineVertex : DragMode::PhysicsVertex;
                dragHandle_ = nearest;
                editor_.beginGesture();
            } else if (mouseTextureX >= selected->rect.x &&
                       mouseTextureX <= selected->rect.x + selected->rect.z &&
                       mouseTextureY >= selected->rect.y &&
                       mouseTextureY <= selected->rect.y + selected->rect.w) {
                const hbn::Vec2 point =
                    textureToShapePoint(*selected, mouseTextureX, mouseTextureY);
                std::string error;
                const bool added = tool_ == 2 ? editor_.addSelectedOutlinePoint(point, &error)
                                              : editor_.addSelectedPhysicsPoint(point, &error);
                if (!added) {
                    setError(error);
                }
            }
        } else if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && nearest >= 0) {
            std::string error;
            const bool deleted =
                tool_ == 2
                    ? editor_.deleteSelectedOutlinePoint(static_cast<std::size_t>(nearest), &error)
                    : editor_.deleteSelectedPhysicsPoint(static_cast<std::size_t>(nearest), &error);
            if (!deleted) {
                setError(error);
            }
        }
    }

    if (hasMouse && tool_ == 4 && selected != nullptr) {
        std::vector<hbn::Vec2> boneHeads;
        std::vector<SpriteBonePose> bonePoses;
        if (computeSpriteBonePoses(*selected, bonePoses)) {
            boneHeads.reserve(bonePoses.size());
            for (const SpriteBonePose& pose : bonePoses) {
                boneHeads.push_back(pose.head);
            }
        }
        const int nearest = nearestBoneHead(*selected, boneHeads, io.MousePos.x, io.MousePos.y,
                                            canvasMin.x, canvasMin.y, panX_, panY_, zoom_);
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            if (nearest >= 0) {
                selectedBoneId_ = selected->bones[static_cast<std::size_t>(nearest)].id;
                dragMode_ = DragMode::BoneHead;
                dragHandle_ = nearest;
                editor_.beginGesture();
            } else if (mouseTextureX >= selected->rect.x &&
                       mouseTextureX <= selected->rect.x + selected->rect.z &&
                       mouseTextureY >= selected->rect.y &&
                       mouseTextureY <= selected->rect.y + selected->rect.w) {
                SpriteBone bone;
                int suffix = static_cast<int>(selected->bones.size()) + 1;
                bone.name = "Bone " + std::to_string(suffix);
                while (std::any_of(
                    selected->bones.begin(), selected->bones.end(),
                    [&](const SpriteBone& candidate) { return candidate.name == bone.name; })) {
                    bone.name = "Bone " + std::to_string(++suffix);
                }
                bone.position = {mouseTextureX - selected->rect.x,
                                 mouseTextureY - selected->rect.y};
                bone.length = std::max(1.0F, std::min(selected->rect.z, selected->rect.w) * 0.25F);
                std::string error;
                if (!editor_.addSelectedBone(std::move(bone), &error)) {
                    setError(error);
                } else {
                    selectedBoneId_ = selected->bones.back().id;
                    lastBoneId_.clear();
                    setStatus("bone added");
                }
            }
        } else if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && nearest >= 0) {
            const std::string boneId = selected->bones[static_cast<std::size_t>(nearest)].id;
            std::string error;
            if (!editor_.removeSelectedBone(boneId, &error)) {
                setError(error);
            } else {
                if (selectedBoneId_ == boneId) {
                    selectedBoneId_.clear();
                }
                setStatus("bone removed");
            }
        }
    }

    if (hasMouse && tool_ == 5 && selected != nullptr && !selected->skin.empty()) {
        if (selectedBoneId_.empty() && !selected->bones.empty()) {
            selectedBoneId_ = selected->bones.front().id;
        }
        const auto paintWeight = [&]() {
            std::string error;
            if (!editor_.paintSelectedSkinWeight(
                    {mouseTextureX, mouseTextureY}, selectedBoneId_, skinBrushWeight_,
                    skinBrushRadius_, &error)) {
                setError(error);
            }
        };
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !selectedBoneId_.empty()) {
            dragMode_ = DragMode::SkinWeight;
            editor_.beginGesture();
            paintWeight();
        } else if (dragMode_ == DragMode::SkinWeight &&
                   ImGui::IsMouseDown(ImGuiMouseButton_Left) && !selectedBoneId_.empty()) {
            paintWeight();
        }
    }

    if (dragMode_ == DragMode::BoneHead && hasMouse && selected != nullptr && dragHandle_ >= 0 &&
        static_cast<std::size_t>(dragHandle_) < selected->bones.size()) {
        std::vector<SpriteBonePose> bonePoses;
        if (computeSpriteBonePoses(*selected, bonePoses)) {
            SpriteBone bone = selected->bones[static_cast<std::size_t>(dragHandle_)];
            hbn::Vec2 local{mouseTextureX - selected->rect.x, mouseTextureY - selected->rect.y};
            if (!bone.parentId.empty()) {
                const auto parent = std::find_if(
                    selected->bones.begin(), selected->bones.end(),
                    [&](const SpriteBone& candidate) { return candidate.id == bone.parentId; });
                if (parent != selected->bones.end()) {
                    const std::size_t parentIndex =
                        static_cast<std::size_t>(std::distance(selected->bones.begin(), parent));
                    const SpriteBonePose& parentPose = bonePoses[parentIndex];
                    local =
                        rotateBoneOffset({local.x - parentPose.head.x, local.y - parentPose.head.y},
                                         -parentPose.rotation);
                }
            }
            bone.position = local;
            std::string error;
            if (!editor_.updateSelectedBone(bone.id, std::move(bone), &error)) {
                setError(error);
            }
        }
    } else if (dragMode_ == DragMode::Move && hasMouse) {
        const float deltaX = mouseTextureX - dragStartX_;
        const float deltaY = mouseTextureY - dragStartY_;
        hbn::Vec4 rect = dragStartRect_;
        rect.x = std::clamp(rect.x + deltaX, 0.0F, static_cast<float>(textureWidth) - rect.z);
        rect.y = std::clamp(rect.y + deltaY, 0.0F, static_cast<float>(textureHeight) - rect.w);
        std::string error;
        if (!editor_.setSelectedRect(rect, &error)) {
            setError(error);
        }
    } else if (dragMode_ == DragMode::Resize && hasMouse && selected != nullptr) {
        hbn::Vec4 rect = dragStartRect_;
        const float deltaX = mouseTextureX - dragStartX_;
        const float deltaY = mouseTextureY - dragStartY_;
        const bool left = dragHandle_ == 0 || dragHandle_ == 3 || dragHandle_ == 5;
        const bool right = dragHandle_ == 2 || dragHandle_ == 4 || dragHandle_ == 7;
        const bool top = dragHandle_ == 0 || dragHandle_ == 1 || dragHandle_ == 2;
        const bool bottom = dragHandle_ == 5 || dragHandle_ == 6 || dragHandle_ == 7;
        if (left) {
            rect.x = std::clamp(dragStartRect_.x + deltaX, 0.0F,
                                dragStartRect_.x + dragStartRect_.z - 1.0F);
            rect.z = dragStartRect_.x + dragStartRect_.z - rect.x;
        } else if (right) {
            rect.z = std::clamp(dragStartRect_.z + deltaX, 1.0F,
                                static_cast<float>(textureWidth) - rect.x);
        }
        if (top) {
            rect.y = std::clamp(dragStartRect_.y + deltaY, 0.0F,
                                dragStartRect_.y + dragStartRect_.w - 1.0F);
            rect.w = dragStartRect_.y + dragStartRect_.w - rect.y;
        } else if (bottom) {
            rect.w = std::clamp(dragStartRect_.w + deltaY, 1.0F,
                                static_cast<float>(textureHeight) - rect.y);
        }
        std::string error;
        if (!editor_.setSelectedRect(rect, &error)) {
            setError(error);
        }
    } else if (dragMode_ == DragMode::Pivot && hasMouse && selected != nullptr) {
        const float normalizedX =
            (mouseTextureX - selected->rect.x) / std::max(1.0F, selected->rect.z);
        const float normalizedY =
            1.0F - (mouseTextureY - selected->rect.y) / std::max(1.0F, selected->rect.w);
        std::string error;
        if (!editor_.setSelectedPivot(
                {std::clamp(normalizedX, 0.0F, 1.0F), std::clamp(normalizedY, 0.0F, 1.0F)},
                &error)) {
            setError(error);
        }
    } else if ((dragMode_ == DragMode::OutlineVertex || dragMode_ == DragMode::PhysicsVertex) &&
               hasMouse && selected != nullptr) {
        const hbn::Vec2 point = textureToShapePoint(*selected, mouseTextureX, mouseTextureY);
        std::string error;
        const bool moved = dragMode_ == DragMode::OutlineVertex
                               ? editor_.moveSelectedOutlinePoint(
                                     static_cast<std::size_t>(dragHandle_), point, &error)
                               : editor_.moveSelectedPhysicsPoint(
                                     static_cast<std::size_t>(dragHandle_), point, &error);
        if (!moved) {
            setError(error);
        }
    } else if (dragMode_ == DragMode::Create && hasMouse) {
        createCurrentX_ = mouseTextureX;
        createCurrentY_ = mouseTextureY;
    }

    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        if (dragMode_ == DragMode::Create) {
            const float minX = std::min(createStartX_, createCurrentX_);
            const float minY = std::min(createStartY_, createCurrentY_);
            const float maxX = std::max(createStartX_, createCurrentX_);
            const float maxY = std::max(createStartY_, createCurrentY_);
            if (maxX - minX >= 1.0F && maxY - minY >= 1.0F) {
                std::string error;
                if (!editor_.addRect({minX, minY, maxX - minX, maxY - minY}, {}, &error)) {
                    setError(error);
                }
            }
        } else if (dragMode_ != DragMode::None) {
            editor_.endGesture();
        }
        dragMode_ = DragMode::None;
        dragHandle_ = -1;
    }

    for (const SpriteSheetEntry& entry : editor_.document().sprites) {
        const ImVec2 min(canvasMin.x + panX_ + entry.rect.x * zoom_,
                         canvasMin.y + panY_ + entry.rect.y * zoom_);
        const ImVec2 max(min.x + entry.rect.z * zoom_, min.y + entry.rect.w * zoom_);
        const bool isSelected = entry.id == editor_.selectedId();
        draw->AddRectFilled(min, max, isSelected ? kSelectedFill : kSpriteFill);
        draw->AddRect(min, max, isSelected ? kSelectedOutline : kSpriteOutline, 0.0F, 0,
                      isSelected ? 2.0F : 1.0F);
        const float borderLeft = min.x + entry.border.x * zoom_;
        const float borderRight = max.x - entry.border.z * zoom_;
        const float borderTop = min.y + entry.border.w * zoom_;
        const float borderBottom = max.y - entry.border.y * zoom_;
        if (entry.border.x > 0.0F) {
            draw->AddLine(ImVec2(borderLeft, min.y), ImVec2(borderLeft, max.y), kBorderColor);
        }
        if (entry.border.z > 0.0F) {
            draw->AddLine(ImVec2(borderRight, min.y), ImVec2(borderRight, max.y), kBorderColor);
        }
        if (entry.border.w > 0.0F) {
            draw->AddLine(ImVec2(min.x, borderTop), ImVec2(max.x, borderTop), kBorderColor);
        }
        if (entry.border.y > 0.0F) {
            draw->AddLine(ImVec2(min.x, borderBottom), ImVec2(max.x, borderBottom), kBorderColor);
        }
        if (isSelected) {
            const ImVec2 pivot(min.x + entry.pivot.x * (max.x - min.x),
                               max.y - entry.pivot.y * (max.y - min.y));
            draw->AddCircleFilled(pivot, 4.0F, kPivotColor);
            draw->AddCircle(pivot, 8.0F, kPivotColor);
            const ImVec2 handles[8] = {ImVec2(min.x, min.y),
                                       ImVec2((min.x + max.x) * 0.5F, min.y),
                                       ImVec2(max.x, min.y),
                                       ImVec2(min.x, (min.y + max.y) * 0.5F),
                                       ImVec2(max.x, (min.y + max.y) * 0.5F),
                                       ImVec2(min.x, max.y),
                                       ImVec2((min.x + max.x) * 0.5F, max.y),
                                       ImVec2(max.x, max.y)};
            for (const ImVec2& handle : handles) {
                draw->AddRectFilled(ImVec2(handle.x - 3.0F, handle.y - 3.0F),
                                    ImVec2(handle.x + 3.0F, handle.y + 3.0F), kSelectedOutline);
            }
        }
    }
    if (selected != nullptr) {
        const auto drawShape = [&](const std::vector<hbn::Vec2>& points, const ImU32 color) {
            if (points.empty()) {
                return;
            }
            ImVec2 previous{};
            for (std::size_t index = 0; index < points.size(); ++index) {
                const hbn::Vec2 texture = shapePointToTexture(*selected, points[index]);
                const ImVec2 current(canvasMin.x + panX_ + texture.x * zoom_,
                                     canvasMin.y + panY_ + texture.y * zoom_);
                if (index != 0U) {
                    draw->AddLine(previous, current, color, 2.0F);
                }
                previous = current;
            }
            if (points.size() >= 2U) {
                const hbn::Vec2 texture = shapePointToTexture(*selected, points.front());
                draw->AddLine(previous,
                              ImVec2(canvasMin.x + panX_ + texture.x * zoom_,
                                     canvasMin.y + panY_ + texture.y * zoom_),
                              color, 2.0F);
            }
            for (const hbn::Vec2& point : points) {
                const hbn::Vec2 texture = shapePointToTexture(*selected, point);
                const ImVec2 screen(canvasMin.x + panX_ + texture.x * zoom_,
                                    canvasMin.y + panY_ + texture.y * zoom_);
                draw->AddCircleFilled(screen, 4.0F, color);
                draw->AddCircle(screen, 7.0F, color);
            }
        };
        drawShape(selected->outline, kOutlineColor);
        if (selected->physicsShapes.empty()) {
            drawShape(selected->physicsShape, kPhysicsColor);
        } else {
            for (const std::vector<hbn::Vec2>& shape : selected->physicsShapes) {
                drawShape(shape, kPhysicsColor);
            }
        }

        if ((showSkinHeatmap_ || tool_ == 5) && !selected->skin.empty()) {
            const std::uint32_t columns = selected->skin.columns;
            const std::uint32_t rows = selected->skin.rows;
            const auto averageColor = [&](const std::size_t first, const std::size_t second,
                                          const std::size_t third, const std::size_t fourth) {
                const hbn::Vec4 a = spriteSkinHeatmapColor(*selected,
                                                           selected->skin.vertices[first]);
                const hbn::Vec4 b = spriteSkinHeatmapColor(*selected,
                                                           selected->skin.vertices[second]);
                const hbn::Vec4 c = spriteSkinHeatmapColor(*selected,
                                                           selected->skin.vertices[third]);
                const hbn::Vec4 d = spriteSkinHeatmapColor(*selected,
                                                           selected->skin.vertices[fourth]);
                return ImVec4((a.x + b.x + c.x + d.x) * 0.25F,
                              (a.y + b.y + c.y + d.y) * 0.25F,
                              (a.z + b.z + c.z + d.z) * 0.25F, 1.0F);
            };
            for (std::uint32_t row = 0; row < rows; ++row) {
                for (std::uint32_t column = 0; column < columns; ++column) {
                    const std::size_t topLeft =
                        static_cast<std::size_t>(row) * (columns + 1U) + column;
                    const ImVec4 color =
                        averageColor(topLeft, topLeft + 1U,
                                     topLeft + columns + 2U, topLeft + columns + 1U);
                    const float x0 = selected->rect.x +
                                     selected->rect.z * static_cast<float>(column) /
                                         static_cast<float>(columns);
                    const float y0 = selected->rect.y +
                                     selected->rect.w * static_cast<float>(row) /
                                         static_cast<float>(rows);
                    const float x1 = selected->rect.x +
                                     selected->rect.z * static_cast<float>(column + 1U) /
                                         static_cast<float>(columns);
                    const float y1 = selected->rect.y +
                                     selected->rect.w * static_cast<float>(row + 1U) /
                                         static_cast<float>(rows);
                    const ImVec2 min(canvasMin.x + panX_ + x0 * zoom_,
                                     canvasMin.y + panY_ + y0 * zoom_);
                    const ImVec2 max(canvasMin.x + panX_ + x1 * zoom_,
                                     canvasMin.y + panY_ + y1 * zoom_);
                    draw->AddRectFilled(min, max, ImGui::ColorConvertFloat4ToU32(
                                                     ImVec4(color.x, color.y, color.z, 0.35F)));
                    draw->AddRect(min, max, IM_COL32(0, 0, 0, 55));
                }
            }
        }

        std::vector<SpriteBonePose> bonePoses;
        if (computeSpriteBonePoses(*selected, bonePoses)) {
            for (std::size_t index = 0; index < bonePoses.size(); ++index) {
                const SpriteBonePose& pose = bonePoses[index];
                const ImVec2 head(canvasMin.x + panX_ + (selected->rect.x + pose.head.x) * zoom_,
                                  canvasMin.y + panY_ + (selected->rect.y + pose.head.y) * zoom_);
                const ImVec2 tail(canvasMin.x + panX_ + (selected->rect.x + pose.tail.x) * zoom_,
                                  canvasMin.y + panY_ + (selected->rect.y + pose.tail.y) * zoom_);
                const bool selectedBone = selected->bones[index].id == selectedBoneId_;
                const ImU32 color = selectedBone ? kSelectedBoneColor : kBoneColor;
                draw->AddLine(head, tail, color, selectedBone ? 3.0F : 2.0F);
                draw->AddCircleFilled(head, 4.0F, color);
                draw->AddCircle(head, 7.0F, color);
                draw->AddCircleFilled(tail, 2.5F, color);
            }
        }
    }
    if (dragMode_ == DragMode::Create) {
        const ImVec2 min(canvasMin.x + panX_ + std::min(createStartX_, createCurrentX_) * zoom_,
                         canvasMin.y + panY_ + std::min(createStartY_, createCurrentY_) * zoom_);
        const ImVec2 max(canvasMin.x + panX_ + std::max(createStartX_, createCurrentX_) * zoom_,
                         canvasMin.y + panY_ + std::max(createStartY_, createCurrentY_) * zoom_);
        draw->AddRect(min, max, kSelectedOutline, 0.0F, 0, 2.0F);
    }
    if (tool_ == 5 && hovered && selected != nullptr && !selected->skin.empty()) {
        draw->AddCircle(ImVec2(io.MousePos.x, io.MousePos.y), skinBrushRadius_ * zoom_,
                        kSelectedBoneColor, 32, 2.0F);
    }
    draw->PopClipRect();
}

void EditorSpriteEditorWindow::drawProperties() {
    const SpriteSheetEntry* selected = editor_.selected();
    if (selected == nullptr) {
        ImGui::TextUnformatted(tr("Select a sprite to edit its properties."));
    } else {
        ImGui::Text(tr("id: %s"), selected->id.c_str());
        ImGui::SameLine();
        ImGui::TextDisabled(tr("texture: %s  %.2f ppu"), textureLabel_.c_str(),
                            editor_.document().pixelsPerUnit);
        ImGui::SetNextItemWidth(260.0F);
        if (ImGui::InputText(tr("Name"), nameBuffer_, sizeof(nameBuffer_))) {
            if (nameBuffer_[0] == '\0') {
                setError("sprite name must not be empty");
            }
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            std::string error;
            if (!editor_.renameSelected(nameBuffer_, &error)) {
                setError(error);
            }
        }

        float rect[4] = {selected->rect.x, selected->rect.y, selected->rect.z, selected->rect.w};
        ImGui::SetNextItemWidth(300.0F);
        if (ImGui::DragFloat4(tr("Rect"), rect, 0.1F, 0.0F, 0.0F, "%.2f")) {
            std::string error;
            if (!editor_.setSelectedRect({rect[0], rect[1], rect[2], rect[3]}, &error)) {
                setError(error);
            }
        }
        float pivot[2] = {selected->pivot.x, selected->pivot.y};
        ImGui::SetNextItemWidth(180.0F);
        if (ImGui::DragFloat2(tr("Pivot"), pivot, 0.01F, 0.0F, 1.0F, "%.3f")) {
            std::string error;
            if (!editor_.setSelectedPivot({pivot[0], pivot[1]}, &error)) {
                setError(error);
            }
        }
        ImGui::SameLine();
        int alignment = alignmentIndex(selected->alignment);
        ImGui::SetNextItemWidth(135.0F);
        const std::array<const char*, 10> alignments = alignmentItems();
        if (ImGui::Combo(tr("Alignment"), &alignment, alignments.data(),
                         static_cast<int>(alignments.size()))) {
            std::string error;
            if (!editor_.setSelectedAlignment(alignmentAt(alignment), &error)) {
                setError(error);
            }
        }
        float border[4] = {selected->border.x, selected->border.y, selected->border.z,
                           selected->border.w};
        ImGui::SetNextItemWidth(300.0F);
        if (ImGui::DragFloat4(tr("Border L/B/R/T"), border, 0.1F, 0.0F, 0.0F, "%.2f")) {
            std::string error;
            if (!editor_.setSelectedBorder({border[0], border[1], border[2], border[3]}, &error)) {
                setError(error);
            }
        }

        ImGui::Separator();
        ImGui::SetNextItemWidth(120.0F);
        ImGui::SliderInt(tr("Alpha cutoff"), &alphaThreshold_, 0, 255);
        ImGui::SetNextItemWidth(120.0F);
        ImGui::DragFloat(tr("Contour tolerance (px)"), &contourTolerance_, 0.05F, 0.0F, 16.0F,
                         "%.2f");
        ImGui::SetNextItemWidth(120.0F);
        ImGui::DragInt(tr("Alpha component"), &alphaComponent_, 1, 0, 255);
        ImGui::Text(tr("Outline polygon: %zu points"), selected->outline.size());
        if (ImGui::Button(tr("Clear outline"))) {
            std::string error;
            if (!editor_.clearSelectedOutline(&error)) {
                setError(error);
            }
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("Generate outline from alpha"))) {
            std::string error;
            if (!editor_.generateSelectedOutlineFromAlpha(
                    static_cast<std::uint8_t>(alphaThreshold_), contourTolerance_,
                    hbn::scene::kRecommendedSpritePhysicsShapePoints, &error,
                    static_cast<std::size_t>(alphaComponent_))) {
                setError(error);
            } else {
                setStatus(tr("Generated outline from alpha"));
            }
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(selected->outline.empty());
        if (ImGui::Button(tr("Delete last outline point"))) {
            std::string error;
            if (!editor_.deleteSelectedOutlinePoint(selected->outline.size() - 1U, &error)) {
                setError(error);
            }
        }
        ImGui::EndDisabled();

        hbn::scene::SpritePhysicsShapeInfo physicsInfo;
        std::string physicsError;
        const bool physicsValid = hbn::scene::inspectSpritePhysicsShape(
            selected->physicsShape, physicsInfo, &physicsError);
        if (selected->physicsShapes.empty()) {
            ImGui::Text(tr("Physics polygon: %zu points"), selected->physicsShape.size());
        } else {
            std::size_t totalPoints = 0U;
            for (const std::vector<hbn::Vec2>& shape : selected->physicsShapes) {
                totalPoints += shape.size();
            }
            ImGui::Text(tr("Physics contours: %zu (%zu points)"), selected->physicsShapes.size(),
                        totalPoints);
        }
        if (physicsValid) {
            ImGui::TextDisabled(tr("Convex parts: %zu / limit %zu points (recommended %zu)"),
                                physicsInfo.convexPartCount,
                                hbn::scene::kMaxSpritePhysicsShapePoints,
                                hbn::scene::kRecommendedSpritePhysicsShapePoints);
            if (!physicsInfo.warning.empty()) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0F, 0.72F, 0.25F, 1.0F));
                ImGui::TextWrapped("%s", physicsInfo.warning.c_str());
                ImGui::PopStyleColor();
            }
        } else {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0F, 0.35F, 0.30F, 1.0F));
            ImGui::TextWrapped("%s", physicsError.c_str());
            ImGui::PopStyleColor();
        }
        if (ImGui::Button(tr("Clear physics"))) {
            std::string error;
            if (!editor_.clearSelectedPhysicsShape(&error)) {
                setError(error);
            }
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("Use rect"))) {
            std::string error;
            if (!editor_.setSelectedPhysicsShape(
                    {{0.0F, 0.0F}, {1.0F, 0.0F}, {1.0F, 1.0F}, {0.0F, 1.0F}}, &error)) {
                setError(error);
            }
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(selected->physicsShape.empty());
        if (ImGui::Button(tr("Delete last physics point"))) {
            std::string error;
            if (!editor_.deleteSelectedPhysicsPoint(selected->physicsShape.size() - 1U, &error)) {
                setError(error);
            }
        }
        ImGui::EndDisabled();
        if (ImGui::Button(tr("Generate physics from alpha"))) {
            std::string error;
            if (!editor_.generateSelectedPhysicsShapeFromAlpha(
                    static_cast<std::uint8_t>(alphaThreshold_), contourTolerance_,
                    hbn::scene::kRecommendedSpritePhysicsShapePoints, &error,
                    static_cast<std::size_t>(alphaComponent_))) {
                setError(error);
            } else {
                setStatus(tr("Generated physics shape from alpha"));
            }
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("Generate all physics components"))) {
            std::string error;
            if (!editor_.generateSelectedPhysicsShapesFromAlpha(
                    static_cast<std::uint8_t>(alphaThreshold_), contourTolerance_,
                    hbn::scene::kRecommendedSpritePhysicsShapePoints, &error)) {
                setError(error);
            } else {
                setStatus(tr("Generated physics shapes from alpha"));
            }
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("Simplify physics"))) {
            std::string error;
            if (!editor_.simplifySelectedPhysicsShape(
                    contourTolerance_, hbn::scene::kRecommendedSpritePhysicsShapePoints,
                    &error)) {
                setError(error);
            } else {
                setStatus(tr("Simplified physics shape"));
            }
        }
        ImGui::TextDisabled(tr("Polygon edits use normalized sprite-local points; "
                               "right-click a vertex to delete."));
    }
    ImGui::Separator();
    drawBones();
    ImGui::Separator();
    drawSkin();
    ImGui::Separator();
    drawAtlas();
    ImGui::Separator();
    drawSecondaryTextures();
    ImGui::Separator();
    drawSlicing();
}

void EditorSpriteEditorWindow::syncBoneNameBuffer() {
    const SpriteSheetEntry* entry = editor_.selected();
    const SpriteBone* bone = entry == nullptr ? nullptr : entry->findBone(selectedBoneId_);
    if (bone == nullptr) {
        boneNameBuffer_[0] = '\0';
        lastBoneId_.clear();
        return;
    }
    if (ImGui::GetActiveID() == 0U && (bone->id != lastBoneId_ || bone->name != boneNameBuffer_)) {
        copyText(boneNameBuffer_, sizeof(boneNameBuffer_), bone->name);
        lastBoneId_ = bone->id;
    }
}

void EditorSpriteEditorWindow::drawBones() {
    const SpriteSheetEntry* entry = editor_.selected();
    if (entry == nullptr) {
        return;
    }
    if (!selectedBoneId_.empty() && entry->findBone(selectedBoneId_) == nullptr) {
        selectedBoneId_.clear();
    }
    if (selectedBoneId_.empty() && !entry->bones.empty()) {
        selectedBoneId_ = entry->bones.front().id;
        lastBoneId_.clear();
    }
    syncBoneNameBuffer();
    if (!ImGui::CollapsingHeader(tr("Bones"), ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    ImGui::TextDisabled(tr("Per-sprite skeleton; positions and lengths use sprite pixels."));

    const auto addBone = [&](const bool asChild) {
        SpriteBone bone;
        const SpriteBone* parent = asChild ? entry->findBone(selectedBoneId_) : nullptr;
        int suffix = static_cast<int>(entry->bones.size()) + 1;
        bone.name = "Bone " + std::to_string(suffix);
        while (
            std::any_of(entry->bones.begin(), entry->bones.end(),
                        [&](const SpriteBone& candidate) { return candidate.name == bone.name; })) {
            bone.name = "Bone " + std::to_string(++suffix);
        }
        bone.length = std::max(1.0F, std::min(entry->rect.z, entry->rect.w) * 0.25F);
        if (parent != nullptr) {
            bone.parentId = parent->id;
            bone.position = {parent->length, 0.0F};
        } else {
            bone.position = {entry->rect.z * 0.5F, entry->rect.w * 0.5F};
            bone.rotation = -90.0F;
        }
        std::string error;
        if (!editor_.addSelectedBone(std::move(bone), &error)) {
            setError(error);
        } else {
            selectedBoneId_ = entry->bones.back().id;
            lastBoneId_.clear();
            setStatus("bone added");
        }
    };

    if (ImGui::Button(tr("Add bone"))) {
        addBone(true);
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Add root"))) {
        addBone(false);
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%zu / %zu", entry->bones.size(), kMaxSpriteBones);

    for (const SpriteBone& bone : entry->bones) {
        ImGui::PushID(bone.id.c_str());
        const std::string label = bone.name + "  (" + bone.id + ")";
        if (ImGui::Selectable(label.c_str(), bone.id == selectedBoneId_)) {
            selectedBoneId_ = bone.id;
            lastBoneId_.clear();
        }
        ImGui::PopID();
    }

    const auto currentBone = [&]() { return entry->findBone(selectedBoneId_); };
    const SpriteBone* bone = currentBone();
    if (bone == nullptr) {
        ImGui::TextDisabled(tr("Select a bone or add one."));
        return;
    }
    ImGui::Separator();
    ImGui::SetNextItemWidth(260.0F);
    ImGui::InputText(tr("Bone name"), boneNameBuffer_, sizeof(boneNameBuffer_));
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        SpriteBone candidate = *bone;
        candidate.name = boneNameBuffer_;
        std::string error;
        if (!editor_.updateSelectedBone(candidate.id, std::move(candidate), &error)) {
            setError(error);
        }
        bone = currentBone();
        if (bone == nullptr) {
            return;
        }
    }

    std::string parentLabel = "(root)";
    if (!bone->parentId.empty()) {
        const SpriteBone* parent = entry->findBone(bone->parentId);
        parentLabel = parent == nullptr ? bone->parentId : parent->name;
    }
    std::string chosenParent;
    bool parentChanged = false;
    ImGui::SetNextItemWidth(220.0F);
    if (ImGui::BeginCombo(tr("Parent"),
                          bone->parentId.empty() ? tr("(root)") : parentLabel.c_str())) {
        if (ImGui::Selectable(tr("(root)"), bone->parentId.empty())) {
            chosenParent.clear();
            parentChanged = true;
        }
        for (const SpriteBone& candidateParent : entry->bones) {
            if (candidateParent.id == bone->id) {
                continue;
            }
            ImGui::PushID(candidateParent.id.c_str());
            if (ImGui::Selectable(candidateParent.name.c_str(),
                                  candidateParent.id == bone->parentId)) {
                chosenParent = candidateParent.id;
                parentChanged = true;
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (parentChanged) {
        SpriteBone candidate = *bone;
        candidate.parentId = std::move(chosenParent);
        std::string error;
        if (!editor_.updateSelectedBone(candidate.id, std::move(candidate), &error)) {
            setError(error);
        }
        bone = currentBone();
        if (bone == nullptr) {
            return;
        }
    }

    float position[2] = {bone->position.x, bone->position.y};
    ImGui::SetNextItemWidth(220.0F);
    if (ImGui::DragFloat2(tr("Local position"), position, 0.1F, 0.0F, 0.0F, "%.2f")) {
        SpriteBone candidate = *bone;
        candidate.position = {position[0], position[1]};
        std::string error;
        if (!editor_.updateSelectedBone(candidate.id, std::move(candidate), &error)) {
            setError(error);
        }
        bone = currentBone();
        if (bone == nullptr) {
            return;
        }
    }
    float rotation = bone->rotation;
    ImGui::SetNextItemWidth(120.0F);
    if (ImGui::DragFloat(tr("Rotation"), &rotation, 0.5F, -3600.0F, 3600.0F, "%.1f deg")) {
        SpriteBone candidate = *bone;
        candidate.rotation = rotation;
        std::string error;
        if (!editor_.updateSelectedBone(candidate.id, std::move(candidate), &error)) {
            setError(error);
        }
        bone = currentBone();
        if (bone == nullptr) {
            return;
        }
    }
    ImGui::SameLine();
    float length = bone->length;
    ImGui::SetNextItemWidth(120.0F);
    if (ImGui::DragFloat(tr("Length"), &length, 0.1F, 0.1F, 100000.0F, "%.2f")) {
        SpriteBone candidate = *bone;
        candidate.length = length;
        std::string error;
        if (!editor_.updateSelectedBone(candidate.id, std::move(candidate), &error)) {
            setError(error);
        }
        bone = currentBone();
        if (bone == nullptr) {
            return;
        }
    }
    if (ImGui::Button(tr("Remove bone"))) {
        const std::string boneId = selectedBoneId_;
        std::string error;
        if (!editor_.removeSelectedBone(boneId, &error)) {
            setError(error);
        } else {
            selectedBoneId_.clear();
            lastBoneId_.clear();
            setStatus("bone removed");
        }
    }
    ImGui::TextDisabled(tr("Click a bone head with the Bone tool to drag it; "
                           "right-click removes a leaf."));
}

void EditorSpriteEditorWindow::drawSkin() {
    const SpriteSheetEntry* entry = editor_.selected();
    if (entry == nullptr) {
        return;
    }
    if (!ImGui::CollapsingHeader(tr("Skin"), ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    ImGui::TextDisabled(tr("CPU control lattice over the sprite; weights follow bones."));
    if (entry->bones.empty()) {
        ImGui::TextDisabled(tr("Add at least one bone before building skin weights."));
        return;
    }
    int columns = entry->skin.empty() ? 4 : static_cast<int>(entry->skin.columns);
    int rows = entry->skin.empty() ? 4 : static_cast<int>(entry->skin.rows);
    ImGui::SetNextItemWidth(120.0F);
    ImGui::DragInt(tr("Columns"), &columns, 1, 1, static_cast<int>(kMaxSpriteSkinColumns));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120.0F);
    ImGui::DragInt(tr("Rows"), &rows, 1, 1, static_cast<int>(kMaxSpriteSkinRows));
    if (ImGui::Button(tr("Auto weight"))) {
        SpriteSkin skin;
        std::string error;
        if (!autoWeightSpriteSkin(*entry, static_cast<std::uint32_t>(columns),
                                  static_cast<std::uint32_t>(rows), skin, &error) ||
            !editor_.setSelectedSkin(std::move(skin), &error)) {
            setError(error);
        } else {
            setStatus("skin weights generated");
        }
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(entry->skin.empty());
    if (ImGui::Button(tr("Clear skin"))) {
        std::string error;
        if (!editor_.setSelectedSkin({}, &error)) {
            setError(error);
        } else {
            setStatus("skin cleared");
        }
    }
    ImGui::EndDisabled();
    if (entry->skin.empty()) {
        ImGui::TextDisabled(tr("No skin; this sprite keeps the static quad path."));
        return;
    }
    ImGui::Checkbox(tr("Weight heatmap"), &showSkinHeatmap_);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(100.0F);
    ImGui::DragFloat(tr("Brush radius"), &skinBrushRadius_, 0.25F, 1.0F, 64.0F, "%.1f");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(100.0F);
    ImGui::DragFloat(tr("Brush weight"), &skinBrushWeight_, 0.02F, 0.0F, 1.0F, "%.2f");
    ImGui::SameLine();
    if (ImGui::Button(tr("Paint weights"))) {
        tool_ = 5;
        showSkinHeatmap_ = true;
    }
    ImGui::Text(tr("Control points: %zu (%ux%u cells)"), entry->skin.vertices.size(),
                entry->skin.columns, entry->skin.rows);
    std::size_t influences = 0;
    for (const SpriteSkinVertex& vertex : entry->skin.vertices) {
        influences += vertex.influences.size();
    }
    ImGui::Text(tr("Influences: %zu (max 4 per point)"), influences);
    ImGui::TextDisabled(tr("Weights are normalized; use Auto weight after editing bones."));
}

void EditorSpriteEditorWindow::drawAtlas() {
    if (!ImGui::CollapsingHeader(tr("Atlas"), ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    ImGui::TextDisabled(tr("Packs this sheet's sprite rects into shelf-packed pages."));
    ImGui::TextDisabled(tr("Mode controls Parcel cook; None keeps the original sheet."));
    int mode = static_cast<int>(editor_.atlasSettings().mode);
    int maxSize = static_cast<int>(editor_.atlasSettings().maxSize);
    int padding = static_cast<int>(editor_.atlasSettings().padding);
    ImGui::SetNextItemWidth(120.0F);
    const char* atlasModes[] = {tr("None"), tr("Single page"), tr("Multiple pages")};
    const bool modeChanged =
        ImGui::Combo(tr("Mode"), &mode, atlasModes, static_cast<int>(std::size(atlasModes)));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120.0F);
    const bool maxSizeChanged = ImGui::DragInt(tr("Max page"), &maxSize, 16, 16, 16384);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(100.0F);
    const bool paddingChanged = ImGui::DragInt(tr("Padding"), &padding, 1, 0, 64);
    if (modeChanged || maxSizeChanged || paddingChanged) {
        std::string error;
        const SpriteAtlasMode resolvedMode =
            mode == 1 ? SpriteAtlasMode::Single
                      : (mode == 2 ? SpriteAtlasMode::Multi : SpriteAtlasMode::None);
        if (!editor_.setAtlasSettings({static_cast<std::uint32_t>(maxSize),
                                       static_cast<std::uint32_t>(padding), resolvedMode},
                                      &error)) {
            setError(error);
        } else {
            setStatus("atlas settings changed; pack to rebuild");
        }
    }
    if (ImGui::Button(tr("Pack atlas"))) {
        std::string error;
        if (editor_.rebuildAtlas(&error)) {
            setStatus("atlas packed");
        } else {
            setError(error);
        }
    }
    ImGui::SameLine();
    if (!editor_.atlasLayoutValid()) {
        ImGui::TextDisabled(tr("layout not built"));
    } else {
        ImGui::TextDisabled(tr("%zu page(s)"), editor_.atlasLayout().pages.size());
    }

    if (!editor_.atlasLayoutValid()) {
        return;
    }
    const SpriteAtlasLayout& layout = editor_.atlasLayout();
    for (std::size_t pageIndex = 0; pageIndex < layout.pages.size(); ++pageIndex) {
        const SpriteAtlasPage& page = layout.pages[pageIndex];
        ImGui::PushID(static_cast<int>(pageIndex));
        ImGui::Text(tr("Page %u: %ux%u, %zu sprites"), static_cast<unsigned>(pageIndex + 1U),
                    static_cast<unsigned>(page.width), static_cast<unsigned>(page.height),
                    page.entries.size());
        const float scale = std::min(180.0F / static_cast<float>(page.width),
                                     110.0F / static_cast<float>(page.height));
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const ImVec2 size(static_cast<float>(page.width) * scale,
                          static_cast<float>(page.height) * scale);
        ImGui::Dummy(size);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y),
                            IM_COL32(35, 38, 44, 255));
        draw->AddRect(origin, ImVec2(origin.x + size.x, origin.y + size.y),
                      IM_COL32(180, 180, 180, 255));
        for (std::size_t entryIndex = 0; entryIndex < page.entries.size(); ++entryIndex) {
            const SpriteAtlasEntry& entry = page.entries[entryIndex];
            const ImVec2 min(origin.x + entry.rect.x * scale, origin.y + entry.rect.y * scale);
            const ImVec2 max(min.x + entry.rect.z * scale, min.y + entry.rect.w * scale);
            const ImU32 color =
                (entryIndex & 1U) == 0U ? IM_COL32(94, 196, 255, 120) : IM_COL32(255, 196, 92, 120);
            draw->AddRectFilled(min, max, color);
            draw->AddRect(min, max, IM_COL32(255, 255, 255, 180));
        }
        ImGui::PopID();
    }
}

void EditorSpriteEditorWindow::syncSecondaryTextures() {
    const std::vector<SpriteSecondaryTexture>& textures = editor_.document().secondaryTextures;
    if (ImGui::GetActiveID() != 0U) {
        return;
    }
    bool changed = textures.size() != secondaryBufferCount_;
    for (std::size_t index = 0; index < textures.size() && index < secondaryBufferCount_; ++index) {
        changed = changed || textures[index].name != secondaryNames_[index] ||
                  textures[index].texture != secondaryTextures_[index];
    }
    if (!changed) {
        return;
    }
    secondaryBufferCount_ = std::min(textures.size(), kMaxSpriteSecondaryTextures);
    for (std::size_t index = 0; index < secondaryBufferCount_; ++index) {
        copyText(secondaryNames_[index], sizeof(secondaryNames_[index]), textures[index].name);
        copyText(secondaryTextures_[index], sizeof(secondaryTextures_[index]),
                 textures[index].texture);
    }
}

void EditorSpriteEditorWindow::drawSecondaryTextures() {
    syncSecondaryTextures();
    if (!ImGui::CollapsingHeader(tr("Secondary Textures"), ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    ImGui::TextDisabled(
        tr("Shared by every sprite in this sheet; names map to shader properties."));
    ImGui::TextDisabled(tr("Reserved: _MainTex. _AlphaTex is the built-in alpha mask. "
                           "Up to %zu entries."),
                        kMaxSpriteSecondaryTextures);
    bool removed = false;
    for (std::size_t index = 0; index < secondaryBufferCount_; ++index) {
        ImGui::PushID(static_cast<int>(index));
        ImGui::SetNextItemWidth(170.0F);
        ImGui::InputText("##secondary-name", secondaryNames_[index],
                         sizeof(secondaryNames_[index]));
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            std::string error;
            if (!editor_.setSecondaryTexture(
                    index, {secondaryNames_[index], secondaryTextures_[index]}, &error)) {
                setError(error);
            }
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(330.0F);
        ImGui::InputText("##secondary-texture", secondaryTextures_[index],
                         sizeof(secondaryTextures_[index]));
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            std::string error;
            if (!editor_.setSecondaryTexture(
                    index, {secondaryNames_[index], secondaryTextures_[index]}, &error)) {
                setError(error);
            }
        }
        ImGui::SameLine();
        if (ImGui::SmallButton(tr("Remove"))) {
            std::string error;
            if (!editor_.removeSecondaryTexture(index, &error)) {
                setError(error);
            } else {
                setStatus("secondary texture removed");
            }
            removed = true;
        }
        ImGui::PopID();
        if (removed) {
            break;
        }
    }
    ImGui::BeginDisabled(secondaryBufferCount_ >= kMaxSpriteSecondaryTextures);
    if (ImGui::Button(tr("Add secondary texture"))) {
        std::string name = "_Secondary1";
        for (int suffix = 2; std::any_of(
                 editor_.document().secondaryTextures.begin(),
                 editor_.document().secondaryTextures.end(),
                 [&](const SpriteSecondaryTexture& texture) { return texture.name == name; });
             ++suffix) {
            name = "_Secondary" + std::to_string(suffix);
        }
        std::string error;
        if (!editor_.addSecondaryTexture({name, editor_.document().texture}, &error)) {
            setError(error);
        } else {
            setStatus("secondary texture added");
        }
        syncSecondaryTextures();
    }
    ImGui::EndDisabled();
}

void EditorSpriteEditorWindow::drawSlicing() {
    if (!ImGui::CollapsingHeader(tr("Grid Slice"), ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    ImGui::RadioButton(tr("By Cell Size"), &gridMode_, 0);
    ImGui::SameLine();
    ImGui::RadioButton(tr("By Cell Count"), &gridMode_, 1);
    if (gridMode_ == 0) {
        ImGui::SetNextItemWidth(80.0F);
        ImGui::DragFloat(tr("Cell W"), &cellWidth_, 0.1F, 1.0F, 4096.0F, "%.2f");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(80.0F);
        ImGui::DragFloat(tr("Cell H"), &cellHeight_, 0.1F, 1.0F, 4096.0F, "%.2f");
    } else {
        ImGui::SetNextItemWidth(80.0F);
        ImGui::DragInt(tr("Columns"), &gridColumns_, 0.1F, 1, 512);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(80.0F);
        ImGui::DragInt(tr("Rows"), &gridRows_, 0.1F, 1, 512);
    }
    ImGui::SetNextItemWidth(75.0F);
    ImGui::DragFloat(tr("Spacing X"), &spacingX_, 0.1F, 0.0F, 4096.0F, "%.2f");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(75.0F);
    ImGui::DragFloat(tr("Spacing Y"), &spacingY_, 0.1F, 0.0F, 4096.0F, "%.2f");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(75.0F);
    ImGui::DragFloat(tr("Offset X"), &offsetX_, 0.1F, 0.0F, 4096.0F, "%.2f");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(75.0F);
    ImGui::DragFloat(tr("Offset Y"), &offsetY_, 0.1F, 0.0F, 4096.0F, "%.2f");
    ImGui::SetNextItemWidth(120.0F);
    ImGui::InputText(tr("Prefix"), gridPrefixBuffer_, sizeof(gridPrefixBuffer_));
    ImGui::SameLine();
    if (ImGui::Button(tr("Slice"))) {
        std::string error;
        const bool sliced =
            gridMode_ == 0
                ? editor_.sliceGridByCellSize(cellWidth_, cellHeight_, gridPrefixBuffer_, spacingX_,
                                              spacingY_, {offsetX_, offsetY_}, true, &error)
                : editor_.sliceGridByCellCount(gridColumns_, gridRows_, gridPrefixBuffer_,
                                               spacingX_, spacingY_, {offsetX_, offsetY_}, true,
                                               &error);
        if (sliced) {
            setStatus("grid sliced: " + std::to_string(editor_.document().sprites.size()) +
                      " sprites");
            requestFit();
        } else {
            setError(error);
        }
    }
    ImGui::SameLine();
    ImGui::TextDisabled(tr("grid step"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(60.0F);
    ImGui::DragFloat("##grid-step", &gridStep_, 0.1F, 1.0F, 512.0F, "%.0f");
}

std::uint32_t EditorSpriteEditorWindow::documentWidth() const noexcept {
    return editor_.textureWidth() == 0 ? 64U : editor_.textureWidth();
}

std::uint32_t EditorSpriteEditorWindow::documentHeight() const noexcept {
    return editor_.textureHeight() == 0 ? 64U : editor_.textureHeight();
}

bool EditorSpriteEditorWindow::screenToTexture(const float x, const float y, float& outX,
                                               float& outY) const {
    outX = (x - canvasMinX_ - panX_) / std::max(zoom_, 0.0001F);
    outY = (y - canvasMinY_ - panY_) / std::max(zoom_, 0.0001F);
    if (outX < 0.0F || outY < 0.0F || outX > static_cast<float>(documentWidth()) ||
        outY > static_cast<float>(documentHeight())) {
        return false;
    }
    return true;
}

void EditorSpriteEditorWindow::requestFit() noexcept { fitRequested_ = true; }

void EditorSpriteEditorWindow::setStatus(std::string status) {
    status_ = std::move(status);
    editor_.clearError();
}

void EditorSpriteEditorWindow::setError(std::string error) { status_ = std::move(error); }

} // namespace hbn::editor
