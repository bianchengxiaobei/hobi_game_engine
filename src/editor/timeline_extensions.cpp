#include <hbn/editor/timeline_extensions.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

namespace hbn::editor {
namespace {

void setError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

void clearError(std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
}

bool emptyKey(const std::string_view value) { return value.empty(); }

} // namespace

bool EditorTimelineExtensionRegistry::registerTrackInspector(std::string kind, void* user,
                                                             const TimelineTrackInspectorFn draw,
                                                             std::string* error) {
    if (emptyKey(kind)) {
        setError(error, "track inspector kind must not be empty");
        return false;
    }
    if (draw == nullptr) {
        setError(error, "track inspector callback must not be null");
        return false;
    }
    if (findTrackInspector(kind) != nullptr) {
        setError(error, "track inspector already registered for " + kind);
        return false;
    }
    trackInspectors_.push_back(
        TrackInspectorEntry{std::move(kind), TimelineTrackInspector{user, draw}});
    clearError(error);
    return true;
}

bool EditorTimelineExtensionRegistry::unregisterTrackInspector(const std::string_view kind) {
    const auto found =
        std::find_if(trackInspectors_.begin(), trackInspectors_.end(),
                     [kind](const TrackInspectorEntry& entry) { return entry.kind == kind; });
    if (found == trackInspectors_.end()) {
        return false;
    }
    trackInspectors_.erase(found);
    return true;
}

const TimelineTrackInspector*
EditorTimelineExtensionRegistry::findTrackInspector(const std::string_view kind) const {
    const auto found =
        std::find_if(trackInspectors_.begin(), trackInspectors_.end(),
                     [kind](const TrackInspectorEntry& entry) { return entry.kind == kind; });
    return found != trackInspectors_.end() ? &found->inspector : nullptr;
}

std::size_t EditorTimelineExtensionRegistry::trackInspectorCount() const noexcept {
    return trackInspectors_.size();
}

bool EditorTimelineExtensionRegistry::registerClipInspector(std::string assetType, void* user,
                                                            const TimelineClipInspectorFn draw,
                                                            std::string* error) {
    if (emptyKey(assetType)) {
        setError(error, "clip inspector asset type must not be empty");
        return false;
    }
    if (draw == nullptr) {
        setError(error, "clip inspector callback must not be null");
        return false;
    }
    if (findClipInspector(assetType) != nullptr) {
        setError(error, "clip inspector already registered for " + assetType);
        return false;
    }
    clipInspectors_.push_back(
        ClipInspectorEntry{std::move(assetType), TimelineClipInspector{user, draw}});
    clearError(error);
    return true;
}

bool EditorTimelineExtensionRegistry::unregisterClipInspector(const std::string_view assetType) {
    const auto found = std::find_if(
        clipInspectors_.begin(), clipInspectors_.end(),
        [assetType](const ClipInspectorEntry& entry) { return entry.assetType == assetType; });
    if (found == clipInspectors_.end()) {
        return false;
    }
    clipInspectors_.erase(found);
    return true;
}

const TimelineClipInspector*
EditorTimelineExtensionRegistry::findClipInspector(const std::string_view assetType) const {
    const auto found = std::find_if(
        clipInspectors_.begin(), clipInspectors_.end(),
        [assetType](const ClipInspectorEntry& entry) { return entry.assetType == assetType; });
    return found != clipInspectors_.end() ? &found->inspector : nullptr;
}

std::size_t EditorTimelineExtensionRegistry::clipInspectorCount() const noexcept {
    return clipInspectors_.size();
}

bool EditorTimelineExtensionRegistry::registerLaneStyle(std::string kind, TimelineLaneStyle style,
                                                        std::string* error) {
    if (emptyKey(kind)) {
        setError(error, "lane style kind must not be empty");
        return false;
    }
    if (!style.hasColor && style.label.empty()) {
        setError(error, "lane style needs a color or a label");
        return false;
    }
    for (const float component : style.color) {
        if (!std::isfinite(component)) {
            setError(error, "lane style color must be finite");
            return false;
        }
    }
    if (findLaneStyle(kind) != nullptr) {
        setError(error, "lane style already registered for " + kind);
        return false;
    }
    laneStyles_.push_back(LaneStyleEntry{std::move(kind), std::move(style)});
    clearError(error);
    return true;
}

bool EditorTimelineExtensionRegistry::unregisterLaneStyle(const std::string_view kind) {
    const auto found =
        std::find_if(laneStyles_.begin(), laneStyles_.end(),
                     [kind](const LaneStyleEntry& entry) { return entry.kind == kind; });
    if (found == laneStyles_.end()) {
        return false;
    }
    laneStyles_.erase(found);
    return true;
}

const TimelineLaneStyle*
EditorTimelineExtensionRegistry::findLaneStyle(const std::string_view kind) const {
    const auto found =
        std::find_if(laneStyles_.begin(), laneStyles_.end(),
                     [kind](const LaneStyleEntry& entry) { return entry.kind == kind; });
    return found != laneStyles_.end() ? &found->style : nullptr;
}

std::size_t EditorTimelineExtensionRegistry::laneStyleCount() const noexcept {
    return laneStyles_.size();
}

void EditorTimelineExtensionRegistry::clear() noexcept {
    trackInspectors_.clear();
    clipInspectors_.clear();
    laneStyles_.clear();
}

} // namespace hbn::editor
