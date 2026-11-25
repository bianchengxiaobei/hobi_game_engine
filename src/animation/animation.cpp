#include <hbn/animation/animation.hpp>

#include <exception>
#include <utility>

#if defined(HBN_HAS_ANIM)
#include <anim/clip/Clip.h>
#include <anim/clip/ClipIO.h>
#include <anim/core/Hash.h>
#include <anim/skeleton/Pose.h>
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

} // namespace

bool Skeleton::validate(std::string* error) const {
    if (bones.empty()) {
        return fail(error, "animation skeleton has no bones");
    }
    for (std::size_t index = 0; index < bones.size(); ++index) {
        const Bone& bone = bones[index];
        if (bone.parent < -1) {
            return fail(error, "animation bone has an invalid parent index");
        }
        if (bone.parent >= 0 && static_cast<std::size_t>(bone.parent) >= index) {
            return fail(error, "animation bones are not in topological order");
        }
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool Pose::matches(const Skeleton& skeleton) const noexcept {
    return locals.size() == skeleton.bones.size();
}

struct AnimationClip::Impl {
#if defined(HBN_HAS_ANIM)
    std::unique_ptr<anim::Clip> clip;
#endif
};

AnimationClip::AnimationClip() : impl_(std::make_unique<Impl>()) {}

AnimationClip::AnimationClip(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

AnimationClip::~AnimationClip() = default;

AnimationClip::AnimationClip(AnimationClip&&) noexcept = default;

AnimationClip& AnimationClip::operator=(AnimationClip&&) noexcept = default;

std::unique_ptr<AnimationClip> AnimationClip::decode(const std::span<const std::byte> bytes,
                                                     std::string* error) {
#if !defined(HBN_HAS_ANIM)
    (void)bytes;
    fail(error, "animation runtime is unavailable");
    return nullptr;
#else
    if (bytes.empty()) {
        fail(error, "animation clip data is empty");
        return nullptr;
    }
    if (error != nullptr) {
        error->clear();
    }

    try {
        std::unique_ptr<anim::Clip> decoded =
            anim::decodeClip(anim::Span<const std::uint8_t>(
                                 reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()),
                             error);
        if (!decoded) {
            if (error != nullptr && error->empty()) {
                *error = "animation clip decode failed";
            }
            return nullptr;
        }
        auto impl = std::make_unique<Impl>();
        impl->clip = std::move(decoded);
        return std::unique_ptr<AnimationClip>(new AnimationClip(std::move(impl)));
    } catch (const std::exception& exception) {
        fail(error, exception.what());
        return nullptr;
    }
#endif
}

bool AnimationClip::valid() const noexcept {
#if !defined(HBN_HAS_ANIM)
    return false;
#else
    return impl_ != nullptr && impl_->clip != nullptr;
#endif
}

float AnimationClip::duration() const noexcept {
#if !defined(HBN_HAS_ANIM)
    return 0.0f;
#else
    return valid() ? impl_->clip->length : 0.0f;
#endif
}

bool AnimationClip::looping() const noexcept {
#if !defined(HBN_HAS_ANIM)
    return false;
#else
    return valid() && impl_->clip->looping;
#endif
}

bool AnimationClip::sample(const Skeleton& skeleton, const float time, Pose& pose,
                           std::string* error) const {
#if !defined(HBN_HAS_ANIM)
    (void)skeleton;
    (void)time;
    (void)pose;
    fail(error, "animation runtime is unavailable");
    return false;
#else
    if (!valid()) {
        return fail(error, "animation clip is not decoded");
    }
    if (!skeleton.validate(error)) {
        return false;
    }
    if (impl_->clip->type != anim::ClipType::BoneLocal) {
        return fail(error, "humanoid animation clips are not supported yet");
    }

    try {
        anim::Skeleton target;
        target.reserve(skeleton.bones.size());
        for (std::size_t index = 0; index < skeleton.bones.size(); ++index) {
            const Bone& source = skeleton.bones[index];
            std::string name = source.name.empty() ? "bone" + std::to_string(index) : source.name;
            anim::StringId id = anim::hashString(name);
            if (target.find(id) >= 0) {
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
                anim::Quat(source.rotation.w, source.rotation.x, source.rotation.y,
                           source.rotation.z),
                anim::Vec3(source.scale.x, source.scale.y, source.scale.z));
            if (target.addBone(id, source.parent, rest, inverseBind) < 0) {
                return fail(error, "failed to build the animation skeleton");
            }
        }

        anim::Pose sampled;
        sampled.resizeLike(target);
        anim::sampleClip(*impl_->clip, time, target, nullptr, sampled);
        pose.locals.resize(sampled.local.size());
        for (std::size_t index = 0; index < sampled.local.size(); ++index) {
            const anim::Transform& source = sampled.local[index];
            Pose::Local& destination = pose.locals[index];
            destination.translation =
                Vec3{source.translation.x, source.translation.y, source.translation.z};
            destination.rotation =
                Quat{source.rotation.x, source.rotation.y, source.rotation.z, source.rotation.w};
            destination.scale = Vec3{source.scale.x, source.scale.y, source.scale.z};
        }
    } catch (const std::exception& exception) {
        return fail(error, exception.what());
    }

    if (error != nullptr) {
        error->clear();
    }
    return true;
#endif
}

} // namespace hbn::animation
