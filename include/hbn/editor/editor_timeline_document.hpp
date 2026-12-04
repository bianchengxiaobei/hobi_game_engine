#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::platform {
class IFileSystem;
}

namespace hbn::editor {

enum class TimelineIssueSeverity : std::uint8_t {
    Warning,
    Error,
};

struct TimelineValidationIssue {
    TimelineIssueSeverity severity = TimelineIssueSeverity::Error;
    std::string code;
    std::string message;
};

struct TimelineValidationReport {
    std::vector<TimelineValidationIssue> issues;

    [[nodiscard]] bool ok() const noexcept;
    [[nodiscard]] std::size_t errorCount() const noexcept;
    [[nodiscard]] std::size_t warningCount() const noexcept;
};

struct TimelineDocumentSummary {
    int version = 0;
    std::string name;
    double duration = 0.0;
    double frameRate = 60.0;
    std::size_t bindings = 0;
    std::size_t tracks = 0;
    std::size_t clips = 0;
    std::size_t markers = 0;
};

struct TimelineBindingInfo {
    int index = 0;
    std::string name;
    std::string kind;
};

struct TimelineTrackInfo {
    int index = 0;
    int parent = -1;
    std::string kind;
    std::string name;
    int binding = -1;
    bool muted = false;
    bool hasOffset = false;
    std::array<double, 3> offsetPosition{0.0, 0.0, 0.0};
    std::array<double, 3> offsetEuler{0.0, 0.0, 0.0};
    // Runtime track.curves sidecar path (empty when the track has none).
    std::string curves;
    // Runtime nested Timeline path (params.nestedTimeline / params.timeline).
    std::string nestedTimeline;
    // Runtime params.infiniteClip (animation tracks; no clips may coexist).
    bool hasInfiniteClip = false;
    std::string infiniteClipPath;
    std::string infiniteClipLoop;
    bool infiniteRemoveStartOffset = true;
    bool infiniteApplyFootIK = true;
    std::array<double, 3> infiniteClipPosition{0.0, 0.0, 0.0};
    std::array<double, 3> infiniteClipEuler{0.0, 0.0, 0.0};
    std::vector<int> clips;
    // Runtime params.matchTargetFields bitmask (PositionX..RotationZ); 0x3F is
    // the runtime default when the field is absent.
    std::uint32_t matchTargetFields = 0x3F;
};

struct TimelineCurveKey {
    double time = 0.0;
    double value = 0.0;
    double inTangent = 0.0;
    double outTangent = 0.0;
};

struct TimelineClipInfo {
    int index = 0;
    int track = 0;
    std::string displayName;
    double start = 0.0;
    double duration = 0.0;
    double clipIn = 0.0;
    double timeScale = 1.0;
    double blendInDuration = 0.0;
    double blendOutDuration = 0.0;
    double easeInDuration = 0.0;
    double easeOutDuration = 0.0;
    std::string preExtrapolation = "none";
    std::string postExtrapolation = "none";
    std::vector<TimelineCurveKey> blendIn;
    std::vector<TimelineCurveKey> blendOut;
    std::string assetType;
    // First recognized source path in the clip asset object (clip/prefab/
    // sourceGameObject/signal/timeline/path); empty when absent.
    std::string assetPath;
};

struct TimelineMarkerInfo {
    int index = 0;
    int track = 0;
    double time = 0.0;
    std::string type;
    std::string signal;
    std::string typeId;
    int flags = 0;
};

// Owns one editable TimelineCpp JSON document. The parsed DOM is the source of
// truth: saving serializes it unchanged, so unknown fields and editor-only
// blocks survive a load/save roundtrip. Loads are transactional; a failed load
// leaves the current document untouched. File saves go through a temporary file
// and replace the target atomically.
//
// Structural edits keep binding/track/clip/marker indices contiguous and rebuild
// track.clip lists, so a saved document always passes validate(). Edits are
// reversible through bounded document-level undo snapshots; timeline sizes at
// this milestone keep a snapshot-based history acceptable. Editor main-thread
// only.
class TimelineDocument {
  public:
    explicit TimelineDocument(std::size_t undoLimit = 64);
    ~TimelineDocument();

    TimelineDocument(const TimelineDocument&) = delete;
    TimelineDocument& operator=(const TimelineDocument&) = delete;
    TimelineDocument(TimelineDocument&&) noexcept;
    TimelineDocument& operator=(TimelineDocument&&) noexcept;

    // Replaces the document with an empty TimelineCpp document. Passing an
    // empty name keeps the TimelineCpp default name.
    bool createNew(std::string name = {}, std::string* error = nullptr);

    bool loadFromText(std::string_view text, std::string* error = nullptr);
    bool loadFromFile(std::string_view path, platform::IFileSystem& files,
                      std::string* error = nullptr);

    // Returns the pretty (or compact) JSON text, or an empty string when no
    // document is open.
    [[nodiscard]] std::string toText(bool pretty = true) const;

    bool saveToFile(std::string_view path, platform::IFileSystem& files, bool pretty = true,
                    std::string* error = nullptr) const;

    [[nodiscard]] bool isOpen() const noexcept;
    [[nodiscard]] bool isDirty() const noexcept;
    [[nodiscard]] const std::string& path() const noexcept;
    [[nodiscard]] TimelineDocumentSummary summary() const;

    [[nodiscard]] bool canUndo() const noexcept;
    [[nodiscard]] bool canRedo() const noexcept;
    bool undo();
    bool redo();
    void clearEditHistory();

    bool setName(std::string name, std::string* error = nullptr);
    bool setDuration(double duration, std::string* error = nullptr);

    [[nodiscard]] const std::vector<TimelineBindingInfo>& bindings() const noexcept;
    [[nodiscard]] const std::vector<TimelineTrackInfo>& tracks() const noexcept;
    [[nodiscard]] const std::vector<TimelineClipInfo>& clips() const noexcept;
    [[nodiscard]] const std::vector<TimelineMarkerInfo>& markers() const noexcept;

    // Structural edits return the new index, or -1 on failure. References are
    // validated: a track binding must exist or be -1, and clips/markers must
    // reference an existing track.
    int addBinding(std::string name, std::string kind, std::string* error = nullptr);
    bool removeBinding(int index, std::string* error = nullptr);
    bool updateBinding(int index, std::string name, std::string kind, std::string* error = nullptr);

    int addTrack(std::string kind, std::string name, int binding = -1,
                 std::string* error = nullptr);
    // Adds an animation override track under `parent`. The child shares the
    // parent binding; runtime subtracks layer over the parent's animation.
    int addSubTrack(int parent, std::string name, std::string* error = nullptr);
    bool removeTrack(int index, std::string* error = nullptr);
    bool updateTrack(int index, std::string name, int binding, std::string* error = nullptr);
    // Writes the runtime "muted" flag without touching clips or other fields.
    bool setTrackMuted(int index, bool muted, std::string* error = nullptr);
    // Writes params.offset {position, euler} used by animation track offsets.
    bool setTrackOffset(int index, std::array<double, 3> position, std::array<double, 3> euler,
                        std::string* error = nullptr);
    // Writes the runtime track.curves sidecar path; empty removes the field.
    bool setTrackCurves(int index, std::string path, std::string* error = nullptr);
    // Writes params.nestedTimeline; empty removes the field. The legacy
    // params.timeline alias is only read, never rewritten.
    bool setTrackNestedTimeline(int index, std::string path, std::string* error = nullptr);
    // Writes params.matchTargetFields from a mask using only the six runtime
    // bits (0x3F writes ["all"], 0 writes an empty array).
    bool setTrackMatchTargetFields(int index, std::uint32_t mask, std::string* error = nullptr);
    // Writes params.infiniteClip on an animation track with no clips. Loop mode
    // is "off", "on", "useSourceAsset" or empty (runtime default).
    bool setTrackInfiniteClip(int index, std::string clipPath, std::string loop,
                              bool removeStartOffset, bool applyFootIK,
                              std::array<double, 3> position, std::array<double, 3> euler,
                              std::string* error = nullptr);
    bool clearTrackInfiniteClip(int index, std::string* error = nullptr);

    int addClip(int track, std::string displayName, double start, double duration,
                std::string* error = nullptr);
    // Splits a clip at an absolute timeline time strictly inside its range. The
    // right half copies every field and advances clipIn by the trimmed source
    // time. Returns the new clip index, or -1 on failure.
    int splitClip(int index, double time, std::string* error = nullptr);
    // Copies a clip and places the copy immediately after the source.
    int duplicateClip(int index, std::string* error = nullptr);
    // Trims both edges to [newStart, newEnd); moving the start adjusts clipIn so
    // the source media stays aligned. Returns false when the new range would
    // reach before the source in point.
    bool trimClip(int index, double newStart, double newEnd, std::string* error = nullptr);
    // Writes blend durations and optional custom blend curves (empty -> JSON
    // null). Non-empty curves need at least two keys sorted by time within
    // [0, 1] and fixed at t=0 / t=1.
    bool setClipBlend(int index, double blendInDuration, double blendOutDuration,
                      const std::vector<TimelineCurveKey>& blendIn,
                      const std::vector<TimelineCurveKey>& blendOut, std::string* error = nullptr);
    // Writes ease durations and pre/post extrapolation modes.
    bool setClipTiming(int index, double easeInDuration, double easeOutDuration,
                       std::string preExtrapolation, std::string postExtrapolation,
                       std::string* error = nullptr);
    bool removeClip(int index, std::string* error = nullptr);
    // Batch variants apply one undo step and validate every index first.
    bool removeClips(std::vector<int> indices, std::string* error = nullptr);
    bool offsetClips(std::vector<int> indices, double delta, std::string* error = nullptr);
    // Ripple variants keep the rest of the track contiguous: deleting pulls
    // later clips left by the removed duration, inserting pushes them right.
    bool rippleDeleteClip(int index, std::string* error = nullptr);
    bool insertGap(int track, double time, double duration, std::string* error = nullptr);
    bool updateClip(int index, std::string displayName, double start, double duration,
                    std::string* error = nullptr);
    // Copies the source clip's asset object onto the target clip, preserving the
    // target's track/timing/display name. Used by replace-mode drag/drop.
    bool replaceClipAsset(int target, int source, std::string* error = nullptr);
    // Writes the clip asset type and source path into the type-specific asset
    // field (clip/signal/prefab/sourceGameObject/path), preserving other asset
    // fields. Passing an empty type keeps the current type.
    bool setClipAssetSource(int index, std::string type, std::string path,
                            std::string* error = nullptr);
    // Recording-side clip patch: writes start/duration/clipIn/timeScale as one
    // undo step without moving other clips. All values must be finite, with
    // start >= 0, duration > 0, clipIn >= 0 and timeScale > 0.
    bool patchClip(int index, double start, double duration, double clipIn, double timeScale,
                   std::string* error = nullptr);

    int addMarker(int track, double time, std::string type, std::string signal,
                  std::string* error = nullptr);
    bool removeMarker(int index, std::string* error = nullptr);
    bool updateMarker(int index, double time, std::string type, std::string signal,
                      std::string* error = nullptr);
    // Writes marker typeId/flags while preserving time, signal and unknown keys.
    bool setMarkerFields(int index, std::string typeId, int flags, std::string* error = nullptr);

    // Structural checks only: version, required tables, duplicate indices and
    // dangling track/clip/marker references. Unknown fields are never reported.
    bool validate(TimelineValidationReport& report) const;

  private:
    bool beginEdit(std::string& snapshot, std::string* error);
    void commitEdit(std::string snapshot);
    void refreshCaches();

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::editor
