#include <app/window.h>
#include <bimg/decode.h>
#include <bx/allocator.h>
#include <bx/error.h>
#include <core/log.h>
#include <core/math.h>
#include <hbn/render/render_device.hpp>
#include <hbn/render/ui_renderer.hpp>
#include <render/scene/render_scene.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

constexpr std::uint16_t kWidth = 320;
constexpr std::uint16_t kHeight = 180;
constexpr int kFrames = 2;
constexpr const char* kScreenshotPath = "hbn_ui_hdrp_smoke.png";
constexpr int kDeviceUnavailable = 77;

void buildScene(hbg::render::RenderScene& scene) {
    hbg::render::Camera camera;
    camera.name = "hdrp.ui.camera";
    camera.world = hbg::inverse(
        hbg::lookAtRH(hbg::Vec3(0.0f, 0.0f, 3.0f), hbg::Vec3(0.0f, 0.0f, 0.0f),
                      hbg::Vec3(0.0f, 1.0f, 0.0f)));
    camera.yfov = 1.0471975512f;
    camera.aspect = static_cast<float>(kWidth) / static_cast<float>(kHeight);
    camera.nearClip = 0.1f;
    camera.farClip = 100.0f;
    camera.clearColor = hbg::Vec4(0.8f, 0.1f, 0.1f, 1.0f);
    scene.cameras.push_back(std::move(camera));
    scene.recomputeBounds();
}

std::vector<hbn::render::UiVertex> makeFullscreenQuad() {
    const std::uint32_t green = 0xff00ff00u;
    return {
        {0.0f, 0.0f, 0.0f, 0.0f, green},
        {static_cast<float>(kWidth), 0.0f, 1.0f, 0.0f, green},
        {0.0f, static_cast<float>(kHeight), 0.0f, 1.0f, green},
        {static_cast<float>(kWidth), static_cast<float>(kHeight), 1.0f, 1.0f, green},
    };
}

bool verifyCenterPixel(const std::string& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        std::fprintf(stderr, "hdrp ui smoke: screenshot missing\n");
        return false;
    }
    const std::streamsize size = file.tellg();
    file.seekg(0, std::ios::beg);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    if (size <= 0 || !file.read(reinterpret_cast<char*>(bytes.data()), size)) {
        std::fprintf(stderr, "hdrp ui smoke: screenshot read failed\n");
        return false;
    }

    bx::DefaultAllocator allocator;
    bx::Error parseError;
    bimg::ImageContainer* image =
        bimg::imageParse(&allocator, bytes.data(), static_cast<std::uint32_t>(bytes.size()),
                         bimg::TextureFormat::RGBA8, &parseError);
    if (image == nullptr || image->m_width < 4 || image->m_height < 4) {
        std::fprintf(stderr, "hdrp ui smoke: screenshot decode failed\n");
        if (image != nullptr) {
            bimg::imageFree(image);
        }
        return false;
    }
    const auto* pixels = static_cast<const std::uint8_t*>(image->m_data);
    const std::size_t index =
        (static_cast<std::size_t>(image->m_height / 2) * image->m_width + image->m_width / 2) * 4u;
    const int red = pixels[index + 0];
    const int green = pixels[index + 1];
    const int blue = pixels[index + 2];
    bimg::imageFree(image);
    std::printf("hdrp ui smoke: center=(%d,%d,%d)\n", red, green, blue);
    return green > 200 && red < 60 && blue < 60;
}

} // namespace

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;

    hbg::log::init();

    hbg::WindowDesc windowDesc;
    windowDesc.width = kWidth;
    windowDesc.height = kHeight;
    windowDesc.title = "hobi_new hdrp ui smoke";
    windowDesc.resizable = false;

    hbg::Window window;
    if (!window.init(windowDesc) || window.nativeHandle() == nullptr) {
        hbg::log::shutdown();
        std::fprintf(stderr, "hdrp ui smoke: window unavailable\n");
        return kDeviceUnavailable;
    }

    hbg::render::RenderScene scene;
    buildScene(scene);

    hbn::render::RenderDeviceConfig config;
    config.nativeWindow = window.nativeHandle();
    config.width = kWidth;
    config.height = kHeight;
    config.backend = hbn::render::RenderBackend::Direct3D11;
    config.vsync = false;

    hbn::render::RenderDevice device;
    std::string error;
    if (!device.initialize(config, scene, &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "hdrp ui smoke: device unavailable (%s)\n", error.c_str());
        return kDeviceUnavailable;
    }
    if (!device.uiRenderer().initialized()) {
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "hdrp ui smoke: UI renderer unavailable\n");
        return 1;
    }

    const std::vector<hbn::render::UiVertex> vertices = makeFullscreenQuad();
    const std::uint32_t indices[] = {0, 1, 2, 2, 1, 3};

    std::error_code removeError;
    std::filesystem::remove(kScreenshotPath, removeError);

    for (int frame = 0; frame < kFrames; ++frame) {
        if (frame + 1 == kFrames && !device.requestScreenshot(kScreenshotPath, &error)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            std::fprintf(stderr, "hdrp ui smoke: screenshot request failed (%s)\n",
                         error.c_str());
            return 1;
        }
        hbn::render::UiRenderer& ui = device.uiRenderer();
        ui.beginFrame(kWidth, kHeight);
        ui.draw(vertices, indices, 0);
        ui.endFrame();
        if (!device.render(scene, kWidth, kHeight, static_cast<float>(frame) / 60.0f, &error)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            std::fprintf(stderr, "hdrp ui smoke: render failed (%s)\n", error.c_str());
            return 1;
        }
        window.pollEvents();
    }

    const hbn::render::UiFrameStats stats = device.uiRenderer().lastFrameStats();
    std::printf("hdrp ui smoke: drawCalls=%u vertices=%u\n", stats.drawCalls, stats.vertices);

    device.shutdown();
    window.shutdown();

    const bool ok = stats.drawCalls > 0 && verifyCenterPixel(kScreenshotPath);
    hbg::log::shutdown();
    return ok ? 0 : 1;
}