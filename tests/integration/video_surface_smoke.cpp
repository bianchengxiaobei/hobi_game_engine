#include "app/window.h"
#include "screenshot_compare.hpp"

#include <hbn/render/render_device.hpp>

#include <render/scene/render_scene.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr int kDeviceUnavailable = 77;

hbn::render::RenderBackend backendFromArgs(int argc, char** argv) {
    for (int index = 1; index < argc; ++index) {
        if (std::strcmp(argv[index], "--backend=vulkan") == 0) {
            return hbn::render::RenderBackend::Vulkan;
        }
        if (std::strcmp(argv[index], "--backend=d3d11") == 0) {
            return hbn::render::RenderBackend::Direct3D11;
        }
    }
    return hbn::render::RenderBackend::Auto;
}

std::string screenshotFromArgs(int argc, char** argv) {
    for (int index = 1; index < argc; ++index) {
        if (std::strncmp(argv[index], "--screenshot=", 13) == 0) {
            return argv[index] + 13;
        }
    }
    return {};
}

std::string fullscreenScreenshotFromArgs(int argc, char** argv) {
    for (int index = 1; index < argc; ++index) {
        if (std::strncmp(argv[index], "--fullscreen-screenshot=", 24) == 0) {
            return argv[index] + 24;
        }
    }
    return {};
}

hbn::Mat4 translation(const float x, const float y, const float z) {
    hbn::Mat4 matrix = hbn::Mat4::identity();
    matrix.values[12] = x;
    matrix.values[13] = y;
    matrix.values[14] = z;
    return matrix;
}

} // namespace

int main(int argc, char** argv) {
    hbg::WindowDesc windowDesc;
    windowDesc.width = 256;
    windowDesc.height = 144;
    windowDesc.title = "hbn video surface smoke";
    windowDesc.resizable = false;

    hbg::Window window;
    if (!window.init(windowDesc)) {
        return kDeviceUnavailable;
    }

    hbg::render::RenderScene scene;
    hbg::render::Camera camera;
    camera.projection = hbg::render::Camera::Projection::Perspective;
    camera.world = hbg::Mat4::identity();
    camera.aspect = 256.0f / 144.0f;
    camera.yfov = 1.0471975512f;
    camera.nearClip = 0.1f;
    camera.farClip = 100.0f;
    camera.clearColor = hbg::Vec4{0.02f, 0.02f, 0.03f, 1.0f};
    scene.cameras.push_back(camera);
    scene.bounds.min = hbg::Vec3{-1.0f, -1.0f, -3.0f};
    scene.bounds.max = hbg::Vec3{1.0f, 1.0f, 1.0f};

    hbn::render::RenderDeviceConfig config;
    config.nativeWindow = window.nativeHandle();
    config.width = 256;
    config.height = 144;
    config.backend = backendFromArgs(argc, argv);
    config.vsync = false;

    hbn::render::RenderDevice device;
    std::string error;
    if (!device.initialize(config, scene, &error)) {
        const hbn::render::RenderInitStage stage = device.initializationStage();
        device.shutdown();
        window.shutdown();
        if (stage == hbn::render::RenderInitStage::Device) {
            return kDeviceUnavailable;
        }
        std::fprintf(stderr, "video surface smoke: render init failed: %s\n", error.c_str());
        return 1;
    }

    std::array<std::uint8_t, 16> luma{};
    std::array<std::uint8_t, 4> chromaU{};
    std::array<std::uint8_t, 4> chromaV{};
    luma.fill(76);
    chromaU.fill(85);
    chromaV.fill(255);
    hbn::render::VideoOverlayFrame frame;
    frame.sourceId = 7;
    frame.width = 4;
    frame.height = 4;
    frame.format = hbn::render::VideoOverlayFormat::I420;
    frame.planes = {luma.data(), chromaU.data(), chromaV.data()};
    frame.strides = {4, 2, 2};
    frame.aspect = hbn::render::VideoOverlayAspect::Stretch;
    frame.colorSpace = hbn::render::VideoOverlayColorSpace::BT601;
    frame.colorRange = hbn::render::VideoOverlayColorRange::Full;
    frame.contentAspect = 1.0f;
    if (!device.updateVideoSource(frame, &error)) {
        std::fprintf(stderr, "video surface smoke: upload failed: %s\n", error.c_str());
        device.shutdown();
        window.shutdown();
        return 1;
    }

    hbn::render::VideoRenderInstance instance;
    instance.sourceId = 7;
    instance.stage = hbn::render::VideoRenderStage::Surface;
    instance.world = translation(0.0f, 0.0f, -2.0f);
    instance.surfaceSize = hbn::Vec2{2.0f, 2.0f};
    instance.aspect = hbn::render::VideoOverlayAspect::Stretch;
    device.setVideoRenderInstances(std::span<const hbn::render::VideoRenderInstance>(&instance, 1));

    const std::string screenshotPath = screenshotFromArgs(argc, argv);
    const std::string fullscreenScreenshotPath = fullscreenScreenshotFromArgs(argc, argv);
    std::string goldenPath;
    std::string fullscreenGoldenPath;
    hbn::test::GoldenCompareOptions goldenOptions;
    for (int index = 1; index < argc; ++index) {
        bool goldenArg = false;
        std::string goldenError;
        if (hbn::test::applyGoldenCompareArg(argv[index], goldenOptions, goldenArg, &goldenError)) {
            if (goldenArg) {
                continue;
            }
        }
        if (std::strncmp(argv[index], "--golden=", 9) == 0) {
            goldenPath = argv[index] + 9;
        } else if (std::strncmp(argv[index], "--fullscreen-golden=", 20) == 0) {
            fullscreenGoldenPath = argv[index] + 20;
        }
    }
    if (!screenshotPath.empty()) {
        std::error_code removeError;
        std::filesystem::remove(screenshotPath, removeError);
    }
    if (!fullscreenScreenshotPath.empty()) {
        std::error_code removeError;
        std::filesystem::remove(fullscreenScreenshotPath, removeError);
    }

    for (int frameIndex = 0; frameIndex < 3; ++frameIndex) {
        if (!device.render(scene, 256, 144, static_cast<float>(frameIndex) / 60.0f, &error)) {
            std::fprintf(stderr, "video surface smoke: render failed: %s\n", error.c_str());
            device.shutdown();
            window.shutdown();
            return 1;
        }
    }

    if (!screenshotPath.empty()) {
        if (!device.requestScreenshot(screenshotPath, &error)) {
            std::fprintf(stderr, "video surface smoke: screenshot request failed: %s\n",
                         error.c_str());
            device.shutdown();
            window.shutdown();
            return 1;
        }
        if (!device.render(scene, 256, 144, 0.05f, &error)) {
            std::fprintf(stderr, "video surface smoke: screenshot frame failed: %s\n",
                         error.c_str());
            device.shutdown();
            window.shutdown();
            return 1;
        }
        bool screenshotWritten = false;
        for (int attempt = 0; attempt < 200; ++attempt) {
            std::error_code sizeError;
            const auto bytes = std::filesystem::file_size(screenshotPath, sizeError);
            if (!sizeError && bytes > 0) {
                screenshotWritten = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        if (!screenshotWritten) {
            std::fprintf(stderr, "video surface smoke: screenshot was not written: %s\n",
                         screenshotPath.c_str());
            device.shutdown();
            window.shutdown();
            return 1;
        }
        if (!goldenPath.empty()) {
            hbn::test::GoldenCompareResult compareResult;
            if (!hbn::test::compareGoldenScreenshot(screenshotPath, goldenPath, goldenOptions,
                                                    &compareResult, &error)) {
                std::fprintf(stderr, "video surface smoke: golden failed: %s\n", error.c_str());
                device.shutdown();
                window.shutdown();
                return 1;
            }
            std::printf("video surface golden: exact match\n");
        }
    }

    const hbn::render::RenderFrameStats surfaceStats = device.lastFrameStats();
    const bool surfaceOk = surfaceStats.videoSurfaces == 1 && surfaceStats.videoUploads >= 1;

    device.clearVideoOverlay();
    frame.sourceId = 8;
    if (!device.updateVideoOverlay(frame, &error)) {
        std::fprintf(stderr, "video surface smoke: fullscreen upload failed: %s\n", error.c_str());
        device.shutdown();
        window.shutdown();
        return 1;
    }
    if (!device.render(scene, 256, 144, 0.05f, &error)) {
        std::fprintf(stderr, "video surface smoke: fullscreen render failed: %s\n", error.c_str());
        device.shutdown();
        window.shutdown();
        return 1;
    }
    if (!fullscreenScreenshotPath.empty()) {
        if (!device.requestScreenshot(fullscreenScreenshotPath, &error)) {
            std::fprintf(stderr, "video surface smoke: fullscreen screenshot request failed: %s\n",
                         error.c_str());
            device.shutdown();
            window.shutdown();
            return 1;
        }
        if (!device.render(scene, 256, 144, 0.1f, &error)) {
            std::fprintf(stderr, "video surface smoke: fullscreen screenshot frame failed: %s\n",
                         error.c_str());
            device.shutdown();
            window.shutdown();
            return 1;
        }
        bool written = false;
        for (int attempt = 0; attempt < 200; ++attempt) {
            std::error_code sizeError;
            const auto bytes = std::filesystem::file_size(fullscreenScreenshotPath, sizeError);
            if (!sizeError && bytes > 0) {
                written = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        if (!written) {
            std::fprintf(stderr, "video surface smoke: fullscreen screenshot missing: %s\n",
                         fullscreenScreenshotPath.c_str());
            device.shutdown();
            window.shutdown();
            return 1;
        }
        if (!fullscreenGoldenPath.empty()) {
            hbn::test::GoldenCompareResult result;
            if (!hbn::test::compareGoldenScreenshot(fullscreenScreenshotPath, fullscreenGoldenPath,
                                                    goldenOptions, &result, &error)) {
                std::fprintf(stderr, "video surface smoke: fullscreen golden failed: %s\n",
                             error.c_str());
                device.shutdown();
                window.shutdown();
                return 1;
            }
            std::printf("video fullscreen golden: exact match\n");
        }
    }
    const hbn::render::RenderFrameStats& fullscreenStats = device.lastFrameStats();
    const bool fullscreenOk = fullscreenStats.videoFullscreen == 1;
    const bool ok = surfaceOk && fullscreenOk;
    if (!ok) {
        std::fprintf(stderr, "video surface smoke: surfaces=%u uploads=%u fullscreen=%u\n",
                     surfaceStats.videoSurfaces, surfaceStats.videoUploads,
                     fullscreenStats.videoFullscreen);
    }

    device.shutdown();
    window.shutdown();
    return ok ? 0 : 1;
}
