#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include <hbn/core/math.hpp>
#include <hbn/vegetation/vegetation_asset.hpp>

namespace hbn::vegetation {

using VegetationHeightSampler = std::function<float(float x, float z)>;

struct VegetationPlacementConfig {
    Vec2 origin{};
    float extent = 64.0f;
    float chunkSize = 32.0f;
    std::uint64_t cellSlot = 0;
    std::uint32_t maxInstances = 100'000;
    float slopeSampleStep = 0.5f;
};

struct VegetationInstance {
    Vec3 position{};
    float yawRadians = 0.0f;
    float scale = 1.0f;
    std::uint32_t layer = 0;
    std::uint32_t species = 0;
};

struct VegetationChunk {
    std::uint32_t x = 0;
    std::uint32_t z = 0;
    Vec3 boundsMin{};
    Vec3 boundsMax{};
    std::vector<VegetationInstance> instances;
};

struct VegetationPlacementStats {
    std::size_t candidates = 0;
    std::size_t placed = 0;
    std::size_t rejectedOutside = 0;
    std::size_t rejectedDensity = 0;
    std::size_t rejectedSlope = 0;
    std::size_t rejectedHeight = 0;
    std::size_t skippedBudget = 0;
};

// Deterministic jittered-grid placement. The same asset, density maps,
// height sampler and config always produce identical chunks and instance
// order. Chunks are indexed from the cell origin and include empty chunks.
bool generateVegetationPlacement(const VegetationAsset& asset,
                                 std::span<const VegetationDensity> densityMaps,
                                 const VegetationHeightSampler& sampleHeight,
                                 const VegetationPlacementConfig& config,
                                 std::vector<VegetationChunk>& out,
                                 VegetationPlacementStats* stats = nullptr,
                                 std::string* error = nullptr);

} // namespace hbn::vegetation
