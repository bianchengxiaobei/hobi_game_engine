#include <hbn/scene/render_sync.hpp>

#include <hbn/asset/render_assets.hpp>
#include <hbn/render/world_transform.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
#include <hbn/components/render.hpp>
#include <render/lighting/gpu_light_data.h>
#include <render/scene/light.h>
#include <render/scene/render_scene.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>
#endif

namespace hbn::scene {
namespace {

bool fail(std::string* error, const char* message) {
    if (error != nullptr) {
        *error = message;
    }
    return false;
}

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)

const Mat4* entityWorldMatrix(const entt::registry& registry, const entt::entity entity) {
#if defined(HBN_HAS_HBG)
    const components::LocalToWorld* transform =
        registry.try_get<components::LocalToWorld>(entity);
#else
    const WorldTransform* transform = registry.try_get<WorldTransform>(entity);
#endif
    return transform != nullptr ? &transform->value : nullptr;
}

float halfToFloat(const std::uint16_t value) {
    const std::uint32_t sign = (value >> 15U) & 1U;
    const std::uint32_t exponent = (value >> 10U) & 0x1fU;
    std::uint32_t mantissa = value & 0x3ffU;
    std::uint32_t bits = 0;
    if (exponent == 0) {
        if (mantissa != 0) {
            std::uint32_t normalized = 113U;
            while ((mantissa & 0x400U) == 0) {
                mantissa <<= 1U;
                --normalized;
            }
            mantissa &= 0x3ffU;
            bits = (sign << 31U) | (normalized << 23U) | (mantissa << 13U);
        } else {
            bits = sign << 31U;
        }
    } else if (exponent == 0x1fU) {
        bits = (sign << 31U) | (0xffU << 23U) | (mantissa << 13U);
    } else {
        bits = (sign << 31U) | ((exponent + 112U) << 23U) | (mantissa << 13U);
    }
    float result = 0.0f;
    std::memcpy(&result, &bits, sizeof(result));
    return result;
}

std::size_t cookieBytesPerPixel(const asset::LightCookieFormat format) {
    switch (format) {
    case asset::LightCookieFormat::R8:
        return 1;
    case asset::LightCookieFormat::RGBA8:
    case asset::LightCookieFormat::BGRA8:
        return 4;
    case asset::LightCookieFormat::RGBA16F:
        return 8;
    case asset::LightCookieFormat::RGBA32F:
        return 16;
    }
    return 0;
}

bool readLuminance(const asset::LightCookieImage& image, const std::uint32_t x,
                   const std::uint32_t y, float& out) {
    if (x >= image.width || y >= image.height) {
        return false;
    }
    const std::size_t bytesPerPixel = cookieBytesPerPixel(image.format);
    const std::size_t rowOffset = static_cast<std::size_t>(y) * image.rowPitch;
    const std::size_t pixelOffset = static_cast<std::size_t>(x) * bytesPerPixel;
    if (bytesPerPixel == 0 || image.rowPitch < image.width * bytesPerPixel ||
        rowOffset > image.pixels.size() || pixelOffset > image.pixels.size() - rowOffset ||
        bytesPerPixel > image.pixels.size() - rowOffset - pixelOffset) {
        return false;
    }
    const std::byte* pixel = image.pixels.data() + rowOffset + pixelOffset;
    float red = 0.0f;
    float green = 0.0f;
    float blue = 0.0f;
    switch (image.format) {
    case asset::LightCookieFormat::R8: {
        red = static_cast<float>(std::to_integer<std::uint8_t>(pixel[0])) / 255.0f;
        green = red;
        blue = red;
        break;
    }
    case asset::LightCookieFormat::RGBA8:
        red = static_cast<float>(std::to_integer<std::uint8_t>(pixel[0])) / 255.0f;
        green = static_cast<float>(std::to_integer<std::uint8_t>(pixel[1])) / 255.0f;
        blue = static_cast<float>(std::to_integer<std::uint8_t>(pixel[2])) / 255.0f;
        break;
    case asset::LightCookieFormat::BGRA8:
        blue = static_cast<float>(std::to_integer<std::uint8_t>(pixel[0])) / 255.0f;
        green = static_cast<float>(std::to_integer<std::uint8_t>(pixel[1])) / 255.0f;
        red = static_cast<float>(std::to_integer<std::uint8_t>(pixel[2])) / 255.0f;
        break;
    case asset::LightCookieFormat::RGBA16F: {
        std::uint16_t channels[4]{};
        std::memcpy(channels, pixel, sizeof(channels));
        red = halfToFloat(channels[0]);
        green = halfToFloat(channels[1]);
        blue = halfToFloat(channels[2]);
        break;
    }
    case asset::LightCookieFormat::RGBA32F: {
        float channels[4]{};
        std::memcpy(channels, pixel, sizeof(channels));
        red = channels[0];
        green = channels[1];
        blue = channels[2];
        break;
    }
    }
    const float luminance = 0.2126f * red + 0.7152f * green + 0.0722f * blue;
    out = std::isfinite(luminance) ? luminance : 0.0f;
    return true;
}

bool sampleLuminance(const asset::LightCookieImage& image, const hbg::Vec2 uv, float& out) {
    if (image.width == 0 || image.height == 0) {
        return false;
    }
    const float x = std::clamp(uv.x, 0.0f, 1.0f) * static_cast<float>(image.width - 1U);
    const float y = std::clamp(uv.y, 0.0f, 1.0f) * static_cast<float>(image.height - 1U);
    const std::uint32_t x0 = static_cast<std::uint32_t>(std::floor(x));
    const std::uint32_t y0 = static_cast<std::uint32_t>(std::floor(y));
    const std::uint32_t x1 = std::min(x0 + 1U, image.width - 1U);
    const std::uint32_t y1 = std::min(y0 + 1U, image.height - 1U);
    const float tx = x - static_cast<float>(x0);
    const float ty = y - static_cast<float>(y0);

    float topLeft = 0.0f;
    float topRight = 0.0f;
    float bottomLeft = 0.0f;
    float bottomRight = 0.0f;
    if (!readLuminance(image, x0, y0, topLeft) || !readLuminance(image, x1, y0, topRight) ||
        !readLuminance(image, x0, y1, bottomLeft) || !readLuminance(image, x1, y1, bottomRight)) {
        return false;
    }
    const float low = topLeft * (1.0f - tx) + topRight * tx;
    const float high = bottomLeft * (1.0f - tx) + bottomRight * tx;
    out = low * (1.0f - ty) + high * ty;
    return true;
}

hbg::Vec3 octahedralDecodeDirection(const hbg::Vec2 encoded) {
    const hbg::Vec2 point(encoded.x * 2.0f - 1.0f, encoded.y * 2.0f - 1.0f);
    hbg::Vec3 normal(point.x, point.y, 1.0f - std::abs(point.x) - std::abs(point.y));
    if (normal.z < 0.0f) {
        normal.x = (1.0f - std::abs(normal.y)) * (normal.x >= 0.0f ? 1.0f : -1.0f);
        normal.y = (1.0f - std::abs(normal.x)) * (normal.y >= 0.0f ? 1.0f : -1.0f);
    }
    const float length = std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
    if (length <= 1.0e-8f) {
        return {0.0f, 1.0f, 0.0f};
    }
    return {normal.x / length, normal.y / length, normal.z / length};
}

hbg::Vec2 octahedralDecode(const hbg::Vec2 encoded) {
    const hbg::Vec3 normal = octahedralDecodeDirection(encoded);
    constexpr float kPi = 3.14159265358979323846f;
    return {std::atan2(normal.x, normal.z) * (0.5f / kPi) + 0.5f,
            std::acos(std::clamp(normal.y, -1.0f, 1.0f)) / kPi};
}

std::uint32_t nextCookiePowerOfTwo(std::uint32_t value) {
    std::uint32_t result = 1;
    while (result < value && result < hbg::render::kCookieAtlasMaxNativeSize) {
        result <<= 1U;
    }
    return std::clamp(result, 8U, hbg::render::kCookieAtlasMaxNativeSize);
}

bool loadCookieSamples(const asset::LightCookieImage& image, hbg::render::Light& light) {
    constexpr std::uint32_t kLegacySize = hbg::render::kCookieLegacySize;
    for (std::uint32_t y = 0; y < kLegacySize; ++y) {
        for (std::uint32_t x = 0; x < kLegacySize; ++x) {
            const hbg::Vec2 uv((static_cast<float>(x) + 0.5f) / static_cast<float>(kLegacySize),
                               (static_cast<float>(y) + 0.5f) / static_cast<float>(kLegacySize));
            const hbg::Vec2 sourceUv =
                light.cookieType == hbg::render::LightCookieType::PointOctahedral
                    ? octahedralDecode(uv)
                    : uv;
            float value = 0.0f;
            if (!sampleLuminance(image, sourceUv, value)) {
                return false;
            }
            light.cookieSamples[static_cast<std::size_t>(y) * kLegacySize + x] =
                std::clamp(value, 0.0f, 1.0f);
        }
    }

    if (light.cookieType == hbg::render::LightCookieType::PointOctahedral) {
        const std::uint32_t nativeSize = nextCookiePowerOfTwo(std::max(image.width, image.height));
        light.cookieNativeWidth = nativeSize;
        light.cookieNativeHeight = nativeSize;
        light.cookieNative.assign(static_cast<std::size_t>(nativeSize) * nativeSize, 1.0f);
        for (std::uint32_t y = 0; y < nativeSize; ++y) {
            for (std::uint32_t x = 0; x < nativeSize; ++x) {
                const hbg::Vec2 uv((static_cast<float>(x) + 0.5f) / static_cast<float>(nativeSize),
                                   (static_cast<float>(y) + 0.5f) / static_cast<float>(nativeSize));
                float value = 0.0f;
                if (!sampleLuminance(image, octahedralDecode(uv), value)) {
                    return false;
                }
                light.cookieNative[static_cast<std::size_t>(y) * nativeSize + x] =
                    std::clamp(value, 0.0f, 1.0f);
            }
        }
    } else {
        light.cookieNativeWidth = nextCookiePowerOfTwo(image.width);
        light.cookieNativeHeight = nextCookiePowerOfTwo(image.height);
        light.cookieNative.assign(
            static_cast<std::size_t>(light.cookieNativeWidth) * light.cookieNativeHeight, 1.0f);
        for (std::uint32_t y = 0; y < light.cookieNativeHeight; ++y) {
            for (std::uint32_t x = 0; x < light.cookieNativeWidth; ++x) {
                const hbg::Vec2 uv(
                    (static_cast<float>(x) + 0.5f) / static_cast<float>(light.cookieNativeWidth),
                    (static_cast<float>(y) + 0.5f) / static_cast<float>(light.cookieNativeHeight));
                float value = 0.0f;
                if (!sampleLuminance(image, uv, value)) {
                    return false;
                }
                light.cookieNative[static_cast<std::size_t>(y) * light.cookieNativeWidth + x] =
                    std::clamp(value, 0.0f, 1.0f);
            }
        }
    }
    return true;
}

float sampleIesProfile(const asset::LightIesProfile& profile, const float verticalDegrees,
                       const float horizontalDegrees) {
    const std::uint32_t verticalCount = static_cast<std::uint32_t>(profile.verticalAngles.size());
    const std::uint32_t horizontalCount =
        static_cast<std::uint32_t>(profile.horizontalAngles.size());

    std::uint32_t verticalUpper = 0;
    while (verticalUpper + 1 < verticalCount &&
           profile.verticalAngles[verticalUpper + 1] < verticalDegrees) {
        ++verticalUpper;
    }
    const std::uint32_t verticalLower = verticalUpper;
    const std::uint32_t verticalNext = std::min(verticalUpper + 1, verticalCount - 1);
    const float verticalSpan =
        profile.verticalAngles[verticalNext] - profile.verticalAngles[verticalLower];
    const float verticalT =
        verticalSpan > 1.0e-5f
            ? std::clamp((verticalDegrees - profile.verticalAngles[verticalLower]) / verticalSpan,
                         0.0f, 1.0f)
            : 0.0f;

    float wrapped = horizontalDegrees;
    while (wrapped < 0.0f) {
        wrapped += 360.0f;
    }
    while (wrapped >= 360.0f) {
        wrapped -= 360.0f;
    }

    std::uint32_t horizontalUpper = horizontalCount - 1;
    std::uint32_t horizontalNext = 0;
    float horizontalT = 0.0f;
    if (horizontalCount > 1) {
        horizontalUpper = 0;
        while (horizontalUpper + 1 < horizontalCount &&
               profile.horizontalAngles[horizontalUpper + 1] <= wrapped) {
            ++horizontalUpper;
        }
        horizontalNext = (horizontalUpper + 1) % horizontalCount;
        const float lower = profile.horizontalAngles[horizontalUpper];
        const float upper =
            profile.horizontalAngles[horizontalNext] + (horizontalNext == 0 ? 360.0f : 0.0f);
        const float span = upper - lower;
        horizontalT = span > 1.0e-5f ? std::clamp((wrapped - lower) / span, 0.0f, 1.0f) : 0.0f;
    }

    const auto valueAt = [&profile, horizontalCount](const std::uint32_t vertical,
                                                     const std::uint32_t horizontal) {
        return profile.values[static_cast<std::size_t>(vertical) * horizontalCount + horizontal];
    };
    const float low = valueAt(verticalLower, horizontalUpper) * (1.0f - horizontalT) +
                      valueAt(verticalLower, horizontalNext) * horizontalT;
    const float high = valueAt(verticalNext, horizontalUpper) * (1.0f - horizontalT) +
                       valueAt(verticalNext, horizontalNext) * horizontalT;
    return low + (high - low) * verticalT;
}

bool applyIesProfile(const asset::LightIesProfile& profile, hbg::render::Light& light) {
    const std::size_t verticalCount = profile.verticalAngles.size();
    const std::size_t horizontalCount = profile.horizontalAngles.size();
    if (verticalCount < 2 || horizontalCount == 0 ||
        profile.values.size() != verticalCount * horizontalCount) {
        return false;
    }
    float maximum = 0.0f;
    for (const float value : profile.values) {
        maximum = std::max(maximum, value);
    }
    if (maximum <= 0.0f) {
        return false;
    }

    if (light.type == hbg::render::LightType::Point) {
        constexpr std::uint32_t kLegacySize = hbg::render::kCookieLegacySize;
        const bool hadCookie = light.cookieType == hbg::render::LightCookieType::PointOctahedral;
        if (!hadCookie) {
            light.cookieMode = hbg::render::LightCookieMode::Clamp;
            light.cookieType = hbg::render::LightCookieType::PointOctahedral;
            light.cookieSamples.fill(1.0f);
        }
        for (std::uint32_t y = 0; y < kLegacySize; ++y) {
            for (std::uint32_t x = 0; x < kLegacySize; ++x) {
                const hbg::Vec2 uv((static_cast<float>(x) + 0.5f) / static_cast<float>(kLegacySize),
                                   (static_cast<float>(y) + 0.5f) /
                                       static_cast<float>(kLegacySize));
                const hbg::Vec3 direction = octahedralDecodeDirection(uv);
                const float vertical =
                    std::acos(std::clamp(direction.y, -1.0f, 1.0f)) * 57.2957795131f;
                float horizontal = std::atan2(direction.x, direction.z) * 57.2957795131f;
                if (horizontal < 0.0f) {
                    horizontal += 360.0f;
                }
                const float sample = std::clamp(
                    sampleIesProfile(profile, vertical, horizontal) / maximum, 0.0f, 1.0f);
                light.cookieSamples[static_cast<std::size_t>(y) * kLegacySize + x] *= sample;
            }
        }

        if (light.cookieNativeWidth == 0 || light.cookieNativeHeight == 0) {
            light.cookieNativeWidth = 64;
            light.cookieNativeHeight = 64;
            light.cookieNative.assign(64U * 64U, 1.0f);
        }
        for (std::uint32_t y = 0; y < light.cookieNativeHeight; ++y) {
            for (std::uint32_t x = 0; x < light.cookieNativeWidth; ++x) {
                const hbg::Vec2 uv(
                    (static_cast<float>(x) + 0.5f) / static_cast<float>(light.cookieNativeWidth),
                    (static_cast<float>(y) + 0.5f) / static_cast<float>(light.cookieNativeHeight));
                const hbg::Vec3 direction = octahedralDecodeDirection(uv);
                const float vertical =
                    std::acos(std::clamp(direction.y, -1.0f, 1.0f)) * 57.2957795131f;
                float horizontal = std::atan2(direction.x, direction.z) * 57.2957795131f;
                if (horizontal < 0.0f) {
                    horizontal += 360.0f;
                }
                const float sample = std::clamp(
                    sampleIesProfile(profile, vertical, horizontal) / maximum, 0.0f, 1.0f);
                light.cookieNative[static_cast<std::size_t>(y) * light.cookieNativeWidth + x] *=
                    sample;
            }
        }
        light.hasIes = true;
        return true;
    }

    float sliceMaximum = 0.0f;
    for (std::size_t index = 0; index < verticalCount; ++index) {
        sliceMaximum = std::max(sliceMaximum, profile.values[index * horizontalCount]);
    }
    if (sliceMaximum <= 0.0f) {
        return false;
    }

    for (std::uint32_t sample = 0; sample < hbg::render::kLightIesSampleCount; ++sample) {
        const float angle = 90.0f * static_cast<float>(sample) /
                            static_cast<float>(hbg::render::kLightIesSampleCount - 1);
        const float value = sampleIesProfile(profile, angle, 0.0f);
        light.iesSamples[sample] = std::clamp(value / sliceMaximum, 0.0f, 1.0f);
    }
    std::uint32_t lastVisible = 0;
    for (std::uint32_t sample = 0; sample < hbg::render::kLightIesSampleCount; ++sample) {
        if (light.iesSamples[sample] > 0.001f) {
            lastVisible = sample;
        }
    }
    const float cutoffAngle = 90.0f * static_cast<float>(lastVisible) /
                              static_cast<float>(hbg::render::kLightIesSampleCount - 1);
    light.iesCut = std::cos(cutoffAngle * 3.14159265358979323846f / 180.0f);
    light.hasIes = true;
    return true;
}

hbg::render::Camera::Projection toRenderProjection(const CameraProjection projection) {
    return projection == CameraProjection::Orthographic
               ? hbg::render::Camera::Projection::Orthographic
               : hbg::render::Camera::Projection::Perspective;
}

float sanitizeCameraAspect(const float aspect) {
    return std::isfinite(aspect) && aspect > 0.0f ? aspect : 1.7777778f;
}

Mat4 cameraWorldMatrix(const Vec3 position, const Quat sourceRotation) {
    Quat rotation = sourceRotation;
    const float lengthSquared = rotation.x * rotation.x + rotation.y * rotation.y +
                                rotation.z * rotation.z + rotation.w * rotation.w;
    if (lengthSquared > 1.0e-12f) {
        const float inverseLength = 1.0f / std::sqrt(lengthSquared);
        rotation.x *= inverseLength;
        rotation.y *= inverseLength;
        rotation.z *= inverseLength;
        rotation.w *= inverseLength;
    } else {
        rotation = Quat::identity();
    }

    const float x = rotation.x;
    const float y = rotation.y;
    const float z = rotation.z;
    const float w = rotation.w;
    const float xx = x * x;
    const float yy = y * y;
    const float zz = z * z;
    const float xy = x * y;
    const float xz = x * z;
    const float yz = y * z;
    const float xw = x * w;
    const float yw = y * w;
    const float zw = z * w;

    Mat4 matrix = Mat4::identity();
    matrix.values[0] = 1.0f - 2.0f * (yy + zz);
    matrix.values[1] = 2.0f * (xy + zw);
    matrix.values[2] = 2.0f * (xz - yw);
    matrix.values[4] = 2.0f * (xy - zw);
    matrix.values[5] = 1.0f - 2.0f * (xx + zz);
    matrix.values[6] = 2.0f * (yz + xw);
    matrix.values[8] = 2.0f * (xz + yw);
    matrix.values[9] = 2.0f * (yz - xw);
    matrix.values[10] = 1.0f - 2.0f * (xx + yy);
    matrix.values[12] = position.x;
    matrix.values[13] = position.y;
    matrix.values[14] = position.z;
    return matrix;
}

hbg::render::LightType toRenderLightType(const LightType type) {
    switch (type) {
    case LightType::Directional:
        return hbg::render::LightType::Directional;
    case LightType::Point:
        return hbg::render::LightType::Point;
    case LightType::Spot:
        return hbg::render::LightType::Spot;
    case LightType::Area:
        return hbg::render::LightType::Area;
    }
    return hbg::render::LightType::Point;
}

hbg::render::LightCookieMode toRenderCookieMode(const LightCookieMode mode) {
    switch (mode) {
    case LightCookieMode::None:
        return hbg::render::LightCookieMode::None;
    case LightCookieMode::Clamp:
        return hbg::render::LightCookieMode::Clamp;
    case LightCookieMode::Repeat:
        return hbg::render::LightCookieMode::Repeat;
    }
    return hbg::render::LightCookieMode::None;
}

hbg::render::LightCookieType toRenderCookieType(const LightCookieType type) {
    switch (type) {
    case LightCookieType::None:
        return hbg::render::LightCookieType::None;
    case LightCookieType::Spot2D:
        return hbg::render::LightCookieType::Spot2D;
    case LightCookieType::PointOctahedral:
        return hbg::render::LightCookieType::PointOctahedral;
    }
    return hbg::render::LightCookieType::None;
}

hbg::render::LightAreaShape toRenderAreaShape(const LightAreaShape shape) {
    switch (shape) {
    case LightAreaShape::Rectangle:
        return hbg::render::LightAreaShape::Rectangle;
    case LightAreaShape::Tube:
        return hbg::render::LightAreaShape::Tube;
    case LightAreaShape::Disc:
        return hbg::render::LightAreaShape::Disc;
    }
    return hbg::render::LightAreaShape::Rectangle;
}

hbg::render::ShadowUpdateMode toRenderShadowUpdate(const ShadowUpdateMode mode) {
    switch (mode) {
    case ShadowUpdateMode::EveryFrame:
        return hbg::render::ShadowUpdateMode::EveryFrame;
    case ShadowUpdateMode::OnEnable:
        return hbg::render::ShadowUpdateMode::OnEnable;
    case ShadowUpdateMode::OnDemand:
        return hbg::render::ShadowUpdateMode::OnDemand;
    }
    return hbg::render::ShadowUpdateMode::EveryFrame;
}

#endif

} // namespace

bool CameraSyncSystem::update(World& world, hbg::render::RenderScene& scene, std::string* error) {
#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    (void)world;
    (void)scene;
    cameraStates_.clear();
    stats_ = {};
    return fail(error, "hbg renderer is unavailable");
#else
    if (error != nullptr) {
        error->clear();
    }
    cameraStates_.clear();
    stats_ = {};

    struct SyncedCamera {
        CameraViewState view;
        hbg::render::Camera camera;
    };

    entt::registry& registry = world.registry();
    const auto view = registry.view<Camera>();
    std::vector<SyncedCamera> cameras;
    cameras.reserve(view.size());
    for (const entt::entity entity : view) {
        ++stats_.cameras;
        const Mat4* worldMatrix = entityWorldMatrix(registry, entity);
        if (worldMatrix == nullptr) {
            ++stats_.skipped;
            continue;
        }

        const Camera& source = registry.get<Camera>(entity);
        SyncedCamera synced;
        synced.view.clearColor = source.clearColor;
        synced.view.cullingMask = source.cullingMask;
        synced.view.priority = source.priority;
        synced.camera.projection = toRenderProjection(source.projection);
        synced.camera.yfov = source.yfov;
        synced.camera.aspect = source.aspect;
        synced.camera.nearClip = source.nearClip;
        synced.camera.farClip = source.farClip;
        synced.camera.xmag = source.xmag;
        synced.camera.ymag = source.ymag;
        synced.camera.clearColor = source.clearColor;
#if defined(HBN_HAS_HDRP)
        synced.camera.cullingMask = source.cullingMask;
#endif
        synced.camera.world = *worldMatrix;
        if (const Name* name = registry.try_get<Name>(entity)) {
            synced.camera.name = name->value;
        }
        cameras.push_back(std::move(synced));
    }

    std::stable_sort(cameras.begin(), cameras.end(),
                     [](const SyncedCamera& lhs, const SyncedCamera& rhs) {
                         return lhs.view.priority > rhs.view.priority;
                     });

    const float frameAspect = sanitizeCameraAspect(cameraFrame_.aspect);
    scene.cameras.clear();
    scene.cameras.reserve(cameras.size() + (cameraFrame_.hasCamera ? 1U : 0U));
    cameraStates_.clear();
    cameraStates_.reserve(cameras.size() + (cameraFrame_.hasCamera ? 1U : 0U));
    if (cameraFrame_.hasCamera) {
        SyncedCamera synced;
        synced.view.clearColor = cameraFrame_.clearColor;
        synced.view.cullingMask = cameraFrame_.cullingMask;
        synced.view.priority = cameraFrame_.priority;
        synced.camera.projection = cameraFrame_.orthographic
                                       ? hbg::render::Camera::Projection::Orthographic
                                       : hbg::render::Camera::Projection::Perspective;
        synced.camera.yfov = cameraFrame_.fieldOfView;
        synced.camera.aspect = frameAspect;
        synced.camera.nearClip = cameraFrame_.nearClip;
        synced.camera.farClip = cameraFrame_.farClip;
        const float orthographicSize =
            std::isfinite(cameraFrame_.orthographicSize) && cameraFrame_.orthographicSize > 0.0f
                ? cameraFrame_.orthographicSize
                : 5.0f;
        synced.camera.xmag = orthographicSize * frameAspect;
        synced.camera.ymag = orthographicSize;
        synced.camera.clearColor = cameraFrame_.clearColor;
#if defined(HBN_HAS_HDRP)
        synced.camera.cullingMask = cameraFrame_.cullingMask;
#endif
        synced.camera.world = cameraWorldMatrix(cameraFrame_.position, cameraFrame_.rotation);
        const entt::entity source = world.lookup(cameraFrame_.camera);
        if (source != entt::null) {
            if (const Name* name = registry.try_get<Name>(source)) {
                synced.camera.name = name->value;
            }
        }
        if (synced.camera.name.empty()) {
            synced.camera.name = "CineRig";
        }
        cameraStates_.push_back(synced.view);
        scene.cameras.push_back(std::move(synced.camera));
        ++stats_.overrides;
    }
    for (SyncedCamera& synced : cameras) {
        cameraStates_.push_back(synced.view);
        scene.cameras.push_back(std::move(synced.camera));
    }
    stats_.synced = scene.cameras.size();
    return true;
#endif
}

void CameraSyncSystem::setCameraFrame(const camera::CameraFrame& frame) noexcept {
    cameraFrame_ = frame;
}

void CameraSyncSystem::clearCameraFrame() noexcept { cameraFrame_ = {}; }

const std::vector<CameraViewState>& CameraSyncSystem::cameraStates() const noexcept {
    return cameraStates_;
}

const CameraViewState* CameraSyncSystem::activeCamera() const noexcept {
    return cameraStates_.empty() ? nullptr : &cameraStates_.front();
}

const CameraSyncStats& CameraSyncSystem::stats() const noexcept { return stats_; }

void CameraSyncSystem::reset() noexcept {
    cameraStates_.clear();
    stats_ = {};
    cameraFrame_ = {};
}

void LightSyncSystem::setAssetRegistry(const asset::RenderAssetRegistry* assets) noexcept {
    assets_ = assets;
}

bool LightSyncSystem::update(World& world, hbg::render::RenderScene& scene, std::string* error) {
#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    (void)world;
    (void)scene;
    stats_ = {};
    return fail(error, "hbg renderer is unavailable");
#else
    if (error != nullptr) {
        error->clear();
    }
    stats_ = {};

    entt::registry& registry = world.registry();
    const auto view = registry.view<Light>();
    scene.lights.clear();
    scene.lights.reserve(view.size());
    for (const entt::entity entity : view) {
        ++stats_.lights;
        const Mat4* worldMatrix = entityWorldMatrix(registry, entity);
        if (worldMatrix == nullptr) {
            ++stats_.skipped;
            continue;
        }

        const Light& source = registry.get<Light>(entity);
        hbg::render::Light target;
        target.type = toRenderLightType(source.type);
        target.color = source.color;
        target.intensity = source.intensity;
        target.range = source.range;
        target.innerConeAngle = source.innerConeAngle;
        target.outerConeAngle = source.outerConeAngle;
        target.areaShape = toRenderAreaShape(source.areaShape);
        target.areaWidth = source.areaWidth;
        target.areaHeight = source.areaHeight;
        target.areaShadowCone = source.areaShadowCone;
        target.world = *worldMatrix;
        target.castShadows = source.castShadows;
        target.shadowConfigured = source.shadowConfigured;
        target.lightLayerMask = source.lightLayerMask;
        target.cookieScale = source.cookieScale;
        target.cookieOffset = source.cookieOffset;
        if (source.cookie.valid()) {
            bool loaded = false;
            if (assets_ != nullptr) {
                const std::optional<asset::LightCookieImage> image =
                    assets_->lightCookie(source.cookie);
                if (image.has_value()) {
                    target.cookieMode = toRenderCookieMode(source.cookieMode);
                    target.cookieType = toRenderCookieType(source.cookieType);
                    if (target.cookieMode == hbg::render::LightCookieMode::None) {
                        target.cookieMode = hbg::render::LightCookieMode::Clamp;
                    }
                    if (target.cookieType == hbg::render::LightCookieType::None) {
                        target.cookieType = source.type == LightType::Point
                                                ? hbg::render::LightCookieType::PointOctahedral
                                                : hbg::render::LightCookieType::Spot2D;
                    }
                    loaded = loadCookieSamples(*image, target);
                }
            }
            if (loaded) {
                ++stats_.cookies;
            } else {
                target.cookieMode = hbg::render::LightCookieMode::None;
                target.cookieType = hbg::render::LightCookieType::None;
                ++stats_.missingAssets;
            }
        }
        if (source.hasIes) {
            bool applied = false;
            if (assets_ != nullptr) {
                if (const asset::LightIesProfile* profile = assets_->lightIes(source.ies);
                    profile != nullptr) {
                    applied = applyIesProfile(*profile, target);
                }
            }
            if (applied) {
                ++stats_.ies;
            } else {
                target.hasIes = false;
                target.iesCut = 0.0f;
                ++stats_.missingAssets;
            }
        }
        target.shadow.dimmer = source.shadow.dimmer;
        target.shadow.fadeDistance = source.shadow.fadeDistance;
        target.shadow.nearPlane = source.shadow.nearPlane;
        target.shadow.resolution = source.shadow.resolution;
        target.shadow.tint = source.shadow.tint;
        target.shadow.penumbraTint = source.shadow.penumbraTint;
        target.shadow.updateMode = toRenderShadowUpdate(source.shadow.updateMode);
        target.shadow.contactShadows = source.shadow.contactShadows;
        target.shadow.softness = source.shadow.softness;
        target.shadow.blockerSamples = source.shadow.blockerSamples;
        target.shadow.filterSamples = source.shadow.filterSamples;
        if (const Name* name = registry.try_get<Name>(entity)) {
            target.name = name->value;
        }
        scene.lights.push_back(std::move(target));
    }
    stats_.synced = scene.lights.size();
    return true;
#endif
}

const LightSyncStats& LightSyncSystem::stats() const noexcept { return stats_; }

void LightSyncSystem::reset() noexcept { stats_ = {}; }

} // namespace hbn::scene
