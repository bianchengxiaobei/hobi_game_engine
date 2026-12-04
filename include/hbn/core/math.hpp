#pragma once

#include <array>
#include <cmath>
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
    friend constexpr Vec2 operator*(const Vec2& value, const float scalar) noexcept {
        return Vec2{value.x * scalar, value.y * scalar};
    }
    friend constexpr Vec2 operator*(const float scalar, const Vec2& value) noexcept {
        return Vec2{value.x * scalar, value.y * scalar};
    }
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    friend constexpr bool operator==(const Vec3&, const Vec3&) = default;
    friend constexpr Vec3 operator*(const Vec3& value, const float scalar) noexcept {
        return Vec3{value.x * scalar, value.y * scalar, value.z * scalar};
    }
    friend constexpr Vec3 operator*(const float scalar, const Vec3& value) noexcept {
        return Vec3{value.x * scalar, value.y * scalar, value.z * scalar};
    }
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

constexpr Mat4 operator*(const Mat4& a, const Mat4& b) noexcept {
    Mat4 result{};
    for (std::size_t column = 0; column < 4; ++column) {
        for (std::size_t row = 0; row < 4; ++row) {
            float sum = 0.0f;
            for (std::size_t k = 0; k < 4; ++k) {
                sum += a.values[k * 4 + row] * b.values[column * 4 + k];
            }
            result.values[column * 4 + row] = sum;
        }
    }
    return result;
}

inline Mat4 inverse(const Mat4& value) {
    float rows[4][8] = {};
    for (std::size_t row = 0; row < 4; ++row) {
        for (std::size_t column = 0; column < 4; ++column) {
            rows[row][column] = value.values[column * 4 + row];
        }
        rows[row][4 + row] = 1.0f;
    }
    for (std::size_t column = 0; column < 4; ++column) {
        std::size_t pivot = column;
        for (std::size_t row = column + 1; row < 4; ++row) {
            if (std::abs(rows[row][column]) > std::abs(rows[pivot][column])) {
                pivot = row;
            }
        }
        if (std::abs(rows[pivot][column]) <= 1e-8f) {
            return Mat4::identity();
        }
        if (pivot != column) {
            for (std::size_t entry = 0; entry < 8; ++entry) {
                const float temp = rows[column][entry];
                rows[column][entry] = rows[pivot][entry];
                rows[pivot][entry] = temp;
            }
        }
        const float scale = 1.0f / rows[column][column];
        for (std::size_t entry = 0; entry < 8; ++entry) {
            rows[column][entry] *= scale;
        }
        for (std::size_t row = 0; row < 4; ++row) {
            if (row == column) {
                continue;
            }
            const float factor = rows[row][column];
            if (factor == 0.0f) {
                continue;
            }
            for (std::size_t entry = 0; entry < 8; ++entry) {
                rows[row][entry] -= factor * rows[column][entry];
            }
        }
    }
    Mat4 result{};
    for (std::size_t row = 0; row < 4; ++row) {
        for (std::size_t column = 0; column < 4; ++column) {
            result.values[column * 4 + row] = rows[row][4 + column];
        }
    }
    return result;
}

inline Vec3 transformPoint(const Mat4& matrix, const Vec3& point) noexcept {
    const float x = matrix.values[0] * point.x + matrix.values[4] * point.y +
                    matrix.values[8] * point.z + matrix.values[12];
    const float y = matrix.values[1] * point.x + matrix.values[5] * point.y +
                    matrix.values[9] * point.z + matrix.values[13];
    const float z = matrix.values[2] * point.x + matrix.values[6] * point.y +
                    matrix.values[10] * point.z + matrix.values[14];
    const float w = matrix.values[3] * point.x + matrix.values[7] * point.y +
                    matrix.values[11] * point.z + matrix.values[15];
    if (w != 0.0f && w != 1.0f) {
        const float invW = 1.0f / w;
        return Vec3{x * invW, y * invW, z * invW};
    }
    return Vec3{x, y, z};
}

#endif

struct Bounds {
    Vec3 min{1.0f, 1.0f, 1.0f};
    Vec3 max{-1.0f, -1.0f, -1.0f};

    bool valid() const noexcept { return min.x <= max.x && min.y <= max.y && min.z <= max.z; }

    Vec3 center() const noexcept {
        return Vec3{(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f, (min.z + max.z) * 0.5f};
    }
};

} // namespace hbn
