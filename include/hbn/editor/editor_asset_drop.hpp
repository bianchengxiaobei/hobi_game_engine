#pragma once

#include <hbn/core/ids.hpp>
#include <hbn/core/math.hpp>
#include <hbn/editor/editor_asset_browser.hpp>

#include <string>

namespace hbn {
class World;
}

namespace hbn::editor {

class EditorAssetDrop {
  public:
    explicit EditorAssetDrop(hbn::World& world);

    void setWorld(hbn::World& world);
    hbn::PersistentId addMesh(const EditorAssetView& asset, hbn::PersistentId parent,
                              std::string* error = nullptr);
    hbn::PersistentId addMeshAt(const EditorAssetView& asset, hbn::PersistentId parent,
                                const hbn::Vec3& position, std::string* error = nullptr);
    hbn::PersistentId addSprite(const EditorAssetView& asset, hbn::PersistentId parent,
                                std::string* error = nullptr);
    hbn::PersistentId addSpriteAt(const EditorAssetView& asset, hbn::PersistentId parent,
                                  const hbn::Vec3& position, std::string* error = nullptr);
    hbn::PersistentId addVfx(const EditorAssetView& asset, hbn::PersistentId parent,
                             std::string* error = nullptr);
    hbn::PersistentId addVfxAt(const EditorAssetView& asset, hbn::PersistentId parent,
                               const hbn::Vec3& position, std::string* error = nullptr);
    bool saveVfxAsset(hbn::PersistentId entity, const std::string& assetRoot,
                      std::string* relativePath = nullptr, std::string* error = nullptr);
    bool assignVfxAsset(hbn::PersistentId entity, const std::string& assetRoot,
                        const std::string& sourcePath, std::string* error = nullptr);
    hbn::PersistentId addPrefab(const EditorAssetView& asset, hbn::PersistentId parent,
                                std::string* error = nullptr);
    hbn::PersistentId addPrefabAt(const EditorAssetView& asset, hbn::PersistentId parent,
                                  const hbn::Vec3& position, std::string* error = nullptr);

  private:
    hbn::World* world_ = nullptr;
};

} // namespace hbn::editor
