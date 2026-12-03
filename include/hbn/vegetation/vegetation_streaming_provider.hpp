#pragma once

#if defined(HBN_VEGETATION_HAS_STREAMING)

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <hbn/streaming/streaming_service.hpp>
#include <hbn/vegetation/vegetation_loader.hpp>

namespace hbn {
class CommandBuffer;
class World;
} // namespace hbn

namespace hbn::vegetation {

struct VegetationCellAsset {
    std::string address;
    VegetationData data;
};

struct VegetationCellProviderStats {
    std::size_t cells = 0;
    std::size_t pendingAssets = 0;
    std::size_t readyAssets = 0;
    std::size_t failedAssets = 0;
};

using VegetationCellReadyCallback = std::function<void(
    World&, const streaming::CellDesc&, std::size_t assetIndex, const VegetationData&)>;
using VegetationCellFailedCallback = std::function<void(
    World&, const streaming::CellDesc&, std::size_t assetIndex, const std::string& error)>;
using VegetationCellDeactivatingCallback =
    std::function<void(World&, const streaming::CellDesc&, CommandBuffer&, std::size_t assetIndex,
                       const VegetationData&)>;

// Loads the cell.vegetation descriptors through VegetationAsyncLoader and
// mirrors their lifecycle onto StreamingService's content-provider hooks.
// The provider owns no entities: ready/deactivating callbacks are the hand-off
// point for placement and chunk rendering. Call update() every frame after
// AssetService::update().
class VegetationCellContentProvider final : public streaming::ICellContentProvider {
  public:
    explicit VegetationCellContentProvider(VegetationAsyncLoader& loader);
    ~VegetationCellContentProvider() override;

    VegetationCellContentProvider(const VegetationCellContentProvider&) = delete;
    VegetationCellContentProvider& operator=(const VegetationCellContentProvider&) = delete;

    void setReadyCallback(VegetationCellReadyCallback callback);
    void setFailedCallback(VegetationCellFailedCallback callback);
    void setDeactivatingCallback(VegetationCellDeactivatingCallback callback);

    void onCellActivating(World& world, const streaming::CellDesc& cell,
                          CommandBuffer& commands) override;
    void onCellActive(World& world, const streaming::CellDesc& cell) override;
    void onCellDeactivating(World& world, const streaming::CellDesc& cell,
                            CommandBuffer& commands) override;

    // Polls pending asset requests. Returns false when at least one request
    // failed during this call; failures remain queryable through stats/error.
    bool update(World& world, std::string* error = nullptr);

    // Releases pending requests and drops cached data without invoking
    // deactivation callbacks. Call before destroying the provider or loader.
    void shutdown() noexcept;

    const VegetationCellAsset* asset(std::uint16_t slot, std::size_t index = 0) const noexcept;
    std::size_t assetCount(std::uint16_t slot) const noexcept;
    const VegetationCellProviderStats& stats() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::vegetation

#endif
