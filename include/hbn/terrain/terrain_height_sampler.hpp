#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include <hbn/core/math.hpp>
#include <hbn/terrain/terrain_service.hpp>

namespace hbn::terrain {

// Collection of configured terrain chunks used by CPU consumers that cross
// chunk boundaries (vegetation, water and gameplay). Chunks are queried by
// world-space XZ; points outside every chunk return 0.
class TerrainHeightSampler {
  public:
    TerrainHeightSampler() = default;
    ~TerrainHeightSampler() = default;

    TerrainHeightSampler(const TerrainHeightSampler&) = delete;
    TerrainHeightSampler& operator=(const TerrainHeightSampler&) = delete;
    TerrainHeightSampler(TerrainHeightSampler&&) noexcept = default;
    TerrainHeightSampler& operator=(TerrainHeightSampler&&) noexcept = default;

    bool addChunk(TerrainService service, std::string* error = nullptr);
    void clear() noexcept;

    float sampleHeightWorld(Vec3 worldPosition) const noexcept;
    std::size_t chunkCount() const noexcept { return chunks_.size(); }
    bool empty() const noexcept { return chunks_.empty(); }

  private:
    struct Chunk {
        TerrainService service;
    };

    std::vector<Chunk> chunks_;
};

} // namespace hbn::terrain