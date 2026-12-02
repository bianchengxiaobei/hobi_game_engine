#include "example_assets.hpp"

#include <hbn/audio/audio.hpp>
#include <hbn/render/render_device.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/script_csharp/script_service.hpp>
#include <hbn/script_csharp/script_system.hpp>
#include <hbn/ui/ui_service.hpp>
#include <hbn/world/world.hpp>

#include "app/window.h"

#include <asset/material.h>
#include <asset/mesh.h>
#include <core/log.h>
#include <render/scene/light.h>
#include <render/scene/render_scene.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#ifndef HBN_EXAMPLE_ASSETS_ROOT
#define HBN_EXAMPLE_ASSETS_ROOT ""
#endif
#ifndef HBN_EXAMPLE_PACKAGE
#define HBN_EXAMPLE_PACKAGE "hello_cube"
#endif
#ifndef HBN_EXAMPLE_SCRIPT_ASSEMBLY
#define HBN_EXAMPLE_SCRIPT_ASSEMBLY ""
#endif
#ifndef HBN_EXAMPLE_SCRIPT_RUNTIME_CONFIG
#define HBN_EXAMPLE_SCRIPT_RUNTIME_CONFIG ""
#endif
#ifndef HBN_EXAMPLE_SCRIPT_BOOTSTRAP
#define HBN_EXAMPLE_SCRIPT_BOOTSTRAP ""
#endif

namespace {

constexpr int kDeviceUnavailable = 77;

int parseFrames(const char* value) {
    const int frames = std::atoi(value);
    return frames > 0 ? frames : 3;
}

std::vector<std::byte> readBytes(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return {};
    }
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    if (size <= 0) {
        return {};
    }
    file.seekg(0, std::ios::beg);
    std::vector<char> chars(static_cast<std::size_t>(size));
    file.read(chars.data(), size);
    std::vector<std::byte> bytes(chars.size());
    std::transform(chars.begin(), chars.end(), bytes.begin(),
                   [](const char value) { return static_cast<std::byte>(value); });
    return bytes;
}

hbg::asset::Mesh makeCubeMesh() {
    hbg::asset::Mesh mesh;
    mesh.name = "hello-cube";
    mesh.vertices.resize(8);
    mesh.vertices[0].position = hbg::Vec3(-0.5f, -0.5f, -0.5f);
    mesh.vertices[1].position = hbg::Vec3(0.5f, -0.5f, -0.5f);
    mesh.vertices[2].position = hbg::Vec3(0.5f, 0.5f, -0.5f);
    mesh.vertices[3].position = hbg::Vec3(-0.5f, 0.5f, -0.5f);
    mesh.vertices[4].position = hbg::Vec3(-0.5f, -0.5f, 0.5f);
    mesh.vertices[5].position = hbg::Vec3(0.5f, -0.5f, 0.5f);
    mesh.vertices[6].position = hbg::Vec3(0.5f, 0.5f, 0.5f);
    mesh.vertices[7].position = hbg::Vec3(-0.5f, 0.5f, 0.5f);
    for (hbg::asset::MeshVertex& vertex : mesh.vertices) {
        vertex.normal = hbg::normalize(vertex.position);
        vertex.tangent = hbg::Vec4(1.0f, 0.0f, 0.0f, 1.0f);
        vertex.texcoord0 = hbg::Vec2(vertex.position.x + 0.5f, vertex.position.y + 0.5f);
    }
    mesh.indices = {0, 1, 2, 0, 2, 3, 4, 6, 5, 4, 7, 6, 0, 4, 5, 0, 5, 1,
                    3, 2, 6, 3, 6, 7, 0, 3, 7, 0, 7, 4, 1, 5, 6, 1, 6, 2};
    mesh.hasNormals = true;
    mesh.hasTangents = true;
    mesh.hasUv0 = true;
    mesh.bounds.min = hbg::Vec3(-0.5f, -0.5f, -0.5f);
    mesh.bounds.max = hbg::Vec3(0.5f, 0.5f, 0.5f);
    hbg::asset::SubMesh submesh;
    submesh.indexCount = static_cast<std::uint32_t>(mesh.indices.size());
    submesh.bounds = mesh.bounds;
    mesh.submeshes.push_back(submesh);
    return mesh;
}

hbg::asset::Mesh makeGroundMesh() {
    hbg::asset::Mesh mesh;
    mesh.name = "hello-ground";
    mesh.vertices.resize(4);
    mesh.vertices[0].position = hbg::Vec3(-0.5f, 0.0f, -0.5f);
    mesh.vertices[1].position = hbg::Vec3(0.5f, 0.0f, -0.5f);
    mesh.vertices[2].position = hbg::Vec3(0.5f, 0.0f, 0.5f);
    mesh.vertices[3].position = hbg::Vec3(-0.5f, 0.0f, 0.5f);
    for (hbg::asset::MeshVertex& vertex : mesh.vertices) {
        vertex.normal = hbg::Vec3(0.0f, 1.0f, 0.0f);
        vertex.tangent = hbg::Vec4(1.0f, 0.0f, 0.0f, 1.0f);
        vertex.texcoord0 = hbg::Vec2(vertex.position.x + 0.5f, vertex.position.z + 0.5f);
    }
    mesh.indices = {0, 2, 1, 0, 3, 2};
    mesh.hasNormals = true;
    mesh.hasTangents = true;
    mesh.hasUv0 = true;
    mesh.bounds.min = hbg::Vec3(-0.5f, 0.0f, -0.5f);
    mesh.bounds.max = hbg::Vec3(0.5f, 0.0f, 0.5f);
    hbg::asset::SubMesh submesh;
    submesh.indexCount = static_cast<std::uint32_t>(mesh.indices.size());
    submesh.bounds = mesh.bounds;
    mesh.submeshes.push_back(submesh);
    return mesh;
}

hbn::Quat rotationY(const float angle) {
    hbn::Quat rotation;
    rotation.y = std::sin(angle * 0.5f);
    rotation.w = std::cos(angle * 0.5f);
    return rotation;
}

hbg::Mat4 makeTransform(const hbn::Vec3 position, const hbn::Vec3 scale, const hbn::Quat rotation) {
    const float x = rotation.x;
    const float y = rotation.y;
    const float z = rotation.z;
    const float w = rotation.w;
    const float xx = x * x;
    const float yy = y * y;
    const float zz = z * z;
    const float xy = x * y;
    const float xz = x * z;
    const float yz = y * z;
    const float xw = x * w;
    const float yw = y * w;
    const float zw = z * w;

    hbg::Mat4 matrix = hbg::Mat4::identity();
    matrix.values[0] = (1.0f - 2.0f * (yy + zz)) * scale.x;
    matrix.values[1] = 2.0f * (xy + zw) * scale.x;
    matrix.values[2] = 2.0f * (xz - yw) * scale.x;
    matrix.values[4] = 2.0f * (xy - zw) * scale.y;
    matrix.values[5] = (1.0f - 2.0f * (xx + zz)) * scale.y;
    matrix.values[6] = 2.0f * (yz + xw) * scale.y;
    matrix.values[8] = 2.0f * (xz + yw) * scale.z;
    matrix.values[9] = 2.0f * (yz - xw) * scale.z;
    matrix.values[10] = (1.0f - 2.0f * (xx + yy)) * scale.z;
    matrix.values[12] = position.x;
    matrix.values[13] = position.y;
    matrix.values[14] = position.z;
    return matrix;
}

void setCamera(const int width, const int height, hbg::render::Camera& camera) {
    camera.aspect = static_cast<float>(width) / static_cast<float>(height);
    camera.world = hbg::inverse(hbg::lookAtRH(
        hbg::Vec3(3.2f, 2.4f, 4.2f), hbg::Vec3(0.0f, 0.35f, 0.0f), hbg::Vec3(0.0f, 1.0f, 0.0f)));
}

std::string fontPath() {
    constexpr const char* candidates[] = {"C:/Windows/Fonts/segoeui.ttf",
                                          "C:/Windows/Fonts/arial.ttf"};
    for (const char* candidate : candidates) {
        std::error_code error;
        if (std::filesystem::is_regular_file(candidate, error)) {
            return candidate;
        }
    }
    return {};
}

constexpr std::string_view kHudDocument = R"rml(
<rml>
<head>
    <style>
        body { font-family: SegoeUI; font-size: 16px; color: #f4f7fb; }
        #hud { position: absolute; left: 24px; top: 24px; padding: 12px; background: #101820; }
        #title { display: block; font-size: 22px; }
        #status { display: block; color: #8fd0ff; }
    </style>
</head>
<body>
    <div id="hud">
        <div id="title">hobi_new hello-cube</div>
        <div id="status">loading</div>
    </div>
</body>
</rml>
)rml";

std::vector<std::byte> makeBeepWav() {
    constexpr std::uint32_t sampleRate = 44100;
    constexpr std::uint32_t sampleCount = 8820;
    constexpr std::uint32_t dataBytes = sampleCount * 2;
    std::vector<std::byte> bytes(44 + dataBytes);
    const auto put16 = [&bytes](const std::size_t offset, const std::uint16_t value) {
        bytes[offset] = static_cast<std::byte>(value & 0xffu);
        bytes[offset + 1] = static_cast<std::byte>((value >> 8u) & 0xffu);
    };
    const auto put32 = [&bytes](const std::size_t offset, const std::uint32_t value) {
        bytes[offset] = static_cast<std::byte>(value & 0xffu);
        bytes[offset + 1] = static_cast<std::byte>((value >> 8u) & 0xffu);
        bytes[offset + 2] = static_cast<std::byte>((value >> 16u) & 0xffu);
        bytes[offset + 3] = static_cast<std::byte>((value >> 24u) & 0xffu);
    };
    const auto putText = [&bytes](const std::size_t offset, const char* text) {
        for (std::size_t index = 0; index < 4; ++index) {
            bytes[offset + index] = static_cast<std::byte>(text[index]);
        }
    };
    putText(0, "RIFF");
    put32(4, 36 + dataBytes);
    putText(8, "WAVE");
    putText(12, "fmt ");
    put32(16, 16);
    put16(20, 1);
    put16(22, 1);
    put32(24, sampleRate);
    put32(28, sampleRate * 2);
    put16(32, 2);
    put16(34, 16);
    putText(36, "data");
    put32(40, dataBytes);
    for (std::uint32_t index = 0; index < sampleCount; ++index) {
        const float time = static_cast<float>(index) / static_cast<float>(sampleRate);
        const float envelope = 1.0f - static_cast<float>(index) / static_cast<float>(sampleCount);
        const float value = std::sin(time * 6.2831853f * 440.0f) * 0.2f * envelope;
        const auto sample = static_cast<std::int16_t>(value * 32767.0f);
        put16(44 + static_cast<std::size_t>(index) * 2, static_cast<std::uint16_t>(sample));
    }
    return bytes;
}

struct ScriptRuntime {
    std::unique_ptr<hbn::script::ScriptService> service;
    std::unique_ptr<hbn::World> world;
    std::unique_ptr<hbn::script::ScriptUpdateSystem> system;
    hbn::PersistentId player{};
    bool active() const { return system != nullptr; }
    void shutdown() {
        system.reset();
        world.reset();
        if (service) {
            service->shutdown();
            service.reset();
        }
    }
};

bool initializeScripts(ScriptRuntime& runtime, const std::string& assemblyPath,
                       const std::string& runtimeConfig, const std::string& bootstrap,
                       const std::string& className, std::string& error) {
    if (assemblyPath.empty() && runtimeConfig.empty() && bootstrap.empty()) {
        return true;
    }
    if (assemblyPath.empty() || runtimeConfig.empty() || bootstrap.empty() || className.empty()) {
        error = "script assembly, runtime config, bootstrap and class must be provided together";
        return false;
    }
    runtime.service = std::make_unique<hbn::script::ScriptService>();
    hbn::script::ScriptServiceConfig config;
    config.runtimeConfigPath = runtimeConfig;
    config.bootstrapAssemblyPath = bootstrap;
    if (!runtime.service->initialize(config, &error)) {
        runtime.shutdown();
        return false;
    }
    const std::vector<std::byte> assembly = readBytes(assemblyPath);
    if (assembly.empty() || !runtime.service->loadProject(assembly, &error)) {
        if (error.empty()) {
            error = "failed to read script assembly: " + assemblyPath;
        }
        runtime.shutdown();
        return false;
    }

    runtime.world = std::make_unique<hbn::World>();
    runtime.player =
        runtime.world->commands().create({}, [&runtime, className](const entt::entity entity) {
            runtime.world->registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            runtime.world->registry().emplace<hbn::Name>(entity, hbn::Name{"Player"});
            hbn::Script script;
            script.className = className;
            runtime.world->registry().emplace<hbn::Script>(entity, std::move(script));
        });
    runtime.world->commands().flush(runtime.world->registry());
    runtime.system = std::make_unique<hbn::script::ScriptUpdateSystem>(*runtime.service);
    return true;
}

bool updateCubeTransform(ScriptRuntime& runtime, hbg::render::RenderScene& scene,
                         const std::uint32_t cubeMeshIndex, float& angle, const float deltaSeconds,
                         const std::uint64_t frame, bool& scripted, std::string& error) {
    scripted = false;
    hbn::Vec3 position{};
    hbn::Vec3 scale{1.0f, 1.0f, 1.0f};
    hbn::Quat rotation = rotationY(angle);
    if (runtime.active()) {
        if (!runtime.system->update(*runtime.world, deltaSeconds, frame, false, &error)) {
            return false;
        }
        const entt::entity entity = runtime.world->lookup(runtime.player);
        const auto* transform = runtime.world->registry().try_get<hbn::LocalTransform>(entity);
        if (transform == nullptr) {
            error = "script entity lost its LocalTransform";
            return false;
        }
        position = transform->position;
        scale = transform->scale;
        rotation = transform->rotation;
        scripted = true;
    } else {
        angle += deltaSeconds * 1.2f;
        rotation = rotationY(angle);
    }

    scene.objects[0].prevWorld = scene.objects[0].world;
    scene.objects[0].world = makeTransform(position, scale, rotation);
    scene.objects[0].worldBounds =
        hbg::transformBounds(scene.objects[0].world, scene.meshes[cubeMeshIndex].bounds);
    return true;
}

} // namespace

int main(int argc, char** argv) {
    bool headless = false;
    bool disableScript = false;
    bool disableAudio = false;
    bool disableUi = false;
    bool disableAssets = false;
    int frames = 0;
    std::string assetsRoot = HBN_EXAMPLE_ASSETS_ROOT;
    std::string assetPackage = HBN_EXAMPLE_PACKAGE;
    std::string scriptAssembly = HBN_EXAMPLE_SCRIPT_ASSEMBLY;
    std::string scriptRuntimeConfig = HBN_EXAMPLE_SCRIPT_RUNTIME_CONFIG;
    std::string scriptBootstrap = HBN_EXAMPLE_SCRIPT_BOOTSTRAP;
    std::string scriptClass = "SpinScript";
    for (int index = 1; index < argc; ++index) {
        if (std::strcmp(argv[index], "--headless") == 0) {
            headless = true;
        } else if (std::strcmp(argv[index], "--no-script") == 0) {
            disableScript = true;
        } else if (std::strcmp(argv[index], "--no-audio") == 0) {
            disableAudio = true;
        } else if (std::strcmp(argv[index], "--no-ui") == 0) {
            disableUi = true;
        } else if (std::strcmp(argv[index], "--no-assets") == 0) {
            disableAssets = true;
        } else if (std::strncmp(argv[index], "--assets-root=", 14) == 0) {
            assetsRoot = argv[index] + 14;
        } else if (std::strncmp(argv[index], "--package=", 10) == 0) {
            assetPackage = argv[index] + 10;
        } else if (std::strncmp(argv[index], "--frames=", 9) == 0) {
            frames = parseFrames(argv[index] + 9);
        } else if (std::strncmp(argv[index], "--script-assembly=", 18) == 0) {
            scriptAssembly = argv[index] + 18;
        } else if (std::strncmp(argv[index], "--script-runtime-config=", 24) == 0) {
            scriptRuntimeConfig = argv[index] + 24;
        } else if (std::strncmp(argv[index], "--script-bootstrap=", 19) == 0) {
            scriptBootstrap = argv[index] + 19;
        } else if (std::strncmp(argv[index], "--script-class=", 15) == 0) {
            scriptClass = argv[index] + 15;
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[index]);
            return 2;
        }
    }
    if (headless && frames == 0) {
        frames = 3;
    }
    if (disableScript) {
        scriptAssembly.clear();
        scriptRuntimeConfig.clear();
        scriptBootstrap.clear();
        scriptClass.clear();
    } else if (!scriptAssembly.empty() && !std::filesystem::exists(scriptAssembly)) {
        scriptAssembly.clear();
        scriptRuntimeConfig.clear();
        scriptBootstrap.clear();
    }

    hbg::render::RenderScene scene;
    scene.meshes.push_back(makeCubeMesh());
    scene.meshIds.push_back(1);
    hbg::asset::Material cubeMaterial;
    cubeMaterial.name = "hello-cube-material";
    cubeMaterial.baseColorFactor = hbg::Vec4(0.18f, 0.58f, 0.95f, 1.0f);
    cubeMaterial.metallic = 0.1f;
    cubeMaterial.roughness = 0.45f;
    scene.materials.push_back(std::move(cubeMaterial));
    scene.materialIds.push_back(1);

    scene.meshes.push_back(makeGroundMesh());
    scene.meshIds.push_back(2);
    hbg::asset::Material groundMaterial;
    groundMaterial.name = "hello-ground-material";
    groundMaterial.baseColorFactor = hbg::Vec4(0.16f, 0.18f, 0.21f, 1.0f);
    groundMaterial.metallic = 0.0f;
    groundMaterial.roughness = 0.9f;
    scene.materials.push_back(std::move(groundMaterial));
    scene.materialIds.push_back(2);

    std::string error;
    std::uint32_t cubeMeshIndex = 0;
    std::uint32_t groundMeshIndex = 1;
    bool assetsLoaded = false;
    std::size_t mediaAssets = 0;
    std::vector<std::byte> beepWav = makeBeepWav();
    std::string hudDocument(kHudDocument);
    if (!disableAssets && !assetsRoot.empty() && std::filesystem::exists(assetsRoot)) {
        hello_cube::ExampleAssetScene assetScene;
        if (loadExampleAssets(assetsRoot, assetPackage, assetScene, error)) {
            scene = std::move(assetScene.scene);
            cubeMeshIndex = assetScene.cubeMeshIndex;
            groundMeshIndex = assetScene.groundMeshIndex;
            mediaAssets = assetScene.mediaAssetCount;
            if (!assetScene.audioWav.empty()) {
                beepWav = std::move(assetScene.audioWav);
            }
            if (!assetScene.hudRml.empty()) {
                hudDocument = std::move(assetScene.hudRml);
            }
            assetsLoaded = true;
        } else {
            std::fprintf(stderr, "hello-cube assets unavailable: %s\n", error.c_str());
        }
    }

    hbg::render::RenderObject cube;
    cube.name = "PlayerCube";
    cube.meshIndex = cubeMeshIndex;
    cube.world = makeTransform(hbn::Vec3{}, hbn::Vec3{1.0f, 1.0f, 1.0f}, hbn::Quat{});
    cube.prevWorld = cube.world;
    cube.worldBounds = hbg::transformBounds(cube.world, scene.meshes[cubeMeshIndex].bounds);
    scene.objects.push_back(cube);

    hbg::render::RenderObject ground;
    ground.name = "Ground";
    ground.meshIndex = groundMeshIndex;
    ground.world =
        makeTransform(hbn::Vec3{0.0f, -0.55f, 0.0f}, hbn::Vec3{8.0f, 1.0f, 8.0f}, hbn::Quat{});
    ground.prevWorld = ground.world;
    ground.worldBounds = hbg::transformBounds(ground.world, scene.meshes[groundMeshIndex].bounds);
    ground.shadowCastingMode = hbg::render::ShadowCastingMode::Off;
    scene.objects.push_back(ground);

    hbg::render::Camera camera;
    camera.name = "hello-camera";
    camera.yfov = 0.95f;
    camera.nearClip = 0.1f;
    camera.farClip = 100.0f;
    setCamera(960, 540, camera);
    scene.cameras.push_back(camera);

    hbg::render::Light light;
    light.name = "hello-sun";
    light.type = hbg::render::LightType::Directional;
    light.castShadows = false;
    light.world = hbg::inverse(hbg::lookAtRH(
        hbg::Vec3(3.0f, 5.0f, 2.0f), hbg::Vec3(0.0f, 0.0f, 0.0f), hbg::Vec3(0.0f, 1.0f, 0.0f)));
    scene.lights.push_back(light);
    scene.recomputeBounds();

    ScriptRuntime scripts;
    if (!initializeScripts(scripts, scriptAssembly, scriptRuntimeConfig, scriptBootstrap,
                           scriptClass, error)) {
        std::fprintf(stderr, "example script initialization failed: %s\n", error.c_str());
        return 1;
    }

    hbn::audio::AudioService audio;
    bool audioReady = false;
    if (!disableAudio) {
        if (!audio.initialize(&error)) {
            std::fprintf(stderr, "example audio unavailable: %s\n", error.c_str());
        } else {
            const hbn::audio::AudioClipId clip =
                audio.loadWav("hello-beep.wav", std::span<const std::byte>(beepWav), &error);
            if (clip == 0) {
                std::fprintf(stderr, "example audio clip failed: %s\n", error.c_str());
            } else {
                hbn::audio::AudioPlayRequest request;
                request.clip = clip;
                request.loop = false;
                request.spatial = false;
                if (audio.play(request, &error) == 0) {
                    std::fprintf(stderr, "example audio play failed: %s\n", error.c_str());
                } else {
                    audioReady = true;
                }
            }
        }
    }

    float angle = 0.0f;
    bool scripted = false;
    if (headless) {
        for (int frame = 0; frame < frames; ++frame) {
            if (!updateCubeTransform(scripts, scene, cubeMeshIndex, angle, 1.0f / 60.0f,
                                     static_cast<std::uint64_t>(frame), scripted, error)) {
                std::fprintf(stderr, "example script update failed: %s\n", error.c_str());
                audio.shutdown();
                scripts.shutdown();
                return 1;
            }
            audio.update(1.0 / 60.0);
        }
        std::printf("hello-cube: headless frames=%d meshes=%zu objects=%zu assets=%d media=%zu "
                    "scripted=%d audio=%d\n",
                    frames, scene.meshes.size(), scene.objects.size(), assetsLoaded ? 1 : 0,
                    mediaAssets, scripted ? 1 : 0, audioReady ? 1 : 0);
        audio.shutdown();
        scripts.shutdown();
        return 0;
    }

    hbg::log::init();
    hbg::Window window;
    hbg::WindowDesc windowDesc;
    windowDesc.width = 960;
    windowDesc.height = 540;
    windowDesc.title = "hobi_new hello-cube";
    if (!window.init(windowDesc)) {
        audio.shutdown();
        scripts.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "example window initialization failed\n");
        return kDeviceUnavailable;
    }

    hbn::render::RenderDeviceConfig deviceConfig;
    deviceConfig.nativeWindow = window.nativeHandle();
    deviceConfig.width = static_cast<std::uint16_t>(window.width());
    deviceConfig.height = static_cast<std::uint16_t>(window.height());
    deviceConfig.vsync = true;
    hbn::render::RenderDevice device;
    if (!device.initialize(deviceConfig, scene, &error)) {
        const hbn::render::RenderInitStage stage = device.initializationStage();
        device.shutdown();
        window.shutdown();
        audio.shutdown();
        scripts.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "example render initialization failed: %s\n", error.c_str());
        return stage == hbn::render::RenderInitStage::Device ? kDeviceUnavailable : 1;
    }

    hbn::ui::UiService ui;
    bool uiReady = false;
    if (!disableUi) {
        hbn::ui::UiConfig uiConfig;
        uiConfig.root = std::filesystem::current_path().string();
        uiConfig.width = static_cast<std::uint16_t>(window.width());
        uiConfig.height = static_cast<std::uint16_t>(window.height());
        uiConfig.font = fontPath();
        if (!ui.initialize(uiConfig, &error) || !ui.attachRenderDevice(device, &error)) {
            std::fprintf(stderr, "example UI unavailable: %s\n", error.c_str());
            ui.shutdown();
        } else {
            const hbn::ui::UiDocumentHandle document =
                ui.loadDocumentFromMemory(hudDocument, "hello-cube.rml", true, &error);
            if (document == 0) {
                std::fprintf(stderr, "example UI document failed: %s\n", error.c_str());
                ui.shutdown();
            } else {
                ui.setText(document, "status",
                           std::string("script=") + (scripts.active() ? "on" : "off") +
                               " audio=" + (audioReady ? "on" : "off"));
                uiReady = true;
            }
        }
    }

    std::printf("hello-cube: backend=%s assets=%d media=%zu scripted=%d audio=%d ui=%d\n",
                device.backendName(), assetsLoaded ? 1 : 0, mediaAssets, scripts.active() ? 1 : 0,
                audioReady ? 1 : 0, uiReady ? 1 : 0);
    std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();
    float elapsed = 0.0f;
    int exitCode = 0;
    for (int frame = 0; frames == 0 || frame < frames; ++frame) {
        if (!window.pollEvents()) {
            break;
        }
        if (window.takeResize()) {
            scene.cameras.front().aspect =
                static_cast<float>(window.width()) / static_cast<float>(window.height());
            if (!device.resize(static_cast<std::uint16_t>(window.width()),
                               static_cast<std::uint16_t>(window.height()))) {
                std::fprintf(stderr, "example render resize failed\n");
                exitCode = 1;
                break;
            }
            if (uiReady) {
                ui.setDimensions(static_cast<std::uint16_t>(window.width()),
                                 static_cast<std::uint16_t>(window.height()));
            }
        }

        const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
        const float deltaSeconds =
            std::clamp(std::chrono::duration<float>(now - last).count(), 0.0f, 0.1f);
        last = now;
        elapsed += deltaSeconds;

        if (!updateCubeTransform(scripts, scene, cubeMeshIndex, angle, deltaSeconds,
                                 static_cast<std::uint64_t>(frame), scripted, error)) {
            std::fprintf(stderr, "example script update failed: %s\n", error.c_str());
            exitCode = 1;
            break;
        }
        audio.update(deltaSeconds);
        if (uiReady) {
            ui.update(deltaSeconds);
        }
        if (!device.render(scene, static_cast<std::uint16_t>(window.width()),
                           static_cast<std::uint16_t>(window.height()), elapsed, &error)) {
            std::fprintf(stderr, "example render failed: %s\n", error.c_str());
            exitCode = 1;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    if (uiReady) {
        ui.shutdown();
    }
    device.shutdown();
    window.shutdown();
    audio.shutdown();
    scripts.shutdown();
    hbg::log::shutdown();
    return exitCode;
}
