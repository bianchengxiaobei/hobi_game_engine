#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include <hbn/vegetation/vegetation_asset.hpp>
#include <hbn/vegetation/vegetation_mesh.hpp>

namespace hbn::asset {
class AssetService;
class RenderAssetRegistry;
} // namespace hbn::asset

namespace hbn::vegetation {

enum class VegetationPrototypeLoadState : std::uint8_t {
    Pending = 0,
    Ready,
    Failed,
};

struct VegetationPrototypeLoadStats {
    std::size_t assets = 0;
    std::size_t species = 0;
    std::size_t readySpecies = 0;
    std::size_t pendingSpecies = 0;
    std::size_t failedSpecies = 0;
    std::uint64_t loadRequests = 0;
};

// Resolves species mesh/material GUIDs through AssetService and registers them
// in RenderAssetRegistry before a cell can build its prototype table. Poll()
// does not drive AssetService or RenderAssetRegistry; callers update those
// services first, then poll the vegetation provider and this loader.
class VegetationPrototypeLoader {
  public:
    VegetationPrototypeLoader(asset::AssetService& assets,
                              asset::RenderAssetRegistry& renderAssets);
    ~VegetationPrototypeLoader();

    VegetationPrototypeLoader(const VegetationPrototypeLoader&) = delete;
    VegetationPrototypeLoader& operator=(const VegetationPrototypeLoader&) = delete;

    // Key is normally the descriptor address. Repeated requests share the
    // same mesh/material handles and prototype table.
    bool request(std::string_view key, const VegetationAsset& asset, int priority = 0,
                 std::string* error = nullptr);
    VegetationPrototypeLoadState poll(std::string_view key, VegetationPrototypeTable& out,
                                      std::string* error = nullptr);
    void release(std::string_view key) noexcept;
    void shutdown() noexcept;

    VegetationPrototypeLoadStats stats() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::vegetation
