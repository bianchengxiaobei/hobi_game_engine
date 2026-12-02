#pragma once

#include <memory>
#include <string>

#include <hbn/asset/asset.hpp>
#include <hbn/scene/prefab.hpp>
#include <hbn/timeline/timeline.hpp>

namespace hbn::timeline {

// TimelinePrefabSource backed by a Parcel scene asset. The scene subtree rooted
// at `root` (the first scene root by default) is loaded once and instantiated
// on demand. The AssetService must outlive this source.
class PrefabAssetSource final : public TimelinePrefabSource {
  public:
    PrefabAssetSource(asset::AssetService& assets, std::string location,
                      PersistentId root = PersistentId::invalid());
    ~PrefabAssetSource() override;

    PrefabAssetSource(const PrefabAssetSource&) = delete;
    PrefabAssetSource& operator=(const PrefabAssetSource&) = delete;

    bool load(std::string* error = nullptr);
    bool loaded() const noexcept { return loaded_; }

    PersistentId instantiate(World& world, PersistentId parent,
                             std::string* error = nullptr) override;
    void destroy(World& world, PersistentId root) noexcept override;

  private:
    asset::AssetService& assets_;
    std::string location_;
    PersistentId root_ = PersistentId::invalid();
    asset::AssetHandle handle_{};
    std::unique_ptr<scene::Prefab> prefab_;
    bool loaded_ = false;
};

} // namespace hbn::timeline
