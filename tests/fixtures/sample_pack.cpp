#include <array>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

#include <anim/clip/ClipIO.h>

#include <algorithm>
#include <parcel/assets/animation_clip_asset.hpp>

#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/material_asset.hpp>
#include <parcel/assets/mesh_asset.hpp>
#include <parcel/assets/raw_file_asset.hpp>
#include <parcel/assets/serializers.hpp>
#include <parcel/assets/texture_asset.hpp>
#include <parcel/core/hash.hpp>
#include <parcel/pack/pack.hpp>

#include <hbn/scene/ai_components.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/scene/vfx_components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

namespace {

std::string ToUtf8(const std::filesystem::path& path) {
    const std::u8string value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

parcel::core::AssetGuid GuidFrom(std::string_view name) {
    const parcel::core::Hash256 hash = parcel::core::Sha256("hbn.sample:" + std::string(name));
    std::array<std::byte, 16> bytes{};
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        bytes[index] = static_cast<std::byte>(hash.bytes[index]);
    }
    return parcel::core::Guid128::FromBytes(std::span<const std::byte, 16>(bytes));
}

hbn::asset::AssetGuid ToEngineGuid(const parcel::core::AssetGuid& source) {
    hbn::asset::AssetGuid result;
    for (std::size_t index = 0; index < result.bytes.size(); ++index) {
        result.bytes[index] = source.bytes[index];
    }
    return result;
}

bool WriteFile(const std::filesystem::path& path, std::span<const std::byte> data) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) {
        return false;
    }
    std::ofstream file(path, std::ios::binary);
    if (!file) {
        return false;
    }
    file.write(reinterpret_cast<const char*>(data.data()),
               static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(file);
}

hbn::Mat4 Translation(const float x, const float y, const float z) {
    hbn::Mat4 matrix = hbn::Mat4::identity();
    matrix.values[12] = x;
    matrix.values[13] = y;
    matrix.values[14] = z;
    return matrix;
}

bool WriteHumanoidPack(const std::filesystem::path& project, const std::filesystem::path& cooked,
                       const std::filesystem::path& output,
                       const parcel::assets::TypeRegistry& registry) {
    parcel::assets::TextureAsset texture;
    texture.format = parcel::assets::TextureFormat::RGBA8;
    texture.sRGB = true;
    texture.mip_count = 1;
    parcel::assets::TextureMip mip;
    mip.width = 4;
    mip.height = 4;
    mip.row_pitch = 16;
    mip.data.resize(64);
    for (std::uint32_t y = 0; y < 4; ++y) {
        for (std::uint32_t x = 0; x < 4; ++x) {
            const std::size_t offset = (static_cast<std::size_t>(y) * 4 + x) * 4;
            const bool warm = (x + y) % 2 == 0;
            mip.data[offset + 0] = static_cast<std::byte>(warm ? 245 : 40);
            mip.data[offset + 1] = static_cast<std::byte>(warm ? 120 : 170);
            mip.data[offset + 2] = static_cast<std::byte>(warm ? 35 : 245);
            mip.data[offset + 3] = std::byte{0xff};
        }
    }
    texture.mips.push_back(std::move(mip));
    const parcel::core::AssetGuid textureGuid = GuidFrom("humanoid-texture");
    const auto textureBytes = parcel::assets::EncodeAssetBytes(texture, registry);
    if (!textureBytes ||
        !WriteFile(cooked / "textures" / (textureGuid.ToHex() + ".prca"), textureBytes.Value())) {
        std::fprintf(stderr, "failed to write humanoid texture\n");
        return false;
    }

    parcel::assets::MaterialAsset material;
    material.name = "humanoid-skin-material";
    material.type = parcel::assets::MaterialType::Unlit;
    material.double_sided = true;
    material.base_color_texture.texture = textureGuid;
    material.base_color_factor = {1.0f, 1.0f, 1.0f, 1.0f};
    material.roughness = 0.8f;
    const parcel::core::AssetGuid materialGuid = GuidFrom("humanoid-material");
    const auto materialBytes = parcel::assets::EncodeAssetBytes(material, registry);
    if (!materialBytes || !WriteFile(cooked / "materials" / (materialGuid.ToHex() + ".prca"),
                                     materialBytes.Value())) {
        std::fprintf(stderr, "failed to write humanoid material\n");
        return false;
    }

    parcel::assets::MeshAsset mesh;
    mesh.name = "humanoid-skinned-strip";
    mesh.vertices.resize(4);
    mesh.vertices[0].position = {-0.25f, -0.5f, 0.0f};
    mesh.vertices[1].position = {0.25f, -0.5f, 0.0f};
    mesh.vertices[2].position = {0.25f, 0.5f, 0.0f};
    mesh.vertices[3].position = {-0.25f, 0.5f, 0.0f};
    for (parcel::assets::MeshVertex& vertex : mesh.vertices) {
        vertex.normal = {0.0f, 0.0f, 1.0f};
    }
    mesh.vertices[0].texcoord0 = {0.0f, 1.0f};
    mesh.vertices[1].texcoord0 = {1.0f, 1.0f};
    mesh.vertices[2].texcoord0 = {1.0f, 0.0f};
    mesh.vertices[3].texcoord0 = {0.0f, 0.0f};
    mesh.indices = {0, 1, 2, 0, 2, 3};
    mesh.bounds = {.center = {0.0f, 0.0f, 0.0f}, .extents = {0.25f, 0.5f, 0.0f}};
    parcel::assets::SubMesh submesh;
    submesh.index_count = 6;
    submesh.material_index = 0;
    submesh.bounds = mesh.bounds;
    mesh.sub_meshes.push_back(submesh);
    mesh.skin_vertices.resize(4);
    for (std::size_t index = 0; index < 4; ++index) {
        mesh.skin_vertices[index].joints = {index < 2 ? 0U : 1U, 0U, 0U, 0U};
        mesh.skin_vertices[index].weights = {1.0f, 0.0f, 0.0f, 0.0f};
    }
    mesh.has_normals = true;
    mesh.has_uv0 = true;
    const parcel::core::AssetGuid meshGuid = GuidFrom("humanoid-mesh");
    const auto meshBytes = parcel::assets::EncodeAssetBytes(mesh, registry);
    if (!meshBytes ||
        !WriteFile(cooked / "meshes" / (meshGuid.ToHex() + ".prca"), meshBytes.Value())) {
        std::fprintf(stderr, "failed to write humanoid mesh\n");
        return false;
    }

    anim::BoneLocalClip clip;
    clip.length = 1.0f;
    clip.looping = true;
    clip.averageSpeed = 1.0f;
    anim::BoneChannel channel;
    channel.boneIndex = 1;
    channel.hasPosition = 1;
    const float times[] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f};
    const float offsets[] = {0.0f, 0.25f, 0.0f, -0.25f, 0.0f};
    for (std::size_t index = 0; index < 5; ++index) {
        channel.position[0].keys.push_back(
            anim::Keyframe{times[index], offsets[index], 0.0f, 0.0f});
        channel.position[1].keys.push_back(anim::Keyframe{times[index], 0.5f, 0.0f, 0.0f});
        channel.position[2].keys.push_back(anim::Keyframe{times[index], 0.0f, 0.0f, 0.0f});
    }
    clip.channels.push_back(channel);
    const std::vector<std::uint8_t> clipBytes = anim::encodeClip(clip);
    if (clipBytes.empty()) {
        std::fprintf(stderr, "failed to encode humanoid clip\n");
        return false;
    }
    parcel::assets::RawFileAsset rawClip;
    rawClip.name = "humanoid-take001";
    rawClip.data.resize(clipBytes.size());
    for (std::size_t index = 0; index < clipBytes.size(); ++index) {
        rawClip.data[index] = static_cast<std::byte>(clipBytes[index]);
    }
    const parcel::core::AssetGuid clipGuid = GuidFrom("humanoid-clip");
    const auto rawBytes = parcel::assets::EncodeAssetBytes(rawClip, registry);
    if (!rawBytes || !WriteFile(cooked / "raw" / (clipGuid.ToHex() + ".prca"), rawBytes.Value())) {
        std::fprintf(stderr, "failed to write humanoid animation\n");
        return false;
    }

    hbn::World sceneWorld;
    const hbn::PersistentId rootJoint =
        sceneWorld.commands().create({}, [&sceneWorld](const entt::entity entity) {
            sceneWorld.registry().emplace<hbn::Name>(entity, hbn::Name{"Root"});
            sceneWorld.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    const hbn::PersistentId tipJoint =
        sceneWorld.commands().create(rootJoint, [&sceneWorld](const entt::entity entity) {
            sceneWorld.registry().emplace<hbn::Name>(entity, hbn::Name{"Tip"});
            hbn::LocalTransform transform;
            transform.position = {0.0f, 0.5f, 0.0f};
            sceneWorld.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    sceneWorld.commands().create({}, [&sceneWorld](const entt::entity entity) {
        hbn::Camera camera;
        camera.aspect = 16.0f / 9.0f;
        camera.clearColor = hbn::Vec4{0.05f, 0.06f, 0.10f, 1.0f};
        sceneWorld.registry().emplace<hbn::Camera>(entity, camera);
        hbn::LocalTransform transform;
        transform.position = {0.0f, 0.5f, 3.0f};
        sceneWorld.registry().emplace<hbn::LocalTransform>(entity, transform);
    });
    sceneWorld.commands().create({}, [&sceneWorld, rootJoint, tipJoint, meshGuid, materialGuid,
                                      clipGuid](const entt::entity entity) {
        sceneWorld.registry().emplace<hbn::Name>(entity, hbn::Name{"HumanoidMesh"});
        sceneWorld.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        hbn::MeshRenderer renderer;
        renderer.mesh = ToEngineGuid(meshGuid);
        renderer.materials = {ToEngineGuid(materialGuid)};
        renderer.castShadows = false;
        renderer.receiveShadows = false;
        sceneWorld.registry().emplace<hbn::MeshRenderer>(entity, renderer);
        hbn::SkinBinding skin;
        skin.joints = {rootJoint, tipJoint};
        skin.inverseBindMatrices = {hbn::Mat4::identity(), Translation(0.0f, -0.5f, 0.0f)};
        sceneWorld.registry().emplace<hbn::SkinBinding>(entity, std::move(skin));
        hbn::AnimationPlayer player;
        player.clips = {ToEngineGuid(clipGuid)};
        sceneWorld.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
    });
    sceneWorld.endFrame(0.0f);
    parcel::assets::AnimationClipAsset parcelClip;
    parcelClip.name = "humanoid-parcel-take";
    parcelClip.duration = 1.0f;
    parcel::assets::AnimationChannel parcelTranslation;
    parcelTranslation.target = parcel::scene::SceneEntityId{tipJoint.value};
    parcelTranslation.path = parcel::assets::AnimationPath::Translation;
    parcelTranslation.interpolation = parcel::assets::AnimationInterpolation::Linear;
    parcelTranslation.times = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f};
    parcelTranslation.values = {
        parcel::Vec4{0.0f, 0.5f, 0.0f, 0.0f}, parcel::Vec4{0.25f, 0.5f, 0.0f, 0.0f},
        parcel::Vec4{0.0f, 0.5f, 0.0f, 0.0f}, parcel::Vec4{-0.25f, 0.5f, 0.0f, 0.0f},
        parcel::Vec4{0.0f, 0.5f, 0.0f, 0.0f}};
    parcelClip.channels.push_back(std::move(parcelTranslation));
    const parcel::core::AssetGuid parcelClipGuid = GuidFrom("humanoid-parcel-clip");
    const auto parcelClipBytes = parcel::assets::EncodeAssetBytes(parcelClip, registry);
    if (!parcelClipBytes || !WriteFile(cooked / "animations" / (parcelClipGuid.ToHex() + ".prca"),
                                       parcelClipBytes.Value())) {
        std::fprintf(stderr, "failed to write humanoid parcel animation\n");
        return false;
    }

    hbn::World parcelSceneWorld;
    parcelSceneWorld.commands().reserveIdsThrough(std::max(rootJoint.value, tipJoint.value));
    parcelSceneWorld.commands().createWithId(
        rootJoint, {}, [&parcelSceneWorld, parcelClipGuid](const entt::entity entity) {
            parcelSceneWorld.registry().emplace<hbn::Name>(entity, hbn::Name{"Root"});
            parcelSceneWorld.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            hbn::AnimationPlayer player;
            player.clips = {ToEngineGuid(parcelClipGuid)};
            parcelSceneWorld.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
        });
    parcelSceneWorld.commands().createWithId(
        tipJoint, rootJoint, [&parcelSceneWorld](const entt::entity entity) {
            parcelSceneWorld.registry().emplace<hbn::Name>(entity, hbn::Name{"Tip"});
            hbn::LocalTransform transform;
            transform.position = {0.0f, 0.5f, 0.0f};
            parcelSceneWorld.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    parcelSceneWorld.commands().create({}, [&parcelSceneWorld](const entt::entity entity) {
        hbn::Camera camera;
        camera.aspect = 16.0f / 9.0f;
        camera.clearColor = hbn::Vec4{0.05f, 0.06f, 0.10f, 1.0f};
        parcelSceneWorld.registry().emplace<hbn::Camera>(entity, camera);
        hbn::LocalTransform transform;
        transform.position = {0.0f, 0.5f, 3.0f};
        parcelSceneWorld.registry().emplace<hbn::LocalTransform>(entity, transform);
    });
    parcelSceneWorld.commands().create({}, [&parcelSceneWorld, rootJoint, tipJoint, meshGuid,
                                            materialGuid](const entt::entity entity) {
        parcelSceneWorld.registry().emplace<hbn::Name>(entity, hbn::Name{"HumanoidMesh"});
        parcelSceneWorld.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        hbn::MeshRenderer renderer;
        renderer.mesh = ToEngineGuid(meshGuid);
        renderer.materials = {ToEngineGuid(materialGuid)};
        renderer.castShadows = false;
        renderer.receiveShadows = false;
        parcelSceneWorld.registry().emplace<hbn::MeshRenderer>(entity, renderer);
        hbn::SkinBinding skin;
        skin.joints = {rootJoint, tipJoint};
        skin.inverseBindMatrices = {hbn::Mat4::identity(), Translation(0.0f, -0.5f, 0.0f)};
        parcelSceneWorld.registry().emplace<hbn::SkinBinding>(entity, std::move(skin));
    });
    parcelSceneWorld.endFrame(0.0f);
    hbn::scene::SceneData parcelSceneData;
    std::string parcelSceneError;
    if (!hbn::scene::SceneWriter::write(parcelSceneWorld, {}, parcelSceneData, &parcelSceneError)) {
        std::fprintf(stderr, "failed to build humanoid parcel scene: %s\n",
                     parcelSceneError.c_str());
        return false;
    }
    std::vector<std::byte> parcelSceneBytes;
    if (!hbn::scene::SceneWriter::encode(parcelSceneData, parcelSceneBytes, &parcelSceneError)) {
        std::fprintf(stderr, "failed to encode humanoid parcel scene: %s\n",
                     parcelSceneError.c_str());
        return false;
    }
    parcel::pack::PackConfig packConfig;
    packConfig.project_root = ToUtf8(project);
    packConfig.cooked_root = ToUtf8(cooked);
    packConfig.output_root = ToUtf8(output);
    packConfig.package_name = "hbn_sample";
    packConfig.package_version = "1.0.0";
    packConfig.target = "windows";
    packConfig.jobs = 1;
    for (const auto& [name, path] : std::array<std::pair<const char*, const char*>, 5>{
             std::pair{"materials", "materials"}, std::pair{"meshes", "meshes"},
             std::pair{"textures", "textures"}, std::pair{"raw", "raw"},
             std::pair{"animations", "animations"}}) {
        parcel::pack::CollectorConfig collector;
        collector.name = name;
        collector.type = parcel::pack::CollectorType::Main;
        collector.path = path;
        collector.address_rule = parcel::pack::AddressRule::AssetPath;
        collector.bundle = name;
        packConfig.collectors.push_back(std::move(collector));
    }
    const auto packResult = parcel::pack::RunPack(packConfig);
    if (!packResult) {
        std::fprintf(stderr, "failed to pack humanoid assets\n");
        return false;
    }

    hbn::scene::SceneData sceneData;
    std::string sceneError;
    if (!hbn::scene::SceneWriter::write(sceneWorld, {}, sceneData, &sceneError)) {
        std::fprintf(stderr, "failed to build humanoid scene: %s\n", sceneError.c_str());
        return false;
    }
    std::vector<std::byte> sceneBytes;
    if (!hbn::scene::SceneWriter::encode(sceneData, sceneBytes, &sceneError)) {
        std::fprintf(stderr, "failed to encode humanoid scene: %s\n", sceneError.c_str());
        return false;
    }
    const std::filesystem::path packageRoot =
        output / packConfig.target / packConfig.package_name / packConfig.package_version;
    if (!WriteFile(packageRoot / "scenes" / "humanoid.hbnscene", sceneBytes) ||
        !WriteFile(packageRoot / "scenes" / "humanoid_parcel.hbnscene", parcelSceneBytes)) {
        std::fprintf(stderr, "failed to write humanoid scene\n");
        return false;
    }
    std::printf("%s\n", ToUtf8(packageRoot).c_str());
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr,
                     "usage: hbn_sample_pack <output-root> [--gpu-effect=<vfxb>] [--humanoid]\n");
        return 2;
    }

    std::filesystem::path gpuEffectSource;
    bool humanoid = false;
    for (int index = 2; index < argc; ++index) {
        if (std::strncmp(argv[index], "--gpu-effect=", 13) == 0) {
            gpuEffectSource = std::filesystem::path(argv[index] + 13);
        } else if (std::strcmp(argv[index], "--humanoid") == 0) {
            humanoid = true;
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[index]);
            return 2;
        }
    }
    if (!gpuEffectSource.empty() && !std::filesystem::is_regular_file(gpuEffectSource)) {
        std::fprintf(stderr, "gpu effect asset is missing: %s\n", gpuEffectSource.string().c_str());
        return 2;
    }

    const std::filesystem::path root = std::filesystem::path(argv[1]);
    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
    const std::filesystem::path project = root / "source";
    const std::filesystem::path cooked = project / "cooked";
    const std::filesystem::path output = root / "package";
    std::filesystem::create_directories(cooked, fsError);
    if (fsError) {
        std::fprintf(stderr, "failed to create sample source directories\n");
        return 3;
    }

    parcel::assets::TypeRegistry registry;
    const auto serializers = parcel::assets::RegisterStandardAssetSerializers(registry);
    if (!serializers) {
        std::fprintf(stderr, "failed to register Parcel serializers\n");
        return 4;
    }
    if (humanoid) {
        return WriteHumanoidPack(project, cooked, output, registry) ? 0 : 13;
    }

    parcel::assets::TextureAsset texture;
    texture.format = parcel::assets::TextureFormat::RGBA8;
    texture.sRGB = true;
    texture.mip_count = 1;
    parcel::assets::TextureMip mip;
    mip.width = 2;
    mip.height = 2;
    mip.row_pitch = 8;
    mip.data.assign(16, std::byte{0xff});
    texture.mips.push_back(std::move(mip));
    const parcel::core::AssetGuid textureGuid = GuidFrom("texture");
    const auto textureBytes = parcel::assets::EncodeAssetBytes(texture, registry);
    if (!textureBytes ||
        !WriteFile(cooked / "textures" / (textureGuid.ToHex() + ".prca"), textureBytes.Value())) {
        std::fprintf(stderr, "failed to write sample texture\n");
        return 5;
    }

    parcel::assets::MaterialAsset material;
    material.name = "sample-material";
    material.base_color_texture.texture = textureGuid;
    material.base_color_factor = {0.8f, 0.9f, 1.0f, 1.0f};
    material.roughness = 0.5f;
    const parcel::core::AssetGuid materialGuid = GuidFrom("material");
    const auto materialBytes = parcel::assets::EncodeAssetBytes(material, registry);
    if (!materialBytes || !WriteFile(cooked / "materials" / (materialGuid.ToHex() + ".prca"),
                                     materialBytes.Value())) {
        std::fprintf(stderr, "failed to write sample material\n");
        return 6;
    }

    parcel::assets::MeshAsset mesh;
    mesh.name = "sample-triangle";
    mesh.vertices.resize(3);
    mesh.vertices[0].position = {0.0f, 0.0f, 0.0f};
    mesh.vertices[1].position = {1.0f, 0.0f, 0.0f};
    mesh.vertices[2].position = {0.0f, 1.0f, 0.0f};
    for (parcel::assets::MeshVertex& vertex : mesh.vertices) {
        vertex.normal = {0.0f, 0.0f, 1.0f};
    }
    mesh.vertices[0].texcoord0 = {0.0f, 0.0f};
    mesh.vertices[1].texcoord0 = {1.0f, 0.0f};
    mesh.vertices[2].texcoord0 = {0.0f, 1.0f};
    mesh.indices = {0, 1, 2};
    mesh.bounds = {.center = {0.5f, 0.5f, 0.0f}, .extents = {0.5f, 0.5f, 0.0f}};
    parcel::assets::SubMesh submesh;
    submesh.index_count = 3;
    submesh.material_index = 0;
    submesh.bounds = mesh.bounds;
    mesh.sub_meshes.push_back(submesh);
    mesh.has_normals = true;
    mesh.has_uv0 = true;
    const parcel::core::AssetGuid meshGuid = GuidFrom("mesh");
    const auto meshBytes = parcel::assets::EncodeAssetBytes(mesh, registry);
    if (!meshBytes ||
        !WriteFile(cooked / "meshes" / (meshGuid.ToHex() + ".prca"), meshBytes.Value())) {
        std::fprintf(stderr, "failed to write sample mesh\n");
        return 7;
    }

    const std::string behaviorTreeXml = R"(<root BTCPP_format="4">
  <BehaviorTree ID="SampleTree">
    <Sequence>
      <BlackboardCondition key="sample" expected="ok"/>
      <Wait seconds="0.01"/>
    </Sequence>
  </BehaviorTree>
</root>
)";
    parcel::assets::RawFileAsset behaviorTree;
    behaviorTree.name = "sample-behavior-tree";
    behaviorTree.data.resize(behaviorTreeXml.size());
    for (std::size_t index = 0; index < behaviorTreeXml.size(); ++index) {
        behaviorTree.data[index] = static_cast<std::byte>(behaviorTreeXml[index]);
    }
    const parcel::core::AssetGuid behaviorTreeGuid = GuidFrom("behavior-tree");
    const auto behaviorTreeBytes = parcel::assets::EncodeAssetBytes(behaviorTree, registry);
    if (!behaviorTreeBytes ||
        !WriteFile(cooked / "behavior_trees" / (behaviorTreeGuid.ToHex() + ".prca"),
                   behaviorTreeBytes.Value())) {
        std::fprintf(stderr, "failed to write sample behavior tree\n");
        return 7;
    }

    parcel::pack::PackConfig packConfig;
    packConfig.project_root = ToUtf8(project);
    packConfig.cooked_root = ToUtf8(cooked);
    packConfig.output_root = ToUtf8(output);
    packConfig.package_name = "hbn_sample";
    packConfig.package_version = "1.0.0";
    packConfig.target = "windows";
    packConfig.jobs = 1;
    for (const auto& [name, type, path] :
         std::array<std::tuple<const char*, parcel::pack::CollectorType, const char*>, 4>{
             std::tuple{"materials", parcel::pack::CollectorType::Main, "materials"},
             std::tuple{"meshes", parcel::pack::CollectorType::Main, "meshes"},
             std::tuple{"textures", parcel::pack::CollectorType::Main, "textures"},
             std::tuple{"behavior_trees", parcel::pack::CollectorType::Main, "behavior_trees"}}) {
        parcel::pack::CollectorConfig collector;
        collector.name = name;
        collector.type = type;
        collector.path = path;
        collector.address_rule = parcel::pack::AddressRule::AssetPath;
        collector.bundle = name;
        packConfig.collectors.push_back(std::move(collector));
    }
    const auto packResult = parcel::pack::RunPack(packConfig);
    if (!packResult) {
        std::fprintf(stderr, "failed to pack sample assets\n");
        return 8;
    }

    const std::string vfxJson = R"({
  "name": "packaged-minimal",
  "emissionRate": 64.0,
  "lifetime": 2.0,
  "startSpeed": 0.0,
  "gravity": [0.0, 0.0, 0.0],
  "size": 1.0,
  "duration": 10.0,
  "looping": true,
  "maxParticles": 64,
  "seed": 7,
  "color": [1.0, 0.5, 0.25, 1.0],
  "softParticles": false,
  "softDistance": 0.0,
  "unlit": true
})";
    std::vector<std::byte> vfxBytes(vfxJson.size());
    for (std::size_t index = 0; index < vfxJson.size(); ++index) {
        vfxBytes[index] = static_cast<std::byte>(vfxJson[index]);
    }
    const std::filesystem::path packageRoot =
        output / packConfig.target / packConfig.package_name / packConfig.package_version;
    if (!WriteFile(packageRoot / "effects" / "minimal.vfx.json", vfxBytes)) {
        std::fprintf(stderr, "failed to write sample vfx asset\n");
        return 9;
    }
    if (!gpuEffectSource.empty()) {
        std::error_code copyError;
        std::filesystem::create_directories(packageRoot / "effects", copyError);
        std::filesystem::copy_file(gpuEffectSource, packageRoot / "effects" / "minimal_unlit.vfxb",
                                   std::filesystem::copy_options::overwrite_existing, copyError);
        if (copyError) {
            std::fprintf(stderr, "failed to copy sample gpu vfx asset\n");
            return 9;
        }
        const std::string gpuVfxJson = R"({
  "name": "packaged-minimal-gpu",
  "gpuAsset": "minimal_unlit.vfxb",
  "emissionRate": 64.0,
  "lifetime": 2.0,
  "startSpeed": 0.0,
  "gravity": [0.0, 0.0, 0.0],
  "size": 1.0,
  "duration": 10.0,
  "looping": true,
  "maxParticles": 64,
  "seed": 7,
  "color": [1.0, 0.5, 0.25, 1.0],
  "softParticles": false,
  "softDistance": 0.0,
  "unlit": true
})";
        std::vector<std::byte> gpuVfxBytes(gpuVfxJson.size());
        for (std::size_t index = 0; index < gpuVfxJson.size(); ++index) {
            gpuVfxBytes[index] = static_cast<std::byte>(gpuVfxJson[index]);
        }
        if (!WriteFile(packageRoot / "effects" / "minimal_gpu.vfx.json", gpuVfxBytes)) {
            std::fprintf(stderr, "failed to write sample gpu companion vfx asset\n");
            return 9;
        }
    }

    hbn::World sceneWorld;
    sceneWorld.commands().create({}, [&sceneWorld](const entt::entity entity) {
        hbn::Camera camera;
        camera.aspect = 16.0F / 9.0F;
        camera.clearColor = hbn::Vec4{0.02F, 0.02F, 0.08F, 1.0F};
        sceneWorld.registry().emplace<hbn::Camera>(entity, camera);
        hbn::LocalTransform transform;
        transform.position = hbn::Vec3{0.0F, 0.0F, 3.0F};
        sceneWorld.registry().emplace<hbn::LocalTransform>(entity, transform);
    });
    const hbn::asset::AssetGuid sceneMeshGuid = ToEngineGuid(meshGuid);
    const hbn::asset::AssetGuid sceneMaterialGuid = ToEngineGuid(materialGuid);
    sceneWorld.commands().create(
        {}, [&sceneWorld, sceneMeshGuid, sceneMaterialGuid](const entt::entity entity) {
            hbn::LocalTransform transform;
            sceneWorld.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::MeshRenderer renderer;
            renderer.mesh = sceneMeshGuid;
            renderer.materials = {sceneMaterialGuid};
            renderer.castShadows = false;
            renderer.receiveShadows = false;
            sceneWorld.registry().emplace<hbn::MeshRenderer>(entity, renderer);
        });
    sceneWorld.commands().create({}, [&sceneWorld](const entt::entity entity) {
        hbn::LocalTransform transform;
        sceneWorld.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::vfx::VfxEmitter emitter;
        emitter.effect.name = "scene-minimal";
        emitter.assetPath = "effects/minimal.vfx.json";
        emitter.effect.emissionRate = 64.0F;
        emitter.effect.lifetime = 2.0F;
        emitter.effect.maxParticles = 64;
        emitter.effect.duration = 10.0F;
        emitter.effect.looping = true;
        sceneWorld.registry().emplace<hbn::vfx::VfxEmitter>(entity, emitter);
    });
    const hbn::asset::AssetGuid sceneTreeGuid = ToEngineGuid(behaviorTreeGuid);
    sceneWorld.commands().create({}, [&sceneWorld, sceneTreeGuid](const entt::entity entity) {
        hbn::LocalTransform transform;
        sceneWorld.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::BehaviorTreeAgent agent;
        agent.asset = sceneTreeGuid;
        agent.tickInterval = 0.0F;
        agent.enabled = true;
        hbn::BlackboardValue sample;
        sample.name = "sample";
        sample.type = hbn::BlackboardValueType::String;
        sample.stringValue = "ok";
        agent.blackboard.push_back(std::move(sample));
        sceneWorld.registry().emplace<hbn::BehaviorTreeAgent>(entity, std::move(agent));
    });
    sceneWorld.endFrame(0.0F);

    hbn::scene::SceneData sceneData;
    std::string sceneError;
    if (!hbn::scene::SceneWriter::write(sceneWorld, {}, sceneData, &sceneError)) {
        std::fprintf(stderr, "failed to build sample scene: %s\n", sceneError.c_str());
        return 10;
    }
    std::vector<std::byte> sceneBytes;
    if (!hbn::scene::SceneWriter::encode(sceneData, sceneBytes, &sceneError)) {
        std::fprintf(stderr, "failed to encode sample scene: %s\n", sceneError.c_str());
        return 11;
    }
    if (!WriteFile(packageRoot / "scenes" / "minimal.hbnscene", sceneBytes)) {
        std::fprintf(stderr, "failed to write sample scene\n");
        return 12;
    }

    std::printf("%s\n", ToUtf8(output).c_str());
    return 0;
}
