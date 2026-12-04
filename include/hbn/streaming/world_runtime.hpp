#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <hbn/streaming/hlod.hpp>
#include <hbn/streaming/hlod_provider.hpp>
#include <hbn/streaming/streaming_service.hpp>
#include <hbn/streaming/world_manifest.hpp>

namespace hbn {
class World;
namespace asset {
class AssetService;
}
namespace scene {
class SceneLoader;
}
} // namespace hbn

namespace hbn::streaming {

// Owns a parsed world manifest, streaming source and StreamingService for a
// runtime player. The caller drives update() and calls shutdown() before
// destroying the World.
class WorldRuntime {
  public:
    WorldRuntime();
    ~WorldRuntime();

    WorldRuntime(const WorldRuntime&) = delete;
    WorldRuntime& operator=(const WorldRuntime&) = delete;

    // Packaged .prca worlds require an initialized AssetService. Local
    // .hbns worlds resolve cell scenes relative to the manifest directory.
    bool initialize(const std::filesystem::path& manifestPath,
                    asset::AssetService* assets = nullptr, std::string* error = nullptr);
    bool update(World& world, Vec3 position, std::string* error = nullptr);
    bool shutdown(World& world, std::string* error = nullptr);

    bool initialized() const noexcept { return initialized_; }
    bool packaged() const noexcept { return packaged_; }
    const WorldManifest& manifest() const noexcept { return manifest_; }
    StreamingService& service() noexcept { return service_; }
    const StreamingService& service() const noexcept { return service_; }
    const std::string& manifestPath() const noexcept { return manifestPath_; }
    const std::string& root() const noexcept { return root_; }
    const std::unordered_map<std::uint16_t, HlodAsset>& hlodAssets() const noexcept {
        return hlodProvider_.assets();
    }
    const HlodAssetProvider& hlodProvider() const noexcept { return hlodProvider_; }
    const std::vector<HlodProxy>& hlodProxies() const noexcept { return hlodProxies_; }

  private:
    WorldManifest manifest_{};
    StreamingService service_;
    std::unique_ptr<ICellSceneSource> source_;
    std::unique_ptr<scene::SceneLoader> loader_;
    HlodAssetProvider hlodProvider_;
    std::vector<HlodProxy> hlodProxies_;
    std::string manifestPath_;
    std::string root_;
    bool initialized_ = false;
    bool packaged_ = false;
};

} // namespace hbn::streaming
