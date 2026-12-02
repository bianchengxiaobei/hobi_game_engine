#pragma once

#include <cstdint>
#include <span>
#include <string>

#include <hbn/core/math.hpp>
#include <hbn/terrain/terrain_asset.hpp>
#include <hbn/terrain/terrain_chunk.hpp>

namespace hbn::terrain {

// Selects a LOD from non-decreasing distance thresholds. The current LOD is
// kept inside a hysteresis band to avoid oscillating at chunk boundaries.
std::uint32_t selectTerrainLod(float distance, std::span<const float> maxDistances,
                               std::uint32_t currentLod, float hysteresis = 0.0f) noexcept;

// CPU-side terrain chunk service: owns one decoded terrain chunk and provides
// O(1) height sampling for gameplay, vegetation, water and editor tools.
class TerrainService {
  public:
    TerrainService();
    ~TerrainService();

    TerrainService(const TerrainService&) = delete;
    TerrainService& operator=(const TerrainService&) = delete;
    TerrainService(TerrainService&&) noexcept;
    TerrainService& operator=(TerrainService&&) noexcept;

    bool configure(TerrainAsset asset, TerrainHeightfield heightfield, Vec3 origin,
                   std::string* error = nullptr);
    bool setSplatMap(TerrainSplatMap splat, std::string* error = nullptr);
    void clear() noexcept;
    bool ready() const noexcept { return ready_; }
    bool hasSplatMap() const noexcept { return !splatMap_.weights.empty(); }

    const TerrainAsset& asset() const noexcept { return asset_; }
    const TerrainHeightfield& heightfield() const noexcept { return heightfield_; }
    const TerrainSplatMap& splatMap() const noexcept { return splatMap_; }
    Vec3 origin() const noexcept { return origin_; }

    // Samples in chunk-local/world space. Coordinates are clamped to the chunk;
    // an unconfigured service returns 0.
    float sampleHeight(float localX, float localZ) const noexcept;
    float sampleHeightWorld(Vec3 worldPosition) const noexcept;

    bool buildChunkMesh(std::uint32_t lod, float skirtDepth, TerrainChunkMesh& out,
                        std::string* error = nullptr) const;

  private:
    TerrainAsset asset_{};
    TerrainHeightfield heightfield_{};
    TerrainSplatMap splatMap_{};
    Vec3 origin_{};
    bool ready_ = false;
};

} // namespace hbn::terrain
