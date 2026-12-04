#pragma once

#if defined(HBN_WATER_HAS_STREAMING)

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <hbn/streaming/streaming_service.hpp>
#include <hbn/water/water_asset.hpp>

namespace hbn {
class CommandBuffer;
class World;
namespace asset {
class AssetService;
}
} // namespace hbn

namespace hbn::water {

struct WaterCellAsset {
    std::string address;
    WaterAsset asset;
};

struct WaterCellProviderStats {
    std::size_t cells = 0;
    std::size_t assets = 0;
    std::size_t failedAssets = 0;
};

using WaterCellReadyCallback =
    std::function<void(World&, const streaming::CellDesc&, std::size_t, const WaterAsset&)>;
using WaterCellFailedCallback =
    std::function<void(World&, const streaming::CellDesc&, std::size_t, const std::string&)>;
using WaterCellDeactivatingCallback = std::function<void(
    World&, const streaming::CellDesc&, CommandBuffer&, std::size_t, const WaterAsset&)>;

// Synchronously loads cell.water JSON sidecars when a streaming cell activates
// and mirrors their lifetime through StreamingService content-provider hooks.
// Ready/deactivating callbacks are the hand-off point for WaterSystem. Local
// addresses resolve relative to root; packaged worlds use AssetService.
class WaterCellContentProvider final : public streaming::ICellContentProvider {
  public:
    WaterCellContentProvider(asset::AssetService* assets, std::string root, bool packaged,
                             WaterSettings defaults = {});
    ~WaterCellContentProvider() override;

    WaterCellContentProvider(const WaterCellContentProvider&) = delete;
    WaterCellContentProvider& operator=(const WaterCellContentProvider&) = delete;

    void setReadyCallback(WaterCellReadyCallback callback);
    void setFailedCallback(WaterCellFailedCallback callback);
    void setDeactivatingCallback(WaterCellDeactivatingCallback callback);

    void onCellActivating(World& world, const streaming::CellDesc& cell,
                          CommandBuffer& commands) override;
    void onCellActive(World& world, const streaming::CellDesc& cell) override;
    void onCellDeactivating(World& world, const streaming::CellDesc& cell,
                            CommandBuffer& commands) override;

    bool update(World& world, std::string* error = nullptr);
    void shutdown() noexcept;

    const WaterCellAsset* asset(std::uint16_t slot, std::size_t index = 0) const noexcept;
    std::size_t assetCount(std::uint16_t slot) const noexcept;
    const WaterCellProviderStats& stats() const noexcept;
    const std::string& lastError() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::water

#endif
