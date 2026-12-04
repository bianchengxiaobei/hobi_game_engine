#pragma once

#include <hbn/editor/editor_timeline_document.hpp>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::editor {

// Extended lane styling for a track kind. hasColor lets a plugin override the
// built-in clip color; label replaces the track kind label when non-empty.
struct TimelineLaneStyle {
    float color[4] = {0.0F, 0.0F, 0.0F, 0.0F};
    bool hasColor = false;
    std::string label;
};

// Inspector callbacks run on the editor main thread inside an active ImGui
// frame. The public header does not expose ImGui types; plugins include their
// own UI headers and draw from the callback.
using TimelineTrackInspectorFn = void (*)(void* user, const TimelineTrackInfo& track);
using TimelineClipInspectorFn = void (*)(void* user, const TimelineClipInfo& clip);

struct TimelineTrackInspector {
    void* user = nullptr;
    TimelineTrackInspectorFn draw = nullptr;

    [[nodiscard]] explicit operator bool() const noexcept { return draw != nullptr; }
};

struct TimelineClipInspector {
    void* user = nullptr;
    TimelineClipInspectorFn draw = nullptr;

    [[nodiscard]] explicit operator bool() const noexcept { return draw != nullptr; }
};

// Editor-only registry for custom track/clip inspectors and lane styles. The
// registry never changes TimelineCpp runtime data; it only affects how the
// native Timeline window labels, colors and extends the selected inspector.
// Registrations are keyed by track.kind and clip.asset.type. Editor main-thread
// only; entries remain valid until the matching unregister/clear call.
class EditorTimelineExtensionRegistry {
  public:
    bool registerTrackInspector(std::string kind, void* user, TimelineTrackInspectorFn draw,
                                std::string* error = nullptr);
    bool unregisterTrackInspector(std::string_view kind);
    [[nodiscard]] const TimelineTrackInspector* findTrackInspector(std::string_view kind) const;
    [[nodiscard]] std::size_t trackInspectorCount() const noexcept;

    bool registerClipInspector(std::string assetType, void* user, TimelineClipInspectorFn draw,
                               std::string* error = nullptr);
    bool unregisterClipInspector(std::string_view assetType);
    [[nodiscard]] const TimelineClipInspector* findClipInspector(std::string_view assetType) const;
    [[nodiscard]] std::size_t clipInspectorCount() const noexcept;

    bool registerLaneStyle(std::string kind, TimelineLaneStyle style, std::string* error = nullptr);
    bool unregisterLaneStyle(std::string_view kind);
    [[nodiscard]] const TimelineLaneStyle* findLaneStyle(std::string_view kind) const;
    [[nodiscard]] std::size_t laneStyleCount() const noexcept;

    void clear() noexcept;

  private:
    struct TrackInspectorEntry {
        std::string kind;
        TimelineTrackInspector inspector;
    };
    struct ClipInspectorEntry {
        std::string assetType;
        TimelineClipInspector inspector;
    };
    struct LaneStyleEntry {
        std::string kind;
        TimelineLaneStyle style;
    };

    std::vector<TrackInspectorEntry> trackInspectors_;
    std::vector<ClipInspectorEntry> clipInspectors_;
    std::vector<LaneStyleEntry> laneStyles_;
};

} // namespace hbn::editor
