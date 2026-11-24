#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <hbn/asset/asset.hpp>
#include <hbn/asset/render_assets.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/world/world.hpp>

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#if defined(HBN_HAS_PARCEL)
#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/material_asset.hpp>
#include <parcel/assets/mesh_asset.hpp>
#include <parcel/assets/raw_file_asset.hpp>
#include <parcel/assets/scene_asset.hpp>
#include <parcel/assets/serializers.hpp>
#include <parcel/assets/texture_asset.hpp>
#include <parcel/core/hash.hpp>
#include <parcel/pack/pack.hpp>
#include <parcel/serialize/manifest.hpp>
#endif

#if defined(HBN_HAS_HBG)
#include <render/scene/render_scene.h>
#endif

TEST_CASE("asset service initializes and reports leaks") {
    hbn::asset::AssetService service;
    std::string error;
#if defined(HBN_HAS_PARCEL)
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_asset_test_package";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root);

    parcel::serialize::ManifestDesc manifest;
    manifest.package_name = "hbn_asset_test";
    manifest.package_version = "1.0.0";
    const auto written =
        parcel::serialize::WriteManifestFile((root / "manifest.bytes").string(), manifest);
    REQUIRE(written);

    hbn::asset::AssetConfig config;
    config.packageName = "hbn_asset_test";
    config.root = root.string();
    config.workerThreads = 1;
    REQUIRE(service.initialize(config, &error));
    CHECK(service.initialized());
    CHECK(service.assets().empty());
    CHECK_FALSE(service.find("missing").has_value());

    const hbn::asset::AssetHandle missing = service.load("missing.prca");
    CHECK_FALSE(missing.valid());
    CHECK_FALSE(service.ready(missing));
    CHECK(service.bytes(missing).empty());
    service.release(missing);

    service.shutdown();
    CHECK_FALSE(service.initialized());
    CHECK(service.leaks());
    std::filesystem::remove_all(root, fsError);
#else
    const hbn::asset::AssetConfig config;
    CHECK_FALSE(service.initialize(config, &error));
    CHECK_FALSE(service.initialized());
    CHECK_FALSE(service.load("missing").valid());
    CHECK_FALSE(service.ready({}));
    CHECK(service.leaks());
    service.shutdown();
#endif
}

#if defined(HBN_HAS_PARCEL)
namespace {

std::string ToUtf8(const std::filesystem::path& path) {
    const std::u8string value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

parcel::core::AssetGuid GuidFrom(std::string_view name) {
    const parcel::core::Hash256 hash = parcel::core::Sha256("hbn.asset.test:" + std::string(name));
    std::array<std::byte, 16> bytes{};
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        bytes[index] = static_cast<std::byte>(hash.bytes[index]);
    }
    return parcel::core::Guid128::FromBytes(std::span<const std::byte, 16>(bytes));
}

void WriteFile(const std::filesystem::path& path, std::span<const std::byte> data) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary);
    REQUIRE(file);
    file.write(reinterpret_cast<const char*>(data.data()),
               static_cast<std::streamsize>(data.size()));
    REQUIRE(file);
}

} // namespace
#endif

TEST_CASE("render asset registry reports unavailable without hbg") {
#if defined(HBN_HAS_HBG)
    MESSAGE("hbg renderer is available");
#else
    hbn::asset::AssetService service;
    hbn::asset::RenderAssetRegistry registry;
    std::string error;
    CHECK(registry.scene() == nullptr);
    CHECK(registry.meshCount() == 0);
    CHECK_FALSE(registry.addMesh(service, {}));
    CHECK_FALSE(registry.addTexture(service, {}));
    CHECK_FALSE(registry.addMaterial(service, {}));
    CHECK_FALSE(registry.ensurePlaceholders(&error));
    CHECK_FALSE(error.empty());
#endif
}

TEST_CASE("asset service loads a packaged raw asset") {
#if !defined(HBN_HAS_PARCEL)
    MESSAGE("Parcel runtime is unavailable");
#else
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_asset_test_pack";
    std::filesystem::remove_all(root, fsError);
    const std::filesystem::path project = root / "project";
    const std::filesystem::path cooked = project / "cooked";
    const std::filesystem::path output = root / "build";
    std::filesystem::create_directories(cooked);

    parcel::assets::TypeRegistry registry;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(registry));
    parcel::assets::RawFileAsset raw;
    raw.name = "payload";
    raw.data = {std::byte{4}, std::byte{3}, std::byte{2}, std::byte{1}};
    const parcel::core::AssetGuid guid = GuidFrom("payload");
    const auto encoded = parcel::assets::EncodeAssetBytes(raw, registry);
    REQUIRE(encoded);
    const std::string address = "raw/" + guid.ToHex() + ".prca";
    WriteFile(cooked / "raw" / (guid.ToHex() + ".prca"), encoded.Value());

    parcel::pack::PackConfig packConfig;
    packConfig.project_root = ToUtf8(project);
    packConfig.cooked_root = ToUtf8(cooked);
    packConfig.output_root = ToUtf8(output);
    packConfig.package_name = "hbn_asset_pack";
    packConfig.package_version = "1.0.0";
    packConfig.target = "windows";
    packConfig.jobs = 1;
    parcel::pack::CollectorConfig collector;
    collector.name = "raw";
    collector.type = parcel::pack::CollectorType::Main;
    collector.path = "raw";
    collector.address_rule = parcel::pack::AddressRule::AssetPath;
    collector.bundle = "raw";
    packConfig.collectors.push_back(collector);
    const auto packResult = parcel::pack::RunPack(packConfig);
    REQUIRE(packResult);

    hbn::asset::AssetConfig config;
    config.packageName = packConfig.package_name;
    config.root = packResult.Value().output_directory;
    config.workerThreads = 1;
    config.frameBudgetMs = 2.0;
    hbn::asset::AssetService service;
    std::string error;
    REQUIRE(service.initialize(config, &error));

    const auto infos = service.assets();
    REQUIRE(infos.size() == 1);
    CHECK(infos.front().address == address);
    CHECK(infos.front().guid.valid());

    hbn::asset::AssetHandle handle = service.load(address);
    REQUIRE(handle.valid());
    for (int frame = 0; frame < 2000 && !service.ready(handle); ++frame) {
        service.update(1.0);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    REQUIRE(service.ready(handle));
    const auto data = service.bytes(handle);
    REQUIRE(data.size() == raw.data.size());
    CHECK(data[0] == std::byte{4});
    CHECK(data[3] == std::byte{1});

    service.release(handle);
    CHECK(service.handleCount() == 0);
    service.shutdown();
    CHECK(service.leaks());

    const std::filesystem::path packageRoot = packResult.Value().output_directory;
    const std::filesystem::path corruptRoot = root / "corrupt";
    std::filesystem::copy(packageRoot, corruptRoot, std::filesystem::copy_options::recursive);
    REQUIRE_FALSE(packResult.Value().report.bundles.empty());
    const auto& bundle = packResult.Value().report.bundles.front();
    std::vector<std::byte> corruptBytes(64, std::byte{0});
    WriteFile(corruptRoot / bundle.file_name, corruptBytes);

    hbn::asset::AssetConfig corruptConfig = config;
    corruptConfig.root = corruptRoot.string();
    hbn::asset::AssetService corruptService;
    REQUIRE(corruptService.initialize(corruptConfig, &error));
    hbn::asset::AssetHandle corruptHandle = corruptService.load(address);
    REQUIRE(corruptHandle.valid());
    for (int frame = 0;
         frame < 2000 && corruptService.state(corruptHandle) == hbn::asset::AssetState::Loading;
         ++frame) {
        corruptService.update(1.0);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(corruptService.state(corruptHandle) == hbn::asset::AssetState::Failed);
    corruptService.release(corruptHandle);
    corruptService.shutdown();
    CHECK(corruptService.leaks());
    std::filesystem::remove_all(root, fsError);
#endif
}

TEST_CASE("asset service loads a packaged scene through the scene loader") {
#if !defined(HBN_HAS_PARCEL)
    MESSAGE("Parcel runtime is unavailable");
#else
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_asset_scene_pack";
    std::filesystem::remove_all(root, fsError);
    const std::filesystem::path project = root / "project";
    const std::filesystem::path cooked = project / "cooked";
    const std::filesystem::path output = root / "build";
    std::filesystem::create_directories(cooked);

    parcel::assets::TypeRegistry registry;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(registry));
    parcel::assets::SceneAsset asset;
    asset.name = "sample-scene";
    parcel::scene::SceneEntityRecord rootRecord;
    rootRecord.id = parcel::scene::SceneEntityId{1};
    rootRecord.name = "PackagedRoot";
    rootRecord.transform.position = {1.0f, 2.0f, 3.0f};
    asset.scene.entities.push_back(rootRecord);

    const parcel::core::AssetGuid guid = GuidFrom("scene");
    const auto encoded = parcel::assets::EncodeAssetBytes(asset, registry);
    REQUIRE(encoded);
    const std::string address = "scenes/" + guid.ToHex() + ".prca";
    WriteFile(cooked / "scenes" / (guid.ToHex() + ".prca"), encoded.Value());

    parcel::pack::PackConfig packConfig;
    packConfig.project_root = ToUtf8(project);
    packConfig.cooked_root = ToUtf8(cooked);
    packConfig.output_root = ToUtf8(output);
    packConfig.package_name = "hbn_asset_scene_pack";
    packConfig.package_version = "1.0.0";
    packConfig.target = "windows";
    packConfig.jobs = 1;
    parcel::pack::CollectorConfig collector;
    collector.name = "scenes";
    collector.type = parcel::pack::CollectorType::Main;
    collector.path = "scenes";
    collector.address_rule = parcel::pack::AddressRule::AssetPath;
    collector.bundle = "scenes";
    packConfig.collectors.push_back(collector);
    const auto packResult = parcel::pack::RunPack(packConfig);
    REQUIRE(packResult);

    hbn::asset::AssetConfig config;
    config.packageName = packConfig.package_name;
    config.root = packResult.Value().output_directory;
    config.workerThreads = 1;
    config.frameBudgetMs = 2.0;
    hbn::asset::AssetService service;
    std::string error;
    REQUIRE(service.initialize(config, &error));

    hbn::asset::AssetHandle handle = service.load(address, hbn::asset::AssetKind::Scene);
    REQUIRE(handle.valid());
    for (int frame = 0; frame < 2000 && !service.ready(handle); ++frame) {
        service.update(1.0);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    REQUIRE(service.ready(handle));

    hbn::scene::SceneData document;
    REQUIRE(hbn::scene::SceneLoader::load(service, handle, document, &error));
    hbn::World world;
    hbn::scene::SceneLoader loader;
    hbn::scene::SceneLoadStats stats;
    REQUIRE(loader.instantiate(document, world, &error, &stats));
    CHECK(stats.entities == 1);
    const entt::entity rootEntity = world.lookup(hbn::PersistentId(1));
    REQUIRE(world.registry().valid(rootEntity));
    CHECK(world.registry().get<hbn::Name>(rootEntity).value == "PackagedRoot");

    service.release(handle);
    CHECK(service.handleCount() == 0);
    service.shutdown();
    CHECK(service.leaks());
    std::filesystem::remove_all(root, fsError);
#endif
}
TEST_CASE("render asset registry materializes a packaged scene") {
#if !defined(HBN_HAS_PARCEL) || !defined(HBN_HAS_HBG)
    MESSAGE("Parcel runtime or hbg renderer is unavailable");
#else
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_asset_render_pack";
    std::filesystem::remove_all(root, fsError);
    const std::filesystem::path project = root / "project";
    const std::filesystem::path cooked = project / "cooked";
    const std::filesystem::path output = root / "build";
    std::filesystem::create_directories(cooked);

    parcel::assets::TypeRegistry registry;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(registry));

    parcel::assets::TextureAsset texture;
    texture.format = parcel::assets::TextureFormat::RGBA8;
    texture.sRGB = true;
    texture.mip_count = 1;
    parcel::assets::TextureMip mip;
    mip.width = 2;
    mip.height = 2;
    mip.row_pitch = 8;
    mip.data.assign(16, std::byte{0x5a});
    texture.mips.push_back(std::move(mip));
    const parcel::core::AssetGuid textureGuid = GuidFrom("render-texture");
    const auto textureBytes = parcel::assets::EncodeAssetBytes(texture, registry);
    REQUIRE(textureBytes);
    WriteFile(cooked / "textures" / (textureGuid.ToHex() + ".prca"), textureBytes.Value());

    parcel::assets::MaterialAsset material;
    material.name = "render-material";
    material.base_color_texture.texture = textureGuid;
    material.base_color_factor = {1.0f, 0.5f, 0.25f, 1.0f};
    material.alpha_mode = parcel::assets::AlphaMode::Blend;
    const parcel::core::AssetGuid materialGuid = GuidFrom("render-material");
    const auto materialBytes = parcel::assets::EncodeAssetBytes(material, registry);
    REQUIRE(materialBytes);
    WriteFile(cooked / "materials" / (materialGuid.ToHex() + ".prca"), materialBytes.Value());

    parcel::assets::MeshAsset mesh;
    mesh.name = "render-mesh";
    mesh.vertices.resize(3);
    mesh.vertices[0].position = {0.0f, 0.0f, 0.0f};
    mesh.vertices[1].position = {1.0f, 0.0f, 0.0f};
    mesh.vertices[2].position = {0.0f, 1.0f, 0.0f};
    mesh.indices = {0, 1, 2};
    mesh.bounds = {.center = {0.5f, 0.5f, 0.0f}, .extents = {0.5f, 0.5f, 0.0f}};
    parcel::assets::SubMesh submesh;
    submesh.index_count = 3;
    submesh.material_index = 0;
    submesh.bounds = mesh.bounds;
    mesh.sub_meshes.push_back(submesh);
    mesh.has_normals = true;
    mesh.has_uv0 = true;
    mesh.skin_vertices.resize(3);
    mesh.skin_vertices[0].joints = {0, 1, 0, 0};
    mesh.skin_vertices[0].weights = {0.75f, 0.25f, 0.0f, 0.0f};
    mesh.skin_vertices[1].joints = {1, 0, 0, 0};
    mesh.skin_vertices[1].weights = {1.0f, 0.0f, 0.0f, 0.0f};
    parcel::assets::MorphTarget morph;
    morph.name = "bend";
    morph.position_deltas = {{0.1f, 0.0f, 0.0f}, {0.0f, 0.1f, 0.0f}, {0.0f, 0.0f, 0.1f}};
    morph.normal_deltas = {{0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 1.0f}};
    morph.tangent_deltas = {
        {1.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 1.0f}};
    morph.has_normals = true;
    morph.has_tangents = true;
    mesh.morph_targets.push_back(morph);
    mesh.morph_weights = {0.5f};
    const parcel::core::AssetGuid meshGuid = GuidFrom("render-mesh");
    const auto meshBytes = parcel::assets::EncodeAssetBytes(mesh, registry);
    REQUIRE(meshBytes);
    WriteFile(cooked / "meshes" / (meshGuid.ToHex() + ".prca"), meshBytes.Value());

    parcel::pack::PackConfig packConfig;
    packConfig.project_root = ToUtf8(project);
    packConfig.cooked_root = ToUtf8(cooked);
    packConfig.output_root = ToUtf8(output);
    packConfig.package_name = "hbn_asset_render_pack";
    packConfig.package_version = "1.0.0";
    packConfig.target = "windows";
    packConfig.jobs = 1;
    for (const auto& [name, type, path] :
         std::array<std::tuple<const char*, parcel::pack::CollectorType, const char*>, 3>{
             std::tuple{"materials", parcel::pack::CollectorType::Main, "materials"},
             std::tuple{"meshes", parcel::pack::CollectorType::Main, "meshes"},
             std::tuple{"textures", parcel::pack::CollectorType::Main, "textures"}}) {
        parcel::pack::CollectorConfig collector;
        collector.name = name;
        collector.type = type;
        collector.path = path;
        collector.address_rule = parcel::pack::AddressRule::AssetPath;
        collector.bundle = name;
        packConfig.collectors.push_back(std::move(collector));
    }
    const auto packResult = parcel::pack::RunPack(packConfig);
    REQUIRE(packResult);

    hbn::asset::AssetConfig config;
    config.packageName = packConfig.package_name;
    config.root = packResult.Value().output_directory;
    config.workerThreads = 1;
    config.frameBudgetMs = 2.0;
    hbn::asset::AssetService service;
    std::string error;
    REQUIRE(service.initialize(config, &error));

    const auto waitFor = [&](hbn::asset::AssetHandle handle) {
        for (int frame = 0; frame < 2000 && !service.ready(handle); ++frame) {
            service.update(1.0);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return service.ready(handle);
    };
    const auto addressFor = [&](const parcel::core::AssetGuid& guid) {
        const std::string hex = guid.ToHex();
        for (const hbn::asset::AssetInfo& info : service.assets()) {
            if (info.guid.toHex() == hex) {
                return info.address;
            }
        }
        return std::string{};
    };
    const std::string textureAddress = addressFor(textureGuid);
    const std::string materialAddress = addressFor(materialGuid);
    const std::string meshAddress = addressFor(meshGuid);
    REQUIRE_FALSE(textureAddress.empty());
    REQUIRE_FALSE(materialAddress.empty());
    REQUIRE_FALSE(meshAddress.empty());
    const auto textureInfo = service.findByGuid(hbn::asset::AssetGuid{textureGuid.bytes});
    REQUIRE(textureInfo);
    CHECK(textureInfo->address == textureAddress);
    const hbn::asset::AssetHandle textureHandle =
        service.load(textureAddress, hbn::asset::AssetKind::Texture);
    const hbn::asset::AssetHandle materialHandle =
        service.load(materialAddress, hbn::asset::AssetKind::Material);
    const hbn::asset::AssetHandle meshHandle =
        service.load(meshAddress, hbn::asset::AssetKind::Mesh);
    REQUIRE(textureHandle.valid());
    REQUIRE(materialHandle.valid());
    REQUIRE(meshHandle.valid());
    REQUIRE(waitFor(textureHandle));
    REQUIRE(waitFor(materialHandle));
    REQUIRE(waitFor(meshHandle));

    hbn::asset::RenderAssetRegistry renderAssets;
    REQUIRE(renderAssets.addTexture(service, textureHandle, &error));
    REQUIRE(renderAssets.addMaterial(service, materialHandle, &error));
    const std::array<hbn::asset::AssetGuid, 1> meshMaterials{materialHandle.guid};
    REQUIRE(renderAssets.addMesh(service, meshHandle, meshMaterials, &error));
    CHECK(renderAssets.imageCount() == 1);
    CHECK(renderAssets.materialCount() == 1);
    CHECK(renderAssets.meshCount() == 1);
    CHECK(renderAssets.imageId(textureHandle.guid) != 0);
    CHECK(renderAssets.materialId(materialHandle.guid) != 0);
    CHECK(renderAssets.meshId(meshHandle.guid) != 0);

    auto* scene = renderAssets.scene();
    REQUIRE(scene != nullptr);
    REQUIRE(scene->images.size() == 1);
    CHECK(scene->images[0].width == 2);
    CHECK(scene->images[0].height == 2);
    CHECK(scene->images[0].pixels.size() == 16);
    REQUIRE(scene->materials.size() == 1);
    CHECK(scene->materials[0].baseColorTexture.imageIndex == 0);
    CHECK(scene->materials[0].alphaMode == hbg::asset::AlphaMode::Blend);
    CHECK(scene->materials[0].baseColorFactor.y == doctest::Approx(0.5f));
    REQUIRE(scene->meshes.size() == 1);
    const hbg::asset::Mesh& renderMesh = scene->meshes[0];
    CHECK(renderMesh.vertices.size() == 3);
    CHECK(renderMesh.indices.size() == 3);
    REQUIRE(renderMesh.submeshes.size() == 1);
    CHECK(renderMesh.submeshes[0].materialIndex == 0);
    CHECK(renderMesh.hasNormals);
    CHECK(renderMesh.hasUv0);
    CHECK(renderMesh.hasSkin);
    REQUIRE(renderMesh.skinInfluenceRanges.size() == 3);
    REQUIRE(renderMesh.boneWeights.size() == 3);
    CHECK(renderMesh.boneWeights[0].weights.x == doctest::Approx(0.75f));
    CHECK(renderMesh.boneWeights[0].weights.y == doctest::Approx(0.25f));
    CHECK(renderMesh.skinInfluences.size() == 4);
    CHECK(renderMesh.skinInfluenceRanges[0].count == 2);
    CHECK(renderMesh.skinInfluenceRanges[2].count == 1);
    REQUIRE(renderMesh.morphTargets.size() == 1);
    CHECK(renderMesh.morphWeights.size() == 1);
    CHECK(renderMesh.morphTargets[0].positionDeltas.size() == 3);

    REQUIRE(renderAssets.ensurePlaceholders(&error));
    CHECK(renderAssets.imageCount() == 2);
    CHECK(renderAssets.materialCount() == 2);
    CHECK(renderAssets.meshCount() == 2);
    REQUIRE(scene->materials.size() == 2);
    CHECK(scene->materials[1].baseColorTexture.imageIndex == 1);
    REQUIRE(scene->meshes.size() == 2);
    CHECK(scene->meshes[1].submeshes[0].materialIndex == 1);

    renderAssets.clear();
    CHECK(renderAssets.imageCount() == 0);
    CHECK(renderAssets.materialCount() == 0);
    CHECK(renderAssets.meshCount() == 0);
    CHECK(renderAssets.meshId(meshHandle.guid) == 0);

    service.release(textureHandle);
    REQUIRE(renderAssets.addMaterialAsync(service, materialHandle, 0, &error));
    CHECK(renderAssets.pendingCount() == 1);
    double maxMainThreadMs = 0.0;
    for (int attempt = 0; attempt < 2000 && renderAssets.pendingCount() != 0; ++attempt) {
        const auto frameStart = std::chrono::steady_clock::now();
        service.update(1.0);
        REQUIRE(renderAssets.update(&error));
        const double elapsedMs =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - frameStart)
                .count();
        if (elapsedMs > maxMainThreadMs) {
            maxMainThreadMs = elapsedMs;
        }
        if (renderAssets.pendingCount() != 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    INFO("max main-thread asset update: " << maxMainThreadMs << " ms");
    CHECK(maxMainThreadMs < 2.0);
    REQUIRE(renderAssets.pendingCount() == 0);
    CHECK(renderAssets.imageCount() == 1);
    CHECK(renderAssets.materialCount() == 1);
    CHECK(renderAssets.imageId(textureHandle.guid) != 0);
    CHECK(renderAssets.materialId(materialHandle.guid) != 0);
    REQUIRE(renderAssets.addMesh(service, meshHandle, meshMaterials, &error));
    CHECK(renderAssets.meshCount() == 1);
    CHECK(scene->materials.size() == 1);
    CHECK(scene->materials[0].baseColorTexture.imageIndex == 0);

    service.release(materialHandle);
    service.release(meshHandle);
    service.shutdown();
    CHECK(service.leaks());
    std::filesystem::remove_all(root, fsError);
#endif
}
