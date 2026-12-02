#include "app/window.h"
#include "core/log.h"
#include "screenshot_compare.hpp"

#include <hbn/render/render_device.hpp>
#include <hbn/render/ui_renderer.hpp>
#include <hbn/ui/ui_service.hpp>

#include <render/scene/render_scene.h>

#include <bgfx/bgfx.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr int kDeviceUnavailable = 77;

bool parseIntArg(const char* arg, const char* prefix, int& value) {
    const std::size_t prefixLength = std::strlen(prefix);
    if (std::strncmp(arg, prefix, prefixLength) != 0) {
        return false;
    }
    char* end = nullptr;
    const long parsed = std::strtol(arg + prefixLength, &end, 10);
    if (end == arg + prefixLength || *end != '\0') {
        return false;
    }
    value = static_cast<int>(parsed);
    return true;
}

bool parseDoubleArg(const char* arg, const char* prefix, double& value) {
    const std::size_t prefixLength = std::strlen(prefix);
    if (std::strncmp(arg, prefix, prefixLength) != 0) {
        return false;
    }
    char* end = nullptr;
    const double parsed = std::strtod(arg + prefixLength, &end);
    if (end == arg + prefixLength || *end != '\0') {
        return false;
    }
    value = parsed;
    return true;
}

std::uint32_t readBigEndian32(const unsigned char* bytes) {
    return (static_cast<std::uint32_t>(bytes[0]) << 24) |
           (static_cast<std::uint32_t>(bytes[1]) << 16) |
           (static_cast<std::uint32_t>(bytes[2]) << 8) | static_cast<std::uint32_t>(bytes[3]);
}

bool waitForScreenshot(const std::string& path, const std::uint16_t width,
                       const std::uint16_t height, std::string* error) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    for (;;) {
        std::error_code sizeError;
        const std::uintmax_t size = std::filesystem::file_size(path, sizeError);
        if (!sizeError && size >= 24) {
            std::ifstream file(path, std::ios::binary);
            unsigned char header[24]{};
            if (file.read(reinterpret_cast<char*>(header), sizeof(header))) {
                static const unsigned char kPngSignature[8] = {0x89, 'P',  'N',  'G',
                                                               0x0d, 0x0a, 0x1a, 0x0a};
                const bool signature = std::memcmp(header, kPngSignature, 8) == 0;
                const bool ihdr = std::memcmp(header + 12, "IHDR", 4) == 0;
                const std::uint32_t actualWidth = readBigEndian32(header + 16);
                const std::uint32_t actualHeight = readBigEndian32(header + 20);
                if (!signature || !ihdr) {
                    if (error != nullptr) {
                        *error = "UI screenshot is not a valid PNG: " + path;
                    }
                    return false;
                }
                if (actualWidth != width || actualHeight != height) {
                    if (error != nullptr) {
                        *error = "UI screenshot has unexpected dimensions: " + path;
                    }
                    return false;
                }
                if (error != nullptr) {
                    error->clear();
                }
                return true;
            }
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            if (error != nullptr) {
                *error = "UI screenshot was not written: " + path;
            }
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
}

std::string testFont() {
    if (std::filesystem::exists("C:/Windows/Fonts/segoeui.ttf")) {
        return "C:/Windows/Fonts/segoeui.ttf";
    }
    if (std::filesystem::exists("C:/Windows/Fonts/arial.ttf")) {
        return "C:/Windows/Fonts/arial.ttf";
    }
    return {};
}

} // namespace

int main(int argc, char** argv) {
    hbg::log::init();
    std::string screenshotPath;
    std::string goldenPath;
    int windowWidth = 640;
    int windowHeight = 360;
    int documentCount = 10;
    int frameCount = 20;
    int warmupFrames = 5;
    double budgetMs = 0.0;
    bool effects = false;
    hbn::test::GoldenCompareOptions goldenOptions;
    for (int i = 1; i < argc; ++i) {
        bool goldenArg = false;
        std::string goldenError;
        if (!hbn::test::applyGoldenCompareArg(argv[i], goldenOptions, goldenArg, &goldenError)) {
            std::fprintf(stderr, "%s\n", goldenError.c_str());
            hbg::log::shutdown();
            return 1;
        }
        if (goldenArg) {
            continue;
        }
        if (std::strncmp(argv[i], "--screenshot=", 13) == 0) {
            screenshotPath = argv[i] + 13;
        } else if (std::strcmp(argv[i], "--effects") == 0) {
            effects = true;
        } else if (std::strncmp(argv[i], "--golden=", 9) == 0) {
            goldenPath = argv[i] + 9;
        } else if (!parseIntArg(argv[i], "--width=", windowWidth) &&
                   !parseIntArg(argv[i], "--height=", windowHeight) &&
                   !parseIntArg(argv[i], "--documents=", documentCount) &&
                   !parseIntArg(argv[i], "--frames=", frameCount) &&
                   !parseIntArg(argv[i], "--warmup=", warmupFrames) &&
                   !parseDoubleArg(argv[i], "--budget-ms=", budgetMs)) {
            std::fprintf(stderr, "unknown argument: %s\n", argv[i]);
            hbg::log::shutdown();
            return 1;
        }
    }
    if (windowWidth <= 0 || windowHeight <= 0 || documentCount <= 0 || frameCount <= 2 ||
        warmupFrames < 0 || warmupFrames >= frameCount - 1 || !(budgetMs >= 0.0)) {
        std::fprintf(stderr, "width, height, documents must be positive; frames > 2; "
                             "0 <= warmup < frames - 1; budget-ms >= 0\n");
        hbg::log::shutdown();
        return 1;
    }
    if (!goldenPath.empty() && screenshotPath.empty()) {
        std::fprintf(stderr, "--golden requires --screenshot\n");
        hbg::log::shutdown();
        return 1;
    }
    if (goldenOptions.enabled() && goldenPath.empty()) {
        std::fprintf(stderr, "--golden-tolerance requires --golden\n");
        hbg::log::shutdown();
        return 1;
    }
    hbg::WindowDesc windowDesc;
    windowDesc.width = static_cast<std::uint32_t>(windowWidth);
    windowDesc.height = static_cast<std::uint32_t>(windowHeight);
    windowDesc.title = "hobi_new UI smoke";
    windowDesc.resizable = false;

    hbg::Window window;
    if (!window.init(windowDesc)) {
        hbg::log::shutdown();
        std::fprintf(stderr, "window initialization failed\n");
        return kDeviceUnavailable;
    }

    const auto width = static_cast<std::uint16_t>(window.width());
    const auto height = static_cast<std::uint16_t>(window.height());
    hbg::render::RenderScene scene;
    hbg::render::Camera camera;
    camera.name = "ui-smoke";
    camera.world = hbg::inverse(hbg::lookAtRH(
        hbg::Vec3(0.0f, 0.0f, 3.0f), hbg::Vec3(0.0f, 0.0f, 0.0f), hbg::Vec3(0.0f, 1.0f, 0.0f)));
    camera.aspect = static_cast<float>(width) / static_cast<float>(height);
    scene.cameras.push_back(camera);
    hbg::render::Light light;
    light.name = "ui-smoke-sun";
    light.type = hbg::render::LightType::Directional;
    light.castShadows = false;
    scene.lights.push_back(light);

    hbn::render::RenderDeviceConfig deviceConfig;
    deviceConfig.nativeWindow = window.nativeHandle();
    deviceConfig.width = width;
    deviceConfig.height = height;
    deviceConfig.vsync = false;
    deviceConfig.backend = hbn::render::RenderBackend::Direct3D11;

    hbn::render::RenderDevice device;
    std::string error;
    if (!device.initialize(deviceConfig, scene, &error)) {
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

    const std::filesystem::path fixtureRoot(HBN_UI_SMOKE_FIXTURE_DIR);
    std::ifstream imageFile(fixtureRoot / "ui_pixel.png", std::ios::binary);
    const std::vector<std::uint8_t> imageBytes((std::istreambuf_iterator<char>(imageFile)),
                                               std::istreambuf_iterator<char>());
    std::uint16_t imageWidth = 0;
    std::uint16_t imageHeight = 0;
    const hbn::render::UiTextureId imageTexture =
        device.uiRenderer().createTextureFromEncoded(imageBytes, imageWidth, imageHeight);
    if (imageTexture == 0 || imageWidth != 2 || imageHeight != 2) {
        std::fprintf(stderr, "UI image decode failed\n");
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        return 1;
    }
    device.uiRenderer().destroyTexture(imageTexture);

    hbn::ui::UiService ui;
    hbn::ui::UiConfig uiConfig;
    uiConfig.root = fixtureRoot.string();
    uiConfig.width = width;
    uiConfig.height = height;
    uiConfig.font = testFont();
    if (!ui.initialize(uiConfig, &error)) {
        std::fprintf(stderr, "UI initialization failed: %s\n", error.c_str());
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        return 1;
    }
    if (!ui.attachRenderDevice(device, &error)) {
        std::fprintf(stderr, "UI renderer attach failed: %s\n", error.c_str());
        ui.shutdown();
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        return 1;
    }

    constexpr std::string_view kDocument = R"(
<rml>
<head>
    <style>
        body { font-family: SegoeUI; font-size: 24px; color: #202020; background: transparent; }
        #panel { display: block; width: 560px; height: 280px; margin: 40px; padding: 24px; background: #ffffff; border: 2px #305080; transform: translate(8px, 6px); filter: opacity(0.6); }
        #title { display: block; font-size: 32px; margin-bottom: 16px; }
    </style>
</head>
<body>
    <div id="panel">
        <div id="title">Hobi RmlUi smoke</div>
        <div id="line">UI pass renders after the 3D scene.</div>
        <img id="pixel" src="ui_pixel.png" width="32px" height="32px"/>
    </div>
</body>
</rml>)";

    constexpr std::string_view kEffectsDocument = R"(
<rml>
<head>
    <style>
        body { font-family: SegoeUI; font-size: 22px; color: #202020; background: transparent; }
        #effects { display: block; width: 360px; height: 180px; margin: 100px 40px 40px; padding: 20px; background: #ffffff; border: 2px #305080; border-radius: 18px; overflow: hidden; filter: opacity(0.7) grayscale(0.4) drop-shadow(#400000 4px 4px 2px); box-shadow: 4px 4px 0 #202020; }
        #effects-title { display: block; font-size: 28px; margin-bottom: 10px; }
        #effects-mask-h { display: block; width: 300px; height: 30px; margin-top: 8px; background: #c04030; color: #ffffff; font-size: 18px; mask-image: horizontal-gradient(black transparent); }
        #effects-mask-v { display: block; width: 300px; height: 30px; margin-top: 8px; background: #305080; color: #ffffff; font-size: 18px; mask-image: vertical-gradient(black transparent); }
    </style>
</head>
<body>
    <div id="effects">
        <div id="effects-title">Hobi UI effects</div>
        <div>blur, drop-shadow, color matrix, clip mask, box-shadow</div>
        <div id="effects-mask-h">horizontal mask</div>
        <div id="effects-mask-v">vertical mask</div>
    </div>
</body>
</rml>)";

    for (int document = 0; document < documentCount; ++document) {
        if (ui.loadDocumentFromMemory(kDocument, "ui_smoke.rml", true, &error) == 0) {
            std::fprintf(stderr, "UI document %d load failed: %s\n", document, error.c_str());
            ui.shutdown();
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
    }
    if (effects &&
        ui.loadDocumentFromMemory(kEffectsDocument, "ui_effects.rml", true, &error) == 0) {
        std::fprintf(stderr, "UI effects document load failed: %s\n", error.c_str());
        ui.shutdown();
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        return 1;
    }
    if (!screenshotPath.empty()) {
        std::error_code removeError;
        std::filesystem::remove(screenshotPath, removeError);
    }
    std::vector<double> gpuSamples;
    gpuSamples.reserve(static_cast<std::size_t>(frameCount));
    for (int frame = 0; frame < frameCount; ++frame) {
        ui.update(1.0 / 60.0);
        if (frame == warmupFrames && !screenshotPath.empty() &&
            !device.requestScreenshot(screenshotPath, &error)) {
            std::fprintf(stderr, "UI screenshot request failed: %s\n", error.c_str());
            ui.shutdown();
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        window.pollEvents();
        if (!device.render(scene, width, height, static_cast<float>(frame) / 60.0f, &error)) {
            std::fprintf(stderr, "UI render failed: %s\n", error.c_str());
            ui.shutdown();
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        if (frame >= warmupFrames) {
            const bgfx::Stats* frameStats = bgfx::getStats();
            if (frameStats != nullptr && frameStats->gpuTimerFreq > 0 &&
                frameStats->gpuTimeEnd > frameStats->gpuTimeBegin) {
                const double frameGpuMs =
                    static_cast<double>(frameStats->gpuTimeEnd - frameStats->gpuTimeBegin) *
                    1000.0 / static_cast<double>(frameStats->gpuTimerFreq);
                if (frameGpuMs > 0.0) {
                    gpuSamples.push_back(frameGpuMs);
                }
            }
        }
    }

    const bgfx::Stats* bgfxStats = bgfx::getStats();
    const hbn::render::UiFrameStats& stats = device.uiRenderer().lastFrameStats();
    std::printf("ui smoke: backend=%s drawCalls=%u vertices=%u textures=%u layers=%u "
                "composites=%u compositeDraws=%u filterPasses=%u savedTextures=%u "
                "maskImages=%u clipMasks=%u gpuDraws=%u gpuPrims=%u\n",
                device.backendName(), stats.drawCalls, stats.vertices, stats.textures,
                stats.layerPushes, stats.layerComposites, stats.compositeDraws, stats.filterPasses,
                stats.savedTextures, stats.maskImages, stats.clipMasks,
                bgfxStats != nullptr ? bgfxStats->numDraw : 0,
                bgfxStats != nullptr ? bgfxStats->numPrims[0] : 0);
    if (stats.drawCalls == 0 || stats.vertices == 0 || bgfxStats == nullptr ||
        bgfxStats->numDraw < stats.drawCalls) {
        std::fprintf(stderr, "UI pass submitted no geometry to the GPU\n");
        ui.shutdown();
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        return 1;
    }
    if (stats.drawCalls < static_cast<std::uint32_t>(documentCount) * 4u) {
        std::fprintf(stderr, "UI document geometry was not submitted\n");
        ui.shutdown();
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        return 1;
    }
    const std::uint32_t expectedLayers =
        static_cast<std::uint32_t>(documentCount) + (effects ? 1u : 0u);
    if (stats.layerPushes < expectedLayers || stats.layerComposites < expectedLayers) {
        std::fprintf(stderr, "UI filter layers were not composited\n");
        ui.shutdown();
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        return 1;
    }
    if (effects && (stats.filterPasses == 0 || stats.maskImages < 2 || stats.clipMasks == 0 ||
                    stats.textures < 5)) {
        std::fprintf(stderr, "UI advanced effects were not rendered\n");
        ui.shutdown();
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        return 1;
    }
    double medianGpuMs = 0.0;
    double p95GpuMs = 0.0;
    if (!gpuSamples.empty()) {
        std::sort(gpuSamples.begin(), gpuSamples.end());
        medianGpuMs = gpuSamples[gpuSamples.size() / 2];
        const std::size_t p95Index =
            std::min(gpuSamples.size() - 1,
                     static_cast<std::size_t>((gpuSamples.size() * 95u + 99u) / 100u - 1u));
        p95GpuMs = gpuSamples[p95Index];
    }
    std::printf("ui smoke perf: documents=%d resolution=%ux%u frames=%d warmup=%d "
                "gpu_samples=%zu gpu_ms_median=%.3f gpu_ms_p95=%.3f\n",
                documentCount, width, height, frameCount, warmupFrames, gpuSamples.size(),
                medianGpuMs, p95GpuMs);
    if (budgetMs > 0.0) {
        if (gpuSamples.empty()) {
            std::fprintf(stderr, "UI GPU timing produced no samples for budget check\n");
            ui.detachRenderDevice();
            ui.shutdown();
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        if (medianGpuMs > budgetMs) {
            std::fprintf(stderr, "UI GPU median %.3fms exceeded budget %.3fms\n", medianGpuMs,
                         budgetMs);
            ui.detachRenderDevice();
            ui.shutdown();
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        std::printf("ui smoke budget: gpu_ms_median=%.3f budget_ms=%.3f ok\n", medianGpuMs,
                    budgetMs);
    }

    if (!screenshotPath.empty() && !waitForScreenshot(screenshotPath, width, height, &error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        ui.shutdown();
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        return 1;
    }
    if (!goldenPath.empty()) {
        hbn::test::GoldenCompareResult compareResult;
        if (!hbn::test::compareGoldenScreenshot(screenshotPath, goldenPath, goldenOptions,
                                                &compareResult, &error)) {
            std::fprintf(stderr, "%s\n", error.c_str());
            ui.shutdown();
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        std::printf("ui smoke golden: match path=%s diff_pixels=%llu/%llu "
                    "max_channel_delta=%d tolerance=%d max_diff_percent=%.3f\n",
                    goldenPath.c_str(), static_cast<unsigned long long>(compareResult.diffPixels),
                    static_cast<unsigned long long>(compareResult.totalPixels),
                    compareResult.maxChannelDelta, goldenOptions.maxChannelDelta,
                    goldenOptions.maxDiffPercent);
    }

    ui.detachRenderDevice();
    ui.shutdown();
    device.shutdown();
    window.shutdown();
    hbg::log::shutdown();
    return 0;
}
