#include <hbn/animation/abh_format.hpp>
#include <hbn/animation/animation.hpp>
#include <hbn/animation/authoring.hpp>
#include <hbn/animation/humanoid.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <utility>
#include <vector>

#if defined(HBN_HAS_ANIM)
#include <anim/avatar/MuscleTable.h>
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
    const anim::HumanoidAvatar* avatar = nullptr;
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
    return makeSampler(skeleton, nullptr, error);
}

std::unique_ptr<AnimationClip::Sampler> AnimationClip::makeSampler(
    const Skeleton& skeleton, const HumanoidAvatar* avatar, std::string* error) const {
#if !defined(HBN_HAS_ANIM)
    (void)skeleton;
    (void)avatar;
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
    if (impl_->clip->type == anim::ClipType::HumanoidMuscle &&
        (avatar == nullptr || !avatar->valid())) {
        fail(error, "humanoid animation clips require a valid HumanoidAvatar");
        return nullptr;
    }

    try {
        auto state = std::make_unique<Sampler::Impl>();
        state->owner = this;
        if (impl_->clip->type == anim::ClipType::HumanoidMuscle) {
            state->avatar = static_cast<const anim::HumanoidAvatar*>(avatar->native());
        }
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
    if (impl_->clip->type == anim::ClipType::HumanoidMuscle &&
        sampler.impl_->avatar == nullptr) {
        return fail(error, "humanoid animation clips require a valid HumanoidAvatar");
    }

    try {
        anim::sampleClip(*impl_->clip, time, sampler.impl_->skeleton, sampler.impl_->avatar,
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

bool AnimationClip::sample(const Skeleton& skeleton, const HumanoidAvatar& avatar,
                           const float time, Pose& pose, std::string* error) const {
    std::unique_ptr<Sampler> sampler = makeSampler(skeleton, &avatar, error);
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


#if defined(HBN_HAS_ANIM)
namespace {

AuthoringWrapMode authoringWrapMode(const anim::WrapMode mode) {
    switch (mode) {
    case anim::WrapMode::Default:
        return AuthoringWrapMode::Default;
    case anim::WrapMode::Once:
        return AuthoringWrapMode::Once;
    case anim::WrapMode::Loop:
        return AuthoringWrapMode::Loop;
    case anim::WrapMode::PingPong:
        return AuthoringWrapMode::PingPong;
    case anim::WrapMode::ClampForever:
        return AuthoringWrapMode::ClampForever;
    }
    return AuthoringWrapMode::ClampForever;
}

anim::WrapMode animWrapMode(const AuthoringWrapMode mode) {
    switch (mode) {
    case AuthoringWrapMode::Default:
        return anim::WrapMode::Default;
    case AuthoringWrapMode::Once:
        return anim::WrapMode::Once;
    case AuthoringWrapMode::Loop:
        return anim::WrapMode::Loop;
    case AuthoringWrapMode::PingPong:
        return anim::WrapMode::PingPong;
    case AuthoringWrapMode::ClampForever:
        return anim::WrapMode::ClampForever;
    }
    return anim::WrapMode::ClampForever;
}

AuthoringCurve authoringCurve(const anim::Curve& curve) {
    AuthoringCurve out;
    out.preWrap = authoringWrapMode(curve.preWrap);
    out.postWrap = authoringWrapMode(curve.postWrap);
    out.keys.reserve(curve.keys.size());
    for (const anim::Keyframe& key : curve.keys) {
        AuthoringKeyframe converted;
        converted.time = key.time;
        converted.value = key.value;
        converted.inSlope = key.inSlope;
        converted.outSlope = key.outSlope;
        converted.inWeight = key.inWeight;
        converted.outWeight = key.outWeight;
        converted.tangentMode = key.tangentMode;
        converted.weightedMode = key.weightedMode;
        converted.constant = key.constant;
        out.keys.push_back(converted);
    }
    return out;
}

anim::Curve animCurve(const AuthoringCurve& curve) {
    anim::Curve out;
    out.preWrap = animWrapMode(curve.preWrap);
    out.postWrap = animWrapMode(curve.postWrap);
    out.keys.reserve(curve.keys.size());
    for (const AuthoringKeyframe& key : curve.keys) {
        anim::Keyframe converted;
        converted.time = key.time;
        converted.value = key.value;
        converted.inSlope = key.inSlope;
        converted.outSlope = key.outSlope;
        converted.inWeight = key.inWeight;
        converted.outWeight = key.outWeight;
        converted.tangentMode = key.tangentMode;
        converted.weightedMode = key.weightedMode;
        converted.constant = key.constant;
        out.keys.push_back(converted);
    }
    return out;
}

std::size_t animCurveKeyCount(const anim::Curve& curve) { return curve.keys.size(); }

constexpr std::uint64_t kAuthoringMorphPath = 0x6d6f7270682e6862ull; // "hb.morph"

} // namespace
#endif

bool decodeAuthoringClip(std::span<const std::byte> bytes, AuthoringClip& out,
                         bool* wasCompressed, std::string* error) {
#if !defined(HBN_HAS_ANIM)
    (void)bytes;
    (void)out;
    if (wasCompressed != nullptr) {
        *wasCompressed = false;
    }
    return fail(error, "animation runtime is unavailable");
#else
    try {
        std::span<const std::byte> payload = bytes;
        bool compressed = false;
        std::vector<std::byte> assembled;
        if (bytes.size() >= 4 && static_cast<std::uint8_t>(bytes[0]) == 0x48u &&
            static_cast<std::uint8_t>(bytes[1]) == 0x42u &&
            static_cast<std::uint8_t>(bytes[2]) == 0x41u &&
            static_cast<std::uint8_t>(bytes[3]) == 0x48u) {
            compressed = true;
            abh::Header header;
            std::string headerError;
            if (!abh::decodeHeader(bytes, header, headerError)) {
                return fail(error, headerError);
            }
            if ((header.flags & ~abh::kFlagChunkedPayload) != 0) {
                return fail(error, "unsupported animation compression flags");
            }
            if (header.payloadBytes > static_cast<std::uint64_t>(bytes.size() - abh::kHeaderSize)) {
                return fail(error, "compressed animation payload is truncated");
            }
            payload =
                bytes.subspan(abh::kHeaderSize, static_cast<std::size_t>(header.payloadBytes));
            if (abh::hashBytes(payload) != header.payloadHash) {
                return fail(error, "compressed animation payload hash mismatch");
            }
            if ((header.flags & abh::kFlagChunkedPayload) != 0) {
                std::string chunkError;
                assembled = abh::assembleChunkedPayload(payload, chunkError);
                if (assembled.empty()) {
                    return fail(error, chunkError.empty()
                                           ? "compressed animation chunk table is invalid"
                                           : chunkError);
                }
                payload = assembled;
            }
        }

        std::string decodeError;
        std::unique_ptr<anim::Clip> clip = anim::decodeClip(
            anim::Span<const std::uint8_t>(
                reinterpret_cast<const std::uint8_t*>(payload.data()), payload.size()),
            &decodeError);
        if (clip == nullptr) {
            return fail(error, decodeError.empty() ? "animation clip decode failed" : decodeError);
        }
        AuthoringClip result;
        result.length = clip->length;
        result.looping = clip->looping;
        result.averageSpeed = clip->averageSpeed;
        if (clip->type == anim::ClipType::BoneLocal) {
            result.humanoid = false;
            const auto& boneClip = static_cast<const anim::BoneLocalClip&>(*clip);
            result.bones.reserve(boneClip.channels.size());
            for (const anim::BoneChannel& channel : boneClip.channels) {
                AuthoringBoneChannel bone;
                bone.boneIndex = channel.boneIndex;
                bone.hasPosition = channel.hasPosition != 0;
                bone.hasRotation = channel.hasRotation != 0;
                bone.hasScale = channel.hasScale != 0;
                for (std::size_t index = 0; index < 3; ++index) {
                    bone.position[index] = authoringCurve(channel.position[index]);
                    bone.scale[index] = authoringCurve(channel.scale[index]);
                }
                for (std::size_t index = 0; index < 4; ++index) {
                    bone.rotation[index] = authoringCurve(channel.rotation[index]);
                }
                result.bones.push_back(std::move(bone));
            }
        } else if (clip->type == anim::ClipType::HumanoidMuscle) {
            result.humanoid = true;
            const auto& humanoidClip = static_cast<const anim::HumanoidClip&>(*clip);
            result.humanoidData.muscles.reserve(humanoidClip.muscles.size());
            for (const anim::Curve& curve : humanoidClip.muscles) {
                result.humanoidData.muscles.push_back(authoringCurve(curve));
            }
            for (std::size_t index = 0; index < 3; ++index) {
                result.humanoidData.rootT[index] = authoringCurve(humanoidClip.rootT[index]);
                result.humanoidData.leftFootT[index] =
                    authoringCurve(humanoidClip.leftFootT[index]);
                result.humanoidData.rightFootT[index] =
                    authoringCurve(humanoidClip.rightFootT[index]);
                result.humanoidData.leftHandT[index] =
                    authoringCurve(humanoidClip.leftHandT[index]);
                result.humanoidData.rightHandT[index] =
                    authoringCurve(humanoidClip.rightHandT[index]);
            }
            for (std::size_t index = 0; index < 4; ++index) {
                result.humanoidData.rootQ[index] = authoringCurve(humanoidClip.rootQ[index]);
                result.humanoidData.leftFootQ[index] =
                    authoringCurve(humanoidClip.leftFootQ[index]);
                result.humanoidData.rightFootQ[index] =
                    authoringCurve(humanoidClip.rightFootQ[index]);
                result.humanoidData.leftHandQ[index] =
                    authoringCurve(humanoidClip.leftHandQ[index]);
                result.humanoidData.rightHandQ[index] =
                    authoringCurve(humanoidClip.rightHandQ[index]);
            }
            result.humanoidData.hasRootT = humanoidClip.hasRootT;
            result.humanoidData.hasRootQ = humanoidClip.hasRootQ;
            result.humanoidData.hasFootT = humanoidClip.hasFootT;
            result.humanoidData.hasFootQ = humanoidClip.hasFootQ;
            result.humanoidData.hasHandT = humanoidClip.hasHandT;
            result.humanoidData.hasHandQ = humanoidClip.hasHandQ;
        } else {
            return fail(error, "unsupported animation clip type for authoring");
        }
        result.properties.reserve(clip->properties.size());
        for (const anim::PropertyChannel& property : clip->properties) {
            if (property.path == kAuthoringMorphPath) {
                AuthoringMorphChannel morph;
                morph.morphIndex = static_cast<std::uint32_t>(property.attribute);
                morph.curve = authoringCurve(property.curve);
                result.morphs.push_back(std::move(morph));
            } else {
                AuthoringPropertyChannel converted;
                converted.path = property.path;
                converted.attribute = property.attribute;
                converted.curve = authoringCurve(property.curve);
                result.properties.push_back(std::move(converted));
            }
        }
        result.events.reserve(clip->markers.size());
        for (const anim::EventMarker& marker : clip->markers) {
            result.events.push_back(AuthoringEvent{marker.normalizedTime, marker.name});
        }
        out = std::move(result);
        if (wasCompressed != nullptr) {
            *wasCompressed = compressed;
        }
        if (error != nullptr) {
            error->clear();
        }
        return true;
    } catch (const std::exception& exception) {
        return fail(error, exception.what());
    }
#endif
}

bool encodeAuthoringClip(const AuthoringClip& clip, const bool compressed,
                         std::vector<std::byte>& out, std::string* error) {
#if !defined(HBN_HAS_ANIM)
    (void)clip;
    (void)compressed;
    (void)out;
    return fail(error, "animation runtime is unavailable");
#else
    if (!std::isfinite(clip.length) || clip.length < 0.0f) {
        return fail(error, "authoring clip length must be finite and non-negative");
    }
    try {
        anim::BoneLocalClip boneSource;
        anim::HumanoidClip humanoidSource;
        anim::Clip* source = nullptr;
        if (clip.humanoid) {
            humanoidSource.length = clip.length;
            humanoidSource.looping = clip.looping;
            humanoidSource.averageSpeed = clip.averageSpeed;
            if (clip.humanoidData.muscles.size() > static_cast<std::size_t>(anim::kMuscleCount)) {
                return fail(error, "authoring humanoid clip has too many muscle curves");
            }
            humanoidSource.muscles.resize(static_cast<std::size_t>(anim::kMuscleCount));
            for (std::size_t index = 0; index < clip.humanoidData.muscles.size(); ++index) {
                humanoidSource.muscles[index] = animCurve(clip.humanoidData.muscles[index]);
            }
            for (std::size_t index = 0; index < 3; ++index) {
                humanoidSource.rootT[index] = animCurve(clip.humanoidData.rootT[index]);
                humanoidSource.leftFootT[index] =
                    animCurve(clip.humanoidData.leftFootT[index]);
                humanoidSource.rightFootT[index] =
                    animCurve(clip.humanoidData.rightFootT[index]);
                humanoidSource.leftHandT[index] =
                    animCurve(clip.humanoidData.leftHandT[index]);
                humanoidSource.rightHandT[index] =
                    animCurve(clip.humanoidData.rightHandT[index]);
            }
            for (std::size_t index = 0; index < 4; ++index) {
                humanoidSource.rootQ[index] = animCurve(clip.humanoidData.rootQ[index]);
                humanoidSource.leftFootQ[index] =
                    animCurve(clip.humanoidData.leftFootQ[index]);
                humanoidSource.rightFootQ[index] =
                    animCurve(clip.humanoidData.rightFootQ[index]);
                humanoidSource.leftHandQ[index] =
                    animCurve(clip.humanoidData.leftHandQ[index]);
                humanoidSource.rightHandQ[index] =
                    animCurve(clip.humanoidData.rightHandQ[index]);
            }
            humanoidSource.hasRootT = clip.humanoidData.hasRootT;
            humanoidSource.hasRootQ = clip.humanoidData.hasRootQ;
            humanoidSource.hasFootT = clip.humanoidData.hasFootT;
            humanoidSource.hasFootQ = clip.humanoidData.hasFootQ;
            humanoidSource.hasHandT = clip.humanoidData.hasHandT;
            humanoidSource.hasHandQ = clip.humanoidData.hasHandQ;
            source = &humanoidSource;
        } else {
            boneSource.length = clip.length;
            boneSource.looping = clip.looping;
            boneSource.averageSpeed = clip.averageSpeed;
            boneSource.channels.reserve(clip.bones.size());
            for (const AuthoringBoneChannel& bone : clip.bones) {
                if (bone.boneIndex < 0) {
                    return fail(error, "authoring bone index must be non-negative");
                }
                anim::BoneChannel channel;
                channel.boneIndex = bone.boneIndex;
                channel.hasPosition = bone.hasPosition ? 1 : 0;
                channel.hasRotation = bone.hasRotation ? 1 : 0;
                channel.hasScale = bone.hasScale ? 1 : 0;
                for (std::size_t index = 0; index < 3; ++index) {
                    channel.position[index] = animCurve(bone.position[index]);
                    channel.scale[index] = animCurve(bone.scale[index]);
                }
                for (std::size_t index = 0; index < 4; ++index) {
                    channel.rotation[index] = animCurve(bone.rotation[index]);
                }
                boneSource.channels.push_back(std::move(channel));
            }
            source = &boneSource;
        }

        source->properties.reserve(clip.properties.size() + clip.morphs.size());
        for (const AuthoringPropertyChannel& property : clip.properties) {
            anim::PropertyChannel converted;
            converted.path = property.path;
            converted.attribute = property.attribute;
            converted.curve = animCurve(property.curve);
            source->properties.push_back(std::move(converted));
        }
        for (const AuthoringMorphChannel& morph : clip.morphs) {
            anim::PropertyChannel converted;
            converted.path = kAuthoringMorphPath;
            converted.attribute = static_cast<std::uint64_t>(morph.morphIndex);
            converted.curve = animCurve(morph.curve);
            source->properties.push_back(std::move(converted));
        }
        source->markers.reserve(clip.events.size());
        for (const AuthoringEvent& event : clip.events) {
            source->markers.push_back(anim::EventMarker{event.normalizedTime, event.nameHash});
        }

        std::string encodeError;
        std::vector<std::uint8_t> payload = anim::encodeClip(*source, &encodeError);
        if (payload.empty()) {
            return fail(error, encodeError.empty() ? "animation clip encode failed" : encodeError);
        }
        if (!compressed) {
            out.resize(payload.size());
            std::memcpy(out.data(), payload.data(), payload.size());
        } else {
            std::uint64_t keys = 0;
            if (clip.humanoid) {
                for (const anim::Curve& curve : humanoidSource.muscles) {
                    keys += animCurveKeyCount(curve);
                }
                for (const anim::Curve& curve : humanoidSource.rootT) {
                    keys += animCurveKeyCount(curve);
                }
                for (const anim::Curve& curve : humanoidSource.rootQ) {
                    keys += animCurveKeyCount(curve);
                }
                for (const anim::Curve& curve : humanoidSource.leftFootT) {
                    keys += animCurveKeyCount(curve);
                }
                for (const anim::Curve& curve : humanoidSource.rightFootT) {
                    keys += animCurveKeyCount(curve);
                }
                for (const anim::Curve& curve : humanoidSource.leftFootQ) {
                    keys += animCurveKeyCount(curve);
                }
                for (const anim::Curve& curve : humanoidSource.rightFootQ) {
                    keys += animCurveKeyCount(curve);
                }
                for (const anim::Curve& curve : humanoidSource.leftHandT) {
                    keys += animCurveKeyCount(curve);
                }
                for (const anim::Curve& curve : humanoidSource.rightHandT) {
                    keys += animCurveKeyCount(curve);
                }
                for (const anim::Curve& curve : humanoidSource.leftHandQ) {
                    keys += animCurveKeyCount(curve);
                }
                for (const anim::Curve& curve : humanoidSource.rightHandQ) {
                    keys += animCurveKeyCount(curve);
                }
            } else {
                for (const anim::BoneChannel& channel : boneSource.channels) {
                    for (const anim::Curve& curve : channel.position) {
                        keys += animCurveKeyCount(curve);
                    }
                    for (const anim::Curve& curve : channel.rotation) {
                        keys += animCurveKeyCount(curve);
                    }
                    for (const anim::Curve& curve : channel.scale) {
                        keys += animCurveKeyCount(curve);
                    }
                }
            }
            for (const anim::PropertyChannel& property : source->properties) {
                keys += animCurveKeyCount(property.curve);
            }
            const std::span<const std::byte> payloadBytes(
                reinterpret_cast<const std::byte*>(payload.data()), payload.size());
            abh::Header header;
            header.flags = 0;
            header.sourceHash = abh::hashBytes(payloadBytes);
            header.sourceBytes = payload.size();
            header.payloadBytes = payload.size();
            header.originalKeys = keys;
            header.reducedKeys = keys;
            header.epsilon = 0.0f;
            header.payloadHash = abh::hashBytes(payloadBytes);
            const std::array<std::byte, abh::kHeaderSize> headerBytes = abh::encodeHeader(header);
            out.assign(headerBytes.begin(), headerBytes.end());
            out.insert(out.end(), payloadBytes.begin(), payloadBytes.end());
        }
        if (error != nullptr) {
            error->clear();
        }
        return true;
    } catch (const std::exception& exception) {
        return fail(error, exception.what());
    }
#endif
}

} // namespace hbn::animation
