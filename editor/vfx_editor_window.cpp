#include "vfx_editor_window.hpp"

#include <hbn/editor/editor_localization.hpp>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>

namespace hbn::editor {
namespace {

void copyText(char* destination, const std::size_t size, const std::string_view text) {
    if (size == 0U) {
        return;
    }
    const std::size_t count = std::min(size - 1U, text.size());
    std::memcpy(destination, text.data(), count);
    destination[count] = '\0';
}

template <typename Edit>
bool editEffect(EditorVfxAssetEditor& editor, unsigned int& activeEditId, Edit&& edit) {
    const hbn::vfx::VfxEffectDesc beforeEffect = editor.effect();
    const hbn::vfx::VfxEffectAssetMetadata beforeMetadata = editor.metadata();
    const bool changed = edit();
    if (changed) {
        const ImGuiID active = ImGui::GetActiveID();
        if (active != 0U && active != activeEditId) {
            editor.recordUndo(beforeEffect, beforeMetadata);
            activeEditId = active;
        }
    }
    if (ImGui::IsItemDeactivated()) {
        activeEditId = 0U;
    }
    return changed;
}

void updateCurveRange(const hbn::vfx::VfxFloatCurve& curve, float& minValue, float& maxValue) {
    minValue = 0.0F;
    maxValue = 1.0F;
    for (std::uint32_t index = 0; index < curve.count; ++index) {
        minValue = std::min(minValue, curve.keys[index].value);
        maxValue = std::max(maxValue, curve.keys[index].value);
    }
    if (maxValue - minValue < 0.001F) {
        maxValue = minValue + 1.0F;
    }
    const float padding = (maxValue - minValue) * 0.1F;
    minValue -= padding;
    maxValue += padding;
}

void drawFloatCurveGraph(hbn::vfx::VfxFloatCurve& curve, EditorVfxAssetEditor& editor,
                         EditorVfxCurveDragState& dragState) {
    const float width = std::max(160.0F, ImGui::GetContentRegionAvail().x);
    ImGui::InvisibleButton("##curve-canvas", ImVec2(width, 112.0F));
    const ImGuiID canvasId = ImGui::GetItemID();
    const ImVec2 origin = ImGui::GetItemRectMin();
    const ImVec2 corner = ImGui::GetItemRectMax();
    const float plotWidth = std::max(1.0F, corner.x - origin.x);
    const float plotHeight = std::max(1.0F, corner.y - origin.y);
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 mouse = ImGui::GetIO().MousePos;

    float minValue = 0.0F;
    float maxValue = 1.0F;
    if (dragState.canvasId == canvasId && dragState.keyIndex >= 0) {
        minValue = dragState.minValue;
        maxValue = dragState.maxValue;
    } else {
        updateCurveRange(curve, minValue, maxValue);
    }
    const auto toScreen = [&](const float time, const float value) {
        return ImVec2(origin.x + std::clamp(time, 0.0F, 1.0F) * plotWidth,
                      corner.y -
                          std::clamp((value - minValue) / (maxValue - minValue), 0.0F, 1.0F) *
                              plotHeight);
    };
    const auto toTime = [&](const float x) {
        return std::clamp((x - origin.x) / plotWidth, 0.0F, 1.0F);
    };
    const auto toValue = [&](const float y) {
        return minValue + (corner.y - y) / plotHeight * (maxValue - minValue);
    };

    int hitKey = -1;
    float hitDistance = 10.0F;
    for (std::uint32_t index = 0; index < curve.count; ++index) {
        const ImVec2 point = toScreen(curve.keys[index].time, curve.keys[index].value);
        const float distance = std::sqrt((point.x - mouse.x) * (point.x - mouse.x) +
                                         (point.y - mouse.y) * (point.y - mouse.y));
        if (distance < hitDistance) {
            hitDistance = distance;
            hitKey = static_cast<int>(index);
        }
    }

    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && hitKey >= 0) {
        editor.recordUndo();
        for (std::uint32_t index = static_cast<std::uint32_t>(hitKey) + 1U; index < curve.count;
             ++index) {
            curve.keys[index - 1U] = curve.keys[index];
        }
        --curve.count;
        dragState = {};
        hitKey = -1;
    } else if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        if (hitKey >= 0) {
            editor.recordUndo();
            dragState.canvasId = canvasId;
            dragState.keyIndex = hitKey;
            updateCurveRange(curve, dragState.minValue, dragState.maxValue);
        } else if (curve.count < hbn::vfx::VfxFloatCurve::kMaxKeys) {
            editor.recordUndo();
            hbn::vfx::VfxCurveKey key;
            key.time = toTime(mouse.x);
            key.value = std::clamp(toValue(mouse.y), minValue, maxValue);
            std::uint32_t insert = 0;
            while (insert < curve.count && curve.keys[insert].time < key.time) {
                ++insert;
            }
            for (std::uint32_t index = curve.count; index > insert; --index) {
                curve.keys[index] = curve.keys[index - 1U];
            }
            curve.keys[insert] = key;
            ++curve.count;
            dragState.canvasId = canvasId;
            dragState.keyIndex = static_cast<int>(insert);
            updateCurveRange(curve, dragState.minValue, dragState.maxValue);
        }
    }

    if (dragState.canvasId == canvasId && dragState.keyIndex >= 0 && ImGui::IsItemActive() &&
        ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        const auto keyIndex = static_cast<std::uint32_t>(dragState.keyIndex);
        if (keyIndex < curve.count) {
            const float minTime = keyIndex > 0U ? curve.keys[keyIndex - 1U].time : 0.0F;
            const float maxTime =
                keyIndex + 1U < curve.count ? curve.keys[keyIndex + 1U].time : 1.0F;
            curve.keys[keyIndex].time = std::clamp(toTime(mouse.x), minTime, maxTime);
            curve.keys[keyIndex].value =
                std::clamp(toValue(mouse.y), dragState.minValue, dragState.maxValue);
        }
    }

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->AddRectFilled(origin, corner, IM_COL32(18, 20, 26, 255));
    for (int line = 1; line < 4; ++line) {
        const float x = origin.x + plotWidth * static_cast<float>(line) / 4.0F;
        const float y = origin.y + plotHeight * static_cast<float>(line) / 4.0F;
        drawList->AddLine(ImVec2(x, origin.y), ImVec2(x, corner.y), IM_COL32(46, 50, 60, 255));
        drawList->AddLine(ImVec2(origin.x, y), ImVec2(corner.x, y), IM_COL32(46, 50, 60, 255));
    }
    drawList->AddRect(origin, corner, IM_COL32(92, 98, 112, 255));

    ImVec2 points[65]{};
    for (int sample = 0; sample <= 64; ++sample) {
        const float time = static_cast<float>(sample) / 64.0F;
        points[sample] = toScreen(time, curve.evaluate(time));
    }
    drawList->AddPolyline(points, 65, IM_COL32(104, 190, 255, 255), ImDrawFlags_None, 1.5F);

    for (std::uint32_t index = 0; index < curve.count; ++index) {
        const ImVec2 point = toScreen(curve.keys[index].time, curve.keys[index].value);
        const bool selected =
            dragState.canvasId == canvasId && dragState.keyIndex == static_cast<int>(index);
        drawList->AddCircleFilled(point, selected ? 5.0F : 4.0F,
                                  selected ? IM_COL32(255, 214, 92, 255)
                                           : IM_COL32(215, 230, 255, 255));
        drawList->AddCircle(point, selected ? 5.0F : 4.0F, IM_COL32(15, 18, 24, 255));
    }
    if (hovered && hitKey >= 0 && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        const hbn::vfx::VfxCurveKey& key = curve.keys[static_cast<std::uint32_t>(hitKey)];
        ImGui::SetTooltip(tr("t=%.3f  v=%.3f\nclick/drag to edit, right-click to remove"), key.time,
                          key.value);
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        dragState = {};
    }
}

void drawFloatCurve(const char* label, hbn::vfx::VfxFloatCurve& curve, EditorVfxAssetEditor& editor,
                    unsigned int& activeEditId, EditorVfxCurveDragState& dragState) {
    if (!ImGui::CollapsingHeader(label)) {
        return;
    }
    ImGui::PushID(label);
    drawFloatCurveGraph(curve, editor, dragState);
    ImGui::TextDisabled(tr("click to add a key, drag a key, right-click a key to remove"));
    if (ImGui::SmallButton(tr("0 -> 1"))) {
        editor.recordUndo();
        curve.setEndpoints(0.0F, 1.0F);
        dragState = {};
    }
    ImGui::SameLine();
    if (ImGui::SmallButton(tr("1 -> 0"))) {
        editor.recordUndo();
        curve.setEndpoints(1.0F, 0.0F);
        dragState = {};
    }
    ImGui::SameLine();
    if (ImGui::SmallButton(tr("constant 1"))) {
        editor.recordUndo();
        curve.setConstant(1.0F);
        dragState = {};
    }
    ImGui::SameLine();
    if (ImGui::SmallButton(tr("clear"))) {
        editor.recordUndo();
        curve.count = 0;
        dragState = {};
    }
    int removeIndex = -1;
    for (std::uint32_t index = 0; index < curve.count; ++index) {
        ImGui::PushID(static_cast<int>(index));
        ImGui::SetNextItemWidth(90.0F);
        const bool timeChanged = editEffect(editor, activeEditId, [&] {
            return ImGui::DragFloat(tr("time"), &curve.keys[index].time, 0.01F, 0.0F, 1.0F, "%.3f");
        });
        if (timeChanged) {
            const float minTime = index > 0U ? curve.keys[index - 1U].time : 0.0F;
            const float maxTime = index + 1U < curve.count ? curve.keys[index + 1U].time : 1.0F;
            curve.keys[index].time = std::clamp(curve.keys[index].time, minTime, maxTime);
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(90.0F);
        editEffect(editor, activeEditId,
                   [&] { return ImGui::DragFloat(tr("value"), &curve.keys[index].value, 0.05F); });
        ImGui::SameLine();
        if (ImGui::SmallButton(tr("x"))) {
            removeIndex = static_cast<int>(index);
        }
        ImGui::PopID();
    }
    if (removeIndex >= 0) {
        editor.recordUndo();
        for (std::uint32_t index = static_cast<std::uint32_t>(removeIndex);
             index + 1U < curve.count; ++index) {
            curve.keys[index] = curve.keys[index + 1U];
        }
        --curve.count;
    }
    if (curve.count < hbn::vfx::VfxFloatCurve::kMaxKeys && ImGui::SmallButton(tr("Add key"))) {
        editor.recordUndo();
        const float time =
            curve.count == 0U ? 0.0F : std::min(1.0F, curve.keys[curve.count - 1U].time + 0.1F);
        curve.keys[curve.count++] = hbn::vfx::VfxCurveKey{time, 1.0F};
    }
    ImGui::PopID();
}

void drawColorGradient(const char* label, hbn::vfx::VfxColorGradient& gradient,
                       EditorVfxAssetEditor& editor, unsigned int& activeEditId) {
    if (!ImGui::CollapsingHeader(label)) {
        return;
    }
    ImGui::PushID(label);
    const ImVec2 gradientOrigin = ImGui::GetCursorScreenPos();
    const float gradientWidth = std::max(160.0F, ImGui::GetContentRegionAvail().x);
    constexpr float kGradientHeight = 18.0F;
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    constexpr int kSlices = 32;
    for (int slice = 0; slice < kSlices; ++slice) {
        const float t0 = static_cast<float>(slice) / static_cast<float>(kSlices);
        const float t1 = static_cast<float>(slice + 1) / static_cast<float>(kSlices);
        const hbn::Vec4 color = gradient.evaluate((t0 + t1) * 0.5F);
        const ImU32 packed = IM_COL32(static_cast<int>(std::clamp(color.x, 0.0F, 1.0F) * 255.0F),
                                      static_cast<int>(std::clamp(color.y, 0.0F, 1.0F) * 255.0F),
                                      static_cast<int>(std::clamp(color.z, 0.0F, 1.0F) * 255.0F),
                                      static_cast<int>(std::clamp(color.w, 0.0F, 1.0F) * 255.0F));
        drawList->AddRectFilled(
            ImVec2(gradientOrigin.x + gradientWidth * t0, gradientOrigin.y),
            ImVec2(gradientOrigin.x + gradientWidth * t1, gradientOrigin.y + kGradientHeight),
            packed);
    }
    drawList->AddRect(gradientOrigin,
                      ImVec2(gradientOrigin.x + gradientWidth, gradientOrigin.y + kGradientHeight),
                      IM_COL32(92, 98, 112, 255));
    ImGui::Dummy(ImVec2(gradientWidth, kGradientHeight + 4.0F));

    if (ImGui::SmallButton(tr("white"))) {
        editor.recordUndo();
        gradient.setConstant(hbn::Vec4{1.0F, 1.0F, 1.0F, 1.0F});
    }
    ImGui::SameLine();
    if (ImGui::SmallButton(tr("fade out"))) {
        editor.recordUndo();
        gradient.setEndpoints(hbn::Vec4{1.0F, 1.0F, 1.0F, 1.0F}, hbn::Vec4{1.0F, 1.0F, 1.0F, 0.0F});
    }
    ImGui::SameLine();
    if (ImGui::SmallButton(tr("clear"))) {
        editor.recordUndo();
        gradient.count = 0;
    }

    int removeIndex = -1;
    for (std::uint32_t index = 0; index < gradient.count; ++index) {
        ImGui::PushID(static_cast<int>(index));
        ImGui::SetNextItemWidth(90.0F);
        const bool timeChanged = editEffect(editor, activeEditId, [&] {
            return ImGui::DragFloat(tr("time"), &gradient.keys[index].time, 0.01F, 0.0F, 1.0F,
                                    "%.3f");
        });
        if (timeChanged) {
            const float minTime = index > 0U ? gradient.keys[index - 1U].time : 0.0F;
            const float maxTime =
                index + 1U < gradient.count ? gradient.keys[index + 1U].time : 1.0F;
            gradient.keys[index].time = std::clamp(gradient.keys[index].time, minTime, maxTime);
        }
        ImGui::SameLine();
        float color[4] = {gradient.keys[index].color.x, gradient.keys[index].color.y,
                          gradient.keys[index].color.z, gradient.keys[index].color.w};
        ImGui::SetNextItemWidth(180.0F);
        if (editEffect(editor, activeEditId, [&] {
                return ImGui::ColorEdit4(tr("color"), color, ImGuiColorEditFlags_NoInputs);
            })) {
            gradient.keys[index].color = hbn::Vec4{color[0], color[1], color[2], color[3]};
        }
        ImGui::SameLine();
        if (ImGui::SmallButton(tr("x"))) {
            removeIndex = static_cast<int>(index);
        }
        ImGui::PopID();
    }
    if (removeIndex >= 0) {
        editor.recordUndo();
        for (std::uint32_t index = static_cast<std::uint32_t>(removeIndex);
             index + 1U < gradient.count; ++index) {
            gradient.keys[index] = gradient.keys[index + 1U];
        }
        --gradient.count;
    }
    if (gradient.count < hbn::vfx::VfxColorGradient::kMaxKeys &&
        ImGui::SmallButton(tr("Add key"))) {
        editor.recordUndo();
        const float time = gradient.count == 0U
                               ? 0.0F
                               : std::min(1.0F, gradient.keys[gradient.count - 1U].time + 0.1F);
        gradient.keys[gradient.count++] =
            hbn::vfx::VfxColorKey{time, hbn::Vec4{1.0F, 1.0F, 1.0F, 1.0F}};
    }
    ImGui::PopID();
}

} // namespace

bool EditorVfxEditorWindow::openFile(const std::string_view path, std::string* error) {
    if (!editor_.openFile(path, error)) {
        return false;
    }
    lastSourcePath_.clear();
    activeEditId_ = 0U;
    curveDrag_ = {};
    previewAccumulator_ = 0.0F;
    status_.clear();
    viewportPreview_ = false;
    visible_ = true;
    return true;
}

void EditorVfxEditorWindow::setVisible(const bool visible) noexcept {
    visible_ = visible;
    if (!visible) {
        viewportPreview_ = false;
    }
}

bool EditorVfxEditorWindow::visible() const noexcept { return visible_; }

bool EditorVfxEditorWindow::viewportPreviewActive() const noexcept { return viewportPreview_; }

bool EditorVfxEditorWindow::viewportPreviewIsolate() const noexcept {
    return viewportPreviewIsolate_;
}

void EditorVfxEditorWindow::setViewportPreview(const bool active) noexcept {
    viewportPreview_ = active;
}

void EditorVfxEditorWindow::setViewportPreviewIsolate(const bool isolate) noexcept {
    viewportPreviewIsolate_ = isolate;
}

void EditorVfxEditorWindow::setAssetRoot(std::string assetRoot) {
    assetRoot_ = std::move(assetRoot);
}

void EditorVfxEditorWindow::setApplyToSelectionCallback(ApplyToSelectionCallback callback) {
    applyToSelection_ = std::move(callback);
}

void EditorVfxEditorWindow::setReloadGpuCallback(ReloadGpuCallback callback) {
    reloadGpu_ = std::move(callback);
}

void EditorVfxEditorWindow::setViewportPreviewTexture(const std::uint64_t textureId,
                                                      const float aspect) noexcept {
    viewportPreviewTexture_ = textureId;
    viewportPreviewAspect_ = aspect > 0.0001F ? aspect : 1.0F;
}

EditorVfxAssetEditor& EditorVfxEditorWindow::editor() noexcept { return editor_; }

const EditorVfxAssetEditor& EditorVfxEditorWindow::editor() const noexcept { return editor_; }

void EditorVfxEditorWindow::syncNameBuffers() {
    if (lastSourcePath_ != editor_.sourcePath()) {
        lastSourcePath_ = editor_.sourcePath();
        copyText(nameBuffer_, sizeof(nameBuffer_), editor_.effect().name);
        copyText(gpuBuffer_, sizeof(gpuBuffer_), editor_.metadata().gpuAssetPath);
    } else if (ImGui::GetActiveID() == 0U) {
        copyText(nameBuffer_, sizeof(nameBuffer_), editor_.effect().name);
        copyText(gpuBuffer_, sizeof(gpuBuffer_), editor_.metadata().gpuAssetPath);
    }
}

void EditorVfxEditorWindow::draw() {
    if (!visible_) {
        viewportPreview_ = false;
        return;
    }
    bool windowOpen = visible_;
    ImGui::SetNextWindowSize(ImVec2(1060.0F, 720.0F), ImGuiCond_FirstUseEver);
    const bool beginOpen =
        ImGui::Begin(trId("VFX Asset Editor", "VFX Asset Editor").c_str(), &windowOpen);
    if (!windowOpen) {
        if (editor_.dirty()) {
            visible_ = true;
            requestClose();
        } else {
            visible_ = false;
        }
    }
    if (!beginOpen) {
        ImGui::End();
        return;
    }
    if (!editor_.isOpen()) {
        ImGui::TextUnformatted(tr("No .vfx.json asset is open."));
        ImGui::TextDisabled(
            tr("Select a VfxEffectAsset in the Assets panel and open the VFX Editor."));
        drawSaveAsPopup();
        ImGui::End();
        return;
    }

    syncNameBuffers();
    syncPreview();
    drawToolbar();
    ImGui::Separator();

    ImGui::BeginChild("##vfx-asset-fields", ImVec2(560.0F, 0.0F), ImGuiChildFlags_Borders);
    drawFields();
    drawCurves();
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("##vfx-asset-preview", ImVec2(0.0F, 0.0F), ImGuiChildFlags_Borders,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    drawPreview();
    ImGui::EndChild();

    if (!status_.empty()) {
        ImGui::TextDisabled("%s", tr(status_.c_str()));
    }
    std::string validationError;
    if (!editor_.validate(&validationError)) {
        ImGui::TextColored(ImVec4(1.0F, 0.45F, 0.35F, 1.0F), tr("invalid: %s"),
                           tr(validationError.c_str()));
    }
    if (!editor_.error().empty()) {
        ImGui::TextColored(ImVec4(1.0F, 0.45F, 0.35F, 1.0F), "%s", tr(editor_.error().c_str()));
    }
    drawClosePopup();
    drawSaveAsPopup();
    drawAuditPopup();
    ImGui::End();
}

void EditorVfxEditorWindow::drawToolbar() {
    if (ImGui::Button(tr("New"))) {
        requestNew();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!editor_.canUndo());
    if (ImGui::Button(tr("Undo"))) {
        editor_.undo();
        activeEditId_ = 0U;
        curveDrag_ = {};
        previewAccumulator_ = 0.0F;
        setStatus("undone");
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!editor_.canRedo());
    if (ImGui::Button(tr("Redo"))) {
        editor_.redo();
        activeEditId_ = 0U;
        curveDrag_ = {};
        previewAccumulator_ = 0.0F;
        setStatus("redone");
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(tr("Save"))) {
        if (editor_.sourcePath().empty()) {
            requestSaveAs();
        } else {
            applySave();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Save As"))) {
        requestSaveAs();
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Copy JSON"))) {
        const std::string json =
            hbn::vfx::serializeVfxEffectAsset(editor_.effect(), editor_.metadata(), true);
        ImGui::SetClipboardText(json.c_str());
        setStatus("copied .vfx.json to clipboard");
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Assign to Selection"))) {
        if (editor_.sourcePath().empty()) {
            setStatus("save the asset before assigning it");
        } else if (!applyToSelection_) {
            setStatus("selected-emitter assignment is unavailable");
        } else {
            std::string error;
            if (applyToSelection_(editor_.sourcePath(), &error)) {
                setStatus("assigned to selected emitter");
            } else {
                setStatus(error);
            }
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Revert"))) {
        editor_.revert();
        activeEditId_ = 0U;
        curveDrag_ = {};
        previewAccumulator_ = 0.0F;
        setStatus("reverted");
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Reload"))) {
        std::string error;
        if (editor_.reload(&error)) {
            lastSourcePath_.clear();
            activeEditId_ = 0U;
            curveDrag_ = {};
            previewAccumulator_ = 0.0F;
            setStatus("reloaded");
        } else {
            setStatus(error);
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Reload GPU"))) {
        if (!reloadGpu_) {
            setStatus("GPU reload is unavailable");
        } else {
            std::string error;
            if (reloadGpu_(&error)) {
                setStatus("GPU VFX reloaded");
            } else {
                setStatus(error);
            }
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Close"))) {
        requestClose();
    }
    ImGui::SameLine();
    ImGui::Text("%s%s", editor_.sourcePath().c_str(), editor_.dirty() ? " *" : "");

    const ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !io.WantTextInput) {
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_N, false)) {
            requestNew();
        } else if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z, false) && !io.KeyShift) {
            editor_.undo();
            activeEditId_ = 0U;
            curveDrag_ = {};
            setStatus("undone");
        } else if (io.KeyCtrl && (ImGui::IsKeyPressed(ImGuiKey_Y, false) ||
                                  (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z, false)))) {
            editor_.redo();
            activeEditId_ = 0U;
            curveDrag_ = {};
            setStatus("redone");
        }
    }
}

void EditorVfxEditorWindow::applySave() {
    std::string error;
    if (editor_.save(&error)) {
        setStatus("saved");
        return;
    }
    if (editor_.sourcePath().empty()) {
        requestSaveAs();
        return;
    }
    setStatus(error);
}

void EditorVfxEditorWindow::requestClose() {
    if (!editor_.isOpen() || !editor_.dirty()) {
        visible_ = false;
        viewportPreview_ = false;
        pendingAction_ = PendingAction::None;
        afterSaveAction_ = PendingAction::None;
        return;
    }
    pendingAction_ = PendingAction::Close;
    closePopupPending_ = true;
}

void EditorVfxEditorWindow::requestNew() {
    if (editor_.isOpen() && editor_.dirty()) {
        pendingAction_ = PendingAction::New;
        closePopupPending_ = true;
        return;
    }
    beginNewEffect();
}

void EditorVfxEditorWindow::beginNewEffect() {
    hbn::vfx::VfxEffectDesc effect;
    effect.name = "New VFX";
    std::string error;
    if (!editor_.open(effect, {}, {}, &error)) {
        setStatus(error);
        return;
    }
    lastSourcePath_.clear();
    activeEditId_ = 0U;
    curveDrag_ = {};
    previewAccumulator_ = 0.0F;
    status_ = "new asset (use Save As)";
    visible_ = true;
}

void EditorVfxEditorWindow::performPendingAction(const PendingAction action) {
    pendingAction_ = PendingAction::None;
    if (action == PendingAction::Close) {
        visible_ = false;
        viewportPreview_ = false;
    } else if (action == PendingAction::New) {
        beginNewEffect();
    }
}

void EditorVfxEditorWindow::requestSaveAs() {
    if (!editor_.isOpen()) {
        return;
    }
    std::string defaultPath = editor_.sourcePath();
    if (defaultPath.empty()) {
        defaultPath = editor_.effect().name;
        if (defaultPath.empty()) {
            defaultPath = "effect";
        }
        defaultPath += ".vfx.json";
    }
    copyText(saveAsBuffer_, sizeof(saveAsBuffer_), defaultPath);
    saveAsPopupPending_ = true;
}

void EditorVfxEditorWindow::drawClosePopup() {
    if (closePopupPending_) {
        ImGui::OpenPopup(trId("Unsaved VFX changes", "Unsaved VFX changes").c_str());
        closePopupPending_ = false;
    }
    if (!ImGui::BeginPopupModal(trId("Unsaved VFX changes", "Unsaved VFX changes").c_str(), nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    ImGui::TextUnformatted(tr("This VFX asset has unsaved changes."));
    if (ImGui::Button(tr("Save"))) {
        if (editor_.sourcePath().empty()) {
            afterSaveAction_ = pendingAction_;
            pendingAction_ = PendingAction::None;
            requestSaveAs();
            ImGui::CloseCurrentPopup();
        } else {
            std::string error;
            if (editor_.save(&error)) {
                performPendingAction(pendingAction_);
                ImGui::CloseCurrentPopup();
            } else {
                setStatus(error);
            }
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Discard"))) {
        performPendingAction(pendingAction_);
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Cancel"))) {
        pendingAction_ = PendingAction::None;
        afterSaveAction_ = PendingAction::None;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorVfxEditorWindow::drawSaveAsPopup() {
    if (saveAsPopupPending_) {
        ImGui::OpenPopup(trId("Save VFX asset as", "Save VFX asset as").c_str());
        saveAsPopupPending_ = false;
    }
    if (!ImGui::BeginPopupModal(trId("Save VFX asset as", "Save VFX asset as").c_str(), nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    ImGui::TextUnformatted(tr("Path (relative paths resolve from the editor working directory)"));
    ImGui::SetNextItemWidth(560.0F);
    ImGui::InputText(tr("path"), saveAsBuffer_, sizeof(saveAsBuffer_));
    if (ImGui::Button(tr("Save"))) {
        const std::filesystem::path path(saveAsBuffer_);
        std::error_code fsError;
        if (!path.parent_path().empty()) {
            std::filesystem::create_directories(path.parent_path(), fsError);
        }
        std::string error;
        if (editor_.saveAs(path.string(), &error)) {
            setStatus("saved as");
            const PendingAction after = afterSaveAction_;
            afterSaveAction_ = PendingAction::None;
            if (after != PendingAction::None) {
                performPendingAction(after);
            }
            ImGui::CloseCurrentPopup();
        } else {
            setStatus(error);
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Cancel"))) {
        afterSaveAction_ = PendingAction::None;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorVfxEditorWindow::drawAuditPopup() {
    if (auditPopupPending_) {
        ImGui::OpenPopup(trId("VFX Asset Audit", "VFX Asset Audit").c_str());
        auditPopupPending_ = false;
    }
    if (!ImGui::BeginPopupModal(trId("VFX Asset Audit", "VFX Asset Audit").c_str(), nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    ImGui::Text(tr("%zu scanned, %zu clean, %zu issues"), audit_.scanned, audit_.valid,
                audit_.issues.size());
    ImGui::BeginChild("##vfx-audit-issues", ImVec2(620.0F, 240.0F), ImGuiChildFlags_Borders);
    if (audit_.issues.empty()) {
        ImGui::TextDisabled(tr("all VFX assets and companions are valid"));
    } else {
        for (const VfxAssetAuditIssue& issue : audit_.issues) {
            ImGui::TextWrapped("%s: %s", issue.path.c_str(), issue.message.c_str());
        }
    }
    ImGui::EndChild();
    if (ImGui::Button(tr("Close"))) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorVfxEditorWindow::drawFields() {
    hbn::vfx::VfxEffectDesc& effect = editor_.effect();
    ImGui::Separator();
    ImGui::TextDisabled(tr("Effect"));
    if (editEffect(editor_, activeEditId_, [&] {
            return ImGui::InputText(tr("name"), nameBuffer_, sizeof(nameBuffer_));
        })) {
        effect.name = nameBuffer_;
    }
    ImGui::SetNextItemWidth(180.0F);
    editEffect(editor_, activeEditId_, [&] {
        return ImGui::DragFloat(tr("emission rate"), &effect.emissionRate, 1.0F, 0.0F, 100000.0F,
                                "%.2f");
    });
    ImGui::SameLine();
    ImGui::SetNextItemWidth(180.0F);
    editEffect(editor_, activeEditId_, [&] {
        return ImGui::DragFloat(tr("lifetime"), &effect.lifetime, 0.01F, 0.001F, 1000.0F, "%.3f");
    });
    ImGui::SetNextItemWidth(180.0F);
    editEffect(editor_, activeEditId_,
               [&] { return ImGui::DragFloat(tr("start speed"), &effect.startSpeed, 0.05F); });
    ImGui::SameLine();
    ImGui::SetNextItemWidth(180.0F);
    editEffect(editor_, activeEditId_,
               [&] { return ImGui::DragFloat3(tr("gravity"), &effect.gravity.x, 0.05F); });
    ImGui::SetNextItemWidth(180.0F);
    editEffect(editor_, activeEditId_, [&] {
        return ImGui::DragFloat(tr("size"), &effect.size, 0.01F, 0.0F, 1000.0F, "%.3f");
    });
    ImGui::SameLine();
    ImGui::SetNextItemWidth(180.0F);
    editEffect(editor_, activeEditId_, [&] {
        return ImGui::DragFloat(tr("duration"), &effect.duration, 0.01F, 0.0F, 10000.0F, "%.3f");
    });
    editEffect(editor_, activeEditId_,
               [&] { return ImGui::Checkbox(tr("looping"), &effect.looping); });
    ImGui::SameLine();
    int maxParticles = static_cast<int>(effect.maxParticles);
    ImGui::SetNextItemWidth(180.0F);
    if (editEffect(editor_, activeEditId_, [&] {
            return ImGui::DragInt(tr("max particles"), &maxParticles, 1.0F, 1, 1000000);
        })) {
        effect.maxParticles = static_cast<std::uint32_t>(maxParticles);
    }
    ImGui::SameLine();
    int seed = static_cast<int>(effect.seed);
    ImGui::SetNextItemWidth(180.0F);
    if (editEffect(editor_, activeEditId_,
                   [&] { return ImGui::DragInt(tr("seed"), &seed, 1.0F, 0, 1000000); })) {
        effect.seed = static_cast<std::uint32_t>(seed);
    }
    float baseColor[4] = {effect.color.x, effect.color.y, effect.color.z, effect.color.w};
    if (editEffect(editor_, activeEditId_,
                   [&] { return ImGui::ColorEdit4(tr("base color"), baseColor); })) {
        effect.color = hbn::Vec4{baseColor[0], baseColor[1], baseColor[2], baseColor[3]};
    }
    editEffect(editor_, activeEditId_,
               [&] { return ImGui::Checkbox(tr("soft particles"), &effect.softParticles); });
    ImGui::SameLine();
    ImGui::SetNextItemWidth(180.0F);
    editEffect(editor_, activeEditId_, [&] {
        return ImGui::DragFloat(tr("soft distance"), &effect.softDistance, 0.01F, 0.0F, 1000.0F,
                                "%.3f");
    });
    ImGui::SameLine();
    editEffect(editor_, activeEditId_, [&] { return ImGui::Checkbox(tr("unlit"), &effect.unlit); });

    ImGui::Separator();
    ImGui::TextDisabled(tr("GPU Companion"));
    if (editEffect(editor_, activeEditId_, [&] {
            return ImGui::InputText(tr("gpu asset"), gpuBuffer_, sizeof(gpuBuffer_));
        })) {
        editor_.metadata().gpuAssetPath = gpuBuffer_;
    }
    ImGui::TextDisabled(tr("relative to this JSON, then asset root"));
    ImGui::BeginDisabled(assetRoot_.empty());
    if (ImGui::Button(tr("Audit Asset Root"))) {
        audit_ = auditVfxAssets(assetRoot_);
        auditPopupPending_ = true;
        setStatus("audited VFX assets");
    }
    ImGui::EndDisabled();
    if (!editor_.metadata().gpuAssetPath.empty()) {
        std::string resolved;
        const bool found = hbn::vfx::resolveVfxCompanionPath(
            editor_.sourcePath(), editor_.metadata().gpuAssetPath, assetRoot_, resolved);
        if (found) {
            ImGui::TextDisabled(tr("resolved: %s"), resolved.c_str());
        } else {
            ImGui::TextColored(ImVec4(1.0F, 0.45F, 0.35F, 1.0F), tr("companion missing: %s"),
                               resolved.empty() ? editor_.metadata().gpuAssetPath.c_str()
                                                : resolved.c_str());
        }
    }
}

void EditorVfxEditorWindow::drawCurves() {
    ImGui::Separator();
    ImGui::TextDisabled(tr("Curves"));
    hbn::vfx::VfxEffectDesc& effect = editor_.effect();
    drawColorGradient("color over life", effect.colorOverLife, editor_, activeEditId_);
    drawFloatCurve("size over life", effect.sizeOverLife, editor_, activeEditId_, curveDrag_);
    drawFloatCurve("alpha over life", effect.alphaOverLife, editor_, activeEditId_, curveDrag_);
    drawFloatCurve("emission over life", effect.emissionOverLife, editor_, activeEditId_,
                   curveDrag_);
    drawFloatCurve("lifetime over life", effect.lifetimeOverLife, editor_, activeEditId_,
                   curveDrag_);
}

void EditorVfxEditorWindow::syncPreview() {
    if (!(preview_.effect() == editor_.effect())) {
        preview_.configure(editor_.effect());
        previewAccumulator_ = 0.0F;
    }
}

void EditorVfxEditorWindow::drawPreview() {
    if (ImGui::Button(previewPlaying_ ? "Pause" : "Play")) {
        previewPlaying_ = !previewPlaying_;
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Reset"))) {
        preview_.reset();
        previewAccumulator_ = 0.0F;
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Step"))) {
        previewPlaying_ = false;
        preview_.step(1.0F / 60.0F, true);
        previewAccumulator_ = 0.0F;
    }
    ImGui::SameLine();
    if (ImGui::Button(viewportPreview_ ? "Stop Viewport Preview" : "Preview in Viewport")) {
        viewportPreview_ = !viewportPreview_;
        setStatus(viewportPreview_ ? "previewing in main viewport" : "viewport preview stopped");
    }
    ImGui::SameLine();
    ImGui::Checkbox(tr("isolate"), &viewportPreviewIsolate_);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip(tr("Hide scene objects while inspecting the VFX preview"));
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120.0F);
    ImGui::DragFloat(tr("speed"), &previewSpeed_, 0.05F, 0.0F, 8.0F, "%.2fx");
    ImGui::Text(tr("particles=%zu time=%.2fs"), preview_.particles().size(), preview_.time());

    if (viewportPreview_ && viewportPreviewTexture_ != 0) {
        const ImVec2 available = ImGui::GetContentRegionAvail();
        const float size = std::max(32.0F, std::min(available.x, available.y));
        ImVec2 uv0(0.0F, 0.0F);
        ImVec2 uv1(1.0F, 1.0F);
        if (viewportPreviewAspect_ >= 1.0F) {
            const float half = 0.5F / std::max(1.0F, viewportPreviewAspect_);
            uv0.x = 0.5F - half;
            uv1.x = 0.5F + half;
        } else {
            const float half = 0.5F * std::max(0.0001F, viewportPreviewAspect_);
            uv0.y = 0.5F - half;
            uv1.y = 0.5F + half;
        }
        ImGui::Image(ImTextureRef(static_cast<ImTextureID>(viewportPreviewTexture_)),
                     ImVec2(size, size), uv0, uv1);
        ImGui::TextDisabled(tr("main Viewport texture; camera target frames the preview"));
        return;
    }

    std::string validationError;
    const bool valid = editor_.validate(&validationError);
    if (previewPlaying_ && valid) {
        const float delta = std::min(0.1F, ImGui::GetIO().DeltaTime) * previewSpeed_;
        previewAccumulator_ = std::min(0.5F, previewAccumulator_ + delta);
        constexpr float kStep = 1.0F / 60.0F;
        int steps = 0;
        while (previewAccumulator_ >= kStep && steps < 8) {
            preview_.step(kStep, true);
            previewAccumulator_ -= kStep;
            ++steps;
        }
    }

    const ImVec2 available = ImGui::GetContentRegionAvail();
    const float size = std::max(32.0F, std::min(available.x, available.y));
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->AddRectFilled(origin, ImVec2(origin.x + size, origin.y + size),
                            IM_COL32(18, 20, 26, 255));
    drawList->AddRect(origin, ImVec2(origin.x + size, origin.y + size), IM_COL32(92, 98, 112, 255));
    const ImVec2 center(origin.x + size * 0.5F, origin.y + size * 0.5F);
    const float scale = size / 4.0F;
    drawList->AddLine(ImVec2(center.x - 8.0F, center.y), ImVec2(center.x + 8.0F, center.y),
                      IM_COL32(70, 76, 90, 255));
    drawList->AddLine(ImVec2(center.x, center.y - 8.0F), ImVec2(center.x, center.y + 8.0F),
                      IM_COL32(70, 76, 90, 255));
    for (const hbn::vfx::VfxParticle& particle : preview_.particles()) {
        const ImVec2 point(center.x + particle.position.x * scale,
                           center.y - particle.position.y * scale);
        if (point.x < origin.x || point.x > origin.x + size || point.y < origin.y ||
            point.y > origin.y + size) {
            continue;
        }
        const float radius = std::max(1.0F, particle.size * scale * 0.5F);
        const auto channel = [](const float value) {
            return static_cast<int>(std::clamp(value, 0.0F, 1.0F) * 255.0F);
        };
        drawList->AddCircleFilled(point, radius,
                                  IM_COL32(channel(particle.color.x), channel(particle.color.y),
                                           channel(particle.color.z), channel(particle.color.w)),
                                  12);
    }
    ImGui::Dummy(ImVec2(size, size));
    if (!valid) {
        ImGui::TextDisabled(tr("preview paused: fix validation errors"));
    }
}

void EditorVfxEditorWindow::setStatus(std::string status) { status_ = std::move(status); }

} // namespace hbn::editor