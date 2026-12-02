#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <hbn/asset/asset.hpp>
#include <hbn/terrain/terrain_atlas.hpp>
#include <hbn/terrain/terrain_service.hpp>

namespace hbn::asset {
class RenderAssetRegistry;
}

namespace hbn::terrain {

struct TerrainAtlasImage;

// Registers a baked chunk atlas as scene images and a standard lit material.
// A normal GUID is required when the atlas contains normals; meshes then use
// materialGuid with a single submesh.
bool registerTerrainAtlasMaterial(asset::RenderAssetRegistry& assets,
                                  const TerrainAtlasImage& atlas, asset::AssetGuid albedoGuid,
                                  asset::AssetGuid normalGuid, asset::AssetGuid materialGuid,
                                  std::string* error = nullptr);

// Registers a CPU chunk mesh as a renderable procedural mesh. The material must
// already be registered in the asset registry.
bool registerTerrainChunkMesh(asset::RenderAssetRegistry& assets, const TerrainChunkMesh& mesh,
                              asset::AssetGuid meshGuid, asset::AssetGuid materialGuid,
                              std::string* error = nullptr);

// Builds LOD 0..N-1 and registers each mesh under the matching GUID. The caller
// keeps the GUIDs to switch the active MeshRenderer when the LOD changes. A
// non-positive skirtDepth derives a conservative seam depth per LOD.
bool registerTerrainChunkLods(asset::RenderAssetRegistry& assets, const TerrainService& service,
                              std::span<const asset::AssetGuid> meshGuids,
                              asset::AssetGuid materialGuid, float skirtDepth = 0.0f,
                              std::string* error = nullptr);

struct TerrainChunkKey {
    std::int32_t x = 0;
    std::int32_t z = 0;

    friend bool operator==(const TerrainChunkKey&, const TerrainChunkKey&) = default;
};

struct TerrainChunkRenderConfig {
    std::array<float, kTerrainLodLevels> lodDistances{128.0f, 256.0f, 512.0f, 1024.0f};
    float hysteresis = 8.0f;
    // Non-positive selects the automatic LOD seam skirt.
    float skirtDepth = 0.0f;
    std::uint32_t maxActiveChunks = 8;
    std::uint32_t maxMeshBuildsPerUpdate = 2;
};

// Texture source shared by chunks. initializeAtlas creates a bounded slot pool
// (one material + albedo/normal images per active chunk slot).
struct TerrainChunkAtlasConfig {
    asset::AssetGuid baseGuid{};
    std::uint32_t resolution = 128;
    std::vector<TerrainAtlasLayerSource> layers;
};

struct TerrainChunkAtlasImages {
    asset::AssetGuid albedo{};
    asset::AssetGuid normal{};
};

struct TerrainChunkRenderStats {
    std::size_t chunks = 0;
    std::size_t builtMeshes = 0;
    std::size_t lodSwitches = 0;
    std::size_t deferredBuilds = 0;
    std::size_t deferredReleases = 0;
    std::size_t atlasUpdates = 0;
};

// CPU-side activation/LOD cache for terrain chunks. A chunk's LOD meshes are
// built and registered lazily under the per-update budget; the caller applies
// activeMesh()/material() to its MeshRenderer after update(). Removing a chunk
// queues registry mesh eviction; atlas images/materials are reused by bounded
// slots. GPU release/upload happens on the next asset update.
class TerrainChunkRenderCache {
  public:
    TerrainChunkRenderCache();
    ~TerrainChunkRenderCache();

    TerrainChunkRenderCache(const TerrainChunkRenderCache&) = delete;
    TerrainChunkRenderCache& operator=(const TerrainChunkRenderCache&) = delete;

    bool initialize(asset::RenderAssetRegistry& assets, asset::AssetGuid material,
                    TerrainChunkRenderConfig config = {}, std::string* error = nullptr);
    bool initializeAtlas(asset::RenderAssetRegistry& assets, TerrainChunkAtlasConfig atlas,
                         TerrainChunkRenderConfig config = {}, std::string* error = nullptr);
    bool addChunk(TerrainChunkKey key, TerrainService service, asset::AssetGuid baseGuid,
                  std::string* error = nullptr);
    bool update(Vec3 camera, std::string* error = nullptr);
    bool removeChunk(TerrainChunkKey key);
    void clear() noexcept;

    bool initialized() const noexcept;
    std::size_t chunkCount() const noexcept;
    const TerrainChunkRenderStats& stats() const noexcept;
    std::optional<asset::AssetGuid> meshGuid(TerrainChunkKey key, std::uint32_t lod) const;
    std::optional<asset::AssetGuid> activeMesh(TerrainChunkKey key) const;
    std::optional<std::uint32_t> activeLod(TerrainChunkKey key) const;
    std::optional<asset::AssetGuid> material(TerrainChunkKey key) const;
    std::optional<TerrainChunkAtlasImages> atlasImages(TerrainChunkKey key) const;

  private:
    bool buildLod(TerrainChunkKey key, std::uint32_t lod, std::string* error);

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::terrain
