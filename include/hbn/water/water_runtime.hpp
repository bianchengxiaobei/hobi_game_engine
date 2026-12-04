#pragma once

#if defined(HBN_WATER_HAS_STREAMING)

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <hbn/water/water_cell_provider.hpp>
#include <hbn/water/water_system.hpp>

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

namespace hbn::water {

struct WaterRuntimeConfig {
    std::string root;
    bool packaged = false;
    // World-level settings from the manifest. settingsAddress (settings-only
    // .hbnwater) wins over the inline settings when set.
    std::string settingsAddress;
    WaterSettings settings{};
    WaterSystemConfig system{};
};

struct WaterRuntimeStats {
    bool initialized = false;
    WaterCellProviderStats cells{};
    WaterSystemStats rendered{};
};

// Composes the cell sidecar provider and WaterSystem for one World. The caller
// drives update() after WorldRuntime::update() and calls shutdown() while the
// World, AssetService and StreamingService are still alive.
class WaterRuntime {
  public:
    WaterRuntime();
    ~WaterRuntime();

    WaterRuntime(const WaterRuntime&) = delete;
    WaterRuntime& operator=(const WaterRuntime&) = delete;

    bool initialize(World& world, asset::AssetService* assets,
                    asset::RenderAssetRegistry& renderAssets,
                    streaming::StreamingService& streaming, WaterHeightSampler sampleHeight,
                    WaterRuntimeConfig config = {}, std::string* error = nullptr);
    bool update(World& world, std::string* error = nullptr);
    bool update(World& world, Vec3 camera, std::string* error = nullptr);
    void shutdown(World& world);

    bool initialized() const noexcept;
    WaterRuntimeStats stats() const noexcept;
    const std::string& lastError() const noexcept;
    WaterSystem& system() noexcept;
    const WaterSystem& system() const noexcept;
    WaterCellContentProvider& provider() noexcept;
    const WaterCellContentProvider& provider() const noexcept;
    const WaterSettings& worldSettings() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::water

#endif
