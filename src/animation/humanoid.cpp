#include <hbn/animation/animation.hpp>
#include <hbn/animation/authoring.hpp>
#include <hbn/animation/humanoid.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <exception>
#include <limits>
#include <string>
#include <unordered_set>
#include <utility>

#if defined(HBN_HAS_ANIM)
#include <anim/avatar/HumanBone.h>
#include <anim/avatar/HumanoidAvatar.h>
#include <anim/avatar/MuscleTable.h>
#include <anim/skeleton/Skeleton.h>
#endif

namespace hbn::animation {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

#if defined(HBN_HAS_ANIM)
std::int32_t findBone(const Skeleton& skeleton, const std::string& name) {
    for (std::size_t index = 0; index < skeleton.bones.size(); ++index) {
        if (skeleton.bones[index].name == name) {
            return static_cast<std::int32_t>(index);
        }
    }
    return -1;
}

bool toAnimSkeleton(const Skeleton& skeleton, anim::Skeleton& out, std::string* error) {
    out = anim::Skeleton();
    for (std::size_t index = 0; index < skeleton.bones.size(); ++index) {
        const Bone& source = skeleton.bones[index];
        std::string name = source.name.empty() ? "bone" + std::to_string(index) : source.name;
        anim::StringId id = anim::hashString(name);
        if (out.find(id) >= 0) {
            name += "#" + std::to_string(index);
            id = anim::hashString(name);
        }
        anim::Mat4 inverseBind(1.0f);
        for (std::size_t element = 0; element < source.inverseBind.values.size(); ++element) {
            inverseBind[static_cast<int>(element / 4u)][static_cast<int>(element % 4u)] =
                source.inverseBind.values[element];
        }
        const anim::Transform rest(
            anim::Vec3(source.translation.x, source.translation.y, source.translation.z),
            anim::Quat(source.rotation.w, source.rotation.x, source.rotation.y, source.rotation.z),
            anim::Vec3(source.scale.x, source.scale.y, source.scale.z));
        if (out.addBone(id, source.parent, rest, inverseBind) < 0) {
            if (error != nullptr) {
                *error = "failed to build the humanoid avatar skeleton";
            }
            return false;
        }
    }
    return true;
}
#endif

} // namespace

struct HumanoidAvatar::Impl {
#if defined(HBN_HAS_ANIM)
    anim::HumanoidAvatar avatar;
#endif
};

HumanoidAvatar::HumanoidAvatar() = default;

HumanoidAvatar::HumanoidAvatar(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

HumanoidAvatar::~HumanoidAvatar() = default;

HumanoidAvatar::HumanoidAvatar(HumanoidAvatar&&) noexcept = default;

HumanoidAvatar& HumanoidAvatar::operator=(HumanoidAvatar&&) noexcept = default;

bool HumanoidAvatar::valid() const noexcept {
#if defined(HBN_HAS_ANIM)
    return impl_ != nullptr && impl_->avatar.hasBone(anim::HumanBone::Hips);
#else
    return false;
#endif
}

const void* HumanoidAvatar::native() const noexcept {
#if defined(HBN_HAS_ANIM)
    return impl_ != nullptr ? &impl_->avatar : nullptr;
#else
    return nullptr;
#endif
}

bool buildHumanoidAvatar(const Skeleton& skeleton, const HumanoidAvatarDesc& desc,
                         HumanoidAvatar& out, std::string* error) {
#if !defined(HBN_HAS_ANIM)
    (void)skeleton;
    (void)desc;
    (void)out;
    return fail(error, "animation runtime is unavailable");
#else
    if (!skeleton.validate(error)) {
        return false;
    }
    if (desc.version != 1) {
        return fail(error, "humanoid avatar version must be 1");
    }
    if (desc.bones.empty()) {
        return fail(error, "humanoid avatar has no bone mappings");
    }
    std::array<std::int32_t, anim::kHumanBoneCount> boneMap;
    boneMap.fill(-1);
    std::unordered_set<int> roles;
    for (const HumanoidAvatarBinding& binding : desc.bones) {
        if (binding.role.empty() || binding.bone.empty()) {
            return fail(error, "humanoid avatar binding role and bone must be non-empty");
        }
        const anim::HumanBone role = anim::humanBoneFromName(binding.role);
        if (role == anim::HumanBone::Count) {
            return fail(error, "unknown humanoid avatar role '" + binding.role + "'");
        }
        const int roleIndex = anim::humanBoneIndex(role);
        if (!roles.insert(roleIndex).second) {
            return fail(error, "duplicate humanoid avatar role '" + binding.role + "'");
        }
        const std::int32_t boneIndex = findBone(skeleton, binding.bone);
        if (boneIndex < 0) {
            return fail(error, "humanoid avatar bone '" + binding.bone + "' was not found");
        }
        boneMap[static_cast<std::size_t>(roleIndex)] = boneIndex;
    }
    if (boneMap[static_cast<std::size_t>(anim::humanBoneIndex(anim::HumanBone::Hips))] < 0) {
        return fail(error, "humanoid avatar must map the Hips role");
    }

    try {
        anim::Skeleton nativeSkeleton;
        if (!toAnimSkeleton(skeleton, nativeSkeleton, error)) {
            return false;
        }
        auto impl = std::make_unique<HumanoidAvatar::Impl>();
        impl->avatar = anim::createHumanoidAvatar(nativeSkeleton, boneMap, desc.hipsHeight);
        out = HumanoidAvatar(std::move(impl));
        if (error != nullptr) {
            error->clear();
        }
        return true;
    } catch (const std::exception& exception) {
        return fail(error, exception.what());
    }
#endif
}

bool bakeHumanoidClip(const AnimationClip& clip, const HumanoidAvatar& avatar,
                      const Skeleton& skeleton, const float sampleRate, AuthoringClip& out,
                      std::string* error) {
    if (!std::isfinite(sampleRate) || sampleRate <= 0.0f || sampleRate > 240.0f) {
        return fail(error, "humanoid bake sample rate must be in (0, 240]");
    }
    if (!avatar.valid()) {
        return fail(error, "humanoid bake requires a valid avatar");
    }
    if (!clip.valid()) {
        return fail(error, "humanoid bake requires a decoded clip");
    }
    const float duration = clip.duration();
    if (!std::isfinite(duration) || duration < 0.0f) {
        return fail(error, "humanoid clip duration must be finite and non-negative");
    }
    const double frameCount = std::ceil(static_cast<double>(duration) * sampleRate);
    if (frameCount > 1.0e6) {
        return fail(error, "humanoid bake would generate too many frames");
    }

    std::string sampleError;
    std::unique_ptr<AnimationClip::Sampler> sampler =
        clip.makeSampler(skeleton, &avatar, &sampleError);
    if (sampler == nullptr) {
        return fail(error, sampleError.empty() ? "humanoid bake could not create a sampler"
                                               : sampleError);
    }

    AuthoringClip result;
    result.humanoid = false;
    result.length = duration;
    result.looping = clip.looping();
    result.averageSpeed = 1.0f;
    result.bones.resize(skeleton.bones.size());
    for (std::size_t index = 0; index < result.bones.size(); ++index) {
        AuthoringBoneChannel& bone = result.bones[index];
        bone.boneIndex = static_cast<std::int32_t>(index);
        bone.hasPosition = true;
        bone.hasRotation = true;
        bone.hasScale = true;
        for (AuthoringCurve& curve : bone.position) {
            curve.preWrap = result.looping ? AuthoringWrapMode::Loop
                                           : AuthoringWrapMode::ClampForever;
            curve.postWrap = curve.preWrap;
        }
        for (AuthoringCurve& curve : bone.rotation) {
            curve.preWrap = result.looping ? AuthoringWrapMode::Loop
                                           : AuthoringWrapMode::ClampForever;
            curve.postWrap = curve.preWrap;
        }
        for (AuthoringCurve& curve : bone.scale) {
            curve.preWrap = result.looping ? AuthoringWrapMode::Loop
                                           : AuthoringWrapMode::ClampForever;
            curve.postWrap = curve.preWrap;
        }
    }

    const std::size_t frameTotal = static_cast<std::size_t>(frameCount);
    for (std::size_t frame = 0; frame <= frameTotal; ++frame) {
        const float time = frameTotal == 0
                               ? 0.0f
                               : std::min(static_cast<float>(static_cast<double>(frame) / sampleRate),
                                          duration);
        Pose pose;
        if (!clip.sample(*sampler, time, pose, &sampleError)) {
            return fail(error, sampleError.empty() ? "humanoid bake sample failed" : sampleError);
        }
        if (!pose.matches(skeleton)) {
            return fail(error, "humanoid bake pose does not match the skeleton");
        }
        for (std::size_t index = 0; index < result.bones.size(); ++index) {
            AuthoringBoneChannel& bone = result.bones[index];
            const Pose::Local& local = pose.locals[index];
            const float values[3] = {local.translation.x, local.translation.y, local.translation.z};
            const float rotation[4] = {local.rotation.x, local.rotation.y, local.rotation.z,
                                       local.rotation.w};
            const float scale[3] = {local.scale.x, local.scale.y, local.scale.z};
            for (std::size_t axis = 0; axis < 3; ++axis) {
                AuthoringKeyframe key;
                key.time = time;
                key.value = values[axis];
                bone.position[axis].keys.push_back(key);
                key.value = scale[axis];
                bone.scale[axis].keys.push_back(key);
            }
            for (std::size_t axis = 0; axis < 4; ++axis) {
                AuthoringKeyframe key;
                key.time = time;
                key.value = rotation[axis];
                bone.rotation[axis].keys.push_back(key);
            }
        }
    }

    result.properties.reserve(clip.properties().size());
    for (std::size_t index = 0; index < clip.properties().size(); ++index) {
        AuthoringPropertyChannel channel;
        channel.path = clip.properties()[index].path;
        channel.attribute = clip.properties()[index].attribute;
        channel.curve.preWrap = result.looping ? AuthoringWrapMode::Loop
                                               : AuthoringWrapMode::ClampForever;
        channel.curve.postWrap = channel.curve.preWrap;
        for (std::size_t frame = 0; frame <= frameTotal; ++frame) {
            const float time = frameTotal == 0
                                   ? 0.0f
                                   : std::min(static_cast<float>(
                                                  static_cast<double>(frame) / sampleRate),
                                              duration);
            float value = 0.0f;
            if (!clip.sampleProperty(index, time, value, &sampleError)) {
                return fail(error, sampleError.empty() ? "humanoid bake property sample failed"
                                                       : sampleError);
            }
            AuthoringKeyframe key;
            key.time = time;
            key.value = value;
            channel.curve.keys.push_back(key);
        }
        result.properties.push_back(std::move(channel));
    }

    result.events.reserve(clip.events().size());
    for (const Event& event : clip.events()) {
        result.events.push_back(AuthoringEvent{event.normalizedTime, event.name});
    }

    out = std::move(result);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace hbn::animation
