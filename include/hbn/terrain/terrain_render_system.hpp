#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include <hbn/core/ids.hpp>
#include <hbn/terrain/terrain_render.hpp>

namespace hbn {

class World;

namespace asset {
class RenderAssetRegistry;
}

namespace terrain {

struct TerrainChunkRenderSystemStats {
    std::size_t chunks = 0;
    std::size_t entities = 0;
    std::size_t meshUpdates = 0;
};

// Mirrors TerrainChunkRenderCache LOD choices into world entities carrying
// MeshRenderer components. Entity creation/update/removal goes through the
// world command buffer and becomes visible after World::endFrame().
class TerrainChunkRenderSystem {
  public:
    TerrainChunkRenderSystem();
    ~TerrainChunkRenderSystem();

    TerrainChunkRenderSystem(const TerrainChunkRenderSystem&) = delete;
    TerrainChunkRenderSystem& operator=(const TerrainChunkRenderSystem&) = delete;

    bool initialize(asset::RenderAssetRegistry& assets, asset::AssetGuid material,
                    TerrainChunkRenderConfig config = {}, std::string* error = nullptr);
    bool initializeAtlas(asset::RenderAssetRegistry& assets, TerrainChunkAtlasConfig atlas,
                         TerrainChunkRenderConfig config = {}, std::string* error = nullptr);
    bool addChunk(World& world, TerrainChunkKey key, TerrainService service,
                  asset::AssetGuid baseGuid, std::string* error = nullptr);
    bool update(World& world, Vec3 camera, std::string* error = nullptr);
    bool removeChunk(World& world, TerrainChunkKey key);
    void shutdown(World& world);

    bool initialized() const noexcept;
    std::size_t chunkCount() const noexcept;
    const TerrainChunkRenderSystemStats& stats() const noexcept;
    std::optional<asset::AssetGuid> activeMesh(TerrainChunkKey key) const;
    std::optional<std::uint32_t> activeLod(TerrainChunkKey key) const;
    std::optional<asset::AssetGuid> material(TerrainChunkKey key) const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace terrain
} // namespace hbn
