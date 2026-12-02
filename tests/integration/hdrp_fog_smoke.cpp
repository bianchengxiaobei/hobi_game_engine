#include <app/window.h>
#include <asset/material.h>
#include <asset/mesh.h>
#include <bimg/decode.h>
#include <bx/allocator.h>
#include <bx/error.h>
#include <core/log.h>
#include <core/math.h>
#include <hbn/render/render_device.hpp>
#include <render/atmosphere/local_fog_volume.h>
#include <render/scene/render_scene.h>

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

constexpr std::uint16_t kWidth = 320;
constexpr std::uint16_t kHeight = 180;
constexpr int kFrames = 2;
constexpr int kDeviceUnavailable = 77;
constexpr const char* kScreenshotPath = "hbn_hdrp_fog_smoke.png";

void buildScene(hbg::render::RenderScene& scene) {
    hbg::asset::Mesh mesh;
    mesh.name = "hdrp.fog.quad";
    constexpr float h = 6.0f;
    const hbg::Vec3 corners[4] = {
        hbg::Vec3(-h, -h, 0.0f), hbg::Vec3(h, -h, 0.0f), hbg::Vec3(h, h, 0.0f),
        hbg::Vec3(-h, h, 0.0f)};
    for (const hbg::Vec3& corner : corners) {
        hbg::asset::MeshVertex vertex;
        vertex.position = corner;
        vertex.normal = hbg::Vec3(0.0f, 0.0f, 1.0f);
        mesh.vertices.push_back(vertex);
    }
    mesh.indices = {0, 1, 2, 0, 2, 3};
    mesh.submeshes.push_back(
        hbg::asset::SubMesh{0, static_cast<std::uint32_t>(mesh.indices.size()), 0, {}});
    mesh.hasNormals = true;
    mesh.recomputeBounds();
    mesh.submeshes.front().bounds = mesh.bounds;
    scene.meshes.push_back(std::move(mesh));

    hbg::asset::Material material;
    material.name = "hdrp.fog.material";
    material.type = hbg::asset::MaterialType::Unlit;
    material.baseColorFactor = hbg::Vec4(0.5f, 0.5f, 0.5f, 1.0f);
    scene.materials.push_back(std::move(material));

    hbg::render::RenderObject object;
    object.name = "hdrp.fog.object";
    object.meshIndex = 0;
    object.world = hbg::Mat4::identity();
    object.worldBounds = scene.meshes.front().bounds;
    object.staticShadowCaster = false;
    scene.objects.push_back(std::move(object));

    hbg::render::LocalFogVolume fog;
    fog.name = "hdrp.fog.volume";
    fog.enabled = true;
    fog.shape = hbg::render::LocalFogShape::Box;
    fog.center = hbg::Vec3(0.0f, 0.0f, 0.0f);
    fog.size = hbg::Vec3(20.0f, 20.0f, 20.0f);
    fog.albedo = hbg::Vec3(0.1f, 0.1f, 0.9f);
    fog.meanFreePath = 3.0f;
    fog.anisotropy = 0.0f;
    fog.falloff = hbg::render::LocalFogFalloff::Linear;
    scene.localFogVolumes.push_back(std::move(fog));

    hbg::render::Camera camera;
    camera.name = "hdrp.fog.camera";
    camera.world = hbg::inverse(
        hbg::lookAtRH(hbg::Vec3(0.0f, 0.0f, 3.0f), hbg::Vec3(0.0f, 0.0f, 0.0f),
                      hbg::Vec3(0.0f, 1.0f, 0.0f)));
    camera.yfov = 1.0471975512f;
    camera.aspect = static_cast<float>(kWidth) / static_cast<float>(kHeight);
    camera.nearClip = 0.1f;
    camera.farClip = 50.0f;
    camera.clearColor = hbg::Vec4(0.02f, 0.02f, 0.08f, 1.0f);
    scene.cameras.push_back(std::move(camera));
    scene.recomputeBounds();
}

bool verifyCenterBlue(const std::string& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        std::fprintf(stderr, "hdrp fog smoke: screenshot missing\n");
        return false;
    }
    const std::streamsize size = file.tellg();
    file.seekg(0, std::ios::beg);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    if (size <= 0 || !file.read(reinterpret_cast<char*>(bytes.data()), size)) {
        std::fprintf(stderr, "hdrp fog smoke: screenshot read failed\n");
        return false;
    }

    bx::DefaultAllocator allocator;
    bx::Error parseError;
    bimg::ImageContainer* image =
        bimg::imageParse(&allocator, bytes.data(), static_cast<std::uint32_t>(bytes.size()),
                         bimg::TextureFormat::RGBA8, &parseError);
    if (image == nullptr || image->m_width != kWidth || image->m_height != kHeight) {
        std::fprintf(stderr, "hdrp fog smoke: screenshot decode failed\n");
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
    std::printf("hdrp fog smoke: center=(%d,%d,%d)\n", red, green, blue);
    return blue > red + 20 && blue > green + 20;
}

} // namespace

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;

    hbg::log::init();

    hbg::WindowDesc windowDesc;
    windowDesc.width = kWidth;
    windowDesc.height = kHeight;
    windowDesc.title = "hobi_new hdrp fog smoke";
    windowDesc.resizable = false;

    hbg::Window window;
    if (!window.init(windowDesc) || window.nativeHandle() == nullptr) {
        hbg::log::shutdown();
        std::fprintf(stderr, "hdrp fog smoke: window unavailable\n");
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
        std::fprintf(stderr, "hdrp fog smoke: device unavailable (%s)\n", error.c_str());
        return kDeviceUnavailable;
    }
    device.setShadowsEnabled(false);

    std::error_code removeError;
    std::filesystem::remove(kScreenshotPath, removeError);

    for (int frame = 0; frame < kFrames; ++frame) {
        if (frame + 1 == kFrames && !device.requestScreenshot(kScreenshotPath, &error)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            std::fprintf(stderr, "hdrp fog smoke: screenshot request failed (%s)\n",
                         error.c_str());
            return 1;
        }
        if (!device.render(scene, kWidth, kHeight, static_cast<float>(frame) / 60.0f, &error)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            std::fprintf(stderr, "hdrp fog smoke: render failed (%s)\n", error.c_str());
            return 1;
        }
        window.pollEvents();
    }

    device.shutdown();
    window.shutdown();

    const bool ok = verifyCenterBlue(kScreenshotPath);
    hbg::log::shutdown();
    return ok ? 0 : 1;
}