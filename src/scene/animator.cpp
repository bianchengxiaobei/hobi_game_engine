#include <hbn/scene/animator.hpp>

#include <hbn/animation/humanoid.hpp>
#include <hbn/animation/ik.hpp>
#include <hbn/asset/asset.hpp>
#include <hbn/core/ids.hpp>
#include <hbn/render/world_transform.hpp>
#include <hbn/scene/animator_controller.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_HAS_HBG)
#include <hbn/components/render.hpp>
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <future>
#include <limits>
#include <mutex>
#include <optional>
#include <string_view>
#include <thread>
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
    std::future<animation::AnimationClip::DecodeResult> decodeFuture;
    asset::AssetHandle handle{};
    std::string error;
    std::size_t bytes = 0;
    std::uint64_t lastUsedFrame = 0;
    std::uint64_t pinnedFrame = 0;
    bool failed = false;
};

struct DecodeTask {
    std::vector<std::byte> bytes;
    std::promise<animation::AnimationClip::DecodeResult> promise;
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

Quat conjugateQuat(const Quat& value) { return Quat{-value.x, -value.y, -value.z, value.w}; }

Vec3 addVec3(const Vec3& lhs, const Vec3& rhs) {
    return Vec3{lhs.x + rhs.x, lhs.y + rhs.y, lhs.z + rhs.z};
}

Vec3 subVec3(const Vec3& lhs, const Vec3& rhs) {
    return Vec3{lhs.x - rhs.x, lhs.y - rhs.y, lhs.z - rhs.z};
}

Vec3 scaleVec3(const Vec3& value, const float factor) {
    return Vec3{value.x * factor, value.y * factor, value.z * factor};
}

float lengthVec3(const Vec3& value) {
    return std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
}

struct AnimationLODPlan {
    bool enabled = false;
    bool cull = false;
    std::uint32_t stride = 1;
    std::int32_t level = 0;
};

constexpr float kAnimationLODHysteresis = 0.1f;

std::uint32_t animationLODPhase(const entt::entity entity, const std::uint32_t stride) {
    std::uint64_t value =
        static_cast<std::uint64_t>(entt::to_integral(entity)) + 0x9e3779b97f4a7c15ull;
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ull;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebull;
    value ^= value >> 31;
    return static_cast<std::uint32_t>(value % stride);
}

float animationLODBoundary(const AnimationLOD& lod, const std::int32_t level) {
    if (level <= 0) {
        return std::max(lod.fullRateDistance, 0.0f);
    }
    if (level == 1) {
        return std::max(lod.halfRateDistance, std::max(lod.fullRateDistance, 0.0f));
    }
    if (level == 2) {
        return std::max(lod.lowRateDistance,
                        std::max(lod.halfRateDistance, std::max(lod.fullRateDistance, 0.0f)));
    }
    if (level == 3) {
        return lod.cullDistance;
    }
    return std::numeric_limits<float>::infinity();
}

AnimationLODPlan planAnimationLOD(const AnimationLOD& lod, const float distance,
                                  const bool hasCachedLevel, const std::int32_t cachedLevel) {
    AnimationLODPlan plan;
    plan.enabled = lod.enabled;
    if (!lod.enabled) {
        return plan;
    }
    const float full = std::max(lod.fullRateDistance, 0.0f);
    const float half = std::max(lod.halfRateDistance, full);
    const float low = std::max(lod.lowRateDistance, half);
    const bool cullEnabled = lod.cullDistance > 0.0f;
    const float cull = cullEnabled ? std::max(lod.cullDistance, low) : low;

    std::int32_t level = 0;
    if (cullEnabled && distance >= cull) {
        level = 4;
    } else if (distance > low) {
        level = 3;
    } else if (distance > half) {
        level = 2;
    } else if (distance > full) {
        level = 1;
    }

    if (hasCachedLevel && cachedLevel >= 0 && cachedLevel <= 4) {
        if (level > cachedLevel) {
            const float boundary = animationLODBoundary(lod, cachedLevel);
            if (distance < boundary * (1.0f + kAnimationLODHysteresis)) {
                level = cachedLevel;
            }
        } else if (level < cachedLevel) {
            const float boundary = animationLODBoundary(lod, level);
            if (distance > boundary * (1.0f - kAnimationLODHysteresis)) {
                level = cachedLevel;
            }
        }
    }

    plan.level = level;
    plan.cull = level == 4;
    const std::uint32_t maxStride =
        std::clamp<std::uint32_t>(lod.maxUpdateStride == 0 ? 1u : lod.maxUpdateStride, 1u, 255u);
    if (level == 0) {
        plan.stride = 1;
    } else if (level == 1) {
        plan.stride = std::min(2u, maxStride);
    } else if (level >= 2) {
        plan.stride = maxStride;
    }
    return plan;
}

Vec3 rotateVec3(const Quat& rotation, const Vec3& value) {
    const Quat q = normalizeQuat(rotation);
    const Vec3 u{q.x, q.y, q.z};
    const Vec3 uv{u.y * value.z - u.z * value.y, u.z * value.x - u.x * value.z,
                  u.x * value.y - u.y * value.x};
    const Vec3 uuv{u.y * uv.z - u.z * uv.y, u.z * uv.x - u.x * uv.z, u.x * uv.y - u.y * uv.x};
    return Vec3{value.x + 2.0f * (q.w * uv.x + uuv.x), value.y + 2.0f * (q.w * uv.y + uuv.y),
                value.z + 2.0f * (q.w * uv.z + uuv.z)};
}

Vec3 normalizeVec3(const Vec3& value, const Vec3& fallback = Vec3{0.0f, 0.0f, 1.0f}) {
    const float length = lengthVec3(value);
    return length > 1.0e-6f ? scaleVec3(value, 1.0f / length) : fallback;
}

float dotVec3(const Vec3& lhs, const Vec3& rhs) {
    return lhs.x * rhs.x + lhs.y * rhs.y + lhs.z * rhs.z;
}

Vec3 crossVec3(const Vec3& lhs, const Vec3& rhs) {
    return Vec3{lhs.y * rhs.z - lhs.z * rhs.y, lhs.z * rhs.x - lhs.x * rhs.z,
                lhs.x * rhs.y - lhs.y * rhs.x};
}

Quat axisAngleQuat(const Vec3& axis, const float radians) {
    const Vec3 normalized = normalizeVec3(axis, Vec3{0.0f, 1.0f, 0.0f});
    const float sine = std::sin(radians * 0.5f);
    return Quat{normalized.x * sine, normalized.y * sine, normalized.z * sine,
                std::cos(radians * 0.5f)};
}

Quat fromToRotationQuat(const Vec3& from, const Vec3& to) {
    const Vec3 a = normalizeVec3(from, Vec3{});
    const Vec3 b = normalizeVec3(to, Vec3{});
    if (lengthVec3(a) <= 1.0e-6f || lengthVec3(b) <= 1.0e-6f) {
        return Quat::identity();
    }
    const float cosine = std::clamp(dotVec3(a, b), -1.0f, 1.0f);
    if (cosine > 1.0f - 1.0e-6f) {
        return Quat::identity();
    }
    if (cosine < -1.0f + 1.0e-6f) {
        Vec3 axis = crossVec3(a, Vec3{0.0f, 1.0f, 0.0f});
        if (lengthVec3(axis) <= 1.0e-6f) {
            axis = crossVec3(a, Vec3{1.0f, 0.0f, 0.0f});
        }
        return axisAngleQuat(axis, 3.14159265358979323846f);
    }
    return axisAngleQuat(crossVec3(a, b), std::acos(cosine));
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

ClipTimeStep advanceTimeForLength(const float duration, const float time, const float dt,
                                  const float speed, const bool playing, const bool looping) {
    ClipTimeStep result;
    result.time = time;
    if (playing) {
        result.time += dt * speed;
    }
    if (duration > 0.0f) {
        if (looping) {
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

ClipTimeStep advanceClipTime(const animation::AnimationClip& clip, const float time, const float dt,
                             const float speed, const bool playing, const bool looping) {
    return advanceTimeForLength(clip.duration(), time, dt, speed, playing, looping);
}

float advanceLoopingTime(const float length, const float time, const float dt, const float speed,
                         const bool playing, bool& looped) {
    looped = false;
    if (!(length > 0.0f)) {
        return 0.0f;
    }
    float next = std::isfinite(time) ? time : 0.0f;
    if (playing && dt != 0.0f && speed != 0.0f) {
        next += dt * speed;
    }
    if (next >= length || next < 0.0f) {
        looped = true;
    }
    next = std::fmod(next, length);
    if (next < 0.0f) {
        next += length;
    }
    return next;
}

struct BlendContribution {
    std::int32_t sampleIndex = -1;
    float weight = 0.0f;
    float time = 0.0f;
};

bool computeBlendContributions(const AnimationBlendTree& tree, std::vector<std::int32_t>& order,
                               std::vector<BlendContribution>& out, std::string* error) {
    out.clear();
    const std::size_t count = tree.samples.size();
    if (count == 0) {
        return fail(error, "animation blend tree has no samples");
    }
    const float parameterX = std::isfinite(tree.parameterX) ? tree.parameterX : 0.0f;
    const float parameterY = std::isfinite(tree.parameterY) ? tree.parameterY : 0.0f;

    if (tree.mode == AnimationBlendMode::Linear1D) {
        order.resize(count);
        for (std::size_t index = 0; index < count; ++index) {
            order[index] = static_cast<std::int32_t>(index);
        }
        std::stable_sort(order.begin(), order.end(),
                         [&tree](const std::int32_t left, const std::int32_t right) {
                             const float leftX = tree.samples[static_cast<std::size_t>(left)].x;
                             const float rightX = tree.samples[static_cast<std::size_t>(right)].x;
                             return leftX < rightX || (leftX == rightX && left < right);
                         });
        std::int32_t first = order[0];
        std::int32_t second = order[0];
        float firstWeight = 1.0f;
        float secondWeight = 0.0f;
        if (count > 1 && parameterX > tree.samples[static_cast<std::size_t>(first)].x &&
            parameterX < tree.samples[static_cast<std::size_t>(order[count - 1])].x) {
            for (std::size_t index = 0; index + 1 < count; ++index) {
                const std::int32_t low = order[index];
                const std::int32_t high = order[index + 1];
                const float lowX = tree.samples[static_cast<std::size_t>(low)].x;
                const float highX = tree.samples[static_cast<std::size_t>(high)].x;
                if (parameterX < lowX || parameterX > highX) {
                    continue;
                }
                if (highX > lowX) {
                    const float t = (parameterX - lowX) / (highX - lowX);
                    first = low;
                    second = high;
                    firstWeight = 1.0f - t;
                    secondWeight = t;
                } else {
                    first = high;
                    firstWeight = 1.0f;
                }
                break;
            }
        } else if (count > 1 &&
                   parameterX >= tree.samples[static_cast<std::size_t>(order[count - 1])].x) {
            first = order[count - 1];
        } else if (count > 1 && parameterX <= tree.samples[static_cast<std::size_t>(order[0])].x) {
            first = order[0];
        }
        if (firstWeight > 0.0f) {
            out.push_back(BlendContribution{first, firstWeight, 0.0f});
        }
        if (secondWeight > 0.0f && second != first) {
            out.push_back(BlendContribution{second, secondWeight, 0.0f});
        }
        return !out.empty();
    }

    if (tree.mode == AnimationBlendMode::Directional2D) {
        if (parameterX * parameterX + parameterY * parameterY <= 1.0e-12f) {
            out.push_back(BlendContribution{0, 1.0f, 0.0f});
            return true;
        }
        constexpr float kTwoPi = 6.28318530717958647692f;
        const float parameterAngle = std::atan2(parameterY, parameterX) < 0.0f
                                         ? std::atan2(parameterY, parameterX) + kTwoPi
                                         : std::atan2(parameterY, parameterX);
        std::int32_t lower = -1;
        std::int32_t upper = -1;
        float lowerAngle = 0.0f;
        float upperAngle = 0.0f;
        for (std::size_t index = 0; index < count; ++index) {
            const AnimationBlendSample& sample = tree.samples[index];
            if (sample.x * sample.x + sample.y * sample.y <= 1.0e-12f) {
                return fail(error, "animation blend tree directional sample has no direction");
            }
            float angle = std::atan2(sample.y, sample.x);
            if (angle < 0.0f) {
                angle += kTwoPi;
            }
            if (std::abs(angle - parameterAngle) <= 1.0e-5f) {
                out.push_back(BlendContribution{static_cast<std::int32_t>(index), 1.0f, 0.0f});
                return true;
            }
            if (angle < parameterAngle && (lower < 0 || angle > lowerAngle)) {
                lower = static_cast<std::int32_t>(index);
                lowerAngle = angle;
            }
            if (angle > parameterAngle && (upper < 0 || angle < upperAngle)) {
                upper = static_cast<std::int32_t>(index);
                upperAngle = angle;
            }
        }
        if (count == 1) {
            out.push_back(BlendContribution{0, 1.0f, 0.0f});
            return true;
        }
        if (lower < 0) {
            lower = 0;
            lowerAngle = 0.0f;
            for (std::size_t index = 0; index < count; ++index) {
                float angle = std::atan2(tree.samples[index].y, tree.samples[index].x);
                if (angle < 0.0f) {
                    angle += kTwoPi;
                }
                if (index == 0 || angle > lowerAngle) {
                    lower = static_cast<std::int32_t>(index);
                    lowerAngle = angle;
                }
            }
            lowerAngle -= kTwoPi;
        }
        if (upper < 0) {
            upper = 0;
            upperAngle = kTwoPi;
            for (std::size_t index = 0; index < count; ++index) {
                float angle = std::atan2(tree.samples[index].y, tree.samples[index].x);
                if (angle < 0.0f) {
                    angle += kTwoPi;
                }
                if (index == 0 || angle < upperAngle) {
                    upper = static_cast<std::int32_t>(index);
                    upperAngle = angle;
                }
            }
            upperAngle += kTwoPi;
        }
        if (lower == upper) {
            out.push_back(BlendContribution{lower, 1.0f, 0.0f});
            return true;
        }
        const float span = upperAngle - lowerAngle;
        if (!(span > 1.0e-6f)) {
            out.push_back(BlendContribution{lower, 1.0f, 0.0f});
            return true;
        }
        const float t = std::clamp((parameterAngle - lowerAngle) / span, 0.0f, 1.0f);
        if (t < 1.0f) {
            out.push_back(BlendContribution{lower, 1.0f - t, 0.0f});
        }
        if (t > 0.0f) {
            out.push_back(BlendContribution{upper, t, 0.0f});
        }
        return !out.empty();
    }

    if (tree.mode == AnimationBlendMode::Cartesian2D) {
        order.resize(count);
        for (std::size_t index = 0; index < count; ++index) {
            order[index] = static_cast<std::int32_t>(index);
        }
        const auto distanceSquared = [&tree, parameterX, parameterY](const std::int32_t index) {
            const AnimationBlendSample& sample = tree.samples[static_cast<std::size_t>(index)];
            const float dx = sample.x - parameterX;
            const float dy = sample.y - parameterY;
            return dx * dx + dy * dy;
        };
        std::stable_sort(order.begin(), order.end(),
                         [&distanceSquared](const std::int32_t left, const std::int32_t right) {
                             const float leftDistance = distanceSquared(left);
                             const float rightDistance = distanceSquared(right);
                             return leftDistance < rightDistance ||
                                    (leftDistance == rightDistance && left < right);
                         });
        if (distanceSquared(order[0]) <= 1.0e-12f) {
            out.push_back(BlendContribution{order[0], 1.0f, 0.0f});
            return true;
        }
        const std::size_t limit = std::min<std::size_t>(4, count);
        float sum = 0.0f;
        for (std::size_t index = 0; index < limit; ++index) {
            sum += 1.0f / (distanceSquared(order[index]) + 1.0e-6f);
        }
        if (!(sum > 0.0f)) {
            return fail(error, "animation blend tree has no usable sample weights");
        }
        for (std::size_t index = 0; index < limit; ++index) {
            const float weight = (1.0f / (distanceSquared(order[index]) + 1.0e-6f)) / sum;
            if (weight > 0.0f) {
                out.push_back(BlendContribution{order[index], weight, 0.0f});
            }
        }
        return !out.empty();
    }

    return fail(error, "animation blend tree mode is not supported");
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
                    bool includeStart, std::size_t& fired, std::vector<std::uint64_t>* firedMarkers,
                    std::vector<AnimationEvent>* pendingEvents, const std::uint8_t layerIndex = 0) {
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
        const AnimationEvent event{entity,      clipGuid,
                                   marker.name, marker.normalizedTime,
                                   marker.at,   AnimationEventKind::Marker,
                                   layerIndex};
        world.events().enqueue(event);
        if (pendingEvents != nullptr) {
            pendingEvents->push_back(event);
        }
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

void initializeGraphParameters(AnimationGraph& graph) {
    const std::size_t count = graph.parameters.size();
    if (graph.parameterValues.size() != count) {
        std::vector<float> values(count, 0.0f);
        for (std::size_t index = 0; index < count; ++index) {
            const AnimationParameter& parameter = graph.parameters[index];
            switch (parameter.type) {
            case AnimationParameterType::Bool:
                values[index] = parameter.defaultBool ? 1.0f : 0.0f;
                break;
            case AnimationParameterType::Float:
                values[index] =
                    std::isfinite(parameter.defaultValue) ? parameter.defaultValue : 0.0f;
                break;
            case AnimationParameterType::Trigger:
                values[index] = 0.0f;
                break;
            }
        }
        const std::size_t preserved = std::min(graph.parameterValues.size(), count);
        std::copy_n(graph.parameterValues.begin(), preserved, values.begin());
        graph.parameterValues = std::move(values);
    }
    if (graph.parameterFlags.size() != count) {
        graph.parameterFlags.assign(count, static_cast<std::uint8_t>(0));
    }
}

int findGraphParameter(const AnimationGraph& graph, const std::string_view name) {
    if (name.empty()) {
        return -1;
    }
    for (std::size_t index = 0; index < graph.parameters.size(); ++index) {
        if (graph.parameters[index].name == name) {
            return static_cast<int>(index);
        }
    }
    return -1;
}

bool graphConditionPasses(const AnimationGraph& graph,
                          const AnimationTransitionCondition& condition) {
    if (condition.parameter < 0 ||
        static_cast<std::size_t>(condition.parameter) >= graph.parameterValues.size()) {
        return false;
    }
    const float value = graph.parameterValues[static_cast<std::size_t>(condition.parameter)];
    if (!std::isfinite(value)) {
        return false;
    }
    const float threshold = std::isfinite(condition.threshold) ? condition.threshold : 0.0f;
    switch (condition.op) {
    case AnimationConditionOp::Greater:
        return value > threshold;
    case AnimationConditionOp::Less:
        return value < threshold;
    case AnimationConditionOp::Equals:
        return std::abs(value - threshold) <= 1.0e-5f;
    case AnimationConditionOp::NotEquals:
        return std::abs(value - threshold) > 1.0e-5f;
    case AnimationConditionOp::True:
        return value > 0.5f;
    case AnimationConditionOp::False:
        return value <= 0.5f;
    case AnimationConditionOp::Trigger:
        return value > 0.5f;
    }
    return false;
}

bool graphConditionsPass(const AnimationGraph& graph, const AnimationGraphTransition& transition) {
    for (const AnimationTransitionCondition& condition : transition.conditions) {
        if (!graphConditionPasses(graph, condition)) {
            return false;
        }
    }
    return true;
}

const AnimationGraphTransition*
findGraphTransition(const AnimationGraph& graph, const AnimationGraphLayer& layer,
                    const std::int32_t currentState, const float normalizedTime,
                    const bool reachedEnd, const bool anyState,
                    const std::vector<std::uint64_t>& firedMarkers) {
    for (const AnimationGraphTransition& transition : layer.transitions) {
        if (anyState) {
            if (transition.fromState != -1) {
                continue;
            }
        } else if (transition.fromState != currentState) {
            continue;
        }
        if (transition.toState < 0 ||
            static_cast<std::size_t>(transition.toState) >= layer.states.size()) {
            continue;
        }
        if (!graphConditionsPass(graph, transition)) {
            continue;
        }
        const bool markerTriggered = transition.trigger == AnimationStateTrigger::Marker &&
                                     std::find(firedMarkers.begin(), firedMarkers.end(),
                                               transition.marker) != firedMarkers.end();
        if (transition.trigger == AnimationStateTrigger::Marker && !markerTriggered) {
            continue;
        }
        if (transition.hasExitTime) {
            const float exitTime = std::isfinite(transition.exitTime)
                                       ? std::clamp(transition.exitTime, 0.0f, 1.0f)
                                       : 0.0f;
            if (normalizedTime + 1.0e-5f < exitTime) {
                continue;
            }
        } else if (transition.conditions.empty() && !reachedEnd && !markerTriggered) {
            continue;
        }
        return &transition;
    }
    return nullptr;
}

void consumeGraphTriggers(AnimationGraph& graph, const AnimationGraphTransition& transition) {
    for (const AnimationTransitionCondition& condition : transition.conditions) {
        if (condition.op != AnimationConditionOp::Trigger || condition.parameter < 0 ||
            static_cast<std::size_t>(condition.parameter) >= graph.parameterValues.size()) {
            continue;
        }
        graph.parameterValues[static_cast<std::size_t>(condition.parameter)] = 0.0f;
        graph.parameterFlags[static_cast<std::size_t>(condition.parameter)] = 0;
    }
}

} // namespace

struct PoseWorld {
    std::vector<Vec3> positions;
    std::vector<Quat> rotations;
    std::vector<Vec3> scales;
};

bool buildPoseWorld(const animation::Skeleton& skeleton, const animation::Pose& pose,
                    PoseWorld& world, std::string* error) {
    if (!skeleton.validate(error)) {
        return false;
    }
    if (!pose.matches(skeleton)) {
        return fail(error, "animation pose does not match the skin skeleton");
    }
    const std::size_t count = skeleton.bones.size();
    world.positions.resize(count);
    world.rotations.resize(count);
    world.scales.resize(count);
    for (std::size_t index = 0; index < count; ++index) {
        const animation::Pose::Local& local = pose.locals[index];
        const Quat rotation = normalizeQuat(local.rotation);
        const std::int32_t parent = skeleton.bones[index].parent;
        if (parent < 0) {
            world.positions[index] = local.translation;
            world.rotations[index] = rotation;
            world.scales[index] = local.scale;
            continue;
        }
        const std::size_t parentIndex = static_cast<std::size_t>(parent);
        const Vec3 scaledTranslation{local.translation.x * world.scales[parentIndex].x,
                                     local.translation.y * world.scales[parentIndex].y,
                                     local.translation.z * world.scales[parentIndex].z};
        world.positions[index] =
            addVec3(world.positions[parentIndex],
                    rotateVec3(world.rotations[parentIndex], scaledTranslation));
        world.rotations[index] =
            normalizeQuat(multiplyQuat(world.rotations[parentIndex], rotation));
        world.scales[index] = Vec3{world.scales[parentIndex].x * local.scale.x,
                                   world.scales[parentIndex].y * local.scale.y,
                                   world.scales[parentIndex].z * local.scale.z};
    }
    return true;
}

bool resolveTargetWorld(const AnimationIKTarget& target, World& world, Vec3& worldTarget,
                        float& weight) {
    if (!std::isfinite(target.positionWeight)) {
        return false;
    }
    const float targetWeight = std::clamp(target.positionWeight, 0.0f, 1.0f);
    if (targetWeight <= 0.0f) {
        return false;
    }
    Vec3 worldPosition = target.position;
    if (target.space == AnimationIKSpace::Entity) {
        const entt::entity targetEntity = world.lookup(target.entity);
        if (targetEntity == entt::null) {
            return false;
        }
        if (const WorldTransform* worldTransform =
                world.registry().try_get<WorldTransform>(targetEntity);
            worldTransform != nullptr) {
            worldPosition = Vec3{worldTransform->value.values[12], worldTransform->value.values[13],
                                 worldTransform->value.values[14]};
        } else if (const LocalTransform* localTransform =
                       world.registry().try_get<LocalTransform>(targetEntity);
                   localTransform != nullptr) {
            worldPosition = localTransform->position;
        } else {
            return false;
        }
    }
    if (!std::isfinite(worldPosition.x) || !std::isfinite(worldPosition.y) ||
        !std::isfinite(worldPosition.z)) {
        return false;
    }
    worldTarget = worldPosition;
    weight = targetWeight;
    return true;
}

bool resolveTargetPose(const AnimationIKTarget& target, World& world, const Vec3& ownerPosition,
                       const Quat& ownerRotation, Vec3& poseTarget, float& weight) {
    Vec3 worldTarget{};
    if (!resolveTargetWorld(target, world, worldTarget, weight)) {
        return false;
    }
    poseTarget = rotateVec3(conjugateQuat(ownerRotation), subVec3(worldTarget, ownerPosition));
    return true;
}

const char* humanBoneRoleName(const AnimationBoneRole role) {
    switch (role) {
    case AnimationBoneRole::Hips:
        return "Hips";
    case AnimationBoneRole::Spine:
        return "Spine";
    case AnimationBoneRole::Chest:
        return "Chest";
    case AnimationBoneRole::Neck:
        return "Neck";
    case AnimationBoneRole::Head:
        return "Head";
    case AnimationBoneRole::LeftUpperArm:
        return "LeftUpperArm";
    case AnimationBoneRole::LeftLowerArm:
        return "LeftLowerArm";
    case AnimationBoneRole::LeftHand:
        return "LeftHand";
    case AnimationBoneRole::RightUpperArm:
        return "RightUpperArm";
    case AnimationBoneRole::RightLowerArm:
        return "RightLowerArm";
    case AnimationBoneRole::RightHand:
        return "RightHand";
    case AnimationBoneRole::LeftUpperLeg:
        return "LeftUpperLeg";
    case AnimationBoneRole::LeftLowerLeg:
        return "LeftLowerLeg";
    case AnimationBoneRole::LeftFoot:
        return "LeftFoot";
    case AnimationBoneRole::RightUpperLeg:
        return "RightUpperLeg";
    case AnimationBoneRole::RightLowerLeg:
        return "RightLowerLeg";
    case AnimationBoneRole::RightFoot:
        return "RightFoot";
    case AnimationBoneRole::LeftEye:
        return "LeftEye";
    case AnimationBoneRole::RightEye:
        return "RightEye";
    }
    return "";
}

bool buildRigAvatar(const animation::Skeleton& skeleton, const AnimationRig& rig,
                    animation::HumanoidAvatar& avatar, std::string* error) {
    animation::HumanoidAvatarDesc desc;
    desc.bones.reserve(rig.bones.size());
    for (const AnimationBoneBinding& binding : rig.bones) {
        const char* role = humanBoneRoleName(binding.role);
        if (role[0] == '\0' || binding.bone.empty()) {
            continue;
        }
        desc.bones.push_back(animation::HumanoidAvatarBinding{role, binding.bone});
    }
    return animation::buildHumanoidAvatar(skeleton, desc, avatar, error);
}

void resolveRig(const animation::Skeleton& skeleton, const AnimationRig& rig,
                std::vector<std::string>& names, std::vector<AnimationBoneRole>& roles,
                std::vector<std::int32_t>& indices) {
    names.clear();
    names.reserve(rig.bones.size());
    roles.clear();
    roles.reserve(rig.bones.size());
    for (const AnimationBoneBinding& binding : rig.bones) {
        names.push_back(binding.bone);
        roles.push_back(binding.role);
    }
    constexpr std::size_t kRoleCount = static_cast<std::size_t>(AnimationBoneRole::RightEye) + 1;
    indices.assign(kRoleCount, -1);
    for (const AnimationBoneBinding& binding : rig.bones) {
        const std::size_t role = static_cast<std::size_t>(binding.role);
        if (role >= kRoleCount || binding.bone.empty()) {
            continue;
        }
        for (std::size_t index = 0; index < skeleton.bones.size(); ++index) {
            if (skeleton.bones[index].name == binding.bone) {
                indices[role] = static_cast<std::int32_t>(index);
                break;
            }
        }
    }
}

std::int32_t roleIndex(const std::vector<std::int32_t>& indices, const AnimationBoneRole role) {
    const std::size_t index = static_cast<std::size_t>(role);
    return index < indices.size() ? indices[index] : -1;
}

struct FootRotationTarget {
    Vec3 alignNormal{};
    Quat rotation{};
    float weight = 0.0f;
};

bool resolveFootTarget(const AnimationFootIK& foot, const AnimationIKTarget& target,
                       AnimationGroundQuery* query, World& world, const entt::entity owner,
                       const animation::Skeleton& skeleton, const animation::Pose& pose,
                       const std::int32_t footBone, const Vec3& ownerPosition,
                       const Quat& ownerRotation, Vec3& poseTarget, float& weight,
                       FootRotationTarget& rotation, AnimatorStats& stats, std::string* error) {
    const float footWeight =
        std::isfinite(foot.weight) ? std::clamp(foot.weight, 0.0f, 1.0f) : 0.0f;
    const float rotationWeight = std::isfinite(target.rotationWeight)
                                     ? std::clamp(target.rotationWeight, 0.0f, 1.0f) * footWeight
                                     : 0.0f;
    if (!std::isfinite(target.positionWeight) || !(target.positionWeight > 0.0f)) {
        return false;
    }
    if (foot.enabled && foot.useGroundQuery && footBone >= 0) {
        if (query == nullptr) {
            stats.lastIKIssue = AnimationIKIssue::GroundQueryMissing;
            ++stats.ikMissingGroundQueries;
        } else {
            ++stats.ikGroundQueries;
            PoseWorld worldPose;
            if (!buildPoseWorld(skeleton, pose, worldPose, error)) {
                stats.lastIKIssue = AnimationIKIssue::InvalidSkeletonPose;
                return false;
            }
            const Vec3 footWorld = addVec3(
                ownerPosition,
                rotateVec3(ownerRotation, worldPose.positions[static_cast<std::size_t>(footBone)]));
            const float stepHeight = std::max(0.0f, foot.maxStepHeight);
            const float footOffset = std::max(0.0f, foot.footOffset);
            const Vec3 origin = Vec3{footWorld.x, footWorld.y + stepHeight, footWorld.z};
            AnimationGroundHit hit;
            if (!query->raycast(origin, Vec3{0.0f, -1.0f, 0.0f}, stepHeight + footOffset + 0.01f,
                                foot.groundLayerMask, world.persistentId(owner), &hit) ||
                !hit.hit) {
                stats.lastIKIssue = AnimationIKIssue::GroundMiss;
                ++stats.ikGroundMisses;
                return false;
            }
            ++stats.ikGroundHits;
            const Vec3 worldTarget = addVec3(hit.position, scaleVec3(hit.normal, footOffset));
            poseTarget =
                rotateVec3(conjugateQuat(ownerRotation), subVec3(worldTarget, ownerPosition));
            weight = footWeight * std::clamp(target.positionWeight, 0.0f, 1.0f);
            if (rotationWeight > 0.0f) {
                rotation.alignNormal =
                    rotateVec3(conjugateQuat(normalizeQuat(ownerRotation)),
                               normalizeVec3(hit.normal, Vec3{0.0f, 1.0f, 0.0f}));
                rotation.weight = rotationWeight;
            }
            return weight > 0.0f;
        }
    }
    if (!resolveTargetPose(target, world, ownerPosition, ownerRotation, poseTarget, weight)) {
        stats.lastIKIssue = AnimationIKIssue::TargetMissing;
        ++stats.ikTargetMisses;
        return false;
    }
    weight *= footWeight;
    if (weight <= 0.0f) {
        return false;
    }
    if (rotationWeight > 0.0f) {
        if (!std::isfinite(target.rotation.x) || !std::isfinite(target.rotation.y) ||
            !std::isfinite(target.rotation.z) || !std::isfinite(target.rotation.w)) {
            stats.lastIKIssue = AnimationIKIssue::InvalidTargetRotation;
            return fail(error, "foot IK target rotation is not finite");
        }
        rotation.rotation = target.rotation;
        rotation.weight = rotationWeight;
    }
    return true;
}

bool applyFootRotation(animation::Pose& pose, const animation::Skeleton& skeleton,
                       const std::int32_t footBone, const Quat& ownerRotation,
                       const FootRotationTarget& target, std::string* error) {
    if (footBone < 0 || !(target.weight > 0.0f)) {
        return true;
    }
    PoseWorld worldPose;
    if (!buildPoseWorld(skeleton, pose, worldPose, error)) {
        return false;
    }
    const std::size_t footIndex = static_cast<std::size_t>(footBone);
    const Quat currentWorld = normalizeQuat(worldPose.rotations[footIndex]);
    Quat targetWorld = currentWorld;
    if (lengthVec3(target.alignNormal) > 1.0e-6f) {
        const Vec3 up =
            normalizeVec3(rotateVec3(currentWorld, Vec3{0.0f, 1.0f, 0.0f}), Vec3{0.0f, 1.0f, 0.0f});
        const Quat delta =
            fromToRotationQuat(up, normalizeVec3(target.alignNormal, Vec3{0.0f, 1.0f, 0.0f}));
        targetWorld = normalizeQuat(multiplyQuat(delta, currentWorld));
    } else {
        targetWorld = normalizeQuat(
            multiplyQuat(conjugateQuat(normalizeQuat(ownerRotation)), target.rotation));
    }
    const Quat blended =
        slerpQuat(currentWorld, targetWorld, std::clamp(target.weight, 0.0f, 1.0f));
    const std::int32_t parent = skeleton.bones[footIndex].parent;
    const Quat parentWorld =
        parent >= 0 ? normalizeQuat(worldPose.rotations[static_cast<std::size_t>(parent)])
                    : Quat::identity();
    pose.locals[footIndex].rotation =
        normalizeQuat(multiplyQuat(conjugateQuat(parentWorld), blended));
    return true;
}

bool buildSkeleton(World& world, const SkinBinding& binding, animation::Skeleton& skeleton,
                   std::string* error) {
    if (binding.joints.empty()) {
        return fail(error, "skin binding has no joints");
    }
    if (!binding.inverseBindMatrices.empty() &&
        binding.joints.size() != binding.inverseBindMatrices.size()) {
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
        bone.inverseBind = binding.inverseBindMatrices.empty() ? Mat4::identity()
                                                               : binding.inverseBindMatrices[index];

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

bool buildEntityAvatar(World& world, const entt::entity entity, const animation::Skeleton& skeleton,
                       animation::HumanoidAvatar& avatar, std::string* error) {
    const AnimationRig* rig = world.registry().try_get<AnimationRig>(entity);
    if (rig == nullptr) {
        return fail(error, "entity has no animation rig");
    }
    return buildRigAvatar(skeleton, *rig, avatar, error);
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

    struct GraphTransitionCache {
        animation::Pose sourcePose;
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
        std::vector<LayerSample> layerSamples;
        std::vector<GraphTransitionCache> graphTransitions;
        std::vector<animation::Pose> graphLayerPoses;
        std::vector<std::uint8_t> graphLayerPoseValid;
        animation::Pose graphRootPreviousPose;
        asset::AssetGuid graphRootPreviousClip{};
        bool hasGraphRootPrevious = false;
        std::vector<std::uint64_t> firedMarkers;
        animation::AnimationClip* cachedClip = nullptr;
        std::uint64_t cachedClipGeneration = 0;
        asset::AssetGuid cachedClipGuid{};
        std::vector<std::int32_t> blendOrder;
        std::vector<BlendContribution> blendContributions;
        std::vector<animation::AnimationClip*> blendClips;
        animation::Pose blendScratchPose;
        animation::Pose blendDominantPose;
        animation::Pose blendDominantPreviousPose;
        animation::Pose graphTreePose;
        animation::Pose graphTreeScratchPose;
        std::vector<std::string> rigNames;
        std::vector<AnimationBoneRole> rigRoles;
        std::vector<std::int32_t> rigIndices;
        std::unique_ptr<animation::HumanoidAvatar> humanoid;
        bool hasBlendDominantPrevious = false;
        bool blendTreeActive = false;
        asset::AssetGuid blendDominantGuid{};
        float blendPreviousTime = 0.0f;
        bool hasBlendPrevious = false;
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
        float lodPendingDt = 0.0f;
        std::int32_t lodLevel = 0;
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
            clip.makeSampler(skeleton, cache.humanoid.get(), error);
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
            if (record.decodeFuture.valid()) {
                if (record.decodeFuture.wait_for(std::chrono::milliseconds(0)) !=
                    std::future_status::ready) {
                    return ClipLoadStatus::Pending;
                }
                if (decodeBudgetClips != 0 && decodeInstalls >= decodeBudgetClips) {
                    ++stats.decodeBudgetSkipped;
                    return ClipLoadStatus::Pending;
                }
                animation::AnimationClip::DecodeResult result = record.decodeFuture.get();
                ++decodeInstalls;
                stats.decodeMs += result.decodeMs;
                if (result.clip == nullptr || !result.clip->valid()) {
                    record.failed = true;
                    record.error = result.error.empty() ? "animation clip decode failed"
                                                        : std::move(result.error);
                    error = record.error;
                    return ClipLoadStatus::Failed;
                }
                record.clip = std::move(result.clip);
                record.bytes = record.clip->memoryBytes();
                record.lastUsedFrame = frame;
                record.pinnedFrame = frame;
                clip = record.clip.get();
                return ClipLoadStatus::Ready;
            }
            if (record.clip != nullptr && record.clip->valid()) {
                record.lastUsedFrame = frame;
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
                    std::vector<std::byte> copy(bytes.begin(), bytes.end());
                    record.decodeFuture = enqueueDecode(std::move(copy));
                    record.lastUsedFrame = frame;
                    record.pinnedFrame = frame;
                    assets->release(record.handle);
                    record.handle = {};
                    return ClipLoadStatus::Pending;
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
        record.lastUsedFrame = frame;
        record.pinnedFrame = frame;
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

    ClipLoadStatus prepareGraphState(const AnimationGraphState& state,
                                     const AnimationPlayer& player, SkeletonCache& cache,
                                     std::vector<animation::AnimationClip*>& treeClips,
                                     asset::AssetGuid& guid, animation::AnimationClip*& clip,
                                     float& duration, std::string& error) {
        treeClips.clear();
        guid = {};
        clip = nullptr;
        duration = 0.0f;
        if (!state.useBlendTree) {
            if (state.clipIndex < 0 ||
                static_cast<std::size_t>(state.clipIndex) >= player.clips.size()) {
                error = "animation graph state clip index is out of range";
                return ClipLoadStatus::Failed;
            }
            guid = player.clips[static_cast<std::size_t>(state.clipIndex)];
            const ClipLoadStatus status = loadClipCached(cache, guid, clip, error);
            if (status == ClipLoadStatus::Ready) {
                duration = clip->duration();
            }
            return status;
        }

        if (state.samples.empty()) {
            error = "animation graph state blend tree has no samples";
            return ClipLoadStatus::Failed;
        }
        treeClips.assign(state.samples.size(), nullptr);
        for (std::size_t index = 0; index < state.samples.size(); ++index) {
            const AnimationBlendSample& sample = state.samples[index];
            if (sample.clipIndex < 0 ||
                static_cast<std::size_t>(sample.clipIndex) >= player.clips.size()) {
                error = "animation graph blend tree clip index is out of range";
                return ClipLoadStatus::Failed;
            }
            if (!std::isfinite(sample.x) || !std::isfinite(sample.y)) {
                error = "animation graph blend tree sample threshold is not finite";
                return ClipLoadStatus::Failed;
            }
            const asset::AssetGuid& sampleGuid =
                player.clips[static_cast<std::size_t>(sample.clipIndex)];
            animation::AnimationClip* sampleClip = nullptr;
            const ClipLoadStatus status = loadClipCached(cache, sampleGuid, sampleClip, error);
            if (status != ClipLoadStatus::Ready) {
                return status;
            }
            treeClips[index] = sampleClip;
            duration = std::max(duration, sampleClip->duration());
        }
        if (!(duration > 0.0f)) {
            error = "animation graph state blend tree has no duration";
            return ClipLoadStatus::Failed;
        }
        return ClipLoadStatus::Ready;
    }

    ClipLoadStatus loadClipCached(SkeletonCache& cache, const asset::AssetGuid& guid,
                                  animation::AnimationClip*& clip, std::string& error) {
        if (cache.cachedClip != nullptr && cache.cachedClipGeneration == clipGeneration &&
            cache.cachedClipGuid == guid) {
            if (const auto found = clips.find(guid); found != clips.end()) {
                found->second.lastUsedFrame = frame;
            }
            clip = cache.cachedClip;
            error.clear();
            return ClipLoadStatus::Ready;
        }
        const ClipLoadStatus status = loadClip(guid, clip, error);
        if (status == ClipLoadStatus::Ready) {
            cache.cachedClip = clip;
            cache.cachedClipGeneration = clipGeneration;
            cache.cachedClipGuid = guid;
        }
        return status;
    }

    bool sampleLayers(SkeletonCache& cache, const SkinBinding* binding,
                      const animation::Skeleton& skeleton, AnimationPlayer& player,
                      const float dt) {
        std::vector<LayerSample>& layerSamples = cache.layerSamples;
        layerSamples.resize(player.layers.size());
        bool anyLayerPose = false;
        for (std::size_t layerIndex = 0; layerIndex < player.layers.size(); ++layerIndex) {
            AnimationLayer& layer = player.layers[layerIndex];
            LayerSample& sample = layerSamples[layerIndex];
            sample.clip = nullptr;
            sample.guid = {};
            sample.time = 0.0f;
            sample.weight = 0.0f;
            sample.additive = false;
            sample.hasPose = false;
            sample.boneMask = nullptr;
            if (layer.clipIndex < 0 ||
                static_cast<std::size_t>(layer.clipIndex) >= player.clips.size()) {
                ++stats.layerClipsSkipped;
                continue;
            }
            const asset::AssetGuid& layerGuid =
                player.clips[static_cast<std::size_t>(layer.clipIndex)];
            animation::AnimationClip* layerClip = nullptr;
            std::string layerError;
            const ClipLoadStatus layerStatus = loadClip(layerGuid, layerClip, layerError);
            if (layerStatus != ClipLoadStatus::Ready) {
                ++stats.layerClipsSkipped;
                continue;
            }
            const float layerSpeed = std::isfinite(layer.speed) ? layer.speed : 0.0f;
            const float layerStart = std::isfinite(layer.time) ? layer.time : 0.0f;
            const ClipTimeStep layerStep = advanceClipTime(*layerClip, layerStart, dt, layerSpeed,
                                                           player.playing, layerClip->looping());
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
                    ++stats.layerWeightFades;
                }
            }
            layer.weight = layerWeight;
            if (layerWeight <= 0.0f) {
                continue;
            }
            sample.clip = layerClip;
            sample.guid = layerGuid;
            sample.time = layerStep.time;
            sample.weight = layerWeight;
            sample.additive = layer.additive;
            sample.boneMask = &layer.boneMask;
            if (binding != nullptr) {
                animation::AnimationClip::Sampler* layerSampler =
                    samplerFor(cache, layerGuid, *layerClip, skeleton, &layerError);
                if (layerSampler == nullptr ||
                    !layerClip->sample(*layerSampler, layerStep.time, sample.pose, &layerError) ||
                    !sample.pose.matches(skeleton)) {
                    ++stats.layerClipsSkipped;
                    sample.clip = nullptr;
                    continue;
                }
                sample.hasPose = true;
                anyLayerPose = true;
            }
            ++stats.layersSampled;
        }
        return anyLayerPose;
    }

    void applyIK(World& world, const entt::entity entity, const animation::Skeleton& skeleton,
                 animation::Pose& pose, SkeletonCache& cache, std::string* firstError) {
        const AnimationRig* rig = world.registry().try_get<AnimationRig>(entity);
        if (rig == nullptr || rig->bones.empty()) {
            return;
        }
        bool sameRig = cache.rigNames.size() == rig->bones.size() &&
                       cache.rigRoles.size() == rig->bones.size();
        for (std::size_t index = 0; sameRig && index < rig->bones.size(); ++index) {
            sameRig = cache.rigNames[index] == rig->bones[index].bone &&
                      cache.rigRoles[index] == rig->bones[index].role;
        }
        if (!sameRig) {
            resolveRig(skeleton, *rig, cache.rigNames, cache.rigRoles, cache.rigIndices);
        }
        auto takeChainBudget = [&]() -> bool {
            if (ikChainBudget == 0 || stats.ikChains < ikChainBudget) {
                return true;
            }
            ++stats.ikChainBudgetSkipped;
            stats.lastIKIssue = AnimationIKIssue::BudgetExceeded;
            return false;
        };
        auto solveChain = [&](const AnimationBoneRole upper, const AnimationBoneRole lower,
                              const AnimationBoneRole end, const Vec3& target, const float weight) {
            if (!(weight > 0.0f)) {
                return false;
            }
            const std::int32_t upperIndex = roleIndex(cache.rigIndices, upper);
            const std::int32_t lowerIndex = roleIndex(cache.rigIndices, lower);
            const std::int32_t endIndex = roleIndex(cache.rigIndices, end);
            if (upperIndex < 0 || lowerIndex < 0 || endIndex < 0) {
                return false;
            }
            if (!takeChainBudget()) {
                return false;
            }
            std::string ikError;
            if (!animation::solveTwoBoneIK(pose, skeleton, upperIndex, lowerIndex, endIndex, target,
                                           weight, &ikError)) {
                ++stats.ikFailures;
                stats.lastIKIssue = AnimationIKIssue::SolverFailure;
                noteError(firstError, ikError);
                return false;
            }
            ++stats.ikChains;
            return true;
        };

        Vec3 ownerPosition{};
        Quat ownerRotation = Quat::identity();
        if (const LocalTransform* owner = world.registry().try_get<LocalTransform>(entity);
            owner != nullptr) {
            ownerPosition = owner->position;
            ownerRotation = owner->rotation;
        }

        if (const AnimationLookAtIK* lookAt = world.registry().try_get<AnimationLookAtIK>(entity);
            lookAt != nullptr && lookAt->enabled) {
            const std::int32_t head = roleIndex(cache.rigIndices, AnimationBoneRole::Head);
            Vec3 targetPose{};
            float targetWeight = 0.0f;
            if (head >= 0 && resolveTargetPose(lookAt->target, world, ownerPosition, ownerRotation,
                                               targetPose, targetWeight)) {
                PoseWorld worldPose;
                std::string poseError;
                if (!buildPoseWorld(skeleton, pose, worldPose, &poseError)) {
                    ++stats.ikFailures;
                    stats.lastIKIssue = AnimationIKIssue::InvalidSkeletonPose;
                    noteError(firstError, poseError);
                } else {
                    const std::size_t headIndex = static_cast<std::size_t>(head);
                    const Vec3 toTarget = subVec3(targetPose, worldPose.positions[headIndex]);
                    if (lengthVec3(toTarget) > 1.0e-6f && takeChainBudget()) {
                        const Vec3 forward{0.0f, 0.0f, 1.0f};
                        const Quat headWorldRotation =
                            normalizeQuat(worldPose.rotations[headIndex]);
                        const Vec3 localDirection =
                            normalizeVec3(rotateVec3(conjugateQuat(headWorldRotation), toTarget));
                        const float rawYaw = std::atan2(localDirection.x, localDirection.z);
                        const float rawPitch = std::asin(std::clamp(localDirection.y, -1.0f, 1.0f));
                        constexpr float kDegreesToRadians = 0.017453292519943295f;
                        const float maxYaw = (std::isfinite(lookAt->maxYawDegrees)
                                                  ? std::clamp(lookAt->maxYawDegrees, 0.0f, 180.0f)
                                                  : 0.0f) *
                                             kDegreesToRadians;
                        const float maxPitch =
                            (std::isfinite(lookAt->maxPitchDegrees)
                                 ? std::clamp(lookAt->maxPitchDegrees, 0.0f, 180.0f)
                                 : 0.0f) *
                            kDegreesToRadians;
                        const float clampWeight = std::isfinite(lookAt->clampWeight)
                                                      ? std::clamp(lookAt->clampWeight, 0.0f, 1.0f)
                                                      : 1.0f;
                        const float yaw =
                            rawYaw + (std::clamp(rawYaw, -maxYaw, maxYaw) - rawYaw) * clampWeight;
                        const float pitch =
                            rawPitch +
                            (std::clamp(rawPitch, -maxPitch, maxPitch) - rawPitch) * clampWeight;
                        const Vec3 localLook{std::sin(yaw) * std::cos(pitch), std::sin(pitch),
                                             std::cos(yaw) * std::cos(pitch)};
                        const Vec3 lookDirection =
                            normalizeVec3(rotateVec3(headWorldRotation, localLook));
                        const auto poseWeight = [](const float value, const float fallback) {
                            return std::isfinite(value) ? std::clamp(value, 0.0f, 1.0f) : fallback;
                        };
                        const float bodyWeight =
                            poseWeight(lookAt->bodyWeight, 0.0f) * targetWeight;
                        const float headWeight =
                            poseWeight(lookAt->headWeight, 0.0f) * targetWeight;
                        const float eyesWeight =
                            poseWeight(lookAt->eyesWeight, 0.0f) * targetWeight;
                        bool applied = false;
                        bool poseValid = true;

                        if (bodyWeight > 0.0f) {
                            constexpr std::array<AnimationBoneRole, 4> kBodyRoles{
                                AnimationBoneRole::Hips, AnimationBoneRole::Spine,
                                AnimationBoneRole::Chest, AnimationBoneRole::Neck};
                            constexpr std::array<float, 4> kBodyShares{0.2f, 0.3f, 0.3f, 0.2f};
                            std::array<std::int32_t, 4> bodyIndices{-1, -1, -1, -1};
                            float presentShare = 0.0f;
                            for (std::size_t body = 0; body < kBodyRoles.size(); ++body) {
                                bodyIndices[body] = roleIndex(cache.rigIndices, kBodyRoles[body]);
                                if (bodyIndices[body] >= 0) {
                                    presentShare += kBodyShares[body];
                                }
                            }
                            if (presentShare > 0.0f) {
                                const Vec3 headForward =
                                    normalizeVec3(rotateVec3(headWorldRotation, forward));
                                const Quat bodyDelta = slerpQuat(
                                    Quat::identity(),
                                    fromToRotationQuat(headForward, lookDirection), bodyWeight);
                                for (std::size_t body = 0; body < kBodyRoles.size(); ++body) {
                                    if (bodyIndices[body] < 0) {
                                        continue;
                                    }
                                    const std::size_t boneIndex =
                                        static_cast<std::size_t>(bodyIndices[body]);
                                    const Quat localDelta =
                                        slerpQuat(Quat::identity(), bodyDelta,
                                                  kBodyShares[body] / presentShare);
                                    const std::int32_t parent = skeleton.bones[boneIndex].parent;
                                    const Quat parentWorld =
                                        parent >= 0
                                            ? normalizeQuat(
                                                  worldPose
                                                      .rotations[static_cast<std::size_t>(parent)])
                                            : Quat::identity();
                                    const Quat localSpace = multiplyQuat(
                                        multiplyQuat(conjugateQuat(parentWorld), localDelta),
                                        parentWorld);
                                    pose.locals[boneIndex].rotation = normalizeQuat(
                                        multiplyQuat(localSpace, pose.locals[boneIndex].rotation));
                                }
                                applied = true;
                                if (!buildPoseWorld(skeleton, pose, worldPose, &poseError)) {
                                    ++stats.ikFailures;
                                    stats.lastIKIssue = AnimationIKIssue::InvalidSkeletonPose;
                                    noteError(firstError, poseError);
                                    poseValid = false;
                                }
                            }
                        }

                        bool headApplied = false;
                        if (poseValid && headWeight > 0.0f) {
                            const Quat currentHeadWorld =
                                normalizeQuat(worldPose.rotations[headIndex]);
                            const Vec3 headLocalLook = normalizeVec3(
                                rotateVec3(conjugateQuat(currentHeadWorld), lookDirection));
                            const Quat weighted =
                                slerpQuat(Quat::identity(),
                                          fromToRotationQuat(forward, headLocalLook), headWeight);
                            pose.locals[headIndex].rotation = normalizeQuat(
                                multiplyQuat(pose.locals[headIndex].rotation, weighted));
                            applied = true;
                            headApplied = true;
                        }

                        if (poseValid && eyesWeight > 0.0f) {
                            if (headApplied &&
                                !buildPoseWorld(skeleton, pose, worldPose, &poseError)) {
                                ++stats.ikFailures;
                                stats.lastIKIssue = AnimationIKIssue::InvalidSkeletonPose;
                                noteError(firstError, poseError);
                                poseValid = false;
                            }
                            constexpr std::array<AnimationBoneRole, 2> kEyeRoles{
                                AnimationBoneRole::LeftEye, AnimationBoneRole::RightEye};
                            if (poseValid) {
                                for (const AnimationBoneRole role : kEyeRoles) {
                                    const std::int32_t eyeBone = roleIndex(cache.rigIndices, role);
                                    if (eyeBone < 0) {
                                        continue;
                                    }
                                    const std::size_t eyeIndex = static_cast<std::size_t>(eyeBone);
                                    const Vec3 eyeToTarget =
                                        subVec3(targetPose, worldPose.positions[eyeIndex]);
                                    if (lengthVec3(eyeToTarget) <= 1.0e-6f) {
                                        continue;
                                    }
                                    const Vec3 eyeLook = normalizeVec3(rotateVec3(
                                        conjugateQuat(normalizeQuat(worldPose.rotations[eyeIndex])),
                                        eyeToTarget));
                                    const Quat weighted =
                                        slerpQuat(Quat::identity(),
                                                  fromToRotationQuat(forward, eyeLook), eyesWeight);
                                    pose.locals[eyeIndex].rotation = normalizeQuat(
                                        multiplyQuat(pose.locals[eyeIndex].rotation, weighted));
                                    applied = true;
                                }
                            }
                        }

                        if (applied) {
                            ++stats.ikChains;
                        }
                    }
                }
            }
        }

        if (const AnimationFootIK* foot = world.registry().try_get<AnimationFootIK>(entity);
            foot != nullptr && foot->enabled) {
            const auto clampFootWeight = [](const float value) {
                return std::isfinite(value) ? std::clamp(value, 0.0f, 1.0f) : 0.0f;
            };
            const float footWeight = clampFootWeight(foot->weight);
            const float hipOffset = std::isfinite(foot->hipOffset) ? foot->hipOffset : 0.0f;
            const std::int32_t hips = roleIndex(cache.rigIndices, AnimationBoneRole::Hips);
            const float hipWeight =
                footWeight * std::max(clampFootWeight(foot->left.positionWeight),
                                      clampFootWeight(foot->right.positionWeight));
            const bool footBudgetAvailable = ikChainBudget == 0 || stats.ikChains < ikChainBudget;
            if (hips >= 0 && hipOffset != 0.0f && hipWeight > 0.0f && footBudgetAvailable) {
                pose.locals[static_cast<std::size_t>(hips)].translation.y -= hipOffset * hipWeight;
            }
            const auto solveFoot = [&](const AnimationBoneRole upper, const AnimationBoneRole lower,
                                       const AnimationBoneRole end,
                                       const AnimationIKTarget& target) {
                const std::int32_t endIndex = roleIndex(cache.rigIndices, end);
                Vec3 poseTarget{};
                float targetWeight = 0.0f;
                FootRotationTarget rotationTarget;
                std::string targetError;
                if (!resolveFootTarget(*foot, target, groundQuery, world, entity, skeleton, pose,
                                       endIndex, ownerPosition, ownerRotation, poseTarget,
                                       targetWeight, rotationTarget, stats, &targetError)) {
                    if (!targetError.empty()) {
                        ++stats.ikFailures;
                        noteError(firstError, targetError);
                    }
                    return;
                }
                if (!solveChain(upper, lower, end, poseTarget, targetWeight)) {
                    return;
                }
                std::string rotationError;
                if (!applyFootRotation(pose, skeleton, endIndex, ownerRotation, rotationTarget,
                                       &rotationError)) {
                    ++stats.ikFailures;
                    stats.lastIKIssue = AnimationIKIssue::InvalidSkeletonPose;
                    noteError(firstError, rotationError);
                }
            };
            solveFoot(AnimationBoneRole::LeftUpperLeg, AnimationBoneRole::LeftLowerLeg,
                      AnimationBoneRole::LeftFoot, foot->left);
            solveFoot(AnimationBoneRole::RightUpperLeg, AnimationBoneRole::RightLowerLeg,
                      AnimationBoneRole::RightFoot, foot->right);
        }

        if (const AnimationHandIK* hand = world.registry().try_get<AnimationHandIK>(entity);
            hand != nullptr && hand->enabled) {
            const float handWeight = std::clamp(hand->weight, 0.0f, 1.0f);
            const auto solveHand = [&](const AnimationBoneRole upper, const AnimationBoneRole lower,
                                       const AnimationBoneRole end,
                                       const AnimationIKTarget& target) {
                Vec3 poseTarget{};
                float targetWeight = 0.0f;
                if (!resolveTargetPose(target, world, ownerPosition, ownerRotation, poseTarget,
                                       targetWeight)) {
                    return;
                }
                solveChain(upper, lower, end, poseTarget, handWeight * targetWeight);
            };
            solveHand(AnimationBoneRole::LeftUpperArm, AnimationBoneRole::LeftLowerArm,
                      AnimationBoneRole::LeftHand, hand->left);
            solveHand(AnimationBoneRole::RightUpperArm, AnimationBoneRole::RightLowerArm,
                      AnimationBoneRole::RightHand, hand->right);
        }
    }

    void pinClip(const asset::AssetGuid& guid, const std::uint64_t currentFrame) {
        if (const auto found = clips.find(guid); found != clips.end()) {
            found->second.pinnedFrame = currentFrame;
        }
    }

    void ensureDecodeWorkers() {
        std::lock_guard<std::mutex> lock(decodeMutex);
        while (decodeWorkers.size() < decodeWorkerTarget) {
            decodeWorkers.emplace_back([this]() { decodeWorker(); });
        }
    }

    std::future<animation::AnimationClip::DecodeResult>
    enqueueDecode(std::vector<std::byte> bytes) {
        std::promise<animation::AnimationClip::DecodeResult> promise;
        std::future<animation::AnimationClip::DecodeResult> future = promise.get_future();
        ensureDecodeWorkers();
        {
            std::lock_guard<std::mutex> lock(decodeMutex);
            decodeTasks.push_back(DecodeTask{std::move(bytes), std::move(promise)});
        }
        decodeCv.notify_one();
        return future;
    }

    void decodeWorker() {
        for (;;) {
            DecodeTask task;
            {
                std::unique_lock<std::mutex> lock(decodeMutex);
                decodeCv.wait(lock, [this]() { return decodeStopping || !decodeTasks.empty(); });
                if (decodeStopping && decodeTasks.empty()) {
                    return;
                }
                task = std::move(decodeTasks.front());
                decodeTasks.pop_front();
            }
            animation::AnimationClip::DecodeResult result;
            const auto start = std::chrono::steady_clock::now();
            try {
                result.clip = animation::AnimationClip::decode(task.bytes, &result.error);
            } catch (const std::exception& exception) {
                result.error = exception.what();
            } catch (...) {
                result.error = "animation clip decode failed";
            }
            result.decodeMs =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                    .count();
            task.promise.set_value(std::move(result));
        }
    }

    void stopDecodeWorkers() {
        {
            std::lock_guard<std::mutex> lock(decodeMutex);
            decodeStopping = true;
        }
        decodeCv.notify_all();
        for (std::thread& worker : decodeWorkers) {
            if (worker.joinable()) {
                worker.join();
            }
        }
        decodeWorkers.clear();
        {
            std::lock_guard<std::mutex> lock(decodeMutex);
            decodeStopping = false;
        }
    }

    ~Impl() { stopDecodeWorkers(); }

    bool overClipBudget(const std::size_t count, const std::size_t bytes) const noexcept {
        return (clipCacheBudgetBytes != 0 && bytes > clipCacheBudgetBytes) ||
               (clipCacheBudgetClips != 0 && count > clipCacheBudgetClips);
    }

    void trimClipCache(const std::uint64_t currentFrame) {
        for (;;) {
            std::size_t count = 0;
            std::size_t bytes = 0;
            std::uint64_t oldestFrame = std::numeric_limits<std::uint64_t>::max();
            auto victim = clips.end();
            for (auto it = clips.begin(); it != clips.end(); ++it) {
                const ClipRecord& record = it->second;
                if (record.clip == nullptr) {
                    continue;
                }
                ++count;
                bytes += record.bytes;
                if (record.lastUsedFrame != currentFrame && record.pinnedFrame != currentFrame &&
                    record.lastUsedFrame < oldestFrame) {
                    oldestFrame = record.lastUsedFrame;
                    victim = it;
                }
            }
            if (!overClipBudget(count, bytes) || victim == clips.end()) {
                stats.residentClips = count;
                stats.streamingBytes = bytes;
                return;
            }
            if (victim->second.handle.valid() && assets != nullptr) {
                assets->release(victim->second.handle);
            }
            clips.erase(victim);
            ++clipGeneration;
            ++stats.evictedClips;
        }
    }

    struct ControllerAsset {
        AnimationGraph graph;
        std::vector<asset::AssetGuid> clips;
        asset::AssetHandle handle{};
        std::uint64_t bytesHash = 0;
        std::uint64_t revision = 0;
        bool ready = false;
        bool failed = false;
    };

    struct ControllerRuntime {
        AnimationGraph graph;
        asset::AssetGuid source{};
        std::uint64_t revision = 0;
        std::uint64_t frame = 0;
    };

    AnimationGraph* scriptGraph(World& world, const PersistentId entityId) {
        const entt::entity entity = world.lookup(entityId);
        if (entity == entt::null) {
            return nullptr;
        }
        AnimationPlayer* player = world.registry().try_get<AnimationPlayer>(entity);
        if (player == nullptr) {
            return nullptr;
        }
        AnimationGraph* graph = world.registry().try_get<AnimationGraph>(entity);
        if (const AnimatorController* controller =
                world.registry().try_get<AnimatorController>(entity);
            controller != nullptr && controller->enabled && controller->controller.valid()) {
            if (AnimationGraph* controllerGraphValue =
                    controllerGraph(entity, controller->controller, *player, frame);
                controllerGraphValue != nullptr) {
                graph = controllerGraphValue;
            }
        }
        if (graph != nullptr) {
            initializeGraphParameters(*graph);
        }
        return graph;
    }

    AnimationGraph* controllerGraph(const entt::entity entity, const asset::AssetGuid& guid,
                                    AnimationPlayer& player, const std::uint64_t currentFrame) {
        if (assets == nullptr || !guid.valid()) {
            return nullptr;
        }
        ControllerAsset& asset = controllers[guid];
        const auto runtimeGraph = [&]() -> AnimationGraph* {
            if (!asset.ready) {
                return nullptr;
            }
            ControllerRuntime& runtime = controllerRuntime[entity];
            if (runtime.revision != asset.revision || !(runtime.source == guid)) {
                runtime.graph = asset.graph;
                runtime.revision = asset.revision;
                runtime.source = guid;
            }
            runtime.frame = currentFrame;
            if (!(player.clips == asset.clips)) {
                player.clips = asset.clips;
            }
            return &runtime.graph;
        };
        if (!asset.handle.valid() && !asset.failed) {
            const std::optional<asset::AssetInfo> info = assets->findByGuid(guid);
            if (!info) {
                asset.failed = true;
                return runtimeGraph();
            }
            if (info->type != "RawFileAsset") {
                asset.failed = true;
                return runtimeGraph();
            }
            asset.handle = assets->load(info->address, asset::AssetKind::Raw);
            if (!asset.handle.valid()) {
                asset.failed = true;
                return runtimeGraph();
            }
        }
        if (asset.handle.valid()) {
            const asset::AssetState state = assets->state(asset.handle);
            if (state == asset::AssetState::Ready) {
                const std::span<const std::byte> bytes = assets->bytes(asset.handle);
                const std::uint64_t hash = fnv1a64(bytes);
                if (!asset.ready || hash != asset.bytesHash) {
                    AnimatorControllerAsset parsed;
                    const std::string_view text(reinterpret_cast<const char*>(bytes.data()),
                                                bytes.size());
                    std::string error;
                    if (!parseAnimatorController(text, parsed, &error)) {
                        asset.failed = true;
                        asset.ready = false;
                        assets->release(asset.handle);
                        asset.handle = {};
                        return nullptr;
                    }
                    asset.graph = std::move(parsed.graph);
                    asset.clips = std::move(parsed.clips);
                    asset.bytesHash = hash;
                    ++asset.revision;
                    asset.ready = true;
                    asset.failed = false;
                }
                assets->release(asset.handle);
                asset.handle = {};
            } else if (state == asset::AssetState::Failed || state == asset::AssetState::Invalid) {
                assets->release(asset.handle);
                asset.handle = {};
                asset.failed = true;
            } else {
                return runtimeGraph();
            }
        }
        return runtimeGraph();
    }

    asset::AssetService* assets = nullptr;
    AnimationGroundQuery* groundQuery = nullptr;
    Vec3 viewPosition{};
    bool hasViewPosition = false;
    std::size_t ikChainBudget = 0;
    std::size_t clipCacheBudgetBytes = 0;
    std::size_t clipCacheBudgetClips = 0;
    std::size_t decodeBudgetClips = 0;
    std::size_t decodeInstalls = 0;
    AnimatorStats stats;
    std::unordered_map<asset::AssetGuid, ClipRecord, AssetGuidHash> clips;
    std::vector<AnimationEvent> pendingEvents;
    std::unordered_map<asset::AssetGuid, ControllerAsset, AssetGuidHash> controllers;
    std::unordered_map<entt::entity, ControllerRuntime> controllerRuntime;
    std::unordered_map<entt::entity, SkeletonCache> skeletons;
    std::size_t skeletonReserve = 0;
    std::uint64_t frame = 0;
    std::uint64_t clipGeneration = 0;
    std::mutex decodeMutex;
    std::condition_variable decodeCv;
    std::deque<DecodeTask> decodeTasks;
    std::vector<std::thread> decodeWorkers;
    std::size_t decodeWorkerTarget = 1;
    bool decodeStopping = false;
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

void AnimatorSystem::setGroundQuery(AnimationGroundQuery* query) noexcept {
    impl_->groundQuery = query;
}

void AnimatorSystem::setIKChainBudget(const std::size_t maxChains) noexcept {
    impl_->ikChainBudget = maxChains;
}

std::size_t AnimatorSystem::ikChainBudget() const noexcept { return impl_->ikChainBudget; }

void AnimatorSystem::setClipCacheBudget(const std::size_t maxBytes,
                                        const std::size_t maxClips) noexcept {
    impl_->clipCacheBudgetBytes = maxBytes;
    impl_->clipCacheBudgetClips = maxClips;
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
    record.bytes = record.clip->memoryBytes();
    record.lastUsedFrame = impl_->frame;
    record.pinnedFrame = impl_->frame;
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

bool AnimatorSystem::decodeClipAsync(asset::AssetGuid guid, std::vector<std::byte> bytes,
                                     std::string* error) {
    if (!guid.valid()) {
        return fail(error, "animation clip guid is invalid");
    }
    if (bytes.empty()) {
        return fail(error, "animation clip data is empty");
    }
    if (auto found = impl_->clips.find(guid); found != impl_->clips.end()) {
        if (found->second.handle.valid() && impl_->assets != nullptr) {
            impl_->assets->release(found->second.handle);
        }
        impl_->clips.erase(found);
    }
    ClipRecord record;
    record.decodeFuture = impl_->enqueueDecode(std::move(bytes));
    record.lastUsedFrame = impl_->frame;
    record.pinnedFrame = impl_->frame;
    impl_->clips.emplace(guid, std::move(record));
    ++impl_->clipGeneration;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void AnimatorSystem::setDecodeWorkerCount(const std::size_t workers) noexcept {
    const std::size_t target = workers == 0 ? 1 : workers;
    if (impl_->decodeWorkerTarget == target && impl_->decodeWorkers.size() == target) {
        return;
    }
    impl_->stopDecodeWorkers();
    impl_->decodeWorkerTarget = target;
}

std::size_t AnimatorSystem::decodeWorkerCount() const noexcept { return impl_->decodeWorkerTarget; }

void AnimatorSystem::setDecodeBudget(const std::size_t maxClipsPerUpdate) noexcept {
    impl_->decodeBudgetClips = maxClipsPerUpdate;
}

std::size_t AnimatorSystem::decodeBudget() const noexcept { return impl_->decodeBudgetClips; }

void AnimatorSystem::setViewPosition(const Vec3 position) noexcept {
    impl_->viewPosition = position;
    impl_->hasViewPosition = true;
}

void AnimatorSystem::clearViewPosition() noexcept {
    impl_->viewPosition = {};
    impl_->hasViewPosition = false;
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
    for (auto& [key, record] : impl_->controllers) {
        (void)key;
        if (record.handle.valid() && impl_->assets != nullptr) {
            impl_->assets->release(record.handle);
        }
    }
    impl_->controllers.clear();
    impl_->controllerRuntime.clear();
    ++impl_->clipGeneration;
}

bool AnimatorSystem::update(World& world, float frameDt, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    impl_->stats = {};
    std::string firstError;

    entt::registry& registry = world.registry();
    const std::uint64_t frame = ++impl_->frame;
    impl_->decodeInstalls = 0;
    const auto view = registry.view<AnimationPlayer>();
    if (view.size() > impl_->skeletonReserve) {
        impl_->skeletons.reserve(view.size());
        impl_->skeletonReserve = view.size();
    }
    for (const entt::entity entity : view) {
        float dt = frameDt;
        ++impl_->stats.animators;
        AnimationPlayer& player = view.get<AnimationPlayer>(entity);
        AnimationGraph* graph = registry.try_get<AnimationGraph>(entity);
        if (const AnimatorController* controller = registry.try_get<AnimatorController>(entity);
            controller != nullptr && controller->enabled && controller->controller.valid()) {
            if (AnimationGraph* controllerGraph =
                    impl_->controllerGraph(entity, controller->controller, player, frame);
                controllerGraph != nullptr) {
                graph = controllerGraph;
            }
        }
        for (const asset::AssetGuid& guid : player.clips) {
            impl_->pinClip(guid, frame);
        }
        const SkinBinding* binding = registry.try_get<SkinBinding>(entity);
        MorphWeights* morph = registry.try_get<MorphWeights>(entity);

        if (player.clips.empty()) {
            ++impl_->stats.missingClips;
            continue;
        }
        const bool graphActive = graph != nullptr && graph->enabled;
        AnimationBlendTree* blendTree = registry.try_get<AnimationBlendTree>(entity);
        const bool blendTreeActive = !graphActive && blendTree != nullptr && blendTree->enabled;
        AnimationStateMachine* machine = registry.try_get<AnimationStateMachine>(entity);
        const bool stateMachineActive = !graphActive && machine != nullptr && machine->enabled;
        if (blendTreeActive && stateMachineActive) {
            ++impl_->stats.failed;
            noteError(&firstError, "animation blend tree cannot run with an active state machine");
            continue;
        }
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
        if (!blendTreeActive &&
            (player.clipIndex < 0 ||
             static_cast<std::size_t>(player.clipIndex) >= player.clips.size())) {
            ++impl_->stats.failed;
            noteError(&firstError, "animation player clip index is out of range");
            continue;
        }

        Impl::SkeletonCache* cache = nullptr;
        auto cached = impl_->skeletons.find(entity);
        const bool jointsMatch = cached != impl_->skeletons.end() &&
                                 (binding != nullptr ? cached->second.joints == binding->joints
                                                     : cached->second.joints.empty());
        if (jointsMatch) {
            cache = &cached->second;
        }

        std::uint32_t lodStride = 1;
        if (const AnimationLOD* lod = registry.try_get<AnimationLOD>(entity);
            lod != nullptr && lod->enabled && impl_->hasViewPosition) {
            Vec3 origin{};
            bool hasOrigin = false;
            if (const LocalTransform* owner = registry.try_get<LocalTransform>(entity);
                owner != nullptr) {
                origin = owner->position;
                hasOrigin = true;
            } else if (binding != nullptr && !binding->joints.empty()) {
                const entt::entity joint = world.lookup(binding->joints.front());
                if (const LocalTransform* transform = registry.try_get<LocalTransform>(joint);
                    transform != nullptr) {
                    origin = transform->position;
                    hasOrigin = true;
                }
            }
            if (hasOrigin) {
                const float distance = lengthVec3(subVec3(origin, impl_->viewPosition));
                AnimationLODPlan plan = planAnimationLOD(*lod, distance, cache != nullptr,
                                                         cache != nullptr ? cache->lodLevel : 0);
                if (cache == nullptr) {
                    plan.stride = 1;
                }
                if (plan.cull) {
                    if (cache != nullptr) {
                        cache->frame = frame;
                        cache->lodPendingDt = 0.0f;
                        cache->lodLevel = plan.level;
                    }
                    ++impl_->stats.lodSkipped;
                    continue;
                }
                if (plan.stride > 1 &&
                    (frame + animationLODPhase(entity, plan.stride)) % plan.stride != 0) {
                    if (cache != nullptr) {
                        cache->frame = frame;
                        cache->lodPendingDt += std::isfinite(dt) ? dt : 0.0f;
                        cache->lodLevel = plan.level;
                    }
                    ++impl_->stats.lodSkipped;
                    continue;
                }
                lodStride = plan.stride;
                if (plan.stride > 1) {
                    ++impl_->stats.lodReduced;
                } else {
                    ++impl_->stats.lodFull;
                }
                if (cache != nullptr) {
                    if (std::isfinite(cache->lodPendingDt) && cache->lodPendingDt != 0.0f) {
                        dt += cache->lodPendingDt;
                    }
                    cache->lodPendingDt = 0.0f;
                    cache->lodLevel = plan.level;
                }
            } else {
                ++impl_->stats.lodFull;
            }
        }

        if (graphActive) {
            if (binding == nullptr) {
                ++impl_->stats.failed;
                noteError(&firstError, "animation graph requires a skin binding");
                continue;
            }
            if (graph->layers.empty()) {
                ++impl_->stats.failed;
                noteError(&firstError, "animation graph has no layers");
                continue;
            }

            if (cache == nullptr) {
                Impl::SkeletonCache next;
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
                next.frame = frame;
                if (cached != impl_->skeletons.end()) {
                    cached->second = std::move(next);
                    cache = &cached->second;
                } else {
                    cache = &impl_->skeletons.emplace(entity, std::move(next)).first->second;
                }
            } else {
                cache->frame = frame;
            }

            cache->blendTreeActive = false;
            cache->hasBlendPrevious = false;
            cache->hasBlendDominantPrevious = false;
            cache->blendDominantGuid = {};
            cache->transition = {};
            cache->layerSamples.resize(graph->layers.size());
            cache->graphTransitions.resize(graph->layers.size());
            cache->graphLayerPoses.resize(graph->layers.size());
            cache->graphLayerPoseValid.resize(graph->layers.size(), 0);
            const animation::Skeleton& skeleton = cache->skeleton;
            animation::Pose& pose = cache->sampledPose;
            const float graphSpeed = std::isfinite(player.speed) ? player.speed : 1.0f;
            bool baseSampled = false;
            bool graphAborted = false;
            asset::AssetGuid baseGuid{};
            bool baseLooped = false;
            bool baseBlendTree = false;
            float baseRawEnd = 0.0f;
            float baseSpeed = 0.0f;
            initializeGraphParameters(*graph);
            for (std::size_t layerIndex = 0; layerIndex < graph->layers.size(); ++layerIndex) {
                AnimationGraphLayer& layer = graph->layers[layerIndex];
                LayerSample& sample = cache->layerSamples[layerIndex];
                Impl::GraphTransitionCache& transition = cache->graphTransitions[layerIndex];
                const bool layerHadPose = cache->graphLayerPoseValid[layerIndex] != 0;
                sample.clip = nullptr;
                sample.guid = {};
                sample.time = 0.0f;
                sample.weight = 0.0f;
                sample.additive = false;
                sample.hasPose = false;
                sample.boneMask = &layer.boneMask;
                if (layer.states.empty()) {
                    ++impl_->stats.failed;
                    noteError(&firstError, "animation graph layer has no states");
                    graphAborted = true;
                    break;
                }

                float layerWeight =
                    std::isfinite(layer.weight) ? std::clamp(layer.weight, 0.0f, 1.0f) : 0.0f;
                if (!std::isfinite(layer.fadeSpeed)) {
                    layer.fadeSpeed = 0.0f;
                }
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

                for (std::size_t attempt = 0; attempt < 2; ++attempt) {
                    if (layer.currentState < 0 ||
                        static_cast<std::size_t>(layer.currentState) >= layer.states.size()) {
                        layer.currentState = layer.defaultState;
                    }
                    if (layer.currentState < 0 ||
                        static_cast<std::size_t>(layer.currentState) >= layer.states.size()) {
                        layer.currentState = 0;
                    }
                    AnimationGraphState& state =
                        layer.states[static_cast<std::size_t>(layer.currentState)];
                    asset::AssetGuid guid{};
                    animation::AnimationClip* clip = nullptr;
                    float stateDuration = 0.0f;
                    std::string clipError;
                    const ClipLoadStatus status =
                        impl_->prepareGraphState(state, player, *cache, cache->blendClips, guid,
                                                 clip, stateDuration, clipError);
                    if (status == ClipLoadStatus::Pending) {
                        ++impl_->stats.pendingClips;
                        graphAborted = true;
                        break;
                    }
                    if (status == ClipLoadStatus::Missing) {
                        ++impl_->stats.missingClips;
                        graphAborted = true;
                        break;
                    }
                    if (status == ClipLoadStatus::Failed) {
                        ++impl_->stats.failed;
                        noteError(&firstError, clipError);
                        graphAborted = true;
                        break;
                    }

                    const float stateSpeed = std::isfinite(state.speed) ? state.speed : 0.0f;
                    const float advanceDt = attempt == 0 ? dt : 0.0f;
                    const float previousLayerTime = layer.time;
                    const ClipTimeStep step =
                        advanceTimeForLength(stateDuration, layer.time, advanceDt,
                                             graphSpeed * stateSpeed, player.playing, state.loop);
                    layer.time = step.time;
                    if (layerIndex == 0) {
                        baseLooped = step.looped;
                        baseBlendTree = state.useBlendTree;
                        baseRawEnd = previousLayerTime + advanceDt * graphSpeed * stateSpeed;
                        baseSpeed = graphSpeed * stateSpeed;
                        if (!state.useBlendTree) {
                            player.time = step.time;
                            player.clipIndex = state.clipIndex;
                            baseGuid = guid;
                        }
                    }

                    std::vector<std::uint64_t> layerMarkers;
                    if (attempt == 0 && !state.useBlendTree && clip != nullptr) {
                        fireClipEvents(world, entity, guid, *clip, previousLayerTime, step.time,
                                       graphSpeed * stateSpeed, !layerHadPose,
                                       impl_->stats.eventsFired, &layerMarkers,
                                       &impl_->pendingEvents,
                                       static_cast<std::uint8_t>(layerIndex));
                    }

                    if (attempt == 0) {
                        const float normalized =
                            stateDuration > 0.0f
                                ? (step.looped ? 1.0f
                                               : std::clamp(step.time / stateDuration, 0.0f, 1.0f))
                                : 0.0f;
                        const bool reachedEnd = step.finished || step.looped;
                        const AnimationGraphTransition* selected =
                            findGraphTransition(*graph, layer, layer.currentState, normalized,
                                                reachedEnd, true, layerMarkers);
                        if (selected == nullptr) {
                            selected =
                                findGraphTransition(*graph, layer, layer.currentState, normalized,
                                                    reachedEnd, false, layerMarkers);
                        }
                        if (selected != nullptr) {
                            AnimationGraphState& targetState =
                                layer.states[static_cast<std::size_t>(selected->toState)];
                            asset::AssetGuid targetGuid{};
                            animation::AnimationClip* targetClip = nullptr;
                            std::vector<animation::AnimationClip*> targetTreeClips;
                            float targetDuration = 0.0f;
                            std::string targetError;
                            const ClipLoadStatus targetStatus = impl_->prepareGraphState(
                                targetState, player, *cache, targetTreeClips, targetGuid,
                                targetClip, targetDuration, targetError);
                            if (targetStatus != ClipLoadStatus::Ready) {
                                if (targetStatus == ClipLoadStatus::Pending) {
                                    ++impl_->stats.pendingClips;
                                } else if (targetStatus == ClipLoadStatus::Missing) {
                                    ++impl_->stats.missingClips;
                                } else {
                                    ++impl_->stats.failed;
                                    noteError(&firstError, targetError);
                                }
                                graphAborted = true;
                                break;
                            }
                            const float targetTime =
                                selected->synchronizePhase ? normalized * targetDuration : 0.0f;
                            const float fadeDuration = std::isfinite(selected->fadeDuration)
                                                           ? std::max(selected->fadeDuration, 0.0f)
                                                           : 0.0f;
                            if (layerHadPose) {
                                transition.sourcePose = cache->graphLayerPoses[layerIndex];
                            }
                            transition.elapsed = 0.0f;
                            transition.duration = fadeDuration;
                            transition.active = layerHadPose && fadeDuration > 0.0f;
                            if (transition.active) {
                                ++impl_->stats.transitionsStarted;
                            }
                            layer.currentState = selected->toState;
                            layer.time = targetTime;
                            if (layerIndex == 0) {
                                player.clipIndex = targetState.useBlendTree
                                                       ? targetState.samples.front().clipIndex
                                                       : targetState.clipIndex;
                                player.time = targetTime;
                                player.playing = true;
                                baseGuid =
                                    targetState.useBlendTree ? asset::AssetGuid{} : targetGuid;
                            }
                            consumeGraphTriggers(*graph, *selected);
                            ++impl_->stats.stateTransitions;
                            continue;
                        }
                    }

                    if (!state.loop && step.finished && layerIndex == 0) {
                        player.playing = false;
                    }
                    if (layerWeight <= 0.0f && layerIndex != 0) {
                        break;
                    }

                    if (state.useBlendTree) {
                        AnimationBlendTree tree;
                        tree.enabled = true;
                        tree.mode = state.blendMode;
                        tree.synchronizePhase = state.synchronizePhase;
                        tree.samples = state.samples;
                        const auto parameterValue = [graph](const std::int32_t index) {
                            if (index < 0 ||
                                static_cast<std::size_t>(index) >= graph->parameterValues.size()) {
                                return 0.0f;
                            }
                            const float value =
                                graph->parameterValues[static_cast<std::size_t>(index)];
                            return std::isfinite(value) ? value : 0.0f;
                        };
                        tree.parameterX = parameterValue(state.blendParameterX);
                        tree.parameterY = parameterValue(state.blendParameterY);
                        std::string weightError;
                        if (!computeBlendContributions(tree, cache->blendOrder,
                                                       cache->blendContributions, &weightError)) {
                            ++impl_->stats.failed;
                            noteError(&firstError, weightError);
                            graphAborted = true;
                            break;
                        }
                        const float phase =
                            stateDuration > 0.0f
                                ? (step.looped ? 1.0f
                                               : std::clamp(step.time / stateDuration, 0.0f, 1.0f))
                                : 0.0f;
                        bool sampledAny = false;
                        float cumulativeWeight = 0.0f;
                        std::size_t dominant = 0;
                        float dominantWeight = -1.0f;
                        for (std::size_t index = 0; index < cache->blendContributions.size();
                             ++index) {
                            BlendContribution& contribution = cache->blendContributions[index];
                            if (contribution.weight <= 0.0f) {
                                continue;
                            }
                            animation::AnimationClip* sampleClip =
                                cache->blendClips[static_cast<std::size_t>(
                                    contribution.sampleIndex)];
                            const float clipDuration = sampleClip->duration();
                            float sampleTime = clipDuration > 0.0f
                                                   ? std::fmod(phase * clipDuration, clipDuration)
                                                   : 0.0f;
                            if (sampleTime < 0.0f) {
                                sampleTime += clipDuration;
                            }
                            contribution.time = sampleTime;
                            animation::AnimationClip::Sampler* sampler = impl_->samplerFor(
                                *cache,
                                player.clips[static_cast<std::size_t>(
                                    state
                                        .samples[static_cast<std::size_t>(contribution.sampleIndex)]
                                        .clipIndex)],
                                *sampleClip, skeleton, &clipError);
                            animation::Pose& target =
                                sampledAny ? cache->graphTreeScratchPose : cache->graphTreePose;
                            if (sampler == nullptr ||
                                !sampleClip->sample(*sampler, sampleTime, target, &clipError) ||
                                !target.matches(skeleton)) {
                                ++impl_->stats.failed;
                                noteError(&firstError, clipError.empty()
                                                           ? "animation graph blend sample failed"
                                                           : clipError);
                                graphAborted = true;
                                break;
                            }
                            if (!sampledAny) {
                                sampledAny = true;
                                cumulativeWeight = contribution.weight;
                            } else {
                                cumulativeWeight += contribution.weight;
                                blendPose(target, cache->graphTreePose,
                                          1.0f - contribution.weight / cumulativeWeight);
                            }
                            if (contribution.weight > dominantWeight) {
                                dominantWeight = contribution.weight;
                                dominant = index;
                            }
                        }
                        if (graphAborted) {
                            break;
                        }
                        if (!sampledAny) {
                            ++impl_->stats.failed;
                            noteError(&firstError, "animation graph blend tree has no samples");
                            graphAborted = true;
                            break;
                        }
                        const BlendContribution& dominantContribution =
                            cache->blendContributions[dominant];
                        const AnimationBlendSample& dominantSample =
                            state.samples[static_cast<std::size_t>(
                                dominantContribution.sampleIndex)];
                        sample.pose = cache->graphTreePose;
                        sample.clip = cache->blendClips[static_cast<std::size_t>(
                            dominantContribution.sampleIndex)];
                        sample.guid =
                            player.clips[static_cast<std::size_t>(dominantSample.clipIndex)];
                        sample.time = dominantContribution.time;
                        if (layerIndex == 0) {
                            player.clipIndex = dominantSample.clipIndex;
                            player.time = step.time;
                            baseGuid = sample.guid;
                        }
                        impl_->stats.blendTreeSamples += cache->blendContributions.size();
                    } else {
                        animation::AnimationClip::Sampler* sampler =
                            impl_->samplerFor(*cache, guid, *clip, skeleton, &clipError);
                        if (sampler == nullptr ||
                            !clip->sample(*sampler, step.time, sample.pose, &clipError) ||
                            !sample.pose.matches(skeleton)) {
                            ++impl_->stats.failed;
                            noteError(&firstError, clipError.empty()
                                                       ? "animation graph clip sample failed"
                                                       : clipError);
                            graphAborted = true;
                            break;
                        }
                        sample.clip = clip;
                        sample.guid = guid;
                        sample.time = step.time;
                    }
                    sample.weight = layerWeight;
                    sample.additive = layer.additive;
                    sample.hasPose = true;
                    ++impl_->stats.layersSampled;
                    animation::Pose& layerPose = cache->graphLayerPoses[layerIndex];
                    if (transition.active) {
                        if (std::isfinite(dt)) {
                            transition.elapsed += std::abs(dt);
                        }
                        const float fade =
                            transition.duration > 0.0f
                                ? std::clamp(transition.elapsed / transition.duration, 0.0f, 1.0f)
                                : 1.0f;
                        layerPose = sample.pose;
                        blendPose(transition.sourcePose, layerPose, fade);
                        if (fade >= 1.0f) {
                            transition.active = false;
                            ++impl_->stats.transitionsCompleted;
                        }
                    } else {
                        layerPose = sample.pose;
                    }
                    cache->graphLayerPoseValid[layerIndex] = 1;
                    if (layerIndex == 0) {
                        pose = layerPose;
                        baseSampled = true;
                    } else {
                        blendLayerPose(pose, layerPose, layerWeight, layer.additive, layer.boneMask,
                                       impl_->stats.layerBonesBlended);
                    }
                    break;
                }
                if (graphAborted) {
                    break;
                }
            }
            if (graphAborted || !baseSampled) {
                continue;
            }

            LocalTransform* ownerTransform = registry.try_get<LocalTransform>(entity);
            std::int32_t rootBone = -1;
            for (std::size_t index = 0; index < skeleton.bones.size(); ++index) {
                if (skeleton.bones[index].parent < 0) {
                    rootBone = static_cast<std::int32_t>(index);
                    break;
                }
            }
            bool wroteAll = true;
            for (std::size_t index = 0; index < pose.locals.size(); ++index) {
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
                const animation::Pose::Local& local = pose.locals[index];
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

            LayerSample& baseSample = cache->layerSamples.front();
            if (!baseBlendTree && baseSample.hasPose && baseSample.clip != nullptr) {
                if (player.applyRootMotion && ownerTransform != nullptr && player.playing &&
                    dt != 0.0f && baseSpeed != 0.0f && rootBone >= 0 &&
                    cache->hasGraphRootPrevious &&
                    cache->graphRootPreviousClip == baseSample.guid) {
                    animation::AnimationClip::Sampler* rootSampler = impl_->samplerFor(
                        *cache, baseSample.guid, *baseSample.clip, skeleton, &firstError);
                    animation::RootMotionDelta delta;
                    std::string rootMotionError;
                    const bool extracted =
                        rootSampler != nullptr &&
                        (baseLooped
                             ? extractLoopedRootMotion(*baseSample.clip, *rootSampler, skeleton,
                                                       rootBone, cache->graphRootPreviousPose,
                                                       baseSample.pose, baseRawEnd, baseSample.time,
                                                       baseSpeed, delta, &rootMotionError)
                             : animation::extractRootMotion(skeleton, cache->graphRootPreviousPose,
                                                            baseSample.pose, delta, rootBone,
                                                            &rootMotionError));
                    if (!extracted) {
                        ++impl_->stats.failed;
                        noteError(&firstError, rootMotionError.empty()
                                                   ? "animation graph root motion failed"
                                                   : rootMotionError);
                    } else if (delta.hasMotion) {
                        CharacterController* controller =
                            registry.try_get<CharacterController>(entity);
                        if (controller != nullptr) {
                            controller->rootMotionTranslation =
                                Vec3{controller->rootMotionTranslation.x + delta.translation.x,
                                     controller->rootMotionTranslation.y + delta.translation.y,
                                     controller->rootMotionTranslation.z + delta.translation.z};
                            controller->rootMotionRotation = normalizeQuat(
                                multiplyQuat(controller->rootMotionRotation, delta.rotation));
                            controller->hasRootMotion = true;
                        } else {
                            ownerTransform->position =
                                Vec3{ownerTransform->position.x + delta.translation.x,
                                     ownerTransform->position.y + delta.translation.y,
                                     ownerTransform->position.z + delta.translation.z};
                            ownerTransform->rotation = normalizeQuat(
                                multiplyQuat(ownerTransform->rotation, delta.rotation));
                        }
                        ++impl_->stats.rootMotionApplied;
                    }
                }
                cache->graphRootPreviousPose = baseSample.pose;
                cache->graphRootPreviousClip = baseSample.guid;
                cache->hasGraphRootPrevious = true;
            } else {
                cache->hasGraphRootPrevious = false;
            }

            ++impl_->stats.sampled;
            impl_->stats.bonesWritten += pose.locals.size();
            cache->previousPose = pose;
            cache->hasPreviousPose = true;
            cache->hasPreviousSample = true;
            cache->lastTime = player.time;
            cache->activeClip = baseGuid;
            continue;
        }

        if (blendTreeActive) {
            if (binding == nullptr) {
                ++impl_->stats.failed;
                noteError(&firstError, "animation blend tree requires a skin binding");
                continue;
            }
            if (player.sequenceMode != AnimationSequenceMode::Single) {
                ++impl_->stats.failed;
                noteError(&firstError, "animation blend tree cannot run with a clip sequence");
                continue;
            }
            if (!blendTree->synchronizePhase) {
                ++impl_->stats.failed;
                noteError(&firstError, "animation blend tree requires synchronized phases");
                continue;
            }
            if (blendTree->samples.empty()) {
                ++impl_->stats.failed;
                noteError(&firstError, "animation blend tree has no samples");
                continue;
            }

            if (cache == nullptr) {
                Impl::SkeletonCache next;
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
                next.frame = frame;
                if (cached != impl_->skeletons.end()) {
                    cached->second = std::move(next);
                    cache = &cached->second;
                } else {
                    cache = &impl_->skeletons.emplace(entity, std::move(next)).first->second;
                }
            } else {
                cache->frame = frame;
            }

            const animation::Skeleton& skeleton = cache->skeleton;
            cache->blendClips.assign(blendTree->samples.size(), nullptr);
            float treeLength = 0.0f;
            bool ready = true;
            for (std::size_t sampleIndex = 0; sampleIndex < blendTree->samples.size();
                 ++sampleIndex) {
                const AnimationBlendSample& sample = blendTree->samples[sampleIndex];
                if (sample.clipIndex < 0 ||
                    static_cast<std::size_t>(sample.clipIndex) >= player.clips.size()) {
                    ++impl_->stats.failed;
                    noteError(&firstError, "animation blend tree clip index is out of range");
                    ready = false;
                    break;
                }
                if (!std::isfinite(sample.x) || !std::isfinite(sample.y)) {
                    ++impl_->stats.failed;
                    noteError(&firstError, "animation blend tree sample threshold is not finite");
                    ready = false;
                    break;
                }
                const asset::AssetGuid& sampleGuid =
                    player.clips[static_cast<std::size_t>(sample.clipIndex)];
                animation::AnimationClip* sampleClip = nullptr;
                std::string sampleError;
                const ClipLoadStatus sampleStatus =
                    impl_->loadClip(sampleGuid, sampleClip, sampleError);
                if (sampleStatus == ClipLoadStatus::Pending) {
                    ++impl_->stats.pendingClips;
                    ready = false;
                    break;
                }
                if (sampleStatus == ClipLoadStatus::Missing) {
                    ++impl_->stats.missingClips;
                    ready = false;
                    break;
                }
                if (sampleStatus == ClipLoadStatus::Failed) {
                    ++impl_->stats.failed;
                    noteError(&firstError, sampleError);
                    ready = false;
                    break;
                }
                if (!sampleClip->looping()) {
                    ++impl_->stats.failed;
                    noteError(&firstError, "animation blend tree requires looping clips");
                    ready = false;
                    break;
                }
                treeLength = std::max(treeLength, sampleClip->duration());
                cache->blendClips[sampleIndex] = sampleClip;
            }
            if (!ready) {
                continue;
            }
            if (!(treeLength > 0.0f)) {
                ++impl_->stats.failed;
                noteError(&firstError, "animation blend tree has no duration");
                continue;
            }

            std::vector<BlendContribution>& contributions = cache->blendContributions;
            std::string weightError;
            if (!computeBlendContributions(*blendTree, cache->blendOrder, contributions,
                                           &weightError)) {
                ++impl_->stats.failed;
                noteError(&firstError, weightError);
                continue;
            }
            const std::size_t contributing = contributions.size();
            std::size_t dominantIndex = 0;
            for (std::size_t index = 1; index < contributions.size(); ++index) {
                if (contributions[index].weight > contributions[dominantIndex].weight) {
                    dominantIndex = index;
                }
            }

            if (!cache->blendTreeActive) {
                cache->blendTreeActive = true;
                cache->transition = {};
                cache->hasPreviousPose = false;
                cache->hasPreviousSample = false;
                cache->activeClip = {};
                cache->hasBlendPrevious = false;
                cache->blendDominantGuid = {};
                cache->hasBlendDominantPrevious = false;
                cache->applyRootMotion = player.applyRootMotion;
            }

            const float previousTreeTime = std::isfinite(player.time) ? player.time : 0.0f;
            bool looped = false;
            const float nextTreeTime = advanceLoopingTime(treeLength, previousTreeTime, dt,
                                                          player.speed, player.playing, looped);
            const float phase = nextTreeTime / treeLength;

            std::string sampleError;
            animation::Pose& pose = cache->sampledPose;
            float dominantTime = 0.0f;
            float cumulativeWeight = 0.0f;
            bool sampledAll = true;
            for (std::size_t index = 0; index < contributions.size(); ++index) {
                BlendContribution& contribution = contributions[index];
                animation::AnimationClip* sampleClip =
                    cache->blendClips[static_cast<std::size_t>(contribution.sampleIndex)];
                const float duration = sampleClip->duration();
                float sampleTime = duration > 0.0f ? std::fmod(phase * duration, duration) : 0.0f;
                if (sampleTime < 0.0f) {
                    sampleTime += duration;
                }
                contribution.time = sampleTime;
                const asset::AssetGuid& sampleGuid = player.clips[static_cast<std::size_t>(
                    blendTree->samples[static_cast<std::size_t>(contribution.sampleIndex)]
                        .clipIndex)];
                animation::AnimationClip::Sampler* sampler =
                    impl_->samplerFor(*cache, sampleGuid, *sampleClip, skeleton, &sampleError);
                animation::Pose& target = index == 0 ? pose : cache->blendScratchPose;
                if (sampler == nullptr ||
                    !sampleClip->sample(*sampler, sampleTime, target, &sampleError) ||
                    !target.matches(skeleton)) {
                    ++impl_->stats.failed;
                    noteError(&firstError,
                              sampleError.empty() ? "animation blend sample failed" : sampleError);
                    sampledAll = false;
                    break;
                }
                if (index == dominantIndex) {
                    cache->blendDominantPose = target;
                    dominantTime = sampleTime;
                }
                cumulativeWeight += contribution.weight;
                if (index > 0 && cumulativeWeight > 0.0f) {
                    blendPose(target, pose, 1.0f - contribution.weight / cumulativeWeight);
                }
            }
            if (!sampledAll) {
                continue;
            }

            const std::int32_t dominant = contributions[dominantIndex].sampleIndex;
            animation::AnimationClip* dominantClip =
                cache->blendClips[static_cast<std::size_t>(dominant)];
            const asset::AssetGuid dominantGuid = player.clips[static_cast<std::size_t>(
                blendTree->samples[static_cast<std::size_t>(dominant)].clipIndex)];
            const float dominantDuration = dominantClip->duration();

            const float rate = dominantDuration / treeLength;
            LocalTransform* ownerTransform = registry.try_get<LocalTransform>(entity);
            std::int32_t rootBone = -1;
            for (std::size_t index = 0; index < skeleton.bones.size(); ++index) {
                if (skeleton.bones[index].parent < 0) {
                    rootBone = static_cast<std::int32_t>(index);
                    break;
                }
            }
            if (cache->applyRootMotion != player.applyRootMotion) {
                cache->applyRootMotion = player.applyRootMotion;
                cache->hasBlendDominantPrevious = false;
            }
            if (!(cache->blendDominantGuid == dominantGuid)) {
                cache->hasBlendDominantPrevious = false;
            }
            if (player.applyRootMotion && ownerTransform != nullptr && dt != 0.0f &&
                cache->hasBlendDominantPrevious && cache->hasBlendPrevious) {
                const float dominantRawEnd = cache->blendPreviousTime + dt * player.speed * rate;
                const bool dominantLooped =
                    looped || dominantRawEnd < 0.0f || dominantRawEnd > dominantDuration;
                animation::RootMotionDelta delta;
                std::string rootMotionError;
                animation::AnimationClip::Sampler* dominantSampler = impl_->samplerFor(
                    *cache, dominantGuid, *dominantClip, skeleton, &rootMotionError);
                bool extracted = false;
                if (dominantSampler != nullptr) {
                    extracted =
                        dominantLooped
                            ? extractLoopedRootMotion(*dominantClip, *dominantSampler, skeleton,
                                                      rootBone, cache->blendDominantPreviousPose,
                                                      cache->blendDominantPose, dominantRawEnd,
                                                      dominantTime, player.speed, delta,
                                                      &rootMotionError)
                            : animation::extractRootMotion(
                                  skeleton, cache->blendDominantPreviousPose,
                                  cache->blendDominantPose, delta, rootBone, &rootMotionError);
                }
                if (!extracted) {
                    ++impl_->stats.failed;
                    noteError(&firstError, rootMotionError);
                } else if (delta.hasMotion) {
                    CharacterController* controller = registry.try_get<CharacterController>(entity);
                    if (controller != nullptr) {
                        controller->rootMotionTranslation =
                            Vec3{controller->rootMotionTranslation.x + delta.translation.x,
                                 controller->rootMotionTranslation.y + delta.translation.y,
                                 controller->rootMotionTranslation.z + delta.translation.z};
                        controller->rootMotionRotation = normalizeQuat(
                            multiplyQuat(controller->rootMotionRotation, delta.rotation));
                        controller->hasRootMotion = true;
                    } else {
                        ownerTransform->position =
                            Vec3{ownerTransform->position.x + delta.translation.x,
                                 ownerTransform->position.y + delta.translation.y,
                                 ownerTransform->position.z + delta.translation.z};
                        ownerTransform->rotation =
                            normalizeQuat(multiplyQuat(ownerTransform->rotation, delta.rotation));
                    }
                    ++impl_->stats.rootMotionApplied;
                }
            }

            const bool anyLayerPose = impl_->sampleLayers(*cache, binding, skeleton, player, dt);
            if (anyLayerPose) {
                for (const LayerSample& sample : cache->layerSamples) {
                    if (!sample.hasPose) {
                        continue;
                    }
                    blendLayerPose(pose, sample.pose, sample.weight, sample.additive,
                                   *sample.boneMask, impl_->stats.layerBonesBlended);
                }
            }

            const animation::Pose* writePose = &pose;
            if (lodStride == 1 &&
                registry.any_of<AnimationRig, AnimationFootIK, AnimationHandIK, AnimationLookAtIK>(
                    entity)) {
                cache->layeredPose = pose;
                impl_->applyIK(world, entity, skeleton, cache->layeredPose, *cache, &firstError);
                writePose = &cache->layeredPose;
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
                std::fill(cache->morphTargetValues.begin(), cache->morphTargetValues.end(), 0.0f);
                std::fill(cache->morphTargetMask.begin(), cache->morphTargetMask.end(),
                          static_cast<std::uint8_t>(0));

                const auto accumulateMorph = [&](const std::int32_t sampleIndex, const float weight,
                                                 const float time) {
                    animation::AnimationClip* sampleClip =
                        cache->blendClips[static_cast<std::size_t>(sampleIndex)];
                    const asset::AssetGuid& sampleGuid = player.clips[static_cast<std::size_t>(
                        blendTree->samples[static_cast<std::size_t>(sampleIndex)].clipIndex)];
                    const MorphBindingSet& set =
                        impl_->morphBindingsFor(*cache, sampleGuid, *sampleClip, *morph);
                    for (const MorphBinding& morphBinding : set.bindings) {
                        if (morphBinding.target >= targetCount) {
                            continue;
                        }
                        float value = 0.0f;
                        std::string propertyError;
                        if (!sampleClip->sampleProperty(morphBinding.property, time, value,
                                                        &propertyError)) {
                            ++impl_->stats.failed;
                            noteError(&firstError, propertyError);
                            return false;
                        }
                        cache->morphTargetValues[morphBinding.target] += value * weight;
                        cache->morphTargetMask[morphBinding.target] = 1;
                        ++impl_->stats.morphChannelsApplied;
                    }
                    return true;
                };

                for (const BlendContribution& contribution : contributions) {
                    if (contribution.weight <= 0.0f) {
                        continue;
                    }
                    if (!accumulateMorph(contribution.sampleIndex, contribution.weight,
                                         contribution.time)) {
                        break;
                    }
                }
                for (std::size_t target = 0; target < targetCount; ++target) {
                    if (cache->morphTargetMask[target] == 0) {
                        continue;
                    }
                    cache->morphBaseValues[target] = cache->morphTargetValues[target];
                    morph->weights[target] = cache->morphTargetValues[target];
                    updated = true;
                }
                for (const LayerSample& sample : cache->layerSamples) {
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

            bool includeStart = true;
            float eventStart = dominantTime;
            float eventEnd = dominantTime;
            if (cache->hasBlendPrevious && cache->blendDominantGuid == dominantGuid) {
                includeStart = false;
                eventStart = cache->blendPreviousTime;
                eventEnd = eventStart + dt * player.speed * rate;
            } else {
                eventStart = dominantTime - dt * player.speed * rate;
                if (cache->blendDominantGuid.valid() &&
                    !(cache->blendDominantGuid == dominantGuid)) {
                    ++impl_->stats.blendTreeDominantSwitches;
                }
            }
            fireClipEvents(world, entity, dominantGuid, *dominantClip, eventStart, eventEnd,
                           player.speed, includeStart, impl_->stats.eventsFired, nullptr,
                           &impl_->pendingEvents);
            cache->blendPreviousTime = dominantTime;
            cache->hasBlendPrevious = true;
            cache->blendDominantGuid = dominantGuid;

            ++impl_->stats.sampled;
            impl_->stats.bonesWritten += pose.locals.size();
            impl_->stats.blendTreeSamples += contributing;
            cache->previousPose = pose;
            cache->hasPreviousPose = true;
            cache->hasPreviousSample = true;
            cache->lastTime = dominantTime;
            cache->blendDominantPreviousPose = cache->blendDominantPose;
            cache->hasBlendDominantPrevious = true;
            cache->applyRootMotion = player.applyRootMotion;
            player.time = nextTreeTime;
            continue;
        }

        if (cache != nullptr && cache->blendTreeActive) {
            cache->blendTreeActive = false;
            cache->blendDominantGuid = {};
            cache->hasBlendPrevious = false;
            cache->hasBlendDominantPrevious = false;
            cache->hasPreviousPose = false;
            cache->hasPreviousSample = false;
            cache->activeClip = {};
            cache->transition = {};
        }

        const asset::AssetGuid& guid = player.clips[static_cast<std::size_t>(player.clipIndex)];
        animation::AnimationClip* clip = nullptr;
        std::string clipError;
        const ClipLoadStatus status = cache != nullptr
                                          ? impl_->loadClipCached(*cache, guid, clip, clipError)
                                          : impl_->loadClip(guid, clip, clipError);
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

        if (cache != nullptr) {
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
                if (const AnimationRig* rig = registry.try_get<AnimationRig>(entity)) {
                    if (!rig->bones.empty()) {
                        auto humanoid = std::make_unique<animation::HumanoidAvatar>();
                        std::string avatarError;
                        if (buildRigAvatar(next.skeleton, *rig, *humanoid, &avatarError)) {
                            next.humanoid = std::move(humanoid);
                        }
                    }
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
            advanceClipTime(*clip, previousTime, dt, player.speed, player.playing, clip->looping());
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
                    advanceClipTime(*sourceClip, sourceStart, dt, player.speed, player.playing,
                                    sourceClip->looping());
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
                    CharacterController* controller = registry.try_get<CharacterController>(entity);
                    if (controller != nullptr) {
                        controller->rootMotionTranslation =
                            Vec3{controller->rootMotionTranslation.x + delta.translation.x,
                                 controller->rootMotionTranslation.y + delta.translation.y,
                                 controller->rootMotionTranslation.z + delta.translation.z};
                        controller->rootMotionRotation = normalizeQuat(
                            multiplyQuat(controller->rootMotionRotation, delta.rotation));
                        controller->hasRootMotion = true;
                    } else {
                        ownerTransform->position =
                            Vec3{ownerTransform->position.x + delta.translation.x,
                                 ownerTransform->position.y + delta.translation.y,
                                 ownerTransform->position.z + delta.translation.z};
                        ownerTransform->rotation =
                            normalizeQuat(multiplyQuat(ownerTransform->rotation, delta.rotation));
                    }
                    ++impl_->stats.rootMotionApplied;
                }
            }
        }

        const bool anyLayerPose = impl_->sampleLayers(*cache, binding, skeleton, player, dt);

        if (binding != nullptr) {
            const animation::Pose* writePose = &pose;
            animation::Pose& layeredPose = cache->layeredPose;
            if (anyLayerPose) {
                layeredPose = pose;
                for (const LayerSample& sample : cache->layerSamples) {
                    if (!sample.hasPose) {
                        continue;
                    }
                    blendLayerPose(layeredPose, sample.pose, sample.weight, sample.additive,
                                   *sample.boneMask, impl_->stats.layerBonesBlended);
                }
                writePose = &layeredPose;
            }
            if (lodStride == 1 &&
                registry.any_of<AnimationRig, AnimationFootIK, AnimationHandIK, AnimationLookAtIK>(
                    entity)) {
                if (writePose == &pose) {
                    layeredPose = pose;
                    writePose = &layeredPose;
                }
                impl_->applyIK(world, entity, skeleton, layeredPose, *cache, &firstError);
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

            for (const LayerSample& sample : cache->layerSamples) {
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
        std::vector<std::uint64_t>& firedMarkers = cache->firedMarkers;
        firedMarkers.clear();
        if (player.playing && dt != 0.0f && player.speed != 0.0f) {
            if (sourceReady && !fadeComplete) {
                const float sourceEventEnd = sourceClip->looping() ? sourceRawEnd : sourceNext;
                fireClipEvents(world, entity, cache->transition.fromClip, *sourceClip, sourceStart,
                               sourceEventEnd, player.speed, false, impl_->stats.eventsFired,
                               nullptr, &impl_->pendingEvents);
            }
            const float eventEnd = clip->looping() ? rawEndTime : nextTime;
            fireClipEvents(world, entity, guid, *clip, previousTime, eventEnd, player.speed,
                           !cache->hasPreviousSample, impl_->stats.eventsFired,
                           stateMachineActive ? &firedMarkers : nullptr, &impl_->pendingEvents);
            if (reachedNewEnd && !clip->looping()) {
                const bool sequence =
                    !stateMachineActive && player.sequenceMode != AnimationSequenceMode::Single;
                const bool sequenceBoundary =
                    static_cast<std::size_t>(player.clipIndex) + 1 >= player.clips.size();
                if (!sequence || sequenceBoundary) {
                    const AnimationEvent event{entity,   guid,
                                               0,        player.speed < 0.0f ? 0.0f : 1.0f,
                                               nextTime, AnimationEventKind::End};
                    world.events().enqueue(event);
                    impl_->pendingEvents.push_back(event);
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
    for (auto it = impl_->controllerRuntime.begin(); it != impl_->controllerRuntime.end();) {
        if (it->second.frame != frame) {
            it = impl_->controllerRuntime.erase(it);
        } else {
            ++it;
        }
    }
    impl_->trimClipCache(frame);

    if (impl_->stats.failed != 0) {
        if (error != nullptr) {
            *error = std::move(firstError);
        }
        return false;
    }
    return true;
}

bool AnimatorSystem::setParameterFloat(World& world, const PersistentId entity,
                                       const std::string_view name, const float value,
                                       std::string* error) {
    if (!std::isfinite(value)) {
        return fail(error, "animator float parameter must be finite");
    }
    AnimationGraph* graph = impl_->scriptGraph(world, entity);
    if (graph == nullptr) {
        return fail(error, "entity has no animation graph");
    }
    const int index = findGraphParameter(*graph, name);
    if (index < 0) {
        return fail(error, "animator parameter was not found");
    }
    AnimationParameter& parameter = graph->parameters[static_cast<std::size_t>(index)];
    if (parameter.type != AnimationParameterType::Float) {
        return fail(error, "animator parameter is not a float");
    }
    initializeGraphParameters(*graph);
    graph->parameterValues[static_cast<std::size_t>(index)] = value;
    graph->parameterFlags[static_cast<std::size_t>(index)] = 0;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool AnimatorSystem::setParameterBool(World& world, const PersistentId entity,
                                      const std::string_view name, const bool value,
                                      std::string* error) {
    AnimationGraph* graph = impl_->scriptGraph(world, entity);
    if (graph == nullptr) {
        return fail(error, "entity has no animation graph");
    }
    const int index = findGraphParameter(*graph, name);
    if (index < 0) {
        return fail(error, "animator parameter was not found");
    }
    AnimationParameter& parameter = graph->parameters[static_cast<std::size_t>(index)];
    if (parameter.type != AnimationParameterType::Bool) {
        return fail(error, "animator parameter is not a bool");
    }
    initializeGraphParameters(*graph);
    graph->parameterValues[static_cast<std::size_t>(index)] = value ? 1.0f : 0.0f;
    graph->parameterFlags[static_cast<std::size_t>(index)] = 0;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool AnimatorSystem::setTrigger(World& world, const PersistentId entity,
                                const std::string_view name, std::string* error) {
    AnimationGraph* graph = impl_->scriptGraph(world, entity);
    if (graph == nullptr) {
        return fail(error, "entity has no animation graph");
    }
    const int index = findGraphParameter(*graph, name);
    if (index < 0) {
        return fail(error, "animator parameter was not found");
    }
    AnimationParameter& parameter = graph->parameters[static_cast<std::size_t>(index)];
    if (parameter.type != AnimationParameterType::Trigger) {
        return fail(error, "animator parameter is not a trigger");
    }
    initializeGraphParameters(*graph);
    graph->parameterValues[static_cast<std::size_t>(index)] = 1.0f;
    graph->parameterFlags[static_cast<std::size_t>(index)] = 1;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool AnimatorSystem::resetTrigger(World& world, const PersistentId entity,
                                  const std::string_view name, std::string* error) {
    AnimationGraph* graph = impl_->scriptGraph(world, entity);
    if (graph == nullptr) {
        return fail(error, "entity has no animation graph");
    }
    const int index = findGraphParameter(*graph, name);
    if (index < 0) {
        return fail(error, "animator parameter was not found");
    }
    AnimationParameter& parameter = graph->parameters[static_cast<std::size_t>(index)];
    if (parameter.type != AnimationParameterType::Trigger) {
        return fail(error, "animator parameter is not a trigger");
    }
    initializeGraphParameters(*graph);
    graph->parameterValues[static_cast<std::size_t>(index)] = 0.0f;
    graph->parameterFlags[static_cast<std::size_t>(index)] = 0;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool AnimatorSystem::tryGetParameterFloat(World& world, const PersistentId entity,
                                          const std::string_view name, float& value,
                                          std::string* error) {
    AnimationGraph* graph = impl_->scriptGraph(world, entity);
    if (graph == nullptr) {
        return fail(error, "entity has no animation graph");
    }
    const int index = findGraphParameter(*graph, name);
    if (index < 0) {
        return fail(error, "animator parameter was not found");
    }
    const AnimationParameter& parameter = graph->parameters[static_cast<std::size_t>(index)];
    if (parameter.type != AnimationParameterType::Float) {
        return fail(error, "animator parameter is not a float");
    }
    initializeGraphParameters(*graph);
    value = graph->parameterValues[static_cast<std::size_t>(index)];
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool AnimatorSystem::tryGetParameterBool(World& world, const PersistentId entity,
                                         const std::string_view name, bool& value,
                                         std::string* error) {
    AnimationGraph* graph = impl_->scriptGraph(world, entity);
    if (graph == nullptr) {
        return fail(error, "entity has no animation graph");
    }
    const int index = findGraphParameter(*graph, name);
    if (index < 0) {
        return fail(error, "animator parameter was not found");
    }
    const AnimationParameter& parameter = graph->parameters[static_cast<std::size_t>(index)];
    if (parameter.type != AnimationParameterType::Bool) {
        return fail(error, "animator parameter is not a bool");
    }
    initializeGraphParameters(*graph);
    value = graph->parameterValues[static_cast<std::size_t>(index)] > 0.5f;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void AnimatorSystem::enqueueEvent(AnimationEvent event) { impl_->pendingEvents.push_back(event); }

void AnimatorSystem::drainEvents(std::vector<AnimationEvent>& out) {
    out.insert(out.end(), impl_->pendingEvents.begin(), impl_->pendingEvents.end());
    impl_->pendingEvents.clear();
}

bool AnimatorSystem::tryGetClipDuration(const asset::AssetGuid guid, float& seconds) const {
    const auto found = impl_->clips.find(guid);
    if (found == impl_->clips.end() || found->second.clip == nullptr) {
        return false;
    }
    seconds = found->second.clip->duration();
    return true;
}

bool AnimatorSystem::tryGetLayerState(World& world, const PersistentId entity, const int layer,
                                      AnimatorLayerState& state, std::string* error) {
    AnimationGraph* graph = impl_->scriptGraph(world, entity);
    if (graph != nullptr && layer >= 0 &&
        static_cast<std::size_t>(layer) < graph->layers.size()) {
        const AnimationGraphLayer& graphLayer = graph->layers[static_cast<std::size_t>(layer)];
        state = {};
        state.valid = true;
        state.time = graphLayer.time;
        state.weight = graphLayer.weight;
        state.targetWeight = graphLayer.targetWeight;
        state.additive = graphLayer.additive;
        if (graphLayer.currentState < 0 ||
            static_cast<std::size_t>(graphLayer.currentState) >= graphLayer.states.size()) {
            if (error != nullptr) {
                error->clear();
            }
            return true;
        }
        const AnimationGraphState& current =
            graphLayer.states[static_cast<std::size_t>(graphLayer.currentState)];
        state.clipIndex = current.clipIndex;
        state.speed = current.speed;
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    const entt::entity handle = world.lookup(entity);
    const AnimationPlayer* player =
        handle != entt::null ? world.registry().try_get<AnimationPlayer>(handle) : nullptr;
    if (player == nullptr) {
        return fail(error, "entity has no animation player");
    }
    if (layer < 0 || static_cast<std::size_t>(layer) > player->layers.size()) {
        return fail(error, "animator layer was not found");
    }
    state = {};
    state.valid = true;
    if (layer == 0) {
        state.clipIndex = player->clipIndex;
        state.time = player->time;
        state.speed = player->speed;
        state.weight = 1.0F;
        state.targetWeight = 1.0F;
        state.additive = false;
    } else {
        const AnimationLayer& playerLayer = player->layers[static_cast<std::size_t>(layer - 1)];
        state.clipIndex = playerLayer.clipIndex;
        state.time = playerLayer.time;
        state.speed = playerLayer.speed;
        state.weight = playerLayer.weight;
        state.targetWeight = playerLayer.targetWeight;
        state.additive = playerLayer.additive;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

const AnimatorStats& AnimatorSystem::stats() const noexcept { return impl_->stats; }

void AnimatorSystem::reset() noexcept { impl_->stats = {}; }

} // namespace hbn::scene
