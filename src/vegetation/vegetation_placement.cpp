#include <hbn/vegetation/vegetation_placement.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace hbn::vegetation {
namespace {

constexpr float kPi = 3.14159265358979323846f;

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

std::uint64_t splitmix64(std::uint64_t value) noexcept {
    value += 0x9e3779b97f4a7c15ULL;
    value = (value ^ (value >> 30U)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27U)) * 0x94d049bb133111ebULL;
    return value ^ (value >> 31U);
}

std::uint64_t placementHash(const std::uint64_t cellSlot, const std::uint32_t seed,
                            const std::uint32_t layer, const std::uint32_t species,
                            const std::uint32_t gridX, const std::uint32_t gridZ) noexcept {
    std::uint64_t hash = splitmix64(cellSlot ^ (static_cast<std::uint64_t>(seed) << 32U));
    hash = splitmix64(hash ^ static_cast<std::uint64_t>(layer));
    hash = splitmix64(hash ^ (static_cast<std::uint64_t>(species) << 16U));
    hash = splitmix64(hash ^ static_cast<std::uint64_t>(gridX));
    return splitmix64(hash ^ (static_cast<std::uint64_t>(gridZ) << 32U));
}

float unitFloat(const std::uint64_t hash) noexcept {
    return static_cast<float>(hash >> 40U) * (1.0f / 16777216.0f);
}

float sampleSlopeDegrees(const VegetationHeightSampler& sampleHeight, const float x, const float z,
                         const float step) noexcept {
    const float left = sampleHeight(x - step, z);
    const float right = sampleHeight(x + step, z);
    const float down = sampleHeight(x, z - step);
    const float up = sampleHeight(x, z + step);
    const float dx = (right - left) / (2.0f * step);
    const float dz = (up - down) / (2.0f * step);
    return std::atan(std::sqrt(dx * dx + dz * dz)) * (180.0f / kPi);
}

bool validateSpecies(const VegetationSpecies& species, std::string_view path, std::string* error) {
    if (!(species.densityPerSquareMeter > 0.0f)) {
        return fail(error, std::string(path) + ".densityPerSquareMeter must be positive");
    }
    if (!(species.scale.x > 0.0f) || !(species.scale.y >= species.scale.x)) {
        return fail(error, std::string(path) + ".scale is invalid");
    }
    if (species.maxSlopeDegrees < 0.0f || species.maxSlopeDegrees > 90.0f) {
        return fail(error, std::string(path) + ".maxSlopeDegrees must be in [0, 90]");
    }
    if (species.heightRange.x > species.heightRange.y) {
        return fail(error, std::string(path) + ".heightRange is invalid");
    }
    return true;
}

} // namespace

bool generateVegetationPlacement(const VegetationAsset& asset,
                                 const std::span<const VegetationDensity> densityMaps,
                                 const VegetationHeightSampler& sampleHeight,
                                 const VegetationPlacementConfig& config,
                                 std::vector<VegetationChunk>& out, VegetationPlacementStats* stats,
                                 std::string* error) {
    if (asset.layers.empty()) {
        return fail(error, "vegetation asset has no layers");
    }
    if (densityMaps.size() != asset.layers.size()) {
        return fail(error, "density map count must match vegetation layer count");
    }
    if (!sampleHeight) {
        return fail(error, "vegetation placement requires a height sampler");
    }
    if (!(config.extent > 0.0f) || !(config.chunkSize > 0.0f)) {
        return fail(error, "vegetation placement extent and chunkSize must be positive");
    }
    if (!(config.slopeSampleStep > 0.0f)) {
        return fail(error, "vegetation placement slopeSampleStep must be positive");
    }
    if (config.maxInstances == 0) {
        return fail(error, "vegetation placement maxInstances must be positive");
    }
    for (std::size_t layerIndex = 0; layerIndex < asset.layers.size(); ++layerIndex) {
        if (densityMaps[layerIndex].width == 0 || densityMaps[layerIndex].height == 0 ||
            densityMaps[layerIndex].texels.empty()) {
            return fail(error,
                        "vegetation density map " + std::to_string(layerIndex) + " is empty");
        }
        const VegetationLayer& layer = asset.layers[layerIndex];
        if (layer.species.empty()) {
            return fail(error,
                        "vegetation layer " + std::to_string(layerIndex) + " has no species");
        }
        for (std::size_t speciesIndex = 0; speciesIndex < layer.species.size(); ++speciesIndex) {
            if (!validateSpecies(layer.species[speciesIndex],
                                 "layers[" + std::to_string(layerIndex) + "].species[" +
                                     std::to_string(speciesIndex) + "]",
                                 error)) {
                return false;
            }
        }
    }

    const double chunkCountValue =
        std::ceil(static_cast<double>(config.extent) / static_cast<double>(config.chunkSize));
    if (chunkCountValue < 1.0 ||
        chunkCountValue > static_cast<double>(std::numeric_limits<std::uint32_t>::max())) {
        return fail(error, "vegetation chunk count is out of range");
    }
    const auto chunkCount = static_cast<std::uint32_t>(chunkCountValue);

    VegetationPlacementStats resultStats{};
    std::vector<VegetationChunk> result;
    result.reserve(static_cast<std::size_t>(chunkCount) * chunkCount);
    for (std::uint32_t z = 0; z < chunkCount; ++z) {
        for (std::uint32_t x = 0; x < chunkCount; ++x) {
            VegetationChunk chunk;
            chunk.x = x;
            chunk.z = z;
            const float minX = config.origin.x + static_cast<float>(x) * config.chunkSize;
            const float minZ = config.origin.y + static_cast<float>(z) * config.chunkSize;
            const float maxX = std::min(minX + config.chunkSize, config.origin.x + config.extent);
            const float maxZ = std::min(minZ + config.chunkSize, config.origin.y + config.extent);
            chunk.boundsMin = Vec3{minX, 0.0f, minZ};
            chunk.boundsMax = Vec3{maxX, 0.0f, maxZ};
            result.push_back(std::move(chunk));
        }
    }

    for (std::size_t layerIndex = 0; layerIndex < asset.layers.size(); ++layerIndex) {
        const VegetationLayer& layer = asset.layers[layerIndex];
        const VegetationDensity& density = densityMaps[layerIndex];
        for (std::size_t speciesIndex = 0; speciesIndex < layer.species.size(); ++speciesIndex) {
            const VegetationSpecies& species = layer.species[speciesIndex];
            const float step = 1.0f / std::sqrt(species.densityPerSquareMeter);
            const double gridCountValue =
                std::ceil(static_cast<double>(config.extent) / static_cast<double>(step));
            if (gridCountValue > static_cast<double>(std::numeric_limits<std::uint32_t>::max())) {
                return fail(error, "vegetation candidate grid is too large");
            }
            const auto gridCount = static_cast<std::uint32_t>(gridCountValue);
            for (std::uint32_t gridZ = 0; gridZ < gridCount; ++gridZ) {
                for (std::uint32_t gridX = 0; gridX < gridCount; ++gridX) {
                    ++resultStats.candidates;
                    const std::uint64_t hash = placementHash(
                        config.cellSlot, asset.seed, static_cast<std::uint32_t>(layerIndex),
                        static_cast<std::uint32_t>(speciesIndex), gridX, gridZ);
                    const float localX = (static_cast<float>(gridX) + unitFloat(hash)) * step;
                    const float localZ =
                        (static_cast<float>(gridZ) + unitFloat(splitmix64(hash))) * step;
                    if (!(localX < config.extent) || !(localZ < config.extent)) {
                        ++resultStats.rejectedOutside;
                        continue;
                    }

                    const float u = localX / config.extent;
                    const float v = localZ / config.extent;
                    const float densityValue = density.sample(u, v);
                    if (densityValue <= 0.0f ||
                        unitFloat(splitmix64(hash ^ 0x68bc21eb024b6b8aULL)) > densityValue) {
                        ++resultStats.rejectedDensity;
                        continue;
                    }

                    const float x = config.origin.x + localX;
                    const float z = config.origin.y + localZ;
                    const float height = sampleHeight(x, z);
                    if (height < species.heightRange.x || height > species.heightRange.y) {
                        ++resultStats.rejectedHeight;
                        continue;
                    }
                    const float slope =
                        sampleSlopeDegrees(sampleHeight, x, z, config.slopeSampleStep);
                    if (slope > species.maxSlopeDegrees) {
                        ++resultStats.rejectedSlope;
                        continue;
                    }
                    if (resultStats.placed >= config.maxInstances) {
                        ++resultStats.skippedBudget;
                        continue;
                    }

                    const float yaw =
                        unitFloat(splitmix64(hash ^ 0xd1b54a32d192ed03ULL)) * 2.0f * kPi;
                    const float scaleUnit = unitFloat(splitmix64(hash ^ 0x94d049bb133111ebULL));
                    VegetationInstance instance;
                    instance.position = Vec3{x, height, z};
                    instance.yawRadians = yaw;
                    instance.scale =
                        species.scale.x + (species.scale.y - species.scale.x) * scaleUnit;
                    instance.layer = static_cast<std::uint32_t>(layerIndex);
                    instance.species = static_cast<std::uint32_t>(speciesIndex);

                    const std::uint32_t chunkX = std::min(
                        static_cast<std::uint32_t>(localX / config.chunkSize), chunkCount - 1);
                    const std::uint32_t chunkZ = std::min(
                        static_cast<std::uint32_t>(localZ / config.chunkSize), chunkCount - 1);
                    VegetationChunk& target =
                        result[static_cast<std::size_t>(chunkZ) * chunkCount + chunkX];
                    const bool firstInstance = target.instances.empty();
                    target.instances.push_back(instance);
                    if (firstInstance) {
                        target.boundsMin.y = height;
                        target.boundsMax.y = height;
                    } else {
                        target.boundsMin.y = std::min(target.boundsMin.y, height);
                        target.boundsMax.y = std::max(target.boundsMax.y, height);
                    }
                    ++resultStats.placed;
                }
            }
        }
    }

    out = std::move(result);
    if (stats != nullptr) {
        *stats = resultStats;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace hbn::vegetation
