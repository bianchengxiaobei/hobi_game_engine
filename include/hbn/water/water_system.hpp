#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include <hbn/asset/asset.hpp>
#include <hbn/water/water_asset.hpp>
#include <hbn/water/water_mesh.hpp>

namespace hbn {
class World;
namespace asset {
class RenderAssetRegistry;
}
} // namespace hbn

namespace hbn::water {

inline constexpr std::uint64_t kInvalidWaterVolume = 0;

struct WaterSystemConfig {
    // Optional pre-registered transparent material. When invalid or missing,
    // a per-volume unlit/lit transparent material is generated from the
    // shallow/deep colors and shore alpha.
    asset::AssetGuid material{};
    // Namespace for generated mesh/image/material GUIDs. A stable base keeps
    // streaming reloads on the same registry entries.
    asset::AssetGuid baseGuid{};
    WaterSurfaceConfig surface{};
    bool createFallbackMaterial = true;
    // Distance range used to drive water texture mip residency. The near end
    // requests mip 0, the far end requests the coarsest resident mip.
    float fullDetailDistance = 0.0f;
    float minimumDetailDistance = 512.0f;
};

struct WaterSystemStats {
    std::size_t volumes = 0;
    std::size_t entities = 0;
    std::size_t meshes = 0;
    std::size_t dryVolumes = 0;
};

// Owns the renderable entities for water volumes. Mesh/material/image
// registration goes through RenderAssetRegistry; entity creation/removal uses
// the World command buffer. Procedural meshes are queued for eviction when the
// last volume using them is removed; generated materials/images stay registered
// so repeated streaming of the same volume reuses stable GUIDs.
class WaterSystem {
  public:
    WaterSystem();
    ~WaterSystem();

    WaterSystem(const WaterSystem&) = delete;
    WaterSystem& operator=(const WaterSystem&) = delete;

    bool initialize(asset::RenderAssetRegistry& assets, WaterSystemConfig config = {},
                    std::string* error = nullptr);
    bool addVolume(World& world, const WaterVolume& volume, const WaterHeightSampler& sampleHeight,
                   std::uint64_t* handle = nullptr, std::string* error = nullptr);
    // Associates a volume's generated texture with a streaming cell so the
    // texture residency service can apply per-cell budgets.
    bool setCell(std::uint64_t handle, std::uint64_t cell) noexcept;
    // Updates texture mip targets from the camera position. Call after streaming
    // has activated/deactivated cells and before RenderAssetRegistry::update().
    bool update(Vec3 camera, std::string* error = nullptr);
    bool removeVolume(World& world, std::uint64_t handle);
    void clear(World& world);
    void shutdown();
    bool initialized() const noexcept;
    std::size_t volumeCount() const noexcept;
    const WaterSystemStats& stats() const noexcept;
    std::optional<asset::AssetGuid> image(std::uint64_t handle) const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::water
