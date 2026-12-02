#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include <hbn/terrain/terrain_asset.hpp>

namespace hbn::terrain {

// Owned layer source used by render caches; the spans version below is for
// transient baking calls.
struct TerrainAtlasLayerSource {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> albedo;
    std::vector<std::uint8_t> normal;
    float tiling = 1.0f;
};

// One splat layer source. Albedo is tightly packed RGBA8; normal is optional
// tangent-space RGBA8 and may be empty. Tiling wraps in normalized UV space.
struct TerrainAtlasLayer {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::span<const std::uint8_t> albedo;
    std::span<const std::uint8_t> normal;
    float tiling = 1.0f;
};

struct TerrainAtlasImage {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> albedo;
    std::vector<std::uint8_t> normal;

    bool hasNormal() const noexcept { return !normal.empty(); }
};

// Bakes up to four RGBA8 layers into a chunk atlas using TerrainSplatMap
// weights. Weights are normalized per texel; a zero-weight texel uses layer 0.
bool buildTerrainAtlas(const TerrainSplatMap& splat, std::span<const TerrainAtlasLayer> layers,
                       std::uint32_t resolution, TerrainAtlasImage& out,
                       std::string* error = nullptr);

} // namespace hbn::terrain
