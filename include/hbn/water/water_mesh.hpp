#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include <hbn/core/math.hpp>
#include <hbn/water/water_asset.hpp>

namespace hbn::water {

using WaterHeightSampler = std::function<float(Vec3)>;

struct WaterVertex {
    Vec3 position{};
    Vec3 normal{0.0f, 1.0f, 0.0f};
    Vec2 uv{};
};

struct WaterSurfaceMesh {
    std::vector<WaterVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::size_t wetVertices = 0;
    std::size_t dryQuads = 0;
};

struct WaterSurfaceConfig {
    // Quads per side. Coordinates are world-space so adjacent volumes share
    // the same terrain sampling grid when their bounds line up.
    std::uint32_t resolution = 16;
    std::uint32_t textureResolution = 32;
    // A vertex is dry when the terrain is within this distance of the surface.
    float minimumDepth = 0.01f;
    // When true, quads whose four corners are all dry are omitted. Partially
    // dry quads remain and rely on the shore alpha in the surface texture.
    bool clipDryQuads = true;
};

// Builds a flat, upward-facing surface clipped to the water volume. Terrain
// height is sampled at every grid vertex; when the sampler is empty the full
// volume depth is used. The mesh is world-space and uses normalized XZ UVs.
bool buildWaterSurfaceMesh(const WaterVolume& volume, const WaterHeightSampler& sampleHeight,
                           const WaterSurfaceConfig& config, WaterSurfaceMesh& out,
                           std::string* error = nullptr);

// Bakes shallow/deep color and shore alpha into a tightly packed RGBA8 texture.
// Dry texels are fully transparent; alpha fades over the first quarter of the
// volume depth so the surface blends into the terrain edge.
bool buildWaterSurfaceTexture(const WaterVolume& volume, const WaterHeightSampler& sampleHeight,
                              std::uint32_t width, std::uint32_t height,
                              std::vector<std::uint8_t>& rgba, std::string* error = nullptr);

} // namespace hbn::water
