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
#include <hbn/core/ids.hpp>
#include <hbn/core/math.hpp>
#include <hbn/vegetation/vegetation_mesh.hpp>

namespace hbn {

class World;

namespace asset {
class RenderAssetRegistry;
}

namespace vegetation {

inline constexpr std::uint32_t kVegetationMaxLods = 4;

struct VegetationChunkKey {
    std::uint32_t x = 0;
    std::uint32_t z = 0;

    friend bool operator==(const VegetationChunkKey&, const VegetationChunkKey&) = default;
};

struct VegetationRenderConfig {
    std::vector<float> lodDistances{64.0f, 128.0f, 256.0f};
    float drawDistance = 256.0f;
    float hysteresis = 4.0f;
    std::uint32_t maxMeshBuildsPerUpdate = 2;
    // Nearest-first whole-chunk visibility budget. 0 disables the cap.
    std::uint32_t maxVisibleInstances = 100'000;
};

struct VegetationChunkRenderStats {
    std::size_t chunks = 0;
    std::size_t entities = 0;
    std::size_t visibleChunks = 0;
    std::size_t builtMeshes = 0;
    std::size_t meshUpdates = 0;
    std::size_t lodSwitches = 0;
    std::size_t culled = 0;
    std::size_t visibleInstances = 0;
    std::size_t budgetCulled = 0;
};

// Builds merged 32 m chunk meshes and mirrors them into world entities with
// MeshRenderer. Entity creation and destruction go through the world command
// buffer; mesh registration goes through RenderAssetRegistry.
class VegetationChunkRenderSystem {
  public:
    VegetationChunkRenderSystem();
    ~VegetationChunkRenderSystem();

    VegetationChunkRenderSystem(const VegetationChunkRenderSystem&) = delete;
    VegetationChunkRenderSystem& operator=(const VegetationChunkRenderSystem&) = delete;

    bool initialize(asset::RenderAssetRegistry& assets, asset::AssetGuid baseGuid,
                    asset::AssetGuid material, VegetationRenderConfig config = {},
                    std::string* error = nullptr);
    // Configure prototypes before addChunk so materials can be grouped; changing
    // material after a chunk is added does not regroup it.
    bool setPrototype(std::uint32_t layer, std::uint32_t species, VegetationPrototype prototype,
                      std::string* error = nullptr);
    bool addChunk(World& world, VegetationChunk chunk, std::string* error = nullptr);
    // Uses a caller-provided key so multiple assets can share local chunk
    // coordinates without colliding in the render system.
    bool addChunk(World& world, VegetationChunk chunk, VegetationChunkKey key,
                  std::string* error = nullptr);
    bool update(World& world, Vec3 camera, std::string* error = nullptr);
    bool removeChunk(World& world, VegetationChunkKey key);
    // Clears globally remapped prototype ranges so layer bases can be reused.
    void releasePrototypeRange(std::uint32_t firstLayer, std::uint32_t layerCount) noexcept;
    void shutdown(World& world);

    bool initialized() const noexcept;
    std::size_t chunkCount() const noexcept;
    const VegetationChunkRenderStats& stats() const noexcept;
    std::optional<asset::AssetGuid> activeMesh(VegetationChunkKey key, std::size_t group = 0) const;
    std::optional<std::uint32_t> activeLod(VegetationChunkKey key, std::size_t group = 0) const;
    asset::AssetGuid meshGuid(VegetationChunkKey key, std::uint32_t lod,
                              std::uint32_t group = 0) const;
    std::size_t groupCount(VegetationChunkKey key) const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace vegetation
} // namespace hbn
