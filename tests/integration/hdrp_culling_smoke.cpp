#include <app/window.h>
#include <asset/material.h>
#include <asset/mesh.h>
#include <bimg/decode.h>
#include <bx/allocator.h>
#include <bx/error.h>
#include <core/log.h>
#include <core/math.h>
#include <hbn/render/render_device.hpp>
#include <render/scene/render_scene.h>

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
constexpr int kFrames = 2;
constexpr int kDeviceUnavailable = 77;

std::uint32_t addQuad(hbg::render::RenderScene& scene, const float x, const float layer,
                      const hbg::Vec4 color, const char* name) {
    hbg::asset::Mesh mesh;
    mesh.name = std::string(name) + ".mesh";
    constexpr float h = 0.4f;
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
    const auto materialIndex = static_cast<std::uint32_t>(scene.materials.size());
    mesh.submeshes.push_back(
        hbg::asset::SubMesh{0, static_cast<std::uint32_t>(mesh.indices.size()), materialIndex, {}});
    mesh.hasNormals = true;
    mesh.recomputeBounds();
    mesh.submeshes.front().bounds = mesh.bounds;
    const auto meshIndex = static_cast<std::uint32_t>(scene.meshes.size());
    scene.meshes.push_back(std::move(mesh));

    hbg::asset::Material material;
    material.name = std::string(name) + ".material";
    material.type = hbg::asset::MaterialType::Unlit;
    material.doubleSided = true;
    material.baseColorFactor = color;
    scene.materials.push_back(std::move(material));

    hbg::render::RenderObject object;
    object.name = name;
    object.meshIndex = meshIndex;
    object.world = hbg::Mat4::identity();
    object.world.values[12] = x;
    object.worldBounds = hbg::transformBounds(object.world, scene.meshes[meshIndex].bounds);
    object.staticShadowCaster = false;
    object.layer = static_cast<std::uint32_t>(layer);
    const auto objectIndex = static_cast<std::uint32_t>(scene.objects.size());
    scene.objects.push_back(std::move(object));
    return objectIndex;
}

void buildScene(hbg::render::RenderScene& scene, const bool maskAll) {
    (void)addQuad(scene, -1.0f, 0.0f, hbg::Vec4(0.1f, 0.9f, 0.1f, 1.0f), "hdrp.layer0");
    (void)addQuad(scene, 1.0f, 1.0f, hbg::Vec4(0.9f, 0.1f, 0.9f, 1.0f), "hdrp.layer1");

    hbg::render::Camera camera;
    camera.name = "hdrp.culling.camera";
    camera.world = hbg::inverse(
        hbg::lookAtRH(hbg::Vec3(0.0f, 0.0f, 3.0f), hbg::Vec3(0.0f, 0.0f, 0.0f),
                      hbg::Vec3(0.0f, 1.0f, 0.0f)));
    camera.yfov = 1.0471975512f;
    camera.aspect = static_cast<float>(kWidth) / static_cast<float>(kHeight);
    camera.nearClip = 0.1f;
    camera.farClip = 20.0f;
    camera.clearColor = hbg::Vec4(0.02f, 0.02f, 0.08f, 1.0f);
    camera.cullingMask = maskAll ? 0x3u : 0x1u;
    scene.cameras.push_back(std::move(camera));
    scene.recomputeBounds();
}

struct Pixel {
    int red = 0;
    int green = 0;
    int blue = 0;
};

bool samplePixels(const std::string& path, Pixel& left, Pixel& right) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        std::fprintf(stderr, "hdrp culling smoke: screenshot missing\n");
        return false;
    }
    const std::streamsize size = file.tellg();
    file.seekg(0, std::ios::beg);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    if (size <= 0 || !file.read(reinterpret_cast<char*>(bytes.data()), size)) {
        std::fprintf(stderr, "hdrp culling smoke: screenshot read failed\n");
        return false;
    }

    bx::DefaultAllocator allocator;
    bx::Error parseError;
    bimg::ImageContainer* image =
        bimg::imageParse(&allocator, bytes.data(), static_cast<std::uint32_t>(bytes.size()),
                         bimg::TextureFormat::RGBA8, &parseError);
    if (image == nullptr || image->m_width != kWidth || image->m_height != kHeight) {
        std::fprintf(stderr, "hdrp culling smoke: screenshot decode failed\n");
        if (image != nullptr) {
            bimg::imageFree(image);
        }
        return false;
    }
    const auto* pixels = static_cast<const std::uint8_t*>(image->m_data);
    const auto read = [pixels, image](const std::uint32_t x, const std::uint32_t y) {
        const std::size_t index =
            (static_cast<std::size_t>(y) * image->m_width + x) * 4u;
        return Pixel{pixels[index + 0], pixels[index + 1], pixels[index + 2]};
    };
    left = read(108, 90);
    right = read(212, 90);
    bimg::imageFree(image);
    std::printf("hdrp culling smoke: left=(%d,%d,%d) right=(%d,%d,%d)\n", left.red, left.green,
                left.blue, right.red, right.green, right.blue);
    return true;
}

bool isGreen(const Pixel& pixel) {
    return pixel.green > 140 && pixel.green > pixel.red + 30 && pixel.green > pixel.blue + 30;
}

bool isBackground(const Pixel& pixel) {
    return pixel.red < 80 && pixel.green < 80 && pixel.blue < 140;
}

bool isMagenta(const Pixel& pixel) {
    return pixel.red > 140 && pixel.blue > 140 && pixel.green < 140;
}

} // namespace

int main(int argc, char** argv) {
    bool maskAll = false;
    std::string screenshotPath = "hbn_hdrp_culling_smoke.png";
    for (int index = 1; index < argc; ++index) {
        if (std::strcmp(argv[index], "--mask-all") == 0) {
            maskAll = true;
            screenshotPath = "hbn_hdrp_culling_smoke_all.png";
        }
    }

    hbg::log::init();

    hbg::WindowDesc windowDesc;
    windowDesc.width = kWidth;
    windowDesc.height = kHeight;
    windowDesc.title = "hobi_new hdrp culling smoke";
    windowDesc.resizable = false;

    hbg::Window window;
    if (!window.init(windowDesc) || window.nativeHandle() == nullptr) {
        hbg::log::shutdown();
        std::fprintf(stderr, "hdrp culling smoke: window unavailable\n");
        return kDeviceUnavailable;
    }

    hbg::render::RenderScene scene;
    buildScene(scene, maskAll);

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
        std::fprintf(stderr, "hdrp culling smoke: device unavailable (%s)\n", error.c_str());
        return kDeviceUnavailable;
    }

    std::error_code removeError;
    std::filesystem::remove(screenshotPath, removeError);

    for (int frame = 0; frame < kFrames; ++frame) {
        if (frame + 1 == kFrames && !device.requestScreenshot(screenshotPath, &error)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            std::fprintf(stderr, "hdrp culling smoke: screenshot request failed (%s)\n",
                         error.c_str());
            return 1;
        }
        if (!device.render(scene, kWidth, kHeight, static_cast<float>(frame) / 60.0f, &error)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            std::fprintf(stderr, "hdrp culling smoke: render failed (%s)\n", error.c_str());
            return 1;
        }
        window.pollEvents();
    }

    device.shutdown();
    window.shutdown();

    Pixel left;
    Pixel right;
    const bool decoded = samplePixels(screenshotPath, left, right);
    bool ok = false;
    if (decoded) {
        ok = isGreen(left) && (maskAll ? isMagenta(right) : isBackground(right));
    }
    hbg::log::shutdown();
    return ok ? 0 : 1;
}