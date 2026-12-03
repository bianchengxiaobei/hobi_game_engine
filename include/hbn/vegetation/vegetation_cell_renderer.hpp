#pragma once

#if defined(HBN_VEGETATION_HAS_STREAMING)

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include <hbn/asset/render_assets.hpp>
#include <hbn/vegetation/vegetation_placement.hpp>
#include <hbn/vegetation/vegetation_prototype_loader.hpp>
#include <hbn/vegetation/vegetation_render_system.hpp>
#include <hbn/vegetation/vegetation_streaming_provider.hpp>

namespace hbn {
class World;
}

namespace hbn::vegetation {

struct VegetationCellRenderConfig {
    float chunkSize = 32.0f;
    std::uint32_t maxInstances = 100'000;
    float slopeSampleStep = 0.5f;
    bool spawnGameplayColliders = true;
};

struct VegetationCellRenderStats {
    std::size_t cells = 0;
    std::size_t assets = 0;
    std::size_t chunks = 0;
    std::size_t failures = 0;
    std::size_t gameplayEntities = 0;
};

// Bridges VegetationCellContentProvider ready data to placement and
// VegetationChunkRenderSystem. Cell bounds are read from WorldPartition and
// species meshes are resolved through VegetationPrototypeLoader when supplied.
// The renderer owns chunk registrations and optional gameplay collider entities,
// not prototypes. It must be destroyed before the provider and its World; call
// shutdown() while the World is still alive.
class VegetationCellRenderer {
  public:
    VegetationCellRenderer(VegetationCellContentProvider& provider,
                           VegetationChunkRenderSystem& renderSystem,
                           asset::RenderAssetRegistry& renderAssets,
                           const streaming::WorldPartition& partition,
                           VegetationHeightSampler sampleHeight,
                           VegetationCellRenderConfig config = {});
    ~VegetationCellRenderer();

    VegetationCellRenderer(const VegetationCellRenderer&) = delete;
    VegetationCellRenderer& operator=(const VegetationCellRenderer&) = delete;

    bool connect(std::string* error = nullptr);
    // Optional async species mesh/material resolver. When set, ready cells
    // stay pending until their prototypes are registered.
    void setPrototypeLoader(VegetationPrototypeLoader* loader) noexcept;
    // Polls pending prototype loads; call after AssetService and
    // RenderAssetRegistry updates.
    bool update(World& world, std::string* error = nullptr);
    void disconnect() noexcept;
    // Removes all chunk registrations owned by this renderer. Call before
    // destroying the renderer when the world or render system is still live.
    void shutdown(World& world);
    const VegetationCellRenderStats& stats() const noexcept;
    const std::string& lastError() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::vegetation

#endif
