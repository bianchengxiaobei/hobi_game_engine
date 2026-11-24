#pragma once

#include <hbn/asset/asset.hpp>
#include <hbn/asset/render_assets.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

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
                    std::string* error = nullptr);
    void update(double budgetMs);
    void shutdown();

    bool initialized() const noexcept;
    bool ready() const noexcept;
    bool healthy() const noexcept;
    bool leaks() const;
    const std::string& error() const noexcept;

    std::size_t meshCount() const noexcept;
    std::size_t materialCount() const noexcept;
    std::size_t imageCount() const noexcept;
    std::size_t pendingCount() const noexcept;
    std::uint64_t revision() const noexcept;

  private:
    struct LoadedAsset {
        AssetHandle handle{};
        AssetKind kind = AssetKind::Raw;
        bool submitted = false;
    };

    bool fail(std::string message);
    void releaseAssets() noexcept;

    AssetService service_;
    RenderAssetRegistry renderAssets_;
    std::vector<LoadedAsset> loaded_;
    std::vector<AssetGuid> materialGuids_;
    std::string error_;
    std::size_t materialAssetCount_ = 0;
    std::size_t meshAssetCount_ = 0;
    bool initialized_ = false;
    bool ready_ = false;
    bool healthy_ = true;
};

} // namespace hbn::game
