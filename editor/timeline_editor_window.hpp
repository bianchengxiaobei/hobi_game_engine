#pragma once

#include <hbn/editor/editor_timeline_curves.hpp>
#include <hbn/editor/editor_timeline_document.hpp>
#include <hbn/editor/editor_timeline_preview.hpp>
#include <hbn/editor/editor_timeline_recording.hpp>
#include <hbn/editor/editor_timeline_waveform.hpp>
#include <hbn/editor/timeline_extensions.hpp>

#include <array>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace hbn {
class World;
namespace asset {
class AssetService;
}
} // namespace hbn

namespace hbn::platform {
class IFileSystem;
}

namespace hbn::editor {

// Native Timeline editor window. It owns the editable TimelineCpp JSON
// document and exposes the core TL-090 editing surface: bindings, track tree,
// clip and marker placement/move/delete, undo/redo and validation. Opening a
// timeline auto-loads the first track.curves sidecar relative to the timeline
// file. Wired into editor/main.cpp via Tools > Timeline editor.
class EditorTimelineWindow {
  public:
    void setVisible(bool visible) noexcept;
    [[nodiscard]] bool visible() const noexcept;
    void setFileSystem(platform::IFileSystem* files) noexcept;
    // Optional editor-only plugins for lane styles and track/clip inspectors.
    void setExtensions(EditorTimelineExtensionRegistry* extensions) noexcept;

    // Captures one frame into the active recording session. The window starts
    // and stops the take but never resolves entities itself.
    void setRecordSampler(TimelineRecordingSampler sampler);
    bool startRecording(std::string* error = nullptr);
    bool stopRecording(std::string* error = nullptr);
    void cancelRecording() noexcept;
    [[nodiscard]] bool recording() const noexcept;

    // Optional preview transport. The source callback must return the World the
    // Timeline bindings belong to; asset lookups are resolved at preview start.
    void setPreviewSource(std::function<World&()> source,
                          std::function<asset::AssetService*()> assets, std::string sourceRoot);
    [[nodiscard]] bool previewActive() const noexcept;
    [[nodiscard]] World* previewWorld() noexcept;
    [[nodiscard]] const std::vector<timeline::TimelineAudioEvent>&
    previewAudioEvents() const noexcept;
    // Starts/continues transport. With a preview source this builds or resumes
    // the isolated preview; without one it falls back to editor-local playback.
    bool playPreview(std::string* error = nullptr);

    bool createNew(std::string name = {});
    bool openFile(std::string_view path, platform::IFileSystem& files,
                  std::string* error = nullptr);
    bool saveToFile(std::string_view path, platform::IFileSystem& files,
                    std::string* error = nullptr);

    [[nodiscard]] TimelineDocument& document() noexcept;
    [[nodiscard]] const TimelineDocument& document() const noexcept;

    void draw();

  private:
    void drawToolbar();
    void drawTree();
    void drawCanvas();
    void handleShortcuts();
    void splitSelectedClip();
    void duplicateSelectedClip();
    void syncNameBuffer();
    void drawExtensionInspectors();
    void syncTrackRename();
    void syncClipBlendEditors();
    void syncClipPatchEditor();
    void drawClipPatchEditor();
    void syncWaveformPath();
    void autoLoadWaveformForClip(int clipIndex);
    void syncInfiniteClipEditor();
    void drawInfiniteClipEditor(int trackIndex);
    void drawNestedTimelineEditor(int trackIndex);
    void sampleRecordingFrame();
    void syncMatchTargetEditor();
    void drawMatchTargetEditor(int trackIndex);
    void selectCurveChannel(int index);
    void syncCurveEditors();
    bool startPreview(std::string* error);
    void stopPreview() noexcept;
    void togglePlayback();
    void seekPlayhead(double time);
    void stepPlayhead(double amount);
    [[nodiscard]] std::vector<PersistentId> resolvePreviewBindings() const;
    [[nodiscard]] bool isTrackLocked(int index) const;
    [[nodiscard]] bool isClipLocked(int index) const;
    [[nodiscard]] double timelineEnd() const;
    void selectTrack(int index);
    void selectClip(int index);
    void toggleClipSelection(int index);
    void selectMarker(int index);
    void clearSelection();
    [[nodiscard]] bool isClipSelected(int index) const;
    [[nodiscard]] bool hasLockedClipSelection() const;

    TimelineDocument document_;
    TimelineCurveDocument curveDocument_;
    TimelineWaveformDocument waveformDocument_;
    TimelineRecordingController recordingController_;
    TimelineRecordingSampler recordSampler_;
    EditorTimelinePreview preview_;
    std::function<World&()> previewSource_;
    std::function<asset::AssetService*()> previewAssets_;
    std::string previewSourceRoot_;
    platform::IFileSystem* files_ = nullptr;
    EditorTimelineExtensionRegistry* extensions_ = nullptr;
    std::string status_;
    bool visible_ = false;
    bool windowPlaced_ = false;

    int selectedBinding_ = -1;
    int selectedTrack_ = -1;
    int selectedClip_ = -1;
    int selectedMarker_ = -1;
    std::unordered_set<int> clipSelection_;
    std::unordered_set<int> lockedTracks_;

    float pixelsPerSecond_ = 80.0F;
    double playhead_ = 0.0;
    bool playing_ = false;
    bool showFrames_ = false;
    float canvasViewportWidth_ = 800.0F;
    float gapDuration_ = 1.0F;

    bool clipDragActive_ = false;
    bool clipDragGroup_ = false;
    int clipDragIndex_ = -1;
    float clipDragMouseX_ = 0.0F;
    double clipDragStart_ = 0.0;
    double clipDragPreview_ = 0.0;

    int trimClip_ = -1;
    int trimEdge_ = 0;
    float trimMouseX_ = 0.0F;
    double trimOriginalStart_ = 0.0;
    double trimOriginalEnd_ = 0.0;
    double trimPreviewStart_ = 0.0;
    double trimPreviewEnd_ = 0.0;

    bool markerDragActive_ = false;
    int markerDragIndex_ = -1;
    float markerDragMouseX_ = 0.0F;
    double markerDragTime_ = 0.0;
    double markerDragPreview_ = 0.0;

    std::array<char, 512> pathBuffer_{};
    std::array<char, 128> nameBuffer_{};
    std::array<char, 128> bindingName_{"Binding"};
    std::array<char, 128> bindingKind_{"gameObject"};
    std::array<char, 128> trackName_{"Track"};
    std::array<char, 128> trackRename_{};
    std::array<float, 3> trackOffsetPosition_{0.0F, 0.0F, 0.0F};
    std::array<float, 3> trackOffsetEuler_{0.0F, 0.0F, 0.0F};
    std::array<char, 512> infiniteClipPath_{"clips/idle.ab"};
    int infiniteClipLoop_ = 2;
    bool infiniteRemoveStartOffset_ = true;
    bool infiniteApplyFootIK_ = true;
    std::array<float, 3> infiniteClipPosition_{0.0F, 0.0F, 0.0F};
    std::array<float, 3> infiniteClipEuler_{0.0F, 0.0F, 0.0F};
    std::array<bool, 6> matchTargetFieldsEdit_{true, true, true, true, true, true};

    int selectedCurve_ = -1;
    std::array<char, 512> curvePathBuffer_{};
    std::array<char, 512> clipExportPath_{"clips/recorded.ab"};
    std::array<char, 128> curvePathEdit_{};
    std::array<char, 128> curveAttributeEdit_{};
    std::array<char, 128> curvePathNameEdit_{};
    std::array<char, 128> curveAttributeNameEdit_{};
    std::array<char, 128> curveNewPath_{"LocalTransform"};
    std::array<char, 128> curveNewAttribute_{"position.x"};
    float curveDurationEdit_ = 0.0F;
    std::vector<TimelineCurveKey> curveKeysEdit_;
    std::array<char, 128> trackKind_{"animation"};
    std::array<char, 128> clipName_{"Clip"};
    std::array<char, 128> markerType_{"signal"};
    std::array<char, 128> markerSignal_{"signals/marker"};
    std::array<char, 128> markerEditTypeId_{};
    int markerEditFlags_ = 0;

    float blendInDurationEdit_ = 0.0F;
    float blendOutDurationEdit_ = 0.0F;
    float easeInEdit_ = 0.0F;
    float easeOutEdit_ = 0.0F;
    float clipStartEdit_ = 0.0F;
    float clipDurationEdit_ = 1.0F;
    float clipInEdit_ = 0.0F;
    float clipTimeScaleEdit_ = 1.0F;
    std::array<char, 128> clipAssetType_{"animationClip"};
    std::array<char, 512> clipAssetPath_{};
    std::array<char, 512> waveformPathBuffer_{};
    int preExtrapolationEdit_ = 0;
    int postExtrapolationEdit_ = 0;
    std::vector<TimelineCurveKey> blendInEdit_;
    std::vector<TimelineCurveKey> blendOutEdit_;
};

} // namespace hbn::editor
