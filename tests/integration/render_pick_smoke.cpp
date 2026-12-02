#include <hbn/render/render_device.hpp>

#include "app/window.h"
#include "core/log.h"
#include "render/scene/render_scene.h"

#include <cstdint>
#include <cstdio>
#include <string>

namespace {

constexpr int kDeviceUnavailable = 77;

hbg::asset::Mesh makeCube() {
    hbg::asset::Mesh mesh;
    mesh.name = "pick-cube";
    mesh.vertices.resize(8);
    mesh.vertices[0].position = {-0.5f, -0.5f, -0.5f};
    mesh.vertices[1].position = {0.5f, -0.5f, -0.5f};
    mesh.vertices[2].position = {0.5f, 0.5f, -0.5f};
    mesh.vertices[3].position = {-0.5f, 0.5f, -0.5f};
    mesh.vertices[4].position = {-0.5f, -0.5f, 0.5f};
    mesh.vertices[5].position = {0.5f, -0.5f, 0.5f};
    mesh.vertices[6].position = {0.5f, 0.5f, 0.5f};
    mesh.vertices[7].position = {-0.5f, 0.5f, 0.5f};
    for (hbg::asset::MeshVertex& vertex : mesh.vertices) {
        vertex.normal = {vertex.position.x, vertex.position.y, vertex.position.z};
        vertex.texcoord0 = {vertex.position.x + 0.5f, vertex.position.y + 0.5f};
    }
    mesh.indices = {0, 1, 2, 0, 2, 3, 4, 6, 5, 4, 7, 6, 0, 4, 5, 0, 5, 1,
                    3, 2, 6, 3, 6, 7, 0, 3, 7, 0, 7, 4, 1, 5, 6, 1, 6, 2};
    mesh.bounds.min = {-0.5f, -0.5f, -0.5f};
    mesh.bounds.max = {0.5f, 0.5f, 0.5f};
    hbg::asset::SubMesh submesh;
    submesh.indexCount = static_cast<std::uint32_t>(mesh.indices.size());
    submesh.materialIndex = 0;
    submesh.bounds = mesh.bounds;
    mesh.submeshes.push_back(submesh);
    mesh.hasNormals = true;
    mesh.hasUv0 = true;
    return mesh;
}

} // namespace

int main() {
    hbg::log::init();
    hbg::Window window;
    hbg::WindowDesc windowDesc;
    windowDesc.width = 320;
    windowDesc.height = 240;
    windowDesc.title = "hobi_new scene pick smoke";
    windowDesc.resizable = false;
    if (!window.init(windowDesc)) {
        hbg::log::shutdown();
        std::fprintf(stderr, "window initialization failed\n");
        return kDeviceUnavailable;
    }

    hbg::render::RenderScene scene;
    scene.meshes.push_back(makeCube());
    scene.meshIds.push_back(1);
    hbg::asset::Material material;
    material.name = "pick-material";
    material.type = hbg::asset::MaterialType::Unlit;
    material.baseColorFactor = {0.2f, 0.7f, 0.9f, 1.0f};
    scene.materials.push_back(material);
    scene.materialIds.push_back(1);

    hbg::render::RenderObject object;
    object.name = "pick-cube";
    object.meshIndex = 0;
    object.world = hbg::Mat4::identity();
    object.prevWorld = object.world;
    object.worldBounds = scene.meshes.front().bounds;
    scene.objects.push_back(object);

    hbg::render::Camera camera;
    camera.name = "pick-camera";
    camera.world = hbg::inverse(hbg::lookAtRH(
        hbg::Vec3{0.0f, 0.0f, 3.0f}, hbg::Vec3{0.0f, 0.0f, 0.0f}, hbg::Vec3{0.0f, 1.0f, 0.0f}));
    camera.aspect = static_cast<float>(window.width()) / static_cast<float>(window.height());
    camera.clearColor = {0.1f, 0.2f, 0.3f, 1.0f};
    scene.cameras.push_back(camera);
    scene.recomputeBounds();

    hbn::render::RenderDeviceConfig config;
    config.nativeWindow = window.nativeHandle();
    config.width = static_cast<std::uint16_t>(window.width());
    config.height = static_cast<std::uint16_t>(window.height());
    config.backend = hbn::render::RenderBackend::Direct3D11;
    config.vsync = false;
    hbn::render::RenderDevice device;
    std::string error;
    if (!device.initialize(config, scene, &error)) {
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

    device.requestPick(0.5f, 0.5f, 1);
    for (int frame = 0; frame < 8; ++frame) {
        if (!device.render(scene, config.width, config.height, static_cast<float>(frame) / 60.0f,
                           &error)) {
            std::fprintf(stderr, "render failed: %s\n", error.c_str());
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
        const hbn::render::RenderPickResult pick = device.pickResult();
        if (pick.ready) {
            std::printf("scene pick: slot=%u sequence=%llu\n", pick.slot,
                        static_cast<unsigned long long>(pick.sequence));
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return pick.slot == 0 ? 0 : 1;
        }
    }

    std::fprintf(stderr, "scene pick did not become ready\n");
    device.shutdown();
    window.shutdown();
    hbg::log::shutdown();
    return 1;
}
