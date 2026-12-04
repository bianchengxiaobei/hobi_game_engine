#pragma once

#include <hbn/editor/editor_timeline_curves.hpp>
#include <hbn/editor/editor_timeline_document.hpp>

#include <hbn/core/ids.hpp>

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace hbn {

class World;

}

namespace hbn::editor {

// Track-level property recording. The session quantizes samples to the
// requested frame rate, keeps one key per frame, and commits the whole take to a
// `.curves.json` document as a single undo step. It does not capture bone/skin
// poses; those belong to the clip authoring path.
struct TimelineRecordingOptions {
    int track = -1;
    double startTime = 0.0;
    double frameRate = 60.0;
    bool recordable = true;
    bool locked = false;
    bool mix = true;
};

struct TimelineRecordingChannel {
    std::string path;
    std::string attribute;
    std::vector<TimelineCurveKey> keys;
};

class TimelineRecordingSession {
  public:
    // Validates the open document, target animation track, lock/recordable/mix
    // flags and frame rate before entering the recording state.
    bool start(const TimelineDocument& document, const TimelineRecordingOptions& options,
               std::string* error = nullptr);

    // Samples are absolute timeline seconds. The time is clamped to the nearest
    // frame; recording the same frame replaces the previous value. Channel and
    // key counts are bounded by the runtime sidecar limits (64/4096).
    bool record(double time, std::string path, std::string attribute, double value,
                std::string* error = nullptr);

    // Writes all captured channels into `curves`. Existing channels with the
    // same path/attribute are replaced; the commit is one undo step. The session
    // stays active if the import fails.
    bool finish(TimelineCurveDocument& curves, std::string* error = nullptr);

    void cancel() noexcept;

    [[nodiscard]] bool active() const noexcept;
    [[nodiscard]] int track() const noexcept;
    [[nodiscard]] const std::vector<TimelineRecordingChannel>& channels() const noexcept;
    [[nodiscard]] double lastTime() const noexcept;

  private:
    std::vector<TimelineRecordingChannel> channels_;
    int track_ = -1;
    double startTime_ = 0.0;
    double frameRate_ = 60.0;
    double lastTime_ = 0.0;
    bool active_ = false;
};

// Drives a recording session from an editor sampler. The sampler captures one
// frame of channels into the session; a failing sample leaves the take active so
// the caller can cancel or retry. stop() commits the take into `curves` as one
// undo step and clears the sampler.
using TimelineRecordingSampler =
    std::function<bool(TimelineRecordingSession& session, double time, std::string* error)>;

class TimelineRecordingController {
  public:
    bool start(const TimelineDocument& document, const TimelineRecordingOptions& options,
               TimelineRecordingSampler sampler, std::string* error = nullptr);
    bool sample(double time, std::string* error = nullptr);
    bool stop(TimelineCurveDocument& curves, std::string* error = nullptr);
    void cancel() noexcept;

    [[nodiscard]] bool active() const noexcept;
    [[nodiscard]] TimelineRecordingSession& session() noexcept;
    [[nodiscard]] const TimelineRecordingSession& session() const noexcept;

  private:
    TimelineRecordingSession session_;
    TimelineRecordingSampler sampler_;
};

// Samples the entity's LocalTransform at `time` into the session as ten
// `LocalTransform` channels (position, rotation, scale). The entity must exist
// in `world` and carry LocalTransform. Partially captured channels stay in the
// session when a later channel hits the session limit.
bool recordLocalTransform(const World& world, PersistentId entity, double time,
                          TimelineRecordingSession& session, std::string* error = nullptr);

struct TimelineClipExportOptions {
    // Keys are rebased to startTime; endTime < 0 uses the curve document duration.
    double startTime = 0.0;
    double endTime = -1.0;
    bool looping = false;
    bool compressed = false;
};

// Encodes curve channels as an `.ab` animation clip whose property curves use
// FNV-1a path/attribute hashes. Keys outside [startTime, endTime] are dropped;
// the clip length is the exported time span. Used by the editor to turn a
// recorded take into a Clip Editor-compatible asset.
bool exportCurvesToClip(const TimelineCurveDocument& curves,
                        const TimelineClipExportOptions& options, std::vector<std::byte>& out,
                        std::string* error = nullptr);

} // namespace hbn::editor
