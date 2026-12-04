#include <hbn/render/render_device.hpp>

#include "app/window.h"
#include "core/log.h"
#include "render/scene/render_scene.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

namespace {

constexpr int kDeviceUnavailable = 77;

bool parseBackend(const std::string_view value, hbn::render::RenderBackend& backend) {
    if (value == "d3d11") {
        backend = hbn::render::RenderBackend::Direct3D11;
        return true;
    }
    if (value == "vulkan") {
        backend = hbn::render::RenderBackend::Vulkan;
        return true;
    }
    return false;
}

int fail(const char* message) {
    std::fprintf(stderr, "%s\n", message);
    return 1;
}

} // namespace

int main(int argc, char** argv) {
    hbn::render::RenderBackend backend = hbn::render::RenderBackend::Direct3D11;
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument(argv[index]);
        if (argument.starts_with("--backend=")) {
            if (!parseBackend(argument.substr(10), backend)) {
                return fail("unknown backend");
            }
        }
    }

    hbg::log::init();
    hbg::Window window;
    hbg::WindowDesc windowDesc;
    windowDesc.width = 320;
    windowDesc.height = 240;
    windowDesc.title = "hobi_new render modernization smoke";
    windowDesc.resizable = false;
    if (!window.init(windowDesc)) {
        hbg::log::shutdown();
        std::fprintf(stderr, "window initialization failed\n");
        return kDeviceUnavailable;
    }

    hbg::render::RenderScene scene;
    hbg::render::Camera camera;
    camera.name = "modernization-camera";
    camera.world = hbg::inverse(hbg::lookAtRH(
        hbg::Vec3{0.0f, 0.0f, 3.0f}, hbg::Vec3{0.0f, 0.0f, 0.0f}, hbg::Vec3{0.0f, 1.0f, 0.0f}));
    camera.aspect = static_cast<float>(window.width()) / static_cast<float>(window.height());
    camera.clearColor = {0.1f, 0.2f, 0.3f, 1.0f};
    scene.cameras.push_back(camera);
    scene.recomputeBounds();

    hbn::render::RenderDeviceConfig config;
    config.nativeWindow = window.nativeHandle();
    config.width = static_cast<std::uint16_t>(window.width());
    config.height = static_cast<std::uint16_t>(window.height());
    config.backend = backend;
    config.vsync = false;

    hbn::render::RenderDevice device;
    std::string error;
    if (!device.initialize(config, scene, &error)) {
        const hbn::render::RenderInitStage stage = device.initializationStage();
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        if (stage == hbn::render::RenderInitStage::Device) {
            std::fprintf(stderr, "render device unavailable: %s\n", error.c_str());
            return kDeviceUnavailable;
        }
        std::fprintf(stderr, "render initialization failed: %s\n", error.c_str());
        return 1;
    }

    const hbn::render::RenderCapabilities& capabilities = device.capabilities();
    const bool psoExpected = backend == hbn::render::RenderBackend::Vulkan;
    if (capabilities.psoCache != psoExpected) {
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        return fail("PSO capability does not match backend");
    }

    hbn::render::HdrOutputSettings hdr;
    hdr.mode = hbn::render::HdrOutputMode::Hdr10;
    if (!device.setHdrOutput(hdr, &error)) {
        std::fprintf(stderr, "set HDR failed: %s\n", error.c_str());
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        return 1;
    }
    const bool hdrExpected = capabilities.hdr10;
    if (device.hdrOutputActive() != hdrExpected ||
        device.hdrOutput().mode !=
            (hdrExpected ? hbn::render::HdrOutputMode::Hdr10 : hbn::render::HdrOutputMode::Sdr)) {
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        return fail("HDR output did not follow device capability");
    }

    hbn::render::UpscalerSettings upscaler;
    upscaler.kind = hbn::render::UpscalerKind::Fsr2;
    if (!device.setUpscaler(upscaler, &error)) {
        std::fprintf(stderr, "set upscaler failed: %s\n", error.c_str());
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        return 1;
    }
    const bool fsr2Expected =
        (capabilities.upscalers & hbn::render::upscalerBit(hbn::render::UpscalerKind::Fsr2)) != 0;
    if (fsr2Expected) {
        if (device.upscaler().kind != hbn::render::UpscalerKind::Fsr2) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return fail("FSR2 capability was not applied");
        }
    } else if (device.upscaler().kind != hbn::render::UpscalerKind::None) {
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        return fail("unavailable upscaler did not fall back to None");
    }

    const hbn::render::RenderViewDesc view;
    if (!device.renderViews(scene, std::span<const hbn::render::RenderViewDesc>(&view, 1),
                            config.width, config.height, 0.0f, &error)) {
        std::fprintf(stderr, "renderViews failed: %s\n", error.c_str());
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        return 1;
    }
    if (device.lastFrameStats().renderViews != 1) {
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        return fail("renderViews stat was not recorded");
    }

    std::printf("render modernization smoke: backend=%s pso=%d hdr=%d upscaler=%u views=%u\n",
                device.backendName(), device.psoCacheStats().supported ? 1 : 0,
                device.hdrOutputActive() ? 1 : 0, static_cast<unsigned>(device.upscaler().kind),
                device.lastFrameStats().renderViews);

    device.shutdown();
    window.shutdown();
    hbg::log::shutdown();
    return 0;
}
