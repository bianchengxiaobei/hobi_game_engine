#include <hbn/terrain/terrain_atlas.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

namespace hbn::terrain {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

struct Color {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;
};

std::size_t wrapIndex(const std::int32_t value, const std::uint32_t size) noexcept {
    const std::int32_t wrapped =
        ((value % static_cast<std::int32_t>(size)) + static_cast<std::int32_t>(size)) %
        static_cast<std::int32_t>(size);
    return static_cast<std::size_t>(wrapped);
}

Color sampleLayer(const std::span<const std::uint8_t> pixels, const std::uint32_t width,
                  const std::uint32_t height, const float u, const float v) noexcept {
    const float x = u * static_cast<float>(width) - 0.5f;
    const float y = v * static_cast<float>(height) - 0.5f;
    const auto x0 = static_cast<std::int32_t>(std::floor(x));
    const auto y0 = static_cast<std::int32_t>(std::floor(y));
    const float fx = x - static_cast<float>(x0);
    const float fy = y - static_cast<float>(y0);
    const auto pixel = [&](const std::uint32_t px, const std::uint32_t py,
                           const std::size_t channel) {
        return static_cast<float>(
                   pixels[(static_cast<std::size_t>(py) * width + px) * 4 + channel]) /
               255.0f;
    };
    Color result;
    const std::size_t xa = wrapIndex(x0, width);
    const std::size_t xb = wrapIndex(x0 + 1, width);
    const std::size_t ya = wrapIndex(y0, height);
    const std::size_t yb = wrapIndex(y0 + 1, height);
    const auto blend = [&](const std::size_t offset) {
        const float top =
            pixel(static_cast<std::uint32_t>(xa), static_cast<std::uint32_t>(ya), offset);
        const float topRight =
            pixel(static_cast<std::uint32_t>(xb), static_cast<std::uint32_t>(ya), offset);
        const float bottom =
            pixel(static_cast<std::uint32_t>(xa), static_cast<std::uint32_t>(yb), offset);
        const float bottomRight =
            pixel(static_cast<std::uint32_t>(xb), static_cast<std::uint32_t>(yb), offset);
        return (top * (1.0f - fx) + topRight * fx) * (1.0f - fy) +
               (bottom * (1.0f - fx) + bottomRight * fx) * fy;
    };
    result.r = blend(0);
    result.g = blend(1);
    result.b = blend(2);
    result.a = blend(3);
    return result;
}

Color sampleSplat(const TerrainSplatMap& splat, const float u, const float v) noexcept {
    const float x = std::clamp(u, 0.0f, 1.0f) * static_cast<float>(splat.resolution - 1);
    const float y = std::clamp(v, 0.0f, 1.0f) * static_cast<float>(splat.resolution - 1);
    const auto x0 = static_cast<std::uint32_t>(std::floor(x));
    const auto y0 = static_cast<std::uint32_t>(std::floor(y));
    const std::uint32_t x1 = std::min(x0 + 1, splat.resolution - 1);
    const std::uint32_t y1 = std::min(y0 + 1, splat.resolution - 1);
    const float fx = x - static_cast<float>(x0);
    const float fy = y - static_cast<float>(y0);
    const auto texel = [&](const std::uint32_t px, const std::uint32_t py,
                           const std::size_t channel) {
        return static_cast<float>(
                   splat.weights[(static_cast<std::size_t>(py) * splat.resolution + px) * 4 +
                                 channel]) /
               255.0f;
    };
    Color result;
    const auto blend = [&](const std::size_t channel) {
        const float top = texel(x0, y0, channel) * (1.0f - fx) + texel(x1, y0, channel) * fx;
        const float bottom = texel(x0, y1, channel) * (1.0f - fx) + texel(x1, y1, channel) * fx;
        return top * (1.0f - fy) + bottom * fy;
    };
    result.r = blend(0);
    result.g = blend(1);
    result.b = blend(2);
    result.a = blend(3);
    return result;
}

std::uint8_t encodeByte(const float value) noexcept {
    return static_cast<std::uint8_t>(std::clamp(std::lround(value * 255.0f), 0L, 255L));
}

} // namespace

bool buildTerrainAtlas(const TerrainSplatMap& splat,
                       const std::span<const TerrainAtlasLayer> layers,
                       const std::uint32_t resolution, TerrainAtlasImage& out, std::string* error) {
    if (layers.empty() || layers.size() > kTerrainMaxLayers) {
        return fail(error, "terrain atlas layer count is out of range");
    }
    if (resolution == 0 || resolution > kTerrainMaxResolution) {
        return fail(error, "terrain atlas resolution is invalid");
    }
    if (splat.resolution == 0 ||
        splat.weights.size() != static_cast<std::size_t>(splat.resolution) * splat.resolution * 4) {
        return fail(error, "terrain atlas splat map is invalid");
    }
    bool hasNormal = false;
    for (const TerrainAtlasLayer& layer : layers) {
        const std::size_t bytes = static_cast<std::size_t>(layer.width) * layer.height * 4;
        if (layer.width == 0 || layer.height == 0 || layer.albedo.size() != bytes ||
            (!layer.normal.empty() && layer.normal.size() != bytes)) {
            return fail(error, "terrain atlas layer image is invalid");
        }
        if (!(layer.tiling > 0.0f) || !std::isfinite(layer.tiling)) {
            return fail(error, "terrain atlas layer tiling is invalid");
        }
        hasNormal = hasNormal || !layer.normal.empty();
    }

    TerrainAtlasImage result;
    result.width = resolution;
    result.height = resolution;
    result.albedo.resize(static_cast<std::size_t>(resolution) * resolution * 4);
    if (hasNormal) {
        result.normal.resize(result.albedo.size());
    }

    for (std::uint32_t y = 0; y < resolution; ++y) {
        const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(resolution);
        for (std::uint32_t x = 0; x < resolution; ++x) {
            const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(resolution);
            const Color weights = sampleSplat(splat, u, v);
            const float weightValues[4] = {weights.r, weights.g, weights.b, weights.a};
            float total = 0.0f;
            for (std::size_t index = 0; index < layers.size(); ++index) {
                total += weightValues[index];
            }
            Color albedo{0.0f, 0.0f, 0.0f, 0.0f};
            float nx = 0.0f;
            float ny = 0.0f;
            float nz = 0.0f;
            for (std::size_t index = 0; index < layers.size(); ++index) {
                const float weight =
                    total > 1.0e-6f ? weightValues[index] / total : (index == 0 ? 1.0f : 0.0f);
                if (weight <= 0.0f) {
                    continue;
                }
                const TerrainAtlasLayer& layer = layers[index];
                const float layerU = std::fmod(u * layer.tiling, 1.0f);
                const float layerV = std::fmod(v * layer.tiling, 1.0f);
                const Color color =
                    sampleLayer(layer.albedo, layer.width, layer.height, layerU, layerV);
                albedo.r += color.r * weight;
                albedo.g += color.g * weight;
                albedo.b += color.b * weight;
                albedo.a += color.a * weight;
                if (hasNormal) {
                    if (layer.normal.empty()) {
                        nz += weight;
                    } else {
                        const Color normal =
                            sampleLayer(layer.normal, layer.width, layer.height, layerU, layerV);
                        nx += (normal.r * 2.0f - 1.0f) * weight;
                        ny += (normal.g * 2.0f - 1.0f) * weight;
                        nz += (normal.b * 2.0f - 1.0f) * weight;
                    }
                }
            }
            const std::size_t pixel = (static_cast<std::size_t>(y) * resolution + x) * 4;
            result.albedo[pixel] = encodeByte(albedo.r);
            result.albedo[pixel + 1] = encodeByte(albedo.g);
            result.albedo[pixel + 2] = encodeByte(albedo.b);
            result.albedo[pixel + 3] = encodeByte(albedo.a);
            if (hasNormal) {
                const float length = std::sqrt(nx * nx + ny * ny + nz * nz);
                if (length > 1.0e-6f) {
                    nx /= length;
                    ny /= length;
                    nz /= length;
                } else {
                    nx = 0.0f;
                    ny = 0.0f;
                    nz = 1.0f;
                }
                result.normal[pixel] = encodeByte(nx * 0.5f + 0.5f);
                result.normal[pixel + 1] = encodeByte(ny * 0.5f + 0.5f);
                result.normal[pixel + 2] = encodeByte(nz * 0.5f + 0.5f);
                result.normal[pixel + 3] = 255;
            }
        }
    }

    out = std::move(result);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace hbn::terrain
