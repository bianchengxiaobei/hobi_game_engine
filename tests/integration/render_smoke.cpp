#include "app/window.h"
#include "core/log.h"

#include <hbn/components/render.hpp>
#include <hbn/render/ecs_bridge.hpp>
#include <hbn/render/render_device.hpp>
#include <hbn/render/render_submit.hpp>
#include <hbn/render/transform.hpp>
#include <hbn/scene/animator.hpp>
#include <hbn/scene/camera_pipeline.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/render_sync.hpp>
#include <hbn/world/world.hpp>

#include <asset/material.h>
#include <asset/mesh.h>
#include <render/scene/render_scene.h>

#include <bgfx/bgfx.h>

#if defined(HBN_HAS_ANIM)
#include <anim/clip/Clip.h>
#include <anim/clip/ClipIO.h>
#include <anim/core/Hash.h>
#include <anim/core/Math.h>
#include <anim/skeleton/Skeleton.h>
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
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

constexpr int kDeviceUnavailable = 77;
constexpr std::array<float, 3> kReferencePositions{-1.5f, 0.0f, 1.5f};
constexpr std::size_t kAnimatedSparseBoneCount = 8;

constexpr float animatedSparseBoneY(const std::size_t index) {
    return -1.5f +
           3.0f * static_cast<float>(index) / static_cast<float>(kAnimatedSparseBoneCount - 1);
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
    bool morphScene = false;
    bool cullingScene = false;
    bool cookieScene = false;
    bool layerScene = false;
    std::string screenshotPath;
    std::string goldenPath;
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
        } else if (std::strncmp(argv[i], "--scene=", 8) == 0) {
            const std::string_view sceneName(argv[i] + 8);
            options.referenceScene = sceneName == "reference";
            options.skinScene = sceneName == "skin";
            options.animatedScene = sceneName == "animated";
            options.animatedMorphScene = sceneName == "animated_morph";
            options.animatedSparseScene = sceneName == "animated_sparse";
            options.morphScene = sceneName == "morph";
            options.cullingScene = sceneName == "culling";
            options.cookieScene = sceneName == "cookie";
            options.layerScene = sceneName == "layers";
            if (sceneName != "smoke" && !options.referenceScene && !options.skinScene &&
                !options.animatedScene && !options.animatedMorphScene &&
                !options.animatedSparseScene && !options.morphScene && !options.cullingScene &&
                !options.cookieScene && !options.layerScene) {
                std::fprintf(stderr, "unknown scene: %s\n", argv[i] + 8);
                return false;
            }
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
                if (error != nullptr) {
                    error->clear();
                }
                return true;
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

bool readFileBytes(const std::string& path, std::vector<unsigned char>& bytes, std::string* error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        if (error != nullptr) {
            *error = "could not open file: " + path;
        }
        return false;
    }
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    if (size < 0) {
        if (error != nullptr) {
            *error = "could not determine file size: " + path;
        }
        return false;
    }
    file.seekg(0, std::ios::beg);
    bytes.resize(static_cast<std::size_t>(size));
    if (size > 0) {
        file.read(reinterpret_cast<char*>(bytes.data()), size);
        if (!file) {
            if (error != nullptr) {
                *error = "could not read file: " + path;
            }
            return false;
        }
    }
    return true;
}

bool compareScreenshot(const std::string& actualPath, const std::string& goldenPath,
                       std::string* error) {
    std::vector<unsigned char> actual;
    std::vector<unsigned char> golden;
    if (!readFileBytes(actualPath, actual, error) || !readFileBytes(goldenPath, golden, error)) {
        return false;
    }
    if (actual.size() != golden.size()) {
        if (error != nullptr) {
            *error = "screenshot size mismatch: actual=" + std::to_string(actual.size()) +
                     " golden=" + std::to_string(golden.size());
        }
        return false;
    }
    for (std::size_t index = 0; index < actual.size(); ++index) {
        if (actual[index] != golden[index]) {
            if (error != nullptr) {
                *error = "screenshot byte mismatch at offset " + std::to_string(index);
            }
            return false;
        }
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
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
    hbg::render::RenderScene scene;
    if (options.referenceScene) {
        buildReferenceScene(scene);
    } else if (options.skinScene) {
        buildSkinScene(scene);
    } else if (options.animatedScene) {
        buildAnimatedScene(scene);
    } else if (options.animatedSparseScene) {
        buildAnimatedSparseScene(scene);
    } else if (options.morphScene || options.animatedMorphScene) {
        buildMorphScene(scene);
    } else if (options.cookieScene) {
        buildCookieScene(scene);
    } else {
        buildScene(scene);
    }

    hbn::World world;
    std::string error;

    const std::size_t renderableCount = options.referenceScene ? kReferencePositions.size()
                                        : (options.cullingScene || options.layerScene) ? 2
                                                                                       : 1;
    const std::size_t visibleCount =
        (options.cullingScene || options.layerScene) ? 1 : renderableCount;
    const bool hasAnimation =
        options.animatedScene || options.animatedMorphScene || options.animatedSparseScene;
    hbn::asset::AssetGuid animatedClipGuid;
    std::vector<std::uint8_t> animatedClipBytes;
#if defined(HBN_HAS_ANIM)
    if (hasAnimation) {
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
        animatedClipGuid.bytes[0] = options.animatedSparseScene ? 0x43 : 0x42;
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
    world.registry().emplace<hbn::Camera>(cameraEntity, camera);
    world.registry().emplace<hbn::Name>(cameraEntity, hbn::Name{"main"});
    hbn::components::LocalToWorld cameraTransform;
    const bool skinnedScene =
        options.skinScene || options.animatedScene || options.animatedSparseScene;
    const hbg::Vec3 cameraPosition = options.animatedSparseScene ? hbg::Vec3(0.0f, 0.0f, 4.5f)
                                     : skinnedScene              ? hbg::Vec3(0.0f, 1.3f, 4.0f)
                                     : options.referenceScene    ? hbg::Vec3(0.0f, 1.5f, 6.0f)
                                                                 : hbg::Vec3(0.0f, 0.0f, 3.0f);
    const hbg::Vec3 cameraTarget = options.animatedSparseScene ? hbg::Vec3(0.0f, 0.0f, 0.0f)
                                   : skinnedScene              ? hbg::Vec3(0.0f, 0.9f, 0.0f)
                                                               : hbg::Vec3(0.0f, 0.0f, 0.0f);
    cameraTransform.value =
        hbg::inverse(hbg::lookAtRH(cameraPosition, cameraTarget, hbg::Vec3(0.0f, 1.0f, 0.0f)));
    world.registry().emplace<hbn::components::LocalToWorld>(cameraEntity, cameraTransform);

    const entt::entity lightEntity = world.registry().create();
    hbn::Light light;
    const bool litReference = options.referenceScene || skinnedScene || options.morphScene ||
                              options.animatedMorphScene || options.cookieScene ||
                              options.animatedSparseScene;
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
                : options.morphScene          ? "morph"
                : options.cullingScene        ? "culling"
                : options.cookieScene         ? "cookie"
                : options.layerScene          ? "layers"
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
         (stats.ecsDrawCommands == 0 || stats.ecsCompactedInstances == 0))) {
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
            if (!compareScreenshot(options.screenshotPath, options.goldenPath, &error)) {
                return shutdownFailure(device, bridge, window, error.c_str());
            }
            std::printf("render screenshot golden: match path=%s\n", options.goldenPath.c_str());
        }
    }

    device.setDrawSource(nullptr);
    bridge.shutdown();
    device.shutdown();
    window.shutdown();
    hbg::log::shutdown();
    return 0;
}
