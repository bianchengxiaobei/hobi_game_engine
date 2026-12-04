#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <hbn/render/render_device.hpp>

TEST_CASE("render modernization settings default to off") {
    hbn::render::HdrOutputSettings hdr;
    CHECK(hdr.mode == hbn::render::HdrOutputMode::Sdr);
    CHECK(hdr.autoDetect);
    CHECK(hdr.paperWhiteNits == doctest::Approx(203.0f));
    CHECK(hdr.maxLuminanceNits == doctest::Approx(1000.0f));

    hbn::render::UpscalerSettings upscaler;
    CHECK(upscaler.kind == hbn::render::UpscalerKind::None);
    CHECK(upscaler.quality == hbn::render::UpscalerQuality::Quality);
    CHECK(upscaler.sharpness == doctest::Approx(0.0f));
    CHECK_FALSE(upscaler.resetHistory);

    const hbn::render::PsoCacheStats pso;
    CHECK_FALSE(pso.supported);
    CHECK_FALSE(pso.enabled);
    CHECK(pso.hits == 0);
    CHECK(pso.misses == 0);
    CHECK(pso.bytes == 0);
    CHECK(pso.readMs == doctest::Approx(0.0));
    CHECK(pso.writeMs == doctest::Approx(0.0));
    CHECK(pso.lastError.empty());

    const hbn::render::VirtualTextureStats vt;
    CHECK(vt.residentPages == 0);
    CHECK(vt.requestedPages == 0);
    CHECK(vt.uploadedPages == 0);
    CHECK(vt.evictedPages == 0);
    CHECK(vt.residentBytes == 0);
    CHECK(vt.pendingRequests == 0);
    CHECK(vt.lastDiskReadMs == doctest::Approx(0.0));
    CHECK(vt.lastUploadMs == doctest::Approx(0.0));
}

TEST_CASE("render modernization capabilities and config append fields") {
    const hbn::render::RenderCapabilities capabilities;
    CHECK_FALSE(capabilities.hdr10);
    CHECK_FALSE(capabilities.psoCache);
    CHECK_FALSE(capabilities.virtualTexture);
    CHECK_FALSE(capabilities.multiView);
    CHECK(capabilities.upscalers == 0);
    CHECK(hbn::render::upscalerBit(hbn::render::UpscalerKind::None) == 0);
    CHECK(hbn::render::upscalerBit(hbn::render::UpscalerKind::Fsr2) == 2);
    CHECK(hbn::render::upscalerBit(hbn::render::UpscalerKind::TaaU) == 4);
    CHECK(hbn::render::upscalerBit(hbn::render::UpscalerKind::Dlss) == 8);

    const hbn::render::RenderDeviceConfig config;
    CHECK(config.psoCacheDirectory.empty());
    CHECK(config.psoCacheEnabled);
    CHECK(config.psoWarmupEnabled);
    CHECK(config.psoCacheVersion == "1");
    CHECK(config.hdr.mode == hbn::render::HdrOutputMode::Sdr);
    CHECK(config.width == 1280);
    CHECK(config.height == 720);

    const hbn::render::PsoCacheStats psoStats;
    CHECK_FALSE(psoStats.supported);
    CHECK_FALSE(psoStats.enabled);
    CHECK(psoStats.warmupMs == doctest::Approx(0.0));

    const hbn::render::RenderFrameStats stats;
    CHECK(stats.renderViews == 0);
    CHECK(stats.virtualTextureRequests == 0);
    CHECK(stats.virtualTextureUploads == 0);
    CHECK(stats.virtualTextureEvictions == 0);
    CHECK_FALSE(stats.hdrActive);
    CHECK(stats.upscaler == hbn::render::UpscalerKind::None);

    const hbn::render::RenderViewDesc view;
    CHECK(view.cameraIndex == 0);
    CHECK(view.target == 0);
    CHECK(view.viewport.x == doctest::Approx(0.0f));
    CHECK(view.viewport.y == doctest::Approx(0.0f));
    CHECK(view.viewport.z == doctest::Approx(1.0f));
    CHECK(view.viewport.w == doctest::Approx(1.0f));
    CHECK(view.clear);
    CHECK(view.upscaler.kind == hbn::render::UpscalerKind::None);
}

TEST_CASE("render device modernization queries are safe without a backend") {
    hbn::render::RenderDevice device;
    CHECK_FALSE(device.initialized());
    CHECK_FALSE(device.capabilities().hdr10);
    CHECK_FALSE(device.capabilities().psoCache);
    CHECK_FALSE(device.capabilities().virtualTexture);
    CHECK_FALSE(device.capabilities().multiView);
    CHECK(device.capabilities().upscalers == 0);
    CHECK_FALSE(device.psoCacheStats().supported);
    CHECK_FALSE(device.psoCacheStats().enabled);
    CHECK_FALSE(device.hdrOutputActive());
    CHECK(device.hdrOutput().mode == hbn::render::HdrOutputMode::Sdr);
    CHECK(device.upscaler().kind == hbn::render::UpscalerKind::None);

    std::string error;
    CHECK_FALSE(device.clearPsoCache(&error));
    CHECK_FALSE(error.empty());

    hbn::render::HdrOutputSettings hdr;
    hdr.mode = hbn::render::HdrOutputMode::Hdr10;
    hdr.paperWhiteNits = 100.0f;
    CHECK(device.setHdrOutput(hdr, &error));
    CHECK(error.empty());
    CHECK(device.hdrOutput().mode == hbn::render::HdrOutputMode::Sdr);
    CHECK_FALSE(device.hdrOutputActive());

    hdr.paperWhiteNits = 0.0f;
    CHECK_FALSE(device.setHdrOutput(hdr, &error));
    CHECK_FALSE(error.empty());
    CHECK(device.hdrOutput().mode == hbn::render::HdrOutputMode::Sdr);

    hbn::render::UpscalerSettings upscaler;
    upscaler.kind = hbn::render::UpscalerKind::Fsr2;
    CHECK(device.setUpscaler(upscaler, &error));
    CHECK(error.empty());
    CHECK(device.upscaler().kind == hbn::render::UpscalerKind::None);

    upscaler.sharpness = 2.0f;
    CHECK_FALSE(device.setUpscaler(upscaler, &error));
    CHECK_FALSE(error.empty());
    CHECK(device.upscaler().kind == hbn::render::UpscalerKind::None);
}
