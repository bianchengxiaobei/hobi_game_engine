#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <entt/entity/entity.hpp>

#include <hbn/core/math.hpp>
#include <hbn/scene/vfx_components.hpp>
#include <hbn/scene/vfx_simulation.hpp>

namespace hbn {
class World;
}

namespace hbn::asset {
class RenderAssetRegistry;
}

namespace hbn::render {
class RenderDevice;
}

namespace hbn::vfx {

struct VfxCaps {
    bool cpuSimulation = true;
    bool gpuSimulation = false;
    bool gpuInstancing = false;
    bool lighting = false;
    bool shadows = false;
    bool unlit = true;
};

struct VfxCameraBasis {
    Vec3 right{1.0f, 0.0f, 0.0f};
    Vec3 up{0.0f, 1.0f, 0.0f};
    Vec3 forward{0.0f, 0.0f, 1.0f};
};

class VfxSystem {
  public:
    VfxSystem();
    ~VfxSystem();

    VfxSystem(const VfxSystem&) = delete;
    VfxSystem& operator=(const VfxSystem&) = delete;
    VfxSystem(VfxSystem&&) = delete;
    VfxSystem& operator=(VfxSystem&&) = delete;

    static VfxCaps caps() noexcept;

    // Simulates every VfxEmitter and appends portable billboard sprites to the
    // renderer scene. Call after SpriteResolveSystem (which clears the sprite
    // list) and before RenderSubmitSystem. The device overload drives the hdrp
    // GPU backend and falls back to the portable backend when the asset is
    // missing or rejected. Call updateLocalToWorld and SceneResolveSystem
    // before this system when using those pipelines.
    bool update(World& world, asset::RenderAssetRegistry& assets, float deltaSeconds,
                std::string* error = nullptr);
    bool update(World& world, asset::RenderAssetRegistry& assets, render::RenderDevice* device,
                float deltaSeconds, std::string* error = nullptr);

    // Overrides the billboard camera for viewports that do not expose an ECS
    // Camera component (for example the editor preview). The basis must be
    // orthonormal; call clearCameraBasis() to return to the World camera.
    void setCameraBasis(const VfxCameraBasis& basis) noexcept;
    void clearCameraBasis() noexcept;

    bool setPlaying(World& world, entt::entity emitter, bool playing);
    bool restart(World& world, entt::entity emitter);
    bool step(World& world, entt::entity emitter);
    bool setPlayRate(World& world, entt::entity emitter, float playRate);

    // Relative .vfxb paths are resolved against this directory when the direct
    // path does not exist. Hosts loading packaged content should point it at
    // the package asset root.
    void setAssetRoot(std::string assetRoot);
    void clearAssetRoot() noexcept;
    [[nodiscard]] std::string resolveAssetPath(const std::string& assetPath) const;

    // Re-loads every GPU effect using the given `.vfxb` path or the
    // `.vfx.json` source that declares a `gpuAsset` companion.
    bool reloadGpuAsset(render::RenderDevice& device, const std::string& assetPath,
                        std::string* error = nullptr);

    void reset() noexcept;

    std::uint32_t activeParticles() const noexcept;
    std::uint32_t activeEmitters() const noexcept;
    std::uint32_t activeGpuInstances() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::vfx
