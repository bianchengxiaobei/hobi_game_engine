#include <hbn/timeline/timeline.hpp>

#include <hbn/camera/camera.hpp>
#include <hbn/scene/animatable_properties.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/timeline_config.hpp>
#include <hbn/scene/video_components.hpp>
#include <hbn/timeline/prefab_asset_source.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/skin.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_HAS_TIMELINE)
#include <anim/clip/Clip.h>
#include <anim/clip/ClipIO.h>
#include <anim/core/Math.h>
#include <anim/skeleton/AvatarMask.h>
#include <anim/skeleton/Pose.h>
#include <anim/skeleton/RootMotion.h>
#include <anim/skeleton/Skeleton.h>

#include <timeline/Bindings.h>
#include <timeline/ITimelineHost.h>
#include <timeline/Json.h>
#include <timeline/Notification.h>
#include <timeline/TimelineAsset.h>
#include <timeline/TimelineJsonLoader.h>
#include <timeline/TimelinePlayer.h>
#include <timeline/TrackTypeRegistry.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(HBN_HAS_TIMELINE)
namespace timeline {

struct AudioClip {
    std::string path;
    double duration = 1.0;
};

} // namespace timeline
#endif

namespace hbn::timeline {
namespace {

constexpr double kTimeEpsilon = 1.0e-7;

#if defined(HBN_HAS_TIMELINE)

anim::Vec3 toAnim(const Vec3 value) noexcept { return {value.x, value.y, value.z}; }

anim::Quat toAnim(const Quat value) noexcept {
    return anim::quatFromXYZW(value.x, value.y, value.z, value.w);
}

Quat fromAnim(const anim::Quat value) noexcept { return {value.x, value.y, value.z, value.w}; }

anim::Transform blendTransform(const anim::Transform& rest, const anim::Transform& pose,
                               const float weight) noexcept {
    const float alpha = std::clamp(weight, 0.0f, 1.0f);
    anim::Transform result;
    result.translation = glm::mix(rest.translation, pose.translation, alpha);
    result.rotation = glm::normalize(glm::slerp(rest.rotation, pose.rotation, alpha));
    result.scale = glm::mix(rest.scale, pose.scale, alpha);
    return result;
}

struct GuidHash {
    std::size_t operator()(const asset::AssetGuid& guid) const noexcept {
        std::uint64_t hash = 14695981039346656037ull;
        for (const std::uint8_t byte : guid.bytes) {
            hash ^= byte;
            hash *= 1099511628211ull;
        }
        return static_cast<std::size_t>(hash);
    }
};

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

bool parseTimelineAsset(const std::span<const std::byte> bytes, ::timeline::TimelineAsset& asset,
                        std::string* error) {
    ::timeline::TimelineJsonLoader loader;
    ::timeline::LoadError loadError;
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    if (!loader.loadFromString(text, asset, loadError)) {
        return fail(error, loadError.toString("timeline"));
    }
    return true;
}

bool readTimelineAsset(asset::AssetService& assets, const asset::AssetGuid guid,
                       std::vector<std::byte>& bytes, std::string* error) {
    const std::optional<asset::AssetInfo> info = assets.findByGuid(guid);
    if (!info) {
        return fail(error, "timeline asset is not in the active asset package: " + guid.toHex());
    }
    auto reader = assets.openRaw(info->address, error);
    if (!reader || !reader->valid()) {
        if (error != nullptr && error->empty()) {
            *error = "could not open timeline asset: " + info->address;
        }
        return false;
    }
    bytes.resize(static_cast<std::size_t>(reader->size()));
    if (!bytes.empty() &&
        !reader->read(0, std::span<std::byte>(bytes.data(), bytes.size()), error)) {
        return false;
    }
    return true;
}

void addTimelineMismatch(TimelineLocalizationReport& report,
                         const TimelineLocalizationOptions& options, std::string message) {
    if (options.strict) {
        report.errors.push_back(std::move(message));
    } else {
        report.warnings.push_back(std::move(message));
    }
}

void compareTimelineId(TimelineLocalizationReport& report,
                       const TimelineLocalizationOptions& options, const std::string_view kind,
                       const std::size_t index, const std::string_view expected,
                       const std::string_view actual) {
    if (expected.empty() && actual.empty()) {
        return;
    }
    if (expected == actual) {
        return;
    }
    addTimelineMismatch(report, options,
                        std::string(kind) + "[" + std::to_string(index) + "] id mismatch: '" +
                            std::string(expected) + "' -> '" + std::string(actual) + "'");
}

void validateTimelineLocalization(const ::timeline::TimelineAsset& base,
                                  const ::timeline::TimelineAsset& localized,
                                  const TimelineLocalizationOptions& options,
                                  TimelineLocalizationReport& report) {
    report.tracks += localized.tracks.size();
    report.clips += localized.clips.size();
    report.markers += localized.markers.size();
    report.assets += 1;

    if (localized.bindings.size() != base.bindings.size()) {
        addTimelineMismatch(report, options,
                            "binding count mismatch: " + std::to_string(base.bindings.size()) +
                                " -> " + std::to_string(localized.bindings.size()));
    }
    if (localized.tracks.size() != base.tracks.size()) {
        addTimelineMismatch(report, options,
                            "track count mismatch: " + std::to_string(base.tracks.size()) + " -> " +
                                std::to_string(localized.tracks.size()));
    }
    if (localized.clips.size() != base.clips.size()) {
        addTimelineMismatch(report, options,
                            "clip count mismatch: " + std::to_string(base.clips.size()) + " -> " +
                                std::to_string(localized.clips.size()));
    }
    if (localized.markers.size() != base.markers.size()) {
        addTimelineMismatch(report, options,
                            "marker count mismatch: " + std::to_string(base.markers.size()) +
                                " -> " + std::to_string(localized.markers.size()));
    }

    const std::size_t bindingCount = std::min(base.bindings.size(), localized.bindings.size());
    for (std::size_t index = 0; index < bindingCount; ++index) {
        compareTimelineId(report, options, "binding", index, base.bindings[index].id,
                          localized.bindings[index].id);
        if (base.bindings[index].kind != localized.bindings[index].kind) {
            addTimelineMismatch(report, options,
                                "binding[" + std::to_string(index) + "] kind mismatch");
        }
        if (base.bindings[index].index != localized.bindings[index].index) {
            addTimelineMismatch(report, options,
                                "binding[" + std::to_string(index) + "] slot mismatch");
        }
    }

    const std::size_t trackCount = std::min(base.tracks.size(), localized.tracks.size());
    for (std::size_t index = 0; index < trackCount; ++index) {
        const ::timeline::TrackDesc& expected = base.tracks[index];
        const ::timeline::TrackDesc& actual = localized.tracks[index];
        compareTimelineId(report, options, "track", index, expected.id, actual.id);
        if (expected.kind != actual.kind) {
            addTimelineMismatch(report, options,
                                "track[" + std::to_string(index) + "] kind mismatch");
        }
        if (expected.parent != actual.parent) {
            addTimelineMismatch(report, options,
                                "track[" + std::to_string(index) + "] parent mismatch");
        }
        if (expected.binding != actual.binding) {
            addTimelineMismatch(report, options,
                                "track[" + std::to_string(index) + "] binding mismatch");
        }
    }

    const std::size_t clipCount = std::min(base.clips.size(), localized.clips.size());
    for (std::size_t index = 0; index < clipCount; ++index) {
        const ::timeline::ClipDesc& expected = base.clips[index];
        const ::timeline::ClipDesc& actual = localized.clips[index];
        compareTimelineId(report, options, "clip", index, expected.id, actual.id);
        if (expected.track != actual.track) {
            addTimelineMismatch(report, options,
                                "clip[" + std::to_string(index) + "] track mismatch");
        }
        if (expected.asset.type != actual.asset.type) {
            addTimelineMismatch(report, options,
                                "clip[" + std::to_string(index) + "] type mismatch");
        }
        if (expected.asset.type == ::timeline::ClipAssetType::AudioClip &&
            actual.asset.type == ::timeline::ClipAssetType::AudioClip) {
            ++report.audioClips;
            if (expected.asset.audio.clip != actual.asset.audio.clip) {
                report.warnings.push_back("audio clip[" + std::to_string(index) +
                                          "] path changed: '" + expected.asset.audio.clip.path +
                                          "' -> '" + actual.asset.audio.clip.path + "'");
            }
            if (std::abs(expected.time.duration - actual.time.duration) > kTimeEpsilon) {
                ++report.audioDurationChanges;
                report.warnings.push_back(
                    "audio clip[" + std::to_string(index) +
                    "] duration changed: " + std::to_string(expected.time.duration) + " -> " +
                    std::to_string(actual.time.duration));
            }
        }
    }

    const std::size_t markerCount = std::min(base.markers.size(), localized.markers.size());
    for (std::size_t index = 0; index < markerCount; ++index) {
        const ::timeline::MarkerDesc& expected = base.markers[index];
        const ::timeline::MarkerDesc& actual = localized.markers[index];
        compareTimelineId(report, options, "marker", index, expected.id, actual.id);
        if (expected.track != actual.track) {
            addTimelineMismatch(report, options,
                                "marker[" + std::to_string(index) + "] track mismatch");
        }
        if (expected.type != actual.type) {
            addTimelineMismatch(report, options,
                                "marker[" + std::to_string(index) + "] type mismatch");
        }
    }

    if (std::abs(base.duration - localized.duration) > kTimeEpsilon) {
        report.warnings.push_back("timeline duration changed: " + std::to_string(base.duration) +
                                  " -> " + std::to_string(localized.duration));
    }
}

#endif

} // namespace

namespace detail {

#if defined(HBN_HAS_TIMELINE)

// Camera tracks are evaluated by TimelineRuntime against the bound CameraRig.
// Registering this no-op factory keeps TimelineCpp from warning about the
// custom track type while the graph itself stays empty.
class CameraTrackStub final : public ::timeline::ICustomTrack {
  public:
    void compile(const ::timeline::TrackDesc&, ::timeline::TrackCompileContext&) override {}
    void destroy() override {}
};

class CameraTrackStubFactory final : public ::timeline::ICustomTrackFactory {
  public:
    std::unique_ptr<::timeline::ICustomTrack> create() override {
        return std::make_unique<CameraTrackStub>();
    }
};

class VideoTrackStubFactory final : public ::timeline::ICustomTrackFactory {
  public:
    std::unique_ptr<::timeline::ICustomTrack> create() override {
        return std::make_unique<CameraTrackStub>();
    }
};

class RuntimeHooks {
  public:
    virtual ~RuntimeHooks() = default;

    virtual World& world() = 0;
    virtual void writeLocal(PersistentId entity, const anim::Transform& transform) = 0;
    virtual const anim::Clip* clip(std::uint64_t hash) const = 0;
    virtual const ::timeline::AudioClip* audioClip(std::uint64_t hash, std::string_view path) = 0;
    virtual const anim::AvatarMask* avatarMask(std::uint64_t hash) const = 0;
    virtual const ::timeline::TimelineAsset* nestedTimeline(std::uint64_t hash) const = 0;
    virtual void emitSignal(const TimelineSignalEvent& event) = 0;
    virtual void emitAudio(const TimelineAudioEvent& event) = 0;
    virtual void emitActivation(const TimelineActivationEvent& event) = 0;
    virtual void emitControl(const TimelineControlEvent& event) = 0;
    virtual bool timelineDuration(asset::AssetGuid guid, double* duration) const = 0;
    virtual void markDirectorControlled(PersistentId target) = 0;
    virtual void setActivation(PersistentId target, bool active) = 0;
    virtual ::timeline::IParticleTarget* particleTarget(PersistentId target) = 0;
    virtual bool setPropertyFloat(PersistentId target, std::uint32_t hash, float value) = 0;
    virtual bool propertyRegistryAvailable() const = 0;
    virtual std::shared_ptr<TimelinePrefabSource> prefabSource(std::string_view path) = 0;
    virtual void warn(const char* message) = 0;
};

class AnimationTarget final : public ::timeline::IAnimationTarget {
  public:
    AnimationTarget(RuntimeHooks* hooks, const PersistentId entity)
        : hooks_(hooks), entity_(entity) {}

    bool build();

    anim::Skeleton& skeleton() override { return skeleton_; }
    const anim::HumanoidAvatar* avatar() const override { return nullptr; }
    bool hasRootMotion() const override { return false; }
    bool isHuman() const override { return false; }
    float humanScale() const override { return 1.0f; }
    bool hasController() const override { return false; }
    bool applyRootMotion() const override { return false; }

    void applyPose(const anim::Pose& pose, float outputWeight) override;
    anim::RootMotionDelta consumeRootMotion() override { return {}; }

    bool built() const noexcept { return built_; }

  private:
    RuntimeHooks* hooks_ = nullptr;
    PersistentId entity_{};
    anim::Skeleton skeleton_{};
    std::vector<PersistentId> joints_;
    bool built_ = false;
};

bool AnimationTarget::build() {
    World& world = hooks_->world();
    const entt::entity owner = world.lookup(entity_);
    if (owner == entt::null) {
        return false;
    }
    const SkinBinding* binding = world.registry().try_get<SkinBinding>(owner);
    if (binding == nullptr || binding->joints.empty()) {
        return false;
    }

    skeleton_.clear();
    skeleton_.reserve(binding->joints.size());
    joints_ = binding->joints;
    std::unordered_map<PersistentId, std::int32_t, PersistentIdHash> indices;
    indices.reserve(joints_.size());
    for (std::size_t index = 0; index < joints_.size(); ++index) {
        const entt::entity joint = world.lookup(joints_[index]);
        if (joint == entt::null) {
            skeleton_.clear();
            joints_.clear();
            return false;
        }
        const LocalTransform* transform = world.registry().try_get<LocalTransform>(joint);
        if (transform == nullptr) {
            skeleton_.clear();
            joints_.clear();
            return false;
        }

        std::int32_t parentIndex = -1;
        const Parent* parent = world.registry().try_get<Parent>(joint);
        if (parent != nullptr && parent->value != entt::null) {
            const PersistentId parentId = world.persistentId(parent->value);
            const auto found = indices.find(parentId);
            if (found != indices.end()) {
                parentIndex = found->second;
            }
        }

        const std::string name = "TimelineBone" + std::to_string(index);
        const int added = skeleton_.addBone(anim::hashString(name), parentIndex,
                                            anim::Transform{toAnim(transform->position),
                                                            toAnim(transform->rotation),
                                                            toAnim(transform->scale)});
        if (added < 0) {
            skeleton_.clear();
            joints_.clear();
            return false;
        }
        indices.emplace(joints_[index], added);
    }
    built_ = true;
    return true;
}

void AnimationTarget::applyPose(const anim::Pose& pose, const float outputWeight) {
    if (!built_ || !pose.matches(skeleton_) || joints_.size() != pose.local.size()) {
        return;
    }
    for (std::size_t index = 0; index < pose.local.size(); ++index) {
        const anim::Transform rest = skeleton_.bone(static_cast<int>(index)).restLocal;
        hooks_->writeLocal(joints_[index], blendTransform(rest, pose.local[index], outputWeight));
    }
}

class AudioTarget final : public ::timeline::IAudioTarget {
  public:
    AudioTarget(RuntimeHooks* hooks, const PersistentId player, const PersistentId target)
        : hooks_(hooks), player_(player), target_(target) {}

    void schedule(const ::timeline::AudioClip* clip, const bool loop, const double clipTime,
                  const double startDelay, const double duration) override {
        (void)startDelay;
        TimelineAudioEvent event;
        event.action = TimelineAudioEvent::Action::Schedule;
        event.player = player_;
        event.target = target_;
        event.clip = clip != nullptr ? clip->path : std::string{};
        event.time = clipTime;
        event.duration = duration;
        event.loop = loop;
        event.missing = clip == nullptr;
        hooks_->emitAudio(event);
    }

    void setTime(const double clipTime) override {
        TimelineAudioEvent event;
        event.action = TimelineAudioEvent::Action::SetTime;
        event.player = player_;
        event.target = target_;
        event.time = clipTime;
        hooks_->emitAudio(event);
    }

    void pause() override { emitSimple(TimelineAudioEvent::Action::Pause); }
    void resume() override { emitSimple(TimelineAudioEvent::Action::Resume); }
    void stop() override { emitSimple(TimelineAudioEvent::Action::Stop); }

    void setSpeed(const float speed) override {
        emitValue(TimelineAudioEvent::Action::Speed, speed);
    }
    void setVolume(const float volume) override {
        emitValue(TimelineAudioEvent::Action::Volume, volume);
    }
    void setStereoPan(const float pan) override { emitValue(TimelineAudioEvent::Action::Pan, pan); }
    void setSpatialBlend(const float blend) override {
        emitValue(TimelineAudioEvent::Action::SpatialBlend, blend);
    }

  private:
    void emitSimple(const TimelineAudioEvent::Action action) {
        TimelineAudioEvent event;
        event.action = action;
        event.player = player_;
        event.target = target_;
        hooks_->emitAudio(event);
    }

    void emitValue(const TimelineAudioEvent::Action action, const float value) {
        TimelineAudioEvent event;
        event.action = action;
        event.player = player_;
        event.target = target_;
        event.value = value;
        hooks_->emitAudio(event);
    }

    RuntimeHooks* hooks_ = nullptr;
    PersistentId player_{};
    PersistentId target_{};
};

class ActivationTarget final : public ::timeline::IActivationTarget {
  public:
    ActivationTarget(RuntimeHooks* hooks, const PersistentId player, const PersistentId target)
        : hooks_(hooks), player_(player), target_(target) {}

    void setActive(const bool active) override {
        if (active_ == active) {
            return;
        }
        active_ = active;
        TimelineActivationEvent event;
        event.player = player_;
        event.target = target_;
        event.active = active;
        hooks_->emitActivation(event);
        hooks_->setActivation(target_, active);
    }

    bool isActiveSelf() const override { return active_; }
    bool isActiveInHierarchy() const override { return active_; }

  private:
    RuntimeHooks* hooks_ = nullptr;
    PersistentId player_{};
    PersistentId target_{};
    bool active_ = false;
};

class SignalTarget final : public ::timeline::ISignalTarget {
  public:
    SignalTarget(RuntimeHooks* hooks, const PersistentId player, const PersistentId target)
        : hooks_(hooks), player_(player), target_(target) {}

    void onNotify(const ::timeline::Notification& notification,
                  const ::timeline::NotificationContext& context) override {
        TimelineSignalEvent event;
        event.player = player_;
        event.target = target_;
        event.signalHash = notification.signal.hash;
        event.markerHash =
            notification.marker != nullptr ? ::timeline::fnv1a64(notification.marker->id) : 0;
        event.time = context.timelineTime;
        hooks_->emitSignal(event);
    }

  private:
    RuntimeHooks* hooks_ = nullptr;
    PersistentId player_{};
    PersistentId target_{};
};

class DirectorTarget final : public ::timeline::IDirectorTarget {
  public:
    DirectorTarget(RuntimeHooks* hooks, const PersistentId entity)
        : hooks_(hooks), entity_(entity) {}

    void play() override {
        hooks_->markDirectorControlled(entity_);
        if (TimelinePlayer* component = get()) {
            if (component->state != TimelinePlaybackState::Playing) {
                component->state = TimelinePlaybackState::Playing;
            }
        }
    }

    void pause() override {
        hooks_->markDirectorControlled(entity_);
        if (TimelinePlayer* component = get()) {
            if (component->state == TimelinePlaybackState::Playing) {
                component->state = TimelinePlaybackState::Paused;
            }
        }
    }

    void stop() override {
        hooks_->markDirectorControlled(entity_);
        if (TimelinePlayer* component = get()) {
            component->state = TimelinePlaybackState::Stopped;
            component->time = 0.0;
        }
    }

    void evaluate() override {}

    void rebuildGraph() override {}

    void setTime(const double time) override {
        hooks_->markDirectorControlled(entity_);
        if (TimelinePlayer* component = get(); component != nullptr && std::isfinite(time)) {
            component->time = std::max(time, 0.0);
        }
    }

    double time() const override {
        const TimelinePlayer* component = get();
        return component != nullptr ? component->time : 0.0;
    }

    double duration() const override {
        const TimelinePlayer* component = get();
        double value = 0.0;
        if (component != nullptr && hooks_->timelineDuration(component->asset, &value)) {
            return value;
        }
        return 0.0;
    }

    ::timeline::WrapMode wrapMode() const override {
        const TimelinePlayer* component = get();
        return component != nullptr && component->loop ? ::timeline::WrapMode::Loop
                                                       : ::timeline::WrapMode::None;
    }

    bool isActiveAndEnabled() const override {
        const TimelinePlayer* component = get();
        if (component == nullptr) {
            return false;
        }
        World& world = hooks_->world();
        const entt::entity entity = world.lookup(entity_);
        return entity != entt::null && world.registry().try_get<Disabled>(entity) == nullptr;
    }

    bool hasAsset() const override {
        const TimelinePlayer* component = get();
        double value = 0.0;
        return component != nullptr && component->asset.valid() &&
               hooks_->timelineDuration(component->asset, &value);
    }

    bool isPlaying() const override {
        const TimelinePlayer* component = get();
        return component != nullptr && component->state == TimelinePlaybackState::Playing;
    }

    void setSpeed(const float speed) override {
        hooks_->markDirectorControlled(entity_);
        if (TimelinePlayer* component = get()) {
            component->speed = speed;
        }
    }

  private:
    TimelinePlayer* get() const {
        World& world = hooks_->world();
        const entt::entity entity = world.lookup(entity_);
        return entity != entt::null ? world.registry().try_get<TimelinePlayer>(entity) : nullptr;
    }

    RuntimeHooks* hooks_ = nullptr;
    PersistentId entity_{};
};

class TimeControlTarget final : public ::timeline::ITimeControl {
  public:
    TimeControlTarget(RuntimeHooks* hooks, const PersistentId player, const PersistentId target)
        : hooks_(hooks), player_(player), target_(target) {}

    void setTime(const double time) override {
        TimelineControlEvent event;
        event.action = TimelineControlEvent::Action::SetTime;
        event.player = player_;
        event.target = target_;
        event.time = time;
        hooks_->emitControl(event);
    }

    void onControlTimeStart() override {
        TimelineControlEvent event;
        event.action = TimelineControlEvent::Action::Start;
        event.player = player_;
        event.target = target_;
        hooks_->emitControl(event);
    }

    void onControlTimeStop() override {
        TimelineControlEvent event;
        event.action = TimelineControlEvent::Action::Stop;
        event.player = player_;
        event.target = target_;
        hooks_->emitControl(event);
    }

  private:
    RuntimeHooks* hooks_ = nullptr;
    PersistentId player_{};
    PersistentId target_{};
};

class ParticleTargetAdapter final : public ::timeline::IParticleTarget {
  public:
    explicit ParticleTargetAdapter(TimelineParticleTarget* target) : target_(target) {}

    void simulate(const double seconds, const bool restart, const bool fixedTimeStep) override {
        if (active_ && target_ != nullptr) {
            target_->simulate(seconds, restart, fixedTimeStep);
        }
    }

    void stop(const bool clear) override {
        if (active_ && target_ != nullptr) {
            target_->stop(clear);
        }
    }

    void setRandomSeed(const std::uint32_t seed) override {
        if (active_ && target_ != nullptr) {
            target_->setRandomSeed(seed);
        }
    }

    double duration() const override {
        return active_ && target_ != nullptr ? target_->duration() : 0.0;
    }
    bool looping() const override { return active_ && target_ != nullptr && target_->looping(); }
    double time() const override { return active_ && target_ != nullptr ? target_->time() : 0.0; }

    double maximumDeltaTime() const override {
        return active_ && target_ != nullptr ? target_->maximumDeltaTime() : 1.0 / 3.0;
    }

    bool isActiveInHierarchy() const override {
        return active_ && target_ != nullptr && target_->isActiveInHierarchy();
    }

    void deactivate() noexcept { active_ = false; }

  private:
    TimelineParticleTarget* target_ = nullptr;
    bool active_ = true;
};

class PropertyTarget final : public ::timeline::IPropertyTarget {
  public:
    PropertyTarget(RuntimeHooks* hooks, const PersistentId target)
        : hooks_(hooks), target_(target) {}

    void setFloat(const std::uint32_t propertyHash, const float value) override {
        hooks_->setPropertyFloat(target_, propertyHash, value);
    }

  private:
    RuntimeHooks* hooks_ = nullptr;
    PersistentId target_{};
};

struct TargetSet {
    std::unique_ptr<AnimationTarget> animation;
    std::unique_ptr<AudioTarget> audio;
    std::unique_ptr<ActivationTarget> activation;
    std::unique_ptr<SignalTarget> signal;
    std::unique_ptr<TimeControlTarget> timeControl;
    std::unique_ptr<DirectorTarget> director;
    std::unique_ptr<PropertyTarget> property;
    ::timeline::ISignalTarget* signalView = nullptr;
    ::timeline::ITimeControl* timeControlView = nullptr;
    ::timeline::IDirectorTarget* directorView = nullptr;
    PersistentId owner{};
    ::timeline::IParticleTarget* particleView = nullptr;
    std::vector<::timeline::IParticleTarget*> particleHierarchyViews;
    std::vector<std::unique_ptr<TimeControlTarget>> childTimeControls;
    std::vector<::timeline::ITimeControl*> hierarchyTimeControlViews;
    std::vector<std::unique_ptr<DirectorTarget>> childDirectors;
    std::vector<::timeline::IDirectorTarget*> hierarchyDirectorViews;
    bool hierarchyTimeControlsBuilt = false;
    bool hierarchyDirectorsBuilt = false;
};

struct PrefabPools {
    std::unordered_map<std::string, std::vector<PersistentId>> instances;
};

struct PrefabInstance {
    std::string path;
    PersistentId root{};
    std::unique_ptr<ActivationTarget> activation;
    std::shared_ptr<TimelinePrefabSource> source;
};

struct ParticleTargetEntry {
    std::shared_ptr<TimelineParticleTarget> target;
    std::unique_ptr<ParticleTargetAdapter> adapter;
};

struct CameraTrackState {
    PersistentId target{};
    bool overridden = false;
    bool hadTransform = false;
    bool hadRig = false;
    LocalTransform transform{};
    camera::CameraRig rig{};
};

struct VideoTrackState {
    PersistentId target{};
    bool active = false;
    bool paused = false;
    std::string clip;
    double localTime = 0.0;
    double duration = 0.0;
    float speed = 1.0f;
    float volume = 1.0f;
    bool loop = false;
    bool mute = false;
};

class Host final : public ::timeline::ITimelineHost {
  public:
    Host(RuntimeHooks* hooks, const PersistentId player, std::shared_ptr<PrefabPools> pools)
        : hooks_(hooks), player_(player), pools_(std::move(pools)) {
        defaultSignal_ = std::make_unique<SignalTarget>(hooks_, player_, player_);
    }

    ~Host() override { releasePrefabInstances(); }

    bool prepare(const ::timeline::TimelineAsset& asset, const std::vector<PersistentId>& bindings,
                 World& world) {
        releasePrefabInstances();
        world_ = &world;
        targets_.clear();
        targets_.reserve(asset.bindings.size());
        for (std::size_t index = 0; index < asset.bindings.size(); ++index) {
            const ::timeline::BindingDesc& binding = asset.bindings[index];
            const PersistentId target =
                index < bindings.size() ? bindings[index] : PersistentId::invalid();

            auto set = std::make_unique<TargetSet>();
            set->owner = target;
            if (target.valid()) {
                if (binding.kind == ::timeline::BindingKind::Animation) {
                    auto animation = std::make_unique<AnimationTarget>(hooks_, target);
                    if (animation->build()) {
                        set->animation = std::move(animation);
                    } else {
                        hooks_->warn("timeline animation binding has no valid skin skeleton");
                    }
                }
                set->audio = std::make_unique<AudioTarget>(hooks_, player_, target);
                set->activation = std::make_unique<ActivationTarget>(hooks_, player_, target);
                set->signal = std::make_unique<SignalTarget>(hooks_, player_, target);
                set->timeControl = std::make_unique<TimeControlTarget>(hooks_, player_, target);
                set->signalView = set->signal.get();
                set->timeControlView = set->timeControl.get();
                if (hooks_->propertyRegistryAvailable()) {
                    set->property = std::make_unique<PropertyTarget>(hooks_, target);
                }
                const entt::entity entity = world.lookup(target);
                if (target != player_ && entity != entt::null &&
                    world.registry().try_get<TimelinePlayer>(entity) != nullptr) {
                    set->director = std::make_unique<DirectorTarget>(hooks_, target);
                    set->directorView = set->director.get();
                }
            }
            targets_.push_back(std::move(set));
        }
        return true;
    }

    std::uint32_t bindingHandle(const std::size_t slot) const noexcept {
        return static_cast<std::uint32_t>(slot + 1);
    }

    const anim::Clip* clip(const ::timeline::AssetId id) const override {
        return hooks_->clip(id.hash);
    }

    const ::timeline::AudioClip* audioClip(const ::timeline::AssetId id) const override {
        return hooks_->audioClip(id.hash, id.path);
    }

    const anim::AvatarMask* avatarMask(const ::timeline::AssetId id) const override {
        return hooks_->avatarMask(id.hash);
    }

    const ::timeline::TimelineAsset* nestedTimeline(const ::timeline::AssetId id) const override {
        return hooks_->nestedTimeline(id.hash);
    }

    ::timeline::IAnimationTarget* animationTarget(const ::timeline::BindingId id) override {
        TargetSet* set = target(id);
        return set != nullptr ? set->animation.get() : nullptr;
    }

    ::timeline::IAudioTarget* audioTarget(const ::timeline::BindingId id) override {
        TargetSet* set = target(id);
        return set != nullptr ? set->audio.get() : nullptr;
    }

    ::timeline::IActivationTarget* activationTarget(const ::timeline::BindingId id) override {
        TargetSet* set = target(id);
        return set != nullptr ? set->activation.get() : nullptr;
    }

    ::timeline::IParticleTarget* particleTarget(const ::timeline::BindingId id) override {
        TargetSet* set = target(id);
        if (set == nullptr) {
            return nullptr;
        }
        set->particleView = hooks_->particleTarget(set->owner);
        return set->particleView;
    }

    std::span<::timeline::IParticleTarget* const>
    particleTargetsInHierarchy(const ::timeline::BindingId id,
                               const bool includeChildren) override {
        TargetSet* set = target(id);
        if (set == nullptr) {
            return {};
        }
        if (!includeChildren) {
            set->particleView = hooks_->particleTarget(set->owner);
            if (set->particleView == nullptr) {
                return {};
            }
            return {&set->particleView, 1};
        }
        set->particleHierarchyViews.clear();
        visitHierarchy(set->owner, [this, &set](const entt::entity entity, const bool) {
            const PersistentId targetId =
                world_ != nullptr ? world_->persistentId(entity) : PersistentId::invalid();
            if (targetId.valid()) {
                if (::timeline::IParticleTarget* particle = hooks_->particleTarget(targetId)) {
                    set->particleHierarchyViews.push_back(particle);
                }
            }
        });
        return {set->particleHierarchyViews.data(), set->particleHierarchyViews.size()};
    }

    ::timeline::IDirectorTarget* directorTarget(const ::timeline::BindingId id) override {
        TargetSet* set = target(id);
        return set != nullptr ? set->directorView : nullptr;
    }

    ::timeline::IPropertyTarget* propertyTarget(const ::timeline::BindingId id) override {
        TargetSet* set = target(id);
        return set != nullptr ? set->property.get() : nullptr;
    }

    std::span<::timeline::ITimeControl* const>
    timeControls(const ::timeline::BindingId id) override {
        TargetSet* set = target(id);
        if (set == nullptr || set->timeControlView == nullptr) {
            return {};
        }
        return {&set->timeControlView, 1};
    }

    std::span<::timeline::ITimeControl* const>
    timeControlsInHierarchy(const ::timeline::BindingId id, const bool includeChildren) override {
        TargetSet* set = target(id);
        if (set == nullptr || set->timeControlView == nullptr) {
            return {};
        }
        if (!includeChildren) {
            return {&set->timeControlView, 1};
        }
        if (!set->hierarchyTimeControlsBuilt) {
            buildTimeControlHierarchy(*set);
        }
        return {set->hierarchyTimeControlViews.data(), set->hierarchyTimeControlViews.size()};
    }

    std::span<::timeline::IDirectorTarget* const>
    directorTargetsInHierarchy(const ::timeline::BindingId id,
                               const bool includeChildren) override {
        TargetSet* set = target(id);
        if (set == nullptr) {
            return {};
        }
        if (!includeChildren) {
            if (set->directorView == nullptr) {
                return {};
            }
            return {&set->directorView, 1};
        }
        if (!set->hierarchyDirectorsBuilt) {
            buildDirectorHierarchy(*set);
        }
        return {set->hierarchyDirectorViews.data(), set->hierarchyDirectorViews.size()};
    }

    std::span<::timeline::ISignalTarget* const>
    signalTargets(const ::timeline::BindingId id) override {
        TargetSet* set = target(id);
        if (set == nullptr || set->signalView == nullptr) {
            return {};
        }
        return {&set->signalView, 1};
    }

    ::timeline::ObjectHandle resolveObject(::timeline::AssetId) override { return {}; }

    ::timeline::ObjectHandle directorObject() const override { return {}; }

    ::timeline::IActivationTarget* activationTargetOf(::timeline::ObjectHandle handle) override {
        PrefabInstance* instance = findPrefabInstance(handle);
        return instance != nullptr ? instance->activation.get() : nullptr;
    }

    std::span<::timeline::ISignalTarget* const> defaultReceivers() override {
        defaultSignalView_ = defaultSignal_.get();
        return {&defaultSignalView_, 1};
    }

    ::timeline::ObjectHandle instantiate(::timeline::AssetId prefab,
                                         ::timeline::ObjectHandle parent) override {
        if (!prefab.valid()) {
            return {};
        }
        PersistentId root = takePrefab(prefab.path);
        std::shared_ptr<TimelinePrefabSource> source;
        if (!root.valid()) {
            source = hooks_->prefabSource(prefab.path);
        }
        if (!root.valid() && source != nullptr) {
            if (world_ == nullptr) {
                return {};
            }
            std::string error;
            root = source->instantiate(*world_, parentRoot(parent), &error);
            if (!root.valid()) {
                const std::string message = "timeline prefab source failed: " + prefab.path +
                                            (error.empty() ? std::string() : " (" + error + ")");
                hooks_->warn(message.c_str());
                return {};
            }
        }
        if (!root.valid()) {
            const std::string message = "timeline prefab has no pool or source: " + prefab.path;
            hooks_->warn(message.c_str());
            return {};
        }
        if (source != nullptr) {
            hooks_->setActivation(root, false);
        }
        auto instance = std::make_unique<PrefabInstance>();
        instance->path = prefab.path;
        instance->root = root;
        instance->activation = std::make_unique<ActivationTarget>(hooks_, player_, root);
        instance->source = std::move(source);
        PrefabInstance* view = instance.get();
        prefabInstances_.push_back(std::move(instance));
        return ::timeline::ObjectHandle{view};
    }

    void destroy(::timeline::ObjectHandle handle) override {
        PrefabInstance* instance = findPrefabInstance(handle);
        if (instance == nullptr) {
            return;
        }
        destroyPrefabInstance(*instance);
        for (auto iterator = prefabInstances_.begin(); iterator != prefabInstances_.end();
             ++iterator) {
            if (iterator->get() == instance) {
                retiredPrefabInstances_.push_back(std::move(*iterator));
                prefabInstances_.erase(iterator);
                return;
            }
        }
    }

    void logWarning(const char* message) override { hooks_->warn(message); }

  private:
    PrefabInstance* findPrefabInstance(const ::timeline::ObjectHandle handle) const {
        if (handle.ptr == nullptr) {
            return nullptr;
        }
        for (const std::unique_ptr<PrefabInstance>& instance : prefabInstances_) {
            if (instance.get() == handle.ptr) {
                return instance.get();
            }
        }
        return nullptr;
    }

    PersistentId parentRoot(const ::timeline::ObjectHandle handle) const {
        const PrefabInstance* instance = findPrefabInstance(handle);
        return instance != nullptr ? instance->root : PersistentId::invalid();
    }

    PersistentId takePrefab(const std::string& path) {
        if (pools_ == nullptr) {
            return {};
        }
        std::vector<PersistentId>& pool = pools_->instances[path];
        while (!pool.empty()) {
            const PersistentId candidate = pool.back();
            pool.pop_back();
            if (world_ != nullptr && world_->lookup(candidate) == entt::null) {
                continue;
            }
            hooks_->setActivation(candidate, false);
            return candidate;
        }
        return {};
    }

    void releasePrefab(const std::string& path, const PersistentId root) {
        if (pools_ == nullptr || !root.valid()) {
            return;
        }
        if (world_ != nullptr) {
            hooks_->setActivation(root, false);
        }
        std::vector<PersistentId>& pool = pools_->instances[path];
        if (std::find(pool.begin(), pool.end(), root) == pool.end()) {
            pool.push_back(root);
        }
    }

    void destroyPrefabInstance(PrefabInstance& instance) {
        if (instance.source != nullptr) {
            if (world_ != nullptr) {
                instance.source->destroy(*world_, instance.root);
            }
            return;
        }
        releasePrefab(instance.path, instance.root);
    }

    void releasePrefabInstances() {
        for (const std::unique_ptr<PrefabInstance>& instance : prefabInstances_) {
            if (instance != nullptr) {
                destroyPrefabInstance(*instance);
            }
        }
        prefabInstances_.clear();
    }

    template <typename Fn> void visitHierarchy(const PersistentId owner, Fn&& visit) {
        if (world_ == nullptr || !owner.valid()) {
            return;
        }
        entt::registry& registry = world_->registry();
        const entt::entity root = world_->lookup(owner);
        if (root == entt::null) {
            return;
        }
        std::vector<entt::entity> stack{root};
        std::unordered_set<entt::entity> visited;
        while (!stack.empty()) {
            const entt::entity entity = stack.back();
            stack.pop_back();
            if (!registry.valid(entity) || !visited.insert(entity).second) {
                continue;
            }
            visit(entity, entity == root);
            const Children* children = registry.try_get<Children>(entity);
            if (children != nullptr) {
                for (auto iterator = children->value.rbegin(); iterator != children->value.rend();
                     ++iterator) {
                    stack.push_back(*iterator);
                }
            }
        }
    }

    void buildTimeControlHierarchy(TargetSet& set) {
        set.hierarchyTimeControlsBuilt = true;
        set.hierarchyTimeControlViews.push_back(set.timeControlView);
        visitHierarchy(set.owner, [this, &set](const entt::entity entity, const bool isRoot) {
            if (isRoot) {
                return;
            }
            const PersistentId id = world_->persistentId(entity);
            if (id.valid()) {
                auto target = std::make_unique<TimeControlTarget>(hooks_, player_, id);
                set.hierarchyTimeControlViews.push_back(target.get());
                set.childTimeControls.push_back(std::move(target));
            }
        });
    }

    void buildDirectorHierarchy(TargetSet& set) {
        set.hierarchyDirectorsBuilt = true;
        if (set.directorView != nullptr) {
            set.hierarchyDirectorViews.push_back(set.directorView);
        }
        const entt::entity playerEntity = world_ != nullptr ? world_->lookup(player_) : entt::null;
        visitHierarchy(set.owner,
                       [this, &set, playerEntity](const entt::entity entity, const bool isRoot) {
                           if (isRoot || entity == playerEntity) {
                               return;
                           }
                           if (world_->registry().try_get<TimelinePlayer>(entity) == nullptr) {
                               return;
                           }
                           const PersistentId id = world_->persistentId(entity);
                           if (!id.valid()) {
                               return;
                           }
                           auto target = std::make_unique<DirectorTarget>(hooks_, id);
                           set.hierarchyDirectorViews.push_back(target.get());
                           set.childDirectors.push_back(std::move(target));
                       });
    }

    TargetSet* target(const ::timeline::BindingId id) const {
        if (!id.valid() || id.index == 0 || static_cast<std::size_t>(id.index) > targets_.size()) {
            return nullptr;
        }
        return targets_[id.index - 1].get();
    }

    RuntimeHooks* hooks_ = nullptr;
    PersistentId player_{};
    World* world_ = nullptr;
    std::unique_ptr<SignalTarget> defaultSignal_;
    ::timeline::ISignalTarget* defaultSignalView_ = nullptr;
    std::vector<std::unique_ptr<TargetSet>> targets_;
    std::vector<std::unique_ptr<PrefabInstance>> prefabInstances_;
    std::vector<std::unique_ptr<PrefabInstance>> retiredPrefabInstances_;
    std::shared_ptr<PrefabPools> pools_;
};

struct AssetRecord {
    ::timeline::TimelineAsset asset;
    std::string sourcePath;
};

struct PlayerEntry {
    asset::AssetGuid guid{};
    const ::timeline::TimelineAsset* asset = nullptr;
    std::vector<PersistentId> bindings;
    std::vector<CameraTrackState> cameraTracks;
    std::vector<VideoTrackState> videoTracks;
    std::unique_ptr<Host> host;
    std::unique_ptr<::timeline::TimelinePlayer> runtime;
    double lastTime = 0.0;
};

const ::timeline::ParamValue* cameraParam(const ::timeline::ParamMap& params,
                                          const std::string_view key) {
    return ::timeline::findParam(params, key);
}

bool cameraNumber(const ::timeline::ParamMap& params, const std::string_view key, float& out) {
    const ::timeline::ParamValue* value = cameraParam(params, key);
    if (value == nullptr || value->type != ::timeline::ParamValue::Type::Number) {
        return false;
    }
    out = static_cast<float>(value->number);
    return true;
}

bool cameraBool(const ::timeline::ParamMap& params, const std::string_view key, bool& out) {
    const ::timeline::ParamValue* value = cameraParam(params, key);
    if (value == nullptr || value->type != ::timeline::ParamValue::Type::Bool) {
        return false;
    }
    out = value->boolean;
    return true;
}

bool videoString(const ::timeline::ParamMap& params, const std::string_view key, std::string& out) {
    const ::timeline::ParamValue* value = cameraParam(params, key);
    if (value == nullptr || value->type != ::timeline::ParamValue::Type::String) {
        return false;
    }
    out = value->text;
    return true;
}

bool videoNumber(const ::timeline::ParamMap& params, const std::string_view key, float& out) {
    const ::timeline::ParamValue* value = cameraParam(params, key);
    if (value == nullptr || value->type != ::timeline::ParamValue::Type::Number) {
        return false;
    }
    out = static_cast<float>(value->number);
    return true;
}

bool videoBool(const ::timeline::ParamMap& params, const std::string_view key, bool& out) {
    const ::timeline::ParamValue* value = cameraParam(params, key);
    if (value == nullptr || value->type != ::timeline::ParamValue::Type::Bool) {
        return false;
    }
    out = value->boolean;
    return true;
}

Quat eulerToQuat(const Vec3 degrees) {
    constexpr float kDegreesToRadians = 0.017453292519943295f;
    const float x = degrees.x * kDegreesToRadians * 0.5f;
    const float y = degrees.y * kDegreesToRadians * 0.5f;
    const float z = degrees.z * kDegreesToRadians * 0.5f;
    const float cx = std::cos(x);
    const float sx = std::sin(x);
    const float cy = std::cos(y);
    const float sy = std::sin(y);
    const float cz = std::cos(z);
    const float sz = std::sin(z);
    return Quat{sx * cy * cz - cx * sy * sz, cx * sy * cz + sx * cy * sz,
                cx * cy * sz - sx * sy * cz, cx * cy * cz + sx * sy * sz};
}

void applyCameraParams(const ::timeline::ParamMap& params, LocalTransform& transform,
                       camera::CameraRig& rig) {
    float value = 0.0f;
    bool flag = false;
    if (cameraNumber(params, "positionX", value)) {
        transform.position.x = value;
    }
    if (cameraNumber(params, "positionY", value)) {
        transform.position.y = value;
    }
    if (cameraNumber(params, "positionZ", value)) {
        transform.position.z = value;
    }
    Vec3 euler{};
    bool hasEuler = false;
    if (cameraNumber(params, "rotationX", value)) {
        euler.x = value;
        hasEuler = true;
    }
    if (cameraNumber(params, "rotationY", value)) {
        euler.y = value;
        hasEuler = true;
    }
    if (cameraNumber(params, "rotationZ", value)) {
        euler.z = value;
        hasEuler = true;
    }
    if (hasEuler) {
        transform.rotation = eulerToQuat(euler);
    }
    if (cameraBool(params, "enabled", flag)) {
        rig.enabled = flag;
    }
    if (cameraNumber(params, "priority", value)) {
        rig.priority = static_cast<std::int32_t>(value);
    }
    if (cameraNumber(params, "fieldOfView", value) || cameraNumber(params, "fov", value)) {
        rig.fieldOfView = value;
    }
    if (cameraNumber(params, "nearClip", value)) {
        rig.nearClip = value;
    }
    if (cameraNumber(params, "farClip", value)) {
        rig.farClip = value;
    }
    if (cameraBool(params, "orthographic", flag)) {
        rig.orthographic = flag;
    }
    if (cameraNumber(params, "orthographicSize", value)) {
        rig.orthographicSize = value;
    }
    if (cameraNumber(params, "dutchDegrees", value) || cameraNumber(params, "dutch", value)) {
        rig.dutchDegrees = value;
    }
    if (cameraNumber(params, "cullingMask", value)) {
        rig.cullingMask = static_cast<std::uint32_t>(value);
    }
    if (cameraNumber(params, "clearR", value)) {
        rig.clearColor.x = value;
    }
    if (cameraNumber(params, "clearG", value)) {
        rig.clearColor.y = value;
    }
    if (cameraNumber(params, "clearB", value)) {
        rig.clearColor.z = value;
    }
    if (cameraNumber(params, "clearA", value)) {
        rig.clearColor.w = value;
    }
}

const ::timeline::ClipDesc* activeCameraClip(const ::timeline::TimelineAsset& asset,
                                             const ::timeline::TrackDesc& track,
                                             const double time) {
    const ::timeline::ClipDesc* active = nullptr;
    for (const std::int32_t index : track.clips) {
        if (index < 0 || static_cast<std::size_t>(index) >= asset.clips.size()) {
            continue;
        }
        const ::timeline::ClipDesc& clip = asset.clips[static_cast<std::size_t>(index)];
        const double start = clip.time.start;
        const double end = clip.time.end();
        if (time + kTimeEpsilon < start) {
            continue;
        }
        if (end > start ? time >= end - kTimeEpsilon : time > start + kTimeEpsilon) {
            continue;
        }
        if (active == nullptr || start >= active->time.start) {
            active = &clip;
        }
    }
    return active;
}

const ::timeline::ClipDesc* activeVideoClip(const ::timeline::TimelineAsset& asset,
                                            const ::timeline::TrackDesc& track, const double time) {
    const ::timeline::ClipDesc* active = nullptr;
    for (const std::int32_t index : track.clips) {
        if (index < 0 || static_cast<std::size_t>(index) >= asset.clips.size()) {
            continue;
        }
        const ::timeline::ClipDesc& clip = asset.clips[static_cast<std::size_t>(index)];
        const double start = clip.time.start;
        const double end = clip.time.end();
        if (time + kTimeEpsilon < start) {
            continue;
        }
        if (end > start ? time >= end - kTimeEpsilon : time > start + kTimeEpsilon) {
            continue;
        }
        if (active == nullptr || start >= active->time.start) {
            active = &clip;
        }
    }
    return active;
}

void restoreCameraTrack(World& world, CameraTrackState& state) {
    if (!state.overridden) {
        return;
    }
    if (state.target.valid()) {
        const entt::entity entity = world.lookup(state.target);
        if (entity != entt::null) {
            if (state.hadTransform) {
                world.registry().emplace_or_replace<LocalTransform>(entity, state.transform);
            } else {
                world.registry().remove<LocalTransform>(entity);
            }
            if (state.hadRig) {
                world.registry().emplace_or_replace<camera::CameraRig>(entity, state.rig);
            } else {
                world.registry().remove<camera::CameraRig>(entity);
            }
        }
    }
    state.overridden = false;
    state.hadTransform = false;
    state.hadRig = false;
}

void restoreCameraTracks(World& world, PlayerEntry& entry) {
    for (CameraTrackState& state : entry.cameraTracks) {
        restoreCameraTrack(world, state);
    }
}

void applyCameraTracks(World& world, PlayerEntry& entry, const PersistentId player,
                       const double time, std::vector<TimelineCameraEvent>& events) {
    if (entry.asset == nullptr) {
        return;
    }
    if (entry.cameraTracks.size() < entry.asset->tracks.size()) {
        entry.cameraTracks.resize(entry.asset->tracks.size());
    }
    for (std::size_t index = 0; index < entry.asset->tracks.size(); ++index) {
        const ::timeline::TrackDesc& track = entry.asset->tracks[index];
        if (track.kind != ::timeline::TrackKind::Custom ||
            track.typeId != kTimelineCameraTrackType) {
            continue;
        }
        CameraTrackState& state = entry.cameraTracks[index];
        if (track.binding == ::timeline::kInvalidBindingSlot ||
            static_cast<std::size_t>(track.binding) >= entry.bindings.size()) {
            restoreCameraTrack(world, state);
            continue;
        }
        const PersistentId target = entry.bindings[static_cast<std::size_t>(track.binding)];
        if (!target.valid()) {
            restoreCameraTrack(world, state);
            continue;
        }

        const ::timeline::ClipDesc* clip = activeCameraClip(*entry.asset, track, time);
        const entt::entity entity = world.lookup(target);
        LocalTransform* transform =
            entity != entt::null ? world.registry().try_get<LocalTransform>(entity) : nullptr;
        if (clip == nullptr || transform == nullptr) {
            restoreCameraTrack(world, state);
            continue;
        }

        if (state.target != target) {
            restoreCameraTrack(world, state);
            state.target = target;
        }
        if (!state.overridden) {
            state.overridden = true;
            state.hadTransform = true;
            state.transform = *transform;
            if (const camera::CameraRig* rig =
                    world.registry().try_get<camera::CameraRig>(entity)) {
                state.hadRig = true;
                state.rig = *rig;
            } else {
                state.hadRig = false;
                state.rig = {};
            }
        }

        LocalTransform nextTransform = state.transform;
        camera::CameraRig nextRig = state.rig;
        applyCameraParams(track.params, nextTransform, nextRig);
        applyCameraParams(clip->asset.params, nextTransform, nextRig);
        *transform = nextTransform;
        if (state.hadRig) {
            world.registry().emplace_or_replace<camera::CameraRig>(entity, nextRig);
        }

        TimelineCameraEvent event;
        event.player = player;
        event.target = target;
        event.active = true;
        event.position = nextTransform.position;
        event.rotation = nextTransform.rotation;
        event.fieldOfView = nextRig.fieldOfView;
        event.nearClip = nextRig.nearClip;
        event.farClip = nextRig.farClip;
        event.orthographic = nextRig.orthographic;
        event.orthographicSize = nextRig.orthographicSize;
        event.dutchDegrees = nextRig.dutchDegrees;
        event.priority = nextRig.priority;
        event.cullingMask = nextRig.cullingMask;
        event.clearColor = nextRig.clearColor;
        events.push_back(event);
    }
}

VideoPlayer* videoPlayer(World& world, const PersistentId target) {
    if (!target.valid()) {
        return nullptr;
    }
    const entt::entity entity = world.lookup(target);
    if (entity == entt::null) {
        return nullptr;
    }
    return world.registry().try_get<VideoPlayer>(entity);
}

std::string videoClipPath(const ::timeline::TrackDesc& track, const ::timeline::ClipDesc& clip) {
    std::string path;
    videoString(track.params, "clip", path);
    videoString(track.params, "path", path);
    videoString(clip.asset.params, "clip", path);
    videoString(clip.asset.params, "path", path);
    return path;
}

void stopVideoTarget(World& world, const PersistentId target) {
    if (VideoPlayer* video = videoPlayer(world, target)) {
        video->paused = true;
    }
}

void stopVideoTracks(World& world, PlayerEntry& entry) {
    for (VideoTrackState& state : entry.videoTracks) {
        if (!state.active) {
            continue;
        }
        stopVideoTarget(world, state.target);
        state.active = false;
        state.clip.clear();
    }
}

void applyVideoTracks(World& world, PlayerEntry& entry, const PersistentId player,
                      const double time, const float dt, const TimelinePlaybackState playback,
                      std::vector<TimelineVideoEvent>& events) {
    if (entry.asset == nullptr) {
        return;
    }
    if (entry.videoTracks.size() < entry.asset->tracks.size()) {
        entry.videoTracks.resize(entry.asset->tracks.size());
    }
    const bool stopped = playback == TimelinePlaybackState::Stopped;
    const bool paused = playback == TimelinePlaybackState::Paused;

    for (std::size_t index = 0; index < entry.asset->tracks.size(); ++index) {
        const ::timeline::TrackDesc& track = entry.asset->tracks[index];
        if (track.kind != ::timeline::TrackKind::Custom ||
            track.typeId != kTimelineVideoTrackType) {
            continue;
        }
        VideoTrackState& state = entry.videoTracks[index];
        const PersistentId target =
            track.binding != ::timeline::kInvalidBindingSlot &&
                    static_cast<std::size_t>(track.binding) < entry.bindings.size()
                ? entry.bindings[static_cast<std::size_t>(track.binding)]
                : PersistentId::invalid();
        const ::timeline::ClipDesc* clip =
            !track.muted && !stopped ? activeVideoClip(*entry.asset, track, time) : nullptr;

        if (clip == nullptr || !target.valid()) {
            if (state.active) {
                TimelineVideoEvent event;
                event.action = TimelineVideoEvent::Action::Stop;
                event.player = player;
                event.target = state.target;
                event.clip = state.clip;
                event.time = state.localTime;
                event.duration = state.duration;
                events.push_back(std::move(event));
                stopVideoTarget(world, state.target);
                state.active = false;
                state.clip.clear();
            }
            continue;
        }

        const double duration = clip->time.duration;
        double localTime = time - clip->time.start;
        localTime = std::max(0.0, localTime);
        if (duration > 0.0) {
            localTime = std::min(localTime, duration);
        }

        const std::string clipPath = videoClipPath(track, *clip);
        bool loop = false;
        float speed = 1.0f;
        float volume = 1.0f;
        bool mute = false;
        videoBool(track.params, "loop", loop);
        videoBool(clip->asset.params, "loop", loop);
        videoNumber(track.params, "speed", speed);
        videoNumber(clip->asset.params, "speed", speed);
        videoNumber(track.params, "volume", volume);
        videoNumber(clip->asset.params, "volume", volume);
        videoBool(track.params, "mute", mute);
        videoBool(clip->asset.params, "mute", mute);
        speed = std::max(0.0f, speed);
        volume = std::max(0.0f, volume);

        VideoPlayer* video = videoPlayer(world, target);
        const bool start = !state.active || state.target != target || state.clip != clipPath;
        if (start) {
            if (state.active && state.target != target) {
                stopVideoTarget(world, state.target);
            }
            state.active = true;
            state.target = target;
            state.clip = clipPath;
            state.localTime = localTime;
            state.duration = duration;
            state.speed = speed;
            state.volume = volume;
            state.loop = loop;
            state.mute = mute;
            state.paused = paused;
            if (video != nullptr) {
                if (!clipPath.empty()) {
                    video->assetPath = clipPath;
                }
                video->playOnAwake = true;
                video->paused = paused;
                video->loop = loop;
                video->muted = mute;
                video->muteEmbeddedAudio = mute;
                video->volume = volume;
                video->playbackSpeed = speed;
                video->restartRequested = false;
                video->seekRequested = true;
                video->seekTime = localTime;
            }

            TimelineVideoEvent event;
            event.action = TimelineVideoEvent::Action::Start;
            event.player = player;
            event.target = target;
            event.clip = clipPath;
            event.time = localTime;
            event.duration = duration;
            event.loop = loop;
            event.missing = clipPath.empty();
            events.push_back(std::move(event));
            continue;
        }

        if (video != nullptr) {
            video->loop = loop;
            video->muted = mute;
            video->muteEmbeddedAudio = mute;
            video->volume = volume;
            video->playbackSpeed = speed;
        }

        if (state.paused != paused) {
            TimelineVideoEvent event;
            event.action =
                paused ? TimelineVideoEvent::Action::Pause : TimelineVideoEvent::Action::Resume;
            event.player = player;
            event.target = target;
            event.clip = clipPath;
            event.time = localTime;
            event.duration = duration;
            events.push_back(std::move(event));
            state.paused = paused;
            if (video != nullptr) {
                video->paused = paused;
            }
        }
        if (state.speed != speed) {
            TimelineVideoEvent event;
            event.action = TimelineVideoEvent::Action::Speed;
            event.player = player;
            event.target = target;
            event.clip = clipPath;
            event.value = speed;
            event.time = localTime;
            event.duration = duration;
            events.push_back(std::move(event));
            state.speed = speed;
        }
        if (state.volume != volume) {
            TimelineVideoEvent event;
            event.action = TimelineVideoEvent::Action::Volume;
            event.player = player;
            event.target = target;
            event.clip = clipPath;
            event.value = volume;
            event.time = localTime;
            event.duration = duration;
            events.push_back(std::move(event));
            state.volume = volume;
        }
        if (state.loop != loop) {
            TimelineVideoEvent event;
            event.action = TimelineVideoEvent::Action::Loop;
            event.player = player;
            event.target = target;
            event.clip = clipPath;
            event.loop = loop;
            event.time = localTime;
            event.duration = duration;
            events.push_back(std::move(event));
            state.loop = loop;
        }
        if (state.mute != mute) {
            TimelineVideoEvent event;
            event.action = TimelineVideoEvent::Action::Mute;
            event.player = player;
            event.target = target;
            event.clip = clipPath;
            event.value = mute ? 1.0f : 0.0f;
            event.time = localTime;
            event.duration = duration;
            events.push_back(std::move(event));
            state.mute = mute;
        }

        const double expected =
            state.localTime + (state.paused ? 0.0 : static_cast<double>(dt) * state.speed);
        const bool jump = std::abs(localTime - expected) > 1e-4;
        TimelineVideoEvent event;
        event.action = TimelineVideoEvent::Action::SetTime;
        event.player = player;
        event.target = target;
        event.clip = clipPath;
        event.time = localTime;
        event.duration = duration;
        event.loop = loop;
        events.push_back(std::move(event));
        if (jump && video != nullptr) {
            video->seekRequested = true;
            video->seekTime = localTime;
        }
        state.localTime = localTime;
        state.duration = duration;
    }
}

#endif

class TimelineRuntime final
#if defined(HBN_HAS_TIMELINE)
    : public RuntimeHooks
#endif
{
  public:
    TimelineRuntime();
    ~TimelineRuntime();

    bool loadAsset(asset::AssetGuid guid, std::span<const std::byte> json, std::string* error);
    bool loadAsset(asset::AssetService& assets, asset::AssetGuid guid,
                   const TimelineLocalizationOptions& options, std::string* error);
    bool reloadLocalizedAssets(World& world, asset::AssetService& assets,
                               const TimelineLocalizationOptions& options, std::string* error);
    const TimelineLocalizationReport& localizationReport() const noexcept {
        return localizationReport_;
    }
    void unloadAsset(asset::AssetGuid guid);
#if defined(HBN_HAS_TIMELINE)
    void setAssetService(asset::AssetService* assets) noexcept { assetService_ = assets; }
    void setSourceRoot(std::string root) { sourceRoot_ = std::move(root); }
    void setPropertyRegistry(AnimatablePropertyRegistry* registry) noexcept {
        propertyRegistry_ = registry;
    }
    void setMuteAudioScrubbing(bool mute) noexcept;
    bool muteAudioScrubbing() const noexcept { return muteAudioScrubbing_; }
#else
    void setAssetService(asset::AssetService* assets) noexcept { (void)assets; }
    void setSourceRoot(std::string root) { (void)root; }
    void setPropertyRegistry(AnimatablePropertyRegistry* registry) noexcept { (void)registry; }
    void setMuteAudioScrubbing(bool mute) noexcept { (void)mute; }
    bool muteAudioScrubbing() const noexcept { return true; }
#endif
    bool loadAnimationClip(std::string_view path, std::span<const std::byte> bytes,
                           std::string* error);
    bool loadTrackCurves(std::string_view path, std::span<const std::byte> json,
                         std::string* error);
    bool loadAvatarMask(std::string_view path, std::span<const std::byte> json, std::string* error);
    bool loadNestedTimeline(std::string_view path, std::span<const std::byte> json,
                            std::string* error);
    void registerAudioClip(std::string_view path, double duration);
    bool hasAnimationClip(std::string_view path) const noexcept;
    bool hasAvatarMask(std::string_view path) const noexcept;
    bool hasNestedTimeline(std::string_view path) const noexcept;
    bool registerPrefabInstance(std::string_view path, PersistentId instance, std::string* error);
    bool registerPrefabSource(std::string_view path, std::shared_ptr<TimelinePrefabSource> source,
                              std::string* error);
    void unregisterPrefabSource(std::string_view path) noexcept;
    bool registerParticleTarget(PersistentId target,
                                std::shared_ptr<TimelineParticleTarget> particle,
                                std::string* error);
    void unregisterParticleTarget(PersistentId target) noexcept;
    bool update(World& world, float dt, std::string* error);
    bool play(World& world, PersistentId player);
    bool pause(World& world, PersistentId player);
    bool stop(World& world, PersistentId player);
    bool setTime(World& world, PersistentId player, double time);

    const std::vector<TimelineSignalEvent>& signals() const noexcept { return signals_; }
    const std::vector<TimelineAudioEvent>& audioEvents() const noexcept { return audioEvents_; }
    const std::vector<TimelineVideoEvent>& videoEvents() const noexcept { return videoEvents_; }
    const std::vector<TimelineCameraEvent>& cameraEvents() const noexcept { return cameraEvents_; }
    const std::vector<TimelineActivationEvent>& activationEvents() const noexcept {
        return activationEvents_;
    }
    const std::vector<TimelineControlEvent>& controlEvents() const noexcept {
        return controlEvents_;
    }
    const TimelineServiceStats& stats() const noexcept { return stats_; }
    void reset() noexcept;

#if defined(HBN_HAS_TIMELINE)
    World& world() override { return *world_; }
    void writeLocal(PersistentId entity, const anim::Transform& transform) override;
    const anim::Clip* clip(std::uint64_t hash) const override;
    const ::timeline::AudioClip* audioClip(std::uint64_t hash, std::string_view path) override;
    const anim::AvatarMask* avatarMask(std::uint64_t hash) const;
    const ::timeline::TimelineAsset* nestedTimeline(std::uint64_t hash) const;
    void emitSignal(const TimelineSignalEvent& event) override;
    void emitAudio(const TimelineAudioEvent& event) override;
    void emitVideo(const TimelineVideoEvent& event);
    void emitActivation(const TimelineActivationEvent& event) override;
    void emitControl(const TimelineControlEvent& event) override;
    bool timelineDuration(asset::AssetGuid guid, double* duration) const override;
    void markDirectorControlled(PersistentId target) override;
    void setActivation(PersistentId target, bool active) override;
    ::timeline::IParticleTarget* particleTarget(PersistentId target) override;
    bool setPropertyFloat(PersistentId target, std::uint32_t hash, float value) override;
    bool propertyRegistryAvailable() const override { return propertyRegistry_ != nullptr; }
    std::shared_ptr<TimelinePrefabSource> prefabSource(std::string_view path) override;
    void warn(const char* message) override;
#endif

  private:
    void clearEvents();
    void syncPlayers();
    void removeMissingPlayers(const std::unordered_set<PersistentId>& seen);
#if defined(HBN_HAS_TIMELINE)
    bool rebuildPlayer(const PersistentId id, const TimelinePlayer& source);
    bool updatePlayer(const PersistentId id, TimelinePlayer& source, float dt);
    void capturePlayerTimes(World& world);
    void clearPlayers();
    bool readSourceBytes(std::string_view path, std::vector<std::byte>& bytes,
                         std::string* error) const;
    bool autoLoadTimelineReferences(const ::timeline::TimelineAsset& asset, int depth);
#endif

    World* world_ = nullptr;
    TimelineServiceStats stats_{};
    std::vector<TimelineSignalEvent> signals_;
    std::vector<TimelineAudioEvent> audioEvents_;
    std::vector<TimelineVideoEvent> videoEvents_;
    std::vector<TimelineCameraEvent> cameraEvents_;
    std::vector<TimelineActivationEvent> activationEvents_;
    std::vector<TimelineControlEvent> controlEvents_;
    std::string lastWarning_;
    TimelineLocalizationReport localizationReport_;
#if defined(HBN_HAS_TIMELINE)
    std::unordered_map<asset::AssetGuid, std::unique_ptr<AssetRecord>, GuidHash> assets_;
    std::unordered_map<asset::AssetGuid, ::timeline::TimelineAsset, GuidHash> baseAssets_;
    std::unordered_map<std::uint64_t, std::unique_ptr<anim::Clip>> clips_;
    std::unordered_map<std::uint64_t, std::unique_ptr<::timeline::AudioClip>> audioClips_;
    std::unordered_map<std::uint64_t, std::unique_ptr<anim::AvatarMask>> avatarMasks_;
    std::unordered_map<std::uint64_t, std::unique_ptr<::timeline::TimelineAsset>> nestedTimelines_;
    std::unordered_set<std::uint64_t> loadingNestedTimelines_;
    std::unordered_set<PersistentId, PersistentIdHash> controlledDirectors_;
    std::unordered_map<std::string, std::shared_ptr<TimelinePrefabSource>> prefabSources_;
    std::unordered_map<PersistentId, ParticleTargetEntry, PersistentIdHash> particleTargets_;
    std::vector<ParticleTargetEntry> retiredParticleTargets_;
    std::unordered_map<PersistentId, PlayerEntry, PersistentIdHash> players_;
    std::shared_ptr<PrefabPools> pools_;
    asset::AssetService* assetService_ = nullptr;
    std::string sourceRoot_;
    AnimatablePropertyRegistry* propertyRegistry_ = nullptr;
    bool muteAudioScrubbing_ = true;
#endif
};

#if defined(HBN_HAS_TIMELINE)
TimelineRuntime::TimelineRuntime() : pools_(std::make_shared<PrefabPools>()) {}
#else
TimelineRuntime::TimelineRuntime() = default;
#endif
TimelineRuntime::~TimelineRuntime() = default;

#if defined(HBN_HAS_TIMELINE)
void TimelineRuntime::setMuteAudioScrubbing(const bool mute) noexcept {
    muteAudioScrubbing_ = mute;
    for (auto& [id, entry] : players_) {
        (void)id;
        if (entry.runtime != nullptr) {
            entry.runtime->setMuteAudioScrubbing(mute);
        }
    }
}
#endif

void TimelineRuntime::clearEvents() {
    signals_.clear();
    audioEvents_.clear();
    videoEvents_.clear();
    cameraEvents_.clear();
    activationEvents_.clear();
    controlEvents_.clear();
}

#if defined(HBN_HAS_TIMELINE)

void TimelineRuntime::writeLocal(const PersistentId id, const anim::Transform& transform) {
    if (world_ == nullptr) {
        return;
    }
    const entt::entity entity = world_->lookup(id);
    if (entity == entt::null) {
        return;
    }
    LocalTransform* local = world_->registry().try_get<LocalTransform>(entity);
    if (local == nullptr) {
        return;
    }
    local->position =
        Vec3{transform.translation.x, transform.translation.y, transform.translation.z};
    local->rotation = fromAnim(transform.rotation);
    local->scale = Vec3{transform.scale.x, transform.scale.y, transform.scale.z};
}

const anim::Clip* TimelineRuntime::clip(const std::uint64_t hash) const {
    const auto found = clips_.find(hash);
    return found != clips_.end() ? found->second.get() : nullptr;
}

const ::timeline::AudioClip* TimelineRuntime::audioClip(const std::uint64_t hash,
                                                        const std::string_view path) {
    const auto found = audioClips_.find(hash);
    if (found != audioClips_.end()) {
        return found->second.get();
    }
    auto clip = std::make_unique<::timeline::AudioClip>();
    clip->path = std::string(path);
    clip->duration = 1.0;
    const auto inserted = audioClips_.emplace(hash, std::move(clip));
    return inserted.first->second.get();
}

void TimelineRuntime::emitSignal(const TimelineSignalEvent& event) {
    signals_.push_back(event);
    if (world_ != nullptr) {
        world_->events().enqueue(event);
    }
}

void TimelineRuntime::emitAudio(const TimelineAudioEvent& event) {
    audioEvents_.push_back(event);
    if (world_ != nullptr) {
        world_->events().enqueue(event);
    }
}

void TimelineRuntime::emitVideo(const TimelineVideoEvent& event) {
    videoEvents_.push_back(event);
    if (world_ != nullptr) {
        world_->events().enqueue(event);
    }
}

void TimelineRuntime::emitActivation(const TimelineActivationEvent& event) {
    activationEvents_.push_back(event);
    if (world_ != nullptr) {
        world_->events().enqueue(event);
    }
}

void TimelineRuntime::emitControl(const TimelineControlEvent& event) {
    controlEvents_.push_back(event);
    if (world_ != nullptr) {
        world_->events().enqueue(event);
    }
}

bool TimelineRuntime::timelineDuration(const asset::AssetGuid guid, double* duration) const {
    if (duration == nullptr) {
        return false;
    }
    const auto found = assets_.find(guid);
    if (found == assets_.end() || !found->second) {
        return false;
    }
    *duration = found->second->asset.duration;
    return true;
}

void TimelineRuntime::markDirectorControlled(const PersistentId target) {
    if (target.valid()) {
        controlledDirectors_.insert(target);
    }
}

void TimelineRuntime::setActivation(const PersistentId target, const bool active) {
    if (world_ == nullptr || !target.valid()) {
        return;
    }
    World* world = world_;
    world_->commands().withComponent(target, [world, active](const entt::entity value) {
        if (active) {
            world->registry().remove<Disabled>(value);
        } else {
            world->registry().emplace_or_replace<Disabled>(value, Disabled{1});
        }
    });
}

::timeline::IParticleTarget* TimelineRuntime::particleTarget(const PersistentId target) {
    const auto found = particleTargets_.find(target);
    return found != particleTargets_.end() ? found->second.adapter.get() : nullptr;
}

bool TimelineRuntime::setPropertyFloat(const PersistentId target, const std::uint32_t hash,
                                       const float value) {
    if (propertyRegistry_ == nullptr || world_ == nullptr || !target.valid()) {
        return false;
    }
    if (!propertyRegistry_->setFloat(*world_, target, hash, value)) {
        ++stats_.warnings;
        return false;
    }
    return true;
}

std::shared_ptr<TimelinePrefabSource> TimelineRuntime::prefabSource(const std::string_view path) {
    const auto found = prefabSources_.find(std::string(path));
    return found != prefabSources_.end() ? found->second : nullptr;
}

void TimelineRuntime::warn(const char* message) {
    ++stats_.warnings;
    if (message != nullptr) {
        lastWarning_ = message;
    }
}

bool TimelineRuntime::registerPrefabInstance(const std::string_view path,
                                             const PersistentId instance, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (path.empty()) {
        if (error != nullptr) {
            *error = "prefab instance path is empty";
        }
        return false;
    }
    if (!instance.valid()) {
        if (error != nullptr) {
            *error = "prefab instance id is invalid";
        }
        return false;
    }
    std::vector<PersistentId>& pool = pools_->instances[std::string(path)];
    if (std::find(pool.begin(), pool.end(), instance) != pool.end()) {
        if (error != nullptr) {
            *error = "prefab instance is already registered";
        }
        return false;
    }
    pool.push_back(instance);
    return true;
}

bool TimelineRuntime::registerPrefabSource(const std::string_view path,
                                           std::shared_ptr<TimelinePrefabSource> source,
                                           std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (path.empty()) {
        if (error != nullptr) {
            *error = "prefab source path is empty";
        }
        return false;
    }
    if (source == nullptr) {
        if (error != nullptr) {
            *error = "prefab source is null";
        }
        return false;
    }
    std::string key(path);
    if (prefabSources_.contains(key)) {
        if (error != nullptr) {
            *error = "prefab source is already registered";
        }
        return false;
    }
    prefabSources_.emplace(std::move(key), std::move(source));
    return true;
}

void TimelineRuntime::unregisterPrefabSource(const std::string_view path) noexcept {
    prefabSources_.erase(std::string(path));
}

bool TimelineRuntime::registerParticleTarget(const PersistentId target,
                                             std::shared_ptr<TimelineParticleTarget> particle,
                                             std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (!target.valid()) {
        if (error != nullptr) {
            *error = "particle target id is invalid";
        }
        return false;
    }
    if (particle == nullptr) {
        if (error != nullptr) {
            *error = "particle target is null";
        }
        return false;
    }
    if (particleTargets_.contains(target)) {
        if (error != nullptr) {
            *error = "particle target is already registered";
        }
        return false;
    }
    auto adapter = std::make_unique<ParticleTargetAdapter>(particle.get());
    particleTargets_.emplace(target, ParticleTargetEntry{std::move(particle), std::move(adapter)});
    return true;
}

void TimelineRuntime::unregisterParticleTarget(const PersistentId target) noexcept {
    const auto found = particleTargets_.find(target);
    if (found == particleTargets_.end()) {
        return;
    }
    found->second.adapter->deactivate();
    retiredParticleTargets_.push_back(std::move(found->second));
    particleTargets_.erase(found);
}

#endif

#if !defined(HBN_HAS_TIMELINE)
bool TimelineRuntime::registerPrefabInstance(const std::string_view path,
                                             const PersistentId instance, std::string* error) {
    (void)path;
    (void)instance;
    if (error != nullptr) {
        *error = "TimelineCpp is unavailable";
    }
    return false;
}

bool TimelineRuntime::registerPrefabSource(const std::string_view path,
                                           std::shared_ptr<TimelinePrefabSource> source,
                                           std::string* error) {
    (void)path;
    (void)source;
    if (error != nullptr) {
        *error = "TimelineCpp is unavailable";
    }
    return false;
}

void TimelineRuntime::unregisterPrefabSource(const std::string_view path) noexcept { (void)path; }

bool TimelineRuntime::registerParticleTarget(const PersistentId target,
                                             std::shared_ptr<TimelineParticleTarget> particle,
                                             std::string* error) {
    (void)target;
    (void)particle;
    if (error != nullptr) {
        *error = "TimelineCpp is unavailable";
    }
    return false;
}

void TimelineRuntime::unregisterParticleTarget(const PersistentId target) noexcept { (void)target; }
#endif

bool TimelineRuntime::loadAsset(const asset::AssetGuid guid, const std::span<const std::byte> json,
                                std::string* error) {
#if defined(HBN_HAS_TIMELINE)
    if (error != nullptr) {
        error->clear();
    }
    ::timeline::TimelineAsset asset;
    if (!parseTimelineAsset(json, asset, error)) {
        return false;
    }
    if (!baseAssets_.contains(guid)) {
        baseAssets_.emplace(guid, asset);
    }
    auto record = std::make_unique<AssetRecord>();
    record->asset = std::move(asset);
    assets_.insert_or_assign(guid, std::move(record));
    stats_.assets = assets_.size();
    localizationReport_ = {};
    if (assetService_ != nullptr || !sourceRoot_.empty()) {
        if (!autoLoadTimelineReferences(assets_.at(guid)->asset, 0)) {
            ++stats_.warnings;
        }
    }
    return true;
#else
    (void)guid;
    (void)json;
    if (error != nullptr) {
        *error = "TimelineCpp is unavailable";
    }
    return false;
#endif
}

bool TimelineRuntime::loadAsset(asset::AssetService& assets, const asset::AssetGuid guid,
                                const TimelineLocalizationOptions& options, std::string* error) {
#if defined(HBN_HAS_TIMELINE)
    if (error != nullptr) {
        error->clear();
    }
    TimelineLocalizationReport report;
    std::vector<std::byte> bytes;
    if (!readTimelineAsset(assets, guid, bytes, error)) {
        report.errors.push_back(error != nullptr ? *error : "could not read timeline asset");
        localizationReport_ = std::move(report);
        return false;
    }
    ::timeline::TimelineAsset parsed;
    if (!parseTimelineAsset(bytes, parsed, error)) {
        report.errors.push_back(error != nullptr ? *error : "could not parse timeline asset");
        localizationReport_ = std::move(report);
        return false;
    }

    const auto base = baseAssets_.find(guid);
    if (base != baseAssets_.end()) {
        validateTimelineLocalization(base->second, parsed, options, report);
    } else {
        validateTimelineLocalization(parsed, parsed, options, report);
        if (assets.activeLanguagePack().empty()) {
            baseAssets_.emplace(guid, parsed);
        }
    }
    localizationReport_ = std::move(report);
    if (!localizationReport_.valid()) {
        return fail(error, localizationReport_.errors.front());
    }

    auto record = std::make_unique<AssetRecord>();
    record->asset = std::move(parsed);
    if (const auto info = assets.findByGuid(guid)) {
        record->sourcePath = info->path;
    }
    assets_.insert_or_assign(guid, std::move(record));
    stats_.assets = assets_.size();
    stats_.warnings += localizationReport_.warnings.size();
    if (assetService_ != nullptr || !sourceRoot_.empty()) {
        if (!autoLoadTimelineReferences(assets_.at(guid)->asset, 0)) {
            ++stats_.warnings;
        }
    }
    return true;
#else
    (void)assets;
    (void)guid;
    (void)options;
    if (error != nullptr) {
        *error = "TimelineCpp is unavailable";
    }
    return false;
#endif
}

bool TimelineRuntime::reloadLocalizedAssets(World& world, asset::AssetService& assets,
                                            const TimelineLocalizationOptions& options,
                                            std::string* error) {
#if defined(HBN_HAS_TIMELINE)
    if (error != nullptr) {
        error->clear();
    }

    std::unordered_map<asset::AssetGuid, std::unique_ptr<AssetRecord>, GuidHash> nextAssets;
    nextAssets.reserve(assets_.size());
    TimelineLocalizationReport report;
    for (const auto& [guid, current] : assets_) {
        (void)current;
        std::vector<std::byte> bytes;
        if (!readTimelineAsset(assets, guid, bytes, error)) {
            report.errors.push_back(error != nullptr ? *error : "could not read timeline asset");
            localizationReport_ = std::move(report);
            return false;
        }
        ::timeline::TimelineAsset parsed;
        if (!parseTimelineAsset(bytes, parsed, error)) {
            report.errors.push_back(error != nullptr ? *error : "could not parse timeline asset");
            localizationReport_ = std::move(report);
            return false;
        }
        const auto base = baseAssets_.find(guid);
        if (base != baseAssets_.end()) {
            validateTimelineLocalization(base->second, parsed, options, report);
        } else {
            validateTimelineLocalization(parsed, parsed, options, report);
        }
        if (!report.valid()) {
            localizationReport_ = std::move(report);
            return fail(error, localizationReport_.errors.front());
        }
        auto record = std::make_unique<AssetRecord>();
        record->asset = std::move(parsed);
        nextAssets.emplace(guid, std::move(record));
    }
    if (!report.valid()) {
        localizationReport_ = std::move(report);
        return fail(error, localizationReport_.errors.front());
    }

    if (nextAssets.empty()) {
        localizationReport_ = std::move(report);
        return true;
    }

    capturePlayerTimes(world);
    clearPlayers();
    assets_.swap(nextAssets);
    stats_.assets = assets_.size();
    localizationReport_ = std::move(report);
    stats_.warnings += localizationReport_.warnings.size();
    world_ = &world;
    return update(world, 0.0f, error);
#else
    (void)world;
    (void)assets;
    (void)options;
    if (error != nullptr) {
        *error = "TimelineCpp is unavailable";
    }
    return false;
#endif
}

void TimelineRuntime::unloadAsset(const asset::AssetGuid guid) {
#if defined(HBN_HAS_TIMELINE)
    assets_.erase(guid);
    baseAssets_.erase(guid);
    stats_.assets = assets_.size();
#else
    (void)guid;
#endif
}

bool TimelineRuntime::loadAnimationClip(const std::string_view path,
                                        const std::span<const std::byte> bytes,
                                        std::string* error) {
#if defined(HBN_HAS_TIMELINE)
    if (error != nullptr) {
        error->clear();
    }
    const auto* data = reinterpret_cast<const unsigned char*>(bytes.data());
    std::unique_ptr<anim::Clip> clip = anim::decodeClip(anim::ByteSpan(data, bytes.size()), error);
    if (!clip) {
        return false;
    }
    const std::uint64_t hash = ::timeline::AssetId::fromPath(path).hash;
    clips_.insert_or_assign(hash, std::move(clip));
    return true;
#else
    (void)path;
    (void)bytes;
    if (error != nullptr) {
        *error = "TimelineCpp is unavailable";
    }
    return false;
#endif
}

bool TimelineRuntime::loadTrackCurves(const std::string_view path,
                                      const std::span<const std::byte> json, std::string* error) {
#if defined(HBN_HAS_TIMELINE)
    if (error != nullptr) {
        error->clear();
    }
    constexpr std::size_t kMaxCurvesBytes = 4U * 1024U * 1024U;
    constexpr std::size_t kMaxCurveChannels = 64U;
    constexpr std::size_t kMaxCurveKeys = 4096U;
    constexpr double kCurveTimeEpsilon = 1.0e-9;
    if (path.empty()) {
        return fail(error, "track curves path is empty");
    }
    if (json.empty()) {
        return fail(error, "track curves sidecar is empty");
    }
    if (json.size() > kMaxCurvesBytes) {
        return fail(error, "track curves sidecar exceeds 4 MiB");
    }

    ::timeline::JsonValue root;
    ::timeline::JsonParseError parseError;
    const std::string_view text(reinterpret_cast<const char*>(json.data()), json.size());
    if (!::timeline::JsonParser::parse(text, root, parseError)) {
        return fail(error, "invalid track curves JSON at " + std::to_string(parseError.line) + ":" +
                               std::to_string(parseError.column) + ": " + parseError.message);
    }
    if (!root.isObject()) {
        return fail(error, "track curves sidecar must be a JSON object");
    }
    if (const auto* version = root.find("version"); version != nullptr) {
        if (!version->isNumber() || version->asNumber() != 1.0) {
            return fail(error, "track curves version must be 1");
        }
    }

    double duration = 0.0;
    if (const auto* value = root.find("duration"); value != nullptr && !value->isNull()) {
        if (!value->isNumber() || !std::isfinite(value->asNumber()) || value->asNumber() < 0.0) {
            return fail(error, "track curves duration must be >= 0");
        }
        duration = value->asNumber();
    }

    const auto* curves = root.find("curves");
    if (curves == nullptr || !curves->isArray()) {
        return fail(error, "track curves must contain a curves array");
    }
    if (curves->size() > kMaxCurveChannels) {
        return fail(error, "track curves contains more than 64 channels");
    }

    auto clip = std::make_unique<anim::Clip>();
    clip->type = anim::ClipType::BoneLocal;
    clip->length = static_cast<float>(duration);
    for (std::size_t channelIndex = 0; channelIndex < curves->size(); ++channelIndex) {
        const auto* item = curves->at(channelIndex);
        if (item == nullptr || !item->isObject()) {
            return fail(error,
                        "track curves[" + std::to_string(channelIndex) + "] must be an object");
        }
        const auto* propertyPath = item->find("path");
        const auto* attribute = item->find("attribute");
        const auto* keys = item->find("keys");
        if (propertyPath == nullptr || !propertyPath->isString() ||
            propertyPath->asString().empty()) {
            return fail(error, "track curves[" + std::to_string(channelIndex) +
                                   "].path must be a non-empty string");
        }
        if (attribute == nullptr || !attribute->isString() || attribute->asString().empty()) {
            return fail(error, "track curves[" + std::to_string(channelIndex) +
                                   "].attribute must be a non-empty string");
        }
        if (keys == nullptr || !keys->isArray()) {
            return fail(error,
                        "track curves[" + std::to_string(channelIndex) + "].keys must be an array");
        }
        if (keys->size() > kMaxCurveKeys) {
            return fail(error, "track curves[" + std::to_string(channelIndex) +
                                   "].keys exceeds 4096 keys");
        }

        anim::PropertyChannel property;
        property.path = anim::hashString(propertyPath->asString());
        property.attribute = anim::hashString(attribute->asString());
        double previousTime = -std::numeric_limits<double>::infinity();
        for (std::size_t keyIndex = 0; keyIndex < keys->size(); ++keyIndex) {
            const auto* key = keys->at(keyIndex);
            if (key == nullptr || !key->isArray() || (key->size() != 2 && key->size() != 4)) {
                return fail(error, "track curves[" + std::to_string(channelIndex) + "].keys[" +
                                       std::to_string(keyIndex) +
                                       "] must be [t,v] or [t,v,inTangent,outTangent]");
            }
            double values[4] = {0.0, 0.0, 0.0, 0.0};
            for (std::size_t valueIndex = 0; valueIndex < key->size(); ++valueIndex) {
                const auto* value = key->at(valueIndex);
                if (value == nullptr || !value->isNumber() || !std::isfinite(value->asNumber())) {
                    return fail(error, "track curve keys must contain finite numbers");
                }
                values[valueIndex] = value->asNumber();
            }
            if (keyIndex > 0 && values[0] < previousTime - kCurveTimeEpsilon) {
                return fail(error, "track curve keys must be sorted by time");
            }
            previousTime = values[0];
            anim::Keyframe frame;
            frame.time = static_cast<float>(values[0]);
            frame.value = static_cast<float>(values[1]);
            if (key->size() == 4) {
                frame.inSlope = static_cast<float>(values[2]);
                frame.outSlope = static_cast<float>(values[3]);
            }
            property.curve.keys.push_back(frame);
            clip->length = std::max(clip->length, frame.time);
        }
        clip->properties.push_back(std::move(property));
    }

    const std::uint64_t hash = ::timeline::AssetId::fromPath(path).hash;
    clips_.insert_or_assign(hash, std::move(clip));
    return true;
#else
    (void)path;
    (void)json;
    if (error != nullptr) {
        *error = "TimelineCpp is unavailable";
    }
    return false;
#endif
}

bool TimelineRuntime::loadAvatarMask(const std::string_view path,
                                     const std::span<const std::byte> json, std::string* error) {
#if defined(HBN_HAS_TIMELINE)
    if (error != nullptr) {
        error->clear();
    }
    ::timeline::JsonValue root;
    ::timeline::JsonParseError parseError;
    const std::string text(reinterpret_cast<const char*>(json.data()), json.size());
    if (!::timeline::JsonParser::parse(text, root, parseError)) {
        return fail(error, "avatar mask JSON parse failed: " + parseError.toString());
    }
    auto mask = std::make_unique<anim::AvatarMask>();
    const ::timeline::JsonValue* weights = root.getArray("boneWeights");
    if (weights != nullptr) {
        mask->boneWeights.reserve(weights->items().size());
        for (const ::timeline::JsonValue& item : weights->items()) {
            if (!item.isNumber()) {
                return fail(error, "avatar mask boneWeights must be numeric");
            }
            mask->boneWeights.push_back(static_cast<float>(item.asNumber()));
        }
    } else if (const ::timeline::JsonValue* bones = root.getArray("bones")) {
        mask->boneWeights.reserve(bones->items().size());
        for (const ::timeline::JsonValue& item : bones->items()) {
            if (!item.isObject()) {
                return fail(error, "avatar mask bones must be objects");
            }
            mask->boneWeights.push_back(static_cast<float>(item.getNumber("weight", 0.0)));
        }
    } else {
        return fail(error, "avatar mask has no boneWeights or bones");
    }
    const std::uint64_t hash = ::timeline::AssetId::fromPath(path).hash;
    avatarMasks_.insert_or_assign(hash, std::move(mask));
    return true;
#else
    (void)path;
    (void)json;
    if (error != nullptr) {
        *error = "TimelineCpp is unavailable";
    }
    return false;
#endif
}

bool TimelineRuntime::loadNestedTimeline(const std::string_view path,
                                         const std::span<const std::byte> json,
                                         std::string* error) {
#if defined(HBN_HAS_TIMELINE)
    if (error != nullptr) {
        error->clear();
    }
    const std::uint64_t hash = ::timeline::AssetId::fromPath(path).hash;
    if (loadingNestedTimelines_.contains(hash)) {
        return fail(error, "nested timeline cycle: " + std::string(path));
    }
    if (loadingNestedTimelines_.size() >= 8) {
        return fail(error, "nested timeline depth exceeds 8");
    }
    ::timeline::TimelineAsset nested;
    if (!parseTimelineAsset(json, nested, error)) {
        return false;
    }
    auto record = std::make_unique<::timeline::TimelineAsset>(std::move(nested));
    const ::timeline::TimelineAsset& stored = *record;
    nestedTimelines_.insert_or_assign(hash, std::move(record));
    loadingNestedTimelines_.insert(hash);
    autoLoadTimelineReferences(stored, 1);
    loadingNestedTimelines_.erase(hash);
    return true;
#else
    (void)path;
    (void)json;
    if (error != nullptr) {
        *error = "TimelineCpp is unavailable";
    }
    return false;
#endif
}

void TimelineRuntime::registerAudioClip(const std::string_view path, const double duration) {
#if defined(HBN_HAS_TIMELINE)
    const std::uint64_t hash = ::timeline::AssetId::fromPath(path).hash;
    auto clip = std::make_unique<::timeline::AudioClip>();
    clip->path = std::string(path);
    clip->duration = duration > 0.0 ? duration : 1.0;
    audioClips_.insert_or_assign(hash, std::move(clip));
#else
    (void)path;
    (void)duration;
#endif
}

bool TimelineRuntime::hasAnimationClip(const std::string_view path) const noexcept {
#if defined(HBN_HAS_TIMELINE)
    return clips_.contains(::timeline::AssetId::fromPath(path).hash);
#else
    (void)path;
    return false;
#endif
}

bool TimelineRuntime::hasAvatarMask(const std::string_view path) const noexcept {
#if defined(HBN_HAS_TIMELINE)
    return avatarMasks_.contains(::timeline::AssetId::fromPath(path).hash);
#else
    (void)path;
    return false;
#endif
}

bool TimelineRuntime::hasNestedTimeline(const std::string_view path) const noexcept {
#if defined(HBN_HAS_TIMELINE)
    const std::uint64_t hash = ::timeline::AssetId::fromPath(path).hash;
    return nestedTimelines_.contains(hash) || nestedTimeline(hash) != nullptr;
#else
    (void)path;
    return false;
#endif
}

#if defined(HBN_HAS_TIMELINE)

bool TimelineRuntime::readSourceBytes(const std::string_view path, std::vector<std::byte>& bytes,
                                      std::string* error) const {
    if (!sourceRoot_.empty()) {
        std::error_code fsError;
        const auto toPath = [](const std::string_view value) {
            return std::filesystem::path(
                std::u8string(reinterpret_cast<const char8_t*>(value.data()), value.size()));
        };
        const std::filesystem::path relative = toPath(path);
        const std::filesystem::path full =
            relative.is_absolute() ? relative : toPath(sourceRoot_) / relative;
        if (std::filesystem::exists(full, fsError)) {
            std::ifstream file(full, std::ios::binary);
            if (!file) {
                return fail(error, "could not open source asset: " + full.string());
            }
            file.seekg(0, std::ios::end);
            const std::streamoff size = file.tellg();
            if (size < 0) {
                return fail(error, "could not size source asset: " + full.string());
            }
            file.seekg(0, std::ios::beg);
            bytes.resize(static_cast<std::size_t>(size));
            if (!bytes.empty()) {
                file.read(reinterpret_cast<char*>(bytes.data()), size);
            }
            if (!file) {
                return fail(error, "could not read source asset: " + full.string());
            }
            return true;
        }
    }
    if (assetService_ != nullptr) {
        auto reader = assetService_->openRaw(path, error);
        if (!reader || !reader->valid()) {
            if (error != nullptr && error->empty()) {
                *error = "could not open asset: " + std::string(path);
            }
            return false;
        }
        bytes.resize(static_cast<std::size_t>(reader->size()));
        if (!bytes.empty() &&
            !reader->read(0, std::span<std::byte>(bytes.data(), bytes.size()), error)) {
            return false;
        }
        return true;
    }
    return fail(error, "no source root or asset service for: " + std::string(path));
}

const anim::AvatarMask* TimelineRuntime::avatarMask(const std::uint64_t hash) const {
    const auto found = avatarMasks_.find(hash);
    return found != avatarMasks_.end() ? found->second.get() : nullptr;
}

const ::timeline::TimelineAsset* TimelineRuntime::nestedTimeline(const std::uint64_t hash) const {
    const auto found = nestedTimelines_.find(hash);
    if (found != nestedTimelines_.end()) {
        return found->second.get();
    }
    for (const auto& [guid, record] : assets_) {
        (void)guid;
        if (!record->sourcePath.empty() &&
            ::timeline::AssetId::fromPath(record->sourcePath).hash == hash) {
            return &record->asset;
        }
    }
    return nullptr;
}

bool TimelineRuntime::autoLoadTimelineReferences(const ::timeline::TimelineAsset& asset,
                                                 const int depth) {
    if (depth > 8) {
        warn("timeline auto-load depth exceeds 8");
        return false;
    }
    bool ok = true;
    const auto loadClip = [this, &ok](const std::string& path) {
        if (path.empty() || clips_.contains(::timeline::AssetId::fromPath(path).hash)) {
            return;
        }
        std::vector<std::byte> bytes;
        std::string error;
        if (!readSourceBytes(path, bytes, &error)) {
            warn(("timeline clip load failed: " + error).c_str());
            ok = false;
            return;
        }
        if (!loadAnimationClip(path, bytes, &error)) {
            warn(("timeline clip decode failed: " + error).c_str());
            ok = false;
        }
    };
    for (const ::timeline::ClipDesc& clip : asset.clips) {
        if (clip.asset.type == ::timeline::ClipAssetType::AnimationClip) {
            loadClip(clip.asset.animation.clip.path);
        } else if (clip.asset.type == ::timeline::ClipAssetType::Control) {
            const std::string& path = clip.asset.control.prefab.path;
            if (path.empty() || assetService_ == nullptr || prefabSources_.contains(path)) {
                continue;
            }
            auto source = std::make_shared<PrefabAssetSource>(*assetService_, path);
            std::string error;
            if (!source->load(&error)) {
                warn(("timeline control prefab load failed: " + error).c_str());
                continue;
            }
            registerPrefabSource(path, std::move(source), &error);
        }
    }
    for (const ::timeline::TrackDesc& track : asset.tracks) {
        const std::string& curvePath = track.curves.path;
        if ((curvePath.ends_with(".ab") || curvePath.ends_with(".abh"))) {
            loadClip(curvePath);
        } else if (curvePath.ends_with(".curves.json")) {
            const std::uint64_t hash = ::timeline::AssetId::fromPath(curvePath).hash;
            if (!clips_.contains(hash)) {
                std::vector<std::byte> bytes;
                std::string error;
                if (!readSourceBytes(curvePath, bytes, &error)) {
                    warn(("timeline track curves load failed: " + error).c_str());
                    ok = false;
                } else if (!loadTrackCurves(curvePath, bytes, &error)) {
                    warn(("timeline track curves decode failed: " + error).c_str());
                    ok = false;
                }
            }
        }
        if (!track.animation.avatarMask.path.empty()) {
            const std::string& path = track.animation.avatarMask.path;
            const std::uint64_t hash = ::timeline::AssetId::fromPath(path).hash;
            if (!avatarMasks_.contains(hash)) {
                std::vector<std::byte> bytes;
                std::string error;
                if (!readSourceBytes(path, bytes, &error)) {
                    warn(("timeline avatar mask load failed: " + error).c_str());
                    ok = false;
                } else if (!loadAvatarMask(path, bytes, &error)) {
                    warn(("timeline avatar mask decode failed: " + error).c_str());
                    ok = false;
                }
            }
        }
        for (const auto& [key, value] : track.params) {
            if ((key != "nestedTimeline" && key != "timeline") ||
                value.type != ::timeline::ParamValue::Type::String || value.text.empty()) {
                continue;
            }
            const std::string& path = value.text;
            const std::uint64_t hash = ::timeline::AssetId::fromPath(path).hash;
            if (nestedTimelines_.contains(hash) || loadingNestedTimelines_.contains(hash)) {
                continue;
            }
            std::vector<std::byte> bytes;
            std::string error;
            if (!readSourceBytes(path, bytes, &error)) {
                warn(("nested timeline load failed: " + error).c_str());
                ok = false;
                continue;
            }
            if (!loadNestedTimeline(path, bytes, &error)) {
                warn(("nested timeline decode failed: " + error).c_str());
                ok = false;
            }
        }
    }
    return ok;
}

void TimelineRuntime::capturePlayerTimes(World& world) {
    const auto view = world.registry().view<TimelinePlayer>();
    for (const entt::entity entity : view) {
        const PersistentId id = world.persistentId(entity);
        if (!id.valid()) {
            continue;
        }
        const auto found = players_.find(id);
        if (found == players_.end() || !found->second.runtime) {
            continue;
        }
        TimelinePlayer& source = world.registry().get<TimelinePlayer>(entity);
        const ::timeline::TimelinePlayer& runtime = *found->second.runtime;
        source.time = runtime.time();
    }
}

void TimelineRuntime::clearPlayers() {
    if (world_ != nullptr) {
        for (auto& [id, entry] : players_) {
            (void)id;
            restoreCameraTracks(*world_, entry);
            stopVideoTracks(*world_, entry);
        }
    }
    players_.clear();
}

bool TimelineRuntime::rebuildPlayer(const PersistentId id, const TimelinePlayer& source) {
    const auto assetIt = assets_.find(source.asset);
    if (assetIt == assets_.end() || !assetIt->second) {
        return false;
    }
    AssetRecord& record = *assetIt->second;
    if (const auto existing = players_.find(id); existing != players_.end()) {
        restoreCameraTracks(*world_, existing->second);
        stopVideoTracks(*world_, existing->second);
    }

    PlayerEntry entry;
    entry.guid = source.asset;
    entry.asset = &record.asset;
    entry.bindings = source.bindings;
    entry.cameraTracks.resize(record.asset.tracks.size());
    entry.videoTracks.resize(record.asset.tracks.size());
    entry.host = std::make_unique<Host>(this, id, pools_);
    if (!entry.host->prepare(record.asset, entry.bindings, *world_)) {
        return false;
    }

    entry.runtime = std::make_unique<::timeline::TimelinePlayer>();
    entry.runtime->initialize(*entry.host);
    entry.runtime->setMuteAudioScrubbing(muteAudioScrubbing_);
    entry.runtime->trackTypes().registerFactory(::timeline::typeIdOf(kTimelineCameraTrackType),
                                                std::make_unique<CameraTrackStubFactory>());
    entry.runtime->trackTypes().registerFactory(::timeline::typeIdOf(kTimelineVideoTrackType),
                                                std::make_unique<VideoTrackStubFactory>());
    for (std::size_t slot = 0; slot < record.asset.bindings.size(); ++slot) {
        const ::timeline::BindingId binding{entry.host->bindingHandle(slot), 1};
        entry.runtime->setBinding(static_cast<::timeline::BindingSlot>(slot), binding);
    }
    std::string error;
    if (!entry.runtime->setAsset(&record.asset, &error)) {
        warn(error.c_str());
        return false;
    }
    if (source.time > kTimeEpsilon) {
        entry.runtime->setTime(source.time);
    }
    entry.lastTime = source.time;
    players_.insert_or_assign(id, std::move(entry));
    return true;
}

bool TimelineRuntime::updatePlayer(const PersistentId id, TimelinePlayer& source, const float dt) {
    const auto found = players_.find(id);
    if (found == players_.end() || !found->second.runtime) {
        return false;
    }
    PlayerEntry& entry = found->second;
    ::timeline::TimelinePlayer& runtime = *entry.runtime;

    if (std::abs(source.time - entry.lastTime) > kTimeEpsilon) {
        runtime.setTime(source.time);
    }
    runtime.setSpeed(source.speed);
    runtime.setWrapMode(source.loop ? ::timeline::WrapMode::Loop : ::timeline::WrapMode::None);
    const bool controlled = controlledDirectors_.contains(id);

    switch (source.state) {
    case TimelinePlaybackState::Stopped:
        if (runtime.state() != ::timeline::DirectorState::Stopped) {
            runtime.stop();
        }
        break;
    case TimelinePlaybackState::Paused:
        if (runtime.state() == ::timeline::DirectorState::Stopped) {
            runtime.play();
        }
        if (runtime.state() == ::timeline::DirectorState::Playing) {
            runtime.pause();
        }
        runtime.evaluate();
        break;
    case TimelinePlaybackState::Playing:
        if (runtime.state() != ::timeline::DirectorState::Playing) {
            runtime.play();
        }
        if (controlled) {
            runtime.evaluate();
        } else {
            runtime.update(dt);
        }
        break;
    }

    source.time = runtime.time();
    source.state =
        runtime.state() == ::timeline::DirectorState::Playing  ? TimelinePlaybackState::Playing
        : runtime.state() == ::timeline::DirectorState::Paused ? TimelinePlaybackState::Paused
                                                               : TimelinePlaybackState::Stopped;
    if (world_ != nullptr) {
        applyCameraTracks(*world_, entry, id, source.time, cameraEvents_);
        applyVideoTracks(*world_, entry, id, source.time, dt, source.state, videoEvents_);
    }
    entry.lastTime = source.time;
    return true;
}

#endif

void TimelineRuntime::syncPlayers() {
#if defined(HBN_HAS_TIMELINE)
    if (world_ == nullptr) {
        return;
    }
    entt::registry& registry = world_->registry();
    const auto configs = registry.view<TimelinePlayerConfig>();
    for (const entt::entity entity : configs) {
        const TimelinePlayerConfig& config = configs.get<TimelinePlayerConfig>(entity);
        if (!config.asset.valid()) {
            continue;
        }
        if (!assets_.contains(config.asset) && assetService_ != nullptr) {
            std::string loadError;
            if (!loadAsset(*assetService_, config.asset, TimelineLocalizationOptions{},
                           &loadError)) {
                const std::string message = "timeline config asset load failed: " +
                                            (loadError.empty() ? config.asset.toHex() : loadError);
                warn(message.c_str());
            }
        }
        TimelinePlayer* player = registry.try_get<TimelinePlayer>(entity);
        if (player == nullptr) {
            TimelinePlayer created;
            created.asset = config.asset;
            created.loop = config.loop;
            created.speed = config.speed;
            created.bindings = config.bindings;
            created.time = std::max(0.0, config.startTime);
            world_->commands().addComponent<TimelinePlayer>(entity, std::move(created));
            continue;
        }
        if (player->asset != config.asset) {
            player->asset = config.asset;
            player->time = std::max(0.0, config.startTime);
            player->state = TimelinePlaybackState::Stopped;
        }
        player->loop = config.loop;
        player->speed = config.speed;
        player->bindings = config.bindings;
    }
#endif
}

bool TimelineRuntime::update(World& world, const float dt, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    world_ = &world;
    clearEvents();
    stats_.signals = 0;
    stats_.audioEvents = 0;
    stats_.videoEvents = 0;
    stats_.cameraEvents = 0;
    stats_.activationEvents = 0;
    stats_.controlEvents = 0;
    stats_.playing = 0;
    stats_.players = 0;

#if defined(HBN_HAS_TIMELINE)
    controlledDirectors_.clear();
    syncPlayers();
    const float delta = std::isfinite(dt) && dt > 0.0f ? dt : 0.0f;
    entt::registry& registry = world.registry();
    const auto view = registry.view<TimelinePlayer>();
    const auto depth = [&registry](entt::entity entity) {
        int value = 0;
        std::unordered_set<entt::entity> visited;
        while (entity != entt::null && registry.valid(entity) && visited.insert(entity).second) {
            const Parent* parent = registry.try_get<Parent>(entity);
            if (parent == nullptr || parent->value == entt::null) {
                break;
            }
            entity = parent->value;
            ++value;
        }
        return value;
    };
    std::vector<entt::entity> playerEntities(view.begin(), view.end());
    std::stable_sort(playerEntities.begin(), playerEntities.end(),
                     [&depth](const entt::entity lhs, const entt::entity rhs) {
                         return depth(lhs) < depth(rhs);
                     });
    std::unordered_set<PersistentId> seen;
    seen.reserve(playerEntities.size());
    for (const entt::entity entity : playerEntities) {
        const PersistentId id = world.persistentId(entity);
        if (!id.valid()) {
            continue;
        }
        TimelinePlayer& source = registry.get<TimelinePlayer>(entity);
        if (!source.asset.valid()) {
            continue;
        }
        seen.insert(id);

        const auto assetIt = assets_.find(source.asset);
        if (assetIt == assets_.end() || !assetIt->second) {
            if (const auto previous = players_.find(id); previous != players_.end()) {
                restoreCameraTracks(world, previous->second);
                stopVideoTracks(world, previous->second);
                players_.erase(previous);
            }
            ++stats_.warnings;
            continue;
        }
        const auto playerIt = players_.find(id);
        const bool rebuild = playerIt == players_.end() || playerIt->second.asset == nullptr ||
                             playerIt->second.asset != &assetIt->second->asset ||
                             playerIt->second.bindings != source.bindings;
        if (rebuild && !rebuildPlayer(id, source)) {
            continue;
        }
        updatePlayer(id, source, delta);
    }
    removeMissingPlayers(seen);
    stats_.players = players_.size();
    for (const auto& [id, entry] : players_) {
        (void)id;
        if (entry.runtime != nullptr &&
            entry.runtime->state() == ::timeline::DirectorState::Playing) {
            ++stats_.playing;
        }
    }
    stats_.signals = signals_.size();
    stats_.audioEvents = audioEvents_.size();
    stats_.videoEvents = videoEvents_.size();
    stats_.cameraEvents = cameraEvents_.size();
    stats_.activationEvents = activationEvents_.size();
    stats_.controlEvents = controlEvents_.size();
    return true;
#else
    (void)dt;
    if (error != nullptr) {
        *error = "TimelineCpp is unavailable";
    }
    return false;
#endif
}

void TimelineRuntime::removeMissingPlayers(const std::unordered_set<PersistentId>& seen) {
#if defined(HBN_HAS_TIMELINE)
    for (auto iterator = players_.begin(); iterator != players_.end();) {
        if (seen.contains(iterator->first)) {
            ++iterator;
            continue;
        }
        if (world_ != nullptr) {
            restoreCameraTracks(*world_, iterator->second);
            stopVideoTracks(*world_, iterator->second);
        }
        iterator = players_.erase(iterator);
    }
#else
    (void)seen;
#endif
}

bool TimelineRuntime::play(World& world, const PersistentId player) {
    const entt::entity entity = world.lookup(player);
    if (entity == entt::null) {
        return false;
    }
    TimelinePlayer* component = world.registry().try_get<TimelinePlayer>(entity);
    if (component == nullptr) {
        return false;
    }
    component->state = TimelinePlaybackState::Playing;
    return true;
}

bool TimelineRuntime::pause(World& world, const PersistentId player) {
    const entt::entity entity = world.lookup(player);
    if (entity == entt::null) {
        return false;
    }
    TimelinePlayer* component = world.registry().try_get<TimelinePlayer>(entity);
    if (component == nullptr) {
        return false;
    }
    component->state = TimelinePlaybackState::Paused;
    return true;
}

bool TimelineRuntime::stop(World& world, const PersistentId player) {
    const entt::entity entity = world.lookup(player);
    if (entity == entt::null) {
        return false;
    }
    TimelinePlayer* component = world.registry().try_get<TimelinePlayer>(entity);
    if (component == nullptr) {
        return false;
    }
    component->state = TimelinePlaybackState::Stopped;
    component->time = 0.0;
    return true;
}

bool TimelineRuntime::setTime(World& world, const PersistentId player, const double time) {
    const entt::entity entity = world.lookup(player);
    if (entity == entt::null) {
        return false;
    }
    TimelinePlayer* component = world.registry().try_get<TimelinePlayer>(entity);
    if (component == nullptr) {
        return false;
    }
    component->time = std::max(0.0, time);
    return true;
}

void TimelineRuntime::reset() noexcept {
#if defined(HBN_HAS_TIMELINE)
    if (world_ != nullptr) {
        for (auto& [id, entry] : players_) {
            (void)id;
            restoreCameraTracks(*world_, entry);
            stopVideoTracks(*world_, entry);
        }
    }
    players_.clear();
    controlledDirectors_.clear();
    assets_.clear();
    baseAssets_.clear();
    clips_.clear();
    audioClips_.clear();
    avatarMasks_.clear();
    nestedTimelines_.clear();
    loadingNestedTimelines_.clear();
    prefabSources_.clear();
    particleTargets_.clear();
    retiredParticleTargets_.clear();
    pools_->instances.clear();
    assetService_ = nullptr;
    sourceRoot_.clear();
    propertyRegistry_ = nullptr;
    muteAudioScrubbing_ = true;
#endif
    world_ = nullptr;
    stats_ = {};
    lastWarning_.clear();
    localizationReport_ = {};
    clearEvents();
}

} // namespace detail

TimelineService::TimelineService() : impl_(std::make_unique<detail::TimelineRuntime>()) {}

TimelineService::~TimelineService() = default;

bool TimelineService::loadAsset(const asset::AssetGuid guid, const std::span<const std::byte> json,
                                std::string* error) {
    return impl_->loadAsset(guid, json, error);
}

bool TimelineService::loadAsset(asset::AssetService& assets, const asset::AssetGuid guid,
                                std::string* error) {
    return impl_->loadAsset(assets, guid, {}, error);
}

void TimelineService::unloadAsset(const asset::AssetGuid guid) { impl_->unloadAsset(guid); }

#if defined(HBN_HAS_TIMELINE)
void TimelineService::setAssetService(asset::AssetService* assets) noexcept {
    impl_->setAssetService(assets);
}

void TimelineService::setSourceRoot(std::string root) { impl_->setSourceRoot(std::move(root)); }

void TimelineService::setPropertyRegistry(AnimatablePropertyRegistry* registry) noexcept {
    impl_->setPropertyRegistry(registry);
}
#else
void TimelineService::setAssetService(asset::AssetService* assets) noexcept { (void)assets; }

void TimelineService::setSourceRoot(std::string root) { (void)root; }

void TimelineService::setPropertyRegistry(AnimatablePropertyRegistry* registry) noexcept {
    (void)registry;
}
#endif

void TimelineService::setMuteAudioScrubbing(const bool mute) noexcept {
    impl_->setMuteAudioScrubbing(mute);
}

bool TimelineService::muteAudioScrubbing() const noexcept { return impl_->muteAudioScrubbing(); }

bool TimelineService::reloadLocalizedAssets(World& world, asset::AssetService& assets,
                                            const TimelineLocalizationOptions& options,
                                            std::string* error) {
    return impl_->reloadLocalizedAssets(world, assets, options, error);
}

bool TimelineService::handleLocaleChanged(World& world, asset::AssetService& assets,
                                          const TimelineLocalizationOptions& options,
                                          std::string* error) {
    return impl_->reloadLocalizedAssets(world, assets, options, error);
}

const TimelineLocalizationReport& TimelineService::localizationReport() const noexcept {
    return impl_->localizationReport();
}

bool TimelineService::loadAnimationClip(const std::string_view path,
                                        const std::span<const std::byte> bytes,
                                        std::string* error) {
    return impl_->loadAnimationClip(path, bytes, error);
}

bool TimelineService::loadTrackCurves(const std::string_view path,
                                      const std::span<const std::byte> json, std::string* error) {
    return impl_->loadTrackCurves(path, json, error);
}

bool TimelineService::loadAvatarMask(const std::string_view path,
                                     const std::span<const std::byte> json, std::string* error) {
    return impl_->loadAvatarMask(path, json, error);
}

bool TimelineService::loadNestedTimeline(const std::string_view path,
                                         const std::span<const std::byte> json,
                                         std::string* error) {
    return impl_->loadNestedTimeline(path, json, error);
}

void TimelineService::registerAudioClip(const std::string_view path, const double duration) {
    impl_->registerAudioClip(path, duration);
}

bool TimelineService::hasAnimationClip(const std::string_view path) const noexcept {
    return impl_->hasAnimationClip(path);
}

bool TimelineService::hasAvatarMask(const std::string_view path) const noexcept {
    return impl_->hasAvatarMask(path);
}

bool TimelineService::hasNestedTimeline(const std::string_view path) const noexcept {
    return impl_->hasNestedTimeline(path);
}

bool TimelineService::registerPrefabInstance(const std::string_view path,
                                             const PersistentId instance, std::string* error) {
    return impl_->registerPrefabInstance(path, instance, error);
}

bool TimelineService::registerPrefabSource(const std::string_view path,
                                           std::shared_ptr<TimelinePrefabSource> source,
                                           std::string* error) {
    return impl_->registerPrefabSource(path, std::move(source), error);
}

void TimelineService::unregisterPrefabSource(const std::string_view path) noexcept {
    impl_->unregisterPrefabSource(path);
}

bool TimelineService::registerParticleTarget(const PersistentId target,
                                             std::shared_ptr<TimelineParticleTarget> particle,
                                             std::string* error) {
    return impl_->registerParticleTarget(target, std::move(particle), error);
}

void TimelineService::unregisterParticleTarget(const PersistentId target) noexcept {
    impl_->unregisterParticleTarget(target);
}

bool TimelineService::update(World& world, const float dt, std::string* error) {
    return impl_->update(world, dt, error);
}

bool TimelineService::play(World& world, const PersistentId player) {
    return impl_->play(world, player);
}

bool TimelineService::pause(World& world, const PersistentId player) {
    return impl_->pause(world, player);
}

bool TimelineService::stop(World& world, const PersistentId player) {
    return impl_->stop(world, player);
}

bool TimelineService::setTime(World& world, const PersistentId player, const double time) {
    return impl_->setTime(world, player, time);
}

const std::vector<TimelineSignalEvent>& TimelineService::signals() const noexcept {
    return impl_->signals();
}

const std::vector<TimelineAudioEvent>& TimelineService::audioEvents() const noexcept {
    return impl_->audioEvents();
}

const std::vector<TimelineVideoEvent>& TimelineService::videoEvents() const noexcept {
    return impl_->videoEvents();
}

const std::vector<TimelineCameraEvent>& TimelineService::cameraEvents() const noexcept {
    return impl_->cameraEvents();
}

const std::vector<TimelineActivationEvent>& TimelineService::activationEvents() const noexcept {
    return impl_->activationEvents();
}

const std::vector<TimelineControlEvent>& TimelineService::controlEvents() const noexcept {
    return impl_->controlEvents();
}

const TimelineServiceStats& TimelineService::stats() const noexcept { return impl_->stats(); }

void TimelineService::reset() noexcept { impl_->reset(); }

bool timelineRuntimeAvailable() noexcept {
#if defined(HBN_HAS_TIMELINE)
    return true;
#else
    return false;
#endif
}

TimelineSystem::TimelineSystem(TimelineService& service) noexcept : service_(&service) {}

bool TimelineSystem::update(World& world, const float dt, std::string* error) {
    return service_ != nullptr && service_->update(world, dt, error);
}

const TimelineServiceStats& TimelineSystem::stats() const noexcept {
    static const TimelineServiceStats kEmpty{};
    return service_ != nullptr ? service_->stats() : kEmpty;
}

} // namespace hbn::timeline
