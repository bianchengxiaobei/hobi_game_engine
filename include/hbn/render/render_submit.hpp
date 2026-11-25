#pragma once

#include <cstdint>
#include <string>

#include <hbn/render/render_device.hpp>

namespace hbn {
class World;
}

namespace hbn::render {

class EcsBridge;

class RenderSubmitSystem {
  public:
    RenderSubmitSystem(RenderDevice& device, EcsBridge& bridge) noexcept;
    ~RenderSubmitSystem() = default;

    RenderSubmitSystem(const RenderSubmitSystem&) = delete;
    RenderSubmitSystem& operator=(const RenderSubmitSystem&) = delete;
    RenderSubmitSystem(RenderSubmitSystem&&) = delete;
    RenderSubmitSystem& operator=(RenderSubmitSystem&&) = delete;

    void setCameraCullingMask(std::uint32_t mask) noexcept;
    bool submit(World& world, const hbg::render::RenderScene& scene, std::uint16_t width,
                std::uint16_t height, float time, std::string* error = nullptr);
    const RenderFrameStats& stats() const noexcept;

  private:
    RenderDevice* device_ = nullptr;
    EcsBridge* bridge_ = nullptr;
    const hbg::render::RenderScene* scene_ = nullptr;
};

} // namespace hbn::render
