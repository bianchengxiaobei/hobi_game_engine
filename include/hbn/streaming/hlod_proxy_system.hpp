#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include <hbn/asset/asset.hpp>
#include <hbn/core/ids.hpp>
#include <hbn/streaming/hlod.hpp>

namespace hbn {

class World;

namespace asset {
class AssetService;
class RenderAssetRegistry;
}

namespace streaming {

// Creates lightweight render proxies for visible HLOD clusters. Bounds proxies
// use a shared unit cube and are scaled to the cluster bounds; mesh proxies use
// the baked mesh/material references. When initialized with an AssetService,
// missing proxy assets are loaded by GUID and registered before use; a local
// cooked root can also be set to decode proxy meshes from disk. Proxies are
// disabled while their cell is active and released on shutdown.
class HlodProxySystem {
  public:
    struct Stats {
        std::size_t visible = 0;
        std::size_t resident = 0;
        std::uint64_t created = 0;
        std::uint64_t skipped = 0;
    };

    HlodProxySystem();
    ~HlodProxySystem();

    HlodProxySystem(const HlodProxySystem&) = delete;
    HlodProxySystem& operator=(const HlodProxySystem&) = delete;

    bool initialize(asset::RenderAssetRegistry& assets, std::string* error = nullptr);
    bool initialize(asset::RenderAssetRegistry& assets, asset::AssetService& assetService,
                    std::string* error = nullptr);
    // Optional cooked world root used to load proxy meshes directly from
    // <root>/cooked/meshes/<guid>.prca when no AssetService entry exists.
    void setLocalAssetRoot(std::string root);
    bool update(World& world, const WorldPartition& partition,
                const std::unordered_map<std::uint16_t, HlodAsset>& assets, Vec3 camera,
                float radius, const HlodCellActiveFn& isCellActive, std::string* error = nullptr);
    // Resolves proxy MeshRenderer components through SceneResolveSystem so an
    // ECS render bridge can draw them. Call after command-buffer flushes.
    bool resolve(World& world, asset::RenderAssetRegistry& assets, std::string* error = nullptr);
    void shutdown(World& world);

    bool initialized() const noexcept { return initialized_; }
    std::size_t proxyCount() const noexcept { return proxies_.size(); }
    const Stats& stats() const noexcept { return stats_; }

  private:
    struct ProxyState {
        PersistentId id{};
        bool visible = false;
        std::uint32_t lod = 0;
        bool boundsProxy = false;
        asset::AssetGuid mesh{};
        asset::AssetGuid material{};
    };

    struct PendingAsset {
        asset::AssetHandle handle{};
        asset::AssetKind kind = asset::AssetKind::Raw;
        asset::AssetGuid guid{};
        asset::AssetGuid material{};
    };

    void ensureProxy(World& world, const HlodAsset& asset, const HlodProxy& selected);
    void setVisible(World& world, ProxyState& proxy, bool visible);
    void requestAsset(const asset::AssetGuid& guid, asset::AssetKind kind,
                      const asset::AssetGuid& material = {});
    void processPendingAssets(asset::RenderAssetRegistry& assets);
    bool tryLoadLocalMesh(const asset::AssetGuid& guid);

    std::unordered_map<std::uint64_t, ProxyState> proxies_;
    std::vector<PendingAsset> pendingAssets_;
    std::vector<std::string> requestedAssets_;
    asset::RenderAssetRegistry* assets_ = nullptr;
    asset::AssetService* assetService_ = nullptr;
    std::string localAssetRoot_;
    asset::AssetGuid cubeMesh_{};
    asset::AssetGuid cubeMaterial_{};
    Stats stats_{};
    bool initialized_ = false;
};

} // namespace streaming
} // namespace hbn
