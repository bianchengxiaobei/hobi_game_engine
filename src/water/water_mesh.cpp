#include <hbn/water/water_mesh.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

namespace hbn::water {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

float waterDepth(const WaterVolume& volume, const WaterHeightSampler& sampleHeight, const float x,
                 const float z) {
    const float terrain = sampleHeight ? sampleHeight(Vec3{x, volume.surfaceHeight, z})
                                       : volume.surfaceHeight - volume.depth;
    if (!std::isfinite(terrain)) {
        return 0.0f;
    }
    return volume.surfaceHeight - terrain;
}

std::uint8_t toByte(const float value) {
    const float clamped = std::clamp(value, 0.0f, 1.0f);
    return static_cast<std::uint8_t>(std::lround(clamped * 255.0f));
}

Vec3 lerp(const Vec3 a, const Vec3 b, const float t) {
    return Vec3{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}

} // namespace

bool buildWaterSurfaceMesh(const WaterVolume& volume, const WaterHeightSampler& sampleHeight,
                           const WaterSurfaceConfig& config, WaterSurfaceMesh& out,
                           std::string* error) {
    if (!validateWaterVolume(volume, error)) {
        return false;
    }
    if (config.resolution == 0 || config.resolution > 1024) {
        return fail(error, "water surface resolution is out of range");
    }
    if (!std::isfinite(config.minimumDepth) || config.minimumDepth < 0.0f) {
        return fail(error, "water surface minimumDepth must be finite and non-negative");
    }

    out = {};
    const std::uint32_t resolution = config.resolution;
    const std::uint32_t stride = resolution + 1;
    const float minX = volume.center.x - volume.extents.x;
    const float minZ = volume.center.z - volume.extents.z;
    const float sizeX = volume.extents.x * 2.0f;
    const float sizeZ = volume.extents.z * 2.0f;

    out.vertices.reserve(static_cast<std::size_t>(stride) * stride);
    std::vector<std::uint8_t> wet(static_cast<std::size_t>(stride) * stride, 0);
    for (std::uint32_t row = 0; row <= resolution; ++row) {
        const float v = static_cast<float>(row) / static_cast<float>(resolution);
        for (std::uint32_t column = 0; column <= resolution; ++column) {
            const float u = static_cast<float>(column) / static_cast<float>(resolution);
            const Vec3 position{minX + sizeX * u, volume.surfaceHeight, minZ + sizeZ * v};
            WaterVertex vertex;
            vertex.position = position;
            vertex.uv = Vec2{u, v};
            out.vertices.push_back(vertex);
            const float depth = waterDepth(volume, sampleHeight, position.x, position.z);
            const bool isWet = depth > config.minimumDepth;
            wet[static_cast<std::size_t>(row) * stride + column] = isWet ? 1 : 0;
            if (isWet) {
                ++out.wetVertices;
            }
        }
    }

    out.indices.reserve(static_cast<std::size_t>(resolution) * resolution * 6);
    for (std::uint32_t row = 0; row < resolution; ++row) {
        for (std::uint32_t column = 0; column < resolution; ++column) {
            const std::uint32_t a = row * stride + column;
            const std::uint32_t b = a + 1;
            const std::uint32_t c = a + stride;
            const std::uint32_t d = c + 1;
            const bool wetQuad = wet[a] != 0 || wet[b] != 0 || wet[c] != 0 || wet[d] != 0;
            if (config.clipDryQuads && !wetQuad) {
                ++out.dryQuads;
                continue;
            }
            out.indices.push_back(a);
            out.indices.push_back(c);
            out.indices.push_back(b);
            out.indices.push_back(b);
            out.indices.push_back(c);
            out.indices.push_back(d);
        }
    }

    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool buildWaterSurfaceTexture(const WaterVolume& volume, const WaterHeightSampler& sampleHeight,
                              const std::uint32_t width, const std::uint32_t height,
                              std::vector<std::uint8_t>& rgba, std::string* error) {
    if (!validateWaterVolume(volume, error)) {
        return false;
    }
    if (width == 0 || height == 0 || width > 2048 || height > 2048) {
        return fail(error, "water texture size is out of range");
    }

    rgba.assign(static_cast<std::size_t>(width) * height * 4, 0);
    const float minX = volume.center.x - volume.extents.x;
    const float minZ = volume.center.z - volume.extents.z;
    const float sizeX = volume.extents.x * 2.0f;
    const float sizeZ = volume.extents.z * 2.0f;
    const float edgeSpan = std::max(volume.depth * 0.25f, 0.01f);
    const Vec3 shallow{volume.shallowColor.x, volume.shallowColor.y, volume.shallowColor.z};
    const Vec3 deep{volume.deepColor.x, volume.deepColor.y, volume.deepColor.z};

    for (std::uint32_t row = 0; row < height; ++row) {
        const float v = (static_cast<float>(row) + 0.5f) / static_cast<float>(height);
        for (std::uint32_t column = 0; column < width; ++column) {
            const float u = (static_cast<float>(column) + 0.5f) / static_cast<float>(width);
            const float depth =
                waterDepth(volume, sampleHeight, minX + sizeX * u, minZ + sizeZ * v);
            const std::size_t offset = (static_cast<std::size_t>(row) * width + column) * 4;
            if (!(depth > 0.0f)) {
                continue;
            }
            const float depthT = std::clamp(depth / volume.depth, 0.0f, 1.0f);
            float edge = std::clamp(depth / edgeSpan, 0.0f, 1.0f);
            edge = edge * edge * (3.0f - 2.0f * edge);
            Vec3 color = lerp(shallow, deep, depthT);
            const float foam = volume.foam * (1.0f - depthT) * edge * 0.35f;
            color = lerp(color, Vec3{1.0f, 1.0f, 1.0f}, foam);
            const float alpha =
                (volume.shallowColor.w + (volume.deepColor.w - volume.shallowColor.w) * depthT) *
                edge;
            rgba[offset] = toByte(color.x);
            rgba[offset + 1] = toByte(color.y);
            rgba[offset + 2] = toByte(color.z);
            rgba[offset + 3] = toByte(alpha);
        }
    }

    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace hbn::water
