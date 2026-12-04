#include <hbn/editor/editor_timeline_recording.hpp>

#include <hbn/animation/authoring.hpp>
#include <hbn/core/ids.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>

namespace hbn::editor {
namespace {

constexpr std::size_t kMaxRecordingChannels = 64;
constexpr std::size_t kMaxRecordingKeys = 4096;
constexpr double kRecordingTimeEpsilon = 1e-9;
constexpr double kMinRecordingFrameRate = 1.0;
constexpr double kMaxRecordingFrameRate = 240.0;

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

void clearError(std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
}

} // namespace

bool TimelineRecordingSession::start(const TimelineDocument& document,
                                     const TimelineRecordingOptions& options, std::string* error) {
    if (active_) {
        return fail(error, "timeline recording is already active");
    }
    if (!document.isOpen()) {
        return fail(error, "no timeline document is open");
    }
    const auto track = std::find_if(document.tracks().begin(), document.tracks().end(),
                                    [&options](const TimelineTrackInfo& candidate) {
                                        return candidate.index == options.track;
                                    });
    if (track == document.tracks().end()) {
        return fail(error, "recording track " + std::to_string(options.track) + " does not exist");
    }
    if (track->kind != "animation") {
        return fail(error, "recording requires an animation track");
    }
    if (!options.recordable) {
        return fail(error, "track is not recordable");
    }
    if (options.locked) {
        return fail(error, "track is locked");
    }
    if (!options.mix) {
        return fail(error, "recording requires mix mode");
    }
    if (!std::isfinite(options.startTime) || options.startTime < 0.0) {
        return fail(error, "recording start time must be finite and non-negative");
    }
    if (!std::isfinite(options.frameRate) || options.frameRate < kMinRecordingFrameRate ||
        options.frameRate > kMaxRecordingFrameRate) {
        return fail(error, "recording frame rate must be between 1 and 240");
    }

    channels_.clear();
    track_ = options.track;
    startTime_ = options.startTime;
    frameRate_ = options.frameRate;
    lastTime_ = options.startTime;
    active_ = true;
    clearError(error);
    return true;
}

bool TimelineRecordingSession::record(const double time, std::string path, std::string attribute,
                                      const double value, std::string* error) {
    if (!active_) {
        return fail(error, "timeline recording is not active");
    }
    if (path.empty() || attribute.empty()) {
        return fail(error, "recorded property path and attribute must not be empty");
    }
    if (!std::isfinite(time) || !std::isfinite(value)) {
        return fail(error, "recorded time and value must be finite");
    }
    const double quantized = std::round(time * frameRate_) / frameRate_;
    if (quantized + kRecordingTimeEpsilon < startTime_) {
        return fail(error, "recorded time precedes the recording start");
    }

    auto channel = std::find_if(channels_.begin(), channels_.end(),
                                [&path, &attribute](const TimelineRecordingChannel& item) {
                                    return item.path == path && item.attribute == attribute;
                                });
    if (channel == channels_.end()) {
        if (channels_.size() >= kMaxRecordingChannels) {
            return fail(error, "timeline recording exceeds 64 channels");
        }
        channels_.push_back(TimelineRecordingChannel{std::move(path), std::move(attribute), {}});
        channel = std::prev(channels_.end());
    }
    if (!channel->keys.empty() && quantized < channel->keys.back().time - kRecordingTimeEpsilon) {
        return fail(error, "recorded samples must be monotonic");
    }

    TimelineCurveKey key;
    key.time = quantized;
    key.value = value;
    if (!channel->keys.empty() &&
        std::abs(quantized - channel->keys.back().time) <= kRecordingTimeEpsilon) {
        channel->keys.back() = key;
    } else {
        if (channel->keys.size() >= kMaxRecordingKeys) {
            return fail(error, "recorded channel exceeds 4096 keys");
        }
        channel->keys.push_back(key);
    }
    lastTime_ = std::max(lastTime_, quantized);
    clearError(error);
    return true;
}

bool TimelineRecordingSession::finish(TimelineCurveDocument& curves, std::string* error) {
    if (!active_) {
        return fail(error, "timeline recording is not active");
    }
    if (channels_.empty()) {
        return fail(error, "timeline recording captured no samples");
    }
    std::vector<TimelineCurveImportChannel> imported;
    imported.reserve(channels_.size());
    for (const TimelineRecordingChannel& channel : channels_) {
        imported.push_back(TimelineCurveImportChannel{channel.path, channel.attribute, channel.path,
                                                      channel.attribute, channel.keys});
    }
    if (!curves.importChannels(std::move(imported), error)) {
        return false;
    }
    channels_.clear();
    track_ = -1;
    startTime_ = 0.0;
    frameRate_ = 60.0;
    lastTime_ = 0.0;
    active_ = false;
    clearError(error);
    return true;
}

void TimelineRecordingSession::cancel() noexcept {
    channels_.clear();
    track_ = -1;
    startTime_ = 0.0;
    frameRate_ = 60.0;
    lastTime_ = 0.0;
    active_ = false;
}

bool TimelineRecordingSession::active() const noexcept { return active_; }

int TimelineRecordingSession::track() const noexcept { return track_; }

const std::vector<TimelineRecordingChannel>& TimelineRecordingSession::channels() const noexcept {
    return channels_;
}

double TimelineRecordingSession::lastTime() const noexcept { return lastTime_; }

bool TimelineRecordingController::start(const TimelineDocument& document,
                                        const TimelineRecordingOptions& options,
                                        TimelineRecordingSampler sampler, std::string* error) {
    if (active()) {
        return fail(error, "timeline recording controller is already active");
    }
    if (!sampler) {
        return fail(error, "timeline recording sampler is not configured");
    }
    if (!session_.start(document, options, error)) {
        return false;
    }
    sampler_ = std::move(sampler);
    return true;
}

bool TimelineRecordingController::sample(const double time, std::string* error) {
    if (!active() || !sampler_) {
        return fail(error, "timeline recording controller is not active");
    }
    return sampler_(session_, time, error);
}

bool TimelineRecordingController::stop(TimelineCurveDocument& curves, std::string* error) {
    if (!active()) {
        return fail(error, "timeline recording controller is not active");
    }
    if (!session_.finish(curves, error)) {
        return false;
    }
    sampler_ = {};
    return true;
}

void TimelineRecordingController::cancel() noexcept {
    session_.cancel();
    sampler_ = {};
}

bool TimelineRecordingController::active() const noexcept { return session_.active(); }

TimelineRecordingSession& TimelineRecordingController::session() noexcept { return session_; }

const TimelineRecordingSession& TimelineRecordingController::session() const noexcept {
    return session_;
}

bool recordLocalTransform(const World& world, const PersistentId entity, const double time,
                          TimelineRecordingSession& session, std::string* error) {
    const entt::entity handle = world.lookup(entity);
    if (handle == entt::null || !world.registry().valid(handle)) {
        return fail(error, "recording entity does not exist");
    }
    const auto* transform = world.registry().try_get<LocalTransform>(handle);
    if (transform == nullptr) {
        return fail(error, "recording entity has no LocalTransform");
    }
    const auto capture = [&](const char* attribute, const float value) {
        return session.record(time, "LocalTransform", attribute, static_cast<double>(value), error);
    };
    return capture("position.x", transform->position.x) &&
           capture("position.y", transform->position.y) &&
           capture("position.z", transform->position.z) &&
           capture("rotation.x", transform->rotation.x) &&
           capture("rotation.y", transform->rotation.y) &&
           capture("rotation.z", transform->rotation.z) &&
           capture("rotation.w", transform->rotation.w) && capture("scale.x", transform->scale.x) &&
           capture("scale.y", transform->scale.y) && capture("scale.z", transform->scale.z);
}

bool exportCurvesToClip(const TimelineCurveDocument& curves,
                        const TimelineClipExportOptions& options, std::vector<std::byte>& out,
                        std::string* error) {
    out.clear();
    if (!curves.isOpen()) {
        return fail(error, "no curves document is open");
    }
    if (!std::isfinite(options.startTime) || options.startTime < 0.0) {
        return fail(error, "clip export start time must be finite and non-negative");
    }
    const double end = options.endTime < 0.0 ? curves.duration() : options.endTime;
    if (!std::isfinite(end) || end <= options.startTime) {
        return fail(error, "clip export end time must be after the start time");
    }
    const double span = end - options.startTime;
    if (span > static_cast<double>(std::numeric_limits<float>::max())) {
        return fail(error, "clip export duration is too large");
    }

    animation::AuthoringClip clip;
    clip.length = static_cast<float>(span);
    clip.looping = options.looping;
    clip.averageSpeed = 1.0F;
    constexpr double kTimeEpsilon = 1e-9;
    for (const TimelineCurveChannelInfo& channel : curves.channels()) {
        std::vector<TimelineCurveKey> keys;
        if (!curves.channelKeys(channel.index, keys)) {
            return fail(error, "could not read curve channel: " + channel.attribute);
        }
        animation::AuthoringPropertyChannel property;
        property.path = fnv1a64(channel.path);
        property.attribute = fnv1a64(channel.attribute);
        for (const TimelineCurveKey& key : keys) {
            if (key.time + kTimeEpsilon < options.startTime || key.time - kTimeEpsilon > end) {
                continue;
            }
            if (std::abs(key.value) > static_cast<double>(std::numeric_limits<float>::max()) ||
                std::abs(key.inTangent) > static_cast<double>(std::numeric_limits<float>::max()) ||
                std::abs(key.outTangent) > static_cast<double>(std::numeric_limits<float>::max())) {
                return fail(error, "clip export value exceeds the float range");
            }
            animation::AuthoringKeyframe frame;
            frame.time = static_cast<float>(std::clamp(key.time - options.startTime, 0.0, span));
            frame.value = static_cast<float>(key.value);
            frame.inSlope = static_cast<float>(key.inTangent);
            frame.outSlope = static_cast<float>(key.outTangent);
            property.curve.keys.push_back(frame);
        }
        if (!property.curve.keys.empty()) {
            clip.properties.push_back(std::move(property));
        }
    }
    if (clip.properties.empty()) {
        return fail(error, "clip export has no keys in the requested range");
    }
    return animation::encodeAuthoringClip(clip, options.compressed, out, error);
}

} // namespace hbn::editor
