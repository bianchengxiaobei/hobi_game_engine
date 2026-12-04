#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <hbn/core/math.hpp>

namespace hbn::vegetation {

inline constexpr std::uint32_t kVegetationSchema = 1;
inline constexpr std::uint32_t kVegetationMaxLayers = 8;
inline constexpr std::uint32_t kVegetationMaxSpeciesPerLayer = 32;
inline constexpr std::uint32_t kVegetationMaxLodDistances = 8;
inline constexpr std::uint32_t kVegetationMaxDensityResolution = 4097;

enum class VegetationDensityFormat : std::uint8_t {
    R8,
    RGBA8,
};

struct VegetationDensityDesc {
    std::string address;
    VegetationDensityFormat format = VegetationDensityFormat::R8;
};

struct VegetationGameplay {
    bool enabled = false;
    float colliderRadius = 0.45f;
    float colliderHeight = 3.0f;
    float friction = 0.6f;
};

struct VegetationWind {
    // Multipliers applied to VegetationRenderConfig::windStrength/windSpeed.
    float strength = 1.0f;
    float speed = 1.0f;
};

struct VegetationSpecies {
    std::string mesh;
    std::string material;
    float densityPerSquareMeter = 0.1f;
    Vec2 scale{0.8f, 1.3f};
    float maxSlopeDegrees = 35.0f;
    Vec2 heightRange{0.0f, 250.0f};
    std::vector<float> lodDistances{40.0f, 120.0f};
    VegetationGameplay gameplay;
    VegetationWind wind;
};

struct VegetationLayer {
    VegetationDensityDesc density;
    std::vector<VegetationSpecies> species;
};

struct VegetationAsset {
    std::uint32_t schema = kVegetationSchema;
    std::string name;
    std::string cell;
    std::uint32_t seed = 0;
    std::vector<VegetationLayer> layers;
};

bool parseVegetationAsset(std::string_view text, VegetationAsset& out,
                          std::string* error = nullptr);
bool parseVegetationAsset(std::span<const std::byte> bytes, VegetationAsset& out,
                          std::string* error = nullptr);
std::string serializeVegetationAsset(const VegetationAsset& asset);

// Decoded density map in row-major order. R8 stores one byte per texel;
// RGBA8 uses the alpha channel as density so RGB can carry masks/debug data.
struct VegetationDensity {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    VegetationDensityFormat format = VegetationDensityFormat::R8;
    std::vector<std::uint8_t> texels;

    // Bilinear sample in normalized coordinates, clamped at the edges. An
    // invalid or empty map returns 0.
    float sample(float u, float v) const noexcept;
};

bool decodeVegetationDensity(std::span<const std::byte> bytes, std::uint32_t width,
                             std::uint32_t height, VegetationDensityFormat format,
                             VegetationDensity& out, std::string* error = nullptr);

} // namespace hbn::vegetation
