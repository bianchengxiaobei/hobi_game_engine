#include "app/window.h"
#include "core/log.h"

#include <hbn/components/render.hpp>
#include <hbn/render/ecs_bridge.hpp>
#include <hbn/render/render_device.hpp>
#include <hbn/render/render_submit.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/render_sync.hpp>
#include <hbn/world/world.hpp>

#include <asset/material.h>
#include <asset/mesh.h>
#include <render/scene/render_scene.h>

#include <bgfx/bgfx.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>

namespace {

constexpr int kDeviceUnavailable = 77;

struct Options {
    bgfx::RendererType::Enum backend = bgfx::RendererType::Count;
    int frames = 1;
    bool requireDevice = false;
};

bool parseBackend(std::string_view name, bgfx::RendererType::Enum& backend) {
    if (name == "d3d11") {
        backend = bgfx::RendererType::Direct3D11;
        return true;
    }
    if (name == "vulkan") {
        backend = bgfx::RendererType::Vulkan;
        return true;
    }
    if (name == "auto") {
        backend = bgfx::RendererType::Count;
        return true;
    }
    return false;
}

bool parseOptions(int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--require-device") == 0) {
            options.requireDevice = true;
        } else if (std::strncmp(argv[i], "--backend=", 10) == 0) {
            if (!parseBackend(std::string_view(argv[i] + 10), options.backend)) {
                std::fprintf(stderr, "unknown backend: %s\n", argv[i] + 10);
                return false;
            }
        } else if (std::strncmp(argv[i], "--frames=", 9) == 0) {
            options.frames = std::atoi(argv[i] + 9);
            if (options.frames < 1) {
                options.frames = 1;
            }
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[i]);
            return false;
        }
    }
    return true;
}

hbn::render::RenderBackend renderBackend(bgfx::RendererType::Enum backend) {
    switch (backend) {
    case bgfx::RendererType::Direct3D11:
        return hbn::render::RenderBackend::Direct3D11;
    case bgfx::RendererType::Vulkan:
        return hbn::render::RenderBackend::Vulkan;
    case bgfx::RendererType::Count:
        return hbn::render::RenderBackend::Auto;
    default:
        return hbn::render::RenderBackend::Unknown;
    }
}

hbg::asset::Mesh makeCubeMesh() {
    hbg::asset::Mesh mesh;
    mesh.name = "smoke_cube";
    mesh.vertices.resize(8);
    mesh.vertices[0].position = hbg::Vec3(-0.5f, -0.5f, -0.5f);
    mesh.vertices[1].position = hbg::Vec3(0.5f, -0.5f, -0.5f);
    mesh.vertices[2].position = hbg::Vec3(0.5f, 0.5f, -0.5f);
    mesh.vertices[3].position = hbg::Vec3(-0.5f, 0.5f, -0.5f);
    mesh.vertices[4].position = hbg::Vec3(-0.5f, -0.5f, 0.5f);
    mesh.vertices[5].position = hbg::Vec3(0.5f, -0.5f, 0.5f);
    mesh.vertices[6].position = hbg::Vec3(0.5f, 0.5f, 0.5f);
    mesh.vertices[7].position = hbg::Vec3(-0.5f, 0.5f, 0.5f);
    mesh.indices = {0, 1, 2, 0, 2, 3, 4, 6, 5, 4, 7, 6, 0, 4, 5, 0, 5, 1,
                    3, 2, 6, 3, 6, 7, 0, 3, 7, 0, 7, 4, 1, 5, 6, 1, 6, 2};
    for (hbg::asset::MeshVertex& vertex : mesh.vertices) {
        vertex.tangent = hbg::Vec4(1.0f, 0.0f, 0.0f, 1.0f);
        vertex.texcoord0 = hbg::Vec2(0.5f, 0.5f);
        vertex.texcoord1 = hbg::Vec2(vertex.position.x + 0.5f, vertex.position.y + 0.5f);
    }
    mesh.hasTangents = true;
    mesh.hasUv0 = true;
    mesh.hasUv1 = true;
    mesh.bounds.min = hbg::Vec3(-0.5f, -0.5f, -0.5f);
    mesh.bounds.max = hbg::Vec3(0.5f, 0.5f, 0.5f);

    hbg::asset::SubMesh submesh;
    submesh.indexCount = static_cast<std::uint32_t>(mesh.indices.size());
    submesh.bounds = mesh.bounds;
    mesh.submeshes.push_back(submesh);
    return mesh;
}

void buildScene(hbg::render::RenderScene& scene) {
    scene.meshes.push_back(makeCubeMesh());
    scene.meshIds.push_back(1);

    hbg::asset::Material material;
    material.name = "smoke_unlit";
    material.type = hbg::asset::MaterialType::Unlit;
    material.baseColorFactor = hbg::Vec4(0.20f, 0.65f, 0.95f, 1.0f);
    scene.materials.push_back(std::move(material));
    scene.materialIds.push_back(1);
    scene.bounds = scene.meshes.front().bounds;
}

int shutdownFailure(hbn::render::RenderDevice& device, hbn::render::EcsBridge& bridge,
                    hbg::Window& window, const char* message) {
    std::fprintf(stderr, "%s\n", message);
    device.setDrawSource(nullptr);
    bridge.shutdown();
    device.shutdown();
    window.shutdown();
    hbg::log::shutdown();
    return 1;
}

} // namespace

int main(int argc, char** argv) {
    hbg::log::init();

    Options options;
    if (!parseOptions(argc, argv, options)) {
        hbg::log::shutdown();
        return 1;
    }

    hbg::WindowDesc windowDesc;
    windowDesc.width = 640;
    windowDesc.height = 360;
    windowDesc.title = "hobi_new render smoke";
    windowDesc.resizable = false;

    hbg::Window window;
    if (!window.init(windowDesc)) {
        hbg::log::shutdown();
        std::fprintf(stderr, "window initialization failed\n");
        return kDeviceUnavailable;
    }

#if defined(HBN_ECS_HAS_WINDOW_GLFW_HANDLE)
    if (window.glfwWindow() == nullptr) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "window GLFW handle is unavailable\n");
        return 1;
    }
#endif

    const auto width = static_cast<std::uint16_t>(window.width());
    const auto height = static_cast<std::uint16_t>(window.height());
    hbg::render::RenderScene scene;
    buildScene(scene);

    hbn::World world;
    std::string error;

    const entt::entity renderable = world.registry().create();
    world.registry().emplace<hbn::components::LocalToWorld>(renderable);
    hbn::components::RenderBounds bounds;
    bounds.value.min = hbg::Vec3(-0.5f, -0.5f, -0.5f);
    bounds.value.max = hbg::Vec3(0.5f, 0.5f, 0.5f);
    world.registry().emplace<hbn::components::RenderBounds>(renderable, bounds);
    world.registry().emplace<hbn::components::MaterialMeshInfo>(
        renderable, hbn::components::MaterialMeshInfo::fromArrayIndices(0, 0));

    const entt::entity cameraEntity = world.registry().create();
    hbn::Camera camera;
    camera.aspect = static_cast<float>(width) / static_cast<float>(height);
    camera.yfov = 1.0f;
    camera.nearClip = 0.1f;
    camera.farClip = 100.0f;
    world.registry().emplace<hbn::Camera>(cameraEntity, camera);
    world.registry().emplace<hbn::Name>(cameraEntity, hbn::Name{"main"});
    hbn::components::LocalToWorld cameraTransform;
    cameraTransform.value = hbg::inverse(hbg::lookAtRH(
        hbg::Vec3(0.0f, 0.0f, 3.0f), hbg::Vec3(0.0f, 0.0f, 0.0f), hbg::Vec3(0.0f, 1.0f, 0.0f)));
    world.registry().emplace<hbn::components::LocalToWorld>(cameraEntity, cameraTransform);

    const entt::entity lightEntity = world.registry().create();
    hbn::Light light;
    light.type = hbn::LightType::Directional;
    light.color = hbg::Vec3(1.0f, 0.9f, 0.8f);
    light.intensity = 2.0f;
    world.registry().emplace<hbn::Light>(lightEntity, light);
    world.registry().emplace<hbn::Name>(lightEntity, hbn::Name{"sun"});
    hbn::components::LocalToWorld lightTransform;
    lightTransform.value = hbn::Mat4::identity();
    world.registry().emplace<hbn::components::LocalToWorld>(lightEntity, lightTransform);

    hbn::scene::CameraSyncSystem cameraSync;
    hbn::scene::LightSyncSystem lightSync;
    if (!cameraSync.update(world, scene, &error) || !lightSync.update(world, scene, &error) ||
        cameraSync.stats().synced != 1 || lightSync.stats().synced != 1 || scene.cameras.empty() ||
        scene.lights.empty()) {
        std::fprintf(stderr, "ECS camera/light sync failed: %s\n", error.c_str());
        window.shutdown();
        hbg::log::shutdown();
        return 1;
    }

    hbn::render::RenderDeviceConfig deviceConfig;
    deviceConfig.nativeWindow = window.nativeHandle();
    deviceConfig.width = width;
    deviceConfig.height = height;
    deviceConfig.backend = renderBackend(options.backend);
    deviceConfig.vsync = false;

    hbn::render::RenderDevice device;
    if (!device.initialize(deviceConfig, scene, &error)) {
        const hbn::render::RenderInitStage stage = device.initializationStage();
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        if (stage == hbn::render::RenderInitStage::Device && !options.requireDevice) {
            std::fprintf(stderr, "render device unavailable: %s\n", error.c_str());
            return kDeviceUnavailable;
        }
        std::fprintf(stderr, "render initialization failed: %s\n", error.c_str());
        return 1;
    }

    if (options.backend != bgfx::RendererType::Count &&
        device.backend() != renderBackend(options.backend)) {
        std::fprintf(stderr, "backend mismatch: requested %s, got %s\n",
                     bgfx::getRendererName(options.backend), device.backendName());
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        return 1;
    }

    hbn::render::EcsBridgeConfig bridgeConfig;
    bridgeConfig.maxEntitiesPerBatch = 64;
    bridgeConfig.allocatorBytes = 1u << 20;
    bridgeConfig.initialInstanceBytes = 16u << 10;
    bridgeConfig.maxInstanceBytes = 1u << 20;
    bridgeConfig.copyChunkBytes = 4u << 10;

    hbn::render::EcsBridge bridge;
    if (!bridge.initializeWithResources(device.resources(), bridgeConfig, &error)) {
        return shutdownFailure(device, bridge, window, error.c_str());
    }

    hbn::render::RenderSubmitSystem submit(device, bridge);

    for (int frame = 0; frame < options.frames; ++frame) {
        if (!submit.submit(world, scene, width, height, static_cast<float>(frame) / 60.0f,
                           &error)) {
            return shutdownFailure(device, bridge, window, error.c_str());
        }
        window.pollEvents();
    }

    const hbn::render::RenderFrameStats& stats = submit.stats();
    std::printf("render smoke: backend=%s frames=%llu opaqueInstances=%llu "
                "ecsDrawSource=%d\n",
                device.backendName(), static_cast<unsigned long long>(stats.frameIndex),
                static_cast<unsigned long long>(stats.opaqueInstances),
                stats.ecsDrawSource ? 1 : 0);
    if (stats.frameIndex != static_cast<std::uint64_t>(options.frames) || !stats.ecsDrawSource ||
        stats.opaqueInstances != 1 || bridge.stats().liveEntities != 1) {
        return shutdownFailure(device, bridge, window,
                               "forward render did not submit ECS geometry");
    }

    device.setDrawSource(nullptr);
    bridge.shutdown();
    device.shutdown();
    window.shutdown();
    hbg::log::shutdown();
    return 0;
}
