#pragma once

#include <hbn/core/frame_profiler.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace hbn::editor {

struct EditorProfilerFilter {
    std::string name;
    std::optional<profile::ProfileCategory> category;
    float minDurationMs = 0.0f;
};

struct EditorProfilerFrameView {
    const profile::ProfileFrame* frame = nullptr;
    double startMs = 0.0;
    double endMs = 0.0;
    bool selected = false;
};

struct EditorProfilerScopeView {
    const profile::ProfileFrame* frame = nullptr;
    const profile::ProfileScopeSample* scope = nullptr;
    double startMs = 0.0;
    double endMs = 0.0;
    float totalMs = 0.0f;
    float selfMs = 0.0f;
};

class EditorProfilerModel {
  public:
    static constexpr double kFarZoomThresholdMs = 250.0;

    EditorProfilerModel() = default;
    explicit EditorProfilerModel(profile::FrameProfiler* profiler);

    void setProfiler(profile::FrameProfiler* profiler);
    profile::FrameProfiler* profiler() noexcept;
    const profile::FrameProfiler* profiler() const noexcept;

    void refresh();
    void setFrames(const profile::ProfileFrame* const* frames, std::size_t count);

    void setPaused(bool paused) noexcept;
    bool paused() const noexcept;

    void setEnabled(bool enabled) noexcept;
    bool enabled() const noexcept;
    void clear();

    void setFilter(EditorProfilerFilter filter);
    const EditorProfilerFilter& filter() const noexcept;

    void selectFrame(std::uint64_t frameIndex) noexcept;
    void selectFrameAt(double absoluteMs) noexcept;
    void clearSelection() noexcept;
    const profile::ProfileFrame* selectedFrame() const noexcept;
    std::optional<std::uint64_t> selectedFrameIndex() const noexcept;

    void setViewRange(double startMs, double endMs);
    void zoom(double factor, double anchorMs);
    void pan(double deltaMs);
    void fitAll();
    void fitLatest();
    double viewStartMs() const noexcept;
    double viewEndMs() const noexcept;
    double timelineStartMs() const noexcept;
    double timelineEndMs() const noexcept;
    bool topLevelOnly() const noexcept;

    std::vector<EditorProfilerFrameView> frames() const;
    std::vector<EditorProfilerFrameView> visibleFrames() const;
    std::vector<EditorProfilerScopeView> timelineScopes() const;
    std::vector<EditorProfilerScopeView> topScopes(std::size_t maxCount, bool bySelf) const;
    std::size_t visibleFrameCount() const noexcept;

  private:
    const profile::ProfileFrame* findFrame(std::uint64_t frameIndex) const noexcept;
    void rebuildFrames();
    void rebuildTimeline();
    void fitLatestInternal();

    profile::FrameProfiler* profiler_ = nullptr;
    std::vector<const profile::ProfileFrame*> frames_;
    EditorProfilerFilter filter_;
    std::optional<std::uint64_t> selectedFrameIndex_;
    double viewStartMs_ = 0.0;
    double viewEndMs_ = 0.0;
    double timelineStartMs_ = 0.0;
    double timelineEndMs_ = 0.0;
    bool viewInitialized_ = false;
    bool followLatest_ = true;
    bool paused_ = false;
};

} // namespace hbn::editor
