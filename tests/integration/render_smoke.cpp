#include "app/window.h"
#include "core/log.h"
#include "screenshot_compare.hpp"

#include <hbn/components/render.hpp>
#include <hbn/render/ecs_bridge.hpp>
#include <hbn/render/debug_draw.hpp>
#include <hbn/render/dynamic_mesh_sink.hpp>
#include <hbn/render/render_device.hpp>
#include <hbn/render/render_submit.hpp>
#include <hbn/render/transform.hpp>
#include <hbn/scene/animator.hpp>
#include <hbn/scene/camera_pipeline.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/render_sync.hpp>
#include <hbn/scene/sprite_geometry.hpp>
#include <hbn/world/world.hpp>

#include <asset/material.h>
#include <asset/mesh.h>
#include <render/scene/planar_light_mesh.h>
#include <render/scene/render_scene.h>

#include <bgfx/bgfx.h>

#if defined(HBN_HAS_ANIM)
#include <anim/clip/Clip.h>
#include <anim/clip/ClipIO.h>
#include <anim/core/Hash.h>
#include <anim/core/Math.h>
#include <anim/skeleton/Skeleton.h>
#endif

#if defined(HBN_HAS_ANIM_CONVERTER)
#include "SkeletonLoader.h"
#endif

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
#include <limits>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

constexpr int kDeviceUnavailable = 77;
constexpr std::array<float, 3> kReferencePositions{-1.5f, 0.0f, 1.5f};
constexpr std::size_t kAnimatedSparseBoneCount = 8;

struct ClothGeometry {
    std::vector<hbn::Vec3> positions;
    std::vector<hbn::Vec3> normals;
    std::vector<std::uint32_t> indices;
    hbn::Bounds bounds;
};

ClothGeometry makeClothGeometry(const bool cape) {
    constexpr std::uint32_t columns = 16;
    constexpr std::uint32_t rows = 12;
    const float halfWidth = cape ? 0.62F : 1.0F;
    const float halfHeight = cape ? 0.86F : 0.55F;

    ClothGeometry geometry;
    geometry.positions.reserve((columns + 1U) * (rows + 1U));
    geometry.normals.reserve((columns + 1U) * (rows + 1U));
    geometry.indices.reserve(columns * rows * 6U);
    geometry.bounds.min =
        hbn::Vec3{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                  std::numeric_limits<float>::max()};
    geometry.bounds.max =
        hbn::Vec3{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(),
                  std::numeric_limits<float>::lowest()};
    for (std::uint32_t row = 0; row <= rows; ++row) {
        const float v = static_cast<float>(row) / static_cast<float>(rows);
        const float y = (v * 2.0F - 1.0F) * halfHeight;
        for (std::uint32_t column = 0; column <= columns; ++column) {
            const float u = static_cast<float>(column) / static_cast<float>(columns);
            const float x = (u * 2.0F - 1.0F) * halfWidth;
            const float normalizedY = y / halfHeight;
            const float phase = cape ? 0.0F : 1.2F;
            const float wave =
                std::sin(u * 5.0F + phase) * 0.22F + std::cos(normalizedY * 2.4F) * 0.06F;
            const float depth = cape ? 0.18F - normalizedY * normalizedY * 0.16F + wave : wave;
            const float slopeX = std::cos(u * 5.0F + phase) * 0.22F * 5.0F / (2.0F * halfWidth);
            const float slopeY = -std::sin(normalizedY * 2.4F) * 0.06F * 2.4F / halfHeight +
                                 (cape ? -normalizedY * 0.32F / halfHeight : 0.0F);
            const float normalLength = std::sqrt(slopeX * slopeX + slopeY * slopeY + 1.0F);
            const hbn::Vec3 position{x, y, depth};
            geometry.positions.push_back(position);
            geometry.normals.push_back(
                hbn::Vec3{-slopeX / normalLength, -slopeY / normalLength, 1.0F / normalLength});
            geometry.bounds.min.x = std::min(geometry.bounds.min.x, position.x);
            geometry.bounds.min.y = std::min(geometry.bounds.min.y, position.y);
            geometry.bounds.min.z = std::min(geometry.bounds.min.z, position.z);
            geometry.bounds.max.x = std::max(geometry.bounds.max.x, position.x);
            geometry.bounds.max.y = std::max(geometry.bounds.max.y, position.y);
            geometry.bounds.max.z = std::max(geometry.bounds.max.z, position.z);
        }
    }
    for (std::uint32_t row = 0; row < rows; ++row) {
        for (std::uint32_t column = 0; column < columns; ++column) {
            const std::uint32_t topLeft = row * (columns + 1U) + column;
            const std::uint32_t bottomLeft = topLeft + columns + 1U;
            geometry.indices.push_back(topLeft);
            geometry.indices.push_back(bottomLeft);
            geometry.indices.push_back(topLeft + 1U);
            geometry.indices.push_back(topLeft + 1U);
            geometry.indices.push_back(bottomLeft);
            geometry.indices.push_back(bottomLeft + 1U);
        }
    }
    return geometry;
}

constexpr float animatedSparseBoneY(const std::size_t index) {
    return -1.5f +
           3.0f * static_cast<float>(index) / static_cast<float>(kAnimatedSparseBoneCount - 1);
}

void appendDebugDrawSmokeScene(hbn::render::DebugDraw& debugDraw) {
    debugDraw.line({-1.4f, -0.9f, 0.2f}, {1.4f, 0.9f, 0.2f}, {1.0f, 0.2f, 0.2f, 1.0f}, 0.0f, true);
    debugDraw.line({-1.4f, 0.9f, 0.5f}, {1.4f, -0.9f, 0.5f}, {0.2f, 1.0f, 0.2f, 1.0f}, 0.0f, false);
    debugDraw.sphere({0.0f, 0.0f, 0.0f}, 0.85f, {0.2f, 0.5f, 1.0f, 1.0f}, 24, 0.0f, false);
    debugDraw.box(hbg::Mat4::identity(), {0.65f, 0.65f, 0.65f}, {1.0f, 0.7f, 0.2f, 1.0f}, 0.0f,
                  true);
}

struct Options {
    bgfx::RendererType::Enum backend = bgfx::RendererType::Count;
    int frames = 1;
    bool requireDevice = false;
    bool referenceScene = false;
    bool skinScene = false;
    bool animatedScene = false;
    bool animatedMorphScene = false;
    bool animatedSparseScene = false;
    bool humanoidScene = false;
    bool morphScene = false;
    bool cullingScene = false;
    bool cookieScene = false;
    bool layerScene = false;
    bool spriteScene = false;
    bool spriteAlphaScene = false;
    bool spriteSkinScene = false;
    bool spriteMaskScene = false;
    bool planarShadowScene = false;
    bool planarVolumeScene = false;
    bool planarLightScene = false;
    bool planarStylesScene = false;
    bool planarLayersScene = false;
    bool planarCookieScene = false;
    bool planarNormalScene = false;
    bool planarCoexistScene = false;
    bool debugDrawScene = false;
    bool dynamicMeshScene = false;
    bool flagScene = false;
    bool capeScene = false;
    std::string humanoidClipPath;
    std::string humanoidSkeletonPath;
    std::string humanoidMeshPath;
    std::string screenshotPath;
    std::string goldenPath;
    hbn::test::GoldenCompareOptions goldenOptions;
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
        bool goldenArg = false;
        std::string goldenError;
        if (!hbn::test::applyGoldenCompareArg(argv[i], options.goldenOptions, goldenArg,
                                              &goldenError)) {
            std::fprintf(stderr, "%s\n", goldenError.c_str());
            return false;
        }
        if (goldenArg) {
            continue;
        }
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
        } else if (std::strncmp(argv[i], "--scene=", 8) == 0) {
            const std::string_view sceneName(argv[i] + 8);
            options.referenceScene = sceneName == "reference";
            options.skinScene = sceneName == "skin";
            options.animatedScene = sceneName == "animated";
            options.animatedMorphScene = sceneName == "animated_morph";
            options.animatedSparseScene = sceneName == "animated_sparse";
            options.humanoidScene = sceneName == "humanoid";
            options.morphScene = sceneName == "morph";
            options.cullingScene = sceneName == "culling";
            options.cookieScene = sceneName == "cookie";
            options.layerScene = sceneName == "layers";
            options.spriteScene = sceneName == "sprite";
            options.spriteAlphaScene = sceneName == "sprite_alpha";
            options.spriteSkinScene = sceneName == "sprite_skin";
            options.spriteMaskScene = sceneName == "sprite_mask";
            options.planarShadowScene = sceneName == "planar_shadow";
            options.planarVolumeScene = sceneName == "planar_volume";
            options.planarLightScene = sceneName == "planar_light";
            options.planarStylesScene = sceneName == "planar_styles";
            options.planarLayersScene = sceneName == "planar_layers";
            options.planarCookieScene = sceneName == "planar_cookie";
            options.planarNormalScene = sceneName == "planar_normal";
            options.planarCoexistScene = sceneName == "planar_coexist";
            options.debugDrawScene = sceneName == "debug_draw";
            options.flagScene = sceneName == "flag";
            options.capeScene = sceneName == "cape";
            options.dynamicMeshScene =
                sceneName == "dynamic_mesh" || options.flagScene || options.capeScene;
            if (sceneName != "smoke" && !options.referenceScene && !options.skinScene &&
                !options.animatedScene && !options.animatedMorphScene &&
                !options.animatedSparseScene && !options.humanoidScene && !options.morphScene &&
                !options.cullingScene && !options.cookieScene && !options.layerScene &&
                !options.spriteScene && !options.spriteAlphaScene && !options.spriteSkinScene &&
                !options.spriteMaskScene && !options.planarShadowScene && !options.planarVolumeScene &&
                !options.planarLightScene && !options.planarStylesScene && !options.planarLayersScene &&
                !options.planarCookieScene && !options.planarNormalScene &&
                !options.planarCoexistScene && !options.debugDrawScene &&
                !options.dynamicMeshScene) {
                std::fprintf(stderr, "unknown scene: %s\n", argv[i] + 8);
                return false;
            }
        } else if (std::strncmp(argv[i], "--humanoid-clip=", 16) == 0) {
            options.humanoidClipPath = argv[i] + 16;
        } else if (std::strncmp(argv[i], "--humanoid-skeleton=", 20) == 0) {
            options.humanoidSkeletonPath = argv[i] + 20;
        } else if (std::strncmp(argv[i], "--humanoid-mesh=", 16) == 0) {
            options.humanoidMeshPath = argv[i] + 16;
        } else if (std::strncmp(argv[i], "--screenshot=", 13) == 0) {
            options.screenshotPath = argv[i] + 13;
            if (options.screenshotPath.empty()) {
                std::fprintf(stderr, "--screenshot requires a path\n");
                return false;
            }
        } else if (std::strncmp(argv[i], "--golden=", 9) == 0) {
            options.goldenPath = argv[i] + 9;
            if (options.goldenPath.empty()) {
                std::fprintf(stderr, "--golden requires a path\n");
                return false;
            }
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[i]);
            return false;
        }
    }
    if (!options.goldenPath.empty() && options.screenshotPath.empty()) {
        std::fprintf(stderr, "--golden requires --screenshot\n");
        return false;
    }
    if (options.goldenOptions.enabled() && options.goldenPath.empty()) {
        std::fprintf(stderr, "--golden-tolerance requires --golden\n");
        return false;
    }
    if (options.humanoidScene &&
        (options.humanoidClipPath.empty() || options.humanoidSkeletonPath.empty())) {
        std::fprintf(stderr, "--scene=humanoid requires --humanoid-clip and --humanoid-skeleton\n");
        return false;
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

const char* shaderProfileName(const hbn::render::ShaderProfile profile) {
    switch (profile) {
    case hbn::render::ShaderProfile::Dxbc:
        return "dxbc";
    case hbn::render::ShaderProfile::Spirv:
        return "spirv";
    case hbn::render::ShaderProfile::Metal:
        return "metal";
    case hbn::render::ShaderProfile::Unknown:
        break;
    }
    return "unknown";
}

std::uint32_t readBigEndian32(const unsigned char* bytes) {
    return (static_cast<std::uint32_t>(bytes[0]) << 24) |
           (static_cast<std::uint32_t>(bytes[1]) << 16) |
           (static_cast<std::uint32_t>(bytes[2]) << 8) | static_cast<std::uint32_t>(bytes[3]);
}

bool waitForScreenshot(const std::string& path, const std::uint16_t width,
                       const std::uint16_t height, std::string* error) {
    const std::chrono::steady_clock::time_point deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(5);
    for (;;) {
        std::error_code sizeError;
        const std::uintmax_t size = std::filesystem::file_size(path, sizeError);
        if (!sizeError && size >= 24) {
            std::ifstream file(path, std::ios::binary);
            unsigned char header[24]{};
            if (file.read(reinterpret_cast<char*>(header), sizeof(header))) {
                static const unsigned char kPngSignature[8] = {0x89, 'P',  'N',  'G',
                                                               0x0d, 0x0a, 0x1a, 0x0a};
                const bool signature = std::memcmp(header, kPngSignature, 8) == 0;
                const bool ihdr = std::memcmp(header + 12, "IHDR", 4) == 0;
                const std::uint32_t actualWidth = readBigEndian32(header + 16);
                const std::uint32_t actualHeight = readBigEndian32(header + 20);
                if (!signature || !ihdr) {
                    if (error != nullptr) {
                        *error = "screenshot is not a valid PNG: " + path;
                    }
                    return false;
                }
                if (actualWidth != width || actualHeight != height) {
                    if (error != nullptr) {
                        *error = "screenshot has unexpected dimensions: " + path;
                    }
                    return false;
                }
                std::array<unsigned char, 12> tail{};
                file.seekg(-12, std::ios::end);
                static const unsigned char kPngEnd[12] = {0x00, 0x00, 0x00, 0x00, 'I',  'E',
                                                          'N',  'D',  0xae, 0x42, 0x60, 0x82};
                if (file.read(reinterpret_cast<char*>(tail.data()), tail.size()) &&
                    std::memcmp(tail.data(), kPngEnd, sizeof(kPngEnd)) == 0) {
                    if (error != nullptr) {
                        error->clear();
                    }
                    return true;
                }
            }
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            if (error != nullptr) {
                *error = "screenshot was not written: " + path;
            }
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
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

hbg::asset::Mesh makeQuadMesh() {
    hbg::asset::Mesh mesh;
    mesh.name = "smoke_quad";
    mesh.vertices.resize(4);
    mesh.vertices[0].position = hbg::Vec3(-1.0f, -1.0f, 0.0f);
    mesh.vertices[1].position = hbg::Vec3(1.0f, -1.0f, 0.0f);
    mesh.vertices[2].position = hbg::Vec3(1.0f, 1.0f, 0.0f);
    mesh.vertices[3].position = hbg::Vec3(-1.0f, 1.0f, 0.0f);
    for (hbg::asset::MeshVertex& vertex : mesh.vertices) {
        vertex.normal = hbg::Vec3(0.0f, 0.0f, 1.0f);
        vertex.tangent = hbg::Vec4(1.0f, 0.0f, 0.0f, 1.0f);
        vertex.texcoord0 =
            hbg::Vec2(vertex.position.x * 0.5f + 0.5f, vertex.position.y * 0.5f + 0.5f);
    }
    mesh.indices = {0, 1, 2, 0, 2, 3};
    mesh.hasNormals = true;
    mesh.hasTangents = true;
    mesh.hasUv0 = true;
    mesh.bounds.min = hbg::Vec3(-1.0f, -1.0f, 0.0f);
    mesh.bounds.max = hbg::Vec3(1.0f, 1.0f, 0.0f);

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

hbg::asset::Mesh makeSkinnedCubeMesh() {
    hbg::asset::Mesh mesh = makeCubeMesh();
    mesh.name = "smoke_skinned_cube";
    mesh.hasSkin = true;
    for (hbg::asset::MeshVertex& vertex : mesh.vertices) {
        vertex.skinWeights = hbg::Vec4(1.0f, 0.0f, 0.0f, 0.0f);
        vertex.skinJoints = hbg::Vec4(0.0f, 0.0f, 0.0f, 0.0f);
    }
    mesh.skinInfluences.push_back(hbg::asset::SkinInfluence{1.0f, 0});
    mesh.skinInfluenceRanges.assign(mesh.vertices.size(), hbg::asset::SkinInfluenceRange{0, 1});
    return mesh;
}

void buildSkinScene(hbg::render::RenderScene& scene) {
    scene.sourcePath = "skin";
    scene.meshes.push_back(makeSkinnedCubeMesh());

    hbg::asset::Material material;
    material.name = "default";
    scene.materials.push_back(std::move(material));
    scene.materials.front().baseColorFactor = hbg::Vec4(0.8f, 0.8f, 0.8f, 1.0f);

    scene.bounds.min = hbg::Vec3(-1.0f, 0.0f, -1.0f);
    scene.bounds.max = hbg::Vec3(1.0f, 2.0f, 1.0f);
}

hbg::asset::Mesh makeAnimatedCubeMesh() {
    hbg::asset::Mesh mesh = makeSkinnedCubeMesh();
    mesh.name = "smoke_animated_cube";
    hbg::asset::MorphTarget target;
    target.name = "Shift";
    target.positionDeltas.assign(mesh.vertices.size(), hbg::Vec3(0.35f, 0.15f, 0.0f));
    mesh.morphTargets.push_back(std::move(target));
    mesh.morphWeights = {0.0f};
    return mesh;
}

void buildAnimatedScene(hbg::render::RenderScene& scene) {
    scene.sourcePath = "animated";
    scene.meshes.push_back(makeAnimatedCubeMesh());

    hbg::asset::Material material;
    material.name = "default";
    scene.materials.push_back(std::move(material));
    scene.materials.front().baseColorFactor = hbg::Vec4(0.8f, 0.8f, 0.8f, 1.0f);

    scene.bounds.min = hbg::Vec3(-1.0f, 0.0f, -1.0f);
    scene.bounds.max = hbg::Vec3(1.0f, 2.0f, 1.0f);
}

hbg::asset::Mesh makeAnimatedSparseMesh() {
    hbg::asset::Mesh mesh;
    mesh.name = "smoke_animated_sparse_bar";
    mesh.vertices.resize(kAnimatedSparseBoneCount * 2);
    for (std::size_t row = 0; row < kAnimatedSparseBoneCount; ++row) {
        for (std::size_t column = 0; column < 2; ++column) {
            hbg::asset::MeshVertex& vertex = mesh.vertices[row * 2 + column];
            vertex.position =
                hbg::Vec3(column == 0 ? -0.35f : 0.35f, animatedSparseBoneY(row), 0.0f);
            vertex.normal = hbg::Vec3(0.0f, 0.0f, 1.0f);
            vertex.tangent = hbg::Vec4(1.0f, 0.0f, 0.0f, 1.0f);
            vertex.texcoord0 =
                hbg::Vec2(static_cast<float>(column), static_cast<float>(row) / 7.0f);
        }
    }
    for (std::size_t row = 0; row + 1 < kAnimatedSparseBoneCount; ++row) {
        const std::uint32_t base = static_cast<std::uint32_t>(row * 2);
        mesh.indices.insert(mesh.indices.end(),
                            {base, base + 1, base + 3, base, base + 3, base + 2});
    }
    mesh.hasNormals = true;
    mesh.hasTangents = true;
    mesh.hasUv0 = true;
    mesh.hasSkin = true;
    mesh.boneWeights.resize(mesh.vertices.size());
    mesh.skinInfluenceRanges.resize(mesh.vertices.size());
    mesh.skinInfluences.reserve(mesh.vertices.size() * kAnimatedSparseBoneCount);
    for (std::size_t row = 0; row < kAnimatedSparseBoneCount; ++row) {
        std::array<float, kAnimatedSparseBoneCount> weights{};
        float sum = 0.0f;
        for (std::size_t bone = 0; bone < kAnimatedSparseBoneCount; ++bone) {
            const float distance = static_cast<float>(row > bone ? row - bone : bone - row);
            weights[bone] = 1.0f / (1.0f + distance * distance);
            sum += weights[bone];
        }
        for (float& weight : weights) {
            weight /= sum;
        }
        for (std::size_t column = 0; column < 2; ++column) {
            const std::size_t index = row * 2 + column;
            hbg::asset::BoneWeight& bone = mesh.boneWeights[index];
            bone.weights = hbg::Vec4(weights[0], weights[1], weights[2], weights[3]);
            bone.joints = {0, 1, 2, 3};
            bone.extraWeights = hbg::Vec4(weights[4], weights[5], weights[6], weights[7]);
            bone.extraJoints = {4, 5, 6, 7};
            mesh.vertices[index].skinJoints = hbg::Vec4(0.0f, 1.0f, 2.0f, 3.0f);
            mesh.vertices[index].skinWeights = bone.weights;
            const std::uint32_t first = static_cast<std::uint32_t>(mesh.skinInfluences.size());
            for (std::size_t influence = 0; influence < kAnimatedSparseBoneCount; ++influence) {
                mesh.skinInfluences.push_back(hbg::asset::SkinInfluence{
                    weights[influence], static_cast<std::uint32_t>(influence)});
            }
            mesh.skinInfluenceRanges[index] = hbg::asset::SkinInfluenceRange{
                first, static_cast<std::uint32_t>(kAnimatedSparseBoneCount)};
        }
    }
    mesh.bounds.min = hbg::Vec3(-1.0f, -1.6f, -0.25f);
    mesh.bounds.max = hbg::Vec3(1.0f, 1.6f, 0.25f);

    hbg::asset::SubMesh submesh;
    submesh.indexCount = static_cast<std::uint32_t>(mesh.indices.size());
    submesh.bounds = mesh.bounds;
    mesh.submeshes.push_back(submesh);
    return mesh;
}

void buildAnimatedSparseScene(hbg::render::RenderScene& scene) {
    scene.sourcePath = "animated_sparse";
    scene.meshes.push_back(makeAnimatedSparseMesh());

    hbg::asset::Material material;
    material.name = "default";
    scene.materials.push_back(std::move(material));
    scene.materials.front().baseColorFactor = hbg::Vec4(0.8f, 0.8f, 0.8f, 1.0f);

    scene.bounds.min = hbg::Vec3(-1.5f, -1.7f, -0.5f);
    scene.bounds.max = hbg::Vec3(1.5f, 1.7f, 0.5f);
}

#if defined(HBN_HAS_ANIM_CONVERTER)
hbn::Mat4 toEngine(const anim::Mat4& source) {
    hbn::Mat4 result = hbn::Mat4::identity();
    const float* values = glm::value_ptr(source);
    for (std::size_t index = 0; index < 16; ++index) {
        result.values[index] = values[index];
    }
    return result;
}

hbn::Vec3 toEngine(const anim::Vec3& source) { return hbn::Vec3{source.x, source.y, source.z}; }

hbn::Quat toEngine(const anim::Quat& source) {
    return hbn::Quat{source.x, source.y, source.z, source.w};
}

hbg::asset::Mesh makeHumanoidMesh(const anim::converter::SkeletonAsset& skeleton) {
    hbg::asset::Mesh mesh;
    mesh.name = "humanoid_stick";
    mesh.hasSkin = true;

    const auto& bones = skeleton.skeleton.bones;
    std::vector<anim::Mat4> restWorld(bones.size(), anim::Mat4(1.0f));
    for (std::size_t index = 0; index < bones.size(); ++index) {
        const anim::Bone& bone = bones[index];
        const anim::Mat4 local = bone.restLocal.toMatrix();
        restWorld[index] =
            bone.parent >= 0 ? restWorld[static_cast<std::size_t>(bone.parent)] * local : local;
    }

    const auto addVertex = [&](const glm::vec3& position, const glm::vec3& normal,
                               const std::int32_t bone) -> std::uint32_t {
        hbg::asset::MeshVertex vertex;
        vertex.position = hbg::Vec3(position.x, position.y, position.z);
        vertex.normal = hbg::Vec3(normal.x, normal.y, normal.z);
        vertex.tangent = hbg::Vec4(1.0f, 0.0f, 0.0f, 1.0f);
        vertex.texcoord0 = hbg::Vec2(0.0f, 0.0f);
        vertex.skinJoints = hbg::Vec4(static_cast<float>(bone), 0.0f, 0.0f, 0.0f);
        vertex.skinWeights = hbg::Vec4(1.0f, 0.0f, 0.0f, 0.0f);
        const std::uint32_t index = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back(vertex);
        mesh.boneWeights.resize(mesh.vertices.size());
        mesh.boneWeights[index].weights = hbg::Vec4(1.0f, 0.0f, 0.0f, 0.0f);
        mesh.boneWeights[index].joints = {static_cast<std::uint16_t>(bone), 0, 0, 0};
        const std::uint32_t first = static_cast<std::uint32_t>(mesh.skinInfluences.size());
        mesh.skinInfluences.push_back(
            hbg::asset::SkinInfluence{1.0f, static_cast<std::uint32_t>(bone)});
        mesh.skinInfluenceRanges.push_back(hbg::asset::SkinInfluenceRange{first, 1});
        return index;
    };

    const auto addCube = [&](const glm::vec3& center, const std::int32_t bone) {
        constexpr float half = 0.025f;
        const std::uint32_t base = static_cast<std::uint32_t>(mesh.vertices.size());
        for (int x = -1; x <= 1; x += 2) {
            for (int y = -1; y <= 1; y += 2) {
                for (int z = -1; z <= 1; z += 2) {
                    (void)addVertex(center + glm::vec3(half * x, half * y, half * z),
                                    glm::vec3(0.0f, 0.0f, 1.0f), bone);
                }
            }
        }
        const std::uint32_t faces[] = {0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1,
                                       2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3};
        for (const std::uint32_t face : faces) {
            mesh.indices.push_back(base + face);
        }
    };

    const auto addQuad = [&](const glm::vec3& parent, const glm::vec3& child, const glm::vec3& side,
                             const std::int32_t parentBone, const std::int32_t childBone) {
        constexpr float half = 0.018f;
        const glm::vec3 normal = glm::normalize(glm::cross(child - parent, side));
        const std::uint32_t base = static_cast<std::uint32_t>(mesh.vertices.size());
        (void)addVertex(parent - side * half, normal, parentBone);
        (void)addVertex(parent + side * half, normal, parentBone);
        (void)addVertex(child - side * half, normal, childBone);
        (void)addVertex(child + side * half, normal, childBone);
        mesh.indices.insert(mesh.indices.end(),
                            {base, base + 1, base + 3, base, base + 3, base + 2});
    };

    for (std::size_t index = 0; index < bones.size(); ++index) {
        const glm::vec3 position(restWorld[index][3]);
        addCube(position, static_cast<std::int32_t>(index));
        const std::int32_t parent = bones[index].parent;
        if (parent < 0) {
            continue;
        }
        const glm::vec3 parentPosition(restWorld[static_cast<std::size_t>(parent)][3]);
        const glm::vec3 direction = position - parentPosition;
        if (glm::length(direction) <= 1.0e-5f) {
            continue;
        }
        glm::vec3 side = glm::cross(glm::normalize(direction), glm::vec3(0.0f, 0.0f, 1.0f));
        if (glm::length(side) <= 1.0e-5f) {
            side = glm::cross(glm::normalize(direction), glm::vec3(1.0f, 0.0f, 0.0f));
        }
        side = glm::normalize(side);
        addQuad(parentPosition, position, side, parent, static_cast<std::int32_t>(index));
        addQuad(parentPosition, position, glm::normalize(glm::cross(side, direction)), parent,
                static_cast<std::int32_t>(index));
    }

    mesh.hasNormals = true;
    mesh.hasTangents = true;
    mesh.hasUv0 = true;
    mesh.bounds.min = hbg::Vec3(-1.0f, 0.0f, -1.0f);
    mesh.bounds.max = hbg::Vec3(1.0f, 2.0f, 1.0f);
    for (const hbg::asset::MeshVertex& vertex : mesh.vertices) {
        mesh.bounds.min.x = std::min(mesh.bounds.min.x, vertex.position.x);
        mesh.bounds.min.y = std::min(mesh.bounds.min.y, vertex.position.y);
        mesh.bounds.min.z = std::min(mesh.bounds.min.z, vertex.position.z);
        mesh.bounds.max.x = std::max(mesh.bounds.max.x, vertex.position.x);
        mesh.bounds.max.y = std::max(mesh.bounds.max.y, vertex.position.y);
        mesh.bounds.max.z = std::max(mesh.bounds.max.z, vertex.position.z);
    }
    hbg::asset::SubMesh submesh;
    submesh.indexCount = static_cast<std::uint32_t>(mesh.indices.size());
    submesh.bounds = mesh.bounds;
    mesh.submeshes.push_back(submesh);
    return mesh;
}

bool loadHumanoidMeshFile(const std::string& path, const std::uint32_t expectedBones,
                          hbg::asset::Mesh& mesh, std::string* error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        if (error != nullptr) {
            *error = "cannot open humanoid mesh: " + path;
        }
        return false;
    }
    char magic[4]{};
    std::uint32_t version = 0;
    std::uint32_t vertexCount = 0;
    std::uint32_t indexCount = 0;
    std::uint32_t boneCount = 0;
    file.read(magic, sizeof(magic));
    file.read(reinterpret_cast<char*>(&version), sizeof(version));
    file.read(reinterpret_cast<char*>(&vertexCount), sizeof(vertexCount));
    file.read(reinterpret_cast<char*>(&indexCount), sizeof(indexCount));
    file.read(reinterpret_cast<char*>(&boneCount), sizeof(boneCount));
    if (!file || std::memcmp(magic, "HBM1", 4) != 0 || version != 1 || vertexCount == 0 ||
        boneCount != expectedBones) {
        if (error != nullptr) {
            *error = "invalid humanoid mesh header";
        }
        return false;
    }

    mesh = hbg::asset::Mesh{};
    mesh.name = "humanoid_character";
    mesh.hasSkin = true;
    mesh.hasNormals = true;
    mesh.hasTangents = true;
    mesh.hasUv0 = true;
    mesh.vertices.resize(vertexCount);
    mesh.boneWeights.resize(vertexCount);
    mesh.skinInfluenceRanges.resize(vertexCount);
    mesh.indices.resize(indexCount);
    for (std::uint32_t index = 0; index < vertexCount; ++index) {
        hbg::Vec3 position;
        hbg::Vec3 normal;
        hbg::Vec2 uv;
        std::uint32_t joints[4]{};
        float weights[4]{};
        file.read(reinterpret_cast<char*>(&position), sizeof(position));
        file.read(reinterpret_cast<char*>(&normal), sizeof(normal));
        file.read(reinterpret_cast<char*>(&uv), sizeof(uv));
        file.read(reinterpret_cast<char*>(joints), sizeof(joints));
        file.read(reinterpret_cast<char*>(weights), sizeof(weights));
        if (!file) {
            if (error != nullptr) {
                *error = "humanoid mesh vertex data is truncated";
            }
            return false;
        }
        float total = 0.0f;
        for (float weight : weights) {
            total += weight;
        }
        if (!(total > 1.0e-6f)) {
            joints[0] = 0;
            weights[0] = 1.0f;
            total = 1.0f;
        }
        for (std::size_t influence = 0; influence < 4; ++influence) {
            if (joints[influence] >= boneCount) {
                if (error != nullptr) {
                    *error = "humanoid mesh joint is out of range";
                }
                return false;
            }
            weights[influence] /= total;
        }

        hbg::asset::MeshVertex& vertex = mesh.vertices[index];
        vertex.position = position;
        vertex.normal = normal;
        vertex.tangent = hbg::Vec4(1.0f, 0.0f, 0.0f, 1.0f);
        vertex.texcoord0 = uv;
        vertex.skinJoints = hbg::Vec4(static_cast<float>(joints[0]), static_cast<float>(joints[1]),
                                      static_cast<float>(joints[2]), static_cast<float>(joints[3]));
        vertex.skinWeights = hbg::Vec4(weights[0], weights[1], weights[2], weights[3]);
        hbg::asset::BoneWeight& bone = mesh.boneWeights[index];
        bone.joints = {static_cast<std::uint16_t>(joints[0]), static_cast<std::uint16_t>(joints[1]),
                       static_cast<std::uint16_t>(joints[2]),
                       static_cast<std::uint16_t>(joints[3])};
        bone.weights = vertex.skinWeights;
        const std::uint32_t first = static_cast<std::uint32_t>(mesh.skinInfluences.size());
        std::uint32_t count = 0;
        for (std::size_t influence = 0; influence < 4; ++influence) {
            if (weights[influence] > 0.0f) {
                mesh.skinInfluences.push_back(
                    hbg::asset::SkinInfluence{weights[influence], joints[influence]});
                ++count;
            }
        }
        mesh.skinInfluenceRanges[index] = hbg::asset::SkinInfluenceRange{first, count};
    }
    for (std::uint32_t index = 0; index < indexCount; ++index) {
        file.read(reinterpret_cast<char*>(&mesh.indices[index]), sizeof(std::uint32_t));
        if (!file || mesh.indices[index] >= vertexCount) {
            if (error != nullptr) {
                *error = "humanoid mesh indices are invalid";
            }
            return false;
        }
    }
    mesh.bounds.min = mesh.vertices.front().position;
    mesh.bounds.max = mesh.vertices.front().position;
    for (const hbg::asset::MeshVertex& vertex : mesh.vertices) {
        mesh.bounds.min.x = std::min(mesh.bounds.min.x, vertex.position.x);
        mesh.bounds.min.y = std::min(mesh.bounds.min.y, vertex.position.y);
        mesh.bounds.min.z = std::min(mesh.bounds.min.z, vertex.position.z);
        mesh.bounds.max.x = std::max(mesh.bounds.max.x, vertex.position.x);
        mesh.bounds.max.y = std::max(mesh.bounds.max.y, vertex.position.y);
        mesh.bounds.max.z = std::max(mesh.bounds.max.z, vertex.position.z);
    }
    hbg::asset::SubMesh submesh;
    submesh.indexCount = indexCount;
    submesh.bounds = mesh.bounds;
    mesh.submeshes.push_back(submesh);
    return true;
}

bool buildHumanoidScene(hbg::render::RenderScene& scene,
                        const anim::converter::SkeletonAsset& skeleton, const std::string& meshPath,
                        std::string* error) {
    scene.sourcePath = "humanoid";
    hbg::asset::Mesh mesh;
    const bool actualMesh = !meshPath.empty();
    if (actualMesh) {
        if (!loadHumanoidMeshFile(meshPath,
                                  static_cast<std::uint32_t>(skeleton.skeleton.bones.size()), mesh,
                                  error)) {
            return false;
        }
    } else {
        mesh = makeHumanoidMesh(skeleton);
    }
    scene.meshes.push_back(std::move(mesh));
    hbg::asset::Material material;
    material.name = actualMesh ? "humanoid_character" : "humanoid_bones";
    material.type = actualMesh ? hbg::asset::MaterialType::Lit : hbg::asset::MaterialType::Unlit;
    material.baseColorFactor =
        actualMesh ? hbg::Vec4(0.64f, 0.78f, 0.86f, 1.0f) : hbg::Vec4(0.20f, 0.90f, 0.95f, 1.0f);
    scene.materials.push_back(std::move(material));
    scene.bounds = scene.meshes.front().bounds;
    return true;
}
#endif

hbg::asset::Mesh makeMorphCubeMesh() {
    hbg::asset::Mesh mesh = makeCubeMesh();
    mesh.name = "smoke_morph_cube";
    hbg::asset::MorphTarget target;
    target.name = "Shift";
    target.positionDeltas.assign(mesh.vertices.size(), hbg::Vec3(0.35f, 0.15f, 0.0f));
    mesh.morphTargets.push_back(std::move(target));
    mesh.morphWeights = {1.0f};
    return mesh;
}

void buildMorphScene(hbg::render::RenderScene& scene) {
    scene.sourcePath = "morph";
    scene.meshes.push_back(makeMorphCubeMesh());

    hbg::asset::Material material;
    material.name = "default";
    scene.materials.push_back(std::move(material));
    scene.materials.front().baseColorFactor = hbg::Vec4(0.8f, 0.8f, 0.8f, 1.0f);

    scene.bounds.min = hbg::Vec3(-1.0f, -1.0f, -1.0f);
    scene.bounds.max = hbg::Vec3(1.0f, 1.0f, 1.0f);
}

void buildCookieScene(hbg::render::RenderScene& scene) {
    scene.sourcePath = "cookie";
    scene.meshes.push_back(makeQuadMesh());

    hbg::asset::Material material;
    material.name = "default";
    material.baseColorFactor = hbg::Vec4(0.8f, 0.8f, 0.8f, 1.0f);
    scene.materials.push_back(std::move(material));

    scene.bounds.min = hbg::Vec3(-1.0f, -1.0f, 0.0f);
    scene.bounds.max = hbg::Vec3(1.0f, 1.0f, 0.0f);
}

void buildPlanarShadowScene(hbg::render::RenderScene& scene) {
    scene.sourcePath = "planar_shadow";

    hbg::asset::ImageAsset image;
    image.name = "planar-shadow-white";
    image.width = 4;
    image.height = 4;
    image.format = hbg::gfx::TextureFormat::RGBA8;
    image.pixels.assign(4U * 4U * 4U, 255U);
    scene.images.push_back(std::move(image));
    scene.imageIds.push_back(1);
    const int imageIndex = static_cast<int>(scene.images.size() - 1);
    const auto planarTranslation = [](const float x, const float y, const float z) {
        hbg::Mat4 matrix = hbg::Mat4::identity();
        matrix.values[12] = x;
        matrix.values[13] = y;
        matrix.values[14] = z;
        return matrix;
    };

    const auto appendSprite = [&scene, imageIndex, &planarTranslation](const float x, const float y,
                                                                       const float width,
                                                   const float height, const int sortingOrder,
                                                   const hbg::Vec4& color) {
        hbg::render::Sprite sprite;
        sprite.imageIndex = imageIndex;
        sprite.uvRect = hbg::Vec4{0.0F, 0.0F, 1.0F, 1.0F};
        sprite.size = hbg::Vec2{width, height};
        sprite.pivot = hbg::Vec2{0.5F, 0.5F};
        sprite.color = color;
        sprite.world = planarTranslation(x, y, 0.0F);
        sprite.sortingLayer = 0;
        sprite.sortingOrder = sortingOrder;
        sprite.lit = true;
        sprite.lightLayerMask = 0xffffU;
        const hbg::Vec3 corners[4] = {
            hbg::Vec3{x - width * 0.5F, y - height * 0.5F, 0.0F},
            hbg::Vec3{x + width * 0.5F, y - height * 0.5F, 0.0F},
            hbg::Vec3{x + width * 0.5F, y + height * 0.5F, 0.0F},
            hbg::Vec3{x - width * 0.5F, y + height * 0.5F, 0.0F},
        };
        sprite.worldBounds.min = corners[0];
        sprite.worldBounds.max = corners[0];
        for (const hbg::Vec3& corner : corners) {
            sprite.worldBounds.min.x = std::min(sprite.worldBounds.min.x, corner.x);
            sprite.worldBounds.min.y = std::min(sprite.worldBounds.min.y, corner.y);
            sprite.worldBounds.max.x = std::max(sprite.worldBounds.max.x, corner.x);
            sprite.worldBounds.max.y = std::max(sprite.worldBounds.max.y, corner.y);
        }
        scene.sprites.push_back(sprite);
    };

    appendSprite(0.0F, 0.0F, 5.5F, 2.6F, 0, hbg::Vec4{0.9F, 0.9F, 0.9F, 1.0F});
    appendSprite(-1.0F, 0.0F, 0.8F, 0.8F, 1, hbg::Vec4{0.45F, 0.7F, 1.0F, 1.0F});

    hbg::render::PlanarLight light;
    light.shape = hbg::render::PlanarLightShape::Point;
    light.world = planarTranslation(0.0F, 0.0F, 0.0F);
    light.color = hbg::Vec4{1.0F, 0.95F, 0.88F, 1.0F};
    light.intensity = 1.0F;
    light.falloffIntensity = 0.5F;
    light.falloffDistance = 0.5F;
    light.pointOuterRadius = 4.0F;
    light.blendStyle = 0;
    light.lightOrder = 0;
    light.shadowsEnabled = true;
    light.shadowIntensity = 0.75F;
    light.shadowSoftness = 0.35F;
    light.shadowSoftnessFalloff = 0.5F;
    light.targetSortingLayers[0] = 0;
    light.targetSortingLayerCount = 1;
    light.lightLayerMask = 0xffffU;
    const hbg::render::PlanarLightMesh mesh = hbg::render::buildPlanarPointLightMesh(light);
    hbg::render::appendPlanarLightMesh(scene, light, mesh);
    scene.planarLights.push_back(light);
    scene.planarLightStyles[0].enabled = true;
    scene.planarLightStyles[0].blendMode = hbg::render::PlanarLightBlendMode::Additive;

    hbg::render::PlanarShadowCaster caster;
    caster.pointOffset = 0;
    caster.pointCount = 4;
    caster.castsShadows = true;
    caster.selfShadows = false;
    caster.lightLayerMask = 0xffffU;
    caster.targetSortingLayers[0] = 0;
    caster.targetSortingLayerCount = 1;
    scene.planarShadowPoints = {
        hbg::Vec2{-1.45F, -0.45F},
        hbg::Vec2{-0.55F, -0.45F},
        hbg::Vec2{-0.55F, 0.45F},
        hbg::Vec2{-1.45F, 0.45F},
        hbg::Vec2{0.8F, -0.4F},
        hbg::Vec2{1.6F, -0.4F},
        hbg::Vec2{1.6F, 0.4F},
        hbg::Vec2{0.8F, 0.4F},
    };
    scene.planarShadowCasters.push_back(caster);

    caster.pointOffset = 4;
    caster.selfShadows = true;
    scene.planarShadowCasters.push_back(caster);

    scene.bounds.min = hbg::Vec3{-3.0F, -1.5F, -0.5F};
    scene.bounds.max = hbg::Vec3{3.0F, 1.5F, 0.5F};
}

hbg::Mat4 planarOffset(const float x, const float y, const float z = 0.0F) {
    hbg::Mat4 matrix = hbg::Mat4::identity();
    matrix.values[12] = x;
    matrix.values[13] = y;
    matrix.values[14] = z;
    return matrix;
}

int appendPlanarImage(hbg::render::RenderScene& scene, std::string name, const int width,
                      const int height, std::vector<std::uint8_t> pixels) {
    hbg::asset::ImageAsset image;
    image.name = std::move(name);
    image.width = static_cast<std::uint32_t>(width);
    image.height = static_cast<std::uint32_t>(height);
    image.format = hbg::gfx::TextureFormat::RGBA8;
    image.pixels = std::move(pixels);
    scene.images.push_back(std::move(image));
    scene.imageIds.push_back(static_cast<std::uint64_t>(scene.images.size()));
    return static_cast<int>(scene.images.size() - 1);
}

int appendPlanarWhiteImage(hbg::render::RenderScene& scene) {
    return appendPlanarImage(scene, "planar-test-white", 4, 4,
                             std::vector<std::uint8_t>(4U * 4U * 4U, 255U));
}

void appendPlanarTestSprite(hbg::render::RenderScene& scene, const int imageIndex, const float x,
                            const float y, const float width, const float height,
                            const int sortingLayer, const int sortingOrder, const hbg::Vec4& color,
                            const std::uint16_t lightLayerMask = 0xffffU) {
    hbg::render::Sprite sprite;
    sprite.imageIndex = imageIndex;
    sprite.uvRect = hbg::Vec4{0.0F, 0.0F, 1.0F, 1.0F};
    sprite.size = hbg::Vec2{width, height};
    sprite.pivot = hbg::Vec2{0.5F, 0.5F};
    sprite.color = color;
    sprite.world = planarOffset(x, y);
    sprite.sortingLayer = sortingLayer;
    sprite.sortingOrder = sortingOrder;
    sprite.lit = true;
    sprite.lightLayerMask = lightLayerMask;
    const hbg::Vec3 corners[4] = {
        hbg::Vec3{x - width * 0.5F, y - height * 0.5F, 0.0F},
        hbg::Vec3{x + width * 0.5F, y - height * 0.5F, 0.0F},
        hbg::Vec3{x + width * 0.5F, y + height * 0.5F, 0.0F},
        hbg::Vec3{x - width * 0.5F, y + height * 0.5F, 0.0F},
    };
    sprite.worldBounds.min = corners[0];
    sprite.worldBounds.max = corners[0];
    for (const hbg::Vec3& corner : corners) {
        sprite.worldBounds.min.x = std::min(sprite.worldBounds.min.x, corner.x);
        sprite.worldBounds.min.y = std::min(sprite.worldBounds.min.y, corner.y);
        sprite.worldBounds.max.x = std::max(sprite.worldBounds.max.x, corner.x);
        sprite.worldBounds.max.y = std::max(sprite.worldBounds.max.y, corner.y);
    }
    scene.sprites.push_back(sprite);
}

void appendPlanarTestPointLight(hbg::render::RenderScene& scene, const float x, const float y,
                                const hbg::Vec4& color, const float intensity, const float radius,
                                const int blendStyle, const int sortingLayer,
                                const std::uint16_t lightLayerMask, const int lightOrder = 0) {
    hbg::render::PlanarLight light;
    light.shape = hbg::render::PlanarLightShape::Point;
    light.world = planarOffset(x, y);
    light.color = color;
    light.intensity = intensity;
    light.falloffIntensity = 0.5F;
    light.falloffDistance = 0.5F;
    light.pointOuterRadius = radius;
    light.blendStyle = blendStyle;
    light.lightOrder = lightOrder;
    light.shadowsEnabled = false;
    light.targetSortingLayers[0] = sortingLayer;
    light.targetSortingLayerCount = 1;
    light.lightLayerMask = lightLayerMask;
    const hbg::render::PlanarLightMesh mesh = hbg::render::buildPlanarPointLightMesh(light);
    hbg::render::appendPlanarLightMesh(scene, light, mesh);
    scene.planarLights.push_back(light);
}

void appendPlanarTestGlobalLight(hbg::render::RenderScene& scene, const hbg::Vec4& color,
                                 const float intensity, const int blendStyle,
                                 const int sortingLayer) {
    hbg::render::PlanarLight light;
    light.shape = hbg::render::PlanarLightShape::Global;
    light.color = color;
    light.intensity = intensity;
    light.blendStyle = blendStyle;
    light.shadowsEnabled = false;
    light.targetSortingLayers[0] = sortingLayer;
    light.targetSortingLayerCount = 1;
    light.lightLayerMask = 0xffffU;
    scene.planarLights.push_back(light);
}

void buildPlanarLightScene(hbg::render::RenderScene& scene) {
    scene.sourcePath = "planar_light";
    const int imageIndex = appendPlanarWhiteImage(scene);
    appendPlanarTestSprite(scene, imageIndex, 0.0F, 0.0F, 6.0F, 2.6F, 0, 0,
                           hbg::Vec4{0.55F, 0.55F, 0.6F, 1.0F});
    appendPlanarTestGlobalLight(scene, hbg::Vec4{0.06F, 0.09F, 0.14F, 1.0F}, 1.0F, 0, 0);
    appendPlanarTestPointLight(scene, -1.4F, 0.0F, hbg::Vec4{1.0F, 0.55F, 0.20F, 1.0F}, 0.4F,
                               3.5F, 0, 0, 0xffffU);
    scene.planarLightStyles[0].enabled = true;
    scene.planarLightStyles[0].blendMode = hbg::render::PlanarLightBlendMode::Additive;
    scene.bounds.min = hbg::Vec3{-3.3F, -1.5F, -0.5F};
    scene.bounds.max = hbg::Vec3{3.3F, 1.5F, 0.5F};
}

void buildPlanarStylesScene(hbg::render::RenderScene& scene) {
    scene.sourcePath = "planar_styles";
    const int imageIndex = appendPlanarWhiteImage(scene);
    appendPlanarTestSprite(scene, imageIndex, 0.0F, 0.0F, 6.0F, 2.6F, 0, 0,
                           hbg::Vec4{0.40F, 0.40F, 0.40F, 1.0F});
    appendPlanarTestGlobalLight(scene, hbg::Vec4{0.05F, 0.06F, 0.08F, 1.0F}, 1.0F, 0, 0);
    appendPlanarTestGlobalLight(scene, hbg::Vec4{0.60F, 0.50F, 0.45F, 1.0F}, 1.0F, 1, 0);
    appendPlanarTestGlobalLight(scene, hbg::Vec4{0.04F, 0.03F, 0.02F, 1.0F}, 1.0F, 2, 0);
    appendPlanarTestGlobalLight(scene, hbg::Vec4{0.06F, 0.02F, 0.10F, 1.0F}, 1.0F, 3, 0);
    appendPlanarTestPointLight(scene, -1.5F, 0.0F, hbg::Vec4{1.0F, 0.60F, 0.25F, 1.0F}, 0.35F,
                               3.2F, 0, 0, 0xffffU);
    scene.planarLightStyles[0].enabled = true;
    scene.planarLightStyles[0].blendMode = hbg::render::PlanarLightBlendMode::Additive;
    scene.planarLightStyles[1].enabled = true;
    scene.planarLightStyles[1].blendMode = hbg::render::PlanarLightBlendMode::Multiply;
    scene.planarLightStyles[2].enabled = true;
    scene.planarLightStyles[2].blendMode = hbg::render::PlanarLightBlendMode::Subtractive;
    scene.planarLightStyles[3].enabled = true;
    scene.planarLightStyles[3].blendMode = hbg::render::PlanarLightBlendMode::Additive;
    scene.bounds.min = hbg::Vec3{-3.3F, -1.5F, -0.5F};
    scene.bounds.max = hbg::Vec3{3.3F, 1.5F, 0.5F};
}

void buildPlanarLayersScene(hbg::render::RenderScene& scene) {
    scene.sourcePath = "planar_layers";
    const int imageIndex = appendPlanarWhiteImage(scene);
    appendPlanarTestSprite(scene, imageIndex, -1.5F, 0.0F, 2.4F, 2.4F, 0, 0,
                           hbg::Vec4{0.6F, 0.6F, 0.6F, 1.0F}, 0x0001U);
    appendPlanarTestSprite(scene, imageIndex, 1.5F, 0.0F, 2.4F, 2.4F, 1, 0,
                           hbg::Vec4{0.6F, 0.6F, 0.6F, 1.0F}, 0x0002U);
    appendPlanarTestGlobalLight(scene, hbg::Vec4{0.10F, 0.10F, 0.10F, 1.0F}, 1.0F, 0, 0);
    appendPlanarTestGlobalLight(scene, hbg::Vec4{0.10F, 0.10F, 0.10F, 1.0F}, 1.0F, 0, 1);
    appendPlanarTestPointLight(scene, -1.5F, 0.0F, hbg::Vec4{1.0F, 0.18F, 0.12F, 1.0F}, 1.0F,
                               3.0F, 0, 0, 0x0001U);
    appendPlanarTestPointLight(scene, 1.5F, 0.0F, hbg::Vec4{0.12F, 0.35F, 1.0F, 1.0F}, 1.0F,
                               3.0F, 0, 1, 0x0002U);
    scene.planarLightStyles[0].enabled = true;
    scene.planarLightStyles[0].blendMode = hbg::render::PlanarLightBlendMode::Additive;
    scene.bounds.min = hbg::Vec3{-3.2F, -1.5F, -0.5F};
    scene.bounds.max = hbg::Vec3{3.2F, 1.5F, 0.5F};
}

void buildPlanarCookieScene(hbg::render::RenderScene& scene) {
    scene.sourcePath = "planar_cookie";
    const int receiverImage = appendPlanarWhiteImage(scene);
    std::vector<std::uint8_t> cookiePixels(8U * 8U * 4U);
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            const bool bright = ((x / 2) + (y / 2)) % 2 == 0;
            const std::uint8_t value = bright ? 255U : 40U;
            const std::size_t index = (static_cast<std::size_t>(y) * 8U + static_cast<std::size_t>(x)) * 4U;
            cookiePixels[index + 0U] = value;
            cookiePixels[index + 1U] = value;
            cookiePixels[index + 2U] = value;
            cookiePixels[index + 3U] = bright ? 255U : 90U;
        }
    }
    const int cookieImage =
        appendPlanarImage(scene, "planar-test-cookie", 8, 8, std::move(cookiePixels));
    appendPlanarTestSprite(scene, receiverImage, 0.0F, 0.0F, 6.0F, 2.6F, 0, 0,
                           hbg::Vec4{0.5F, 0.5F, 0.5F, 1.0F});
    appendPlanarTestGlobalLight(scene, hbg::Vec4{0.08F, 0.08F, 0.08F, 1.0F}, 1.0F, 0, 0);

    hbg::render::PlanarLight point;
    point.shape = hbg::render::PlanarLightShape::Point;
    point.world = planarOffset(-1.5F, 0.0F);
    point.color = hbg::Vec4{1.0F, 0.78F, 0.45F, 1.0F};
    point.intensity = 0.8F;
    point.falloffIntensity = 0.5F;
    point.falloffDistance = 0.5F;
    point.pointOuterRadius = 3.4F;
    point.cookieImageIndex = cookieImage;
    point.cookieUvRect = hbg::Vec4{0.0F, 0.0F, 1.0F, 1.0F};
    point.blendStyle = 0;
    point.shadowsEnabled = false;
    point.targetSortingLayers[0] = 0;
    point.targetSortingLayerCount = 1;
    point.lightLayerMask = 0xffffU;
    const hbg::render::PlanarLightMesh pointMesh = hbg::render::buildPlanarPointLightMesh(point);
    hbg::render::appendPlanarLightMesh(scene, point, pointMesh);
    scene.planarLights.push_back(point);

    hbg::render::PlanarLight sprite;
    sprite.shape = hbg::render::PlanarLightShape::Sprite;
    sprite.world = planarOffset(1.6F, 0.0F);
    sprite.color = hbg::Vec4{0.45F, 0.65F, 1.0F, 1.0F};
    sprite.intensity = 0.9F;
    sprite.blendStyle = 0;
    sprite.lightOrder = 1;
    sprite.cookieImageIndex = cookieImage;
    sprite.cookieUvRect = hbg::Vec4{0.0F, 0.0F, 1.0F, 1.0F};
    sprite.shadowsEnabled = false;
    sprite.targetSortingLayers[0] = 0;
    sprite.targetSortingLayerCount = 1;
    sprite.lightLayerMask = 0xffffU;
    const hbg::render::PlanarLightMesh spriteMesh =
        hbg::render::buildPlanarSpriteLightMesh(hbg::Vec2{2.4F, 1.8F}, hbg::Vec2{0.5F, 0.5F},
                                                sprite.cookieUvRect);
    hbg::render::appendPlanarLightMesh(scene, sprite, spriteMesh);
    scene.planarLights.push_back(sprite);

    scene.planarLightStyles[0].enabled = true;
    scene.planarLightStyles[0].blendMode = hbg::render::PlanarLightBlendMode::Additive;
    scene.bounds.min = hbg::Vec3{-3.2F, -1.5F, -0.5F};
    scene.bounds.max = hbg::Vec3{3.2F, 1.5F, 0.5F};
}

void buildPlanarNormalScene(hbg::render::RenderScene& scene) {
    scene.sourcePath = "planar_normal";
    const int receiverImage = appendPlanarWhiteImage(scene);
    std::vector<std::uint8_t> normalPixels(8U * 8U * 4U);
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            const float nx = (static_cast<float>(x) / 7.0F) * 1.6F - 0.8F;
            const float ny = 0.15F;
            const float nz = std::sqrt(std::max(1.0F - nx * nx - ny * ny, 0.0F));
            const std::size_t index = (static_cast<std::size_t>(y) * 8U + static_cast<std::size_t>(x)) * 4U;
            normalPixels[index + 0U] = static_cast<std::uint8_t>((nx * 0.5F + 0.5F) * 255.0F);
            normalPixels[index + 1U] = static_cast<std::uint8_t>((ny * 0.5F + 0.5F) * 255.0F);
            normalPixels[index + 2U] = static_cast<std::uint8_t>((nz * 0.5F + 0.5F) * 255.0F);
            normalPixels[index + 3U] = 255U;
        }
    }
    const int normalImage =
        appendPlanarImage(scene, "planar-test-normal", 8, 8, std::move(normalPixels));
    appendPlanarTestSprite(scene, receiverImage, 0.0F, 0.0F, 6.0F, 2.6F, 0, 0,
                           hbg::Vec4{0.55F, 0.55F, 0.55F, 1.0F});
    hbg::render::Sprite& receiver = scene.sprites.back();
    receiver.normalImageIndex = normalImage;
    receiver.normalMapStrength = 1.0F;
    appendPlanarTestGlobalLight(scene, hbg::Vec4{0.06F, 0.06F, 0.06F, 1.0F}, 1.0F, 0, 0);

    hbg::render::PlanarLight point;
    point.shape = hbg::render::PlanarLightShape::Point;
    point.world = planarOffset(-2.0F, 0.0F);
    point.color = hbg::Vec4{1.0F, 0.65F, 0.30F, 1.0F};
    point.intensity = 0.9F;
    point.falloffIntensity = 0.5F;
    point.falloffDistance = 0.5F;
    point.pointOuterRadius = 4.0F;
    point.blendStyle = 0;
    point.useNormalMap = true;
    point.normalMapDistance = 2.5F;
    point.shadowsEnabled = false;
    point.targetSortingLayers[0] = 0;
    point.targetSortingLayerCount = 1;
    point.lightLayerMask = 0xffffU;
    const hbg::render::PlanarLightMesh mesh = hbg::render::buildPlanarPointLightMesh(point);
    hbg::render::appendPlanarLightMesh(scene, point, mesh);
    scene.planarLights.push_back(point);

    scene.planarLightStyles[0].enabled = true;
    scene.planarLightStyles[0].blendMode = hbg::render::PlanarLightBlendMode::Additive;
    scene.bounds.min = hbg::Vec3{-3.3F, -1.5F, -0.5F};
    scene.bounds.max = hbg::Vec3{3.3F, 1.5F, 0.5F};
}

void buildPlanarCoexistScene(hbg::render::RenderScene& scene) {
    buildScene(scene);
    scene.sourcePath = "planar_coexist";
    scene.materials[0].type = hbg::asset::MaterialType::Lit;
    scene.materials[0].baseColorFactor = hbg::Vec4{0.55F, 0.62F, 0.72F, 1.0F};

    hbg::render::Light light;
    light.name = "coexist_3d_point";
    light.type = hbg::render::LightType::Point;
    light.world = planarOffset(0.0F, 0.0F, 3.0F);
    light.color = hbg::Vec3{1.0F, 0.8F, 0.55F};
    light.intensity = 2.0F;
    light.range = 12.0F;
    scene.lights.push_back(light);

    const int imageIndex = appendPlanarWhiteImage(scene);
    appendPlanarTestSprite(scene, imageIndex, 2.2F, 0.0F, 2.0F, 2.0F, 0, 0,
                           hbg::Vec4{0.45F, 0.7F, 1.0F, 1.0F});
    appendPlanarTestGlobalLight(scene, hbg::Vec4{0.06F, 0.08F, 0.12F, 1.0F}, 1.0F, 0, 0);
    appendPlanarTestPointLight(scene, 2.2F, 0.0F, hbg::Vec4{1.0F, 0.4F, 0.15F, 1.0F}, 0.5F,
                               2.5F, 0, 0, 0xffffU);
    scene.planarLightStyles[0].enabled = true;
    scene.planarLightStyles[0].blendMode = hbg::render::PlanarLightBlendMode::Additive;
    scene.bounds.min = hbg::Vec3{-1.0F, -1.0F, -1.0F};
    scene.bounds.max = hbg::Vec3{3.2F, 1.0F, 1.0F};
}

void buildPlanarVolumeScene(hbg::render::RenderScene& scene) {
buildPlanarShadowScene(scene);
    scene.sourcePath = "planar_volume";
    scene.planarLightStyles[0].enabled = false;
    scene.sprites[0].color = hbg::Vec4{0.22F, 0.22F, 0.24F, 1.0F};

    hbg::render::PlanarLight& point = scene.planarLights[0];
    point.volumetricEnabled = true;
    point.volumeIntensity = 0.35F;
    point.volumetricShadowsEnabled = true;
    point.shadowVolumeIntensity = 0.8F;

    hbg::render::PlanarLight freeform;
    freeform.shape = hbg::render::PlanarLightShape::Freeform;
    freeform.world = hbg::Mat4::identity();
    freeform.world.values[12] = 1.55F;
    freeform.world.values[13] = -0.05F;
    freeform.color = hbg::Vec4{0.35F, 0.62F, 1.0F, 1.0F};
    freeform.intensity = 0.9F;
    freeform.falloffIntensity = 0.45F;
    freeform.falloffDistance = 0.35F;
    freeform.blendStyle = 0;
    freeform.lightOrder = 1;
    freeform.volumetricEnabled = true;
    freeform.volumeIntensity = 0.55F;
    freeform.shadowsEnabled = false;
    freeform.volumetricShadowsEnabled = false;
    freeform.targetSortingLayers[0] = 0;
    freeform.targetSortingLayerCount = 1;
    freeform.lightLayerMask = 0xffffU;

    const std::vector<hbg::Vec2> shapePath = {
        hbg::Vec2{-0.9F, -0.7F}, hbg::Vec2{0.9F, -0.7F},
        hbg::Vec2{0.9F, 0.7F},   hbg::Vec2{-0.9F, 0.7F},
    };
    const hbg::render::PlanarLightMesh mesh =
        hbg::render::buildPlanarFreeformLightMesh(shapePath, freeform.falloffDistance);
    hbg::render::appendPlanarLightMesh(scene, freeform, mesh);
    scene.planarLights.push_back(freeform);

    scene.bounds.min = hbg::Vec3{-3.2F, -1.6F, -0.5F};
    scene.bounds.max = hbg::Vec3{3.2F, 1.6F, 0.5F};
}

void buildReferenceScene(hbg::render::RenderScene& scene) {
    scene.sourcePath = "reference";
    scene.meshes.push_back(makeCubeMesh());

    hbg::asset::Material material;
    material.name = "default";
    scene.materials.push_back(std::move(material));

    scene.bounds.min = hbg::Vec3(-2.0f, -0.5f, -0.5f);
    scene.bounds.max = hbg::Vec3(2.0f, 0.5f, 0.5f);
}

hbg::Mat4 translationMatrix(const float x, const float y, const float z) {
    hbg::Mat4 matrix = hbg::Mat4::identity();
    matrix.values[12] = x;
    matrix.values[13] = y;
    matrix.values[14] = z;
    return matrix;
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
#if defined(HBN_HAS_ANIM_CONVERTER)
    anim::converter::SkeletonAsset humanoidSkeleton;
    if (options.humanoidScene) {
        std::string skeletonError;
        if (!anim::converter::loadSkeletonFile(options.humanoidSkeletonPath, humanoidSkeleton,
                                               skeletonError)) {
            std::fprintf(stderr, "humanoid skeleton load failed: %s\n", skeletonError.c_str());
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
    }
#endif
    hbg::render::RenderScene scene;
    if (options.referenceScene) {
        buildReferenceScene(scene);
    } else if (options.skinScene) {
        buildSkinScene(scene);
    } else if (options.animatedScene) {
        buildAnimatedScene(scene);
    } else if (options.animatedSparseScene) {
        buildAnimatedSparseScene(scene);
#if defined(HBN_HAS_ANIM_CONVERTER)
    } else if (options.humanoidScene) {
        std::string meshError;
        if (!buildHumanoidScene(scene, humanoidSkeleton, options.humanoidMeshPath, &meshError)) {
            std::fprintf(stderr, "humanoid mesh load failed: %s\n", meshError.c_str());
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
#endif
    } else if (options.morphScene || options.animatedMorphScene) {
        buildMorphScene(scene);
    } else if (options.cookieScene) {
        buildCookieScene(scene);
    } else if (options.planarShadowScene) {
        buildPlanarShadowScene(scene);
    } else if (options.planarVolumeScene) {
        buildPlanarVolumeScene(scene);
    } else if (options.planarLightScene) {
        buildPlanarLightScene(scene);
    } else if (options.planarStylesScene) {
        buildPlanarStylesScene(scene);
    } else if (options.planarLayersScene) {
        buildPlanarLayersScene(scene);
    } else if (options.planarCookieScene) {
        buildPlanarCookieScene(scene);
    } else if (options.planarNormalScene) {
        buildPlanarNormalScene(scene);
    } else if (options.planarCoexistScene) {
        buildPlanarCoexistScene(scene);
    } else {
        buildScene(scene);
    }

    hbn::World world;
    hbn::render::installDebugDraw(world);
    std::string error;

    const bool planarScene = options.planarShadowScene || options.planarVolumeScene ||
                             options.planarLightScene || options.planarStylesScene ||
                             options.planarLayersScene || options.planarCookieScene ||
                             options.planarNormalScene;
    const bool secondaryScene = options.flagScene || options.capeScene;
    const std::size_t renderableCount = planarScene || secondaryScene ? 0
                                        : options.referenceScene ? kReferencePositions.size()
                                        : (options.cullingScene || options.layerScene) ? 2
                                                                                       : 1;
    const std::size_t visibleCount =
        planarScene || secondaryScene ? 0
        : (options.cullingScene || options.layerScene) ? 1
                                                       : renderableCount;
    const bool hasAnimation = options.animatedScene || options.animatedMorphScene ||
                              options.animatedSparseScene || options.humanoidScene;
    hbn::asset::AssetGuid animatedClipGuid;
    std::vector<std::uint8_t> animatedClipBytes;
#if defined(HBN_HAS_ANIM)
    if (hasAnimation) {
#if defined(HBN_HAS_ANIM_CONVERTER)
        if (options.humanoidScene) {
            std::ifstream file(options.humanoidClipPath, std::ios::binary);
            if (!file) {
                std::fprintf(stderr, "humanoid clip open failed: %s\n",
                             options.humanoidClipPath.c_str());
                window.shutdown();
                hbg::log::shutdown();
                return 1;
            }
            animatedClipBytes.assign(std::istreambuf_iterator<char>(file),
                                     std::istreambuf_iterator<char>());
            if (animatedClipBytes.empty()) {
                std::fprintf(stderr, "humanoid clip is empty: %s\n",
                             options.humanoidClipPath.c_str());
                window.shutdown();
                hbg::log::shutdown();
                return 1;
            }
        } else
#endif
        {
            anim::BoneLocalClip clip;
            clip.length = 1.0f;
            clip.looping = false;
            if (options.animatedSparseScene) {
                constexpr std::array<float, kAnimatedSparseBoneCount> kSparseOffsets{
                    -0.9f, 0.7f, -0.5f, 0.9f, -0.9f, 0.5f, -0.7f, 0.9f};
                for (std::size_t bone = 0; bone < kAnimatedSparseBoneCount; ++bone) {
                    anim::BoneChannel channel;
                    channel.boneIndex = static_cast<std::int32_t>(bone);
                    channel.hasPosition = 1;
                    channel.position[0].keys = {
                        anim::Keyframe{0.0f, 0.0f, 0.0f, 0.0f},
                        anim::Keyframe{1.0f, kSparseOffsets[bone], 0.0f, 0.0f},
                    };
                    clip.channels.push_back(channel);
                }
            } else {
                anim::Skeleton source;
                (void)source.addBone(anim::hashString("Root"), -1, anim::Transform::identity());
                anim::BoneChannel channel;
                channel.boneIndex = 0;
                channel.hasPosition = 1;
                channel.position[0].keys = {
                    anim::Keyframe{0.0f, 0.0f, 0.0f, 1.0f},
                    anim::Keyframe{1.0f, 1.0f, 1.0f, 0.0f},
                };
                clip.channels.push_back(channel);
                anim::PropertyChannel morphProperty;
                morphProperty.path = anim::hashString("Mesh");
                morphProperty.attribute = anim::hashString("Shift");
                morphProperty.curve.keys = {
                    anim::Keyframe{0.0f, 0.0f, 0.0f, 0.0f},
                    anim::Keyframe{1.0f, 1.0f, 0.0f, 0.0f},
                };
                clip.properties.push_back(morphProperty);
            }
            animatedClipBytes = anim::encodeClip(clip);
        }
        animatedClipGuid.bytes[0] = options.humanoidScene         ? 0x44
                                    : options.animatedSparseScene ? 0x43
                                                                  : 0x42;
        animatedClipGuid.bytes[15] = 0x5a;
    }
#endif
    if (options.animatedSparseScene) {
        std::array<hbn::PersistentId, kAnimatedSparseBoneCount> joints;
        for (std::size_t index = 0; index < kAnimatedSparseBoneCount; ++index) {
            const float y = animatedSparseBoneY(index);
            joints[index] =
                world.commands().create({}, [&world, index, y](const entt::entity entity) {
                    hbn::LocalTransform local;
                    local.position.y = y;
                    world.registry().emplace<hbn::LocalTransform>(entity, local);
                    hbn::components::LocalToWorld transform;
                    transform.value = translationMatrix(0.0f, y, 0.0f);
                    world.registry().emplace<hbn::components::LocalToWorld>(entity, transform);
                    world.registry().emplace<hbn::Name>(entity,
                                                        hbn::Name{"Bone" + std::to_string(index)});
                });
        }
        world.commands().create(
            {}, [&world, joints, animatedClipGuid](const entt::entity renderable) {
                hbn::components::LocalToWorld transform;
                transform.value = hbn::Mat4::identity();
                world.registry().emplace<hbn::components::LocalToWorld>(renderable, transform);
                hbn::components::RenderBounds bounds;
                bounds.value.min = hbg::Vec3(-1.5f, -1.7f, -0.5f);
                bounds.value.max = hbg::Vec3(1.5f, 1.7f, 0.5f);
                world.registry().emplace<hbn::components::RenderBounds>(renderable, bounds);
                world.registry().emplace<hbn::components::MaterialMeshInfo>(
                    renderable, hbn::components::MaterialMeshInfo::fromArrayIndices(0, 0));
                hbn::SkinBinding skin;
                skin.joints.assign(joints.begin(), joints.end());
                skin.inverseBindMatrices.reserve(joints.size());
                for (std::size_t index = 0; index < joints.size(); ++index) {
                    skin.inverseBindMatrices.push_back(
                        translationMatrix(0.0f, -animatedSparseBoneY(index), 0.0f));
                }
                world.registry().emplace<hbn::SkinBinding>(renderable, std::move(skin));
                hbn::AnimationPlayer player;
                player.clips = {animatedClipGuid};
                player.speed = 6.0f;
                world.registry().emplace<hbn::AnimationPlayer>(renderable, std::move(player));
            });
        world.commands().flush(world.registry());
#if defined(HBN_HAS_ANIM_CONVERTER)
    } else if (options.humanoidScene) {
        const auto& bones = humanoidSkeleton.skeleton.bones;
        std::vector<hbn::PersistentId> joints;
        joints.reserve(bones.size());
        for (std::size_t index = 0; index < bones.size(); ++index) {
            const anim::Bone& bone = bones[index];
            const hbn::PersistentId parent = bone.parent >= 0
                                                 ? joints[static_cast<std::size_t>(bone.parent)]
                                                 : hbn::PersistentId{};
            const hbn::PersistentId joint = world.commands().create(
                parent, [&world, &bone, &humanoidSkeleton, index](const entt::entity entity) {
                    hbn::LocalTransform local;
                    local.position = toEngine(bone.restLocal.translation);
                    local.rotation = toEngine(bone.restLocal.rotation);
                    local.scale = toEngine(bone.restLocal.scale);
                    world.registry().emplace<hbn::LocalTransform>(entity, local);
                    hbn::components::LocalToWorld transform;
                    transform.value = hbn::Mat4::identity();
                    world.registry().emplace<hbn::components::LocalToWorld>(entity, transform);
                    world.registry().emplace<hbn::Name>(
                        entity, hbn::Name{humanoidSkeleton.boneNames[index]});
                });
            joints.push_back(joint);
        }
        world.commands().create(
            {}, [&world, &bones, joints, animatedClipGuid, &scene](const entt::entity renderable) {
                hbn::components::LocalToWorld transform;
                transform.value = hbn::Mat4::identity();
                world.registry().emplace<hbn::components::LocalToWorld>(renderable, transform);
                hbn::components::RenderBounds bounds;
                bounds.value.min = scene.bounds.min;
                bounds.value.max = scene.bounds.max;
                world.registry().emplace<hbn::components::RenderBounds>(renderable, bounds);
                world.registry().emplace<hbn::components::MaterialMeshInfo>(
                    renderable, hbn::components::MaterialMeshInfo::fromArrayIndices(0, 0));
                hbn::SkinBinding skin;
                skin.joints = joints;
                skin.inverseBindMatrices.reserve(bones.size());
                for (const anim::Bone& bone : bones) {
                    skin.inverseBindMatrices.push_back(toEngine(bone.inverseBind));
                }
                world.registry().emplace<hbn::SkinBinding>(renderable, std::move(skin));
                hbn::AnimationPlayer player;
                player.clips = {animatedClipGuid};
                player.speed = 1.0f;
                world.registry().emplace<hbn::AnimationPlayer>(renderable, std::move(player));
            });
        world.commands().flush(world.registry());
#endif
    } else if (options.skinScene || options.animatedScene) {
        const hbn::PersistentId jointId =
            world.commands().create({}, [&world](const entt::entity entity) {
                hbn::LocalTransform local;
                local.position.y = 1.0f;
                world.registry().emplace<hbn::LocalTransform>(entity, local);
                hbn::components::LocalToWorld transform;
                transform.value = hbn::Mat4::identity();
                transform.value.values[13] = 1.0f;
                world.registry().emplace<hbn::components::LocalToWorld>(entity, transform);
                world.registry().emplace<hbn::Name>(entity, hbn::Name{"Root"});
            });
        world.commands().create(
            {}, [&world, jointId, animatedClipGuid](const entt::entity renderable) {
                hbn::components::LocalToWorld transform;
                transform.value = hbn::Mat4::identity();
                world.registry().emplace<hbn::components::LocalToWorld>(renderable, transform);
                hbn::components::RenderBounds bounds;
                bounds.value.min = hbg::Vec3(-0.5f, -0.5f, -0.5f);
                bounds.value.max = hbg::Vec3(0.5f, 0.5f, 0.5f);
                world.registry().emplace<hbn::components::RenderBounds>(renderable, bounds);
                world.registry().emplace<hbn::components::MaterialMeshInfo>(
                    renderable, hbn::components::MaterialMeshInfo::fromArrayIndices(0, 0));
                hbn::SkinBinding skin;
                skin.joints = {jointId};
                skin.inverseBindMatrices = {hbn::Mat4::identity()};
                world.registry().emplace<hbn::SkinBinding>(renderable, std::move(skin));
                if (animatedClipGuid.valid()) {
                    hbn::AnimationPlayer player;
                    player.clips = {animatedClipGuid};
                    player.speed = 12.0f;
                    world.registry().emplace<hbn::AnimationPlayer>(renderable, std::move(player));
                    hbn::MorphWeights morph;
                    morph.weights = {0.0f};
                    morph.targetNames = {"Shift"};
                    world.registry().emplace<hbn::MorphWeights>(renderable, std::move(morph));
                    hbn::components::BlendShapeWeights blend;
                    blend.count = 1;
                    blend.values[0] = 0.0f;
                    world.registry().emplace<hbn::components::BlendShapeWeights>(renderable, blend);
                }
            });
        world.commands().flush(world.registry());
    } else {
        for (std::size_t index = 0; index < renderableCount; ++index) {
            const float x = options.referenceScene ? kReferencePositions[index]
                            : (options.cullingScene || options.layerScene)
                                ? (index == 0 ? -1.2f : (options.cullingScene ? 4.0f : 1.2f))
                                : 0.0f;
            const entt::entity renderable = world.registry().create();
            hbn::components::LocalToWorld transform;
            transform.value = translationMatrix(x, 0.0f, 0.0f);
            world.registry().emplace<hbn::components::LocalToWorld>(renderable, transform);
            hbn::components::RenderBounds bounds;
            bounds.value.min = hbg::Vec3(x - 0.5f, -0.5f, -0.5f);
            bounds.value.max = hbg::Vec3(x + 0.5f, 0.5f, 0.5f);
            world.registry().emplace<hbn::components::RenderBounds>(renderable, bounds);
            world.registry().emplace<hbn::components::MaterialMeshInfo>(
                renderable, hbn::components::MaterialMeshInfo::fromArrayIndices(0, 0));
            if (options.layerScene) {
                hbn::components::RenderFilterSettings filter;
                filter.layer = static_cast<std::int32_t>(index);
                world.registry().emplace<hbn::components::RenderFilterSettings>(renderable, filter);
            }
            if (options.morphScene) {
                hbn::components::BlendShapeWeights weights;
                weights.count = 1;
                weights.values[0] = 1.0f;
                world.registry().emplace<hbn::components::BlendShapeWeights>(renderable, weights);
            }
            if (options.animatedMorphScene && animatedClipGuid.valid()) {
                hbn::AnimationPlayer player;
                player.clips = {animatedClipGuid};
                player.speed = 6.0f;
                world.registry().emplace<hbn::AnimationPlayer>(renderable, std::move(player));
                hbn::MorphWeights morph;
                morph.weights = {0.0f};
                morph.targetNames = {"Shift"};
                world.registry().emplace<hbn::MorphWeights>(renderable, std::move(morph));
                hbn::components::BlendShapeWeights blend;
                blend.count = 1;
                blend.values[0] = 0.0f;
                world.registry().emplace<hbn::components::BlendShapeWeights>(renderable, blend);
            }
        }
    }

    hbn::scene::AnimatorSystem animator;
    if (hasAnimation) {
        const std::span<const std::byte> clipBytes(
            reinterpret_cast<const std::byte*>(animatedClipBytes.data()), animatedClipBytes.size());
        if (!animator.decodeClip(animatedClipGuid, clipBytes, &error)) {
            std::fprintf(stderr, "animated clip decode failed: %s\n", error.c_str());
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
    }

    const entt::entity cameraEntity = world.registry().create();
    hbn::Camera camera;
    camera.aspect = static_cast<float>(width) / static_cast<float>(height);
    camera.yfov = 1.0f;
    camera.nearClip = 0.1f;
    camera.farClip = 100.0f;
    camera.cullingMask = options.layerScene ? 0x00000001U : 0xffffffffU;
    camera.clearColor = hbn::Vec4{0.0627f, 0.0627f, 0.0941f, 1.0f};
    world.registry().emplace<hbn::Camera>(cameraEntity, camera);
    world.registry().emplace<hbn::Name>(cameraEntity, hbn::Name{"main"});
    hbn::components::LocalToWorld cameraTransform;
    const bool skinnedScene = options.skinScene || options.animatedScene ||
                              options.animatedSparseScene || options.humanoidScene;
    const hbg::Vec3 cameraPosition = options.humanoidScene         ? hbg::Vec3(0.0f, 1.0f, 3.2f)
                                     : options.animatedSparseScene ? hbg::Vec3(0.0f, 0.0f, 4.5f)
                                     : skinnedScene                ? hbg::Vec3(0.0f, 1.3f, 4.0f)
                                     : options.referenceScene      ? hbg::Vec3(0.0f, 1.5f, 6.0f)
                                                                   : hbg::Vec3(0.0f, 0.0f, 3.0f);
    const hbg::Vec3 cameraTarget = options.humanoidScene         ? hbg::Vec3(0.0f, 1.0f, 0.0f)
                                   : options.animatedSparseScene ? hbg::Vec3(0.0f, 0.0f, 0.0f)
                                   : skinnedScene                ? hbg::Vec3(0.0f, 0.9f, 0.0f)
                                                                 : hbg::Vec3(0.0f, 0.0f, 0.0f);
    cameraTransform.value =
        hbg::inverse(hbg::lookAtRH(cameraPosition, cameraTarget, hbg::Vec3(0.0f, 1.0f, 0.0f)));
    world.registry().emplace<hbn::components::LocalToWorld>(cameraEntity, cameraTransform);

    const entt::entity lightEntity = world.registry().create();
    hbn::Light light;
    const bool litReference = options.referenceScene || skinnedScene || options.morphScene ||
                              options.animatedMorphScene || options.cookieScene;
    const bool cookieLight = options.cookieScene;
    light.type = cookieLight ? hbn::LightType::Spot : hbn::LightType::Directional;
    light.color = litReference ? hbg::Vec3(1.0f, 0.95f, 0.9f) : hbg::Vec3(1.0f, 0.9f, 0.8f);
    light.intensity = cookieLight ? 30.0f : (litReference ? 4.0f : 2.0f);
    light.range = cookieLight ? 12.0f : 10.0f;
    light.innerConeAngle = 0.15f;
    light.outerConeAngle = 0.75f;
    light.castShadows = litReference && !cookieLight;
    light.shadowConfigured = litReference && !cookieLight;
    world.registry().emplace<hbn::Light>(lightEntity, light);
    world.registry().emplace<hbn::Name>(lightEntity, hbn::Name{cookieLight ? "spot" : "sun"});
    hbn::components::LocalToWorld lightTransform;
    lightTransform.value = hbn::Mat4::identity();
    if (cookieLight) {
        lightTransform.value = hbg::inverse(hbg::lookAtRH(
            hbg::Vec3(0.0f, 0.5f, 2.0f), hbg::Vec3(0.0f, 0.0f, 0.0f), hbg::Vec3(0.0f, 1.0f, 0.0f)));
    }
    world.registry().emplace<hbn::components::LocalToWorld>(lightEntity, lightTransform);

    hbn::scene::CameraPipeline cameraPipeline;
    hbn::scene::LightSyncSystem lightSync;
    if (!cameraPipeline.update(world, scene, 0.0f, &error) ||
        !lightSync.update(world, scene, &error) || cameraPipeline.sync().stats().synced != 1 ||
        lightSync.stats().synced != 1 || cameraPipeline.rigStats().active != 0 ||
        scene.cameras.empty() || scene.lights.empty() ||
        cameraPipeline.sync().activeCamera() == nullptr) {
        std::fprintf(stderr, "ECS camera/light sync failed: %s\n", error.c_str());
        window.shutdown();
        hbg::log::shutdown();
        return 1;
    }
    if (options.cookieScene) {
        hbg::render::Light& spot = scene.lights.front();
        spot.cookieMode = hbg::render::LightCookieMode::Clamp;
        spot.cookieType = hbg::render::LightCookieType::Spot2D;
        spot.cookieNativeWidth = 8;
        spot.cookieNativeHeight = 8;
        spot.cookieNative.assign(64, 0.0f);
        for (std::uint32_t y = 0; y < 8; ++y) {
            for (std::uint32_t x = 0; x < 8; ++x) {
                const float value = ((x / 2U) + (y / 2U)) % 2U == 0 ? 1.0f : 0.1f;
                spot.cookieSamples[static_cast<std::size_t>(y) * 8 + x] = value;
                spot.cookieNative[static_cast<std::size_t>(y) * 8 + x] = value;
            }
        }
        spot.iesSamples = {1.0f, 0.9f, 0.7f, 0.4f, 0.15f, 0.0f, 0.0f, 0.0f};
        spot.iesCut = 0.5f;
        spot.hasIes = true;
    }

    if (options.spriteScene || options.spriteAlphaScene || options.spriteSkinScene ||
        options.spriteMaskScene) {
        hbg::asset::ImageAsset image;
        image.name = "sprite-nine-slice";
        image.width = 16;
        image.height = 16;
        image.format = hbg::gfx::TextureFormat::RGBA8;
        image.pixels.resize(16U * 16U * 4U);
        for (std::uint32_t y = 0; y < 16; ++y) {
            for (std::uint32_t x = 0; x < 16; ++x) {
                const bool borderX = x < 4U || x >= 12U;
                const bool borderY = y < 4U || y >= 12U;
                const bool checker = ((x / 2U) + (y / 2U)) % 2U == 0U;
                const std::uint8_t red =
                    borderX && borderY ? 230U : (borderX || borderY ? 60U : (checker ? 70U : 40U));
                const std::uint8_t green =
                    borderX && borderY ? 60U : (borderX || borderY ? 200U : (checker ? 120U : 80U));
                const std::uint8_t blue =
                    borderX && borderY ? 60U
                                       : (borderX || borderY ? 100U : (checker ? 240U : 170U));
                const std::size_t index = (static_cast<std::size_t>(y) * 16U + x) * 4U;
                image.pixels[index + 0U] = red;
                image.pixels[index + 1U] = green;
                image.pixels[index + 2U] = blue;
                image.pixels[index + 3U] = 255U;
            }
        }
        scene.images.push_back(std::move(image));
        scene.imageIds.push_back(1);
        const int imageIndex = static_cast<int>(scene.images.size() - 1);

        int alphaImageIndex = -1;
        if (options.spriteAlphaScene) {
            hbg::asset::ImageAsset alpha;
            alpha.name = "sprite-alpha-mask";
            alpha.width = 16;
            alpha.height = 16;
            alpha.format = hbg::gfx::TextureFormat::RGBA8;
            alpha.pixels.resize(16U * 16U * 4U);
            for (std::uint32_t y = 0; y < 16; ++y) {
                for (std::uint32_t x = 0; x < 16; ++x) {
                    const std::size_t index = (static_cast<std::size_t>(y) * 16U + x) * 4U;
                    const std::uint8_t value = x < 8U ? 0U : 255U;
                    alpha.pixels[index + 0U] = value;
                    alpha.pixels[index + 1U] = value;
                    alpha.pixels[index + 2U] = value;
                    alpha.pixels[index + 3U] = 255U;
                }
            }
            scene.images.push_back(std::move(alpha));
            scene.imageIds.push_back(2);
            alphaImageIndex = static_cast<int>(scene.images.size() - 1);
        }

        if (options.spriteMaskScene) {
            hbg::asset::ImageAsset maskImage;
            maskImage.name = "sprite-mask-alpha";
            maskImage.width = 16;
            maskImage.height = 16;
            maskImage.format = hbg::gfx::TextureFormat::RGBA8;
            maskImage.pixels.resize(16U * 16U * 4U);
            for (std::uint32_t y = 0; y < 16; ++y) {
                for (std::uint32_t x = 0; x < 16; ++x) {
                    const std::size_t index = (static_cast<std::size_t>(y) * 16U + x) * 4U;
                    const std::uint8_t alpha = x < 8U ? 255U : 0U;
                    maskImage.pixels[index + 0U] = 255U;
                    maskImage.pixels[index + 1U] = 255U;
                    maskImage.pixels[index + 2U] = 255U;
                    maskImage.pixels[index + 3U] = alpha;
                }
            }
            scene.images.push_back(std::move(maskImage));
            scene.imageIds.push_back(3);
            const int maskImageIndex = static_cast<int>(scene.images.size() - 1);
            const auto appendMaskSprite = [&](const hbg::Mat4& world, const hbg::Vec4& color,
                                              const hbg::render::SpriteMaskMode mode,
                                              const std::uint8_t depth, const bool source) {
                hbg::render::Sprite sprite;
                sprite.imageIndex = source ? maskImageIndex : imageIndex;
                sprite.uvRect = hbg::Vec4{0.0F, 0.0F, 1.0F, 1.0F};
                sprite.size = source ? hbg::Vec2{2.0F, 2.0F} : hbg::Vec2{1.8F, 0.8F};
                sprite.pivot = hbg::Vec2{0.5F, 0.5F};
                sprite.color = color;
                sprite.world = world;
                sprite.maskSource = source;
                sprite.maskCutoff = 0.5F;
                sprite.maskMode = mode;
                sprite.maskDepth = depth;
                sprite.customSortPosition = true;
                sprite.sortPosition = hbg::transformPoint(world, hbg::Vec3{0.0F, 0.0F, 0.0F});
                const float halfWidth = source ? 1.0F : 0.9F;
                const float halfHeight = source ? 1.0F : 0.4F;
                const hbg::Vec3 corners[4] = {
                    hbg::transformPoint(world, hbg::Vec3{-halfWidth, -halfHeight, 0.0F}),
                    hbg::transformPoint(world, hbg::Vec3{halfWidth, -halfHeight, 0.0F}),
                    hbg::transformPoint(world, hbg::Vec3{halfWidth, halfHeight, 0.0F}),
                    hbg::transformPoint(world, hbg::Vec3{-halfWidth, halfHeight, 0.0F}),
                };
                sprite.worldBounds.min = corners[0];
                sprite.worldBounds.max = corners[0];
                for (const hbg::Vec3& corner : corners) {
                    sprite.worldBounds.min.x = std::min(sprite.worldBounds.min.x, corner.x);
                    sprite.worldBounds.min.y = std::min(sprite.worldBounds.min.y, corner.y);
                    sprite.worldBounds.min.z = std::min(sprite.worldBounds.min.z, corner.z);
                    sprite.worldBounds.max.x = std::max(sprite.worldBounds.max.x, corner.x);
                    sprite.worldBounds.max.y = std::max(sprite.worldBounds.max.y, corner.y);
                    sprite.worldBounds.max.z = std::max(sprite.worldBounds.max.z, corner.z);
                }
                scene.sprites.push_back(sprite);
            };
            const auto maskWorld = translationMatrix(0.0F, 0.0F, 0.5F);
            appendMaskSprite(maskWorld, hbg::Vec4{1.0F, 1.0F, 1.0F, 1.0F},
                             hbg::render::SpriteMaskMode::None, 0, true);
            appendMaskSprite(translationMatrix(0.0F, 0.5F, 0.6F),
                             hbg::Vec4{1.0F, 0.35F, 0.35F, 1.0F},
                             hbg::render::SpriteMaskMode::VisibleInside, 1, false);
            appendMaskSprite(translationMatrix(0.0F, -0.5F, 0.6F),
                             hbg::Vec4{0.35F, 0.5F, 1.0F, 1.0F},
                             hbg::render::SpriteMaskMode::VisibleOutside, 1, false);
        }
        if (options.spriteSkinScene) {
            const hbg::Mat4 skinWorld = translationMatrix(0.0F, 0.0F, 0.5F);
            hbg::render::Sprite sprite;
            sprite.imageIndex = imageIndex;
            sprite.uvRect = hbg::Vec4{0.0F, 0.0F, 1.0F, 1.0F};
            sprite.size = hbg::Vec2{1.6F, 1.2F};
            sprite.pivot = hbg::Vec2{0.5F, 0.5F};
            sprite.color = hbg::Vec4{1.0F, 1.0F, 1.0F, 1.0F};
            sprite.world = skinWorld;
            sprite.customGeometry = true;
            const hbg::Vec3 local[4] = {
                hbg::Vec3{-0.95F, -0.55F, 0.0F},
                hbg::Vec3{0.95F, -0.55F, 0.0F},
                hbg::Vec3{0.55F, 0.75F, 0.0F},
                hbg::Vec3{-0.55F, 0.75F, 0.0F},
            };
            for (std::size_t corner = 0; corner < 4; ++corner) {
                sprite.vertices[corner] = hbg::transformPoint(skinWorld, local[corner]);
            }
            sprite.customSortPosition = true;
            sprite.sortPosition = hbg::transformPoint(skinWorld, hbg::Vec3{0.0F, 0.0F, 0.0F});
            sprite.worldBounds.min = sprite.vertices[0];
            sprite.worldBounds.max = sprite.vertices[0];
            for (const hbg::Vec3& corner : sprite.vertices) {
                sprite.worldBounds.min.x = std::min(sprite.worldBounds.min.x, corner.x);
                sprite.worldBounds.min.y = std::min(sprite.worldBounds.min.y, corner.y);
                sprite.worldBounds.min.z = std::min(sprite.worldBounds.min.z, corner.z);
                sprite.worldBounds.max.x = std::max(sprite.worldBounds.max.x, corner.x);
                sprite.worldBounds.max.y = std::max(sprite.worldBounds.max.y, corner.y);
                sprite.worldBounds.max.z = std::max(sprite.worldBounds.max.z, corner.z);
            }
            scene.sprites.push_back(sprite);
        } else if (!options.spriteMaskScene) {
            hbn::scene::SpriteGeometryDesc desc;
            desc.sourceRectPixels = hbn::Vec4{0.0F, 0.0F, 16.0F, 16.0F};
            desc.borderPixels = hbn::Vec4{4.0F, 4.0F, 4.0F, 4.0F};
            desc.pixelsPerUnit = 16.0F;
            desc.targetSize = hbn::Vec2{1.5F, 1.0F};
            desc.pivot = hbn::Vec2{0.5F, 0.5F};
            const auto appendGeometry = [&](const hbn::scene::SpriteGeometryDesc& geometryDesc,
                                            const float centerX) {
                const hbn::scene::SpriteGeometry geometry =
                    hbn::scene::buildSpriteGeometry(geometryDesc);
                const hbg::Mat4 world = translationMatrix(centerX, 0.0F, 0.5F);
                const hbg::Vec3 sortPosition = hbg::transformPoint(
                    world, hbg::Vec3{geometry.sortOffset.x, geometry.sortOffset.y, 0.0F});
                for (const hbn::scene::SpriteGeometryQuad& quad : geometry.quads) {
                    hbg::render::Sprite sprite;
                    sprite.imageIndex = imageIndex;
                    sprite.uvRect =
                        hbg::Vec4{quad.uvRect.x, quad.uvRect.y, quad.uvRect.z, quad.uvRect.w};
                    sprite.size = hbg::Vec2{quad.rect.z, quad.rect.w};
                    sprite.pivot =
                        hbg::Vec2{-quad.rect.x / quad.rect.z, -quad.rect.y / quad.rect.w};
                    sprite.color = hbg::Vec4{1.0F, 1.0F, 1.0F, 1.0F};
                    sprite.world = world;
                    if (alphaImageIndex >= 0) {
                        sprite.secondaryImageIndices[0] = alphaImageIndex;
                        sprite.secondaryMask = 1U;
                    }
                    sprite.customSortPosition = true;
                    sprite.sortPosition = sortPosition;
                    const float x0 = quad.rect.x;
                    const float x1 = quad.rect.x + quad.rect.z;
                    const float y0 = quad.rect.y;
                    const float y1 = quad.rect.y + quad.rect.w;
                    const hbg::Vec3 corners[4] = {
                        hbg::transformPoint(world, hbg::Vec3{x0, y0, 0.0F}),
                        hbg::transformPoint(world, hbg::Vec3{x1, y0, 0.0F}),
                        hbg::transformPoint(world, hbg::Vec3{x1, y1, 0.0F}),
                        hbg::transformPoint(world, hbg::Vec3{x0, y1, 0.0F}),
                    };
                    sprite.worldBounds.min = corners[0];
                    sprite.worldBounds.max = corners[0];
                    for (const hbg::Vec3& corner : corners) {
                        sprite.worldBounds.min.x = std::min(sprite.worldBounds.min.x, corner.x);
                        sprite.worldBounds.min.y = std::min(sprite.worldBounds.min.y, corner.y);
                        sprite.worldBounds.min.z = std::min(sprite.worldBounds.min.z, corner.z);
                        sprite.worldBounds.max.x = std::max(sprite.worldBounds.max.x, corner.x);
                        sprite.worldBounds.max.y = std::max(sprite.worldBounds.max.y, corner.y);
                        sprite.worldBounds.max.z = std::max(sprite.worldBounds.max.z, corner.z);
                    }
                    scene.sprites.push_back(sprite);
                }
            };
            desc.drawMode = hbn::SpriteDrawMode::Sliced;
            appendGeometry(desc, -0.76F);
            desc.drawMode = hbn::SpriteDrawMode::Tiled;
            appendGeometry(desc, 0.76F);
        }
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
    if (options.referenceScene) {
        device.setShadowsEnabled(false);
    }

    const hbn::render::RenderCapabilities& capabilities = device.capabilities();
    if (capabilities.backend != device.backend() ||
        capabilities.profile == hbn::render::ShaderProfile::Unknown || !capabilities.readback ||
        capabilities.maxTextureSize == 0 || capabilities.maxDrawCalls == 0) {
        std::fprintf(stderr, "render capabilities are incomplete\n");
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        return 1;
    }
    std::printf("render capabilities: backend=%s profile=%s maxTextureSize=%u maxDrawCalls=%u "
                "compute=%d storage=%d indirect=%d indirectCount=%d occlusion=%d texture3D=%d "
                "readback=%d\n",
                device.backendName(), shaderProfileName(capabilities.profile),
                capabilities.maxTextureSize, capabilities.maxDrawCalls,
                capabilities.compute ? 1 : 0, capabilities.storageBuffer ? 1 : 0,
                capabilities.indirectDraw ? 1 : 0, capabilities.indirectDrawCount ? 1 : 0,
                capabilities.occlusionQueries ? 1 : 0, capabilities.texture3D ? 1 : 0,
                capabilities.readback ? 1 : 0);

    hbn::render::DynamicMeshSink* dynamicSink = nullptr;
    if (options.dynamicMeshScene) {
        dynamicSink = hbn::render::dynamicMeshSink(device);
        if (dynamicSink == nullptr) {
            std::fprintf(stderr, "dynamic mesh sink is unavailable\n");
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }

        const std::array<hbn::Vec3, 3> trianglePositions{
            hbn::Vec3{-1.0f, -1.0f, 0.0f},
            hbn::Vec3{0.0f, 1.0f, 0.0f},
            hbn::Vec3{1.0f, -1.0f, 0.0f},
        };
        const std::array<hbn::Vec3, 3> triangleNormals{
            hbn::Vec3{0.0f, 0.0f, 1.0f},
            hbn::Vec3{0.0f, 0.0f, 1.0f},
            hbn::Vec3{0.0f, 0.0f, 1.0f},
        };
        const std::array<std::uint32_t, 3> triangleIndices{0, 1, 2};
        const ClothGeometry cloth = makeClothGeometry(options.capeScene);
        hbn::render::DynamicMeshDesc dynamicDesc;
        if (options.flagScene || options.capeScene) {
            dynamicDesc.positions = cloth.positions;
            dynamicDesc.normals = cloth.normals;
            dynamicDesc.previousPositions = cloth.positions;
            dynamicDesc.indices = cloth.indices;
            dynamicDesc.bounds = cloth.bounds;
        } else {
            dynamicDesc.positions = trianglePositions;
            dynamicDesc.normals = triangleNormals;
            dynamicDesc.previousPositions = trianglePositions;
            dynamicDesc.indices = triangleIndices;
            dynamicDesc.bounds =
                hbn::Bounds{hbn::Vec3{-1.0f, -1.0f, 0.0f}, hbn::Vec3{1.0f, 1.0f, 0.0f}};
        }
        dynamicDesc.doubleSided = true;
        dynamicDesc.castShadows = options.flagScene || options.capeScene;
        dynamicDesc.receiveShadows = options.flagScene || options.capeScene;
        if (!dynamicSink->create(1, dynamicDesc, &error)) {
            std::fprintf(stderr, "dynamic mesh create failed: %s\n", error.c_str());
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            return 1;
        }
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
    submit.setCameraCullingMask(cameraPipeline.sync().activeCamera()->cullingMask);

    hbn::render::DebugDraw* debugDrawState =
        options.debugDrawScene ? hbn::render::debugDraw(world) : nullptr;
    if (options.debugDrawScene) {
        if (debugDrawState == nullptr) {
            return shutdownFailure(device, bridge, window, "debug draw was not installed");
        }
        device.setDebugDraw(debugDrawState);
    }

    if (!options.screenshotPath.empty()) {
        std::error_code removeError;
        std::filesystem::remove(options.screenshotPath, removeError);
    }

    std::size_t animatedFrames = 0;
    for (int frame = 0; frame < options.frames; ++frame) {
        if (frame > 0 && !cameraPipeline.update(world, scene, 1.0f / 60.0f, &error)) {
            return shutdownFailure(device, bridge, window, error.c_str());
        }
        if (hasAnimation) {
            if (!animator.update(world, 1.0f / 60.0f, &error)) {
                return shutdownFailure(device, bridge, window, error.c_str());
            }
            if (!hbn::render::updateLocalToWorld(world.registry(), &error)) {
                return shutdownFailure(device, bridge, window, error.c_str());
            }
            animatedFrames += animator.stats().sampled;
        }
        if (frame + 1 == options.frames && !options.screenshotPath.empty()) {
            if (!device.requestScreenshot(options.screenshotPath, &error)) {
                return shutdownFailure(device, bridge, window, error.c_str());
            }
        }
        if (debugDrawState != nullptr) {
            debugDrawState->beginFrame(hbn::render::DebugDraw::Clock::now());
            appendDebugDrawSmokeScene(*debugDrawState);
        }
        if (!submit.submit(world, scene, width, height, static_cast<float>(frame) / 60.0f,
                           &error)) {
            return shutdownFailure(device, bridge, window, error.c_str());
        }
        window.pollEvents();
    }
    if (hasAnimation && animatedFrames != static_cast<std::size_t>(options.frames)) {
        return shutdownFailure(device, bridge, window, "animation did not drive the render object");
    }
    if (options.animatedSparseScene) {
        std::uint32_t maxInfluences = 0;
        for (const hbg::asset::SkinInfluenceRange& range :
             scene.meshes.front().skinInfluenceRanges) {
            maxInfluences = std::max(maxInfluences, range.count);
        }
        if (animator.stats().bonesWritten < kAnimatedSparseBoneCount || maxInfluences <= 4) {
            return shutdownFailure(device, bridge, window,
                                   "sparse skin did not drive all bone influences");
        }
    }
    if (options.animatedScene || options.animatedMorphScene) {
        bool morphUpdated = false;
        const float minimumMorph = options.animatedScene ? 0.99f : 0.49f;
        const auto morphView = world.registry().view<hbn::MorphWeights>();
        for (const entt::entity entity : morphView) {
            const hbn::MorphWeights& morph = morphView.get<hbn::MorphWeights>(entity);
            if (morph.weights.size() != 1 || morph.weights[0] < minimumMorph) {
                continue;
            }
            const hbn::components::BlendShapeWeights* blend =
                world.registry().try_get<hbn::components::BlendShapeWeights>(entity);
            if (blend != nullptr && blend->count == 1 && blend->values[0] >= minimumMorph) {
                morphUpdated = true;
            }
        }
        if (!morphUpdated || animator.stats().morphChannelsApplied != 1) {
            return shutdownFailure(device, bridge, window,
                                   "animation did not drive the morph target weights");
        }
    }

    const hbn::render::RenderFrameStats& stats = submit.stats();
    std::printf("render smoke: scene=%s backend=%s frames=%llu opaqueInstances=%llu "
                "ecsDrawSource=%d commands=%u ranges=%u compacted=%u gpuCompaction=%d "
                "gpuDeformation=%d deformationDispatches=%u\n",
                options.referenceScene        ? "reference"
                : options.skinScene           ? "skin"
                : options.animatedScene       ? "animated"
                : options.animatedMorphScene  ? "animated_morph"
                : options.animatedSparseScene ? "animated_sparse"
                : options.humanoidScene       ? "humanoid"
                : options.morphScene          ? "morph"
                : options.cullingScene        ? "culling"
                : options.cookieScene         ? "cookie"
                : options.layerScene          ? "layers"
                : options.spriteScene         ? "sprite"
                : options.spriteAlphaScene    ? "sprite_alpha"
                : options.spriteSkinScene     ? "sprite_skin"
                : options.spriteMaskScene     ? "sprite_mask"
                : options.planarShadowScene   ? "planar_shadow"
                : options.planarVolumeScene   ? "planar_volume"
                : options.planarLightScene    ? "planar_light"
                : options.planarStylesScene   ? "planar_styles"
                : options.planarLayersScene   ? "planar_layers"
                : options.planarCookieScene   ? "planar_cookie"
                : options.planarNormalScene   ? "planar_normal"
                : options.planarCoexistScene  ? "planar_coexist"
                : options.debugDrawScene      ? "debug_draw"
                : options.flagScene           ? "flag"
                : options.capeScene           ? "cape"
                : options.dynamicMeshScene    ? "dynamic_mesh"
                                              : "smoke",
                device.backendName(), static_cast<unsigned long long>(stats.frameIndex),
                static_cast<unsigned long long>(stats.opaqueInstances), stats.ecsDrawSource ? 1 : 0,
                stats.ecsDrawCommands, stats.ecsDrawRanges, stats.ecsCompactedInstances,
                stats.ecsGpuCompaction ? 1 : 0, stats.gpuDeformation ? 1 : 0,
                stats.deformationDispatches);
    if (stats.frameIndex != static_cast<std::uint64_t>(options.frames) || !stats.ecsDrawSource ||
        stats.opaqueInstances != visibleCount || bridge.stats().liveEntities != renderableCount ||
        ((skinnedScene || options.morphScene || options.animatedMorphScene) &&
         (!stats.gpuDeformation || stats.deformationDispatches == 0)) ||
        (options.cullingScene &&
         (stats.ecsDrawCommands == 0 || stats.ecsCompactedInstances == 0)) ||
        (options.debugDrawScene &&
         (stats.debugLineCount == 0 || stats.debugDrawCalls == 0))) {
        return shutdownFailure(device, bridge, window,
                               "forward render did not submit ECS geometry");
    }

    if (!options.screenshotPath.empty()) {
        if (!waitForScreenshot(options.screenshotPath, width, height, &error)) {
            return shutdownFailure(device, bridge, window, error.c_str());
        }
        std::error_code sizeError;
        const std::uintmax_t screenshotBytes =
            std::filesystem::file_size(options.screenshotPath, sizeError);
        std::printf("render screenshot: path=%s bytes=%llu width=%u height=%u\n",
                    options.screenshotPath.c_str(),
                    sizeError ? 0ull : static_cast<unsigned long long>(screenshotBytes), width,
                    height);
        if (!options.goldenPath.empty()) {
            hbn::test::GoldenCompareResult compareResult;
            if (!hbn::test::compareGoldenScreenshot(options.screenshotPath, options.goldenPath,
                                                    options.goldenOptions, &compareResult,
                                                    &error)) {
                return shutdownFailure(device, bridge, window, error.c_str());
            }
            std::printf("render screenshot golden: match path=%s diff_pixels=%llu/%llu "
                        "max_channel_delta=%d tolerance=%d max_diff_percent=%.3f\n",
                        options.goldenPath.c_str(),
                        static_cast<unsigned long long>(compareResult.diffPixels),
                        static_cast<unsigned long long>(compareResult.totalPixels),
                        compareResult.maxChannelDelta, options.goldenOptions.maxChannelDelta,
                        options.goldenOptions.maxDiffPercent);
        }
    }

    if (options.dynamicMeshScene) {
        const hbn::render::DynamicMeshStats dynamicStats = dynamicSink->stats();
        std::printf("dynamic mesh stats: live=%u created=%llu updated=%llu drawCalls=%llu "
                    "vertices=%u indices=%u\n",
                    dynamicStats.liveMeshes,
                    static_cast<unsigned long long>(dynamicStats.created),
                    static_cast<unsigned long long>(dynamicStats.updated),
                    static_cast<unsigned long long>(dynamicStats.drawCalls),
                    dynamicStats.lastVertexCount, dynamicStats.lastIndexCount);
        if (dynamicStats.liveMeshes != 1 || dynamicStats.created != 1 ||
            dynamicStats.drawCalls == 0) {
            return shutdownFailure(device, bridge, window,
                                   "dynamic mesh was not submitted to the renderer");
        }
        dynamicSink->destroy(1);
    }

    device.setDrawSource(nullptr);
    bridge.shutdown();
    device.shutdown();
    window.shutdown();
    hbg::log::shutdown();
    return 0;
}
