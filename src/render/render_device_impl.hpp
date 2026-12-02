#pragma once

#include <hbn/render/render_device.hpp>

#include "video_overlay.hpp"

#include <functional>
#include <memory>
#include <string>

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
#include <gfx/device.h>
#include <render/passes/forward_renderer.h>
#endif

namespace hbn::render {

struct RenderDevice::Impl {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    hbg::gfx::Device device;
    hbg::render::ForwardRenderer renderer;
    hbg::gfx::TextureHandle viewportTarget;
#endif
    std::unique_ptr<UiRenderer> uiRenderer;
    std::unique_ptr<VideoOverlay> videoOverlay;
    std::function<void(std::uint16_t, std::uint16_t)> overlay;
    std::function<void(std::uint16_t, std::uint16_t)> debugOverlay;
    RenderFrameStats stats;
    RenderCapabilities capabilities;
    std::string pendingScreenshot;
    RenderInitStage initStage = RenderInitStage::None;
    std::uint16_t width = 0;
    std::uint16_t height = 0;
    std::uint16_t viewportWidth = 0;
    std::uint16_t viewportHeight = 0;
    std::uint64_t frameIndex = 0;
#if defined(HBN_HAS_HDRP)
    RenderPickResult hdrpPick;
    std::uint64_t hdrpPickSequence = 0;
    std::uint32_t hdrpPickLimit = 0xffffffffu;
    float hdrpPickX = 0.0f;
    float hdrpPickY = 0.0f;
    bool hdrpPickPending = false;
#endif
    bool gpuDeformationEnabled = true;
    bool initialized = false;
};

} // namespace hbn::render
