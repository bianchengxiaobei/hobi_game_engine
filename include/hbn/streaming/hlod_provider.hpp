#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include <hbn/streaming/hlod.hpp>
#include <hbn/streaming/world_manifest.hpp>

namespace hbn::asset {
class AssetService;
}

namespace hbn::streaming {

struct HlodProviderConfig {
    // Local world root for .hbnhlod sidecars. Packaged worlds resolve the
    // addresses through AssetService instead.
    std::string root;
    bool packaged = false;
    // Eagerly load every referenced HLOD asset during initialize. Runtime
    // updates still evict assets outside the HLOD radius.
    bool eager = true;
    std::uint32_t maxLoadsPerUpdate = 2;
};

struct HlodProviderStats {
    std::size_t resident = 0;
    std::uint64_t requested = 0;
    std::uint64_t loaded = 0;
    std::uint64_t released = 0;
    std::uint64_t failed = 0;
    std::uint64_t loadedBytes = 0;
    std::string lastError;
};

// Owns the .hbnhlod assets referenced by a world manifest. Assets are loaded
// on initialize (when eager) or on demand by update(), and released when their
// cell leaves the HLOD radius or on shutdown. The provider does not create
// entities; HlodProxySystem consumes assets() to create proxies.
class HlodAssetProvider {
  public:
    HlodAssetProvider();
    ~HlodAssetProvider();

    HlodAssetProvider(const HlodAssetProvider&) = delete;
    HlodAssetProvider& operator=(const HlodAssetProvider&) = delete;

    bool initialize(const WorldManifest& manifest, asset::AssetService* assetService,
                    HlodProviderConfig config, std::string* error = nullptr);
    bool update(const WorldPartition& partition, Vec3 camera, float radius,
                std::string* error = nullptr);
    bool release(std::uint16_t slot) noexcept;
    void shutdown() noexcept;

    bool initialized() const noexcept { return initialized_; }
    const HlodAsset* asset(std::uint16_t slot) const noexcept;
    const std::unordered_map<std::uint16_t, HlodAsset>& assets() const noexcept { return assets_; }
    const HlodProviderStats& stats() const noexcept { return stats_; }

  private:
    struct Entry {
        std::string address;
        std::uint64_t bytes = 0;
        bool loaded = false;
    };

    bool loadSlot(std::uint16_t slot, std::string* error);
    bool readAddress(const std::string& address, std::vector<std::byte>& bytes,
                     std::string* error) const;

    std::unordered_map<std::uint16_t, Entry> entries_;
    std::unordered_map<std::uint16_t, HlodAsset> assets_;
    asset::AssetService* assetService_ = nullptr;
    HlodProviderConfig config_{};
    HlodProviderStats stats_{};
    bool initialized_ = false;
};

} // namespace hbn::streaming
