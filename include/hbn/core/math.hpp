#pragma once

#include <array>
#include <cstddef>

#if defined(HBN_HAS_HBG_MATH)
#include <core/math.h>
#endif

namespace hbn {

struct Quat {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;

    static constexpr Quat identity() noexcept { return {}; }

    friend constexpr bool operator==(const Quat&, const Quat&) = default;
};

#if defined(HBN_HAS_HBG_MATH)

using Vec2 = hbg::Vec2;
using Vec3 = hbg::Vec3;
using Vec4 = hbg::Vec4;
using Mat3 = hbg::Mat3;
using Mat4 = hbg::Mat4;

#else

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    friend constexpr bool operator==(const Vec2&, const Vec2&) = default;
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    friend constexpr bool operator==(const Vec3&, const Vec3&) = default;
};

struct Vec4 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 0.0f;

    friend constexpr bool operator==(const Vec4&, const Vec4&) = default;
};

struct Mat3 {
    std::array<float, 9> values{};

    float* data() { return values.data(); }
    const float* data() const { return values.data(); }
};

struct Mat4 {
    std::array<float, 16> values{};

    static constexpr Mat4 identity() noexcept {
        Mat4 matrix{};
        matrix.values[0] = 1.0f;
        matrix.values[5] = 1.0f;
        matrix.values[10] = 1.0f;
        matrix.values[15] = 1.0f;
        return matrix;
    }

    float* data() { return values.data(); }
    const float* data() const { return values.data(); }

    float& operator[](std::size_t index) { return values[index]; }
    const float& operator[](std::size_t index) const { return values[index]; }
};

#endif

} // namespace hbn
