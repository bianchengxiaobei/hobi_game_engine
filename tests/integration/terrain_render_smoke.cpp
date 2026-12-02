#include "app/window.h"

#include <bimg/decode.h>
#include <bx/allocator.h>
#include <bx/error.h>
#include <core/log.h>
#include <core/math.h>
#include <render/material/material_system.h>
#include <render/passes/forward_renderer.h>
#include <render/scene/render_scene.h>

#include <hbn/asset/render_assets.hpp>
#include <hbn/render/ecs_bridge.hpp>
#include <hbn/render/render_device.hpp>
#include <hbn/render/render_submit.hpp>
#include <hbn/render/transform.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/scene_resolve.hpp>
#include <hbn/terrain/terrain_render_system.hpp>
#include <hbn/terrain/terrain_service.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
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
    std::string screenshotPath = "hbn_terrain_render_smoke.png";
};

bool parseOptions(const int argc, char** argv, Options& options) {
    for (int index = 1; index < argc; ++index) {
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
            if (options.screenshotPath.empty()) {
                std::fprintf(stderr, "--screenshot requires a path\n");
                return false;
            }
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[index]);
            return false;
        }
    }
    return true;
}

bool buildTerrainService(hbn::terrain::TerrainService& service, const std::size_t layer,
                         std::string* error) {
    hbn::terrain::TerrainHeightfield field;
    field.resolution = 9;
    field.heights.assign(81, 0.5f);
    hbn::terrain::TerrainAsset asset;
    asset.chunkSize = 100.0f;
    asset.resolution = 9;
    asset.heightScale = 10.0f;
    asset.lodLevels = 4;
    if (!service.configure(asset, field, {}, error)) {
        return false;
    }

    hbn::terrain::TerrainSplatMap splat;
    splat.resolution = 9;
    splat.weights.assign(static_cast<std::size_t>(splat.resolution) * splat.resolution * 4, 0);
    for (std::size_t index = 0;
         index < static_cast<std::size_t>(splat.resolution) * splat.resolution; ++index) {
        splat.weights[index * 4 + layer] = 255;
    }
    return service.setSplatMap(std::move(splat), error);
}

hbn::terrain::TerrainChunkAtlasConfig makeAtlasConfig() {
    hbn::terrain::TerrainChunkAtlasConfig atlas;
    atlas.baseGuid.bytes[0] = 0x91;
    atlas.resolution = 32;
    hbn::terrain::TerrainAtlasLayerSource red;
    red.width = 1;
    red.height = 1;
    red.albedo = {240, 48, 24, 255};
    atlas.layers.push_back(std::move(red));
    hbn::terrain::TerrainAtlasLayerSource green;
    green.width = 1;
    green.height = 1;
    green.albedo = {40, 220, 72, 255};
    atlas.layers.push_back(std::move(green));
    return atlas;
}

void addCameraAndLight(hbg::render::RenderScene& scene) {
    hbg::render::Camera camera;
    camera.name = "terrain.camera";
    camera.world =
        hbg::inverse(hbg::lookAtRH(hbg::Vec3(50.0f, 30.0f, 110.0f), hbg::Vec3(50.0f, 5.0f, 50.0f),
                                   hbg::Vec3(0.0f, 1.0f, 0.0f)));
    camera.yfov = 0.9f;
    camera.aspect = static_cast<float>(kWidth) / static_cast<float>(kHeight);
    camera.nearClip = 0.1f;
    camera.farClip = 250.0f;
    camera.clearColor = hbg::Vec4(0.02f, 0.04f, 0.08f, 1.0f);
    scene.cameras.push_back(std::move(camera));

    hbg::render::Light light;
    light.name = "terrain.sun";
    light.type = hbg::render::LightType::Directional;
    light.color = hbg::Vec3(1.0f, 0.95f, 0.9f);
    light.intensity = 3.5f;
    light.castShadows = false;
    light.world =
        hbg::inverse(hbg::lookAtRH(hbg::Vec3(70.0f, 90.0f, 120.0f), hbg::Vec3(50.0f, 0.0f, 50.0f),
                                   hbg::Vec3(0.0f, 1.0f, 0.0f)));
    scene.lights.push_back(std::move(light));
    scene.recomputeBounds();
}

std::uint32_t readBigEndian32(const std::uint8_t* bytes) {
    return (static_cast<std::uint32_t>(bytes[0]) << 24U) |
           (static_cast<std::uint32_t>(bytes[1]) << 16U) |
           (static_cast<std::uint32_t>(bytes[2]) << 8U) | static_cast<std::uint32_t>(bytes[3]);
}

bool waitForScreenshot(const std::string& path) {
    const std::chrono::steady_clock::time_point deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(15);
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

bool checkTerrainPixel(const std::string& path, const bool expectGreen) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        std::fprintf(stderr, "terrain render smoke: screenshot missing\n");
        return false;
    }
    const std::streamsize size = file.tellg();
    file.seekg(0, std::ios::beg);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    if (size <= 0 || !file.read(reinterpret_cast<char*>(bytes.data()), size)) {
        std::fprintf(stderr, "terrain render smoke: screenshot read failed\n");
        return false;
    }

    bx::DefaultAllocator allocator;
    bx::Error parseError;
    bimg::ImageContainer* image =
        bimg::imageParse(&allocator, bytes.data(), static_cast<std::uint32_t>(bytes.size()),
                         bimg::TextureFormat::RGBA8, &parseError);
    if (image == nullptr || image->m_width < kWidth || image->m_height < kHeight) {
        std::fprintf(stderr, "terrain render smoke: screenshot decode failed\n");
        if (image != nullptr) {
            bimg::imageFree(image);
        }
        return false;
    }
    const auto* pixels = static_cast<const std::uint8_t*>(image->m_data);
    const std::size_t index =
        (static_cast<std::size_t>(kHeight / 2) * image->m_width + kWidth / 2) * 4;
    const int red = pixels[index + 0];
    const int green = pixels[index + 1];
    const int blue = pixels[index + 2];
    bimg::imageFree(image);
    std::printf("terrain render smoke: center=(%d,%d,%d)\n", red, green, blue);
    return expectGreen ? (green > 40 && green > red + 16 && green > blue + 16)
                       : (red > 40 && red > green + 16 && red > blue + 16);
}

} // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parseOptions(argc, argv, options)) {
        return 1;
    }

    hbg::log::init();

    hbg::WindowDesc windowDesc;
    windowDesc.width = kWidth;
    windowDesc.height = kHeight;
    windowDesc.title = "hobi_new terrain render smoke";
    windowDesc.resizable = false;

    hbg::Window window;
    if (!window.init(windowDesc) || window.nativeHandle() == nullptr) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain render smoke: window unavailable\n");
        return kDeviceUnavailable;
    }

    hbn::World world;
    hbn::asset::RenderAssetRegistry assets;
    if (assets.scene() == nullptr) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain render smoke: asset registry has no render scene\n");
        return kDeviceUnavailable;
    }
    std::string error;
    hbn::terrain::TerrainChunkRenderConfig config;
    config.lodDistances = {80.0f, 160.0f, 240.0f, 320.0f};
    config.hysteresis = 0.0f;
    config.maxActiveChunks = 1;
    config.maxMeshBuildsPerUpdate = 1;

    hbn::terrain::TerrainChunkRenderSystem terrain;
    if (!terrain.initializeAtlas(assets, makeAtlasConfig(), config, &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain render smoke: atlas init failed: %s\n", error.c_str());
        return 1;
    }
    hbn::terrain::TerrainService service;
    if (!buildTerrainService(service, 0, &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain render smoke: terrain setup failed: %s\n", error.c_str());
        return 1;
    }
    hbn::asset::AssetGuid baseGuid;
    baseGuid.bytes[0] = 0x92;
    if (!terrain.addChunk(world, {0, 0}, std::move(service), baseGuid, &error) ||
        !terrain.update(world, {50.0f, 0.0f, 50.0f}, &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain render smoke: chunk setup failed: %s\n", error.c_str());
        return 1;
    }
    world.endFrame();

    if (!hbn::render::updateLocalToWorld(world.registry(), &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain render smoke: transform update failed: %s\n", error.c_str());
        return 1;
    }
    hbn::scene::SceneResolveSystem resolve;
    if (!resolve.update(world, assets, &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain render smoke: scene resolve failed: %s\n", error.c_str());
        return 1;
    }
    world.endFrame();
    if (resolve.stats().resolved != 1) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain render smoke: terrain renderer was not resolved\n");
        return 1;
    }

    hbg::render::RenderScene* scene = assets.scene();
    if (scene == nullptr) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain render smoke: render scene unavailable\n");
        return 1;
    }
    addCameraAndLight(*scene);

    hbn::render::RenderDeviceConfig deviceConfig;
    deviceConfig.nativeWindow = window.nativeHandle();
    deviceConfig.width = kWidth;
    deviceConfig.height = kHeight;
    deviceConfig.backend = options.backend;
    deviceConfig.vsync = false;

    hbn::render::RenderDevice device;
    if (!device.initialize(deviceConfig, *scene, &error)) {
        const hbn::render::RenderInitStage stage = device.initializationStage();
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        if (stage == hbn::render::RenderInitStage::Device && !options.requireDevice) {
            std::fprintf(stderr, "terrain render smoke: device unavailable: %s\n", error.c_str());
            return kDeviceUnavailable;
        }
        std::fprintf(stderr, "terrain render smoke: device init failed: %s\n", error.c_str());
        return 1;
    }
    if (options.backend != hbn::render::RenderBackend::Auto &&
        device.backend() != options.backend) {
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain render smoke: backend mismatch\n");
        return 1;
    }
    device.setShadowsEnabled(false);

    hbn::render::EcsBridge bridge;
    if (!bridge.initializeWithResources(device.resources(), {}, &error)) {
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain render smoke: ECS bridge init failed: %s\n", error.c_str());
        return 1;
    }

    std::error_code removeError;
    hbn::render::RenderSubmitSystem submit(device, bridge);
    submit.setCameraCullingMask(0xffffffffU);

    const auto shutdownRuntime = [&]() noexcept {
        device.setDrawSource(nullptr);
        bridge.shutdown();
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
    };
    const auto runtimeFailure = [&](const std::string& message) {
        shutdownRuntime();
        std::fprintf(stderr, "terrain render smoke: %s\n", message.c_str());
        return 1;
    };
    const auto capture = [&](const std::string& path, const int startFrame) -> bool {
        std::filesystem::remove(path, removeError);
        for (int frame = 0; frame < options.frames; ++frame) {
            if (frame + 1 == options.frames && !device.requestScreenshot(path, &error)) {
                std::fprintf(stderr, "terrain render smoke: screenshot request failed: %s\n",
                             error.c_str());
                return false;
            }
            if (!submit.submit(world, *scene, kWidth, kHeight,
                               static_cast<float>(startFrame + frame) / 60.0f, &error)) {
                std::fprintf(stderr, "terrain render smoke: submit failed: %s\n", error.c_str());
                return false;
            }
            window.pollEvents();
        }
        return waitForScreenshot(path);
    };

    hbg::render::ForwardRenderer* renderer = device.forwardRenderer();
    if (renderer == nullptr) {
        return runtimeFailure("forward renderer unavailable");
    }

    if (!capture(options.screenshotPath, 0)) {
        return runtimeFailure("initial terrain frame was not captured");
    }
    if (!checkTerrainPixel(options.screenshotPath, false)) {
        return runtimeFailure("initial terrain atlas was not rendered");
    }
    const std::size_t meshReleasesBefore = renderer->materialSystem().stats().meshReleases;
    const std::size_t textureReleasesBefore = renderer->materialSystem().stats().textureReleases;
    const std::optional<hbn::asset::AssetGuid> materialBefore = terrain.material({0, 0});
    const std::size_t imageCountBefore = assets.imageCount();

    if (!terrain.removeChunk(world, {0, 0})) {
        return runtimeFailure("terrain chunk removal failed");
    }
    world.endFrame();
    if (!hbn::render::updateLocalToWorld(world.registry(), &error) ||
        !resolve.update(world, assets, &error)) {
        return runtimeFailure("terrain removal resolve failed: " + error);
    }
    world.endFrame();
    if (!assets.update(&error)) {
        return runtimeFailure("terrain mesh release failed: " + error);
    }

    hbn::terrain::TerrainService greenService;
    if (!buildTerrainService(greenService, 1, &error)) {
        return runtimeFailure("terrain reuse setup failed: " + error);
    }
    hbn::asset::AssetGuid reuseBaseGuid;
    reuseBaseGuid.bytes[0] = 0x93;
    if (!terrain.addChunk(world, {0, 0}, std::move(greenService), reuseBaseGuid, &error) ||
        !terrain.update(world, {50.0f, 0.0f, 50.0f}, &error)) {
        return runtimeFailure("terrain reuse failed: " + error);
    }
    world.endFrame();
    if (!hbn::render::updateLocalToWorld(world.registry(), &error) ||
        !resolve.update(world, assets, &error)) {
        return runtimeFailure("terrain reuse resolve failed: " + error);
    }
    world.endFrame();
    if (resolve.stats().resolved != 1) {
        return runtimeFailure("reused terrain renderer was not resolved");
    }
    const std::optional<hbn::asset::AssetGuid> materialAfter = terrain.material({0, 0});
    if (!materialBefore || !materialAfter || *materialBefore != *materialAfter ||
        assets.imageCount() != imageCountBefore) {
        return runtimeFailure("terrain atlas slot was not reused");
    }

    if (!capture(options.screenshotPath, options.frames)) {
        return runtimeFailure("reused terrain frame was not captured");
    }
    const hbn::render::RenderFrameStats& stats = device.lastFrameStats();
    const hbg::render::MaterialSystemStats& materialStats = renderer->materialSystem().stats();
    std::printf("terrain render smoke: backend=%s frames=%llu passCount=%u "
                "opaqueInstances=%llu ecsDrawSource=%d meshReleases=%llu/%llu "
                "textureReleases=%llu/%llu\n",
                device.backendName(), static_cast<unsigned long long>(stats.frameIndex),
                stats.passCount, static_cast<unsigned long long>(stats.opaqueInstances),
                stats.ecsDrawSource ? 1 : 0,
                static_cast<unsigned long long>(materialStats.meshReleases),
                static_cast<unsigned long long>(meshReleasesBefore),
                static_cast<unsigned long long>(materialStats.textureReleases),
                static_cast<unsigned long long>(textureReleasesBefore));
    bool statsOk =
        stats.frameIndex == static_cast<std::uint64_t>(options.frames) * 2 && stats.passCount > 0;
#if defined(HBN_HAS_HBG)
    statsOk = statsOk && stats.ecsDrawSource && stats.opaqueInstances == 1;
#endif
    statsOk = statsOk && materialStats.meshReleases > meshReleasesBefore &&
              materialStats.textureReleases > textureReleasesBefore;
    shutdownRuntime();
    if (!statsOk) {
        std::fprintf(stderr, "terrain render smoke: terrain was not submitted or assets were not "
                             "released\n");
        return 1;
    }
    return checkTerrainPixel(options.screenshotPath, true) ? 0 : 1;
}
