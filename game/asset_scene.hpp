#pragma once

#include <hbn/asset/asset.hpp>
#include <hbn/asset/render_assets.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace hbn::render {
class RenderDevice;
}

namespace hbn::game {

using hbn::asset::AssetGuid;
using hbn::asset::AssetHandle;
using hbn::asset::AssetKind;
using hbn::asset::AssetService;
using hbn::asset::RenderAssetRegistry;

class AssetScene {
  public:
    AssetScene();
    ~AssetScene();

    AssetScene(const AssetScene&) = delete;
    AssetScene& operator=(const AssetScene&) = delete;
    AssetScene(AssetScene&&) = delete;
    AssetScene& operator=(AssetScene&&) = delete;

    bool initialize(const std::string& root, const std::string& package,
                    std::string* error = nullptr, bool requireSampleAssets = true);
    void update(double budgetMs);
    void shutdown();

    // Creates a portable VfxEmitter for a package-relative effect asset. The
    // asset root passed to initialize() is used for path resolution. Call after
    // ready() and updateVfx() once per Update phase.
    bool initializeVfx(const std::string& effectAsset, std::string* error = nullptr);
    // Loads an engine .hbnscene from the package root (or an absolute path)
    // and instantiates its camera/VFX components into the dedicated VFX world.
    bool initializeScene(const std::string& scenePath, std::string* error = nullptr);
    bool updateVfx(float deltaSeconds, std::string* error = nullptr);
    void setRenderDevice(render::RenderDevice* device) noexcept;
    void shutdownVfx() noexcept;
    std::uint32_t activeVfxParticles() const noexcept;
    std::uint32_t activeVfxGpuInstances() const noexcept;
    bool usesGpuVfx() const noexcept;
    hbg::render::RenderScene* renderScene() noexcept;
    const hbg::render::RenderScene* renderScene() const noexcept;

    bool initialized() const noexcept;
    bool ready() const noexcept;
    bool healthy() const noexcept;
    bool leaks() const;
    const std::string& error() const noexcept;

    AssetService& assets() noexcept;
    const AssetService& assets() const noexcept;
    RenderAssetRegistry& renderAssets() noexcept { return renderAssets_; }
    const RenderAssetRegistry& renderAssets() const noexcept { return renderAssets_; }

    std::size_t meshCount() const noexcept;
    std::size_t materialCount() const noexcept;
    std::size_t imageCount() const noexcept;
    std::size_t renderObjectCount() const noexcept;
    std::size_t sceneVfxEmitterCount() const noexcept;
    std::size_t pendingCount() const noexcept;
    std::uint64_t revision() const noexcept;
    double lastUpdateMs() const noexcept;
    double maxUpdateMs() const noexcept;

  private:
    struct LoadedAsset {
        AssetHandle handle{};
        AssetKind kind = AssetKind::Raw;
        bool submitted = false;
    };
    struct VfxRuntime;

    bool fail(std::string message);
    bool syncVfxScene(float deltaSeconds, std::string* error);
    void releaseAssets() noexcept;

    AssetService service_;
    RenderAssetRegistry renderAssets_;
    std::unique_ptr<VfxRuntime> vfx_;
    render::RenderDevice* renderDevice_ = nullptr;
    std::vector<LoadedAsset> loaded_;
    std::vector<AssetGuid> materialGuids_;
    std::vector<AssetGuid> meshGuids_;
    std::string error_;
    std::string root_;
    std::size_t materialAssetCount_ = 0;
    std::size_t meshAssetCount_ = 0;
    std::size_t sceneVfxEmitterCount_ = 0;
    double lastUpdateMs_ = 0.0;
    double maxUpdateMs_ = 0.0;
    bool meshObjectAdded_ = false;
    bool gpuVfx_ = false;
    bool initialized_ = false;
    bool ready_ = false;
    bool healthy_ = true;
};

} // namespace hbn::game
