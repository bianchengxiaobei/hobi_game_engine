#include <hbn/scene/animator.hpp>

#include <hbn/asset/asset.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <cmath>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

namespace hbn::scene {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

void noteError(std::string* error, const std::string& message) {
    if (error != nullptr && error->empty()) {
        *error = message;
    }
}

enum class ClipLoadStatus { Ready, Pending, Missing, Failed };

struct ClipRecord {
    std::unique_ptr<animation::AnimationClip> clip;
    asset::AssetHandle handle{};
    std::string error;
    bool failed = false;
};

std::string clipKey(const asset::AssetGuid& guid) { return guid.toHex(); }

} // namespace

bool buildSkeleton(World& world, const SkinBinding& binding, animation::Skeleton& skeleton,
                   std::string* error) {
    if (binding.joints.empty()) {
        return fail(error, "skin binding has no joints");
    }
    if (binding.joints.size() != binding.inverseBindMatrices.size()) {
        return fail(error, "skin binding joint and inverse bind counts do not match");
    }

    std::unordered_map<PersistentId, std::size_t> jointIndices;
    jointIndices.reserve(binding.joints.size());
    for (std::size_t index = 0; index < binding.joints.size(); ++index) {
        const PersistentId joint = binding.joints[index];
        if (!joint.valid()) {
            return fail(error, "skin binding has an invalid joint id");
        }
        if (!jointIndices.emplace(joint, index).second) {
            return fail(error, "skin binding has duplicate joint ids");
        }
    }

    entt::registry& registry = world.registry();
    animation::Skeleton result;
    result.bones.reserve(binding.joints.size());
    for (std::size_t index = 0; index < binding.joints.size(); ++index) {
        const entt::entity jointEntity = world.lookup(binding.joints[index]);
        if (jointEntity == entt::null) {
            return fail(error, "skin binding references a missing joint entity");
        }
        const LocalTransform* transform = registry.try_get<LocalTransform>(jointEntity);
        if (transform == nullptr) {
            return fail(error, "skin joint has no local transform");
        }

        animation::Bone bone;
        if (const Name* name = registry.try_get<Name>(jointEntity);
            name != nullptr && !name->value.empty()) {
            bone.name = name->value;
        } else {
            bone.name = "joint" + std::to_string(index);
        }
        bone.translation = transform->position;
        bone.rotation = transform->rotation;
        bone.scale = transform->scale;
        bone.inverseBind = binding.inverseBindMatrices[index];

        if (const Parent* parent = registry.try_get<Parent>(jointEntity);
            parent != nullptr && parent->value != entt::null) {
            const PersistentId parentId = world.persistentId(parent->value);
            const auto found = jointIndices.find(parentId);
            if (found != jointIndices.end() && found->second < index) {
                bone.parent = static_cast<std::int32_t>(found->second);
            }
        }
        result.bones.push_back(std::move(bone));
    }

    if (!result.validate(error)) {
        return false;
    }
    skeleton = std::move(result);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

struct AnimatorSystem::Impl {
    struct SkeletonCache {
        animation::Skeleton skeleton;
        std::vector<PersistentId> joints;
        std::uint64_t frame = 0;
    };

    ClipLoadStatus loadClip(const asset::AssetGuid& guid, animation::AnimationClip*& clip,
                            std::string& error) {
        clip = nullptr;
        const std::string key = clipKey(guid);
        auto found = clips.find(key);
        if (found != clips.end()) {
            ClipRecord& record = found->second;
            if (record.clip != nullptr && record.clip->valid()) {
                clip = record.clip.get();
                return ClipLoadStatus::Ready;
            }
            if (record.failed) {
                error = record.error;
                return ClipLoadStatus::Failed;
            }
            if (record.handle.valid()) {
                const asset::AssetState state = assets->state(record.handle);
                if (state == asset::AssetState::Ready) {
                    const std::span<const std::byte> bytes = assets->bytes(record.handle);
                    record.clip = animation::AnimationClip::decode(bytes, &record.error);
                    assets->release(record.handle);
                    record.handle = {};
                    if (record.clip == nullptr || !record.clip->valid()) {
                        record.failed = true;
                        if (record.error.empty()) {
                            record.error = "animation clip decode failed";
                        }
                        error = record.error;
                        return ClipLoadStatus::Failed;
                    }
                    clip = record.clip.get();
                    return ClipLoadStatus::Ready;
                }
                if (state == asset::AssetState::Failed || state == asset::AssetState::Invalid) {
                    assets->release(record.handle);
                    record.handle = {};
                    record.failed = true;
                    record.error = "animation clip asset failed to load";
                    error = record.error;
                    return ClipLoadStatus::Failed;
                }
                return ClipLoadStatus::Pending;
            }
            error = record.error;
            return ClipLoadStatus::Missing;
        }

        ClipRecord& record = clips[key];
        if (assets == nullptr) {
            record.error = "no asset service is attached";
            return ClipLoadStatus::Missing;
        }
        const std::optional<asset::AssetInfo> info = assets->findByGuid(guid);
        if (!info) {
            record.error = "animation clip asset was not found";
            return ClipLoadStatus::Missing;
        }
        if (info->type != "RawFileAsset") {
            record.failed = true;
            record.error = "animation clip asset must be a raw .ab file";
            error = record.error;
            return ClipLoadStatus::Failed;
        }

        record.handle = assets->load(info->address, asset::AssetKind::Raw);
        if (!record.handle.valid()) {
            record.error = "failed to queue animation clip asset";
            return ClipLoadStatus::Missing;
        }
        return ClipLoadStatus::Pending;
    }

    asset::AssetService* assets = nullptr;
    AnimatorStats stats;
    std::unordered_map<std::string, ClipRecord> clips;
    std::unordered_map<entt::entity, SkeletonCache> skeletons;
    std::uint64_t frame = 0;
};

AnimatorSystem::AnimatorSystem() : impl_(std::make_unique<Impl>()) {}

AnimatorSystem::~AnimatorSystem() { clearClips(); }

void AnimatorSystem::setAssetService(asset::AssetService* assets) noexcept {
    if (impl_->assets == assets) {
        return;
    }
    clearClips();
    impl_->assets = assets;
}

bool AnimatorSystem::setClip(asset::AssetGuid guid, std::unique_ptr<animation::AnimationClip> clip,
                             std::string* error) {
    if (!guid.valid()) {
        return fail(error, "animation clip guid is invalid");
    }
    if (clip == nullptr || !clip->valid()) {
        return fail(error, "animation clip is invalid");
    }

    const std::string key = clipKey(guid);
    auto found = impl_->clips.find(key);
    if (found != impl_->clips.end()) {
        if (found->second.handle.valid() && impl_->assets != nullptr) {
            impl_->assets->release(found->second.handle);
        }
        impl_->clips.erase(found);
    }
    ClipRecord record;
    record.clip = std::move(clip);
    impl_->clips.emplace(key, std::move(record));
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool AnimatorSystem::decodeClip(asset::AssetGuid guid, std::span<const std::byte> bytes,
                                std::string* error) {
    std::string localError;
    std::unique_ptr<animation::AnimationClip> clip =
        animation::AnimationClip::decode(bytes, &localError);
    if (clip == nullptr) {
        if (localError.empty()) {
            localError = "animation clip decode failed";
        }
        return fail(error, std::move(localError));
    }
    return setClip(guid, std::move(clip), error);
}

void AnimatorSystem::clearClips() noexcept {
    if (!impl_) {
        return;
    }
    for (auto& [key, record] : impl_->clips) {
        (void)key;
        if (record.handle.valid() && impl_->assets != nullptr) {
            impl_->assets->release(record.handle);
        }
    }
    impl_->clips.clear();
}

bool AnimatorSystem::update(World& world, float dt, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    impl_->stats = {};
    std::string firstError;

    entt::registry& registry = world.registry();
    const std::uint64_t frame = ++impl_->frame;
    const auto view = registry.view<AnimationPlayer, SkinBinding>();
    for (const entt::entity entity : view) {
        ++impl_->stats.animators;
        const AnimationPlayer& player = view.get<AnimationPlayer>(entity);
        const SkinBinding& binding = view.get<SkinBinding>(entity);

        if (player.clips.empty()) {
            ++impl_->stats.missingClips;
            continue;
        }
        if (player.clipIndex < 0 ||
            static_cast<std::size_t>(player.clipIndex) >= player.clips.size()) {
            ++impl_->stats.failed;
            noteError(&firstError, "animation player clip index is out of range");
            continue;
        }

        const asset::AssetGuid& guid = player.clips[static_cast<std::size_t>(player.clipIndex)];
        animation::AnimationClip* clip = nullptr;
        std::string clipError;
        const ClipLoadStatus status = impl_->loadClip(guid, clip, clipError);
        if (status == ClipLoadStatus::Pending) {
            ++impl_->stats.pendingClips;
            continue;
        }
        if (status == ClipLoadStatus::Missing) {
            ++impl_->stats.missingClips;
            continue;
        }
        if (status == ClipLoadStatus::Failed) {
            ++impl_->stats.failed;
            noteError(&firstError, clipError);
            continue;
        }

        Impl::SkeletonCache* cache = nullptr;
        auto cached = impl_->skeletons.find(entity);
        if (cached != impl_->skeletons.end() && cached->second.joints == binding.joints) {
            cache = &cached->second;
            cache->frame = frame;
        } else {
            Impl::SkeletonCache next;
            std::string skeletonError;
            if (!buildSkeleton(world, binding, next.skeleton, &skeletonError)) {
                ++impl_->stats.missingSkeletons;
                ++impl_->stats.failed;
                noteError(&firstError, skeletonError);
                if (cached != impl_->skeletons.end()) {
                    impl_->skeletons.erase(cached);
                }
                continue;
            }
            next.joints = binding.joints;
            next.frame = frame;
            if (cached != impl_->skeletons.end()) {
                cached->second = std::move(next);
                cache = &cached->second;
            } else {
                cache = &impl_->skeletons.emplace(entity, std::move(next)).first->second;
            }
        }
        const animation::Skeleton& skeleton = cache->skeleton;

        const float duration = clip->duration();
        float nextTime = player.time;
        if (player.playing) {
            nextTime += dt * player.speed;
        }
        bool finished = false;
        if (duration > 0.0f) {
            if (clip->looping()) {
                nextTime = std::fmod(nextTime, duration);
                if (nextTime < 0.0f) {
                    nextTime += duration;
                }
            } else if (nextTime <= 0.0f && player.speed < 0.0f) {
                nextTime = 0.0f;
                finished = true;
            } else if (nextTime >= duration && player.speed > 0.0f) {
                nextTime = duration;
                finished = true;
            } else {
                nextTime = std::clamp(nextTime, 0.0f, duration);
            }
        } else {
            nextTime = 0.0f;
        }

        animation::Pose pose;
        std::string sampleError;
        if (!clip->sample(skeleton, nextTime, pose, &sampleError)) {
            ++impl_->stats.failed;
            noteError(&firstError, sampleError);
            continue;
        }
        if (!pose.matches(skeleton)) {
            ++impl_->stats.failed;
            noteError(&firstError, "animation pose does not match the skin skeleton");
            continue;
        }

        bool wroteAll = true;
        for (std::size_t index = 0; index < pose.locals.size(); ++index) {
            const entt::entity jointEntity = world.lookup(binding.joints[index]);
            LocalTransform* transform = registry.try_get<LocalTransform>(jointEntity);
            if (jointEntity == entt::null || transform == nullptr) {
                wroteAll = false;
                break;
            }
            const animation::Pose::Local& local = pose.locals[index];
            transform->position = local.translation;
            transform->rotation = local.rotation;
            transform->scale = local.scale;
        }
        if (!wroteAll) {
            ++impl_->stats.failed;
            noteError(&firstError, "skin joint disappeared while applying the animation pose");
            continue;
        }

        AnimationPlayer& mutablePlayer = registry.get<AnimationPlayer>(entity);
        mutablePlayer.time = nextTime;
        if (finished) {
            mutablePlayer.playing = false;
        }
        ++impl_->stats.sampled;
        impl_->stats.bonesWritten += pose.locals.size();
    }

    for (auto it = impl_->skeletons.begin(); it != impl_->skeletons.end();) {
        if (it->second.frame != frame) {
            it = impl_->skeletons.erase(it);
        } else {
            ++it;
        }
    }

    if (impl_->stats.failed != 0) {
        if (error != nullptr) {
            *error = std::move(firstError);
        }
        return false;
    }
    return true;
}

const AnimatorStats& AnimatorSystem::stats() const noexcept { return impl_->stats; }

void AnimatorSystem::reset() noexcept { impl_->stats = {}; }

} // namespace hbn::scene
