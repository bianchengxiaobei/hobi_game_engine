#include <hbn/timeline/timeline.hpp>

#include <hbn/scene/components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/skin.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_HAS_TIMELINE)
#include <anim/clip/Clip.h>
#include <anim/clip/ClipIO.h>
#include <anim/core/Math.h>
#include <anim/skeleton/Pose.h>
#include <anim/skeleton/RootMotion.h>
#include <anim/skeleton/Skeleton.h>

#include <timeline/Bindings.h>
#include <timeline/ITimelineHost.h>
#include <timeline/Notification.h>
#include <timeline/TimelineAsset.h>
#include <timeline/TimelineJsonLoader.h>
#include <timeline/TimelinePlayer.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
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

#endif

} // namespace

namespace detail {

#if defined(HBN_HAS_TIMELINE)

class RuntimeHooks {
  public:
    virtual ~RuntimeHooks() = default;

    virtual World& world() = 0;
    virtual void writeLocal(PersistentId entity, const anim::Transform& transform) = 0;
    virtual const anim::Clip* clip(std::uint64_t hash) const = 0;
    virtual const ::timeline::AudioClip* audioClip(std::uint64_t hash, std::string_view path) = 0;
    virtual void emitSignal(const TimelineSignalEvent& event) = 0;
    virtual void emitAudio(const TimelineAudioEvent& event) = 0;
    virtual void emitActivation(const TimelineActivationEvent& event) = 0;
    virtual void emitControl(const TimelineControlEvent& event) = 0;
    virtual bool timelineDuration(asset::AssetGuid guid, double* duration) const = 0;
    virtual void markDirectorControlled(PersistentId target) = 0;
    virtual void setActivation(PersistentId target, bool active) = 0;
    virtual ::timeline::IParticleTarget* particleTarget(PersistentId target) = 0;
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

struct TargetSet {
    std::unique_ptr<AnimationTarget> animation;
    std::unique_ptr<AudioTarget> audio;
    std::unique_ptr<ActivationTarget> activation;
    std::unique_ptr<SignalTarget> signal;
    std::unique_ptr<TimeControlTarget> timeControl;
    std::unique_ptr<DirectorTarget> director;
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
};

struct ParticleTargetEntry {
    std::shared_ptr<TimelineParticleTarget> target;
    std::unique_ptr<ParticleTargetAdapter> adapter;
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

    const anim::AvatarMask* avatarMask(::timeline::AssetId) const override { return nullptr; }

    const ::timeline::TimelineAsset* nestedTimeline(::timeline::AssetId) const override {
        return nullptr;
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

    ::timeline::IPropertyTarget* propertyTarget(::timeline::BindingId) override { return nullptr; }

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
                                         ::timeline::ObjectHandle) override {
        if (!prefab.valid()) {
            return {};
        }
        const PersistentId root = takePrefab(prefab.path);
        if (!root.valid()) {
            return {};
        }
        auto instance = std::make_unique<PrefabInstance>();
        instance->path = prefab.path;
        instance->root = root;
        instance->activation = std::make_unique<ActivationTarget>(hooks_, player_, root);
        PrefabInstance* view = instance.get();
        prefabInstances_.push_back(std::move(instance));
        return ::timeline::ObjectHandle{view};
    }

    void destroy(::timeline::ObjectHandle handle) override {
        PrefabInstance* instance = findPrefabInstance(handle);
        if (instance == nullptr) {
            return;
        }
        releasePrefab(instance->path, instance->root);
        for (auto iterator = prefabInstances_.begin(); iterator != prefabInstances_.end();
             ++iterator) {
            if (iterator->get() == instance) {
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
        const std::string message = "timeline prefab pool is empty: " + path;
        hooks_->warn(message.c_str());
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

    void releasePrefabInstances() {
        for (const std::unique_ptr<PrefabInstance>& instance : prefabInstances_) {
            if (instance != nullptr) {
                releasePrefab(instance->path, instance->root);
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
    std::shared_ptr<PrefabPools> pools_;
};

struct AssetRecord {
    ::timeline::TimelineAsset asset;
};

struct PlayerEntry {
    asset::AssetGuid guid{};
    const ::timeline::TimelineAsset* asset = nullptr;
    std::vector<PersistentId> bindings;
    std::unique_ptr<Host> host;
    std::unique_ptr<::timeline::TimelinePlayer> runtime;
    double lastTime = 0.0;
};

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
    void unloadAsset(asset::AssetGuid guid);
    bool loadAnimationClip(std::string_view path, std::span<const std::byte> bytes,
                           std::string* error);
    bool registerPrefabInstance(std::string_view path, PersistentId instance, std::string* error);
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
    void emitSignal(const TimelineSignalEvent& event) override;
    void emitAudio(const TimelineAudioEvent& event) override;
    void emitActivation(const TimelineActivationEvent& event) override;
    void emitControl(const TimelineControlEvent& event) override;
    bool timelineDuration(asset::AssetGuid guid, double* duration) const override;
    void markDirectorControlled(PersistentId target) override;
    void setActivation(PersistentId target, bool active) override;
    ::timeline::IParticleTarget* particleTarget(PersistentId target) override;
    void warn(const char* message) override;
#endif

  private:
    void clearEvents();
    void syncPlayers();
    void removeMissingPlayers(const std::unordered_set<PersistentId>& seen);
#if defined(HBN_HAS_TIMELINE)
    bool rebuildPlayer(const PersistentId id, const TimelinePlayer& source);
    bool updatePlayer(const PersistentId id, TimelinePlayer& source, float dt);
#endif

    World* world_ = nullptr;
    TimelineServiceStats stats_{};
    std::vector<TimelineSignalEvent> signals_;
    std::vector<TimelineAudioEvent> audioEvents_;
    std::vector<TimelineActivationEvent> activationEvents_;
    std::vector<TimelineControlEvent> controlEvents_;
    std::string lastWarning_;
#if defined(HBN_HAS_TIMELINE)
    std::unordered_map<asset::AssetGuid, std::unique_ptr<AssetRecord>, GuidHash> assets_;
    std::unordered_map<std::uint64_t, std::unique_ptr<anim::Clip>> clips_;
    std::unordered_map<std::uint64_t, std::unique_ptr<::timeline::AudioClip>> audioClips_;
    std::unordered_set<PersistentId, PersistentIdHash> controlledDirectors_;
    std::unordered_map<PersistentId, ParticleTargetEntry, PersistentIdHash> particleTargets_;
    std::vector<ParticleTargetEntry> retiredParticleTargets_;
    std::unordered_map<PersistentId, PlayerEntry, PersistentIdHash> players_;
    std::shared_ptr<PrefabPools> pools_;
#endif
};

#if defined(HBN_HAS_TIMELINE)
TimelineRuntime::TimelineRuntime() : pools_(std::make_shared<PrefabPools>()) {}
#else
TimelineRuntime::TimelineRuntime() = default;
#endif
TimelineRuntime::~TimelineRuntime() = default;

void TimelineRuntime::clearEvents() {
    signals_.clear();
    audioEvents_.clear();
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
    if (world_ == nullptr) {
        return;
    }
    const entt::entity entity = world_->lookup(target);
    if (entity == entt::null) {
        return;
    }
    World* world = world_;
    world_->commands().withComponent(entity, [world, active](const entt::entity value) {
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
    ::timeline::TimelineJsonLoader loader;
    ::timeline::TimelineAsset asset;
    ::timeline::LoadError loadError;
    const std::string_view text(reinterpret_cast<const char*>(json.data()), json.size());
    if (!loader.loadFromString(text, asset, loadError)) {
        if (error != nullptr) {
            *error = loadError.toString("timeline");
        }
        return false;
    }
    auto record = std::make_unique<AssetRecord>();
    record->asset = std::move(asset);
    assets_.insert_or_assign(guid, std::move(record));
    stats_.assets = assets_.size();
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

void TimelineRuntime::unloadAsset(const asset::AssetGuid guid) {
#if defined(HBN_HAS_TIMELINE)
    assets_.erase(guid);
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

#if defined(HBN_HAS_TIMELINE)

bool TimelineRuntime::rebuildPlayer(const PersistentId id, const TimelinePlayer& source) {
    const auto assetIt = assets_.find(source.asset);
    if (assetIt == assets_.end() || !assetIt->second) {
        return false;
    }
    AssetRecord& record = *assetIt->second;

    PlayerEntry entry;
    entry.guid = source.asset;
    entry.asset = &record.asset;
    entry.bindings = source.bindings;
    entry.host = std::make_unique<Host>(this, id, pools_);
    if (!entry.host->prepare(record.asset, entry.bindings, *world_)) {
        return false;
    }

    entry.runtime = std::make_unique<::timeline::TimelinePlayer>();
    entry.runtime->initialize(*entry.host);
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
    entry.lastTime = source.time;
    return true;
}

#endif

bool TimelineRuntime::update(World& world, const float dt, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    world_ = &world;
    clearEvents();
    stats_.signals = 0;
    stats_.audioEvents = 0;
    stats_.activationEvents = 0;
    stats_.controlEvents = 0;
    stats_.playing = 0;
    stats_.players = 0;

#if defined(HBN_HAS_TIMELINE)
    controlledDirectors_.clear();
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
            players_.erase(id);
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
#else
    (void)dt;
    if (error != nullptr) {
        *error = "TimelineCpp is unavailable";
    }
    return false;
#endif
    stats_.signals = signals_.size();
    stats_.audioEvents = audioEvents_.size();
    stats_.activationEvents = activationEvents_.size();
    stats_.controlEvents = controlEvents_.size();
    return true;
}

void TimelineRuntime::removeMissingPlayers(const std::unordered_set<PersistentId>& seen) {
#if defined(HBN_HAS_TIMELINE)
    for (auto iterator = players_.begin(); iterator != players_.end();) {
        if (seen.contains(iterator->first)) {
            ++iterator;
            continue;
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
    players_.clear();
    controlledDirectors_.clear();
    assets_.clear();
    clips_.clear();
    audioClips_.clear();
    particleTargets_.clear();
    retiredParticleTargets_.clear();
    pools_->instances.clear();
#endif
    world_ = nullptr;
    stats_ = {};
    lastWarning_.clear();
    clearEvents();
}

} // namespace detail

TimelineService::TimelineService() : impl_(std::make_unique<detail::TimelineRuntime>()) {}

TimelineService::~TimelineService() = default;

bool TimelineService::loadAsset(const asset::AssetGuid guid, const std::span<const std::byte> json,
                                std::string* error) {
    return impl_->loadAsset(guid, json, error);
}

void TimelineService::unloadAsset(const asset::AssetGuid guid) { impl_->unloadAsset(guid); }

bool TimelineService::loadAnimationClip(const std::string_view path,
                                        const std::span<const std::byte> bytes,
                                        std::string* error) {
    return impl_->loadAnimationClip(path, bytes, error);
}

bool TimelineService::registerPrefabInstance(const std::string_view path,
                                             const PersistentId instance, std::string* error) {
    return impl_->registerPrefabInstance(path, instance, error);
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
