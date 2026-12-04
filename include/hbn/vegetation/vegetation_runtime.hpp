#pragma once

#if defined(HBN_VEGETATION_HAS_STREAMING)

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include <hbn/vegetation/vegetation_cell_renderer.hpp>
#include <hbn/vegetation/vegetation_loader.hpp>
#include <hbn/vegetation/vegetation_prototype_loader.hpp>
#include <hbn/vegetation/vegetation_render_system.hpp>
#include <hbn/vegetation/vegetation_streaming_provider.hpp>

namespace hbn {
class World;
namespace asset {
class AssetService;
class RenderAssetRegistry;
} // namespace asset
namespace streaming {
class StreamingService;
}
} // namespace hbn

namespace hbn::vegetation {

struct VegetationRuntimeConfig {
    asset::AssetGuid baseGuid{};
    asset::AssetGuid materialGuid{};
    std::uint32_t densityWidth = 1024;
    std::uint32_t densityHeight = 1024;
    int assetPriority = 0;
    VegetationCellRenderConfig cell;
    VegetationRenderConfig render;
    // Used when materialGuid is not registered. A procedural fallback keeps
    // cells renderable while the project has not configured a vegetation material.
    bool createFallbackMaterial = true;
};

struct VegetationRuntimeStats {
    bool initialized = false;
    VegetationAsyncLoaderStats assets{};
    VegetationCellProviderStats cells{};
    VegetationCellRenderStats rendered{};
    VegetationPrototypeLoadStats prototypes{};
    VegetationChunkRenderStats chunks{};
};

// Composes the async loader, cell provider, prototype loader and chunk renderer
// for one World. The caller owns the World, AssetService and StreamingService;
// shutdown() must run while all three are still alive.
class VegetationRuntime {
  public:
    VegetationRuntime();
    ~VegetationRuntime();

    VegetationRuntime(const VegetationRuntime&) = delete;
    VegetationRuntime& operator=(const VegetationRuntime&) = delete;

    bool initialize(World& world, asset::AssetService& assets,
                    asset::RenderAssetRegistry& renderAssets,
                    streaming::StreamingService& streaming, VegetationHeightSampler sampleHeight,
                    VegetationRuntimeConfig config = {}, std::string* error = nullptr);
    // Call after AssetService::update() and WorldRuntime::update() so new cell
    // descriptors have been requested and ready mesh loads are visible.
    bool update(World& world, Vec3 camera, std::string* error = nullptr);
    bool update(World& world, Vec3 camera, float deltaSeconds, std::string* error = nullptr);
    void shutdown(World& world);

    bool initialized() const noexcept;
    VegetationRuntimeStats stats() const noexcept;
    VegetationChunkRenderSystem* renderSystem() noexcept;
    const VegetationChunkRenderSystem* renderSystem() const noexcept;
    const std::string& lastError() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::vegetation

#endif
