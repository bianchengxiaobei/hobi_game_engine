#include "app/window.h"
#include "screenshot_compare.hpp"

#include <bimg/decode.h>
#include <bx/allocator.h>
#include <bx/error.h>
#include <core/log.h>
#include <core/math.h>
#include <render/scene/render_scene.h>

#include <hbn/asset/render_assets.hpp>
#include <hbn/physics/physics.hpp>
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
#include <array>
#include <chrono>
#include <cmath>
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
constexpr float kChunkSize = 100.0f;
constexpr int kSimulationFrames = 180;

struct Options {
    hbn::render::RenderBackend backend = hbn::render::RenderBackend::Auto;
    int frames = kDefaultFrames;
    bool requireDevice = false;
    std::string screenshotPath = "hbn_terrain_character_render_smoke.png";
    std::string goldenPath;
    hbn::test::GoldenCompareOptions goldenOptions;
};

struct Image {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> pixels;
};

struct PixelCounts {
    std::size_t terrain = 0;
    std::size_t character = 0;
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

float terrainHeight(const float x, const float z) {
    const float value = 0.5f + 0.12f * std::sin(x * 0.08f) + 0.08f * std::sin(z * 0.13f + 0.4f);
    return std::clamp(value, 0.1f, 0.9f);
}

bool buildTerrainService(hbn::terrain::TerrainService& service, std::string* error) {
    hbn::terrain::TerrainHeightfield field;
    field.resolution = 9;
    field.heights.resize(81);
    for (std::uint32_t z = 0; z < field.resolution; ++z) {
        for (std::uint32_t x = 0; x < field.resolution; ++x) {
            const float worldX =
                static_cast<float>(x) / static_cast<float>(field.resolution - 1) * kChunkSize;
            const float worldZ =
                static_cast<float>(z) / static_cast<float>(field.resolution - 1) * kChunkSize;
            field.heights[static_cast<std::size_t>(z) * field.resolution + x] =
                terrainHeight(worldX, worldZ);
        }
    }

    hbn::terrain::TerrainAsset asset;
    asset.chunkSize = kChunkSize;
    asset.resolution = 9;
    asset.heightScale = 10.0f;
    asset.lodLevels = 4;
    if (!service.configure(asset, field, hbg::Vec3(0.0f, 0.0f, 0.0f), error)) {
        return false;
    }

    hbn::terrain::TerrainSplatMap splat;
    splat.resolution = 9;
    splat.weights.assign(static_cast<std::size_t>(splat.resolution) * splat.resolution * 4, 0);
    for (std::size_t index = 0;
         index < static_cast<std::size_t>(splat.resolution) * splat.resolution; ++index) {
        splat.weights[index * 4] = 255;
    }
    return service.setSplatMap(std::move(splat), error);
}

hbn::terrain::TerrainChunkAtlasConfig makeAtlasConfig() {
    hbn::terrain::TerrainChunkAtlasConfig atlas;
    atlas.baseGuid.bytes[0] = 0xC1;
    atlas.resolution = 64;
    hbn::terrain::TerrainAtlasLayerSource grass;
    grass.width = 1;
    grass.height = 1;
    grass.albedo = {50, 200, 80, 255};
    atlas.layers.push_back(std::move(grass));
    return atlas;
}

bool registerCharacterAssets(hbn::asset::RenderAssetRegistry& assets,
                             hbn::asset::AssetGuid& meshGuid, hbn::asset::AssetGuid& materialGuid,
                             std::string* error) {
    materialGuid.bytes[0] = 0xD1;
    hbn::asset::ProceduralMaterialDesc material;
    material.name = "terrain.character.material";
    material.baseColor = {1.0f, 0.38f, 0.08f, 1.0f};
    material.unlit = true;
    material.doubleSided = true;
    if (!assets.addProceduralMaterial(materialGuid, material, error)) {
        return false;
    }

    constexpr float halfWidth = 0.5f;
    constexpr float charHeight = 2.0f;
    const std::array<hbn::asset::ProceduralVertex, 8> vertices = {{
        {{-halfWidth, 0.0f, -halfWidth}, {0.0f, 0.0f, -1.0f}, {0.0f, 0.0f}},
        {{halfWidth, 0.0f, -halfWidth}, {0.0f, 0.0f, -1.0f}, {1.0f, 0.0f}},
        {{halfWidth, charHeight, -halfWidth}, {0.0f, 0.0f, -1.0f}, {1.0f, 1.0f}},
        {{-halfWidth, charHeight, -halfWidth}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f}},
        {{-halfWidth, 0.0f, halfWidth}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},
        {{halfWidth, 0.0f, halfWidth}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f}},
        {{halfWidth, charHeight, halfWidth}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f}},
        {{-halfWidth, charHeight, halfWidth}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f}},
    }};
    const std::array<std::uint32_t, 36> indices = {
        0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7, 0, 4, 7, 0, 7, 3,
        1, 2, 6, 1, 6, 5, 0, 1, 5, 0, 5, 4, 3, 7, 6, 3, 6, 2,
    };
    meshGuid.bytes[0] = 0xD2;
    hbn::asset::ProceduralMeshDesc mesh;
    mesh.name = "terrain.character.mesh";
    mesh.vertices = vertices;
    mesh.indices = indices;
    mesh.material = materialGuid;
    return assets.addProceduralMesh(meshGuid, mesh, error);
}

void addCameraAndLight(hbg::render::RenderScene& scene) {
    hbg::render::Camera camera;
    camera.name = "terrain.character.camera";
    camera.world =
        hbg::inverse(hbg::lookAtRH(hbg::Vec3(40.0f, 13.0f, 70.0f), hbg::Vec3(40.0f, 6.0f, 50.0f),
                                   hbg::Vec3(0.0f, 1.0f, 0.0f)));
    camera.yfov = 0.9f;
    camera.aspect = static_cast<float>(kWidth) / static_cast<float>(kHeight);
    camera.nearClip = 0.1f;
    camera.farClip = 500.0f;
    camera.clearColor = hbg::Vec4(0.02f, 0.04f, 0.08f, 1.0f);
    scene.cameras.push_back(std::move(camera));

    hbg::render::Light light;
    light.name = "terrain.character.sun";
    light.type = hbg::render::LightType::Directional;
    light.color = hbg::Vec3(1.0f, 0.97f, 0.92f);
    light.intensity = 3.5f;
    light.castShadows = false;
    light.world =
        hbg::inverse(hbg::lookAtRH(hbg::Vec3(70.0f, 80.0f, 30.0f), hbg::Vec3(40.0f, 0.0f, 50.0f),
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

PixelCounts countPixels(const Image& image) {
    PixelCounts counts;
    for (std::size_t index = 0; index + 3 < image.pixels.size(); index += 4) {
        const std::uint8_t* pixel = &image.pixels[index];
        if (pixel[1] > 80 && pixel[1] > pixel[0] + 20 && pixel[1] > pixel[2] + 20) {
            ++counts.terrain;
        } else if (pixel[0] > 60 && pixel[0] > pixel[1] && pixel[1] > pixel[2]) {
            ++counts.character;
        }
    }
    return counts;
}

bool validateScreenshot(const std::string& path, PixelCounts& counts, std::string* error) {
    Image image;
    if (!loadScreenshot(path, image, error)) {
        return false;
    }
    counts = countPixels(image);
    std::printf("terrain character smoke: terrainPixels=%llu characterPixels=%llu\n",
                static_cast<unsigned long long>(counts.terrain),
                static_cast<unsigned long long>(counts.character));
    if (counts.terrain < 500) {
        *error = "terrain was not rendered";
        return false;
    }
    if (counts.character < 20) {
        *error = "character was not rendered";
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
    windowDesc.title = "hobi_new terrain character render smoke";
    windowDesc.resizable = false;

    hbg::Window window;
    if (!window.init(windowDesc) || window.nativeHandle() == nullptr) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain character smoke: window unavailable\n");
        return kDeviceUnavailable;
    }

    hbn::World world;
    hbn::asset::RenderAssetRegistry assets;
    if (assets.scene() == nullptr) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain character smoke: asset registry has no render scene\n");
        return kDeviceUnavailable;
    }

    std::string error;
    hbn::terrain::TerrainChunkRenderConfig config;
    config.maxActiveChunks = 1;
    config.maxMeshBuildsPerUpdate = 1;
    hbn::terrain::TerrainChunkRenderSystem terrain;
    if (!terrain.initializeAtlas(assets, makeAtlasConfig(), config, &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain character smoke: atlas init failed: %s\n", error.c_str());
        return 1;
    }

    hbn::terrain::TerrainService service;
    if (!buildTerrainService(service, &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain character smoke: terrain setup failed: %s\n", error.c_str());
        return 1;
    }
    hbn::asset::AssetGuid terrainGuid;
    terrainGuid.bytes[0] = 0xC2;
    if (!terrain.addChunk(world, {0, 0}, std::move(service), terrainGuid, &error) ||
        !terrain.update(world, hbg::Vec3(50.0f, 0.0f, 50.0f), &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain character smoke: chunk setup failed: %s\n", error.c_str());
        return 1;
    }
    world.endFrame();

    hbn::asset::AssetGuid characterMesh;
    hbn::asset::AssetGuid characterMaterial;
    if (!registerCharacterAssets(assets, characterMesh, characterMaterial, &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain character smoke: character assets failed: %s\n",
                     error.c_str());
        return 1;
    }

    const hbg::Vec3 spawn{35.0f, terrainHeight(35.0f, 50.0f) * 10.0f + 3.0f, 50.0f};
    const hbn::PersistentId character = world.commands().create(
        {}, [&world, characterMesh, characterMaterial, spawn](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = spawn;
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::CharacterController controller;
            controller.radius = 0.5f;
            controller.height = 2.0f;
            controller.velocity = {1.5f, 0.0f, 0.0f};
            world.registry().emplace<hbn::CharacterController>(entity, controller);
            hbn::MeshRenderer renderer;
            renderer.mesh = characterMesh;
            renderer.materials = {characterMaterial};
            renderer.castShadows = false;
            renderer.receiveShadows = true;
            world.registry().emplace<hbn::MeshRenderer>(entity, renderer);
        });
    world.endFrame();
    if (!character.valid()) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain character smoke: character entity failed\n");
        return 1;
    }

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig physicsConfig;
    physicsConfig.workerThreads = 1;
    if (!physics.initialize(physicsConfig, &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain character smoke: physics init failed: %s\n", error.c_str());
        return 1;
    }
    for (int frame = 0; frame < kSimulationFrames; ++frame) {
        if (!physics.step(world, 1.0f / 60.0f, &error)) {
            physics.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            std::fprintf(stderr, "terrain character smoke: physics step failed: %s\n",
                         error.c_str());
            return 1;
        }
    }

    hbn::physics::CharacterState state;
    if (!physics.characterState(character, state)) {
        physics.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain character smoke: character state unavailable\n");
        return 1;
    }
    const float groundHeight = terrainHeight(state.position.x, state.position.z) * 10.0f;
    std::printf("terrain character smoke: position=(%.2f,%.2f,%.2f) ground=%.2f grounded=%d\n",
                state.position.x, state.position.y, state.position.z, groundHeight,
                state.grounded ? 1 : 0);
    const bool physicsOk = state.grounded && state.position.x > spawn.x + 2.0f &&
                           std::abs(state.position.y - groundHeight) < 2.0f &&
                           physics.stats().staticBodies == 1 && physics.stats().characters == 1;
    physics.shutdown();
    if (!physicsOk) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain character smoke: character did not walk on terrain\n");
        return 1;
    }

    if (!hbn::render::updateLocalToWorld(world.registry(), &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain character smoke: transform update failed: %s\n",
                     error.c_str());
        return 1;
    }
    hbn::scene::SceneResolveSystem resolve;
    if (!resolve.update(world, assets, &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain character smoke: scene resolve failed: %s\n", error.c_str());
        return 1;
    }
    world.endFrame();
    if (resolve.stats().resolved != 2) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain character smoke: terrain and character were not resolved\n");
        return 1;
    }

    hbg::render::RenderScene* scene = assets.scene();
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
            std::fprintf(stderr, "terrain character smoke: device unavailable: %s\n",
                         error.c_str());
            return kDeviceUnavailable;
        }
        std::fprintf(stderr, "terrain character smoke: device init failed: %s\n", error.c_str());
        return 1;
    }
    if (options.backend != hbn::render::RenderBackend::Auto &&
        device.backend() != options.backend) {
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain character smoke: backend mismatch\n");
        return 1;
    }
    device.setShadowsEnabled(false);

    hbn::render::EcsBridge bridge;
    if (!bridge.initializeWithResources(device.resources(), {}, &error)) {
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "terrain character smoke: ECS bridge init failed: %s\n",
                     error.c_str());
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
        std::fprintf(stderr, "terrain character smoke: %s\n", message.c_str());
        return 1;
    };

    std::filesystem::remove(options.screenshotPath, removeError);
    for (int frame = 0; frame < options.frames; ++frame) {
        if (frame + 1 == options.frames &&
            !device.requestScreenshot(options.screenshotPath, &error)) {
            return runtimeFailure("screenshot request failed: " + error);
        }
        if (!submit.submit(world, *scene, kWidth, kHeight, static_cast<float>(frame) / 60.0f,
                           &error)) {
            return runtimeFailure("submit failed: " + error);
        }
        window.pollEvents();
    }
    if (!waitForScreenshot(options.screenshotPath)) {
        return runtimeFailure("screenshot was not captured");
    }

    PixelCounts counts;
    if (!validateScreenshot(options.screenshotPath, counts, &error)) {
        return runtimeFailure(error);
    }
    if (!options.goldenPath.empty()) {
        hbn::test::GoldenCompareResult compareResult;
        if (!hbn::test::compareGoldenScreenshot(options.screenshotPath, options.goldenPath,
                                                options.goldenOptions, &compareResult, &error)) {
            return runtimeFailure(error);
        }
        std::printf("terrain character smoke: golden=%s diffPixels=%llu/%llu maxChannelDelta=%d\n",
                    options.goldenPath.c_str(),
                    static_cast<unsigned long long>(compareResult.diffPixels),
                    static_cast<unsigned long long>(compareResult.totalPixels),
                    compareResult.maxChannelDelta);
    }

    const hbn::render::RenderFrameStats& stats = device.lastFrameStats();
    std::printf("terrain character smoke: backend=%s frames=%llu passCount=%u "
                "opaqueInstances=%llu ecsDrawSource=%d\n",
                device.backendName(), static_cast<unsigned long long>(stats.frameIndex),
                stats.passCount, static_cast<unsigned long long>(stats.opaqueInstances),
                stats.ecsDrawSource ? 1 : 0);
    bool statsOk =
        stats.frameIndex == static_cast<std::uint64_t>(options.frames) && stats.passCount > 0;
#if defined(HBN_HAS_HBG)
    statsOk = statsOk && stats.ecsDrawSource && stats.opaqueInstances == 2;
#endif
    shutdownRuntime();
    if (!statsOk) {
        std::fprintf(stderr, "terrain character smoke: scene was not submitted\n");
        return 1;
    }
    return 0;
}
