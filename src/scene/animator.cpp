#include <hbn/scene/animator.hpp>

#include <hbn/asset/asset.hpp>
#include <hbn/core/ids.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_HAS_HBG)
#include <hbn/components/render.hpp>
#endif

#include <algorithm>
#include <cmath>
#include <deque>
#include <optional>
#include <string_view>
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

struct AssetGuidHash {
    std::size_t operator()(const asset::AssetGuid& guid) const noexcept {
        std::uint64_t hash = 1469598103934665603ull;
        for (const std::uint8_t byte : guid.bytes) {
            hash ^= byte;
            hash *= 1099511628211ull;
        }
        return static_cast<std::size_t>(hash);
    }
};

struct MorphBinding {
    std::size_t property = 0;
    std::size_t target = 0;
};

struct MorphBindingSet {
    asset::AssetGuid clip{};
    std::vector<MorphBinding> bindings;
    std::vector<std::string> targetNames;
    std::size_t propertyCount = 0;
    std::size_t targetCount = 0;
};

bool matchesMorphAttribute(const animation::PropertyChannel& property, const std::string_view name,
                           const std::size_t index) {
    if (!name.empty()) {
        if (property.attribute == fnv1a64(name)) {
            return true;
        }
        if (property.attribute == fnv1a64("morph." + std::string(name)) ||
            property.attribute == fnv1a64("blendShape." + std::string(name)) ||
            property.attribute == fnv1a64("blendShape." + std::string(name) + ".weight")) {
            return true;
        }
        if (property.path != 0 && property.path == fnv1a64(name) &&
            (property.attribute == fnv1a64("weight") || property.attribute == fnv1a64("morph") ||
             property.attribute == fnv1a64("blendShape"))) {
            return true;
        }
    }
    const std::string ordinal = std::to_string(index);
    return property.attribute == fnv1a64("morph." + ordinal) ||
           property.attribute == fnv1a64("blendShape." + ordinal) ||
           property.attribute == fnv1a64("blendShape." + ordinal + ".weight");
}

std::vector<MorphBinding> buildMorphBindings(const animation::AnimationClip& clip,
                                             const MorphWeights& morph) {
    std::vector<MorphBinding> bindings;
    const std::span<const animation::PropertyChannel> properties = clip.properties();
    for (std::size_t propertyIndex = 0; propertyIndex < properties.size(); ++propertyIndex) {
        for (std::size_t target = 0; target < morph.weights.size(); ++target) {
            const std::string_view name =
                target < morph.targetNames.size() ? morph.targetNames[target] : std::string_view{};
            if (matchesMorphAttribute(properties[propertyIndex], name, target)) {
                bindings.push_back(MorphBinding{propertyIndex, target});
                break;
            }
        }
    }
    return bindings;
}

Quat normalizeQuat(Quat value) {
    const float lengthSquared =
        value.x * value.x + value.y * value.y + value.z * value.z + value.w * value.w;
    if (lengthSquared <= 1.0e-12f) {
        return Quat::identity();
    }
    const float inverseLength = 1.0f / std::sqrt(lengthSquared);
    value.x *= inverseLength;
    value.y *= inverseLength;
    value.z *= inverseLength;
    value.w *= inverseLength;
    return value;
}

Quat multiplyQuat(const Quat& lhs, const Quat& rhs) {
    return Quat{
        lhs.w * rhs.x + lhs.x * rhs.w + lhs.y * rhs.z - lhs.z * rhs.y,
        lhs.w * rhs.y - lhs.x * rhs.z + lhs.y * rhs.w + lhs.z * rhs.x,
        lhs.w * rhs.z + lhs.x * rhs.y - lhs.y * rhs.x + lhs.z * rhs.w,
        lhs.w * rhs.w - lhs.x * rhs.x - lhs.y * rhs.y - lhs.z * rhs.z,
    };
}

Quat slerpQuat(const Quat& from, Quat to, const float weight) {
    float dot = from.x * to.x + from.y * to.y + from.z * to.z + from.w * to.w;
    if (dot < 0.0f) {
        to.x = -to.x;
        to.y = -to.y;
        to.z = -to.z;
        to.w = -to.w;
        dot = -dot;
    }
    if (dot > 0.9995f) {
        return normalizeQuat(
            Quat{from.x + (to.x - from.x) * weight, from.y + (to.y - from.y) * weight,
                 from.z + (to.z - from.z) * weight, from.w + (to.w - from.w) * weight});
    }
    const float theta = std::acos(std::clamp(dot, -1.0f, 1.0f));
    const float sine = std::sin(theta);
    if (std::abs(sine) <= 1.0e-6f) {
        return from;
    }
    const float fromScale = std::sin((1.0f - weight) * theta) / sine;
    const float toScale = std::sin(weight * theta) / sine;
    return Quat{from.x * fromScale + to.x * toScale, from.y * fromScale + to.y * toScale,
                from.z * fromScale + to.z * toScale, from.w * fromScale + to.w * toScale};
}

float blendFloat(const float from, const float to, const float weight) {
    return from + (to - from) * weight;
}

void blendPose(const animation::Pose& from, animation::Pose& to, const float weight) {
    if (from.locals.size() != to.locals.size()) {
        return;
    }
    if (weight <= 0.0f) {
        to = from;
        return;
    }
    if (weight >= 1.0f) {
        return;
    }
    for (std::size_t index = 0; index < to.locals.size(); ++index) {
        animation::Pose::Local& target = to.locals[index];
        const animation::Pose::Local& source = from.locals[index];
        target.translation = Vec3{blendFloat(source.translation.x, target.translation.x, weight),
                                  blendFloat(source.translation.y, target.translation.y, weight),
                                  blendFloat(source.translation.z, target.translation.z, weight)};
        target.rotation = slerpQuat(source.rotation, target.rotation, weight);
        target.scale = Vec3{blendFloat(source.scale.x, target.scale.x, weight),
                            blendFloat(source.scale.y, target.scale.y, weight),
                            blendFloat(source.scale.z, target.scale.z, weight)};
    }
}

void blendLayerPose(animation::Pose& out, const animation::Pose& layer, const float weight,
                    const bool additive, const std::vector<float>& boneMask, std::size_t& blended) {
    if (out.locals.size() != layer.locals.size() || weight <= 0.0f) {
        return;
    }
    for (std::size_t index = 0; index < out.locals.size(); ++index) {
        float maskWeight = 1.0f;
        if (!boneMask.empty()) {
            if (index < boneMask.size() && std::isfinite(boneMask[index])) {
                maskWeight = std::clamp(boneMask[index], 0.0f, 1.0f);
            } else {
                maskWeight = 0.0f;
            }
        }
        const float alpha = weight * maskWeight;
        if (alpha <= 0.0f) {
            continue;
        }
        animation::Pose::Local& target = out.locals[index];
        const animation::Pose::Local& source = layer.locals[index];
        if (additive) {
            target.translation = Vec3{target.translation.x + source.translation.x * alpha,
                                      target.translation.y + source.translation.y * alpha,
                                      target.translation.z + source.translation.z * alpha};
            target.scale = Vec3{target.scale.x * (1.0f + (source.scale.x - 1.0f) * alpha),
                                target.scale.y * (1.0f + (source.scale.y - 1.0f) * alpha),
                                target.scale.z * (1.0f + (source.scale.z - 1.0f) * alpha)};
            const Quat delta = slerpQuat(Quat::identity(), source.rotation, alpha);
            target.rotation = normalizeQuat(multiplyQuat(target.rotation, delta));
        } else {
            target.translation =
                Vec3{blendFloat(target.translation.x, source.translation.x, alpha),
                     blendFloat(target.translation.y, source.translation.y, alpha),
                     blendFloat(target.translation.z, source.translation.z, alpha)};
            target.rotation = slerpQuat(target.rotation, source.rotation, alpha);
            target.scale = Vec3{blendFloat(target.scale.x, source.scale.x, alpha),
                                blendFloat(target.scale.y, source.scale.y, alpha),
                                blendFloat(target.scale.z, source.scale.z, alpha)};
        }
        ++blended;
    }
}

struct LayerSample {
    animation::Pose pose;
    animation::AnimationClip* clip = nullptr;
    asset::AssetGuid guid{};
    float time = 0.0f;
    float weight = 0.0f;
    bool additive = false;
    bool hasPose = false;
    const std::vector<float>* boneMask = nullptr;
};

struct ClipTimeStep {
    float time = 0.0f;
    bool finished = false;
    bool looped = false;
};

ClipTimeStep advanceClipTime(const animation::AnimationClip& clip, const float time, const float dt,
                             const float speed, const bool playing) {
    ClipTimeStep result;
    result.time = time;
    if (playing) {
        result.time += dt * speed;
    }
    const float duration = clip.duration();
    if (duration > 0.0f) {
        if (clip.looping()) {
            result.looped = result.time < 0.0f || result.time >= duration;
            result.time = std::fmod(result.time, duration);
            if (result.time < 0.0f) {
                result.time += duration;
            }
        } else if (result.time <= 0.0f && speed < 0.0f) {
            result.time = 0.0f;
            result.finished = true;
        } else if (result.time >= duration && speed > 0.0f) {
            result.time = duration;
            result.finished = true;
        } else {
            result.time = std::clamp(result.time, 0.0f, duration);
        }
    } else {
        result.time = 0.0f;
    }
    return result;
}

bool extractLoopedRootMotion(const animation::AnimationClip& clip,
                             animation::AnimationClip::Sampler& sampler,
                             const animation::Skeleton& skeleton, const int rootBone,
                             const animation::Pose& previous, const animation::Pose& current,
                             const float rawTime, const float nextTime, const float speed,
                             animation::RootMotionDelta& result, std::string* error) {
    result = {};
    const float duration = clip.duration();
    if (duration <= 0.0f) {
        return false;
    }

    animation::Pose startPose;
    animation::Pose endPose;
    if (!clip.sample(sampler, 0.0f, startPose, error) ||
        !clip.sample(sampler, duration, endPose, error)) {
        return false;
    }

    animation::RootMotionDelta delta;

    const auto extract = [&](const animation::Pose& from, const animation::Pose& to) {
        return animation::extractRootMotion(skeleton, from, to, delta, rootBone, error);
    };
    const auto append = [&result](const animation::RootMotionDelta& value) {
        if (!value.hasMotion) {
            return;
        }
        if (!result.hasMotion) {
            result = value;
            result.rotation = normalizeQuat(result.rotation);
            return;
        }
        result.translation = Vec3{result.translation.x + value.translation.x,
                                  result.translation.y + value.translation.y,
                                  result.translation.z + value.translation.z};
        result.rotation = normalizeQuat(multiplyQuat(result.rotation, value.rotation));
        result.hasMotion = true;
    };

    if (speed > 0.0f) {
        if (!extract(previous, endPose)) {
            return false;
        }
        append(delta);
        const double fullLoops = std::max(
            0.0, std::floor((static_cast<double>(rawTime) - duration) / duration + 1.0e-6));
        for (std::size_t loop = 0; loop < static_cast<std::size_t>(fullLoops); ++loop) {
            if (!extract(startPose, endPose)) {
                return false;
            }
            append(delta);
        }
        if (!extract(startPose, current)) {
            return false;
        }
        append(delta);
    } else if (speed < 0.0f) {
        if (!extract(previous, startPose)) {
            return false;
        }
        append(delta);
        const double tail = nextTime > 0.0f ? static_cast<double>(duration - nextTime) : 0.0;
        const double fullLoops =
            std::max(0.0, std::floor((-static_cast<double>(rawTime) - tail) / duration + 1.0e-6));
        for (std::size_t loop = 0; loop < static_cast<std::size_t>(fullLoops); ++loop) {
            if (!extract(endPose, startPose)) {
                return false;
            }
            append(delta);
        }
        if (nextTime > 0.0f) {
            if (!extract(endPose, current)) {
                return false;
            }
            append(delta);
        }
    } else {
        return false;
    }
    return true;
}

void fireClipEvents(World& world, const entt::entity entity, const asset::AssetGuid& clipGuid,
                    const animation::AnimationClip& clip, float start, float end, float speed,
                    bool includeStart, std::size_t& fired,
                    std::vector<std::uint64_t>* firedMarkers) {
    const std::span<const animation::Event> markers = clip.events();
    const float duration = clip.duration();
    if (markers.empty() || duration <= 0.0f || speed == 0.0f || end == start) {
        return;
    }

    const bool forward = speed > 0.0f;
    const bool looping = clip.looping();
    constexpr float kEpsilon = 1.0e-5f;
    if (!looping) {
        start = std::clamp(start, 0.0f, duration);
        end = std::clamp(end, 0.0f, duration);
    }

    struct PendingEvent {
        float at = 0.0f;
        float normalizedTime = 0.0f;
        std::uint64_t name = 0;
    };
    std::vector<PendingEvent> pending;
    pending.reserve(markers.size());

    for (const animation::Event& marker : markers) {
        if (!std::isfinite(marker.normalizedTime) || marker.normalizedTime < 0.0f ||
            marker.normalizedTime > 1.0f) {
            continue;
        }
        const float at = marker.normalizedTime * duration;
        if (!looping) {
            const bool afterStart =
                at > start + kEpsilon || (includeStart && at >= start - kEpsilon);
            const bool beforeStart =
                at < start - kEpsilon || (includeStart && at <= start + kEpsilon);
            const bool crossed = forward ? (afterStart && at <= end + kEpsilon)
                                         : (beforeStart && at >= end - kEpsilon);
            if (crossed) {
                pending.push_back(PendingEvent{at, marker.normalizedTime, marker.name});
            }
            continue;
        }

        if (forward) {
            const double first = std::ceil((static_cast<double>(start) - at) / duration - 1.0e-6);
            for (long long cycle = static_cast<long long>(first); pending.size() < 256; ++cycle) {
                const double value =
                    static_cast<double>(at) + static_cast<double>(cycle) * duration;
                if (value > static_cast<double>(end) + kEpsilon) {
                    break;
                }
                const bool afterStart =
                    value > static_cast<double>(start) + kEpsilon ||
                    (includeStart && value >= static_cast<double>(start) - kEpsilon);
                if (afterStart) {
                    pending.push_back(PendingEvent{static_cast<float>(value), marker.normalizedTime,
                                                   marker.name});
                }
            }
        } else {
            const double last = std::floor((static_cast<double>(start) - at) / duration + 1.0e-6);
            for (long long cycle = static_cast<long long>(last); pending.size() < 256; --cycle) {
                const double value =
                    static_cast<double>(at) + static_cast<double>(cycle) * duration;
                if (value < static_cast<double>(end) - kEpsilon) {
                    break;
                }
                const bool beforeStart =
                    value < static_cast<double>(start) - kEpsilon ||
                    (includeStart && value <= static_cast<double>(start) + kEpsilon);
                if (beforeStart) {
                    pending.push_back(PendingEvent{static_cast<float>(value), marker.normalizedTime,
                                                   marker.name});
                }
            }
        }
    }

    std::sort(pending.begin(), pending.end(),
              [forward](const PendingEvent& lhs, const PendingEvent& rhs) {
                  return forward ? lhs.at < rhs.at : lhs.at > rhs.at;
              });
    for (const PendingEvent& marker : pending) {
        world.events().enqueue(
            AnimationEvent{entity, clipGuid, marker.name, marker.normalizedTime, marker.at});
        ++fired;
        if (firedMarkers != nullptr) {
            firedMarkers->push_back(marker.name);
        }
    }
}

const AnimationStateTransition* findStateTransition(const AnimationStateMachine& machine,
                                                    const std::int32_t from,
                                                    const AnimationStateTrigger trigger,
                                                    const std::uint64_t marker) {
    for (const AnimationStateTransition& transition : machine.transitions) {
        if (transition.from != from || transition.trigger != trigger) {
            continue;
        }
        if (trigger == AnimationStateTrigger::Marker && transition.marker != marker) {
            continue;
        }
        return &transition;
    }
    return nullptr;
}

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
    struct TransitionCache {
        asset::AssetGuid fromClip{};
        AnimationFadeCurve curve = nullptr;
        float fromTime = 0.0f;
        float elapsed = 0.0f;
        float duration = 0.0f;
        bool active = false;
    };

    struct SamplerEntry {
        asset::AssetGuid guid{};
        std::unique_ptr<animation::AnimationClip::Sampler> sampler;
    };

    struct SkeletonCache {
        animation::Skeleton skeleton;
        std::vector<PersistentId> joints;
        std::vector<entt::entity> jointEntities;
        animation::Pose previousPose;
        animation::Pose sampledPose;
        animation::Pose transitionPose;
        animation::Pose layeredPose;
        std::deque<SamplerEntry> samplers;
        std::deque<MorphBindingSet> morphBindings;
        std::vector<float> morphTargetValues;
        std::vector<float> morphSourceValues;
        std::vector<float> morphBaseValues;
        std::vector<float> morphLayerDeltas;
        std::vector<std::string> morphTargetNames;
        std::vector<std::uint8_t> morphTargetMask;
        std::vector<std::uint8_t> morphSourceMask;
        asset::AssetGuid activeClip{};
        TransitionCache transition;
        std::uint64_t frame = 0;
        std::uint64_t morphClipGeneration = 0;
        std::uint64_t samplerGeneration = 0;
        float lastTime = 0.0f;
        bool hasPreviousPose = false;
        bool hasPreviousSample = false;
        bool applyRootMotion = false;
    };

    animation::AnimationClip::Sampler* samplerFor(SkeletonCache& cache,
                                                  const asset::AssetGuid& guid,
                                                  const animation::AnimationClip& clip,
                                                  const animation::Skeleton& skeleton,
                                                  std::string* error) {
        if (cache.samplerGeneration != clipGeneration) {
            cache.samplers.clear();
            cache.samplerGeneration = clipGeneration;
        }
        for (SamplerEntry& entry : cache.samplers) {
            if (entry.guid == guid && entry.sampler != nullptr) {
                return entry.sampler.get();
            }
        }
        std::unique_ptr<animation::AnimationClip::Sampler> sampler =
            clip.makeSampler(skeleton, error);
        if (sampler == nullptr) {
            return nullptr;
        }
        SamplerEntry entry;
        entry.guid = guid;
        entry.sampler = std::move(sampler);
        cache.samplers.push_back(std::move(entry));
        return cache.samplers.back().sampler.get();
    }

    MorphBindingSet& morphBindingsFor(SkeletonCache& cache, const asset::AssetGuid& guid,
                                      const animation::AnimationClip& clip,
                                      const MorphWeights& morph) {
        if (cache.morphClipGeneration != clipGeneration) {
            cache.morphBindings.clear();
            cache.morphClipGeneration = clipGeneration;
        }
        for (MorphBindingSet& set : cache.morphBindings) {
            if (!(set.clip == guid)) {
                continue;
            }
            if (set.propertyCount != clip.properties().size() ||
                set.targetCount != morph.weights.size() || set.targetNames != morph.targetNames) {
                set.bindings = buildMorphBindings(clip, morph);
                set.targetNames = morph.targetNames;
                set.propertyCount = clip.properties().size();
                set.targetCount = morph.weights.size();
            }
            return set;
        }
        MorphBindingSet set;
        set.clip = guid;
        set.bindings = buildMorphBindings(clip, morph);
        set.targetNames = morph.targetNames;
        set.propertyCount = clip.properties().size();
        set.targetCount = morph.weights.size();
        cache.morphBindings.push_back(std::move(set));
        return cache.morphBindings.back();
    }

    ClipLoadStatus loadClip(const asset::AssetGuid& guid, animation::AnimationClip*& clip,
                            std::string& error) {
        clip = nullptr;
        auto found = clips.find(guid);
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

        ClipRecord& record = clips[guid];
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
    std::unordered_map<asset::AssetGuid, ClipRecord, AssetGuidHash> clips;
    std::unordered_map<entt::entity, SkeletonCache> skeletons;
    std::uint64_t frame = 0;
    std::uint64_t clipGeneration = 0;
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

    auto found = impl_->clips.find(guid);
    if (found != impl_->clips.end()) {
        if (found->second.handle.valid() && impl_->assets != nullptr) {
            impl_->assets->release(found->second.handle);
        }
        impl_->clips.erase(found);
    }
    ClipRecord record;
    record.clip = std::move(clip);
    impl_->clips.emplace(guid, std::move(record));
    ++impl_->clipGeneration;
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
    ++impl_->clipGeneration;
}

bool AnimatorSystem::update(World& world, float dt, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    impl_->stats = {};
    std::string firstError;

    entt::registry& registry = world.registry();
    const std::uint64_t frame = ++impl_->frame;
    const auto view = registry.view<AnimationPlayer>();
    for (const entt::entity entity : view) {
        ++impl_->stats.animators;
        AnimationPlayer& player = view.get<AnimationPlayer>(entity);
        const SkinBinding* binding = registry.try_get<SkinBinding>(entity);
        MorphWeights* morph = registry.try_get<MorphWeights>(entity);

        if (player.clips.empty()) {
            ++impl_->stats.missingClips;
            continue;
        }
        AnimationStateMachine* machine = registry.try_get<AnimationStateMachine>(entity);
        const bool stateMachineActive = machine != nullptr && machine->enabled;
        if (stateMachineActive) {
            if (machine->state < 0 ||
                static_cast<std::size_t>(machine->state) >= player.clips.size()) {
                ++impl_->stats.failed;
                noteError(&firstError, "animation state machine state is out of range");
                continue;
            }
            if (player.clipIndex != machine->state) {
                player.clipIndex = machine->state;
                player.time = 0.0f;
                player.playing = true;
            }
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
        const bool jointsMatch = cached != impl_->skeletons.end() &&
                                 (binding != nullptr ? cached->second.joints == binding->joints
                                                     : cached->second.joints.empty());
        if (jointsMatch) {
            cache = &cached->second;
            cache->frame = frame;
        } else {
            Impl::SkeletonCache next;
            if (binding != nullptr) {
                std::string skeletonError;
                if (!buildSkeleton(world, *binding, next.skeleton, &skeletonError)) {
                    ++impl_->stats.missingSkeletons;
                    ++impl_->stats.failed;
                    noteError(&firstError, skeletonError);
                    if (cached != impl_->skeletons.end()) {
                        impl_->skeletons.erase(cached);
                    }
                    continue;
                }
                next.joints = binding->joints;
                next.jointEntities.reserve(binding->joints.size());
                for (const PersistentId joint : binding->joints) {
                    next.jointEntities.push_back(world.lookup(joint));
                }
            }
            next.frame = frame;
            if (cached != impl_->skeletons.end()) {
                cached->second = std::move(next);
                cache = &cached->second;
            } else {
                cache = &impl_->skeletons.emplace(entity, std::move(next)).first->second;
            }
        }
        const animation::Skeleton& skeleton = cache->skeleton;
        const bool clipChanged = !(cache->activeClip == guid);
        bool restartTargetAtStart = false;
        if (clipChanged) {
            float fadeDuration = player.fadeDuration;
            switch (player.fadeMode) {
            case AnimationFadeMode::FixedSpeed:
            case AnimationFadeMode::FixedDuration:
                break;
            case AnimationFadeMode::FromStart:
                restartTargetAtStart = true;
                break;
            case AnimationFadeMode::NormalizedSpeed:
            case AnimationFadeMode::NormalizedDuration:
                fadeDuration *= clip->duration();
                break;
            case AnimationFadeMode::NormalizedFromStart:
                fadeDuration *= clip->duration();
                restartTargetAtStart = true;
                break;
            }
            if (!std::isfinite(fadeDuration)) {
                fadeDuration = 0.0f;
            }
            const bool canFade = (binding != nullptr || morph != nullptr) &&
                                 cache->hasPreviousSample && cache->activeClip.valid() &&
                                 fadeDuration > 0.0f;
            cache->transition = {};
            if (canFade) {
                cache->transition.active = true;
                cache->transition.fromClip = cache->activeClip;
                cache->transition.fromTime = cache->lastTime;
                cache->transition.duration = fadeDuration;
                cache->transition.curve = player.fadeCurve;
                ++impl_->stats.transitionsStarted;
            }
            cache->activeClip = guid;
            cache->applyRootMotion = player.applyRootMotion;
            cache->hasPreviousPose = false;
            cache->hasPreviousSample = false;
        } else if (cache->applyRootMotion != player.applyRootMotion) {
            cache->applyRootMotion = player.applyRootMotion;
            cache->hasPreviousPose = false;
        }
        std::int32_t rootBone = -1;
        for (std::size_t index = 0; index < skeleton.bones.size(); ++index) {
            if (skeleton.bones[index].parent < 0) {
                rootBone = static_cast<std::int32_t>(index);
                break;
            }
        }

        const float previousTime = restartTargetAtStart ? 0.0f : player.time;
        const float rawEndTime = previousTime + dt * player.speed;
        const ClipTimeStep targetStep =
            advanceClipTime(*clip, previousTime, dt, player.speed, player.playing);
        const float nextTime = targetStep.time;
        const bool finished = targetStep.finished;
        const bool reachedNewEnd =
            finished && player.playing && dt != 0.0f && player.speed != 0.0f &&
            (player.speed > 0.0f ? previousTime < clip->duration() : previousTime > 0.0f);

        animation::Pose& pose = cache->sampledPose;
        bool sourceReady = false;
        bool fadeComplete = false;
        float fadeWeight = 1.0f;
        const bool transitionWasActive = cache->transition.active;
        animation::AnimationClip* sourceClip = nullptr;
        asset::AssetGuid sourceGuid{};
        float sourceStart = 0.0f;
        float sourceNext = 0.0f;
        float sourceRawEnd = 0.0f;
        if (transitionWasActive) {
            sourceGuid = cache->transition.fromClip;
            if (player.playing && dt != 0.0f) {
                cache->transition.elapsed =
                    std::min(cache->transition.elapsed + dt, cache->transition.duration);
            }
            if (finished) {
                cache->transition.elapsed = cache->transition.duration;
            }
            const float progress =
                cache->transition.duration > 0.0f
                    ? std::clamp(cache->transition.elapsed / cache->transition.duration, 0.0f, 1.0f)
                    : 1.0f;
            fadeWeight = progress;
            if (cache->transition.curve != nullptr) {
                const float curved = cache->transition.curve(progress);
                if (std::isfinite(curved)) {
                    fadeWeight = std::clamp(curved, 0.0f, 1.0f);
                }
            }
            fadeComplete = cache->transition.elapsed >= cache->transition.duration - 1.0e-6f;
            sourceStart = cache->transition.fromTime;
            sourceRawEnd = sourceStart + dt * player.speed;
            std::string sourceError;
            const ClipLoadStatus sourceStatus =
                impl_->loadClip(sourceGuid, sourceClip, sourceError);
            if (sourceStatus == ClipLoadStatus::Ready) {
                const ClipTimeStep sourceStep =
                    advanceClipTime(*sourceClip, sourceStart, dt, player.speed, player.playing);
                sourceNext = sourceStep.time;
                cache->transition.fromTime = sourceNext;
                sourceReady = true;
            } else {
                cache->transition.active = false;
            }
            if (!sourceReady) {
                fadeWeight = 1.0f;
            } else if (fadeComplete) {
                cache->transition.active = false;
                ++impl_->stats.transitionsCompleted;
            }
        }
        if (fadeComplete) {
            fadeWeight = 1.0f;
        }

        LocalTransform* ownerTransform = registry.try_get<LocalTransform>(entity);
        if (binding != nullptr) {
            std::string sampleError;
            animation::AnimationClip::Sampler* sampler =
                impl_->samplerFor(*cache, guid, *clip, skeleton, &sampleError);
            if (sampler == nullptr || !clip->sample(*sampler, nextTime, pose, &sampleError)) {
                ++impl_->stats.failed;
                noteError(&firstError, sampleError);
                continue;
            }
            if (!pose.matches(skeleton)) {
                ++impl_->stats.failed;
                noteError(&firstError, "animation pose does not match the skin skeleton");
                continue;
            }
            if (transitionWasActive && sourceReady && !fadeComplete) {
                animation::Pose& sourcePose = cache->transitionPose;
                animation::AnimationClip::Sampler* sourceSampler =
                    impl_->samplerFor(*cache, sourceGuid, *sourceClip, skeleton, &sampleError);
                if (sourceSampler != nullptr &&
                    sourceClip->sample(*sourceSampler, sourceNext, sourcePose, &sampleError) &&
                    sourcePose.matches(skeleton)) {
                    blendPose(sourcePose, pose, fadeWeight);
                } else {
                    cache->transition.active = false;
                    sourceReady = false;
                    fadeWeight = 1.0f;
                }
            }
            if (player.applyRootMotion && ownerTransform != nullptr && player.playing &&
                dt != 0.0f && cache->hasPreviousPose) {
                animation::RootMotionDelta delta;
                std::string rootMotionError;
                const bool extracted =
                    targetStep.looped
                        ? extractLoopedRootMotion(*clip, *sampler, skeleton, rootBone,
                                                  cache->previousPose, pose, rawEndTime, nextTime,
                                                  player.speed, delta, &rootMotionError)
                        : animation::extractRootMotion(skeleton, cache->previousPose, pose, delta,
                                                       rootBone, &rootMotionError);
                if (!extracted) {
                    ++impl_->stats.failed;
                    noteError(&firstError, rootMotionError);
                } else if (delta.hasMotion) {
                    ownerTransform->position =
                        Vec3{ownerTransform->position.x + delta.translation.x,
                             ownerTransform->position.y + delta.translation.y,
                             ownerTransform->position.z + delta.translation.z};
                    ownerTransform->rotation =
                        normalizeQuat(multiplyQuat(ownerTransform->rotation, delta.rotation));
                    ++impl_->stats.rootMotionApplied;
                }
            }
        }

        std::vector<LayerSample> layerSamples;
        layerSamples.reserve(player.layers.size());
        for (AnimationLayer& layer : player.layers) {
            if (layer.clipIndex < 0 ||
                static_cast<std::size_t>(layer.clipIndex) >= player.clips.size()) {
                ++impl_->stats.layerClipsSkipped;
                continue;
            }
            const asset::AssetGuid& layerGuid =
                player.clips[static_cast<std::size_t>(layer.clipIndex)];
            animation::AnimationClip* layerClip = nullptr;
            std::string layerError;
            const ClipLoadStatus layerStatus = impl_->loadClip(layerGuid, layerClip, layerError);
            if (layerStatus != ClipLoadStatus::Ready) {
                ++impl_->stats.layerClipsSkipped;
                continue;
            }
            const float layerSpeed = std::isfinite(layer.speed) ? layer.speed : 0.0f;
            const float layerStart = std::isfinite(layer.time) ? layer.time : 0.0f;
            const ClipTimeStep layerStep =
                advanceClipTime(*layerClip, layerStart, dt, layerSpeed, player.playing);
            layer.time = layerStep.time;
            if (!std::isfinite(layer.fadeSpeed)) {
                layer.fadeSpeed = 0.0f;
            }
            float layerWeight =
                std::isfinite(layer.weight) ? std::clamp(layer.weight, 0.0f, 1.0f) : 0.0f;
            if (layer.fadeSpeed > 0.0f && std::isfinite(dt) && dt != 0.0f) {
                const float previousWeight = layerWeight;
                const float target = std::isfinite(layer.targetWeight)
                                         ? std::clamp(layer.targetWeight, 0.0f, 1.0f)
                                         : layerWeight;
                const float step = layer.fadeSpeed * std::abs(dt);
                const float delta = target - layerWeight;
                if (std::abs(delta) <= step) {
                    layerWeight = target;
                    layer.fadeSpeed = 0.0f;
                } else {
                    layerWeight += delta > 0.0f ? step : -step;
                }
                if (layerWeight != previousWeight) {
                    ++impl_->stats.layerWeightFades;
                }
            }
            layer.weight = layerWeight;
            if (layerWeight <= 0.0f) {
                continue;
            }
            LayerSample sample;
            sample.clip = layerClip;
            sample.guid = layerGuid;
            sample.time = layerStep.time;
            sample.weight = layerWeight;
            sample.additive = layer.additive;
            sample.boneMask = &layer.boneMask;
            if (binding != nullptr) {
                animation::AnimationClip::Sampler* layerSampler =
                    impl_->samplerFor(*cache, layerGuid, *layerClip, skeleton, &layerError);
                if (layerSampler == nullptr ||
                    !layerClip->sample(*layerSampler, layerStep.time, sample.pose, &layerError) ||
                    !sample.pose.matches(skeleton)) {
                    ++impl_->stats.layerClipsSkipped;
                    continue;
                }
                sample.hasPose = true;
            }
            layerSamples.push_back(std::move(sample));
            ++impl_->stats.layersSampled;
        }

        if (binding != nullptr) {
            const animation::Pose* writePose = &pose;
            animation::Pose& layeredPose = cache->layeredPose;
            if (!layerSamples.empty()) {
                layeredPose = pose;
                for (const LayerSample& sample : layerSamples) {
                    if (!sample.hasPose) {
                        continue;
                    }
                    blendLayerPose(layeredPose, sample.pose, sample.weight, sample.additive,
                                   *sample.boneMask, impl_->stats.layerBonesBlended);
                }
                writePose = &layeredPose;
            }

            bool wroteAll = true;
            for (std::size_t index = 0; index < writePose->locals.size(); ++index) {
                entt::entity jointEntity =
                    index < cache->jointEntities.size() ? cache->jointEntities[index] : entt::null;
                if (jointEntity == entt::null || !registry.valid(jointEntity)) {
                    if (index >= binding->joints.size()) {
                        wroteAll = false;
                        break;
                    }
                    jointEntity = world.lookup(binding->joints[index]);
                    if (index < cache->jointEntities.size()) {
                        cache->jointEntities[index] = jointEntity;
                    }
                }
                LocalTransform* transform = registry.try_get<LocalTransform>(jointEntity);
                if (jointEntity == entt::null || transform == nullptr) {
                    wroteAll = false;
                    break;
                }
                const animation::Pose::Local& local = writePose->locals[index];
                const bool stripRootMotion =
                    player.applyRootMotion && ownerTransform != nullptr && rootBone >= 0 &&
                    static_cast<std::size_t>(rootBone) == index && skeleton.bones[index].parent < 0;
                if (stripRootMotion) {
                    transform->position = skeleton.bones[index].translation;
                    transform->rotation = skeleton.bones[index].rotation;
                    transform->scale = skeleton.bones[index].scale;
                } else {
                    transform->position = local.translation;
                    transform->rotation = local.rotation;
                    transform->scale = local.scale;
                }
            }
            if (!wroteAll) {
                ++impl_->stats.failed;
                noteError(&firstError, "skin joint disappeared while applying the animation pose");
                continue;
            }
        }

        if (morph != nullptr && !morph->weights.empty()) {
            const std::size_t targetCount = morph->weights.size();
            const bool morphConfigChanged = cache->morphBaseValues.size() != targetCount ||
                                            cache->morphTargetNames != morph->targetNames;
            if (morphConfigChanged) {
                cache->morphTargetValues.assign(targetCount, 0.0f);
                cache->morphSourceValues.assign(targetCount, 0.0f);
                cache->morphBaseValues = morph->weights;
                cache->morphLayerDeltas.assign(targetCount, 0.0f);
                cache->morphTargetNames = morph->targetNames;
                cache->morphTargetMask.assign(targetCount, 0);
                cache->morphSourceMask.assign(targetCount, 0);
            }
            bool updated = false;
            for (std::size_t target = 0; target < targetCount; ++target) {
                cache->morphBaseValues[target] =
                    morph->weights[target] - cache->morphLayerDeltas[target];
                if (cache->morphLayerDeltas[target] != 0.0f) {
                    updated = true;
                }
                morph->weights[target] = cache->morphBaseValues[target];
                cache->morphLayerDeltas[target] = 0.0f;
            }
            std::fill(cache->morphTargetMask.begin(), cache->morphTargetMask.end(),
                      static_cast<std::uint8_t>(0));
            std::fill(cache->morphSourceMask.begin(), cache->morphSourceMask.end(),
                      static_cast<std::uint8_t>(0));
            const bool faded = transitionWasActive && sourceReady;
            const MorphBindingSet& targetSet = impl_->morphBindingsFor(*cache, guid, *clip, *morph);
            const MorphBindingSet* sourceSet = nullptr;
            if (faded && sourceClip != nullptr) {
                sourceSet = &impl_->morphBindingsFor(*cache, sourceGuid, *sourceClip, *morph);
            }
            if (!targetSet.bindings.empty() ||
                (sourceSet != nullptr && !sourceSet->bindings.empty())) {
                for (const MorphBinding& morphBinding : targetSet.bindings) {
                    if (morphBinding.target >= targetCount) {
                        continue;
                    }
                    float value = 0.0f;
                    std::string propertyError;
                    if (!clip->sampleProperty(morphBinding.property, nextTime, value,
                                              &propertyError)) {
                        ++impl_->stats.failed;
                        noteError(&firstError, propertyError);
                        break;
                    }
                    cache->morphTargetValues[morphBinding.target] = value;
                    cache->morphTargetMask[morphBinding.target] = 1;
                    ++impl_->stats.morphChannelsApplied;
                }
                if (sourceSet != nullptr) {
                    for (const MorphBinding& morphBinding : sourceSet->bindings) {
                        if (morphBinding.target >= targetCount) {
                            continue;
                        }
                        float value = 0.0f;
                        std::string propertyError;
                        if (!sourceClip->sampleProperty(morphBinding.property, sourceNext, value,
                                                        &propertyError)) {
                            ++impl_->stats.failed;
                            noteError(&firstError, propertyError);
                            break;
                        }
                        cache->morphSourceValues[morphBinding.target] = value;
                        cache->morphSourceMask[morphBinding.target] = 1;
                        ++impl_->stats.morphChannelsApplied;
                    }
                }
                for (std::size_t target = 0; target < targetCount; ++target) {
                    const bool hasTarget = cache->morphTargetMask[target] != 0;
                    const bool hasSource = cache->morphSourceMask[target] != 0;
                    if (!hasTarget && !hasSource) {
                        continue;
                    }
                    float value = 0.0f;
                    if (hasTarget && hasSource) {
                        value = blendFloat(cache->morphSourceValues[target],
                                           cache->morphTargetValues[target], fadeWeight);
                    } else if (hasTarget) {
                        value = cache->morphTargetValues[target] * fadeWeight;
                    } else {
                        value = cache->morphSourceValues[target] * (1.0f - fadeWeight);
                    }
                    cache->morphBaseValues[target] = value;
                    morph->weights[target] = value;
                    updated = true;
                }
            }

            for (const LayerSample& sample : layerSamples) {
                if (sample.clip == nullptr || sample.weight <= 0.0f) {
                    continue;
                }
                const MorphBindingSet& layerSet =
                    impl_->morphBindingsFor(*cache, sample.guid, *sample.clip, *morph);
                for (const MorphBinding& morphBinding : layerSet.bindings) {
                    if (morphBinding.target >= targetCount) {
                        continue;
                    }
                    float value = 0.0f;
                    std::string propertyError;
                    if (!sample.clip->sampleProperty(morphBinding.property, sample.time, value,
                                                     &propertyError)) {
                        ++impl_->stats.failed;
                        noteError(&firstError, propertyError);
                        break;
                    }
                    const float base = morph->weights[morphBinding.target];
                    morph->weights[morphBinding.target] =
                        sample.additive ? base + value * sample.weight
                                        : blendFloat(base, value, sample.weight);
                    ++impl_->stats.morphChannelsApplied;
                    updated = true;
                }
            }

            for (std::size_t target = 0; target < targetCount; ++target) {
                cache->morphLayerDeltas[target] =
                    morph->weights[target] - cache->morphBaseValues[target];
            }

            if (updated) {
                ++impl_->stats.morphWeightsUpdated;
#if defined(HBN_HAS_HBG)
                if (components::BlendShapeWeights* blend =
                        registry.try_get<components::BlendShapeWeights>(entity);
                    blend != nullptr) {
                    blend->count = static_cast<std::uint32_t>(
                        std::min(morph->weights.size(), blend->values.size()));
                    std::copy_n(morph->weights.begin(), blend->count, blend->values.begin());
                }
#endif
            }
        }
        std::vector<std::uint64_t> firedMarkers;
        if (player.playing && dt != 0.0f && player.speed != 0.0f) {
            if (sourceReady && !fadeComplete) {
                const float sourceEventEnd = sourceClip->looping() ? sourceRawEnd : sourceNext;
                fireClipEvents(world, entity, cache->transition.fromClip, *sourceClip, sourceStart,
                               sourceEventEnd, player.speed, false, impl_->stats.eventsFired,
                               nullptr);
            }
            const float eventEnd = clip->looping() ? rawEndTime : nextTime;
            fireClipEvents(world, entity, guid, *clip, previousTime, eventEnd, player.speed,
                           !cache->hasPreviousSample, impl_->stats.eventsFired,
                           stateMachineActive ? &firedMarkers : nullptr);
            if (reachedNewEnd && !clip->looping()) {
                const bool sequence =
                    !stateMachineActive && player.sequenceMode != AnimationSequenceMode::Single;
                const bool sequenceBoundary =
                    static_cast<std::size_t>(player.clipIndex) + 1 >= player.clips.size();
                if (!sequence || sequenceBoundary) {
                    world.events().enqueue(AnimationEvent{entity, guid, 0,
                                                          player.speed < 0.0f ? 0.0f : 1.0f,
                                                          nextTime, AnimationEventKind::End});
                    ++impl_->stats.endEventsFired;
                }
            }
        }

        if (binding != nullptr) {
            cache->previousPose = pose;
            cache->hasPreviousPose = true;
        }
        cache->hasPreviousSample = true;
        cache->lastTime = nextTime;

        player.time = nextTime;
        bool stateTransitioned = false;
        if (stateMachineActive) {
            const AnimationStateTransition* selected = nullptr;
            for (const std::uint64_t marker : firedMarkers) {
                selected = findStateTransition(*machine, player.clipIndex,
                                               AnimationStateTrigger::Marker, marker);
                if (selected != nullptr) {
                    break;
                }
            }
            if (selected == nullptr && reachedNewEnd && !clip->looping()) {
                selected =
                    findStateTransition(*machine, player.clipIndex, AnimationStateTrigger::End, 0);
            }
            if (selected != nullptr) {
                if (selected->to < 0 ||
                    static_cast<std::size_t>(selected->to) >= player.clips.size()) {
                    ++impl_->stats.failed;
                    noteError(&firstError, "animation state transition target is out of range");
                } else {
                    const std::int32_t target = selected->to;
                    machine->state = target;
                    player.clipIndex = target;
                    player.time = 0.0f;
                    player.playing = true;
                    player.fadeDuration = selected->fadeDuration;
                    player.fadeMode = selected->fadeMode;
                    player.fadeCurve = selected->fadeCurve;
                    stateTransitioned = true;
                    ++impl_->stats.stateTransitions;
                    if (player.clips[static_cast<std::size_t>(target)] == guid) {
                        cache->hasPreviousPose = false;
                        cache->hasPreviousSample = false;
                        cache->activeClip = guid;
                    }
                }
            }
        }
        bool sequenceAdvanced = false;
        if (!stateMachineActive && reachedNewEnd && !clip->looping() &&
            player.sequenceMode != AnimationSequenceMode::Single) {
            const std::size_t index = static_cast<std::size_t>(player.clipIndex);
            const bool hasNext = index + 1 < player.clips.size();
            const bool wrap = !hasNext && player.sequenceMode == AnimationSequenceMode::Loop;
            if (hasNext || wrap) {
                player.clipIndex = hasNext ? static_cast<std::int32_t>(index + 1) : 0;
                player.time = 0.0f;
                player.playing = true;
                sequenceAdvanced = true;
                ++impl_->stats.sequenceAdvances;
                if (player.clips[static_cast<std::size_t>(player.clipIndex)] == guid) {
                    cache->hasPreviousPose = false;
                    cache->hasPreviousSample = false;
                    cache->activeClip = guid;
                }
            }
        }
        if (finished && !sequenceAdvanced && !stateTransitioned) {
            player.playing = false;
        }
        ++impl_->stats.sampled;
        if (binding != nullptr) {
            impl_->stats.bonesWritten += pose.locals.size();
        }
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
