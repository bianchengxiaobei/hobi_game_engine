#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <hbn/core/math.hpp>
#include <hbn/scene/vfx_components.hpp>

namespace hbn::render {
class RenderDevice;
}

namespace hbn::vfx {

struct VfxGpuProperty {
    std::string name;
    VfxPropertyKind kind = VfxPropertyKind::Float;
    std::array<float, 4> values{};
};

struct VfxGpuInstance {
    std::string name;
    std::string assetPath;
    Mat4 worldTransform = Mat4::identity();
    bool hasWorldTransform = true;
    bool enabled = true;
    bool playOnAwake = true;
    float playRate = 1.0f;
    std::uint32_t randomSeed = 0;
    std::vector<VfxGpuProperty> properties;
};

class VfxGpuBackend {
  public:
    virtual ~VfxGpuBackend() = default;

    VfxGpuBackend(const VfxGpuBackend&) = delete;
    VfxGpuBackend& operator=(const VfxGpuBackend&) = delete;
    VfxGpuBackend(VfxGpuBackend&&) = delete;
    VfxGpuBackend& operator=(VfxGpuBackend&&) = delete;

    virtual const char* name() const noexcept = 0;

    virtual bool create(const VfxGpuInstance& instance, std::uint64_t& handle,
                        std::string* error) = 0;
    virtual bool update(std::uint64_t handle, const VfxGpuInstance& instance,
                        std::string* error) = 0;
    virtual bool destroy(std::uint64_t handle, std::string* error) = 0;
    virtual bool restart(std::uint64_t handle, std::string* error) = 0;
    virtual bool step(std::uint64_t handle, std::string* error) = 0;
    virtual bool setPaused(std::uint64_t handle, bool paused, std::string* error) = 0;
    virtual bool setPlayRate(std::uint64_t handle, float playRate, std::string* error) = 0;
    virtual bool reloadAsset(const std::string& assetPath, std::string* error) = 0;

  protected:
    VfxGpuBackend() = default;
};

std::unique_ptr<VfxGpuBackend> makeVfxGpuBackend(render::RenderDevice* device);

} // namespace hbn::vfx