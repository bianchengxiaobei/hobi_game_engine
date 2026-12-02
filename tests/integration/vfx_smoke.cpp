#include <app/window.h>
#include <bimg/decode.h>
#include <bx/allocator.h>
#include <bx/error.h>
#include <core/log.h>
#include <core/math.h>
#include <hbn/asset/render_assets.hpp>
#include <hbn/render/render_device.hpp>
#include <hbn/render/render_submit.hpp>
#include <hbn/render/transform.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/render_sync.hpp>
#include <hbn/scene/scene_resolve.hpp>
#include <hbn/vfx/vfx.hpp>
#include <hbn/vfx/vfx_asset.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>
#include <render/scene/render_scene.h>
#if defined(HBN_HAS_HDRP) && !defined(HBN_HAS_HBG)
#include <render/passes/forward_renderer.h>
#endif

#if defined(HBN_HAS_HBG)
#include <hbn/components/render.hpp>
#include <hbn/render/ecs_bridge.hpp>
#endif
#if defined(HBN_HAS_HDRP) && !defined(HBN_HAS_HBG)
#include <hbn/render/world_transform.hpp>
#endif

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

constexpr std::uint16_t kWidth = 320;
constexpr std::uint16_t kHeight = 180;
constexpr int kFrames = 3;
constexpr int kDeviceUnavailable = 77;

struct Pixel {
    int red = 0;
    int green = 0;
    int blue = 0;
};

bool readParticlePixels(const std::string& path, Pixel& center, std::size_t& particlePixels) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        std::fprintf(stderr, "vfx smoke: screenshot missing\n");
        return false;
    }
    const std::streamsize size = file.tellg();
    file.seekg(0, std::ios::beg);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    if (size <= 0 || !file.read(reinterpret_cast<char*>(bytes.data()), size)) {
        std::fprintf(stderr, "vfx smoke: screenshot read failed\n");
        return false;
    }

    bx::DefaultAllocator allocator;
    bx::Error parseError;
    bimg::ImageContainer* image =
        bimg::imageParse(&allocator, bytes.data(), static_cast<std::uint32_t>(bytes.size()),
                         bimg::TextureFormat::RGBA8, &parseError);
    if (image == nullptr || image->m_width != kWidth || image->m_height != kHeight) {
        std::fprintf(stderr, "vfx smoke: screenshot decode failed\n");
        if (image != nullptr) {
            bimg::imageFree(image);
        }
        return false;
    }
    const auto* pixels = static_cast<const std::uint8_t*>(image->m_data);
    const std::size_t centerIndex =
        (static_cast<std::size_t>(image->m_height / 2) * image->m_width + image->m_width / 2) * 4u;
    center = Pixel{pixels[centerIndex + 0], pixels[centerIndex + 1], pixels[centerIndex + 2]};
    particlePixels = 0;
    for (std::size_t index = 0;
         index < static_cast<std::size_t>(image->m_width) * image->m_height * 4u; index += 4u) {
        const Pixel pixel{pixels[index + 0], pixels[index + 1], pixels[index + 2]};
        if (pixel.red > 90 && pixel.red > pixel.green + 20) {
            ++particlePixels;
        }
    }
    bimg::imageFree(image);
    std::printf("vfx smoke: center=(%d,%d,%d) particlePixels=%llu\n", center.red, center.green,
                center.blue, static_cast<unsigned long long>(particlePixels));
    return true;
}

bool isParticleColor(const Pixel& pixel, const bool gpuAsset) {
    if (gpuAsset) {
        return pixel.red > 100 && pixel.green > 30 && pixel.blue < 140 &&
               pixel.red > pixel.blue + 20;
    }
    return pixel.red > 90 && pixel.blue > 90 && pixel.green < pixel.red - 30;
}

} // namespace

int main(int argc, char** argv) {
    std::string screenshotPath = "hbn_vfx_smoke.png";
    std::string gpuAsset;
    std::string assetRoot;
    bool softOff = false;
    bool addOccluder = false;
    for (int index = 1; index < argc; ++index) {
        if (std::strncmp(argv[index], "--screenshot=", 13) == 0) {
            screenshotPath = argv[index] + 13;
        } else if (std::strncmp(argv[index], "--asset=", 8) == 0) {
            gpuAsset = argv[index] + 8;
        } else if (std::strncmp(argv[index], "--asset-root=", 13) == 0) {
            assetRoot = argv[index] + 13;
        } else if (std::strcmp(argv[index], "--soft-off") == 0) {
            softOff = true;
        } else if (std::strcmp(argv[index], "--occluder") == 0) {
            addOccluder = true;
        }
    }

    hbg::log::init();

    hbg::WindowDesc windowDesc;
    windowDesc.width = kWidth;
    windowDesc.height = kHeight;
    windowDesc.title = "hobi_new vfx smoke";
    windowDesc.resizable = false;

    hbg::Window window;
    if (!window.init(windowDesc) || window.nativeHandle() == nullptr) {
        hbg::log::shutdown();
        std::fprintf(stderr, "vfx smoke: window unavailable\n");
        return kDeviceUnavailable;
    }

    hbn::World world;
    hbn::asset::RenderAssetRegistry assets;
    hbg::render::RenderScene* scene = assets.scene();
    if (scene == nullptr) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "vfx smoke: render scene unavailable\n");
        return kDeviceUnavailable;
    }

    const entt::entity cameraEntity = world.registry().create();
    hbn::Camera camera;
    camera.yfov = 1.0f;
    camera.aspect = static_cast<float>(kWidth) / static_cast<float>(kHeight);
    camera.nearClip = 0.1f;
    camera.farClip = 20.0f;
    camera.clearColor = hbn::Vec4{0.02f, 0.02f, 0.08f, 1.0f};
    world.registry().emplace<hbn::Camera>(cameraEntity, camera);
    const hbn::Mat4 cameraWorld = hbg::inverse(hbg::lookAtRH(
        hbg::Vec3(0.0f, 0.0f, 3.0f), hbg::Vec3(0.0f, 0.0f, 0.0f), hbg::Vec3(0.0f, 1.0f, 0.0f)));
#if defined(HBN_HAS_HBG)
    hbn::components::LocalToWorld cameraTransform;
    cameraTransform.value = cameraWorld;
    world.registry().emplace<hbn::components::LocalToWorld>(cameraEntity, cameraTransform);
#else
    hbn::WorldTransform cameraTransform;
    cameraTransform.value = cameraWorld;
    world.registry().emplace<hbn::WorldTransform>(cameraEntity, cameraTransform);
#endif

    entt::entity emitterEntity = entt::null;
    hbn::render::RenderDevice* activeDevice = nullptr;
    hbn::LocalTransform emitterTransform;
    emitterTransform.position = hbn::Vec3{0.0f, 0.0f, 0.0f};
    hbn::vfx::VfxEmitter emitter;
    emitter.effect.name = "smoke";
    emitter.effect.emissionRate = 400.0f;
    emitter.effect.maxParticles = 32;
    emitter.effect.lifetime = 10.0f;
    emitter.effect.startSpeed = 0.0f;
    emitter.effect.gravity = hbn::Vec3{0.0f, 0.0f, 0.0f};
    emitter.effect.size = 0.8f;
    emitter.effect.seed = 11;
    emitter.effect.color = hbn::Vec4{0.95f, 0.10f, 0.85f, 1.0f};
    emitter.effect.softParticles = !softOff;
    emitter.assetPath = gpuAsset;
    hbn::vfx::VfxProperty tint;
    tint.name = "Tint";
    tint.kind = hbn::vfx::VfxPropertyKind::Color;
    tint.values = {1.0f, 0.35f, 0.15f, 1.0f};
    emitter.properties.push_back(tint);

    if (addOccluder) {
        hbn::asset::ProceduralMaterialDesc materialDesc;
        materialDesc.name = "vfx-soft-occluder";
        materialDesc.baseColor = hbn::Vec4{0.02f, 0.02f, 0.08f, 1.0f};
        materialDesc.unlit = true;
        materialDesc.doubleSided = true;
        hbn::asset::AssetGuid materialGuid;
        materialGuid.bytes[0] = 0x56;
        materialGuid.bytes[1] = 0x46;
        materialGuid.bytes[15] = 1;
        std::string assetError;
        if (!assets.addProceduralMaterial(materialGuid, materialDesc, &assetError)) {
            std::fprintf(stderr, "vfx smoke: occluder material failed (%s)\n", assetError.c_str());
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        const hbn::asset::ProceduralVertex vertices[] = {
            {{-2.0f, -2.0f, -0.05f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},
            {{2.0f, -2.0f, -0.05f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f}},
            {{2.0f, 2.0f, -0.05f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f}},
            {{-2.0f, 2.0f, -0.05f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f}},
        };
        const std::uint32_t indices[] = {0, 1, 2, 0, 2, 3};
        hbn::asset::ProceduralMeshDesc meshDesc;
        meshDesc.name = "vfx-soft-occluder";
        meshDesc.vertices = vertices;
        meshDesc.indices = indices;
        meshDesc.material = materialGuid;
        hbn::asset::AssetGuid meshGuid;
        meshGuid.bytes[0] = 0x56;
        meshGuid.bytes[1] = 0x46;
        meshGuid.bytes[15] = 2;
        if (!assets.addProceduralMesh(meshGuid, meshDesc, &assetError)) {
            std::fprintf(stderr, "vfx smoke: occluder mesh failed (%s)\n", assetError.c_str());
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        const entt::entity occluder = world.registry().create();
        world.registry().emplace<hbn::LocalTransform>(occluder, hbn::LocalTransform{});
        hbn::MeshRenderer occluderRenderer;
        occluderRenderer.mesh = meshGuid;
        occluderRenderer.castShadows = false;
        occluderRenderer.receiveShadows = false;
        world.registry().emplace<hbn::MeshRenderer>(occluder, occluderRenderer);
    }

    const auto createEmitter = [&]() {
        emitterEntity = world.registry().create();
        world.registry().emplace<hbn::LocalTransform>(emitterEntity, emitterTransform);
        world.registry().emplace<hbn::vfx::VfxEmitter>(emitterEntity, emitter);
    };
    if (gpuAsset.empty()) {
        createEmitter();
    }

    hbn::vfx::VfxSystem vfx;
    if (!assetRoot.empty()) {
        vfx.setAssetRoot(assetRoot);
    }
#if defined(HBN_HAS_HDRP) && !defined(HBN_HAS_HBG)
    std::string resolvedGpuAsset = vfx.resolveAssetPath(gpuAsset);
    if (!gpuAsset.empty()) {
        hbn::vfx::VfxEffectDesc loadedEffect;
        hbn::vfx::VfxEffectAssetMetadata metadata;
        std::string metadataError;
        if (hbn::vfx::loadVfxEffectAssetFile(resolvedGpuAsset, loadedEffect, metadata,
                                             &metadataError) &&
            !metadata.gpuAssetPath.empty()) {
            resolvedGpuAsset = vfx.resolveAssetPath(metadata.gpuAssetPath);
        }
    }
#endif
    hbn::scene::SceneResolveSystem resolve;
    hbn::scene::CameraSyncSystem cameraSync;

    const auto step = [&](const float deltaSeconds, std::string& error) {
        if (!vfx.update(world, assets, activeDevice, deltaSeconds, &error)) {
            return false;
        }
        world.endFrame();
        if (!hbn::render::updateLocalToWorld(world.registry(), &error)) {
            return false;
        }
        if (!resolve.update(world, assets, &error)) {
            return false;
        }
        world.endFrame();
        if (!cameraSync.update(world, *scene, &error)) {
            return false;
        }
        return true;
    };

    std::string error;
    if (!step(0.08f, error) || cameraSync.activeCamera() == nullptr) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "vfx smoke: initial scene build failed (%s)\n", error.c_str());
        return 1;
    }

    hbn::render::RenderDeviceConfig config;
    config.nativeWindow = window.nativeHandle();
    config.width = kWidth;
    config.height = kHeight;
    config.backend = hbn::render::RenderBackend::Direct3D11;
    config.vsync = false;

    hbn::render::RenderDevice device;
    if (!device.initialize(config, *scene, &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "vfx smoke: device unavailable (%s)\n", error.c_str());
        return kDeviceUnavailable;
    }

#if defined(HBN_HAS_HBG)
    hbn::render::EcsBridgeConfig bridgeConfig;
    bridgeConfig.maxEntitiesPerBatch = 64;
    bridgeConfig.allocatorBytes = 1u << 20;
    bridgeConfig.initialInstanceBytes = 16u << 10;
    bridgeConfig.maxInstanceBytes = 1u << 20;
    bridgeConfig.copyChunkBytes = 4u << 10;

    hbn::render::EcsBridge bridge;
    if (!bridge.initializeWithResources(device.resources(), bridgeConfig, &error)) {
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "vfx smoke: ECS bridge unavailable (%s)\n", error.c_str());
        return 1;
    }
    hbn::render::RenderSubmitSystem submit(device, bridge);
    submit.setCameraCullingMask(cameraSync.activeCamera()->cullingMask);
#endif

    activeDevice = &device;
    if (!gpuAsset.empty()) {
        createEmitter();
    }

    if (!step(0.08f, error)) {
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "vfx smoke: binding failed (%s)\n", error.c_str());
        return 1;
    }
    if (!gpuAsset.empty() && vfx.activeGpuInstances() == 0) {
        vfx.reset();
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "vfx smoke: GPU asset did not create a backend instance\n");
        return 1;
    }

#if defined(HBN_HAS_HDRP) && !defined(HBN_HAS_HBG)
    hbg::render::ForwardRenderer* renderer = device.forwardRenderer();
    if (renderer != nullptr && !gpuAsset.empty()) {
        const auto checkStatus = [&](const char* phase, bool expectAvailable, bool expectPaused,
                                     std::uint32_t expectInstances) {
            const auto status =
                renderer->vfxPlaybackStatus(std::filesystem::path(resolvedGpuAsset));
            if (status.available != expectAvailable || status.paused != expectPaused ||
                status.instances != expectInstances) {
                std::fprintf(
                    stderr, "vfx smoke: %s status mismatch (available=%d paused=%d instances=%u)\n",
                    phase, status.available ? 1 : 0, status.paused ? 1 : 0, status.instances);
                return false;
            }
            return true;
        };
        if (!checkStatus("spawn", true, false, 1)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        if (!vfx.reloadGpuAsset(device, gpuAsset, &error) || !step(0.02f, error) ||
            !checkStatus("reload", true, false, 1)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        if (!vfx.setPlayRate(world, emitterEntity, 0.5f) || !step(0.02f, error)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        const float playbackRate =
            renderer->vfxPlaybackStatus(std::filesystem::path(resolvedGpuAsset)).playRate;
        if (std::abs(playbackRate - 0.5f) > 1.0e-5f) {
            std::fprintf(stderr, "vfx smoke: play rate mismatch (%f)\n", playbackRate);
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        if (!vfx.setPlayRate(world, emitterEntity, 1.0f) || !step(0.02f, error)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        if (!vfx.setPlaying(world, emitterEntity, false) || !step(0.02f, error) ||
            !checkStatus("pause", true, true, 1)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        vfx.setPlaying(world, emitterEntity, true);
        vfx.restart(world, emitterEntity);
        if (!step(0.02f, error) || !checkStatus("restart", true, false, 1)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        vfx.step(world, emitterEntity);
        if (!step(0.02f, error) || !checkStatus("step", true, true, 1)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        vfx.restart(world, emitterEntity);
        if (!step(0.02f, error)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }

        const entt::entity second = world.registry().create();
        world.registry().emplace<hbn::LocalTransform>(second, emitterTransform);
        world.registry().emplace<hbn::vfx::VfxEmitter>(second, emitter);
        if (!step(0.02f, error) || !checkStatus("dynamic spawn", true, false, 2)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        world.registry().destroy(second);
        if (!step(0.02f, error) || !checkStatus("dynamic despawn", true, false, 1)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }

        const entt::entity missing = world.registry().create();
        world.registry().emplace<hbn::LocalTransform>(missing, emitterTransform);
        hbn::vfx::VfxEmitter fallback = emitter;
        fallback.assetPath = "missing-vfx-asset.vfxb";
        fallback.effect.name = "fallback";
        fallback.effect.emissionRate = 0.0f;
        fallback.effect.maxParticles = 0;
        world.registry().emplace<hbn::vfx::VfxEmitter>(missing, fallback);
        if (!step(0.02f, error) || vfx.activeEmitters() != 2 ||
            !checkStatus("missing asset fallback", true, false, 1)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        world.registry().destroy(missing);
        if (!step(0.02f, error) || vfx.activeEmitters() != 1) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
    }
#endif

#if defined(HBN_HAS_HBG)
    if (!gpuAsset.empty()) {
        const auto checkGpuInstances = [&](const char* phase, std::uint32_t expected) {
            if (vfx.activeGpuInstances() != expected) {
                std::fprintf(stderr, "vfx smoke: %s GPU instance mismatch (%u != %u)\n", phase,
                             vfx.activeGpuInstances(), expected);
                return false;
            }
            return true;
        };
        if (!checkGpuInstances("spawn", 1) || !vfx.reloadGpuAsset(device, gpuAsset, &error) ||
            !step(0.02f, error) || !checkGpuInstances("reload", 1)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        if (!vfx.setPlayRate(world, emitterEntity, 0.5f) || !step(0.02f, error) ||
            !vfx.setPlayRate(world, emitterEntity, 1.0f) || !step(0.02f, error) ||
            !checkGpuInstances("play rate", 1)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        if (!vfx.setPlaying(world, emitterEntity, false) || !step(0.02f, error) ||
            !checkGpuInstances("pause", 1)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        vfx.setPlaying(world, emitterEntity, true);
        vfx.restart(world, emitterEntity);
        if (!step(0.02f, error) || !checkGpuInstances("restart", 1)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        vfx.step(world, emitterEntity);
        if (!step(0.02f, error) || !checkGpuInstances("step", 1)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }

        const entt::entity second = world.registry().create();
        world.registry().emplace<hbn::LocalTransform>(second, emitterTransform);
        world.registry().emplace<hbn::vfx::VfxEmitter>(second, emitter);
        if (!step(0.02f, error) || !checkGpuInstances("dynamic spawn", 2)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        world.registry().destroy(second);
        if (!step(0.02f, error) || !checkGpuInstances("dynamic despawn", 1)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }

        const entt::entity missing = world.registry().create();
        world.registry().emplace<hbn::LocalTransform>(missing, emitterTransform);
        hbn::vfx::VfxEmitter fallback = emitter;
        fallback.assetPath = "missing-vfx-asset.vfxb";
        fallback.effect.name = "fallback";
        fallback.effect.emissionRate = 0.0f;
        fallback.effect.maxParticles = 0;
        world.registry().emplace<hbn::vfx::VfxEmitter>(missing, fallback);
        if (!step(0.02f, error) || vfx.activeEmitters() != 2 || !checkGpuInstances("fallback", 1)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        world.registry().destroy(missing);
        if (!step(0.02f, error) || vfx.activeEmitters() != 1 ||
            !checkGpuInstances("fallback removed", 1)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
    }
#endif

    std::error_code removeError;
    std::filesystem::remove(screenshotPath, removeError);

    for (int frame = 0; frame < kFrames; ++frame) {
        if (frame > 0 && !step(0.02f, error)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            std::fprintf(stderr, "vfx smoke: update failed (%s)\n", error.c_str());
            return 1;
        }
        if (frame + 1 == kFrames && !device.requestScreenshot(screenshotPath, &error)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            std::fprintf(stderr, "vfx smoke: screenshot request failed (%s)\n", error.c_str());
            return 1;
        }
#if defined(HBN_HAS_HBG)
        if (!submit.submit(world, *scene, kWidth, kHeight, static_cast<float>(frame) / 60.0f,
                           &error)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            std::fprintf(stderr, "vfx smoke: submit failed (%s)\n", error.c_str());
            return 1;
        }
#else
        if (!device.render(*scene, kWidth, kHeight, static_cast<float>(frame) / 60.0f, &error)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            std::fprintf(stderr, "vfx smoke: render failed (%s)\n", error.c_str());
            return 1;
        }
#endif
        window.pollEvents();
    }

    vfx.reset();
#if defined(HBN_HAS_HBG)
    device.setDrawSource(nullptr);
    bridge.shutdown();
#endif
    device.shutdown();
    window.shutdown();

    Pixel center;
    std::size_t particlePixels = 0;
    const bool decoded = readParticlePixels(screenshotPath, center, particlePixels);
    hbg::log::shutdown();
    if (!decoded) {
        return 1;
    }
    if (!isParticleColor(center, !gpuAsset.empty()) && particlePixels < 50) {
        std::fprintf(stderr, "vfx smoke: particle color missing from frame\n");
        return 1;
    }
    if (addOccluder && !softOff && center.green >= 100) {
        std::fprintf(stderr, "vfx smoke: soft-particle depth fade missing (center green=%d)\n",
                     center.green);
        return 1;
    }
    std::printf("vfx smoke: %s particles rendered\n", gpuAsset.empty() ? "portable" : "GPU");
    return 0;
}