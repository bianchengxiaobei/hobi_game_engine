#pragma once

#include <cstddef>
#include <memory>
#include <string>

#include <hbn/asset/asset.hpp>
#include <hbn/core/ids.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/scene_loader.hpp>

namespace hbn {

class World;

namespace scene {

struct PrefabInstanceStats {
    std::size_t entities = 0;
    std::size_t components = 0;
};

class Prefab {
  public:
    Prefab();
    ~Prefab();

    Prefab(const Prefab&) = delete;
    Prefab& operator=(const Prefab&) = delete;
    Prefab(Prefab&&) noexcept;
    Prefab& operator=(Prefab&&) noexcept;

    static bool create(const SceneData& scene, PersistentId root, asset::AssetGuid guid,
                       Prefab& out, std::string* error = nullptr);

    bool instantiate(World& target, PersistentId parent, const LocalTransform& rootTransform,
                     std::string* error = nullptr, PrefabInstanceStats* stats = nullptr) const;

    bool valid() const noexcept;
    std::size_t entityCount() const noexcept;
    PersistentId rootSourceId() const noexcept;
    asset::AssetGuid sourceGuid() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace scene
} // namespace hbn
