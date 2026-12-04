#pragma once

#include <hbn/render/render_device.hpp>

#include "debug_draw_pass.hpp"
#include "frame_capture.hpp"
#include "gpu_marker.hpp"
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
    std::unique_ptr<DebugDrawPass> debugDrawPass;
#endif
    std::unique_ptr<UiRenderer> uiRenderer;
    std::unique_ptr<VideoOverlay> videoOverlay;
    std::unique_ptr<DynamicMeshSink> dynamicMeshSink;
    std::unique_ptr<FrameCapture> frameCapture;
    const DebugDraw* debugDraw = nullptr;
    std::function<void(std::uint16_t, std::uint16_t)> overlay;
    std::function<void(std::uint16_t, std::uint16_t)> debugOverlay;
    RenderFrameStats stats;
    RenderCapabilities capabilities;
    PsoCacheStats psoCacheStats;
    HdrOutputSettings hdrSettings;
    UpscalerSettings upscalerSettings;
    std::string psoCacheDirectory;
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
    bool debugDrawEnabled = true;
    bool hdrActive = false;
    GpuMarker gpuMarker;
    bool debugPassRegistered = false;
    bool initialized = false;
    std::string debugView = "none";
};

} // namespace hbn::render
