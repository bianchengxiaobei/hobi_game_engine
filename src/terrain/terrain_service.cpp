#include <hbn/terrain/terrain_service.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

namespace hbn::terrain {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

} // namespace

std::uint32_t selectTerrainLod(const float distance, std::span<const float> maxDistances,
                               const std::uint32_t currentLod, const float hysteresis) noexcept {
    if (maxDistances.empty() || !std::isfinite(distance)) {
        return 0;
    }
    std::uint32_t candidate = static_cast<std::uint32_t>(maxDistances.size() - 1);
    for (std::uint32_t index = 0; index < maxDistances.size(); ++index) {
        if (distance <= maxDistances[index]) {
            candidate = index;
            break;
        }
    }
    if (currentLod >= maxDistances.size() || currentLod == candidate) {
        return candidate;
    }

    const float band = std::isfinite(hysteresis) && hysteresis > 0.0f ? hysteresis : 0.0f;
    if (candidate < currentLod) {
        return distance > maxDistances[candidate] - band ? currentLod : candidate;
    }
    return distance <= maxDistances[currentLod] + band ? currentLod : candidate;
}

TerrainService::TerrainService() = default;
TerrainService::~TerrainService() = default;
TerrainService::TerrainService(TerrainService&&) noexcept = default;
TerrainService& TerrainService::operator=(TerrainService&&) noexcept = default;

bool TerrainService::configure(TerrainAsset asset, TerrainHeightfield heightfield,
                               const Vec3 origin, std::string* error) {
    if (!(asset.chunkSize > 0.0f) || !(asset.heightScale > 0.0f) ||
        !std::isfinite(asset.chunkSize) || !std::isfinite(asset.heightScale)) {
        return fail(error, "terrain service dimensions are invalid");
    }
    if (asset.resolution < 2 || asset.resolution > kTerrainMaxResolution ||
        heightfield.resolution != asset.resolution ||
        heightfield.heights.size() !=
            static_cast<std::size_t>(heightfield.resolution) * heightfield.resolution) {
        return fail(error, "terrain service heightfield does not match the asset");
    }
    if (!std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z)) {
        return fail(error, "terrain service origin is invalid");
    }
    asset_ = std::move(asset);
    heightfield_ = std::move(heightfield);
    splatMap_ = {};
    origin_ = origin;
    ready_ = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool TerrainService::setSplatMap(TerrainSplatMap splat, std::string* error) {
    if (!ready_) {
        return fail(error, "terrain service is not configured");
    }
    if (splat.resolution == 0 || splat.resolution > kTerrainMaxResolution ||
        splat.weights.size() != static_cast<std::size_t>(splat.resolution) * splat.resolution * 4) {
        return fail(error, "terrain splat map is invalid");
    }
    splatMap_ = std::move(splat);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void TerrainService::clear() noexcept {
    asset_ = {};
    heightfield_.heights.clear();
    heightfield_.resolution = 0;
    splatMap_ = {};
    origin_ = {};
    ready_ = false;
}

float TerrainService::sampleHeight(const float localX, const float localZ) const noexcept {
    if (!ready_) {
        return 0.0f;
    }
    const float x = std::clamp(localX, 0.0f, asset_.chunkSize);
    const float z = std::clamp(localZ, 0.0f, asset_.chunkSize);
    return heightfield_.sample(x / asset_.chunkSize, z / asset_.chunkSize) * asset_.heightScale;
}

float TerrainService::sampleHeightWorld(const Vec3 worldPosition) const noexcept {
    if (!ready_) {
        return 0.0f;
    }
    return sampleHeight(worldPosition.x - origin_.x, worldPosition.z - origin_.z);
}

bool TerrainService::buildChunkMesh(const std::uint32_t lod, const float skirtDepth,
                                    TerrainChunkMesh& out, std::string* error) const {
    if (!ready_) {
        return fail(error, "terrain service is not configured");
    }
    TerrainChunkBuildDesc desc;
    desc.lod = lod;
    desc.chunkSize = asset_.chunkSize;
    desc.heightScale = asset_.heightScale;
    desc.skirtDepth = skirtDepth;
    desc.origin = origin_;
    return buildTerrainChunkMesh(heightfield_, desc, out, error);
}

} // namespace hbn::terrain
