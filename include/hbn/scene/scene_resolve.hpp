#pragma once

#include <cstddef>
#include <memory>
#include <string>

namespace hbn {

class World;

namespace asset {
class RenderAssetRegistry;
}

namespace scene {

struct SceneResolveStats {
    std::size_t renderers = 0;
    std::size_t resolved = 0;
    std::size_t skipped = 0;
    std::size_t submeshesResolved = 0;
    std::size_t submeshesSkipped = 0;
    std::size_t morphsResolved = 0;
};

class SceneResolveSystem {
  public:
    SceneResolveSystem();
    ~SceneResolveSystem();

    SceneResolveSystem(const SceneResolveSystem&) = delete;
    SceneResolveSystem& operator=(const SceneResolveSystem&) = delete;
    SceneResolveSystem(SceneResolveSystem&&) = delete;
    SceneResolveSystem& operator=(SceneResolveSystem&&) = delete;

    bool update(World& world, asset::RenderAssetRegistry& assets, std::string* error = nullptr);

    const SceneResolveStats& stats() const noexcept;
    void reset() noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace scene
} // namespace hbn
