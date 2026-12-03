#include <hbn/editor/editor_profiler.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

namespace hbn::editor {
namespace {

double frameDurationMs(const profile::ProfileFrame& frame) noexcept {
    if (frame.cpuTotalMs > 0.0F) {
        return static_cast<double>(frame.cpuTotalMs);
    }
    float endMs = 0.0F;
    for (std::size_t index = 0; index < frame.scopeCount; ++index) {
        endMs = std::max(endMs, frame.scopes[index].endMs);
    }
    return static_cast<double>(std::max(0.0F, endMs));
}

float scopeDurationMs(const profile::ProfileFrame& frame,
                      const profile::ProfileScopeSample& scope) noexcept {
    if (scope.endMs >= scope.startMs) {
        return scope.endMs - scope.startMs;
    }
    return std::max(0.0F, frame.cpuTotalMs - scope.startMs);
}

float scopeSelfMs(const profile::ProfileFrame& frame, std::size_t index) noexcept {
    if (index >= frame.scopeCount) {
        return 0.0F;
    }
    const profile::ProfileScopeSample& scope = frame.scopes[index];
    float childrenMs = 0.0F;
    for (std::size_t child = index + 1; child < frame.scopeCount; ++child) {
        const profile::ProfileScopeSample& candidate = frame.scopes[child];
        if (candidate.depth <= scope.depth) {
            break;
        }
        if (candidate.depth == scope.depth + 1) {
            childrenMs += scopeDurationMs(frame, candidate);
        }
    }
    return std::max(0.0F, scopeDurationMs(frame, scope) - childrenMs);
}

bool equalsIgnoreCase(std::string_view lhs, std::string_view rhs) noexcept {
    if (lhs.size() != rhs.size()) {
        return false;
    }
    for (std::size_t index = 0; index < lhs.size(); ++index) {
        const auto left = static_cast<unsigned char>(lhs[index]);
        const auto right = static_cast<unsigned char>(rhs[index]);
        if (std::tolower(left) != std::tolower(right)) {
            return false;
        }
    }
    return true;
}

bool containsIgnoreCase(std::string_view text, std::string_view needle) noexcept {
    if (needle.empty()) {
        return true;
    }
    if (needle.size() > text.size()) {
        return false;
    }
    for (std::size_t index = 0; index + needle.size() <= text.size(); ++index) {
        if (equalsIgnoreCase(text.substr(index, needle.size()), needle)) {
            return true;
        }
    }
    return false;
}

bool matchesFilter(const EditorProfilerFilter& filter, const profile::ProfileScopeSample& scope,
                   float durationMs) noexcept {
    if (durationMs + 1.0e-6F < filter.minDurationMs) {
        return false;
    }
    if (filter.category.has_value() && scope.category != *filter.category) {
        return false;
    }
    return containsIgnoreCase(std::string_view(scope.name), filter.name);
}

} // namespace

EditorProfilerModel::EditorProfilerModel(profile::FrameProfiler* profiler) : profiler_(profiler) {
    frames_.reserve(profile::kProfileMaxFrames);
    refresh();
}

void EditorProfilerModel::setProfiler(profile::FrameProfiler* profiler) {
    profiler_ = profiler;
    frames_.clear();
    selectedFrameIndex_.reset();
    viewInitialized_ = false;
    followLatest_ = true;
    if (profiler_ != nullptr) {
        refresh();
    } else {
        timelineStartMs_ = 0.0;
        timelineEndMs_ = 0.0;
        viewStartMs_ = 0.0;
        viewEndMs_ = 0.0;
    }
}

profile::FrameProfiler* EditorProfilerModel::profiler() noexcept { return profiler_; }

const profile::FrameProfiler* EditorProfilerModel::profiler() const noexcept { return profiler_; }

void EditorProfilerModel::refresh() {
    if (profiler_ == nullptr) {
        return;
    }
    rebuildFrames();
    if (frames_.empty()) {
        timelineStartMs_ = 0.0;
        timelineEndMs_ = 0.0;
        viewStartMs_ = 0.0;
        viewEndMs_ = 0.0;
        viewInitialized_ = false;
        selectedFrameIndex_.reset();
        return;
    }
    if (!viewInitialized_ || (followLatest_ && !paused_)) {
        fitLatestInternal();
    }
    if (selectedFrameIndex_.has_value() && findFrame(*selectedFrameIndex_) == nullptr) {
        selectedFrameIndex_.reset();
    }
}

void EditorProfilerModel::setFrames(const profile::ProfileFrame* const* frames,
                                    const std::size_t count) {
    frames_.clear();
    if (frames != nullptr) {
        frames_.reserve(count);
        for (std::size_t index = 0; index < count; ++index) {
            if (frames[index] != nullptr) {
                frames_.push_back(frames[index]);
            }
        }
    }
    rebuildTimeline();
    selectedFrameIndex_.reset();
    viewInitialized_ = false;
    followLatest_ = true;
    paused_ = false;
    if (frames_.empty()) {
        viewStartMs_ = 0.0;
        viewEndMs_ = 0.0;
    } else {
        fitLatestInternal();
    }
}

void EditorProfilerModel::setPaused(const bool paused) noexcept { paused_ = paused; }

bool EditorProfilerModel::paused() const noexcept { return paused_; }

void EditorProfilerModel::setEnabled(const bool enabled) noexcept {
    if (profiler_ != nullptr) {
        profiler_->setEnabled(enabled);
    }
}

bool EditorProfilerModel::enabled() const noexcept {
    return profiler_ != nullptr && profiler_->enabled();
}

void EditorProfilerModel::clear() {
    if (profiler_ != nullptr) {
        profiler_->clear();
    }
    frames_.clear();
    selectedFrameIndex_.reset();
    timelineStartMs_ = 0.0;
    timelineEndMs_ = 0.0;
    viewStartMs_ = 0.0;
    viewEndMs_ = 0.0;
    viewInitialized_ = false;
    followLatest_ = true;
}

void EditorProfilerModel::setFilter(EditorProfilerFilter filter) {
    filter.minDurationMs = std::max(0.0F, filter.minDurationMs);
    filter_ = std::move(filter);
}

const EditorProfilerFilter& EditorProfilerModel::filter() const noexcept { return filter_; }

void EditorProfilerModel::selectFrame(const std::uint64_t frameIndex) noexcept {
    if (findFrame(frameIndex) != nullptr) {
        selectedFrameIndex_ = frameIndex;
        followLatest_ = false;
    }
}

void EditorProfilerModel::selectFrameAt(const double absoluteMs) noexcept {
    if (frames_.empty() || !std::isfinite(absoluteMs)) {
        clearSelection();
        return;
    }
    const profile::ProfileFrame* candidate = frames_.front();
    for (const profile::ProfileFrame* frame : frames_) {
        const double startMs = frame->absoluteStartMs;
        const double endMs = startMs + frameDurationMs(*frame);
        if (absoluteMs >= startMs && absoluteMs <= endMs) {
            candidate = frame;
            break;
        }
        if (startMs <= absoluteMs) {
            candidate = frame;
        }
    }
    selectedFrameIndex_ = candidate->frameIndex;
    followLatest_ = false;
}

void EditorProfilerModel::clearSelection() noexcept { selectedFrameIndex_.reset(); }

const profile::ProfileFrame* EditorProfilerModel::selectedFrame() const noexcept {
    if (!selectedFrameIndex_.has_value()) {
        return nullptr;
    }
    return findFrame(*selectedFrameIndex_);
}

std::optional<std::uint64_t> EditorProfilerModel::selectedFrameIndex() const noexcept {
    return selectedFrameIndex_;
}

void EditorProfilerModel::setViewRange(const double startMs, const double endMs) {
    if (!std::isfinite(startMs) || !std::isfinite(endMs)) {
        return;
    }
    double normalizedStart = std::min(startMs, endMs);
    double normalizedEnd = std::max(startMs, endMs);
    if (normalizedEnd - normalizedStart < 1.0e-2) {
        normalizedEnd = normalizedStart + 1.0e-2;
    }
    viewStartMs_ = normalizedStart;
    viewEndMs_ = normalizedEnd;
    viewInitialized_ = true;
    followLatest_ = false;
}

void EditorProfilerModel::zoom(const double factor, const double anchorMs) {
    if (!std::isfinite(factor) || factor <= 0.0 || !viewInitialized_) {
        return;
    }
    const double spanMs = viewEndMs_ - viewStartMs_;
    if (spanMs <= 0.0) {
        return;
    }
    const double ratio = std::clamp((anchorMs - viewStartMs_) / spanMs, 0.0, 1.0);
    const double newSpanMs = std::clamp(spanMs * factor, 1.0e-2, 3.6e6);
    const double startMs = anchorMs - ratio * newSpanMs;
    setViewRange(startMs, startMs + newSpanMs);
}

void EditorProfilerModel::pan(const double deltaMs) {
    if (!viewInitialized_ || !std::isfinite(deltaMs)) {
        return;
    }
    setViewRange(viewStartMs_ + deltaMs, viewEndMs_ + deltaMs);
}

void EditorProfilerModel::fitAll() {
    if (frames_.empty()) {
        viewStartMs_ = 0.0;
        viewEndMs_ = 0.0;
        viewInitialized_ = false;
        return;
    }
    viewStartMs_ = timelineStartMs_;
    viewEndMs_ = timelineEndMs_;
    if (viewEndMs_ - viewStartMs_ < 1.0e-2) {
        viewEndMs_ = viewStartMs_ + 1.0e-2;
    }
    viewInitialized_ = true;
    followLatest_ = false;
}

void EditorProfilerModel::fitLatest() { fitLatestInternal(); }

double EditorProfilerModel::viewStartMs() const noexcept { return viewStartMs_; }

double EditorProfilerModel::viewEndMs() const noexcept { return viewEndMs_; }

double EditorProfilerModel::timelineStartMs() const noexcept { return timelineStartMs_; }

double EditorProfilerModel::timelineEndMs() const noexcept { return timelineEndMs_; }

bool EditorProfilerModel::topLevelOnly() const noexcept {
    return viewEndMs_ - viewStartMs_ >= kFarZoomThresholdMs;
}

std::vector<EditorProfilerFrameView> EditorProfilerModel::frames() const {
    std::vector<EditorProfilerFrameView> result;
    result.reserve(frames_.size());
    for (const profile::ProfileFrame* frame : frames_) {
        EditorProfilerFrameView view;
        view.frame = frame;
        view.startMs = frame->absoluteStartMs;
        view.endMs = view.startMs + frameDurationMs(*frame);
        view.selected =
            selectedFrameIndex_.has_value() && *selectedFrameIndex_ == frame->frameIndex;
        result.push_back(view);
    }
    return result;
}

std::vector<EditorProfilerFrameView> EditorProfilerModel::visibleFrames() const {
    std::vector<EditorProfilerFrameView> result;
    result.reserve(frames_.size());
    for (const profile::ProfileFrame* frame : frames_) {
        const double startMs = frame->absoluteStartMs;
        const double endMs = startMs + frameDurationMs(*frame);
        if (endMs < viewStartMs_ || startMs > viewEndMs_) {
            continue;
        }
        EditorProfilerFrameView view;
        view.frame = frame;
        view.startMs = startMs;
        view.endMs = endMs;
        view.selected =
            selectedFrameIndex_.has_value() && *selectedFrameIndex_ == frame->frameIndex;
        result.push_back(view);
    }
    return result;
}

std::vector<EditorProfilerScopeView> EditorProfilerModel::timelineScopes() const {
    std::vector<EditorProfilerScopeView> result;
    const bool topOnly = topLevelOnly();
    for (const profile::ProfileFrame* frame : frames_) {
        for (std::size_t index = 0; index < frame->scopeCount; ++index) {
            const profile::ProfileScopeSample& scope = frame->scopes[index];
            if (topOnly && scope.depth != 0) {
                continue;
            }
            const float durationMs = scopeDurationMs(*frame, scope);
            if (!matchesFilter(filter_, scope, durationMs)) {
                continue;
            }
            EditorProfilerScopeView view;
            view.frame = frame;
            view.scope = &scope;
            view.startMs = frame->absoluteStartMs + static_cast<double>(scope.startMs);
            view.endMs = frame->absoluteStartMs + static_cast<double>(scope.startMs) +
                         static_cast<double>(durationMs);
            if (view.endMs < viewStartMs_ || view.startMs > viewEndMs_) {
                continue;
            }
            view.totalMs = durationMs;
            view.selfMs = scopeSelfMs(*frame, index);
            result.push_back(view);
        }
    }
    return result;
}

std::vector<EditorProfilerScopeView> EditorProfilerModel::topScopes(const std::size_t maxCount,
                                                                    const bool bySelf) const {
    std::vector<EditorProfilerScopeView> result;
    const profile::ProfileFrame* frame = selectedFrame();
    if (frame == nullptr || maxCount == 0) {
        return result;
    }
    result.reserve(frame->scopeCount);
    for (std::size_t index = 0; index < frame->scopeCount; ++index) {
        const profile::ProfileScopeSample& scope = frame->scopes[index];
        const float durationMs = scopeDurationMs(*frame, scope);
        if (!matchesFilter(filter_, scope, durationMs)) {
            continue;
        }
        EditorProfilerScopeView view;
        view.frame = frame;
        view.scope = &scope;
        view.startMs = frame->absoluteStartMs + static_cast<double>(scope.startMs);
        view.endMs = view.startMs + static_cast<double>(durationMs);
        view.totalMs = durationMs;
        view.selfMs = scopeSelfMs(*frame, index);
        result.push_back(view);
    }
    std::stable_sort(
        result.begin(), result.end(),
        [bySelf](const EditorProfilerScopeView& lhs, const EditorProfilerScopeView& rhs) {
            return bySelf ? lhs.selfMs > rhs.selfMs : lhs.totalMs > rhs.totalMs;
        });
    if (result.size() > maxCount) {
        result.resize(maxCount);
    }
    return result;
}

std::size_t EditorProfilerModel::visibleFrameCount() const noexcept {
    std::size_t count = 0;
    for (const profile::ProfileFrame* frame : frames_) {
        const double startMs = frame->absoluteStartMs;
        const double endMs = startMs + frameDurationMs(*frame);
        if (endMs >= viewStartMs_ && startMs <= viewEndMs_) {
            ++count;
        }
    }
    return count;
}

const profile::ProfileFrame*
EditorProfilerModel::findFrame(const std::uint64_t frameIndex) const noexcept {
    for (const profile::ProfileFrame* frame : frames_) {
        if (frame->frameIndex == frameIndex) {
            return frame;
        }
    }
    return nullptr;
}

void EditorProfilerModel::rebuildFrames() {
    frames_.clear();
    if (profiler_ == nullptr) {
        return;
    }
    const profile::FrameProfiler::FrameRange range = profiler_->frames();
    frames_.reserve(range.size());
    for (const profile::ProfileFrame& frame : range) {
        frames_.push_back(&frame);
    }
    rebuildTimeline();
}

void EditorProfilerModel::rebuildTimeline() {
    if (frames_.empty()) {
        timelineStartMs_ = 0.0;
        timelineEndMs_ = 0.0;
        return;
    }
    timelineStartMs_ = frames_.front()->absoluteStartMs;
    timelineEndMs_ = timelineStartMs_;
    for (const profile::ProfileFrame* frame : frames_) {
        timelineEndMs_ = std::max(timelineEndMs_, frame->absoluteStartMs + frameDurationMs(*frame));
    }
}

void EditorProfilerModel::fitLatestInternal() {
    if (frames_.empty()) {
        viewStartMs_ = 0.0;
        viewEndMs_ = 0.0;
        viewInitialized_ = false;
        return;
    }
    viewEndMs_ = timelineEndMs_;
    viewStartMs_ = std::max(timelineStartMs_, viewEndMs_ - 1000.0);
    if (viewEndMs_ - viewStartMs_ < 1.0e-2) {
        viewStartMs_ = timelineStartMs_;
        viewEndMs_ = viewStartMs_ + 1.0e-2;
    }
    viewInitialized_ = true;
    followLatest_ = true;
}

} // namespace hbn::editor
