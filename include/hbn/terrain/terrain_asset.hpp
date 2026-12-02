#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::terrain {

inline constexpr std::uint32_t kTerrainSchema = 1;
inline constexpr std::uint32_t kTerrainMaxResolution = 4097;
inline constexpr std::uint32_t kTerrainMaxLayers = 4;

enum class TerrainHeightFormat : std::uint8_t {
    R16,
    R32,
};

struct TerrainLayer {
    std::string material;
    float tiling = 1.0f;
};

// JSON descriptor for a terrain chunk. Height and splat payloads are separate
// raw assets addressed by the manifest.
struct TerrainAsset {
    std::uint32_t schema = kTerrainSchema;
    std::string name;
    float chunkSize = 64.0f;
    std::uint32_t resolution = 129;
    float heightScale = 1.0f;
    std::string heightmapAddress;
    TerrainHeightFormat heightmapFormat = TerrainHeightFormat::R16;
    std::string splatAddress;
    std::vector<TerrainLayer> layers;
    std::uint32_t lodLevels = 4;
    std::uint32_t collisionLayer = 1;
    std::uint32_t collisionMask = 0xffffffffU;
};

bool parseTerrainAsset(std::string_view text, TerrainAsset& out, std::string* error = nullptr);
bool parseTerrainAsset(std::span<const std::byte> bytes, TerrainAsset& out,
                       std::string* error = nullptr);
std::string serializeTerrainAsset(const TerrainAsset& asset);

// Decoded normalized heightfield. Heights are in source units before
// TerrainAsset::heightScale is applied by the consumer.
struct TerrainHeightfield {
    std::uint32_t resolution = 0;
    std::vector<float> heights;

    // Bilinear sample with normalized coordinates. Values are clamped to the
    // valid range; an empty heightfield returns 0.
    float sample(float u, float v) const noexcept;
};

bool decodeTerrainHeightfield(std::span<const std::byte> bytes, TerrainHeightFormat format,
                              std::uint32_t resolution, TerrainHeightfield& out,
                              std::string* error = nullptr);

// RGBA8 layer weights. Each texel stores up to four layer weights.
struct TerrainSplatMap {
    std::uint32_t resolution = 0;
    std::vector<std::uint8_t> weights;
};

bool decodeTerrainSplatMap(std::span<const std::byte> bytes, std::uint32_t resolution,
                           TerrainSplatMap& out, std::string* error = nullptr);

} // namespace hbn::terrain
