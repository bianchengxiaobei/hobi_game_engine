#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <hbn/core/math.hpp>

namespace hbn::vfx {

enum class VfxPropertyKind : std::uint8_t {
    Float,
    Vector2,
    Vector3,
    Vector4,
    Color,
};

struct VfxCurveKey {
    float time = 0.0f;
    float value = 1.0f;

    friend bool operator==(const VfxCurveKey&, const VfxCurveKey&) = default;
};

// Linear float curve over normalized particle lifetime. An empty curve means
// a constant value of one; callers that need another default handle it.
struct VfxFloatCurve {
    static constexpr std::size_t kMaxKeys = 8;

    std::array<VfxCurveKey, kMaxKeys> keys{};
    std::uint32_t count = 0;

    bool empty() const noexcept { return count == 0; }

    void setEndpoints(float start, float end) noexcept {
        keys[0] = VfxCurveKey{0.0f, start};
        keys[1] = VfxCurveKey{1.0f, end};
        count = 2;
    }

    void setConstant(float value) noexcept {
        keys[0] = VfxCurveKey{0.0f, value};
        count = 1;
    }

    float evaluate(float normalized) const noexcept {
        if (count == 0) {
            return 1.0f;
        }
        normalized = normalized < 0.0f ? 0.0f : (normalized > 1.0f ? 1.0f : normalized);
        if (count == 1 || normalized <= keys[0].time) {
            return keys[0].value;
        }
        for (std::uint32_t index = 1; index < count; ++index) {
            if (normalized <= keys[index].time) {
                const float span = keys[index].time - keys[index - 1].time;
                const float alpha = span > 0.0f ? (normalized - keys[index - 1].time) / span : 0.0f;
                return keys[index - 1].value + (keys[index].value - keys[index - 1].value) * alpha;
            }
        }
        return keys[count - 1].value;
    }

    friend bool operator==(const VfxFloatCurve&, const VfxFloatCurve&) = default;
};

struct VfxColorKey {
    float time = 0.0f;
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};

    friend bool operator==(const VfxColorKey&, const VfxColorKey&) = default;
};

struct VfxColorGradient {
    static constexpr std::size_t kMaxKeys = 8;

    std::array<VfxColorKey, kMaxKeys> keys{};
    std::uint32_t count = 0;

    bool empty() const noexcept { return count == 0; }

    void setEndpoints(const Vec4& start, const Vec4& end) noexcept {
        keys[0] = VfxColorKey{0.0f, start};
        keys[1] = VfxColorKey{1.0f, end};
        count = 2;
    }

    void setConstant(const Vec4& color) noexcept {
        keys[0] = VfxColorKey{0.0f, color};
        count = 1;
    }

    Vec4 evaluate(float normalized) const noexcept {
        if (count == 0) {
            return Vec4{1.0f, 1.0f, 1.0f, 1.0f};
        }
        normalized = normalized < 0.0f ? 0.0f : (normalized > 1.0f ? 1.0f : normalized);
        if (count == 1 || normalized <= keys[0].time) {
            return keys[0].color;
        }
        for (std::uint32_t index = 1; index < count; ++index) {
            if (normalized <= keys[index].time) {
                const float span = keys[index].time - keys[index - 1].time;
                const float alpha = span > 0.0f ? (normalized - keys[index - 1].time) / span : 0.0f;
                const Vec4& a = keys[index - 1].color;
                const Vec4& b = keys[index].color;
                return Vec4{a.x + (b.x - a.x) * alpha, a.y + (b.y - a.y) * alpha,
                            a.z + (b.z - a.z) * alpha, a.w + (b.w - a.w) * alpha};
            }
        }
        return keys[count - 1].color;
    }

    friend bool operator==(const VfxColorGradient&, const VfxColorGradient&) = default;
};

struct VfxEffectDesc {
    std::string name;
    float emissionRate = 32.0f;
    float lifetime = 1.0f;
    float startSpeed = 1.0f;
    Vec3 gravity{0.0f, -9.81f, 0.0f};
    float size = 0.1f;
    float duration = 1.0f;
    bool looping = true;
    std::uint32_t maxParticles = 256;
    std::uint32_t seed = 0;
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};

    // Empty curves use the base value above (or one for the multiplier
    // curves). Curves are evaluated over normalized particle/effect lifetime.
    VfxColorGradient colorOverLife;
    VfxFloatCurve sizeOverLife;
    VfxFloatCurve alphaOverLife;
    VfxFloatCurve emissionOverLife;
    VfxFloatCurve lifetimeOverLife;

    // Portable visuals are unlit billboards. Soft particles use a soft-edged
    // shared sprite plus scene-depth fade in the sprite pass. softDistance is
    // the fade length in world units; zero disables the depth fade.
    bool softParticles = true;
    float softDistance = 0.1f;
    bool unlit = true;

    friend bool operator==(const VfxEffectDesc&, const VfxEffectDesc&) = default;
};

struct VfxProperty {
    std::string name;
    VfxPropertyKind kind = VfxPropertyKind::Float;
    std::array<float, 4> values{};

    friend bool operator==(const VfxProperty&, const VfxProperty&) = default;
};

struct VfxEmitter {
    VfxEffectDesc effect;
    // Optional hdrp GPU effect (.vfxb). When empty, when the asset is missing,
    // or when no GPU VFX backend is available, the portable CPU backend is
    // used and a warning is logged.
    std::string assetPath;
    std::vector<VfxProperty> properties;
    bool playing = true;
    bool playOnAwake = true;
    float playRate = 1.0f;
    // Opt-in GPU mapping for the common .vfxb property names: effect.color
    // maps to "Tint" and effect.size maps to "Size" when not overridden above.
    bool gpuUseEffectDesc = false;
    // Consumed by the next update(); useful for one-shot playback commands.
    bool restartRequested = false;
    bool stepRequested = false;

    // Portable sprite sorting keys, matching SpriteRenderer.
    std::int32_t sortingLayer = 0;
    std::int32_t sortingOrder = 0;
    std::int32_t rendererPriority = 0;

    friend bool operator==(const VfxEmitter&, const VfxEmitter&) = default;
};

} // namespace hbn::vfx
