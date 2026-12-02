#pragma once

#include <hbn/editor/editor_vfx_asset.hpp>
#include <hbn/scene/vfx_simulation.hpp>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace hbn::editor {

struct EditorVfxCurveDragState {
    unsigned int canvasId = 0;
    int keyIndex = -1;
    float minValue = 0.0f;
    float maxValue = 1.0f;
};

class EditorVfxEditorWindow {
  public:
    using ApplyToSelectionCallback = std::function<bool(const std::string&, std::string*)>;
    using ReloadGpuCallback = std::function<bool(std::string*)>;

    bool openFile(std::string_view path, std::string* error = nullptr);
    void setVisible(bool visible) noexcept;
    [[nodiscard]] bool visible() const noexcept;
    [[nodiscard]] bool viewportPreviewActive() const noexcept;
    [[nodiscard]] bool viewportPreviewIsolate() const noexcept;
    void setViewportPreview(bool active) noexcept;
    void setViewportPreviewIsolate(bool isolate) noexcept;
    void setViewportPreviewTexture(std::uint64_t textureId, float aspect) noexcept;
    void setAssetRoot(std::string assetRoot);
    void setApplyToSelectionCallback(ApplyToSelectionCallback callback);
    void setReloadGpuCallback(ReloadGpuCallback callback);
    void draw();

    [[nodiscard]] EditorVfxAssetEditor& editor() noexcept;
    [[nodiscard]] const EditorVfxAssetEditor& editor() const noexcept;

  private:
    enum class PendingAction {
        None,
        Close,
        New,
    };

    void drawToolbar();
    void drawFields();
    void drawCurves();
    void drawPreview();
    void drawClosePopup();
    void drawSaveAsPopup();
    void drawAuditPopup();
    void syncPreview();
    void syncNameBuffers();
    void applySave();
    void requestClose();
    void requestNew();
    void beginNewEffect();
    void performPendingAction(PendingAction action);
    void requestSaveAs();
    void setStatus(std::string status);

    EditorVfxAssetEditor editor_;
    hbn::vfx::VfxSimulation preview_;
    std::string status_;
    std::string lastSourcePath_;
    std::string assetRoot_;
    ApplyToSelectionCallback applyToSelection_;
    ReloadGpuCallback reloadGpu_;
    VfxAssetAuditResult audit_;
    char nameBuffer_[160]{};
    char gpuBuffer_[320]{};
    char saveAsBuffer_[512]{};
    bool visible_ = false;
    bool viewportPreview_ = false;
    bool viewportPreviewIsolate_ = false;
    bool closePopupPending_ = false;
    bool saveAsPopupPending_ = false;
    bool auditPopupPending_ = false;
    PendingAction pendingAction_ = PendingAction::None;
    PendingAction afterSaveAction_ = PendingAction::None;
    bool previewPlaying_ = true;
    float previewSpeed_ = 1.0f;
    float previewAccumulator_ = 0.0f;
    unsigned int activeEditId_ = 0;
    EditorVfxCurveDragState curveDrag_;
    std::uint64_t viewportPreviewTexture_ = 0;
    float viewportPreviewAspect_ = 1.0f;
};

} // namespace hbn::editor
