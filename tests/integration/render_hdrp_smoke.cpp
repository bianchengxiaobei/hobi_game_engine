#include "screenshot_compare.hpp"

#include <hbn/render/debug_draw.hpp>
#include <hbn/render/dynamic_mesh_sink.hpp>
#include <hbn/render/render_device.hpp>
#include <hbn/scene/sprite_geometry.hpp>

#if defined(HBN_HDRP_HAS_PHYSICS)
#include <hbn/physics/physics.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/world.hpp>
#endif

#include <app/window.h>
#include <asset/material.h>
#include <asset/mesh.h>
#include <asset/texture_loader.h>
#include <bimg/decode.h>
#include <bx/allocator.h>
#include <bx/error.h>
#include <core/log.h>
#include <core/math.h>
#include <render/scene/planar_light_mesh.h>
#include <render/scene/render_scene.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

namespace {

constexpr const char* kScreenshotPath = "hbn_hdrp_render_smoke.png";
constexpr std::uint16_t kWidth = 320;
constexpr std::uint16_t kHeight = 180;
constexpr int kFrames = 2;
constexpr int kDeviceUnavailable = 77;

enum class PlanarTest { None, Light, Cookie, Normal, Shadow, Volume };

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

#if defined(HBN_HDRP_HAS_PHYSICS)
ClothGeometry makeJoltClothGeometry() {
    constexpr int kResolution = 7;
    hbn::physics::SoftBodyConfig config;
    config.vertices.reserve(static_cast<std::size_t>(kResolution * kResolution));
    for (int row = 0; row < kResolution; ++row) {
        const float y = 0.7F - 1.4F * static_cast<float>(row) / static_cast<float>(kResolution - 1);
        for (int column = 0; column < kResolution; ++column) {
            const float x =
                -0.9F + 1.8F * static_cast<float>(column) / static_cast<float>(kResolution - 1);
            const float rowFraction = static_cast<float>(row) / static_cast<float>(kResolution - 1);
            const float z = 0.12F * std::sin(x * 5.0F) * (1.0F - rowFraction);
            config.vertices.push_back(hbn::Vec3{x, y, z});
        }
    }
    for (int row = 0; row + 1 < kResolution; ++row) {
        for (int column = 0; column + 1 < kResolution; ++column) {
            const auto a = static_cast<std::uint32_t>(row * kResolution + column);
            const auto b = a + 1U;
            const auto c = a + static_cast<std::uint32_t>(kResolution);
            const auto d = c + 1U;
            config.indices.insert(config.indices.end(), {a, c, b, b, c, d});
        }
    }
    config.pinnedVertices = {3};
    config.iterations = 8;
    config.friction = 0.65F;
    config.vertexRadius = 0.02F;
    config.doubleSided = true;
    config.position = hbn::Vec3{0.0F, 0.9F, 0.0F};

    hbn::World world;
    world.commands().create({}, [&world](const entt::entity entity) {
        hbn::LocalTransform transform;
        transform.position = hbn::Vec3{0.0F, -0.2F, 0.0F};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::RigidBody body;
        body.motionType = hbn::MotionType::Static;
        world.registry().emplace<hbn::RigidBody>(entity, body);
        hbn::Collider collider;
        collider.size = hbn::Vec3{4.0F, 0.2F, 4.0F};
        world.registry().emplace<hbn::Collider>(entity, collider);
    });
    world.endFrame();

    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig physicsConfig;
    physicsConfig.workerThreads = 1;
    std::string error;
    ClothGeometry geometry;
    if (!physics.initialize(physicsConfig, &error)) {
        return geometry;
    }
    const hbn::PersistentId target(0x4a4f4c54U);
    if (!physics.createSoftBody(target, config, &error)) {
        physics.shutdown();
        return geometry;
    }
    for (int step = 0; step < 150; ++step) {
        if (!physics.step(world, 1.0F / 60.0F, &error)) {
            physics.destroySoftBody(target);
            physics.shutdown();
            return geometry;
        }
    }
    std::vector<hbn::Vec3> positions;
    std::vector<hbn::Vec3> normals;
    const bool extracted =
        physics.softBodyVertices(target, positions) && physics.softBodyNormals(target, normals) &&
        positions.size() == config.vertices.size() && normals.size() == positions.size();
    physics.destroySoftBody(target);
    physics.shutdown();
    if (!extracted) {
        return geometry;
    }
    float minY = positions.front().y;
    for (const hbn::Vec3& position : positions) {
        minY = std::min(minY, position.y);
    }
    if (positions[3].y <= 1.45F || minY < -0.2F || minY > 0.05F) {
        return geometry;
    }

    geometry.positions = std::move(positions);
    geometry.normals = std::move(normals);
    geometry.indices = std::move(config.indices);
    geometry.bounds.min = geometry.positions.front();
    geometry.bounds.max = geometry.positions.front();
    for (const hbn::Vec3& position : geometry.positions) {
        geometry.bounds.min.x = std::min(geometry.bounds.min.x, position.x);
        geometry.bounds.min.y = std::min(geometry.bounds.min.y, position.y);
        geometry.bounds.min.z = std::min(geometry.bounds.min.z, position.z);
        geometry.bounds.max.x = std::max(geometry.bounds.max.x, position.x);
        geometry.bounds.max.y = std::max(geometry.bounds.max.y, position.y);
        geometry.bounds.max.z = std::max(geometry.bounds.max.z, position.z);
    }
    return geometry;
}
#endif

struct Options {
    bool spriteAlpha = false;
    bool spriteSkin = false;
    bool spriteMask = false;
    bool materialOverride = false;
    bool dynamicMesh = false;
    bool debugDrawScene = false;
    bool flagScene = false;
    bool capeScene = false;
    bool joltScene = false;
    PlanarTest planar = PlanarTest::None;
    hbn::render::RenderBackend backend = hbn::render::RenderBackend::Direct3D11;
    std::string screenshotPath = kScreenshotPath;
    std::string goldenPath;
    hbn::test::GoldenCompareOptions goldenOptions;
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
        if (std::strcmp(argv[index], "--sprite-alpha") == 0) {
            options.spriteAlpha = true;
        } else if (std::strcmp(argv[index], "--sprite-skin") == 0) {
            options.spriteSkin = true;
        } else if (std::strcmp(argv[index], "--sprite-mask") == 0) {
            options.spriteMask = true;
        } else if (std::strcmp(argv[index], "--material-override") == 0) {
            options.materialOverride = true;
        } else if (std::strcmp(argv[index], "--dynamic-mesh") == 0) {
            options.dynamicMesh = true;
        } else if (std::strncmp(argv[index], "--scene=", 8) == 0) {
            const char* value = argv[index] + 8;
            if (std::strcmp(value, "debug_draw") == 0) {
                options.debugDrawScene = true;
            } else if (std::strcmp(value, "flag") == 0) {
                options.flagScene = true;
                options.dynamicMesh = true;
            } else if (std::strcmp(value, "cape") == 0) {
                options.capeScene = true;
                options.dynamicMesh = true;
            } else if (std::strcmp(value, "jolt") == 0) {
#if defined(HBN_HDRP_HAS_PHYSICS)
                options.joltScene = true;
                options.dynamicMesh = true;
#else
                std::fprintf(stderr, "jolt secondary scene requires hbn_physics\n");
                return false;
#endif
            } else {
                std::fprintf(stderr, "unsupported secondary scene: %s\n", value);
                return false;
            }
        } else if (std::strncmp(argv[index], "--backend=", 10) == 0) {
            const char* value = argv[index] + 10;
            if (std::strcmp(value, "d3d11") == 0) {
                options.backend = hbn::render::RenderBackend::Direct3D11;
            } else if (std::strcmp(value, "vulkan") == 0) {
                options.backend = hbn::render::RenderBackend::Vulkan;
            } else {
                std::fprintf(stderr, "unsupported backend: %s\n", value);
                return false;
            }
        } else if (std::strcmp(argv[index], "--planar") == 0) {
            options.planar = PlanarTest::Light;
        } else if (std::strcmp(argv[index], "--planar-cookie") == 0) {
            options.planar = PlanarTest::Cookie;
        } else if (std::strcmp(argv[index], "--planar-normal") == 0) {
            options.planar = PlanarTest::Normal;
        } else if (std::strcmp(argv[index], "--planar-shadow") == 0) {
            options.planar = PlanarTest::Shadow;
        } else if (std::strcmp(argv[index], "--planar-volume") == 0) {
            options.planar = PlanarTest::Volume;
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
    if (options.goldenOptions.enabled() && options.goldenPath.empty()) {
        std::fprintf(stderr, "--golden-tolerance requires --golden\n");
        return false;
    }
    return true;
}

void addFace(std::vector<hbg::asset::MeshVertex>& vertices, std::vector<std::uint32_t>& indices,
             const hbg::Vec3 (&corners)[4], const hbg::Vec3 normal) {
    const std::uint32_t base = static_cast<std::uint32_t>(vertices.size());
    for (const hbg::Vec3& corner : corners) {
        hbg::asset::MeshVertex vertex;
        vertex.position = corner;
        vertex.normal = normal;
        vertices.push_back(vertex);
    }
    indices.push_back(base + 0);
    indices.push_back(base + 1);
    indices.push_back(base + 2);
    indices.push_back(base + 0);
    indices.push_back(base + 2);
    indices.push_back(base + 3);
}

void buildCubeScene(hbg::render::RenderScene& scene, const bool spriteAlpha, const bool spriteSkin,
                    const bool spriteMask, const bool materialOverride) {
    hbg::asset::Mesh mesh;
    mesh.name = "hdrp.cube";
    constexpr float h = 0.5f;
    addFace(mesh.vertices, mesh.indices,
            {hbg::Vec3(-h, -h, h), hbg::Vec3(h, -h, h), hbg::Vec3(h, h, h), hbg::Vec3(-h, h, h)},
            hbg::Vec3(0.0f, 0.0f, 1.0f));
    addFace(
        mesh.vertices, mesh.indices,
        {hbg::Vec3(h, -h, -h), hbg::Vec3(-h, -h, -h), hbg::Vec3(-h, h, -h), hbg::Vec3(h, h, -h)},
        hbg::Vec3(0.0f, 0.0f, -1.0f));
    addFace(mesh.vertices, mesh.indices,
            {hbg::Vec3(h, -h, h), hbg::Vec3(h, -h, -h), hbg::Vec3(h, h, -h), hbg::Vec3(h, h, h)},
            hbg::Vec3(1.0f, 0.0f, 0.0f));
    addFace(
        mesh.vertices, mesh.indices,
        {hbg::Vec3(-h, -h, -h), hbg::Vec3(-h, -h, h), hbg::Vec3(-h, h, h), hbg::Vec3(-h, h, -h)},
        hbg::Vec3(-1.0f, 0.0f, 0.0f));
    addFace(mesh.vertices, mesh.indices,
            {hbg::Vec3(-h, h, h), hbg::Vec3(h, h, h), hbg::Vec3(h, h, -h), hbg::Vec3(-h, h, -h)},
            hbg::Vec3(0.0f, 1.0f, 0.0f));
    addFace(
        mesh.vertices, mesh.indices,
        {hbg::Vec3(-h, -h, -h), hbg::Vec3(h, -h, -h), hbg::Vec3(h, -h, h), hbg::Vec3(-h, -h, h)},
        hbg::Vec3(0.0f, -1.0f, 0.0f));

    mesh.submeshes.push_back(
        hbg::asset::SubMesh{0, static_cast<std::uint32_t>(mesh.indices.size()), 0, {}});
    mesh.hasNormals = true;
    mesh.recomputeBounds();
    mesh.submeshes.front().bounds = mesh.bounds;
    scene.meshes.push_back(std::move(mesh));

    hbg::asset::Material material;
    material.name = "hdrp.cube.material";
    material.type = hbg::asset::MaterialType::Lit;
    material.doubleSided = true;
    material.baseColorFactor = hbg::Vec4(0.8f, 0.35f, 0.2f, 1.0f);
    material.metallic = 0.0f;
    material.roughness = 0.45f;
    scene.materials.push_back(std::move(material));

    hbg::render::RenderObject object;
    object.name = "hdrp.cube.object";
    object.meshIndex = 0;
    object.world = hbg::Mat4::identity();
    object.worldBounds = scene.meshes.front().bounds;
    object.staticShadowCaster = false;
    if (materialOverride) {
        hbg::asset::Material variant = scene.materials.front();
        variant.baseColorFactor = hbg::Vec4(0.15f, 0.8f, 0.25f, 1.0f);
        variant.metallic = 0.0f;
        variant.roughness = 0.35f;
        scene.materials.push_back(std::move(variant));
        object.materialOverrides.mask = hbg::render::MaterialPropertyOverrides::BaseColor |
                                        hbg::render::MaterialPropertyOverrides::Metallic |
                                        hbg::render::MaterialPropertyOverrides::Smoothness;
        object.materialOverrides.baseColor = hbg::Vec4(0.15f, 0.8f, 0.25f, 1.0f);
        object.materialOverrides.metallic = 0.0f;
        object.materialOverrides.smoothness = 0.65f;
        object.materialIndices = {1};
    }
    scene.objects.push_back(std::move(object));

    hbg::asset::Mesh skinned = scene.meshes.front();
    skinned.name = "hdrp.skinned";
    skinned.skinVertices.resize(skinned.vertices.size());
    skinned.skinInfluences.resize(skinned.vertices.size());
    for (std::size_t index = 0; index < skinned.vertices.size(); ++index) {
        skinned.skinVertices[index] = hbg::asset::SkinVertex{static_cast<std::uint32_t>(index), 1};
        skinned.skinInfluences[index] = hbg::asset::SkinInfluence{0, 1.0f};
    }
    scene.meshes.push_back(std::move(skinned));

    hbg::asset::SceneNode joint;
    joint.name = "hdrp.joint";
    joint.hasMatrix = true;
    joint.matrix = hbg::Mat4::identity();
    scene.nodes.push_back(std::move(joint));

    hbg::asset::Skin skin;
    skin.name = "hdrp.skin";
    skin.joints.push_back(0);
    skin.inverseBindMatrices.push_back(hbg::Mat4::identity());
    scene.skins.push_back(std::move(skin));

    hbg::render::RenderObject skinnedObject;
    skinnedObject.name = "hdrp.skinned.object";
    skinnedObject.meshIndex = static_cast<std::uint32_t>(scene.meshes.size() - 1);
    skinnedObject.skinIndex = 0;
    skinnedObject.world = hbg::Mat4::identity();
    skinnedObject.world.values[12] = 1000.0f;
    skinnedObject.worldBounds =
        hbg::transformBounds(skinnedObject.world, scene.meshes.back().bounds);
    skinnedObject.staticShadowCaster = false;
    scene.objects.push_back(std::move(skinnedObject));

    hbg::render::Camera camera;
    const hbg::Vec3 eye(0.0f, 1.1f, 3.2f);
    const hbg::Vec3 center(0.0f, 0.0f, 0.0f);
    camera.world = hbg::inverse(hbg::lookAtRH(eye, center, hbg::Vec3(0.0f, 1.0f, 0.0f)));
    camera.yfov = 1.0471975512f;
    camera.aspect = static_cast<float>(kWidth) / static_cast<float>(kHeight);
    camera.nearClip = 0.1f;
    camera.farClip = 100.0f;
    camera.clearColor = hbg::Vec4(0.8f, 0.1f, 0.1f, 1.0f);
    scene.cameras.push_back(std::move(camera));

    hbg::render::Light light;
    light.name = "hdrp.sun";
    light.type = hbg::render::LightType::Directional;
    light.color = hbg::Vec3(1.0f, 1.0f, 1.0f);
    light.intensity = 3.0f;
    light.castShadows = false;
    light.world = hbg::inverse(hbg::lookAtRH(
        hbg::Vec3(4.0f, 6.0f, 3.0f), hbg::Vec3(0.0f, 0.0f, 0.0f), hbg::Vec3(0.0f, 1.0f, 0.0f)));
    scene.lights.push_back(std::move(light));

    hbg::asset::ImageAsset spriteImage;
    spriteImage.name = "hdrp.sprite.image";
    spriteImage.width = 16;
    spriteImage.height = 16;
    spriteImage.format = hbg::gfx::TextureFormat::RGBA8;
    spriteImage.pixels.resize(16U * 16U * 4U);
    for (std::uint32_t y = 0; y < 16; ++y) {
        for (std::uint32_t x = 0; x < 16; ++x) {
            const bool borderX = x < 4U || x >= 12U;
            const bool borderY = y < 4U || y >= 12U;
            const bool checker = ((x / 2U) + (y / 2U)) % 2U == 0U;
            const std::size_t index = (static_cast<std::size_t>(y) * 16U + x) * 4U;
            spriteImage.pixels[index + 0U] =
                borderX && borderY ? 230U : (borderX || borderY ? 60U : (checker ? 70U : 40U));
            spriteImage.pixels[index + 1U] =
                borderX && borderY ? 60U : (borderX || borderY ? 200U : (checker ? 120U : 80U));
            spriteImage.pixels[index + 2U] =
                borderX && borderY ? 60U : (borderX || borderY ? 100U : (checker ? 240U : 170U));
            spriteImage.pixels[index + 3U] = 255U;
        }
    }
    scene.images.push_back(std::move(spriteImage));
    const int spriteImageIndex = static_cast<int>(scene.images.size() - 1);

    int spriteAlphaIndex = -1;
    if (spriteAlpha) {
        hbg::asset::ImageAsset alpha;
        alpha.name = "hdrp.sprite.alpha";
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
        spriteAlphaIndex = static_cast<int>(scene.images.size() - 1);
    }

    if (spriteMask) {
        hbg::asset::ImageAsset maskImage;
        maskImage.name = "hdrp.sprite.mask";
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
        const int maskImageIndex = static_cast<int>(scene.images.size() - 1);
        const auto appendMaskSprite = [&](const hbg::Mat4& world, const hbg::Vec4& color,
                                          const hbg::render::SpriteMaskMode mode,
                                          const std::uint8_t depth, const bool source) {
            hbg::render::Sprite sprite;
            sprite.imageIndex = source ? maskImageIndex : spriteImageIndex;
            sprite.uvRect = hbg::Vec4{0.0F, 0.0F, 1.0F, 1.0F};
            sprite.size = source ? hbg::Vec2{2.4F, 2.4F} : hbg::Vec2{2.2F, 0.9F};
            sprite.pivot = hbg::Vec2{0.5F, 0.5F};
            sprite.color = color;
            sprite.world = world;
            sprite.maskSource = source;
            sprite.maskCutoff = 0.5F;
            sprite.maskMode = mode;
            sprite.maskDepth = depth;
            sprite.customSortPosition = true;
            sprite.sortPosition = hbg::transformPoint(world, hbg::Vec3{0.0F, 0.0F, 0.0F});
            const float halfWidth = source ? 1.2F : 1.1F;
            const float halfHeight = source ? 1.2F : 0.45F;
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
        auto maskWorld = hbg::Mat4::identity();
        maskWorld.values[13] = -0.8F;
        maskWorld.values[14] = 1.0F;
        auto insideWorld = maskWorld;
        insideWorld.values[13] = -0.3F;
        insideWorld.values[14] = 1.1F;
        auto outsideWorld = maskWorld;
        outsideWorld.values[13] = -1.3F;
        outsideWorld.values[14] = 1.1F;
        appendMaskSprite(maskWorld, hbg::Vec4{1.0F, 1.0F, 1.0F, 1.0F},
                         hbg::render::SpriteMaskMode::None, 0, true);
        appendMaskSprite(insideWorld, hbg::Vec4{1.0F, 0.35F, 0.35F, 1.0F},
                         hbg::render::SpriteMaskMode::VisibleInside, 1, false);
        appendMaskSprite(outsideWorld, hbg::Vec4{0.35F, 0.5F, 1.0F, 1.0F},
                         hbg::render::SpriteMaskMode::VisibleOutside, 1, false);
    }

    hbn::scene::SpriteGeometryDesc spriteDesc;
    spriteDesc.sourceRectPixels = hbn::Vec4{0.0F, 0.0F, 16.0F, 16.0F};
    spriteDesc.borderPixels = hbn::Vec4{4.0F, 4.0F, 4.0F, 4.0F};
    spriteDesc.pixelsPerUnit = 16.0F;
    spriteDesc.targetSize = hbn::Vec2{1.6F, 1.2F};
    spriteDesc.pivot = hbn::Vec2{0.5F, 0.5F};
    const auto appendSpriteGeometry = [&](const hbn::scene::SpriteGeometryDesc& desc,
                                          const float centerX) {
        const hbn::scene::SpriteGeometry geometry = hbn::scene::buildSpriteGeometry(desc);
        hbg::Mat4 world = hbg::Mat4::identity();
        world.values[12] = centerX;
        world.values[13] = -0.8F;
        world.values[14] = 1.0F;
        const hbg::Vec3 sortPosition = hbg::transformPoint(
            world, hbg::Vec3{geometry.sortOffset.x, geometry.sortOffset.y, 0.0F});
        for (const hbn::scene::SpriteGeometryQuad& quad : geometry.quads) {
            hbg::render::Sprite sprite;
            sprite.imageIndex = spriteImageIndex;
            sprite.uvRect = hbg::Vec4{quad.uvRect.x, quad.uvRect.y, quad.uvRect.z, quad.uvRect.w};
            sprite.size = hbg::Vec2{quad.rect.z, quad.rect.w};
            sprite.pivot = hbg::Vec2{-quad.rect.x / quad.rect.z, -quad.rect.y / quad.rect.w};
            sprite.color = hbg::Vec4{1.0F, 1.0F, 1.0F, 1.0F};
            sprite.world = world;
            if (spriteAlphaIndex >= 0) {
                sprite.secondaryImageIndices[0] = spriteAlphaIndex;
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
    if (spriteSkin) {
        hbg::Mat4 world = hbg::Mat4::identity();
        world.values[12] = 0.0F;
        world.values[13] = -0.6F;
        world.values[14] = 1.0F;
        hbg::render::Sprite sprite;
        sprite.imageIndex = spriteImageIndex;
        sprite.uvRect = hbg::Vec4{0.0F, 0.0F, 1.0F, 1.0F};
        sprite.size = hbg::Vec2{1.6F, 1.2F};
        sprite.pivot = hbg::Vec2{0.5F, 0.5F};
        sprite.color = hbg::Vec4{1.0F, 1.0F, 1.0F, 1.0F};
        sprite.world = world;
        sprite.customGeometry = true;
        const hbg::Vec3 local[4] = {
            hbg::Vec3{-0.95F, -0.55F, 0.0F},
            hbg::Vec3{0.95F, -0.55F, 0.0F},
            hbg::Vec3{0.55F, 0.75F, 0.0F},
            hbg::Vec3{-0.55F, 0.75F, 0.0F},
        };
        for (std::size_t corner = 0; corner < 4; ++corner) {
            sprite.vertices[corner] = hbg::transformPoint(world, local[corner]);
        }
        sprite.customSortPosition = true;
        sprite.sortPosition = hbg::transformPoint(world, hbg::Vec3{0.0F, 0.0F, 0.0F});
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
    } else {
        if (!spriteMask) {
            spriteDesc.drawMode = hbn::SpriteDrawMode::Sliced;
            appendSpriteGeometry(spriteDesc, -0.9F);
            spriteDesc.drawMode = hbn::SpriteDrawMode::Tiled;
            appendSpriteGeometry(spriteDesc, 0.9F);
        }
    }

    scene.recomputeBounds();
}

void buildSecondaryScene(hbg::render::RenderScene& scene) {
    hbg::render::Camera camera;
    const hbg::Vec3 eye(0.0F, 0.15F, 2.6F);
    const hbg::Vec3 center(0.0F, 0.0F, 0.0F);
    camera.world = hbg::inverse(hbg::lookAtRH(eye, center, hbg::Vec3(0.0F, 1.0F, 0.0F)));
    camera.yfov = 1.0471975512F;
    camera.aspect = static_cast<float>(kWidth) / static_cast<float>(kHeight);
    camera.nearClip = 0.1F;
    camera.farClip = 100.0F;
    camera.clearColor = hbg::Vec4(0.8F, 0.1F, 0.1F, 1.0F);
    scene.cameras.push_back(std::move(camera));

    hbg::render::Light light;
    light.name = "hdrp.secondary.sun";
    light.type = hbg::render::LightType::Directional;
    light.color = hbg::Vec3(1.0F, 1.0F, 1.0F);
    light.intensity = 3.0F;
    light.castShadows = false;
    light.world = hbg::inverse(hbg::lookAtRH(
        hbg::Vec3(4.0F, 6.0F, 3.0F), hbg::Vec3(0.0F, 0.0F, 0.0F), hbg::Vec3(0.0F, 1.0F, 0.0F)));
    scene.lights.push_back(std::move(light));
    scene.recomputeBounds();
}

void buildPlanarScene(hbg::render::RenderScene& scene, PlanarTest test) {
    hbg::asset::ImageAsset image;
    image.name = "hdrp.planar.sprite";
    image.width = 16;
    image.height = 16;
    image.format = hbg::gfx::TextureFormat::RGBA8;
    image.pixels.resize(16U * 16U * 4U);
    for (std::uint32_t y = 0; y < 16; ++y) {
        for (std::uint32_t x = 0; x < 16; ++x) {
            const std::size_t index = (static_cast<std::size_t>(y) * 16U + x) * 4U;
            const bool border = x < 2U || y < 2U || x >= 14U || y >= 14U;
            image.pixels[index + 0U] = border ? 255U : 180U;
            image.pixels[index + 1U] = border ? 255U : 180U;
            image.pixels[index + 2U] = border ? 255U : 180U;
            image.pixels[index + 3U] = 255U;
        }
    }
    scene.images.push_back(std::move(image));

    hbg::render::Sprite sprite;
    sprite.imageIndex = 0;
    sprite.uvRect = hbg::Vec4{0.0F, 0.0F, 1.0F, 1.0F};
    sprite.size = hbg::Vec2{2.4F, 2.4F};
    sprite.pivot = hbg::Vec2{0.5F, 0.5F};
    sprite.color = hbg::Vec4{1.0F, 1.0F, 1.0F, 1.0F};
    sprite.world = hbg::Mat4::identity();
    sprite.worldBounds.min = hbg::Vec3{-1.2F, -1.2F, 0.0F};
    sprite.worldBounds.max = hbg::Vec3{1.2F, 1.2F, 0.0F};
    sprite.sortingLayer = 0;
    sprite.sortingOrder = 0;
    sprite.lit = true;

    int extraImageIndex = -1;
    if (test == PlanarTest::Cookie || test == PlanarTest::Normal) {
        hbg::asset::ImageAsset extra;
        extra.name = test == PlanarTest::Cookie ? "hdrp.planar.cookie" : "hdrp.planar.normal";
        extra.width = 8;
        extra.height = 8;
        extra.format = hbg::gfx::TextureFormat::RGBA8;
        extra.pixels.resize(8U * 8U * 4U);
        for (std::uint32_t y = 0; y < 8; ++y) {
            for (std::uint32_t x = 0; x < 8; ++x) {
                const std::size_t index = (static_cast<std::size_t>(y) * 8U + x) * 4U;
                if (test == PlanarTest::Cookie) {
                    const std::uint8_t value = ((x + y) % 2U) == 0U ? 255U : 40U;
                    extra.pixels[index + 0U] = value;
                    extra.pixels[index + 1U] = value;
                    extra.pixels[index + 2U] = value;
                    extra.pixels[index + 3U] = 255U;
                } else {
                    extra.pixels[index + 0U] = static_cast<std::uint8_t>(x * 255U / 7U);
                    extra.pixels[index + 1U] = 128U;
                    extra.pixels[index + 2U] = 255U;
                    extra.pixels[index + 3U] = 255U;
                }
            }
        }
        scene.images.push_back(std::move(extra));
        extraImageIndex = 1;
    }
    if (test == PlanarTest::Normal) {
        sprite.normalImageIndex = extraImageIndex;
        sprite.normalMapStrength = 1.0F;
    }
    scene.sprites.push_back(sprite);

    hbg::render::PlanarLightStyle& style = scene.planarLightStyles[0];
    style.enabled = true;
    style.blendMode = hbg::render::PlanarLightBlendMode::Additive;

    hbg::render::PlanarLight light;
    light.shape = hbg::render::PlanarLightShape::Point;
    light.world = hbg::Mat4::identity();
    light.color = hbg::Vec4{0.9F, 0.6F, 0.35F, 1.0F};
    light.intensity = 1.0F;
    light.falloffIntensity = 0.5F;
    light.pointInnerRadius = 0.0F;
    light.pointOuterRadius = 1.8F;
    light.blendStyle = 0;
    light.lightOrder = 0;
    light.shadowsEnabled = test == PlanarTest::Shadow;
    light.lightLayerMask = 0xffffU;
    if (test == PlanarTest::Cookie) {
        light.cookieImageIndex = extraImageIndex;
        light.cookieUvRect = hbg::Vec4{0.0F, 0.0F, 1.0F, 1.0F};
    } else if (test == PlanarTest::Normal) {
        light.useNormalMap = true;
        light.normalMapDistance = 2.5F;
        light.world.values[12] = -0.8F;
    } else if (test == PlanarTest::Shadow) {
        light.shadowIntensity = 0.9F;
        light.shadowSoftness = 0.2F;
        light.shadowSoftnessFalloff = 0.5F;
    } else if (test == PlanarTest::Volume) {
        light.volumetricEnabled = true;
        light.volumeIntensity = 0.8F;
    }
    const hbg::render::PlanarLightMesh mesh = hbg::render::buildPlanarPointLightMesh(light);
    scene.planarLights.push_back(light);
    hbg::render::appendPlanarLightMesh(scene, scene.planarLights.back(), mesh);

    if (test == PlanarTest::Shadow) {
        scene.planarShadowPoints = {hbg::Vec2{0.5F, -0.4F}, hbg::Vec2{1.3F, -0.4F},
                                    hbg::Vec2{1.3F, 0.4F}, hbg::Vec2{0.5F, 0.4F}};
        hbg::render::PlanarShadowCaster caster;
        caster.pointOffset = 0;
        caster.pointCount = 4;
        caster.castsShadows = true;
        caster.selfShadows = false;
        caster.lightLayerMask = 0xffffU;
        scene.planarShadowCasters.push_back(caster);
    }

    hbg::render::Camera camera;
    camera.world = hbg::inverse(hbg::lookAtRH(
        hbg::Vec3(0.0F, 0.0F, 4.0F), hbg::Vec3(0.0F, 0.0F, 0.0F), hbg::Vec3(0.0F, 1.0F, 0.0F)));
    camera.yfov = 1.0471975512F;
    camera.aspect = static_cast<float>(kWidth) / static_cast<float>(kHeight);
    camera.nearClip = 0.1F;
    camera.farClip = 20.0F;
    camera.clearColor = hbg::Vec4(0.0F, 0.0F, 0.0F, 1.0F);
    scene.cameras.push_back(std::move(camera));
    scene.recomputeBounds();
}

std::uint32_t readBigEndian32(const std::uint8_t* bytes) {
    return (static_cast<std::uint32_t>(bytes[0]) << 24U) |
           (static_cast<std::uint32_t>(bytes[1]) << 16U) |
           (static_cast<std::uint32_t>(bytes[2]) << 8U) | static_cast<std::uint32_t>(bytes[3]);
}

bool verifyScreenshot(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        std::fprintf(stderr, "hdrp smoke: screenshot missing: %s\n", path.c_str());
        return false;
    }
    std::uint8_t header[24]{};
    file.read(reinterpret_cast<char*>(header), sizeof(header));
    if (file.gcount() != static_cast<std::streamsize>(sizeof(header)) || header[0] != 0x89 ||
        header[1] != 'P' || header[2] != 'N' || header[3] != 'G') {
        std::fprintf(stderr, "hdrp smoke: screenshot is not a PNG\n");
        return false;
    }
    const std::uint32_t width = readBigEndian32(&header[16]);
    const std::uint32_t height = readBigEndian32(&header[20]);
    if (width != kWidth || height != kHeight) {
        std::fprintf(stderr, "hdrp smoke: screenshot is %ux%u, expected %ux%u\n", width, height,
                     kWidth, kHeight);
        return false;
    }
    return true;
}

bool verifyBackground(const std::string& path, bool dark) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        std::fprintf(stderr, "hdrp smoke: screenshot missing for pixel check\n");
        return false;
    }
    const std::streamsize size = file.tellg();
    file.seekg(0, std::ios::beg);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    if (size <= 0 || !file.read(reinterpret_cast<char*>(bytes.data()), size)) {
        std::fprintf(stderr, "hdrp smoke: screenshot read failed\n");
        return false;
    }

    bx::DefaultAllocator allocator;
    bx::Error parseError;
    bimg::ImageContainer* image =
        bimg::imageParse(&allocator, bytes.data(), static_cast<std::uint32_t>(bytes.size()),
                         bimg::TextureFormat::RGBA8, &parseError);
    if (image == nullptr || image->m_width < 4 || image->m_height < 4) {
        std::fprintf(stderr, "hdrp smoke: screenshot decode failed\n");
        if (image != nullptr) {
            bimg::imageFree(image);
        }
        return false;
    }
    const auto* pixels = static_cast<const std::uint8_t*>(image->m_data);
    const std::size_t index = (static_cast<std::size_t>(2) * image->m_width + 2u) * 4u;
    const int red = pixels[index + 0];
    const int green = pixels[index + 1];
    const int blue = pixels[index + 2];
    bimg::imageFree(image);
    std::printf("hdrp smoke: background=(%d,%d,%d)\n", red, green, blue);
    if (dark) {
        return red < 40 && green < 40 && blue < 40;
    }
    return red > 90 && red > green + 50 && red > blue + 50;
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
    windowDesc.title = "hobi_new hdrp render smoke";
    windowDesc.resizable = false;

    hbg::Window window;
    if (!window.init(windowDesc) || window.nativeHandle() == nullptr) {
        hbg::log::shutdown();
        std::fprintf(stderr, "hdrp smoke: window unavailable\n");
        return kDeviceUnavailable;
    }

    hbg::render::RenderScene scene;
    const bool secondaryScene = options.flagScene || options.capeScene || options.joltScene;
    if (options.planar != PlanarTest::None) {
        buildPlanarScene(scene, options.planar);
    } else if (secondaryScene) {
        buildSecondaryScene(scene);
    } else {
        buildCubeScene(scene, options.spriteAlpha, options.spriteSkin, options.spriteMask,
                       options.materialOverride);
    }

    hbn::render::RenderDeviceConfig config;
    config.nativeWindow = window.nativeHandle();
    config.width = kWidth;
    config.height = kHeight;
    config.backend = options.backend;
    config.vsync = false;

    hbn::render::RenderDevice device;
    std::string error;
    if (!device.initialize(config, scene, &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "hdrp smoke: device unavailable (%s)\n", error.c_str());
        return kDeviceUnavailable;
    }
    device.setShadowsEnabled(false);

    hbn::render::DebugDraw debugDraw;
    if (options.debugDrawScene) {
        device.setDebugDraw(&debugDraw);
    }

    hbn::render::DynamicMeshSink* dynamicSink = nullptr;
    if (options.dynamicMesh) {
        dynamicSink = device.dynamicMeshSink();
        if (dynamicSink == nullptr) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            std::fprintf(stderr, "hdrp smoke: dynamic mesh sink unavailable\n");
            return 1;
        }
        const std::array<hbn::Vec3, 3> trianglePositions = {
            hbn::Vec3(-0.55f, -0.35f, 1.0f),
            hbn::Vec3(0.55f, -0.35f, 1.0f),
            hbn::Vec3(0.0f, 0.55f, 1.0f),
        };
        const std::array<hbn::Vec3, 3> triangleNormals = {
            hbn::Vec3(0.0f, 0.0f, 1.0f),
            hbn::Vec3(0.0f, 0.0f, 1.0f),
            hbn::Vec3(0.0f, 0.0f, 1.0f),
        };
        const std::array<std::uint32_t, 3> triangleIndices = {0, 1, 2};
        ClothGeometry cloth;
        if (options.flagScene || options.capeScene) {
            cloth = makeClothGeometry(options.capeScene);
        }
#if defined(HBN_HDRP_HAS_PHYSICS)
        else if (options.joltScene) {
            cloth = makeJoltClothGeometry();
        }
#endif
        if (options.joltScene && cloth.positions.empty()) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            std::fprintf(stderr, "hdrp smoke: Jolt cloth simulation failed\n");
            return 1;
        }
        hbn::render::DynamicMeshDesc dynamicDesc;
        if (options.flagScene || options.capeScene || options.joltScene) {
            dynamicDesc.positions = cloth.positions;
            dynamicDesc.normals = cloth.normals;
            dynamicDesc.previousPositions = cloth.positions;
            dynamicDesc.indices = cloth.indices;
            dynamicDesc.bounds = cloth.bounds;
        } else {
            dynamicDesc.positions = trianglePositions;
            dynamicDesc.normals = triangleNormals;
            dynamicDesc.indices = triangleIndices;
        }
        dynamicDesc.doubleSided = true;
        const bool clothScene = options.flagScene || options.capeScene || options.joltScene;
        dynamicDesc.castShadows = clothScene;
        dynamicDesc.receiveShadows = clothScene;
        if (!dynamicSink->create(1, dynamicDesc, &error)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            std::fprintf(stderr, "hdrp smoke: dynamic mesh create failed (%s)\n", error.c_str());
            return 1;
        }
    }

    std::error_code removeError;
    std::filesystem::remove(options.screenshotPath, removeError);

    bool pickHitOk = false;
    bool pickMissOk = false;
    for (int frame = 0; frame < kFrames; ++frame) {
        if (frame == 0) {
            device.requestPick(0.5f, 0.5f);
        } else if (frame == 1) {
            device.requestPick(0.02f, 0.02f);
        }
        if (frame + 1 == kFrames && !device.requestScreenshot(options.screenshotPath, &error)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            std::fprintf(stderr, "hdrp smoke: screenshot request failed (%s)\n", error.c_str());
            return 1;
        }
        if (options.debugDrawScene) {
            debugDraw.beginFrame(hbn::render::DebugDraw::Clock::now());
            debugDraw.line({-1.4f, -0.9f, 0.2f}, {1.4f, 0.9f, 0.2f}, {1.0f, 0.2f, 0.2f, 1.0f},
                           0.0f, true);
            debugDraw.line({-1.4f, 0.9f, 0.5f}, {1.4f, -0.9f, 0.5f}, {0.2f, 1.0f, 0.2f, 1.0f},
                           0.0f, false);
            debugDraw.sphere({0.0f, 0.0f, 0.0f}, 0.85f, {0.2f, 0.5f, 1.0f, 1.0f}, 24, 0.0f,
                             false);
            debugDraw.box(hbn::Mat4::identity(), {0.65f, 0.65f, 0.65f},
                          {1.0f, 0.7f, 0.2f, 1.0f}, 0.0f, true);
        }
        if (!device.render(scene, kWidth, kHeight, static_cast<float>(frame) / 60.0f, &error)) {
            device.shutdown();
            window.shutdown();
            hbg::log::shutdown();
            std::fprintf(stderr, "hdrp smoke: render failed (%s)\n", error.c_str());
            return 1;
        }
        window.pollEvents();
        const hbn::render::RenderPickResult pick = device.pickResult();
        if (frame == 0) {
            pickHitOk = pick.ready && pick.slot == 0;
            std::printf("hdrp smoke: center pick ready=%d slot=%u\n", pick.ready ? 1 : 0,
                        pick.slot);
        } else if (frame == 1) {
            pickMissOk = pick.ready && pick.slot == 0xffffffffu;
            std::printf("hdrp smoke: corner pick ready=%d slot=%u\n", pick.ready ? 1 : 0,
                        pick.slot);
        }
    }

    const hbn::render::RenderFrameStats frameStats = device.lastFrameStats();
    const bool skinningOk = frameStats.gpuDeformation && frameStats.deformationDispatches > 0;
    const hbn::render::DynamicMeshStats dynamicStats =
        dynamicSink != nullptr ? dynamicSink->stats() : hbn::render::DynamicMeshStats{};
    const bool dynamicOk =
        !options.dynamicMesh || (dynamicStats.liveMeshes == 1 && dynamicStats.drawCalls > 0);
    std::printf("hdrp smoke: backend=%s frames=%llu gpuDeformation=%d dispatches=%u "
                "dynamicLive=%llu dynamicDraws=%llu debugLines=%u debugDraws=%u\n",
                device.backendName(), static_cast<unsigned long long>(frameStats.frameIndex),
                frameStats.gpuDeformation ? 1 : 0, frameStats.deformationDispatches,
                static_cast<unsigned long long>(dynamicStats.liveMeshes),
                static_cast<unsigned long long>(dynamicStats.drawCalls), frameStats.debugLineCount,
                frameStats.debugDrawCalls);

    if (dynamicSink != nullptr) {
        dynamicSink->destroy(1);
    }
    device.shutdown();
    window.shutdown();

    bool goldenOk = true;
    if (!options.goldenPath.empty()) {
        hbn::test::GoldenCompareResult result;
        std::string goldenError;
        goldenOk = hbn::test::compareGoldenScreenshot(options.screenshotPath, options.goldenPath,
                                                      options.goldenOptions, &result, &goldenError);
        if (goldenOk) {
            std::printf("hdrp smoke: screenshot golden match path=%s diff_pixels=%llu/%llu\n",
                        options.goldenPath.c_str(),
                        static_cast<unsigned long long>(result.diffPixels),
                        static_cast<unsigned long long>(result.totalPixels));
        } else {
            std::fprintf(stderr, "hdrp smoke: screenshot golden mismatch: %s\n",
                         goldenError.c_str());
        }
    }

    const bool planar = options.planar != PlanarTest::None;
    const bool pickOk = planar || secondaryScene || (pickHitOk && pickMissOk);
    const bool deformOk = planar || secondaryScene || skinningOk;
    const bool debugDrawOk =
        !options.debugDrawScene || (frameStats.debugLineCount > 0 && frameStats.debugDrawCalls > 0);
    const bool ok = verifyScreenshot(options.screenshotPath) &&
                    verifyBackground(options.screenshotPath, planar) && pickOk && deformOk &&
                    dynamicOk && debugDrawOk && goldenOk;
    hbg::log::shutdown();
    return ok ? 0 : 1;
}