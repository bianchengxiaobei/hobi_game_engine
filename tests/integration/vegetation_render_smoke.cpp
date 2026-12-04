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
#include <hbn/scene/components.hpp>
#include <hbn/scene/scene_resolve.hpp>
#include <hbn/vegetation/vegetation_mesh.hpp>
#include <hbn/vegetation/vegetation_render_system.hpp>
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
constexpr float kChunkSize = 32.0f;
constexpr float kBoundaryX = kChunkSize;

struct Options {
    hbn::render::RenderBackend backend = hbn::render::RenderBackend::Auto;
    int frames = kDefaultFrames;
    bool requireDevice = false;
    bool instanced = false;
    std::string screenshotPath = "hbn_vegetation_render_smoke.png";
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
        } else if (std::strcmp(argv[index], "--instanced") == 0) {
            options.instanced = true;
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

hbn::asset::AssetGuid makeGuid(const std::uint8_t value) {
    hbn::asset::AssetGuid guid;
    guid.bytes[0] = value;
    return guid;
}

void addQuad(std::vector<hbn::asset::ProceduralVertex>& vertices,
             std::vector<std::uint32_t>& indices, const hbg::Vec3& min, const hbg::Vec3& max,
             const hbg::Vec3& normal) {
    const std::uint32_t base = static_cast<std::uint32_t>(vertices.size());
    hbn::asset::ProceduralVertex vertex;
    vertex.normal = hbn::Vec3{normal.x, normal.y, normal.z};
    vertex.position = hbn::Vec3{min.x, min.y, min.z};
    vertex.uv = hbn::Vec2{0.0f, 1.0f};
    vertices.push_back(vertex);
    vertex.position = hbn::Vec3{max.x, min.y, min.z};
    vertex.uv = hbn::Vec2{1.0f, 1.0f};
    vertices.push_back(vertex);
    vertex.position = hbn::Vec3{max.x, max.y, max.z};
    vertex.uv = hbn::Vec2{1.0f, 0.0f};
    vertices.push_back(vertex);
    vertex.position = hbn::Vec3{min.x, max.y, max.z};
    vertex.uv = hbn::Vec2{0.0f, 0.0f};
    vertices.push_back(vertex);
    indices.insert(indices.end(), {base + 0, base + 1, base + 2, base + 0, base + 2, base + 3});
}

hbn::vegetation::VegetationPrototype makePlantPrototype(const float width, const float height) {
    hbn::vegetation::VegetationPrototype prototype;
    const float half = width * 0.5f;
    addQuad(prototype.vertices, prototype.indices, hbg::Vec3(-half, 0.0f, 0.0f),
            hbg::Vec3(half, height, 0.0f), hbg::Vec3(0.0f, 0.0f, 1.0f));
    addQuad(prototype.vertices, prototype.indices, hbg::Vec3(0.0f, 0.0f, -half),
            hbg::Vec3(0.0f, height, half), hbg::Vec3(1.0f, 0.0f, 0.0f));
    return prototype;
}

hbn::asset::AssetGuid addMaterial(hbn::asset::RenderAssetRegistry& assets, const std::uint8_t id,
                                  const hbg::Vec4& color, const bool doubleSided) {
    hbn::asset::ProceduralMaterialDesc desc;
    desc.name = "vegetation.smoke.material";
    desc.baseColor = hbn::Vec4{color.x, color.y, color.z, color.w};
    desc.unlit = true;
    desc.doubleSided = doubleSided;
    const hbn::asset::AssetGuid guid = makeGuid(id);
    (void)assets.addProceduralMaterial(guid, desc);
    return guid;
}

hbn::asset::AssetGuid addGround(hbn::asset::RenderAssetRegistry& assets, const std::uint8_t id,
                                const std::uint8_t materialId, const float minX, const float maxX,
                                const hbg::Vec4& color) {
    const hbn::asset::AssetGuid material = addMaterial(assets, materialId, color, true);
    std::vector<hbn::asset::ProceduralVertex> vertices;
    std::vector<std::uint32_t> indices;
    hbn::asset::ProceduralVertex vertex;
    vertex.normal = hbn::Vec3{0.0f, 1.0f, 0.0f};
    vertex.uv = hbn::Vec2{0.0f, 0.0f};
    vertex.position = hbn::Vec3{minX, -0.05f, 0.0f};
    vertices.push_back(vertex);
    vertex.uv = hbn::Vec2{1.0f, 0.0f};
    vertex.position = hbn::Vec3{maxX, -0.05f, 0.0f};
    vertices.push_back(vertex);
    vertex.uv = hbn::Vec2{1.0f, 1.0f};
    vertex.position = hbn::Vec3{maxX, -0.05f, kChunkSize};
    vertices.push_back(vertex);
    vertex.uv = hbn::Vec2{0.0f, 1.0f};
    vertex.position = hbn::Vec3{minX, -0.05f, kChunkSize};
    vertices.push_back(vertex);
    indices = {0, 2, 1, 0, 3, 2};
    hbn::asset::ProceduralMeshDesc desc;
    desc.name = "vegetation.smoke.ground";
    desc.vertices = vertices;
    desc.indices = indices;
    desc.material = material;
    const hbn::asset::AssetGuid guid = makeGuid(id);
    (void)assets.addProceduralMesh(guid, desc);
    return guid;
}

void addGroundEntity(hbn::World& world, const hbn::asset::AssetGuid mesh,
                     const hbn::asset::AssetGuid material) {
    (void)world.commands().create({}, [&world, mesh, material](const entt::entity entity) {
        world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        hbn::MeshRenderer renderer;
        renderer.mesh = mesh;
        renderer.materials = {material};
        renderer.castShadows = false;
        renderer.receiveShadows = true;
        world.registry().emplace<hbn::MeshRenderer>(entity, renderer);
    });
}

hbn::vegetation::VegetationChunk makeChunk(const std::uint32_t x, const std::uint32_t z,
                                           const std::uint32_t speciesA,
                                           const std::uint32_t speciesB) {
    hbn::vegetation::VegetationChunk chunk;
    chunk.x = x;
    chunk.z = z;
    chunk.boundsMin =
        hbn::Vec3{static_cast<float>(x) * kChunkSize, 0.0f, static_cast<float>(z) * kChunkSize};
    chunk.boundsMax = hbn::Vec3{static_cast<float>(x + 1) * kChunkSize, 3.0f,
                                static_cast<float>(z + 1) * kChunkSize};
    for (std::uint32_t gridZ = 0; gridZ < 4; ++gridZ) {
        for (std::uint32_t gridX = 0; gridX < 4; ++gridX) {
            hbn::vegetation::VegetationInstance instance;
            const float localX = 4.0f + static_cast<float>(gridX) * 8.0f;
            const float localZ = 4.0f + static_cast<float>(gridZ) * 8.0f;
            instance.position =
                hbn::Vec3{chunk.boundsMin.x + localX, 0.0f, chunk.boundsMin.z + localZ};
            instance.yawRadians = static_cast<float>((gridX + gridZ) % 4) * 0.39269908f;
            instance.scale = 1.0f;
            instance.layer = 0;
            instance.species = ((gridX + gridZ) & 1U) == 0 ? speciesA : speciesB;
            chunk.instances.push_back(instance);
        }
    }
    return chunk;
}

void addCameraAndLight(hbg::render::RenderScene& scene) {
    hbg::render::Camera camera;
    camera.name = "vegetation.smoke.camera";
    camera.projection = hbg::render::Camera::Projection::Perspective;
    camera.world = hbg::inverse(hbg::lookAtRH(
        hbg::Vec3(4.0f, 8.0f, 48.0f), hbg::Vec3(32.0f, 1.0f, 16.0f), hbg::Vec3(0.0f, 1.0f, 0.0f)));
    camera.yfov = 0.9f;
    camera.aspect = static_cast<float>(kWidth) / static_cast<float>(kHeight);
    camera.nearClip = 0.1f;
    camera.farClip = 300.0f;
    camera.clearColor = hbg::Vec4(0.8f, 0.05f, 0.8f, 1.0f);
    scene.cameras.push_back(std::move(camera));

    hbg::render::Light light;
    light.name = "vegetation.smoke.sun";
    light.type = hbg::render::LightType::Directional;
    light.color = hbg::Vec3(1.0f, 0.98f, 0.94f);
    light.intensity = 2.0f;
    light.castShadows = false;
    light.world =
        hbg::inverse(hbg::lookAtRH(hbg::Vec3(60.0f, 110.0f, 30.0f), hbg::Vec3(32.0f, 0.0f, 16.0f),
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
    return pixel[0] > 180 && pixel[2] > 180 && pixel[1] < 140;
}

bool validateFrame(const std::string& path, const hbg::render::Camera& camera, std::string* error) {
    Image image;
    if (!loadScreenshot(path, image, error)) {
        return false;
    }

    std::size_t greenPixels = 0;
    std::size_t yellowPixels = 0;
    std::size_t nonBackgroundPixels = 0;
    for (std::size_t index = 0; index + 3 < image.pixels.size(); index += 4) {
        const std::uint8_t* pixel = &image.pixels[index];
        if (!isBackground(pixel)) {
            ++nonBackgroundPixels;
        }
        if (pixel[1] > 45 && pixel[1] > pixel[0] + 15 && pixel[1] > pixel[2] + 10) {
            ++greenPixels;
        } else if (pixel[0] > 50 && pixel[1] > 45 && pixel[0] > pixel[2] + 35 &&
                   pixel[1] > pixel[2] + 35) {
            ++yellowPixels;
        }
    }

    std::size_t boundarySamples = 0;
    std::size_t boundaryBackgroundHits = 0;
    for (float z = 6.0f; z <= kChunkSize - 6.0f; z += 2.0f) {
        const std::optional<ScreenPoint> point =
            projectPoint(camera, hbg::Vec3(kBoundaryX, 0.02f, z));
        if (!point.has_value()) {
            continue;
        }
        ++boundarySamples;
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
                    ++boundaryBackgroundHits;
                }
            }
        }
    }

    std::printf("vegetation smoke: greenPixels=%llu yellowPixels=%llu nonBackground=%llu "
                "boundarySamples=%llu boundaryBackgroundHits=%llu\n",
                static_cast<unsigned long long>(greenPixels),
                static_cast<unsigned long long>(yellowPixels),
                static_cast<unsigned long long>(nonBackgroundPixels),
                static_cast<unsigned long long>(boundarySamples),
                static_cast<unsigned long long>(boundaryBackgroundHits));
    if (greenPixels < 200 || yellowPixels < 100) {
        *error = "vegetation species were not rendered";
        return false;
    }
    if (nonBackgroundPixels < 5000) {
        *error = "vegetation scene was mostly background";
        return false;
    }
    if (boundarySamples < 5) {
        *error = "vegetation cell boundary was not visible";
        return false;
    }
    if (boundaryBackgroundHits != 0) {
        *error = "vegetation cell boundary exposed the clear color";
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
    windowDesc.title = "hobi_new vegetation render smoke";
    windowDesc.resizable = false;

    hbg::Window window;
    if (!window.init(windowDesc) || window.nativeHandle() == nullptr) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "vegetation smoke: window unavailable\n");
        return kDeviceUnavailable;
    }

    hbn::World world;
    hbn::asset::RenderAssetRegistry assets;
    if (assets.scene() == nullptr) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "vegetation smoke: asset registry has no render scene\n");
        return kDeviceUnavailable;
    }

    std::string error;
    const hbn::asset::AssetGuid grassMaterial =
        addMaterial(assets, 0xD1, hbg::Vec4(0.12f, 0.62f, 0.16f, 1.0f), true);
    const hbn::asset::AssetGuid flowerMaterial =
        addMaterial(assets, 0xD2, hbg::Vec4(0.86f, 0.72f, 0.16f, 1.0f), true);
    const hbn::asset::AssetGuid groundLeftMesh = addGround(
        assets, 0xD3, 0xD4, -0.5f, kChunkSize + 0.5f, hbg::Vec4(0.18f, 0.22f, 0.16f, 1.0f));
    const hbn::asset::AssetGuid groundRightMesh =
        addGround(assets, 0xD5, 0xD6, kChunkSize - 0.5f, kChunkSize * 2.0f + 0.5f,
                  hbg::Vec4(0.24f, 0.28f, 0.20f, 1.0f));
    const hbn::asset::AssetGuid groundLeftMaterial = makeGuid(0xD4);
    const hbn::asset::AssetGuid groundRightMaterial = makeGuid(0xD6);
    addGroundEntity(world, groundLeftMesh, groundLeftMaterial);
    addGroundEntity(world, groundRightMesh, groundRightMaterial);

    hbn::vegetation::VegetationChunkRenderSystem vegetation;
    hbn::vegetation::VegetationRenderConfig renderConfig;
    // Instanced instances select LOD from their own position; the near chunk's
    // first instance stays inside 50 m and the far chunk's starts outside it.
    renderConfig.lodDistances =
        options.instanced ? std::vector<float>{50.0f, 70.0f} : std::vector<float>{40.0f, 70.0f};
    renderConfig.drawDistance = 200.0f;
    renderConfig.hysteresis = 0.0f;
    renderConfig.maxMeshBuildsPerUpdate = 16;
    renderConfig.instancing = options.instanced;
    if (options.instanced) {
        renderConfig.lodFadeSeconds = 0.25f;
    }
    if (!vegetation.initialize(assets, makeGuid(0xE0), grassMaterial, renderConfig, &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "vegetation smoke: render system init failed: %s\n", error.c_str());
        return 1;
    }
    hbn::vegetation::VegetationPrototype grass = makePlantPrototype(1.5f, 2.4f);
    grass.material = grassMaterial;
    hbn::vegetation::VegetationPrototype flower = makePlantPrototype(2.2f, 1.4f);
    flower.material = flowerMaterial;
    if (!vegetation.setPrototype(0, 0, std::move(grass), &error) ||
        !vegetation.setPrototype(0, 1, std::move(flower), &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "vegetation smoke: prototype setup failed: %s\n", error.c_str());
        return 1;
    }

    if (!vegetation.addChunk(world, makeChunk(0, 0, 0, 1), &error) ||
        !vegetation.addChunk(world, makeChunk(1, 0, 0, 1), &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "vegetation smoke: chunk setup failed: %s\n", error.c_str());
        return 1;
    }
    if (!vegetation.update(world, hbg::Vec3(4.0f, 0.0f, 48.0f), &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "vegetation smoke: render update failed: %s\n", error.c_str());
        return 1;
    }
    world.endFrame();

    const std::optional<std::uint32_t> nearLod =
        vegetation.activeLod(hbn::vegetation::VegetationChunkKey{0, 0});
    const std::optional<std::uint32_t> farLod =
        vegetation.activeLod(hbn::vegetation::VegetationChunkKey{1, 0});
    if (!nearLod.has_value() || !farLod.has_value() || *nearLod != 0 || *farLod != 1) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "vegetation smoke: expected near=lod0 far=lod1\n");
        return 1;
    }
    const std::size_t expectedEntities = options.instanced ? 32 : 4;
    if (vegetation.stats().visibleChunks != 2 || vegetation.stats().entities != expectedEntities) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "vegetation smoke: expected two chunks and %zu entities\n",
                     expectedEntities);
        return 1;
    }

    if (!hbn::render::updateLocalToWorld(world.registry(), &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "vegetation smoke: transform update failed: %s\n", error.c_str());
        return 1;
    }
    hbn::scene::SceneResolveSystem resolve;
    if (!resolve.update(world, assets, &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "vegetation smoke: scene resolve failed: %s\n", error.c_str());
        return 1;
    }
    world.endFrame();
    if (resolve.stats().resolved < 6) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "vegetation smoke: vegetation and ground were not resolved\n");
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
            std::fprintf(stderr, "vegetation smoke: device unavailable: %s\n", error.c_str());
            return kDeviceUnavailable;
        }
        std::fprintf(stderr, "vegetation smoke: device init failed: %s\n", error.c_str());
        return 1;
    }
    if (options.backend != hbn::render::RenderBackend::Auto &&
        device.backend() != options.backend) {
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "vegetation smoke: backend mismatch\n");
        return 1;
    }
    device.setShadowsEnabled(false);

    hbn::render::EcsBridge bridge;
    if (!bridge.initializeWithResources(device.resources(), {}, &error)) {
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "vegetation smoke: ECS bridge init failed: %s\n", error.c_str());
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
        std::fprintf(stderr, "vegetation smoke: %s\n", message.c_str());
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
    if (!validateFrame(options.screenshotPath, camera, &error)) {
        return runtimeFailure(error);
    }

    if (!options.goldenPath.empty()) {
        hbn::test::GoldenCompareResult compareResult;
        if (!hbn::test::compareGoldenScreenshot(options.screenshotPath, options.goldenPath,
                                                options.goldenOptions, &compareResult, &error)) {
            return runtimeFailure(error);
        }
        std::printf("vegetation smoke: golden=%s diffPixels=%llu/%llu maxChannelDelta=%d\n",
                    options.goldenPath.c_str(),
                    static_cast<unsigned long long>(compareResult.diffPixels),
                    static_cast<unsigned long long>(compareResult.totalPixels),
                    compareResult.maxChannelDelta);
    }

    const hbn::render::RenderFrameStats& stats = device.lastFrameStats();
    std::printf("vegetation smoke: backend=%s frames=%llu passCount=%u opaqueInstances=%llu "
                "ecsDrawSource=%d\n",
                device.backendName(), static_cast<unsigned long long>(stats.frameIndex),
                stats.passCount, static_cast<unsigned long long>(stats.opaqueInstances),
                stats.ecsDrawSource ? 1 : 0);
    const bool statsOk = stats.frameIndex == static_cast<std::uint64_t>(options.frames) &&
                         stats.passCount > 0 && (!options.instanced || stats.opaqueInstances >= 32);
    shutdownRuntime();
    if (!statsOk) {
        std::fprintf(stderr, "vegetation smoke: vegetation was not submitted\n");
        return 1;
    }
    return 0;
}
