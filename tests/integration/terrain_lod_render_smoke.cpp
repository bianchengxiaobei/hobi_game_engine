#include "app/window.h"
#include "screenshot_compare.hpp"

#include <bimg/decode.h>
#include <bx/allocator.h>
#include <bx/error.h>
#include <core/log.h>
#include <core/math.h>
#include <render/scene/render_scene.h>

#include <hbn/asset/render_assets.hpp>
#include <hbn/render/ecs_bridge.hpp>
#include <hbn/render/render_device.hpp>
#include <hbn/render/render_submit.hpp>
#include <hbn/render/transform.hpp>
#include <hbn/scene/scene_resolve.hpp>
#include <hbn/terrain/terrain_render_system.hpp>
#include <hbn/terrain/terrain_service.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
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
constexpr float kChunkSize = 100.0f;
constexpr float kSeamX = kChunkSize;

struct Options {
    hbn::render::RenderBackend backend = hbn::render::RenderBackend::Auto;
    int frames = kDefaultFrames;
    bool requireDevice = false;
    std::string screenshotPath = "hbn_terrain_lod_render_smoke.png";
    std::string goldenPath;
    hbn::test::GoldenCompareOptions goldenOptions;
};

struct Image {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> pixels;
};

struct ScreenPoint {
    float x = 0.0f;
    float y = 0.0f;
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
            if (options.screenshotPath.empty()) {
                std::fprintf(stderr, "--screenshot requires a path\n");
                return false;
            }
        } else if (std::strncmp(argv[index], "--golden=", 9) == 0) {
            options.goldenPath = argv[index] + 9;
            if (options.goldenPath.empty()) {
                std::fprintf(stderr, "--golden requires a path\n");
                return false;
            }
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[index]);
            return false;
        }
    }
    return true;
}

float globalHeight(const float x, const float z) {
    const float value = 0.5f + 0.16f * std::sin(x * 0.17f) + 0.12f * std::sin(z * 0.21f + 0.7f) +
                        0.08f * std::sin((x + z) * 0.33f);
    return std::clamp(value, 0.05f, 0.95f);
}

bool buildChunkService(hbn::terrain::TerrainService& service, const hbn::Vec3 origin,
                       const std::size_t layer, std::string* error) {
    hbn::terrain::TerrainHeightfield field;
    field.resolution = 9;
    field.heights.resize(81);
    for (std::uint32_t z = 0; z < field.resolution; ++z) {
        for (std::uint32_t x = 0; x < field.resolution; ++x) {
            const float globalX = origin.x + static_cast<float>(x) /
                                                 static_cast<float>(field.resolution - 1) *
                                                 kChunkSize;
            const float globalZ = origin.z + static_cast<float>(z) /
                                                 static_cast<float>(field.resolution - 1) *
                                                 kChunkSize;
            field.heights[static_cast<std::size_t>(z) * field.resolution + x] =
                globalHeight(globalX, globalZ);
        }
    }

    hbn::terrain::TerrainAsset asset;
    asset.chunkSize = kChunkSize;
    asset.resolution = 9;
    asset.heightScale = 20.0f;
    asset.lodLevels = 4;
    if (!service.configure(asset, field, origin, error)) {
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
    atlas.baseGuid.bytes[0] = 0xA1;
    atlas.resolution = 64;
    hbn::terrain::TerrainAtlasLayerSource red;
    red.width = 1;
    red.height = 1;
    red.albedo = {236, 72, 38, 255};
    atlas.layers.push_back(std::move(red));
    hbn::terrain::TerrainAtlasLayerSource green;
    green.width = 1;
    green.height = 1;
    green.albedo = {44, 214, 92, 255};
    atlas.layers.push_back(std::move(green));
    return atlas;
}

void addCameraAndLight(hbg::render::RenderScene& scene) {
    hbg::render::Camera camera;
    camera.name = "terrain.lod.camera";
    camera.projection = hbg::render::Camera::Projection::Perspective;
    camera.world =
        hbg::inverse(hbg::lookAtRH(hbg::Vec3(50.0f, 55.0f, 50.0f), hbg::Vec3(100.0f, 8.0f, 50.0f),
                                   hbg::Vec3(0.0f, 1.0f, 0.0f)));
    camera.yfov = 0.9f;
    camera.aspect = static_cast<float>(kWidth) / static_cast<float>(kHeight);
    camera.nearClip = 0.1f;
    camera.farClip = 500.0f;
    camera.clearColor = hbg::Vec4(1.0f, 0.0f, 1.0f, 1.0f);
    scene.cameras.push_back(std::move(camera));

    hbg::render::Light light;
    light.name = "terrain.lod.sun";
    light.type = hbg::render::LightType::Directional;
    light.color = hbg::Vec3(1.0f, 0.98f, 0.94f);
    light.intensity = 4.0f;
    light.castShadows = false;
    light.world =
        hbg::inverse(hbg::lookAtRH(hbg::Vec3(60.0f, 110.0f, 30.0f), hbg::Vec3(100.0f, 0.0f, 50.0f),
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

bool loadScreenshot(const std::string& path, Image& image, std::string* error) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        *error = "screenshot missing";
        return false;
    }
    const std::streamsize size = file.tellg();
    file.seekg(0, std::ios::beg);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    if (size <= 0 || !file.read(reinterpret_cast<char*>(bytes.data()), size)) {
        *error = "screenshot read failed";
        return false;
    }

    bx::DefaultAllocator allocator;
    bx::Error parseError;
    bimg::ImageContainer* decoded =
        bimg::imageParse(&allocator, bytes.data(), static_cast<std::uint32_t>(bytes.size()),
                         bimg::TextureFormat::RGBA8, &parseError);
    if (decoded == nullptr || decoded->m_width < kWidth || decoded->m_height < kHeight) {
        if (decoded != nullptr) {
            bimg::imageFree(decoded);
        }
        *error = "screenshot decode failed";
        return false;
    }
    image.width = decoded->m_width;
    image.height = decoded->m_height;
    image.pixels.assign(static_cast<const std::uint8_t*>(decoded->m_data),
                        static_cast<const std::uint8_t*>(decoded->m_data) +
                            static_cast<std::size_t>(image.width) * image.height * 4);
    bimg::imageFree(decoded);
    return true;
}

std::optional<ScreenPoint> projectPoint(const hbg::render::Camera& camera, const hbg::Vec3 point) {
    const hbg::Mat4 view = hbg::inverse(camera.world);
    const hbg::Vec3 viewPoint = hbg::transformPoint(view, point);
    if (viewPoint.z > -camera.nearClip || viewPoint.z < -camera.farClip) {
        return std::nullopt;
    }
    const float tanHalf = std::tan(camera.yfov * 0.5f);
    const float ndcX = viewPoint.x / (tanHalf * camera.aspect * -viewPoint.z);
    const float ndcY = viewPoint.y / (tanHalf * -viewPoint.z);
    if (std::abs(ndcX) > 0.96f || std::abs(ndcY) > 0.96f) {
        return std::nullopt;
    }
    return ScreenPoint{(ndcX * 0.5f + 0.5f) * static_cast<float>(kWidth),
                       (0.5f - ndcY * 0.5f) * static_cast<float>(kHeight)};
}

bool isBackground(const std::uint8_t* pixel) {
    return pixel[0] > 120 && pixel[2] > 120 && pixel[1] < 90;
}

std::size_t seamBackgroundHits(const Image& image, const hbg::render::Camera& camera,
                               std::size_t& sampleCount) {
    std::size_t hits = 0;
    sampleCount = 0;
    for (float z = 6.0f; z <= kChunkSize - 6.0f; z += 1.0f) {
        const float height = globalHeight(kSeamX, z) * 20.0f;
        const std::optional<ScreenPoint> point =
            projectPoint(camera, hbg::Vec3(kSeamX, height + 0.02f, z));
        if (!point.has_value()) {
            continue;
        }
        ++sampleCount;
        const int centerX = static_cast<int>(std::lround(point->x));
        const int centerY = static_cast<int>(std::lround(point->y));
        for (int offsetY = -2; offsetY <= 2; ++offsetY) {
            for (int offsetX = -2; offsetX <= 2; ++offsetX) {
                const int x = centerX + offsetX;
                const int y = centerY + offsetY;
                if (x < 0 || y < 0 || x >= static_cast<int>(image.width) ||
                    y >= static_cast<int>(image.height)) {
                    continue;
                }
                const std::size_t index =
                    (static_cast<std::size_t>(y) * image.width + static_cast<std::size_t>(x)) * 4;
                if (isBackground(&image.pixels[index])) {
                    ++hits;
                }
            }
        }
    }
    return hits;
}

bool validateFrame(const std::string& path, const hbg::render::Camera& camera,
                   std::size_t& backgroundHits, std::size_t& seamSamples, std::string* error) {
    Image image;
    if (!loadScreenshot(path, image, error)) {
        return false;
    }

    std::size_t redPixels = 0;
    std::size_t greenPixels = 0;
    for (std::size_t index = 0; index + 3 < image.pixels.size(); index += 4) {
        const std::uint8_t* pixel = &image.pixels[index];
        if (pixel[0] > 100 && pixel[0] > pixel[1] + 20 && pixel[0] > pixel[2] + 20) {
            ++redPixels;
        } else if (pixel[1] > 100 && pixel[1] > pixel[0] + 20 && pixel[1] > pixel[2] + 20) {
            ++greenPixels;
        }
    }
    backgroundHits = seamBackgroundHits(image, camera, seamSamples);
    std::printf("terrain lod smoke: redPixels=%llu greenPixels=%llu seamSamples=%llu "
                "backgroundHits=%llu\n",
                static_cast<unsigned long long>(redPixels),
                static_cast<unsigned long long>(greenPixels),
                static_cast<unsigned long long>(seamSamples),
                static_cast<unsigned long long>(backgroundHits));
    if (redPixels < 200 || greenPixels < 200) {
        *error = "both terrain chunks were not rendered";
        return false;
    }
    if (seamSamples < 10) {
        *error = "terrain seam was not visible";
        return false;
    }
    if (backgroundHits != 0) {
        *error = "terrain lod seam exposed the clear color";
        return false;
    }
    return true;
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
    windowDesc.title = "hobi_new terrain lod render smoke";
    windowDesc.resizable = false;

    hbg::Window window;
    if (!window.init(windowDesc) || window.nativeHandle() == nullptr) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain lod smoke: window unavailable\n");
        return kDeviceUnavailable;
    }

    hbn::World world;
    hbn::asset::RenderAssetRegistry assets;
    if (assets.scene() == nullptr) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain lod smoke: asset registry has no render scene\n");
        return kDeviceUnavailable;
    }

    std::string error;
    hbn::terrain::TerrainChunkRenderConfig config;
    config.lodDistances = {70.0f, 140.0f, 240.0f, 360.0f};
    config.hysteresis = 0.0f;
    config.maxActiveChunks = 2;
    config.maxMeshBuildsPerUpdate = 2;

    hbn::terrain::TerrainChunkRenderSystem terrain;
    if (!terrain.initializeAtlas(assets, makeAtlasConfig(), config, &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain lod smoke: atlas init failed: %s\n", error.c_str());
        return 1;
    }

    hbn::terrain::TerrainService leftService;
    hbn::terrain::TerrainService rightService;
    if (!buildChunkService(leftService, hbg::Vec3(0.0f, 0.0f, 0.0f), 0, &error) ||
        !buildChunkService(rightService, hbg::Vec3(kChunkSize, 0.0f, 0.0f), 1, &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain lod smoke: terrain setup failed: %s\n", error.c_str());
        return 1;
    }

    hbn::asset::AssetGuid leftGuid;
    leftGuid.bytes[0] = 0xB1;
    hbn::asset::AssetGuid rightGuid;
    rightGuid.bytes[0] = 0xB2;
    if (!terrain.addChunk(world, {0, 0}, std::move(leftService), leftGuid, &error) ||
        !terrain.addChunk(world, {1, 0}, std::move(rightService), rightGuid, &error) ||
        !terrain.update(world, hbg::Vec3(50.0f, 0.0f, 50.0f), &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain lod smoke: chunk setup failed: %s\n", error.c_str());
        return 1;
    }
    world.endFrame();

    if (!hbn::render::updateLocalToWorld(world.registry(), &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain lod smoke: transform update failed: %s\n", error.c_str());
        return 1;
    }
    hbn::scene::SceneResolveSystem resolve;
    if (!resolve.update(world, assets, &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain lod smoke: scene resolve failed: %s\n", error.c_str());
        return 1;
    }
    world.endFrame();
    if (resolve.stats().resolved != 2) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain lod smoke: terrain renderers were not resolved\n");
        return 1;
    }
    const std::optional<std::uint32_t> initialLeftLod = terrain.activeLod({0, 0});
    const std::optional<std::uint32_t> initialRightLod = terrain.activeLod({1, 0});
    if (!initialLeftLod.has_value() || !initialRightLod.has_value() || *initialLeftLod != 0 ||
        *initialRightLod != 1) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain lod smoke: expected mixed initial LOD selection\n");
        return 1;
    }

    hbg::render::RenderScene* scene = assets.scene();
    addCameraAndLight(*scene);
    const hbg::render::Camera& camera = scene->cameras.front();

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
            std::fprintf(stderr, "terrain lod smoke: device unavailable: %s\n", error.c_str());
            return kDeviceUnavailable;
        }
        std::fprintf(stderr, "terrain lod smoke: device init failed: %s\n", error.c_str());
        return 1;
    }
    if (options.backend != hbn::render::RenderBackend::Auto &&
        device.backend() != options.backend) {
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain lod smoke: backend mismatch\n");
        return 1;
    }
    device.setShadowsEnabled(false);

    hbn::render::EcsBridge bridge;
    if (!bridge.initializeWithResources(device.resources(), {}, &error)) {
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain lod smoke: ECS bridge init failed: %s\n", error.c_str());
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
        std::fprintf(stderr, "terrain lod smoke: %s\n", message.c_str());
        return 1;
    };
    const auto capture = [&](const std::string& path, const int startFrame) -> bool {
        std::filesystem::remove(path, removeError);
        for (int frame = 0; frame < options.frames; ++frame) {
            if (frame + 1 == options.frames && !device.requestScreenshot(path, &error)) {
                std::fprintf(stderr, "terrain lod smoke: screenshot request failed: %s\n",
                             error.c_str());
                return false;
            }
            if (!submit.submit(world, *scene, kWidth, kHeight,
                               static_cast<float>(startFrame + frame) / 60.0f, &error)) {
                std::fprintf(stderr, "terrain lod smoke: submit failed: %s\n", error.c_str());
                return false;
            }
            window.pollEvents();
        }
        return waitForScreenshot(path);
    };

    const std::string firstPath = options.screenshotPath + ".first.png";
    if (!capture(firstPath, 0)) {
        return runtimeFailure("initial mixed-lod frame was not captured");
    }
    std::size_t backgroundHits = 0;
    std::size_t seamSamples = 0;
    if (!validateFrame(firstPath, camera, backgroundHits, seamSamples, &error)) {
        return runtimeFailure(error);
    }

    if (!terrain.update(world, hbg::Vec3(150.0f, 0.0f, 50.0f), &error)) {
        return runtimeFailure("terrain lod switch failed: " + error);
    }
    world.endFrame();
    if (!hbn::render::updateLocalToWorld(world.registry(), &error) ||
        !resolve.update(world, assets, &error)) {
        return runtimeFailure("terrain lod switch resolve failed: " + error);
    }
    world.endFrame();
    const std::optional<std::uint32_t> switchedLeftLod = terrain.activeLod({0, 0});
    const std::optional<std::uint32_t> switchedRightLod = terrain.activeLod({1, 0});
    if (!switchedLeftLod.has_value() || !switchedRightLod.has_value() || *switchedLeftLod != 1 ||
        *switchedRightLod != 0) {
        return runtimeFailure("terrain LODs did not switch");
    }

    if (!capture(options.screenshotPath, options.frames)) {
        return runtimeFailure("switched-lod frame was not captured");
    }
    if (!validateFrame(options.screenshotPath, camera, backgroundHits, seamSamples, &error)) {
        return runtimeFailure(error);
    }

    if (!options.goldenPath.empty()) {
        hbn::test::GoldenCompareResult compareResult;
        if (!hbn::test::compareGoldenScreenshot(options.screenshotPath, options.goldenPath,
                                                options.goldenOptions, &compareResult, &error)) {
            return runtimeFailure(error);
        }
        std::printf("terrain lod smoke: golden=%s diffPixels=%llu/%llu maxChannelDelta=%d\n",
                    options.goldenPath.c_str(),
                    static_cast<unsigned long long>(compareResult.diffPixels),
                    static_cast<unsigned long long>(compareResult.totalPixels),
                    compareResult.maxChannelDelta);
    }

    const hbn::render::RenderFrameStats& stats = device.lastFrameStats();
    std::printf("terrain lod smoke: backend=%s frames=%llu passCount=%u opaqueInstances=%llu "
                "ecsDrawSource=%d\n",
                device.backendName(), static_cast<unsigned long long>(stats.frameIndex),
                stats.passCount, static_cast<unsigned long long>(stats.opaqueInstances),
                stats.ecsDrawSource ? 1 : 0);
    bool statsOk =
        stats.frameIndex == static_cast<std::uint64_t>(options.frames) * 2 && stats.passCount > 0;
#if defined(HBN_HAS_HBG)
    statsOk = statsOk && stats.ecsDrawSource && stats.opaqueInstances == 2;
#endif
    shutdownRuntime();
    if (!statsOk) {
        std::fprintf(stderr, "terrain lod smoke: terrain was not submitted\n");
        return 1;
    }
    return 0;
}
