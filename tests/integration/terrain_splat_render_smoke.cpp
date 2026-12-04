#include "app/window.h"
#include "screenshot_compare.hpp"

#include <core/log.h>
#include <render/scene/render_scene.h>

#include <hbn/asset/render_assets.hpp>
#include <hbn/render/render_device.hpp>
#include <hbn/render/terrain_splat_sink.hpp>

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

constexpr int kDeviceUnavailable = 77;
constexpr std::uint16_t kWidth = 320;
constexpr std::uint16_t kHeight = 180;
constexpr int kDefaultFrames = 3;

struct Options {
    hbn::render::RenderBackend backend = hbn::render::RenderBackend::Auto;
    int frames = kDefaultFrames;
    bool requireDevice = false;
    std::string screenshotPath = "hbn_terrain_splat_render_smoke.png";
    std::string goldenPath;
    hbn::test::GoldenCompareOptions goldenOptions;
};

bool parseOptions(const int argc, char** argv, Options& options) {
    for (int index = 1; index < argc; ++index) {
        bool goldenArg = false;
        std::string goldenError;
        if (!hbn::test::applyGoldenCompareArg(argv[index], options.goldenOptions, goldenArg,
                                              &goldenError)) {
            std::fprintf(stderr, "%s\n", goldenError.c_str());
            return false;
        }
        if (goldenArg) {
            continue;
        }
        if (std::strcmp(argv[index], "--require-device") == 0) {
            options.requireDevice = true;
        } else if (std::strncmp(argv[index], "--backend=", 10) == 0) {
            const std::string_view name(argv[index] + 10);
            if (name == "d3d11") {
                options.backend = hbn::render::RenderBackend::Direct3D11;
            } else if (name == "vulkan") {
                options.backend = hbn::render::RenderBackend::Vulkan;
            } else if (name == "auto") {
                options.backend = hbn::render::RenderBackend::Auto;
            } else {
                std::fprintf(stderr, "unknown backend: %s\n", argv[index] + 10);
                return false;
            }
        } else if (std::strncmp(argv[index], "--frames=", 9) == 0) {
            options.frames = std::atoi(argv[index] + 9);
            if (options.frames < 1) {
                options.frames = 1;
            }
        } else if (std::strncmp(argv[index], "--screenshot=", 13) == 0) {
            options.screenshotPath = argv[index] + 13;
        } else if (std::strncmp(argv[index], "--golden=", 9) == 0) {
            options.goldenPath = argv[index] + 9;
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[index]);
            return false;
        }
    }
    return true;
}

std::uint32_t readBigEndian32(const std::uint8_t* bytes) {
    return (static_cast<std::uint32_t>(bytes[0]) << 24U) |
           (static_cast<std::uint32_t>(bytes[1]) << 16U) |
           (static_cast<std::uint32_t>(bytes[2]) << 8U) | static_cast<std::uint32_t>(bytes[3]);
}

bool waitForScreenshot(const std::string& path) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    for (;;) {
        std::error_code sizeError;
        const std::uintmax_t size = std::filesystem::file_size(path, sizeError);
        if (!sizeError && size >= 24) {
            std::ifstream file(path, std::ios::binary);
            std::uint8_t header[24]{};
            std::uint8_t trailer[8]{};
            const bool complete =
                file.read(reinterpret_cast<char*>(header), sizeof(header)) &&
                file.seekg(-static_cast<std::streamoff>(sizeof(trailer)), std::ios::end) &&
                file.read(reinterpret_cast<char*>(trailer), sizeof(trailer)) &&
                std::memcmp(trailer, "IEND", 4) == 0;
            static const std::uint8_t kSignature[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
            if (complete && std::memcmp(header, kSignature, 8) == 0 &&
                std::memcmp(header + 12, "IHDR", 4) == 0 &&
                readBigEndian32(header + 16) == kWidth && readBigEndian32(header + 20) == kHeight) {
                return true;
            }
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

void addCameraAndLight(hbg::render::RenderScene& scene) {
    hbg::render::Camera camera;
    camera.name = "terrain.splat.camera";
    camera.projection = hbg::render::Camera::Projection::Perspective;
    camera.world = hbg::inverse(hbg::lookAtRH(
        hbg::Vec3(0.0f, 14.0f, 28.0f), hbg::Vec3(0.0f, 0.0f, 0.0f), hbg::Vec3(0.0f, 1.0f, 0.0f)));
    camera.yfov = 0.9f;
    camera.aspect = static_cast<float>(kWidth) / static_cast<float>(kHeight);
    camera.nearClip = 0.1f;
    camera.farClip = 200.0f;
    camera.clearColor = hbg::Vec4(0.05f, 0.06f, 0.08f, 1.0f);
    scene.cameras.push_back(std::move(camera));

    hbg::render::Light light;
    light.name = "terrain.splat.sun";
    light.type = hbg::render::LightType::Directional;
    light.color = hbg::Vec3(1.0f, 1.0f, 1.0f);
    light.intensity = 4.0f;
    light.world = hbg::inverse(hbg::lookAtRH(
        hbg::Vec3(0.0f, 20.0f, 0.0f), hbg::Vec3(0.0f, 0.0f, -1.0f), hbg::Vec3(0.0f, 1.0f, 0.0f)));
    scene.lights.push_back(std::move(light));
    scene.recomputeBounds();
}

bool makeLayerData(std::array<std::array<std::uint8_t, 4>, 4>& colors,
                   std::array<hbn::render::TerrainSplatLayer, 4>& layers) {
    colors = {{{230, 60, 40, 255}, {40, 220, 96, 255}, {48, 96, 240, 255}, {245, 210, 48, 255}}};
    for (std::size_t index = 0; index < layers.size(); ++index) {
        layers[index].width = 1;
        layers[index].height = 1;
        layers[index].albedo = colors[index];
        layers[index].tiling = 1.0f;
    }
    return true;
}

} // namespace

int main(const int argc, char** argv) {
    Options options;
    if (!parseOptions(argc, argv, options)) {
        return 1;
    }
    hbg::log::init();
    hbg::WindowDesc windowDesc;
    windowDesc.width = kWidth;
    windowDesc.height = kHeight;
    windowDesc.title = "hobi_new terrain splat render smoke";
    windowDesc.resizable = false;
    hbg::Window window;
    if (!window.init(windowDesc) || window.nativeHandle() == nullptr) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain splat smoke: window unavailable\n");
        return kDeviceUnavailable;
    }

    hbn::asset::RenderAssetRegistry assets;
    if (assets.scene() == nullptr) {
        window.shutdown();
        hbg::log::shutdown();
        return kDeviceUnavailable;
    }
    addCameraAndLight(*assets.scene());

    hbn::render::RenderDeviceConfig deviceConfig;
    deviceConfig.nativeWindow = window.nativeHandle();
    deviceConfig.width = kWidth;
    deviceConfig.height = kHeight;
    deviceConfig.backend = options.backend;
    deviceConfig.vsync = false;
    hbn::render::RenderDevice device;
    std::string error;
    if (!device.initialize(deviceConfig, *assets.scene(), &error)) {
        const hbn::render::RenderInitStage stage = device.initializationStage();
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        if (stage == hbn::render::RenderInitStage::Device && !options.requireDevice) {
            std::fprintf(stderr, "terrain splat smoke: device unavailable: %s\n", error.c_str());
            return kDeviceUnavailable;
        }
        std::fprintf(stderr, "terrain splat smoke: device init failed: %s\n", error.c_str());
        return 1;
    }
    device.setShadowsEnabled(false);

    std::unique_ptr<hbn::render::TerrainSplatSink> sink =
        hbn::render::makeTerrainSplatSink(device, &error);
    if (sink == nullptr) {
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain splat smoke: sink init failed: %s\n", error.c_str());
        return 1;
    }
    std::array<std::array<std::uint8_t, 4>, 4> colors{};
    std::array<hbn::render::TerrainSplatLayer, 4> layers{};
    makeLayerData(colors, layers);
    if (!sink->configure(layers, &error)) {
        sink.reset();
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain splat smoke: configure failed: %s\n", error.c_str());
        return 1;
    }
    sink->setLight(hbn::Vec3(0.45f, 0.85f, 0.25f), 0.35f);

    const std::array<hbn::Vec3, 4> positions = {
        hbn::Vec3{-20.0f, 0.0f, -20.0f}, hbn::Vec3{20.0f, 0.0f, -20.0f},
        hbn::Vec3{20.0f, 0.0f, 20.0f}, hbn::Vec3{-20.0f, 0.0f, 20.0f}};
    const std::array<hbn::Vec3, 4> normals = {
        hbn::Vec3{0.0f, 1.0f, 0.0f}, hbn::Vec3{0.0f, 1.0f, 0.0f}, hbn::Vec3{0.0f, 1.0f, 0.0f},
        hbn::Vec3{0.0f, 1.0f, 0.0f}};
    const std::array<hbn::Vec2, 4> uvs = {hbn::Vec2{0.0f, 1.0f}, hbn::Vec2{1.0f, 1.0f},
                                          hbn::Vec2{1.0f, 0.0f}, hbn::Vec2{0.0f, 0.0f}};
    const std::array<std::uint32_t, 6> indices = {0, 1, 2, 0, 2, 3};
    const std::array<std::uint8_t, 16> weights = {255, 0, 0,   0, 0,   255, 0, 0,
                                                  0,   0, 255, 0, 255, 255, 0, 0};
    hbn::render::TerrainSplatChunkDesc chunk;
    chunk.positions = positions;
    chunk.normals = normals;
    chunk.uvs = uvs;
    chunk.indices = indices;
    chunk.weightWidth = 2;
    chunk.weightHeight = 2;
    chunk.weights = weights;
    if (!sink->createChunk(1, chunk, &error)) {
        sink.reset();
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain splat smoke: chunk create failed: %s\n", error.c_str());
        return 1;
    }

    const auto shutdown = [&]() noexcept {
        sink.reset();
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
    };

    std::error_code removeError;
    std::filesystem::remove(options.screenshotPath, removeError);
    for (int frame = 0; frame < options.frames; ++frame) {
        if (frame + 1 == options.frames &&
            !device.requestScreenshot(options.screenshotPath, &error)) {
            std::fprintf(stderr, "terrain splat smoke: screenshot request failed: %s\n",
                         error.c_str());
            shutdown();
            return 1;
        }
        if (!device.render(*assets.scene(), kWidth, kHeight, static_cast<float>(frame) / 60.0f,
                           &error)) {
            std::fprintf(stderr, "terrain splat smoke: render failed: %s\n", error.c_str());
            shutdown();
            return 1;
        }
        window.pollEvents();
    }
    if (!waitForScreenshot(options.screenshotPath)) {
        std::fprintf(stderr, "terrain splat smoke: screenshot missing\n");
        shutdown();
        return 1;
    }
    if (!options.goldenPath.empty()) {
        hbn::test::GoldenCompareResult result;
        if (!hbn::test::compareGoldenScreenshot(options.screenshotPath, options.goldenPath,
                                                options.goldenOptions, &result, &error)) {
            std::fprintf(stderr, "terrain splat smoke: golden compare failed: %s\n", error.c_str());
            shutdown();
            return 1;
        }
    }
    std::printf("terrain splat smoke: chunks=%zu drawCalls=%zu vertices=%u indices=%u\n",
                sink->stats().chunks, sink->stats().drawCalls, sink->stats().lastVertexCount,
                sink->stats().lastIndexCount);
    shutdown();
    return 0;
}
