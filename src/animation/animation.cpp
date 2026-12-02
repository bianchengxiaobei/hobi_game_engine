#include <hbn/animation/abh_format.hpp>
#include <hbn/animation/animation.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <utility>
#include <vector>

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

#if defined(HBN_HAS_ANIM)
std::size_t curveMemoryBytes(const anim::Curve& curve) {
    return sizeof(anim::Curve) + curve.keys.capacity() * sizeof(anim::Keyframe);
}

std::size_t clipMemoryBytes(const anim::Clip& clip) {
    std::size_t bytes = sizeof(anim::Clip);
    bytes += clip.markers.capacity() * sizeof(anim::EventMarker);
    bytes += clip.properties.capacity() * sizeof(anim::PropertyChannel);
    for (const anim::PropertyChannel& property : clip.properties) {
        bytes += curveMemoryBytes(property.curve);
    }
    if (clip.type == anim::ClipType::BoneLocal) {
        const auto& bone = static_cast<const anim::BoneLocalClip&>(clip);
        bytes += bone.channels.capacity() * sizeof(anim::BoneChannel);
        for (const anim::BoneChannel& channel : bone.channels) {
            for (const anim::Curve& curve : channel.position) {
                bytes += curveMemoryBytes(curve);
            }
            for (const anim::Curve& curve : channel.rotation) {
                bytes += curveMemoryBytes(curve);
            }
            for (const anim::Curve& curve : channel.scale) {
                bytes += curveMemoryBytes(curve);
            }
        }
    } else if (clip.type == anim::ClipType::HumanoidMuscle) {
        const auto& humanoid = static_cast<const anim::HumanoidClip&>(clip);
        bytes += humanoid.muscles.capacity() * sizeof(anim::Curve);
        for (const anim::Curve& curve : humanoid.muscles) {
            bytes += curveMemoryBytes(curve);
        }
        for (const anim::Curve& curve : humanoid.rootT) {
            bytes += curveMemoryBytes(curve);
        }
        for (const anim::Curve& curve : humanoid.rootQ) {
            bytes += curveMemoryBytes(curve);
        }
        for (const anim::Curve& curve : humanoid.leftFootT) {
            bytes += curveMemoryBytes(curve);
        }
        for (const anim::Curve& curve : humanoid.rightFootT) {
            bytes += curveMemoryBytes(curve);
        }
        for (const anim::Curve& curve : humanoid.leftFootQ) {
            bytes += curveMemoryBytes(curve);
        }
        for (const anim::Curve& curve : humanoid.rightFootQ) {
            bytes += curveMemoryBytes(curve);
        }
        for (const anim::Curve& curve : humanoid.leftHandT) {
            bytes += curveMemoryBytes(curve);
        }
        for (const anim::Curve& curve : humanoid.rightHandT) {
            bytes += curveMemoryBytes(curve);
        }
        for (const anim::Curve& curve : humanoid.leftHandQ) {
            bytes += curveMemoryBytes(curve);
        }
        for (const anim::Curve& curve : humanoid.rightHandQ) {
            bytes += curveMemoryBytes(curve);
        }
    }
    return bytes;
}
#endif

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

Vec3 rotateVec(const Quat& rotation, const Vec3& value) {
    const Vec3 q{rotation.x, rotation.y, rotation.z};
    const Vec3 t{
        2.0f * (q.y * value.z - q.z * value.y),
        2.0f * (q.z * value.x - q.x * value.z),
        2.0f * (q.x * value.y - q.y * value.x),
    };
    return Vec3{
        value.x + rotation.w * t.x + q.y * t.z - q.z * t.y,
        value.y + rotation.w * t.y + q.z * t.x - q.x * t.z,
        value.z + rotation.w * t.z + q.x * t.y - q.y * t.x,
    };
}

struct WorldTransform {
    Vec3 translation{};
    Quat rotation{};
    Vec3 scale{1.0f, 1.0f, 1.0f};
};

WorldTransform compose(const WorldTransform& parent, const Pose::Local& local) {
    const Vec3 scaledTranslation{
        parent.scale.x * local.translation.x,
        parent.scale.y * local.translation.y,
        parent.scale.z * local.translation.z,
    };
    const Vec3 rotated = rotateVec(parent.rotation, scaledTranslation);
    WorldTransform result;
    result.translation = Vec3{parent.translation.x + rotated.x, parent.translation.y + rotated.y,
                              parent.translation.z + rotated.z};
    result.rotation = normalizeQuat(multiplyQuat(parent.rotation, local.rotation));
    result.scale = Vec3{parent.scale.x * local.scale.x, parent.scale.y * local.scale.y,
                        parent.scale.z * local.scale.z};
    return result;
}

bool rootWorldTransform(const Skeleton& skeleton, const Pose& pose, std::int32_t rootBone,
                        WorldTransform& result, std::string* error) {
    if (!skeleton.validate(error)) {
        return false;
    }
    if (!pose.matches(skeleton)) {
        return fail(error, "animation pose does not match the skeleton");
    }
    if (rootBone < 0) {
        for (std::size_t index = 0; index < skeleton.bones.size(); ++index) {
            if (skeleton.bones[index].parent < 0) {
                rootBone = static_cast<std::int32_t>(index);
                break;
            }
        }
    }
    if (rootBone < 0 || static_cast<std::size_t>(rootBone) >= skeleton.bones.size()) {
        return fail(error, "animation skeleton has no root bone");
    }

    std::vector<std::int32_t> chain;
    for (std::int32_t index = rootBone; index >= 0;
         index = skeleton.bones[static_cast<std::size_t>(index)].parent) {
        chain.push_back(index);
    }
    std::reverse(chain.begin(), chain.end());
    result = WorldTransform{};
    result.rotation = Quat::identity();
    for (const std::int32_t index : chain) {
        result = compose(result, pose.locals[static_cast<std::size_t>(index)]);
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace

bool extractRootMotion(const Skeleton& skeleton, const Pose& previous, const Pose& current,
                       RootMotionDelta& delta, const std::int32_t rootBone, std::string* error) {
    WorldTransform previousWorld;
    WorldTransform currentWorld;
    if (!rootWorldTransform(skeleton, previous, rootBone, previousWorld, error) ||
        !rootWorldTransform(skeleton, current, rootBone, currentWorld, error)) {
        delta = {};
        return false;
    }

    delta.translation = Vec3{currentWorld.translation.x - previousWorld.translation.x,
                             currentWorld.translation.y - previousWorld.translation.y,
                             currentWorld.translation.z - previousWorld.translation.z};
    const Quat inversePrevious{previousWorld.rotation.x * -1.0f, previousWorld.rotation.y * -1.0f,
                               previousWorld.rotation.z * -1.0f, previousWorld.rotation.w};
    delta.rotation = normalizeQuat(multiplyQuat(currentWorld.rotation, inversePrevious));
    const float positionSquared = delta.translation.x * delta.translation.x +
                                  delta.translation.y * delta.translation.y +
                                  delta.translation.z * delta.translation.z;
    delta.hasMotion = positionSquared > 1.0e-12f || std::abs(delta.rotation.w) < 1.0f - 1.0e-6f;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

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
    std::vector<Event> events;
    std::vector<PropertyChannel> properties;
    std::size_t memoryBytes = 0;
#if defined(HBN_HAS_ANIM)
    std::unique_ptr<anim::Clip> clip;
#endif
};

struct AnimationClip::Sampler::Impl {
    const AnimationClip* owner = nullptr;
#if defined(HBN_HAS_ANIM)
    anim::Skeleton skeleton;
    anim::Pose sampled;
#endif
};

AnimationClip::Sampler::Sampler(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

AnimationClip::Sampler::~Sampler() = default;

AnimationClip::Sampler::Sampler(Sampler&&) noexcept = default;

AnimationClip::Sampler& AnimationClip::Sampler::operator=(Sampler&&) noexcept = default;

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
        std::span<const std::byte> payload = bytes;
        std::vector<std::byte> assembledPayload;
        if (abh::hasMagic(bytes)) {
            abh::Header header;
            std::string headerError;
            if (!abh::decodeHeader(bytes, header, headerError)) {
                fail(error, headerError);
                return nullptr;
            }
            if (header.payloadBytes > static_cast<std::uint64_t>(bytes.size() - abh::kHeaderSize)) {
                fail(error, "compressed animation payload is truncated");
                return nullptr;
            }
            if ((header.flags & ~abh::kFlagChunkedPayload) != 0) {
                fail(error, "unsupported animation compression flags");
                return nullptr;
            }
            payload =
                bytes.subspan(abh::kHeaderSize, static_cast<std::size_t>(header.payloadBytes));
            if (abh::hashBytes(payload) != header.payloadHash) {
                fail(error, "compressed animation payload hash mismatch");
                return nullptr;
            }
            if ((header.flags & abh::kFlagChunkedPayload) != 0) {
                std::string chunkError;
                std::vector<std::byte> assembled = abh::assembleChunkedPayload(payload, chunkError);
                if (assembled.empty()) {
                    if (chunkError.empty()) {
                        chunkError = "compressed animation chunk table is invalid";
                    }
                    fail(error, chunkError);
                    return nullptr;
                }
                assembledPayload = std::move(assembled);
                payload = assembledPayload;
            }
        }
        std::unique_ptr<anim::Clip> decoded = anim::decodeClip(
            anim::Span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(payload.data()),
                                           payload.size()),
            error);
        if (!decoded) {
            if (error != nullptr && error->empty()) {
                *error = "animation clip decode failed";
            }
            return nullptr;
        }
        auto impl = std::make_unique<Impl>();
        impl->events.reserve(decoded->markers.size());
        for (const anim::EventMarker& marker : decoded->markers) {
            if (std::isfinite(marker.normalizedTime)) {
                impl->events.push_back(Event{marker.normalizedTime, marker.name});
            }
        }
        impl->properties.reserve(decoded->properties.size());
        for (const anim::PropertyChannel& property : decoded->properties) {
            impl->properties.push_back(PropertyChannel{property.path, property.attribute});
        }
        impl->memoryBytes = clipMemoryBytes(*decoded);
        impl->clip = std::move(decoded);
        return std::unique_ptr<AnimationClip>(new AnimationClip(std::move(impl)));
    } catch (const std::exception& exception) {
        fail(error, exception.what());
        return nullptr;
    }
#endif
}

std::future<AnimationClip::DecodeResult> AnimationClip::decodeAsync(std::vector<std::byte> bytes) {
    return std::async(std::launch::async, [bytes = std::move(bytes)]() mutable -> DecodeResult {
        DecodeResult result;
        const auto start = std::chrono::steady_clock::now();
        result.clip = decode(bytes, &result.error);
        result.decodeMs =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                .count();
        return result;
    });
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

std::span<const Event> AnimationClip::events() const noexcept {
    if (impl_ == nullptr) {
        return {};
    }
    return std::span<const Event>(impl_->events);
}

std::span<const PropertyChannel> AnimationClip::properties() const noexcept {
    if (impl_ == nullptr) {
        return {};
    }
    return std::span<const PropertyChannel>(impl_->properties);
}

std::size_t AnimationClip::memoryBytes() const noexcept {
    return impl_ != nullptr ? impl_->memoryBytes : 0;
}

std::unique_ptr<AnimationClip::Sampler> AnimationClip::makeSampler(const Skeleton& skeleton,
                                                                   std::string* error) const {
#if !defined(HBN_HAS_ANIM)
    (void)skeleton;
    fail(error, "animation runtime is unavailable");
    return nullptr;
#else
    if (!valid()) {
        fail(error, "animation clip is not decoded");
        return nullptr;
    }
    if (!skeleton.validate(error)) {
        return nullptr;
    }
    if (impl_->clip->type != anim::ClipType::BoneLocal) {
        fail(error, "humanoid animation clips are not supported yet");
        return nullptr;
    }

    try {
        auto state = std::make_unique<Sampler::Impl>();
        state->owner = this;
        state->skeleton.reserve(skeleton.bones.size());
        for (std::size_t index = 0; index < skeleton.bones.size(); ++index) {
            const Bone& source = skeleton.bones[index];
            std::string name = source.name.empty() ? "bone" + std::to_string(index) : source.name;
            anim::StringId id = anim::hashString(name);
            if (state->skeleton.find(id) >= 0) {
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
            if (state->skeleton.addBone(id, source.parent, rest, inverseBind) < 0) {
                fail(error, "failed to build the animation skeleton");
                return nullptr;
            }
        }
        state->sampled.resizeLike(state->skeleton);
        if (error != nullptr) {
            error->clear();
        }
        return std::unique_ptr<Sampler>(new Sampler(std::move(state)));
    } catch (const std::exception& exception) {
        fail(error, exception.what());
        return nullptr;
    }
#endif
}

bool AnimationClip::sample(Sampler& sampler, const float time, Pose& pose,
                           std::string* error) const {
#if !defined(HBN_HAS_ANIM)
    (void)sampler;
    (void)time;
    (void)pose;
    fail(error, "animation runtime is unavailable");
    return false;
#else
    if (!valid()) {
        return fail(error, "animation clip is not decoded");
    }
    if (sampler.impl_ == nullptr || sampler.impl_->owner != this) {
        return fail(error, "animation sampler does not belong to this clip");
    }
    if (impl_->clip->type != anim::ClipType::BoneLocal) {
        return fail(error, "humanoid animation clips are not supported yet");
    }

    try {
        anim::sampleClip(*impl_->clip, time, sampler.impl_->skeleton, nullptr,
                         sampler.impl_->sampled);
        const anim::Pose& sampled = sampler.impl_->sampled;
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

bool AnimationClip::sample(const Skeleton& skeleton, const float time, Pose& pose,
                           std::string* error) const {
    std::unique_ptr<Sampler> sampler = makeSampler(skeleton, error);
    if (sampler == nullptr) {
        return false;
    }
    return sample(*sampler, time, pose, error);
}

bool AnimationClip::sampleProperty(const std::size_t index, const float time, float& value,
                                   std::string* error) const {
#if !defined(HBN_HAS_ANIM)
    (void)index;
    (void)time;
    (void)value;
    fail(error, "animation runtime is unavailable");
    return false;
#else
    if (!valid()) {
        return fail(error, "animation clip is not decoded");
    }
    if (index >= impl_->clip->properties.size()) {
        return fail(error, "animation property channel index is out of range");
    }
    if (!std::isfinite(time)) {
        return fail(error, "animation property sample time is not finite");
    }

    try {
        const anim::Curve& curve = impl_->clip->properties[index].curve;
        value = curve.keys.empty() ? 0.0f : curve.evaluate(time);
    } catch (const std::exception& exception) {
        return fail(error, exception.what());
    }
    if (!std::isfinite(value)) {
        return fail(error, "animation property sample is not finite");
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
#endif
}

} // namespace hbn::animation
