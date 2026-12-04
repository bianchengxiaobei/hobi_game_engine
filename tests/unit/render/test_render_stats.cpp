#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <hbn/render/render_device.hpp>

TEST_CASE("render frame stats default to zero") {
    hbn::render::RenderFrameStats stats;
    CHECK(stats.frameIndex == 0);
    CHECK(stats.cpuSubmitMs == 0.0);
    CHECK(stats.gpuFrameMs == 0.0);
    CHECK(stats.waitRenderMs == 0.0);
    CHECK(stats.drawCalls == 0);
    CHECK(stats.computeCalls == 0);
    CHECK(stats.textureCount == 0);
    CHECK(stats.frameBufferCount == 0);
    CHECK(stats.programCount == 0);
    CHECK(stats.viewCount == 0);
    CHECK(stats.textureMemoryBytes == 0);
    CHECK(stats.renderTargetMemoryBytes == 0);
    CHECK(stats.debugLineCount == 0);
    CHECK(stats.debugDrawCalls == 0);
}

TEST_CASE("render device without a backend reports zero frame stats") {
    hbn::render::RenderDevice device;
    CHECK_FALSE(device.initialized());
    CHECK(device.debugView() == "none");
    CHECK(device.gpuMarkersEnabled());
    device.setGpuMarkersEnabled(false);
    CHECK_FALSE(device.gpuMarkersEnabled());
    std::string error;
    CHECK_FALSE(device.setDebugView("not-a-view", &error));
    CHECK_FALSE(error.empty());
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    CHECK(device.setDebugView("depth", &error));
    CHECK(device.debugView() == "depth");
    CHECK(device.setDebugView("none", &error));
    CHECK(device.debugView() == "off");
#endif
    error.clear();
    CHECK_FALSE(device.requestGpuCapture(&error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(device.beginGpuCapture(&error));
    CHECK_FALSE(device.endGpuCapture(&error));
    CHECK_FALSE(device.gpuCaptureStatus().capturing);
    const hbn::render::RenderFrameStats& stats = device.lastFrameStats();
    CHECK(stats.frameIndex == 0);
    CHECK(stats.cpuSubmitMs == 0.0);
    CHECK(stats.gpuFrameMs == 0.0);
    CHECK(stats.waitRenderMs == 0.0);
    CHECK(stats.drawCalls == 0);
    CHECK(stats.computeCalls == 0);
    CHECK(stats.textureCount == 0);
    CHECK(stats.frameBufferCount == 0);
    CHECK(stats.programCount == 0);
    CHECK(stats.viewCount == 0);
    CHECK(stats.textureMemoryBytes == 0);
    CHECK(stats.renderTargetMemoryBytes == 0);
}
