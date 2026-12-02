#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <hbn/core/math.hpp>
#include <hbn/terrain/terrain_asset.hpp>

namespace hbn::terrain {

inline constexpr std::uint32_t kTerrainLodLevels = 4;

struct TerrainVertex {
    Vec3 position{};
    Vec3 normal{0.0f, 1.0f, 0.0f};
    Vec2 uv{};
};

struct TerrainChunkMesh {
    std::uint32_t lod = 0;
    std::uint32_t stride = 1;
    std::uint32_t gridResolution = 0;
    float chunkSize = 0.0f;
    float skirtDepth = 0.0f;
    std::vector<TerrainVertex> vertices;
    std::vector<std::uint32_t> indices;
};

struct TerrainChunkBuildDesc {
    std::uint32_t lod = 0;
    float chunkSize = 64.0f;
    float heightScale = 1.0f;
    float skirtDepth = 1.0f;
    Vec3 origin{};
};

// Builds a CPU chunk mesh from a normalized heightfield. LOD 0 uses every
// height sample; LOD n uses a stride of 2^n and requires the sample count to
// divide exactly. A vertical skirt closes chunk boundaries.
bool buildTerrainChunkMesh(const TerrainHeightfield& heightfield, const TerrainChunkBuildDesc& desc,
                           TerrainChunkMesh& out, std::string* error = nullptr);

// Conservative world-space skirt depth that covers the vertical error between
// this LOD and its neighbor. LOD 0 uses the maximum error against all coarser
// LODs so a fine chunk also closes cracks under a coarse neighbor. Returns 0
// for invalid input.
float terrainSeamSkirtDepth(const TerrainHeightfield& heightfield, float heightScale,
                            std::uint32_t lod) noexcept;

} // namespace hbn::terrain
