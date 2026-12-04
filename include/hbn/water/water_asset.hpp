#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <hbn/core/math.hpp>

namespace hbn::water {

inline constexpr std::uint32_t kWaterSchema = 1;
inline constexpr std::uint32_t kWaterMaxVolumes = 4096;
inline constexpr std::uint32_t kWaterMaxReflectionResolution = 4096;

struct WaterVolume {
    std::string name;
    // World-space XZ center and half extents. Y extents are ignored by the
    // surface builder; surfaceHeight is authoritative.
    Vec3 center{};
    Vec3 extents{1.0f, 0.0f, 1.0f};
    float surfaceHeight = 0.0f;
    float depth = 1.0f;
    Vec4 shallowColor{0.20f, 0.55f, 0.65f, 0.75f};
    Vec4 deepColor{0.02f, 0.12f, 0.20f, 0.95f};
    Vec2 flow{};
    float foam = 0.0f;
    bool reflection = false;
    bool refraction = false;
    std::uint32_t renderLayer = 0;
};

struct WaterSettings {
    std::string material;
    std::uint32_t reflectionResolution = 256;
    float flowScale = 1.0f;
    float foamScale = 1.0f;
    float defaultDepth = 1.0f;
    Vec4 shallowColor{0.20f, 0.55f, 0.65f, 0.75f};
    Vec4 deepColor{0.02f, 0.12f, 0.20f, 0.95f};
    bool reflections = true;
};

// JSON descriptor for one cell water sidecar. A world can reference multiple
// sidecars per cell; each sidecar owns one or more volumes.
struct WaterAsset {
    std::uint32_t schema = kWaterSchema;
    std::string name;
    WaterSettings settings{};
    std::vector<WaterVolume> volumes;
};

bool parseWaterAsset(std::string_view text, WaterAsset& out, std::string* error = nullptr);
// World-level defaults are copied into out.settings before the sidecar's own
// settings are applied; volumes that omit colors/depth inherit the result.
bool parseWaterAsset(std::string_view text, WaterAsset& out, const WaterSettings& defaults,
                     std::string* error = nullptr);
bool parseWaterAsset(std::span<const std::byte> bytes, WaterAsset& out,
                     std::string* error = nullptr);
bool parseWaterAsset(std::span<const std::byte> bytes, WaterAsset& out,
                     const WaterSettings& defaults, std::string* error = nullptr);
std::string serializeWaterAsset(const WaterAsset& asset);

bool validateWaterVolume(const WaterVolume& volume, std::string* error = nullptr);
bool validateWaterSettings(const WaterSettings& settings, std::string* error = nullptr);

} // namespace hbn::water
