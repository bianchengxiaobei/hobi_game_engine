#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <hbn/asset/asset.hpp>
#include <hbn/asset/render_assets.hpp>
#include <hbn/asset/texture_residency.hpp>
#include <hbn/render/world_transform.hpp>
#include <hbn/scene/camera_pipeline.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_resolve.hpp>
#include <hbn/scene/sprite_resolve.hpp>
#include <hbn/timeline/prefab_asset_source.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_ASSET_TEST_AUDIO)
#include <hbn/audio/audio.hpp>
#endif

#if defined(HBN_ASSET_TEST_VIDEO)
#include <hbn/video/video.hpp>
#endif

#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <thread>
#include <tuple>
#include <type_traits>
#include <vector>

#if defined(HBN_HAS_PARCEL)
#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/ies_profile_asset.hpp>
#include <parcel/assets/material_asset.hpp>
#include <parcel/assets/mesh_asset.hpp>
#include <parcel/assets/raw_file_asset.hpp>
#include <parcel/assets/scene_asset.hpp>
#include <parcel/assets/serializers.hpp>
#include <parcel/assets/settings_assets.hpp>
#include <parcel/assets/sprite_asset.hpp>
#include <parcel/assets/texture_asset.hpp>
#include <parcel/core/hash.hpp>
#include <parcel/pack/pack.hpp>
#include <parcel/scene/component_codec.hpp>
#include <parcel/serialize/manifest.hpp>
#endif

#if defined(HBN_HAS_HBG)
#include <asset/material.h>
#include <hbn/camera/camera.hpp>
#include <hbn/components/render.hpp>
#include <hbn/scene/render_sync.hpp>
#include <render/scene/render_scene.h>
#elif defined(HBN_HAS_HDRP)
#include <hbn/render/transform.hpp>
#include <hbn/render/world_transform.hpp>
#include <hbn/world/skin.hpp>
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

std::vector<std::byte> ReadFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    REQUIRE(file);
    const std::streamoff size = file.tellg();
    REQUIRE(size >= 0);
    file.seekg(0, std::ios::beg);
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    if (!bytes.empty()) {
        file.read(reinterpret_cast<char*>(bytes.data()), size);
        REQUIRE(file);
    }
    return bytes;
}

#if defined(HBN_ASSET_TEST_AUDIO)
std::vector<std::byte> MakeAssetWav(const std::uint32_t sampleRate = 8000) {
    constexpr std::uint16_t kSamples = 16;
    std::vector<std::byte> bytes;
    const auto push16 = [&bytes](const std::uint16_t value) {
        bytes.push_back(static_cast<std::byte>(value & 0xffU));
        bytes.push_back(static_cast<std::byte>((value >> 8U) & 0xffU));
    };
    const auto push32 = [&bytes](const std::uint32_t value) {
        bytes.push_back(static_cast<std::byte>(value & 0xffU));
        bytes.push_back(static_cast<std::byte>((value >> 8U) & 0xffU));
        bytes.push_back(static_cast<std::byte>((value >> 16U) & 0xffU));
        bytes.push_back(static_cast<std::byte>((value >> 24U) & 0xffU));
    };
    const auto pushText = [&bytes](const char* text) {
        for (const char* cursor = text; *cursor != '\0'; ++cursor) {
            bytes.push_back(static_cast<std::byte>(*cursor));
        }
    };

    const std::uint32_t dataSize = kSamples * 2U;
    pushText("RIFF");
    push32(36U + dataSize);
    pushText("WAVE");
    pushText("fmt ");
    push32(16);
    push16(1);
    push16(1);
    push32(sampleRate);
    push32(sampleRate * 2U);
    push16(2);
    push16(16);
    pushText("data");
    push32(dataSize);
    for (std::uint16_t index = 0; index < kSamples; ++index) {
        push16(static_cast<std::uint16_t>((index % 2U) == 0 ? 4096 : -4096));
    }
    return bytes;
}
#endif

} // namespace
#endif

TEST_CASE("render asset registry reports unavailable without hbg") {
    hbn::asset::AssetService service;
    hbn::asset::RenderAssetRegistry registry;
    if (registry.scene() != nullptr) {
        MESSAGE("hbg renderer is available");
        return;
    }
    std::string error;
    CHECK(registry.meshCount() == 0);
    CHECK_FALSE(registry.addMesh(service, {}));
    CHECK_FALSE(registry.addTexture(service, {}));
    CHECK_FALSE(registry.addMaterial(service, {}));
    CHECK_FALSE(registry.ensurePlaceholders(&error));
    CHECK_FALSE(error.empty());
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

    auto range = service.openRaw(address, &error);
    REQUIRE(range);
    CHECK(range->size() == raw.data.size());
    std::array<std::byte, 2> middle{};
    REQUIRE(range->read(1, std::span<std::byte>(middle.data(), middle.size()), &error));
    CHECK(middle[0] == std::byte{3});
    CHECK(middle[1] == std::byte{2});
    std::array<std::byte, 1> outOfBounds{};
    CHECK_FALSE(
        range->read(4, std::span<std::byte>(outOfBounds.data(), outOfBounds.size()), &error));
    error.clear();
    range.reset();

    hbn::asset::AssetHandle handle = service.load(address);
    REQUIRE(handle.valid());
    for (int frame = 0; frame < 2000 && !service.ready(handle); ++frame) {
        service.update(1.0);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    REQUIRE(service.ready(handle));
    const hbn::asset::AssetUpdateStats updateStats = service.updateStats();
    CHECK(updateStats.updateCount > 0);
    CHECK(updateStats.lastUpdateMs >= 0.0);
    CHECK(updateStats.maxUpdateMs >= updateStats.lastUpdateMs);
    const auto data = service.bytes(handle);
    REQUIRE(data.size() == raw.data.size());
    CHECK(data[0] == std::byte{4});
    CHECK(data[3] == std::byte{1});

    service.release(handle);
    CHECK(service.handleCount() == 0);

    for (int cycle = 0; cycle < 1000; ++cycle) {
        INFO("reload cycle " << cycle);
        const hbn::asset::AssetHandle cycleHandle = service.load(address);
        REQUIRE(cycleHandle.valid());
        for (int frame = 0; frame < 500 && !service.ready(cycleHandle); ++frame) {
            service.update(1.0);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        if (!service.ready(cycleHandle)) {
            MESSAGE("cycle state=" << static_cast<int>(service.state(cycleHandle))
                                   << " leaks=" << service.leaks());
        }
        REQUIRE(service.ready(cycleHandle));
        CHECK(service.bytes(cycleHandle).size() == raw.data.size());
        service.release(cycleHandle);
        if ((cycle % 100) == 99) {
            CHECK(service.handleCount() == 0);
            CHECK(service.leaks());
        }
    }
    CHECK(service.handleCount() == 0);
    CHECK(service.leaks());
    error.clear();
    CHECK(service.reloadManifest(&error));
    CHECK(error.empty());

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

TEST_CASE("asset service editor simulate reloads added guid") {
#if !defined(HBN_HAS_PARCEL)
    MESSAGE("Parcel runtime is unavailable");
#else
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_asset_test_simulate";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root);

    parcel::assets::TypeRegistry registry;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(registry));

    parcel::assets::RawFileAsset first;
    first.name = "first";
    first.data = {std::byte{1}, std::byte{2}};
    const parcel::core::AssetGuid firstGuid = GuidFrom("simulate-first");
    const auto firstBytes = parcel::assets::EncodeAssetBytes(first, registry);
    REQUIRE(firstBytes);
    const std::string firstAddress = "raw/" + firstGuid.ToHex() + ".prca";
    WriteFile(root / (firstGuid.ToHex() + ".prca"), firstBytes.Value());

    parcel::serialize::ManifestDesc manifest;
    manifest.package_name = "hbn_editor_simulate";
    manifest.package_version = "1.0.0";
    auto makeAssetDesc = [](const parcel::core::AssetGuid& guid, const std::string& address) {
        parcel::serialize::ManifestAssetDesc desc;
        desc.asset_guid = guid;
        desc.address = address;
        desc.asset_path = address;
        desc.type_name = "RawFileAsset";
        desc.bundle_id = 0;
        desc.local_object_id = 0;
        return desc;
    };
    parcel::serialize::ManifestBundleDesc bundle;
    bundle.bundle_guid = GuidFrom("simulate-bundle");
    bundle.bundle_name = "main";
    bundle.file_name = "simulate.bundle";
    bundle.file_sha256 = parcel::core::Sha256("simulate-bundle");
    manifest.bundles.push_back(bundle);
    manifest.assets.push_back(makeAssetDesc(firstGuid, firstAddress));
    auto written =
        parcel::serialize::WriteManifestFile((root / "manifest.bytes").string(), manifest);
    if (!written) {
        MESSAGE("manifest write failed: " << written.GetError().ToString());
    }
    REQUIRE(written);

    hbn::asset::AssetConfig config;
    config.packageName = manifest.package_name;
    config.playMode = hbn::asset::AssetPlayMode::EditorSimulate;
    config.simulateRoot = root.string();
    config.simulateManifest = (root / "manifest.bytes").string();
    config.workerThreads = 1;
    hbn::asset::AssetService service;
    std::string error;
    REQUIRE(service.initialize(config, &error));
    CHECK(service.playMode() == hbn::asset::AssetPlayMode::EditorSimulate);

    hbn::asset::AssetHandle firstHandle = service.load(firstAddress);
    REQUIRE(firstHandle.valid());
    for (int frame = 0; frame < 2000 && !service.ready(firstHandle); ++frame) {
        service.update(1.0);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    REQUIRE(service.ready(firstHandle));
    REQUIRE(service.bytes(firstHandle).size() == first.data.size());
    CHECK(service.bytes(firstHandle)[0] == std::byte{1});
    service.release(firstHandle);

    parcel::assets::RawFileAsset second;
    second.name = "second";
    second.data = {std::byte{3}, std::byte{4}, std::byte{5}};
    const parcel::core::AssetGuid secondGuid = GuidFrom("simulate-second");
    const auto secondBytes = parcel::assets::EncodeAssetBytes(second, registry);
    REQUIRE(secondBytes);
    const std::string secondAddress = "raw/" + secondGuid.ToHex() + ".prca";
    WriteFile(root / (secondGuid.ToHex() + ".prca"), secondBytes.Value());
    manifest.assets.push_back(makeAssetDesc(secondGuid, secondAddress));
    REQUIRE(parcel::serialize::WriteManifestFile((root / "manifest.bytes").string(), manifest));

    error.clear();
    REQUIRE(service.reloadManifest(&error));
    CHECK(service.find(secondAddress).has_value());
    hbn::asset::AssetHandle secondHandle = service.load(secondAddress);
    REQUIRE(secondHandle.valid());
    for (int frame = 0; frame < 2000 && !service.ready(secondHandle); ++frame) {
        service.update(1.0);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    REQUIRE(service.ready(secondHandle));
    REQUIRE(service.bytes(secondHandle).size() == second.data.size());
    CHECK(service.bytes(secondHandle)[0] == std::byte{3});
    service.release(secondHandle);

    service.shutdown();
    CHECK(service.leaks());
    std::filesystem::remove_all(root, fsError);
#endif
}

TEST_CASE("render asset registry reloads texture material and sprite") {
#if !defined(HBN_HAS_PARCEL) || !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    MESSAGE("Parcel runtime or hbg renderer is unavailable");
#else
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_asset_registry_reload";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root);

    parcel::assets::TypeRegistry registry;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(registry));

    const parcel::core::AssetGuid textureGuid = GuidFrom("reload-texture");
    const std::string textureAddress = "textures/" + textureGuid.ToHex() + ".prca";
    parcel::assets::TextureAsset texture;
    texture.format = parcel::assets::TextureFormat::RGBA8;
    texture.sRGB = true;
    texture.mip_count = 1;
    parcel::assets::TextureMip textureMip;
    textureMip.width = 2;
    textureMip.height = 2;
    textureMip.row_pitch = 8;
    textureMip.data.assign(16, std::byte{0x10});
    texture.mips.push_back(std::move(textureMip));
    const auto textureBytes = parcel::assets::EncodeAssetBytes(texture, registry);
    REQUIRE(textureBytes);
    WriteFile(root / textureAddress, textureBytes.Value());

    const parcel::core::AssetGuid materialGuid = GuidFrom("reload-material");
    const std::string materialAddress = "materials/" + materialGuid.ToHex() + ".prca";
    parcel::assets::MaterialAsset material;
    material.name = "reload-material-v1";
    material.base_color_texture.texture = textureGuid;
    material.base_color_factor = {1.0f, 0.5f, 0.25f, 1.0f};
    const auto materialBytes = parcel::assets::EncodeAssetBytes(material, registry);
    REQUIRE(materialBytes);
    WriteFile(root / materialAddress, materialBytes.Value());

    const parcel::core::AssetGuid spriteGuid = GuidFrom("reload-sprite");
    const std::string spriteAddress = "sprites/" + spriteGuid.ToHex() + ".prca";
    parcel::assets::SpriteAsset sprite;
    sprite.name = "reload-sprite-v1";
    sprite.texture = textureGuid;
    sprite.rect = {0.0f, 0.0f, 2.0f, 2.0f};
    sprite.pivot = {0.25f, 0.75f};
    const auto spriteBytes = parcel::assets::EncodeAssetBytes(sprite, registry);
    REQUIRE(spriteBytes);
    WriteFile(root / spriteAddress, spriteBytes.Value());

    parcel::serialize::ManifestDesc manifest;
    manifest.package_name = "hbn_registry_reload";
    manifest.package_version = "1.0.0";
    const auto addAsset = [&](const parcel::core::AssetGuid& guid, const std::string& address,
                              const char* type) {
        parcel::serialize::ManifestAssetDesc desc;
        desc.asset_guid = guid;
        desc.address = address;
        desc.asset_path = address;
        desc.type_name = type;
        desc.bundle_id = 0;
        desc.local_object_id = 0;
        manifest.assets.push_back(std::move(desc));
    };
    addAsset(textureGuid, textureAddress, "TextureAsset");
    addAsset(materialGuid, materialAddress, "MaterialAsset");
    addAsset(spriteGuid, spriteAddress, "SpriteAsset");
    parcel::serialize::ManifestBundleDesc bundle;
    bundle.bundle_guid = GuidFrom("reload-bundle");
    bundle.bundle_name = "main";
    bundle.file_name = "reload.bundle";
    bundle.file_sha256 = parcel::core::Sha256("reload-bundle");
    manifest.bundles.push_back(bundle);
    REQUIRE(parcel::serialize::WriteManifestFile((root / "manifest.bytes").string(), manifest));

    hbn::asset::AssetConfig config;
    config.packageName = manifest.package_name;
    config.playMode = hbn::asset::AssetPlayMode::EditorSimulate;
    config.simulateRoot = root.string();
    config.simulateManifest = (root / "manifest.bytes").string();
    config.workerThreads = 1;
    hbn::asset::AssetService service;
    std::string error;
    REQUIRE(service.initialize(config, &error));

    const auto waitFor = [&](const hbn::asset::AssetHandle handle) {
        for (int frame = 0; frame < 2000 && !service.ready(handle); ++frame) {
            service.update(1.0);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return service.ready(handle);
    };

    hbn::asset::AssetHandle textureHandle =
        service.load(textureAddress, hbn::asset::AssetKind::Texture);
    hbn::asset::AssetHandle materialHandle =
        service.load(materialAddress, hbn::asset::AssetKind::Material);
    hbn::asset::AssetHandle spriteHandle =
        service.load(spriteAddress, hbn::asset::AssetKind::Sprite);
    REQUIRE(textureHandle.valid());
    REQUIRE(materialHandle.valid());
    REQUIRE(spriteHandle.valid());
    REQUIRE(waitFor(textureHandle));
    REQUIRE(waitFor(materialHandle));
    REQUIRE(waitFor(spriteHandle));

    hbn::asset::RenderAssetRegistry renderAssets;
    REQUIRE(renderAssets.addTexture(service, textureHandle, &error));
    REQUIRE(renderAssets.addMaterial(service, materialHandle, &error));
    REQUIRE(renderAssets.addSpriteAsync(service, spriteHandle, 0, &error));
    const auto* scene = renderAssets.scene();
    REQUIRE(scene != nullptr);
    const auto initialTextureIndex = renderAssets.imageIndex(textureHandle.guid);
    const auto initialMaterialIndex = renderAssets.materialIndex(materialHandle.guid);
    REQUIRE(initialTextureIndex);
    REQUIRE(initialMaterialIndex);
    const std::uint64_t initialImageId = renderAssets.imageId(textureHandle.guid);
    const std::uint64_t initialMaterialId = renderAssets.materialId(materialHandle.guid);
    const std::uint64_t initialImageRevision = scene->imageRevisions[*initialTextureIndex];
    const std::uint64_t initialRevision = renderAssets.revision();
    REQUIRE(renderAssets.sprite(spriteHandle.guid) != nullptr);
    CHECK(renderAssets.sprite(spriteHandle.guid)->pivot == (hbn::Vec2{0.25f, 0.75f}));
    service.release(textureHandle);
    service.release(materialHandle);
    service.release(spriteHandle);

    texture.mips.front().width = 4;
    texture.mips.front().height = 4;
    texture.mips.front().row_pitch = 16;
    texture.mips.front().data.assign(64, std::byte{0x20});
    const auto textureBytes2 = parcel::assets::EncodeAssetBytes(texture, registry);
    REQUIRE(textureBytes2);
    WriteFile(root / textureAddress, textureBytes2.Value());

    material.name = "reload-material-v2";
    material.base_color_factor = {0.1f, 0.2f, 0.3f, 0.4f};
    const auto materialBytes2 = parcel::assets::EncodeAssetBytes(material, registry);
    REQUIRE(materialBytes2);
    WriteFile(root / materialAddress, materialBytes2.Value());

    sprite.name = "reload-sprite-v2";
    sprite.rect = {0.0f, 0.0f, 4.0f, 4.0f};
    sprite.pivot = {0.75f, 0.25f};
    const auto spriteBytes2 = parcel::assets::EncodeAssetBytes(sprite, registry);
    REQUIRE(spriteBytes2);
    WriteFile(root / spriteAddress, spriteBytes2.Value());

    error.clear();
    REQUIRE(service.reloadManifest(&error));
    textureHandle = service.load(textureAddress, hbn::asset::AssetKind::Texture);
    materialHandle = service.load(materialAddress, hbn::asset::AssetKind::Material);
    spriteHandle = service.load(spriteAddress, hbn::asset::AssetKind::Sprite);
    REQUIRE(textureHandle.valid());
    REQUIRE(materialHandle.valid());
    REQUIRE(spriteHandle.valid());
    REQUIRE(waitFor(textureHandle));
    REQUIRE(waitFor(materialHandle));
    REQUIRE(waitFor(spriteHandle));

    REQUIRE(renderAssets.reloadTexture(service, textureHandle, &error));
    REQUIRE(renderAssets.reloadMaterial(service, materialHandle, &error));
    REQUIRE(renderAssets.reloadSprite(service, spriteHandle, &error));

    CHECK(renderAssets.imageIndex(textureHandle.guid) == initialTextureIndex);
    CHECK(renderAssets.materialIndex(materialHandle.guid) == initialMaterialIndex);
    CHECK(renderAssets.imageId(textureHandle.guid) == initialImageId);
    CHECK(renderAssets.materialId(materialHandle.guid) == initialMaterialId);
    CHECK(renderAssets.imageCount() == 1);
    CHECK(renderAssets.materialCount() == 1);
    CHECK(scene->images[*initialTextureIndex].width == 4);
    CHECK(scene->images[*initialTextureIndex].height == 4);
    CHECK(scene->images[*initialTextureIndex].pixels[0] == 0x20);
    CHECK(scene->imageRevisions[*initialTextureIndex] > initialImageRevision);
    REQUIRE(scene->materials.size() == 1);
    CHECK(scene->materials[*initialMaterialIndex].name == "reload-material-v2");
    CHECK(scene->materials[*initialMaterialIndex].baseColorFactor.x == doctest::Approx(0.1f));
    CHECK(scene->materials[*initialMaterialIndex].baseColorFactor.y == doctest::Approx(0.2f));
    CHECK(scene->materials[*initialMaterialIndex].baseColorTexture.imageIndex ==
          static_cast<int>(*initialTextureIndex));
    const hbn::asset::SpriteView* reloadedSprite = renderAssets.sprite(spriteHandle.guid);
    REQUIRE(reloadedSprite != nullptr);
    CHECK(reloadedSprite->texture == textureHandle.guid);
    CHECK(reloadedSprite->textureWidth == 4);
    CHECK(reloadedSprite->textureHeight == 4);
    CHECK(reloadedSprite->rect == (hbn::Vec4{0.0f, 0.0f, 4.0f, 4.0f}));
    CHECK(reloadedSprite->pivot == (hbn::Vec2{0.75f, 0.25f}));
    CHECK(renderAssets.revision() > initialRevision);

    const std::string materialName = scene->materials[*initialMaterialIndex].name;
    error.clear();
    CHECK_FALSE(renderAssets.reloadMaterial(service, textureHandle, &error));
    CHECK_FALSE(error.empty());
    CHECK(scene->materials[*initialMaterialIndex].name == materialName);

    service.release(textureHandle);
    service.release(materialHandle);
    service.release(spriteHandle);
    service.shutdown();
    CHECK(service.leaks());
    std::filesystem::remove_all(root, fsError);
#endif
}

TEST_CASE("asset service packages raw webm and vtt files") {
#if !defined(HBN_HAS_PARCEL)
    MESSAGE("Parcel runtime is unavailable");
#else
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_asset_video_pack";
    std::filesystem::remove_all(root, fsError);
    const std::filesystem::path project = root / "project";
    const std::filesystem::path cooked = project / "cooked";
    const std::filesystem::path output = root / "build";
    std::filesystem::create_directories(cooked);

    parcel::assets::TypeRegistry registry;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(registry));
    const auto writeRaw = [&](std::string_view name, const parcel::core::AssetGuid& guid,
                              std::span<const std::byte> bytes) {
        parcel::assets::RawFileAsset raw;
        raw.name = std::string(name);
        raw.data.assign(bytes.begin(), bytes.end());
        const auto encoded = parcel::assets::EncodeAssetBytes(raw, registry);
        REQUIRE(encoded);
        WriteFile(cooked / "video" / (guid.ToHex() + ".prca"), encoded.Value());
        return true;
    };
    const std::array<std::byte, 4> webm{std::byte{0x1a}, std::byte{0x45}, std::byte{0xdf},
                                        std::byte{0xa3}};
    const std::array<std::byte, 6> vtt{std::byte{0x57}, std::byte{0x45}, std::byte{0x42},
                                       std::byte{0x56}, std::byte{0x54}, std::byte{0x54}};
    const parcel::core::AssetGuid webmGuid = GuidFrom("intro-video");
    const parcel::core::AssetGuid vttGuid = GuidFrom("intro-subtitle");
    REQUIRE(writeRaw("intro-video", webmGuid, webm));
    REQUIRE(writeRaw("intro-subtitle", vttGuid, vtt));

    parcel::pack::PackConfig packConfig;
    packConfig.project_root = ToUtf8(project);
    packConfig.cooked_root = ToUtf8(cooked);
    packConfig.output_root = ToUtf8(output);
    packConfig.package_name = "hbn_asset_video_pack";
    packConfig.package_version = "1.0.0";
    packConfig.target = "windows";
    packConfig.jobs = 1;
    const auto addVideoCollector = [&](std::string name, const parcel::core::AssetGuid& guid,
                                       std::string address) {
        parcel::pack::CollectorConfig collector;
        collector.name = std::move(name);
        collector.type = parcel::pack::CollectorType::Main;
        collector.path = "video";
        collector.files = {guid.ToHex() + ".prca"};
        collector.address_rule = parcel::pack::AddressRule::Address;
        collector.address = std::move(address);
        collector.bundle = collector.name;
        packConfig.collectors.push_back(std::move(collector));
    };
    addVideoCollector("video-webm", webmGuid, "video/intro.webm");
    addVideoCollector("video-vtt", vttGuid, "video/intro.vtt");
    const auto packResult = parcel::pack::RunPack(packConfig);
    std::string packError;
    if (!packResult) {
        packError = packResult.GetError().ToString();
    }
    REQUIRE_MESSAGE(packResult, packError);

    hbn::asset::AssetConfig config;
    config.packageName = packConfig.package_name;
    config.root = packResult.Value().output_directory;
    config.workerThreads = 1;
    config.frameBudgetMs = 2.0;
    hbn::asset::AssetService service;
    std::string error;
    REQUIRE(service.initialize(config, &error));

    bool foundWebm = false;
    bool foundVtt = false;
    for (const hbn::asset::AssetInfo& info : service.assets()) {
        foundWebm = foundWebm || info.address == "video/intro.webm";
        foundVtt = foundVtt || info.address == "video/intro.vtt";
    }
    CHECK(foundWebm);
    CHECK(foundVtt);

    auto video = service.openRaw("video/intro.webm", &error);
    REQUIRE(video);
    CHECK(video->size() == webm.size());
    std::array<std::byte, 4> videoBytes{};
    REQUIRE(video->read(0, std::span<std::byte>(videoBytes), &error));
    CHECK(videoBytes == webm);

    auto subtitle = service.openRaw("video/intro.vtt", &error);
    REQUIRE(subtitle);
    CHECK(subtitle->size() == vtt.size());
    std::array<std::byte, 6> subtitleBytes{};
    REQUIRE(subtitle->read(0, std::span<std::byte>(subtitleBytes), &error));
    CHECK(subtitleBytes == vtt);

    subtitle.reset();
    video.reset();
    service.shutdown();
    std::filesystem::remove_all(root, fsError);
#endif
}

TEST_CASE("video system plays a packaged raw webm through asset service") {
#if !defined(HBN_HAS_PARCEL) || !defined(HBN_ASSET_TEST_VIDEO)
    MESSAGE("Parcel asset runtime or video is unavailable");
#else
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_asset_video_pack";
    std::filesystem::remove_all(root, fsError);
    const std::filesystem::path project = root / "project";
    const std::filesystem::path cooked = project / "cooked";
    const std::filesystem::path output = root / "build";
    std::filesystem::create_directories(cooked);

    const std::vector<std::byte> webm =
        ReadFile(std::filesystem::path(HBN_VIDEO_FIXTURE_DIR) / "vp90-2-02-size-64x64.webm");
    REQUIRE_FALSE(webm.empty());
    const std::string vttText = "WEBVTT\n\n00:00:00.000 --> 00:01:00.000\npackaged subtitle\n";

    parcel::assets::TypeRegistry registry;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(registry));
    const auto writeRaw = [&](std::string_view name, const parcel::core::AssetGuid& guid,
                              std::span<const std::byte> bytes) {
        parcel::assets::RawFileAsset raw;
        raw.name = std::string(name);
        raw.data.assign(bytes.begin(), bytes.end());
        const auto encoded = parcel::assets::EncodeAssetBytes(raw, registry);
        REQUIRE(encoded);
        WriteFile(cooked / "video" / (guid.ToHex() + ".prca"), encoded.Value());
    };
    const parcel::core::AssetGuid videoGuid = GuidFrom("video-clip");
    const parcel::core::AssetGuid subtitleGuid = GuidFrom("video-clip-subtitle");
    writeRaw("clip", videoGuid, webm);
    writeRaw("clip-subtitle", subtitleGuid,
             std::as_bytes(std::span<const char>(vttText.data(), vttText.size())));

    parcel::pack::PackConfig packConfig;
    packConfig.project_root = ToUtf8(project);
    packConfig.cooked_root = ToUtf8(cooked);
    packConfig.output_root = ToUtf8(output);
    packConfig.package_name = "hbn_asset_video_playback";
    packConfig.package_version = "1.0.0";
    packConfig.target = "windows";
    packConfig.jobs = 1;
    const auto addCollector = [&packConfig](std::string name, const parcel::core::AssetGuid& guid,
                                            std::string address) {
        parcel::pack::CollectorConfig collector;
        collector.name = std::move(name);
        collector.type = parcel::pack::CollectorType::Main;
        collector.path = "video";
        collector.files = {guid.ToHex() + ".prca"};
        collector.address_rule = parcel::pack::AddressRule::Address;
        collector.address = std::move(address);
        collector.bundle = collector.name;
        packConfig.collectors.push_back(std::move(collector));
    };
    addCollector("video-clip", videoGuid, "video/clip.webm");
    addCollector("video-clip-subtitle", subtitleGuid, "video/clip.vtt");
    const auto packResult = parcel::pack::RunPack(packConfig);
    std::string packError;
    if (!packResult) {
        packError = packResult.GetError().ToString();
    }
    REQUIRE_MESSAGE(packResult, packError);

    hbn::asset::AssetConfig config;
    config.packageName = packConfig.package_name;
    config.root = packResult.Value().output_directory;
    config.workerThreads = 1;
    config.frameBudgetMs = 2.0;
    hbn::asset::AssetService service;
    std::string error;
    REQUIRE(service.initialize(config, &error));

    hbn::World world;
    const hbn::PersistentId id(77);
    world.commands().createWithId(id, {}, [&world](const entt::entity entity) {
        hbn::VideoPlayer player;
        player.assetPath = "video/clip.webm";
        player.subtitlePath = "video/clip.vtt";
        player.playOnAwake = true;
        world.registry().emplace<hbn::VideoPlayer>(entity, player);
    });
    world.endFrame(0.0F);

    hbn::video::VideoSystem system;
    system.setAssetService(&service);
    hbn::video::VideoPlayerStatus status;
    for (int attempt = 0; attempt < 500; ++attempt) {
        system.update(world, 1.0F / 60.0F);
        status = system.playerStatus(id);
        if (status.ready) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    for (int attempt = 0; attempt < 5; ++attempt) {
        system.update(world, 1.0F / 60.0F);
        status = system.playerStatus(id);
    }
    CHECK(status.ready);
    CHECK(status.duration > 0.0);
    CHECK(status.time >= 0.0);
    CHECK(status.subtitleError.empty());
    CHECK(status.subtitleActive);
    CHECK(status.subtitleText.find("packaged subtitle") != std::string::npos);

    system.reset();
    service.shutdown();
    std::filesystem::remove_all(root, fsError);
#endif
}

TEST_CASE("audio streams WAV from packaged archive ranges") {
#if !defined(HBN_HAS_PARCEL) || !defined(HBN_ASSET_TEST_AUDIO)
    MESSAGE("Parcel asset runtime or audio is unavailable");
#else
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_asset_audio_range_pack";
    std::filesystem::remove_all(root, fsError);
    const std::filesystem::path project = root / "project";
    const std::filesystem::path cooked = project / "cooked";
    const std::filesystem::path output = root / "build";
    std::filesystem::create_directories(cooked);

    parcel::assets::TypeRegistry registry;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(registry));
    parcel::assets::RawFileAsset raw;
    raw.name = "tone";
    raw.data = MakeAssetWav();
    const parcel::core::AssetGuid guid = GuidFrom("audio-range");
    const auto encoded = parcel::assets::EncodeAssetBytes(raw, registry);
    REQUIRE(encoded);
    const std::string address = "raw/" + guid.ToHex() + ".prca";
    WriteFile(cooked / "raw" / (guid.ToHex() + ".prca"), encoded.Value());

    parcel::pack::PackConfig packConfig;
    packConfig.project_root = ToUtf8(project);
    packConfig.cooked_root = ToUtf8(cooked);
    packConfig.output_root = ToUtf8(output);
    packConfig.package_name = "hbn_asset_audio_range";
    packConfig.package_version = "1.0.0";
    packConfig.target = "windows";
    packConfig.jobs = 1;
    parcel::pack::CollectorConfig collector;
    collector.name = "raw";
    collector.type = parcel::pack::CollectorType::Main;
    collector.path = "raw";
    collector.address_rule = parcel::pack::AddressRule::AssetPath;
    collector.bundle = "raw";
    collector.archive = true;
    packConfig.collectors.push_back(collector);
    const auto packResult = parcel::pack::RunPack(packConfig);
    REQUIRE(packResult);

    hbn::asset::AssetConfig config;
    config.packageName = packConfig.package_name;
    config.root = packResult.Value().output_directory;
    config.workerThreads = 1;
    hbn::asset::AssetService service;
    std::string error;
    REQUIRE(service.initialize(config, &error));

    auto reader = service.openRaw(address, &error);
    REQUIRE(reader);
    CHECK(reader->size() == raw.data.size());
    std::array<std::byte, 4> magic{};
    REQUIRE(reader->read(0, std::span<std::byte>(magic.data(), magic.size()), &error));
    CHECK(std::memcmp(magic.data(), "RIFF", 4) == 0);
    reader.reset();

    hbn::audio::AudioService audio;
    hbn::audio::AudioDeviceConfig audioConfig;
    audioConfig.requestHrtf = false;
    audioConfig.requestEfx = false;
    REQUIRE(audio.initialize(audioConfig, &error));
    hbn::audio::AudioPlayRequest request;
    const hbn::audio::AudioVoiceId voice =
        audio.playAssetStream(service, address, request, 4, &error);
    REQUIRE(voice != 0);
    const hbn::audio::AudioStreamInfo stream = audio.streamInfo(voice);
    CHECK(stream.kind == hbn::audio::AudioStreamKind::Asset);
    CHECK(stream.source == address);
    CHECK(stream.sampleRate == 8000);
    CHECK(stream.channels == 1);
    CHECK(stream.duration == doctest::Approx(16.0 / 8000.0));
    CHECK(stream.decodedFrames > 0);
    audio.stop(voice);
    audio.shutdown();
    service.shutdown();
    CHECK(service.leaks());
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

    const auto addComponent = [&asset](auto value) {
        using T = std::decay_t<decltype(value)>;
        auto payload = parcel::scene::ComponentCodec<T>::Encode(value);
        REQUIRE(payload);
        parcel::scene::ComponentChunk* chunk =
            asset.scene.FindComponent(parcel::scene::ComponentCodec<T>::type_id);
        if (chunk == nullptr) {
            parcel::scene::ComponentChunk created;
            created.type = parcel::scene::ComponentCodec<T>::type_id;
            created.schema_version = parcel::scene::ComponentCodec<T>::schema_version;
            asset.scene.components.push_back(std::move(created));
            chunk = &asset.scene.components.back();
        }
        chunk->owners.push_back(parcel::scene::SceneEntityId{1});
        chunk->payloads.push_back(payload.Value());
    };
    parcel::scene::AudioSourceComponent packagedAudio;
    packagedAudio.volume = 0.4f;
    addComponent(packagedAudio);
    parcel::scene::AudioSourceMixComponent packagedMix;
    packagedMix.bus = parcel::scene::AudioBus::Music;
    packagedMix.priority = 7;
    packagedMix.occlusion_enabled = true;
    packagedMix.occlusion_gain = 0.35f;
    addComponent(packagedMix);
    parcel::scene::AudioReverbZoneComponent packagedZone;
    packagedZone.half_extents = {2.0f, 3.0f, 4.0f};
    packagedZone.preset = parcel::scene::AudioReverbPreset::Room;
    packagedZone.priority = 3;
    addComponent(packagedZone);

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
    CHECK(stats.components == 3);
    const entt::entity rootEntity = world.lookup(hbn::PersistentId(1));
    REQUIRE(world.registry().valid(rootEntity));
    CHECK(world.registry().get<hbn::Name>(rootEntity).value == "PackagedRoot");
    const auto& packagedSource = world.registry().get<hbn::AudioSource>(rootEntity);
    CHECK(packagedSource.volume == doctest::Approx(0.4f));
    CHECK(packagedSource.bus == hbn::AudioBus::Music);
    CHECK(packagedSource.priority == 7);
    CHECK(packagedSource.occlusionEnabled);
    CHECK(packagedSource.occlusionGain == doctest::Approx(0.35f));
    const auto& packagedReverb = world.registry().get<hbn::AudioReverbZone>(rootEntity);
    CHECK(packagedReverb.halfExtents == (hbn::Vec3{2.0f, 3.0f, 4.0f}));
    CHECK(packagedReverb.preset == hbn::AudioReverbPreset::Room);
    CHECK(packagedReverb.priority == 3);

    service.release(handle);
    CHECK(service.handleCount() == 0);

    service.shutdown();
    CHECK(service.leaks());
    std::filesystem::remove_all(root, fsError);
#endif
}
TEST_CASE("scene settings load and map packaged assets") {
#if !defined(HBN_HAS_PARCEL)
    MESSAGE("Parcel runtime is unavailable");
#else
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_asset_settings_pack";
    std::filesystem::remove_all(root, fsError);
    const std::filesystem::path project = root / "project";
    const std::filesystem::path cooked = project / "cooked";
    const std::filesystem::path output = root / "build";
    std::filesystem::create_directories(cooked);

    parcel::assets::TypeRegistry registry;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(registry));

    const parcel::core::AssetGuid pipelineGuid = GuidFrom("settings-pipeline");
    const parcel::core::AssetGuid frameGuid = GuidFrom("settings-frame");
    const parcel::core::AssetGuid postGuid = GuidFrom("settings-post");
    const parcel::core::AssetGuid shadowGuid = GuidFrom("settings-shadow");
    const parcel::core::AssetGuid fogGuid = GuidFrom("settings-fog");

    parcel::assets::PipelineSettingsAsset pipeline;
    pipeline.settings.supported_lit_shader_mode =
        parcel::assets::SupportedLitShaderMode::DeferredOnly;
    pipeline.settings.color_buffer_format = parcel::assets::ColorBufferFormat::R16G16B16A16F;
    pipeline.settings.msaa_sample_count = parcel::assets::MSAASamples::MSAA4X;
    pipeline.settings.support_shadows = false;
    pipeline.settings.support_ssr = true;
    pipeline.settings.cookie_atlas_size = 2048;
    pipeline.settings.light_list_capacity = 32;
    const auto pipelineBytes = parcel::assets::EncodeAssetBytes(pipeline, registry);
    REQUIRE(pipelineBytes);
    WriteFile(cooked / "settings" / (pipelineGuid.ToHex() + ".prca"), pipelineBytes.Value());

    parcel::assets::FrameSettingsAsset frameAsset;
    frameAsset.settings.bit_data = {std::uint64_t{1} << 27, std::uint64_t{1} << 24};
    frameAsset.settings.lod_bias = 2.5f;
    frameAsset.settings.lod_bias_mode = parcel::assets::LODBiasMode::OverrideQualitySettings;
    frameAsset.settings.maximum_lod_level = 3;
    frameAsset.settings.msaa_mode = parcel::assets::MSAAMode::MSAA2X;
    frameAsset.settings.material_quality = parcel::assets::MaterialQuality::Low;
    const auto frameBytes = parcel::assets::EncodeAssetBytes(frameAsset, registry);
    REQUIRE(frameBytes);
    WriteFile(cooked / "settings" / (frameGuid.ToHex() + ".prca"), frameBytes.Value());

    parcel::assets::PostProcessProfileAsset post;
    post.profile.name = "scene-profile";
    post.profile.settings.limit_min = -2.0f;
    post.profile.settings.limit_max = 12.0f;
    post.profile.settings.bloom.enabled = true;
    post.profile.settings.bloom.threshold = 1.1f;
    post.profile.settings.bloom.resolution = 4;
    post.profile.settings.taa.enabled = true;
    post.profile.settings.color_grading.enabled = true;
    post.profile.settings.color_grading.contrast = 0.25f;
    post.profile.settings.color_grading.color_filter = {0.9f, 0.8f, 0.7f};
    const auto postBytes = parcel::assets::EncodeAssetBytes(post, registry);
    REQUIRE(postBytes);
    WriteFile(cooked / "settings" / (postGuid.ToHex() + ".prca"), postBytes.Value());

    parcel::assets::ShadowSettingsAsset shadow;
    shadow.settings.cascade_count = 2;
    shadow.settings.max_requests = 8;
    shadow.settings.directional_filter = parcel::assets::ShadowFilter::Pcf5x5;
    shadow.settings.contact_shadows.enabled = true;
    shadow.settings.contact_shadows.sample_count = 7;
    shadow.settings.shadow_tint = {0.25f, 0.5f, 0.75f};
    const auto shadowBytes = parcel::assets::EncodeAssetBytes(shadow, registry);
    REQUIRE(shadowBytes);
    WriteFile(cooked / "settings" / (shadowGuid.ToHex() + ".prca"), shadowBytes.Value());

    parcel::assets::VolumetricFogProfileAsset fog;
    fog.settings.enabled = true;
    fog.settings.mean_free_path = 80.0f;
    fog.settings.albedo = {0.2f, 0.4f, 0.6f};
    fog.settings.maximum_height = 25.0f;
    fog.settings.step_count = 24;
    fog.settings.temporal = false;
    const auto fogBytes = parcel::assets::EncodeAssetBytes(fog, registry);
    REQUIRE(fogBytes);
    WriteFile(cooked / "settings" / (fogGuid.ToHex() + ".prca"), fogBytes.Value());

    parcel::assets::SceneAsset sceneAsset;
    sceneAsset.name = "settings-scene";
    parcel::scene::SceneEntityRecord rootRecord;
    rootRecord.id = parcel::scene::SceneEntityId{1};
    rootRecord.name = "SettingsRoot";
    sceneAsset.scene.entities.push_back(rootRecord);
    sceneAsset.scene.pipeline_settings = pipelineGuid;
    sceneAsset.scene.frame_settings = frameGuid;
    sceneAsset.scene.post_process_profile = postGuid;
    sceneAsset.scene.shadow_settings = shadowGuid;
    sceneAsset.scene.volumetric_fog_profile = fogGuid;
    const parcel::core::AssetGuid sceneGuid = GuidFrom("settings-scene");
    const auto sceneBytes = parcel::assets::EncodeAssetBytes(sceneAsset, registry);
    REQUIRE(sceneBytes);
    const std::string sceneAddress = "scenes/" + sceneGuid.ToHex() + ".prca";
    WriteFile(cooked / "scenes" / (sceneGuid.ToHex() + ".prca"), sceneBytes.Value());

    parcel::pack::PackConfig packConfig;
    packConfig.project_root = ToUtf8(project);
    packConfig.cooked_root = ToUtf8(cooked);
    packConfig.output_root = ToUtf8(output);
    packConfig.package_name = "hbn_asset_settings_pack";
    packConfig.package_version = "1.0.0";
    packConfig.target = "windows";
    packConfig.jobs = 1;
    for (const auto& [name, path] : std::array<std::tuple<const char*, const char*>, 2>{
             std::tuple{"scenes", "scenes"}, std::tuple{"settings", "settings"}}) {
        parcel::pack::CollectorConfig collector;
        collector.name = name;
        collector.type = parcel::pack::CollectorType::Main;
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

    hbn::asset::AssetHandle sceneHandle = service.load(sceneAddress, hbn::asset::AssetKind::Scene);
    REQUIRE(sceneHandle.valid());
    for (int frame = 0; frame < 2000 && !service.ready(sceneHandle); ++frame) {
        service.update(1.0);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    REQUIRE(service.ready(sceneHandle));

    hbn::scene::SceneData document;
    REQUIRE(hbn::scene::SceneLoader::load(service, sceneHandle, document, &error));
    const hbn::scene::SceneSettingsReferences references = document.settings();
    CHECK(references.pipelineSettings.valid());
    CHECK(references.frameSettings.valid());
    CHECK(references.postProcessProfile.valid());
    CHECK(references.shadowSettings.valid());
    CHECK(references.volumetricFogProfile.valid());

    {
        hbn::timeline::PrefabAssetSource prefabSource(service, sceneAddress);
        REQUIRE(prefabSource.load(&error));
        CHECK(prefabSource.loaded());
        hbn::World prefabWorld;
        const hbn::PersistentId prefabRoot = prefabSource.instantiate(prefabWorld, {}, &error);
        CHECK(error.empty());
        REQUIRE(prefabRoot.valid());
        CHECK(prefabWorld.registry().view<hbn::Name>().size() == 1);
        prefabSource.destroy(prefabWorld, prefabRoot);
        prefabWorld.endFrame();
        CHECK(prefabWorld.registry().view<hbn::Name>().size() == 0);
    }

    hbn::scene::SceneSettingsLoader settingsLoader;
    hbn::scene::SceneSettingsRequest request;
    REQUIRE(settingsLoader.request(service, references, request, &error));
    hbn::scene::SceneSettings settings;
    for (int frame = 0; frame < 2000; ++frame) {
        if (hbn::scene::SceneSettingsLoader::poll(service, request, settings, &error)) {
            break;
        }
        if (request.state() == hbn::scene::SceneSettingsState::Failed) {
            break;
        }
        service.update(1.0);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    REQUIRE(request.state() == hbn::scene::SceneSettingsState::Ready);
    CHECK(settings.pipeline.supportedLitShaderMode ==
          hbn::scene::SupportedLitShaderMode::DeferredOnly);
    CHECK(settings.pipeline.colorBufferFormat == hbn::scene::ColorBufferFormat::R16G16B16A16F);
    CHECK(settings.pipeline.msaaSampleCount == hbn::scene::MSAASamples::MSAA4X);
    CHECK_FALSE(settings.pipeline.supportShadows);
    CHECK(settings.pipeline.supportSSR);
    CHECK(settings.pipeline.cookieAtlasSize == 2048);
    CHECK(settings.pipeline.lightListCapacity == 32);

    CHECK(settings.frame.lodBias == doctest::Approx(2.5f));
    CHECK(settings.frame.lodBiasMode == hbn::scene::LODBiasMode::OverrideQualitySettings);
    CHECK(settings.frame.maximumLODLevel == 3);
    CHECK(settings.frame.msaaMode == hbn::scene::MSAAMode::MSAA2X);
    CHECK(settings.frame.materialQuality == hbn::scene::MaterialQuality::Low);
    CHECK(settings.frame.enabled(hbn::scene::FrameSettingsField::AtmosphericScattering));
    CHECK(settings.frame.enabled(hbn::scene::FrameSettingsField::ColorGrading));
    CHECK_FALSE(settings.frame.enabled(hbn::scene::FrameSettingsField::Bloom));

    CHECK(settings.postProcess.name == "scene-profile");
    CHECK(settings.postProcess.settings.limitMin == doctest::Approx(-2.0f));
    CHECK(settings.postProcess.settings.limitMax == doctest::Approx(12.0f));
    CHECK(settings.postProcess.settings.bloom.enabled);
    CHECK(settings.postProcess.settings.bloom.resolution == 4);
    CHECK(settings.postProcess.settings.taa.enabled);
    CHECK(settings.postProcess.settings.colorGrading.enabled);
    CHECK(settings.postProcess.settings.colorGrading.contrast == doctest::Approx(0.25f));
    CHECK(settings.postProcess.settings.colorGrading.colorFilter == (hbn::Vec3{0.9f, 0.8f, 0.7f}));

    CHECK(settings.shadow.cascadeCount == 2);
    CHECK(settings.shadow.maxRequests == 8);
    CHECK(settings.shadow.directionalFilter == hbn::scene::ShadowFilter::Pcf5x5);
    CHECK(settings.shadow.contactShadows.enabled);
    CHECK(settings.shadow.contactShadows.sampleCount == 7);
    CHECK(settings.shadow.shadowTint == (hbn::Vec3{0.25f, 0.5f, 0.75f}));

    CHECK(settings.volumetricFog.enabled);
    CHECK(settings.volumetricFog.meanFreePath == doctest::Approx(80.0f));
    CHECK(settings.volumetricFog.albedo == (hbn::Vec3{0.2f, 0.4f, 0.6f}));
    CHECK(settings.volumetricFog.stepCount == 24);
    CHECK_FALSE(settings.volumetricFog.temporal);

    hbn::scene::SceneSettingsLoader::release(service, request);
    service.release(sceneHandle);
    CHECK(service.handleCount() == 0);

    hbn::scene::SceneSettingsRequest defaultRequest;
    hbn::scene::SceneSettings defaults;
    REQUIRE(settingsLoader.request(service, {}, defaultRequest, &error));
    REQUIRE(hbn::scene::SceneSettingsLoader::poll(service, defaultRequest, defaults, &error));
    CHECK(defaultRequest.state() == hbn::scene::SceneSettingsState::Ready);
    CHECK(defaults.pipeline.supportShadows);
    CHECK(defaults.pipeline.lightListCapacity == 64);
    CHECK(defaults.shadow.cascadeCount == 4);
    CHECK(defaults.volumetricFog.stepCount == 16);
    hbn::scene::SceneSettingsLoader::release(service, defaultRequest);

    hbn::scene::SceneSettingsReferences missing;
    missing.pipelineSettings.bytes[0] = 0x42;
    hbn::scene::SceneSettingsRequest missingRequest;
    CHECK_FALSE(settingsLoader.request(service, missing, missingRequest, &error));
    CHECK(missingRequest.state() == hbn::scene::SceneSettingsState::Failed);
    CHECK_FALSE(error.empty());

    service.shutdown();
    CHECK(service.leaks());
    std::filesystem::remove_all(root, fsError);
#endif
}
#if defined(HBN_HAS_HBG)
TEST_CASE("render asset registry truncates scene sprites") {
    hbn::asset::RenderAssetRegistry assets;
    auto* scene = assets.scene();
    REQUIRE(scene != nullptr);
    scene->sprites.emplace_back();
    scene->sprites.emplace_back();
    CHECK(assets.sceneSpriteCount() == 2);
    assets.truncateSceneSprites(1);
    CHECK(assets.sceneSpriteCount() == 1);
    assets.truncateSceneSprites(4);
    CHECK(assets.sceneSpriteCount() == 1);

#if defined(HBN_HAS_PARCEL)
    std::string error;
    hbn::asset::AssetGuid materialGuid;
    materialGuid.bytes[0] = 1;
    hbn::asset::ProceduralMaterialDesc materialDesc;
    materialDesc.name = "mesh.object.material";
    REQUIRE(assets.addProceduralMaterial(materialGuid, materialDesc, &error));
    hbn::asset::AssetGuid meshGuid;
    meshGuid.bytes[0] = 2;
    const std::array<hbn::asset::ProceduralVertex, 3> vertices{{
        {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},
        {{1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f}},
        {{0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f}},
    }};
    const std::array<std::uint32_t, 3> indices{0, 1, 2};
    hbn::asset::ProceduralMeshDesc meshDesc;
    meshDesc.name = "mesh.object";
    meshDesc.vertices = vertices;
    meshDesc.indices = indices;
    meshDesc.material = materialGuid;
    REQUIRE(assets.addProceduralMesh(meshGuid, meshDesc, &error));
    CHECK(assets.sceneObjectCount() == 0);
    REQUIRE(assets.addMeshObject(meshGuid, &error));
    CHECK(assets.sceneObjectCount() == 1);
    REQUIRE(scene->objects.size() == 1);
    CHECK(scene->objects.front().meshIndex == 0);
    CHECK(scene->objects.front().world.values[12] == doctest::Approx(0.0f));
    CHECK(scene->objects.front().world.values[13] == doctest::Approx(0.0f));
    CHECK(scene->objects.front().world.values[14] == doctest::Approx(0.0f));
    CHECK(scene->objects.front().worldBounds.valid());
    CHECK(scene->objects.front().shadowCastingMode == hbg::render::ShadowCastingMode::Off);
    CHECK_FALSE(scene->objects.front().receiveShadows);
    CHECK_FALSE(scene->objects.front().staticShadowCaster);

    CHECK_FALSE(assets.removeProceduralMesh(meshGuid, &error));
    CHECK_FALSE(error.empty());
    REQUIRE(assets.queueProceduralMeshRemoval(meshGuid, &error));
    CHECK(assets.deferredMeshRemovalCount() == 1);
    REQUIRE(assets.update(&error));
    CHECK(assets.meshCount() == 1);
    CHECK(assets.deferredMeshRemovalCount() == 1);

    REQUIRE(assets.addProceduralMesh(meshGuid, meshDesc, &error));
    REQUIRE(assets.update(&error));
    CHECK(assets.meshCount() == 1);
    CHECK(assets.deferredMeshRemovalCount() == 0);

    REQUIRE(assets.queueProceduralMeshRemoval(meshGuid, &error));
    scene->objects.clear();
    REQUIRE(assets.update(&error));
    CHECK(assets.meshCount() == 0);
    CHECK(assets.deferredMeshRemovalCount() == 0);
    CHECK(assets.sceneObjectCount() == 0);
#endif
}
#endif

#if defined(HBN_HAS_HBG)
TEST_CASE("render asset registry builds textured procedural material") {
    hbn::asset::RenderAssetRegistry assets;
    std::string error;

    hbn::asset::AssetGuid imageGuid;
    imageGuid.bytes[0] = 0x21;
    const std::array<std::uint8_t, 16> pixels{255, 0, 0,   255, 0,   255, 0,   255,
                                              0,   0, 255, 255, 255, 255, 255, 255};
    hbn::asset::ProceduralImageDesc imageDesc;
    imageDesc.name = "terrain.atlas";
    imageDesc.width = 2;
    imageDesc.height = 2;
    imageDesc.pixels = pixels;
    REQUIRE(assets.addProceduralImage(imageGuid, imageDesc, &error));
    CHECK(assets.imageCount() == 1);

    hbn::asset::AssetGuid materialGuid;
    materialGuid.bytes[0] = 0x22;
    hbn::asset::ProceduralMaterialDesc material;
    material.name = "terrain.pbr";
    material.baseColor = {0.5f, 0.75f, 1.0f, 1.0f};
    material.baseColorTexture = imageGuid;
    material.normalTexture = imageGuid;
    material.metallic = 0.25f;
    material.roughness = 0.75f;
    material.normalScale = 0.5f;
    material.unlit = false;
    material.transparent = true;
    material.doubleSided = false;
    REQUIRE(assets.addProceduralMaterial(materialGuid, material, &error));

    auto* scene = assets.scene();
    REQUIRE(scene != nullptr);
    REQUIRE(scene->materials.size() == 1);
    const hbg::asset::Material& resolved = scene->materials.front();
    CHECK(resolved.type == hbg::asset::MaterialType::Lit);
    CHECK(resolved.alphaMode == hbg::asset::AlphaMode::Blend);
    CHECK(resolved.baseColorTexture.imageIndex == 0);
    CHECK(resolved.normalTexture.imageIndex == 0);
    CHECK(resolved.baseColorFactor.x == doctest::Approx(0.5f));
    CHECK(resolved.baseColorFactor.y == doctest::Approx(0.75f));
    CHECK(resolved.metallic == doctest::Approx(0.25f));
    CHECK(resolved.roughness == doctest::Approx(0.75f));
    CHECK(resolved.normalScale == doctest::Approx(0.5f));
    CHECK(resolved.renderQueue == hbg::asset::kRenderQueueTransparent);
    CHECK_FALSE(resolved.doubleSided);
    CHECK(resolved.cullMode == hbg::asset::CullMode::Back);

    const std::array<std::uint8_t, 4> replacement{9, 8, 7, 6};
    hbn::asset::ProceduralImageDesc replacementDesc;
    replacementDesc.name = "terrain.atlas.updated";
    replacementDesc.width = 1;
    replacementDesc.height = 1;
    replacementDesc.pixels = replacement;
    REQUIRE(scene->imageRevisions.size() == 1);
    const std::uint64_t initialRevision = scene->imageRevisions.front();
    REQUIRE(assets.updateProceduralImage(imageGuid, replacementDesc, &error));
    REQUIRE(scene->images.size() == 1);
    CHECK(scene->images.front().width == 1);
    CHECK(scene->images.front().pixels[0] == 9);
    CHECK(scene->images.front().pixels[3] == 6);
    CHECK(scene->imageRevisions.front() > initialRevision);

    hbn::asset::AssetGuid missingImage;
    missingImage.bytes[0] = 0x23;
    CHECK_FALSE(assets.updateProceduralImage(missingImage, replacementDesc, &error));
    hbn::asset::AssetGuid missingMaterial;
    missingMaterial.bytes[0] = 0x24;
    material.baseColorTexture = missingImage;
    CHECK_FALSE(assets.addProceduralMaterial(missingMaterial, material, &error));
    CHECK_FALSE(error.empty());
    CHECK(assets.materialCount() == 1);
}
#endif

TEST_CASE("texture residency selects distance mips within upload budgets") {
    hbn::asset::TextureResidencyService service;
    hbn::asset::TextureResidencyConfig config;
    config.totalBudgetBytes = 0;
    config.cellBudgetBytes = 0;
    config.uploadBudgetBytes = 64;
    config.maxUploadsPerFrame = 4;
    service.configure(config);

    hbn::asset::AssetGuid guid;
    guid.bytes[0] = 0x31;
    hbn::asset::TextureResidencyDesc desc;
    desc.guid = guid;
    desc.usage = hbn::asset::TextureUsage::TerrainAtlas;
    desc.width = 8;
    desc.height = 8;
    desc.mipBytes = {40, 20, 10, 5};
    std::string error;
    REQUIRE_MESSAGE(service.registerTexture(desc, &error), error);

    const auto initial = service.info(guid);
    REQUIRE(initial.has_value());
    CHECK(initial->mipCount == 4);
    CHECK(initial->residentMip == 0);

    REQUIRE(service.setTargetMipByDistance(guid, 0.0f, 0.0f, 1000.0f));
    CHECK(service.update().empty());

    REQUIRE(service.setTargetMipByDistance(guid, 1000.0f, 0.0f, 1000.0f));
    const auto& farUploads = service.update();
    REQUIRE(farUploads.size() == 1);
    CHECK(farUploads.front().mip == 3);
    CHECK(farUploads.front().bytes == 5);
    CHECK(service.info(guid)->residentMip == 3);

    REQUIRE(service.setTargetMip(guid, 1));
    const auto& refine = service.update();
    REQUIRE(refine.size() == 1);
    CHECK(refine.front().mip == 1);
    CHECK_FALSE(refine.front().eviction);
    CHECK(service.info(guid)->residentMip == 1);

    config.uploadBudgetBytes = 20;
    service.configure(config);
    REQUIRE(service.setTargetMip(guid, 0));
    CHECK(service.update().empty());
    CHECK(service.stats().deferredUploads == 1);
    CHECK(service.info(guid)->residentMip == 1);

    config.uploadBudgetBytes = 40;
    service.configure(config);
    const auto& accepted = service.update();
    REQUIRE(accepted.size() == 1);
    CHECK(accepted.front().mip == 0);
    CHECK(accepted.front().bytes == 40);
    CHECK(service.stats().residentBytes == 40);
}

TEST_CASE("texture residency enforces per-cell budget and full mip fallback") {
    hbn::asset::TextureResidencyService service;
    hbn::asset::TextureResidencyConfig config;
    config.totalBudgetBytes = 0;
    config.cellBudgetBytes = 50;
    config.uploadBudgetBytes = 0;
    config.maxUploadsPerFrame = 0;
    service.configure(config);

    const auto makeDesc = [](const std::uint8_t id) {
        hbn::asset::TextureResidencyDesc desc;
        desc.guid.bytes[0] = id;
        desc.cell = 1;
        desc.width = 8;
        desc.height = 8;
        desc.mipBytes = {40, 10};
        return desc;
    };
    const auto first = makeDesc(0x41);
    const auto second = makeDesc(0x42);
    std::string error;
    REQUIRE_MESSAGE(service.registerTexture(first, &error), error);
    REQUIRE_MESSAGE(service.registerTexture(second, &error), error);
    REQUIRE(service.setTargetMip(first.guid, 0));
    REQUIRE(service.setTargetMip(second.guid, 0));

    const auto& uploads = service.update();
    REQUIRE(uploads.size() == 1);
    CHECK(uploads.front().guid == first.guid);
    CHECK(uploads.front().mip == 1);
    CHECK(uploads.front().eviction);
    CHECK(service.info(first.guid)->residentMip == 1);
    CHECK(service.info(second.guid)->residentMip == 0);
    CHECK(service.stats().residentBytes == 50);
    CHECK(service.stats().forcedDowngrades == 1);

    hbn::asset::TextureResidencyConfig fallback = config;
    fallback.cellBudgetBytes = 0;
    fallback.mipStreamingSupported = false;
    service.configure(fallback);
    hbn::asset::AssetGuid fullDetail;
    fullDetail.bytes[0] = 0x43;
    hbn::asset::TextureResidencyDesc fullDesc = makeDesc(0x43);
    fullDesc.guid = fullDetail;
    fullDesc.cell.reset();
    REQUIRE_MESSAGE(service.registerTexture(fullDesc, &error), error);
    REQUIRE(service.setTargetMip(fullDetail, 1));
    service.update();
    CHECK(service.info(fullDetail)->residentMip == 0);
    CHECK(service.stats().fullMipFallbacks == 1);
}

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
TEST_CASE("render asset registry applies selected procedural mip") {
    hbn::asset::RenderAssetRegistry assets;
    hbn::asset::AssetGuid guid;
    guid.bytes[0] = 0x44;
    std::array<std::uint8_t, 64> pixels{};
    for (std::size_t index = 0; index < pixels.size(); ++index) {
        pixels[index] = static_cast<std::uint8_t>(index);
    }
    hbn::asset::ProceduralImageDesc desc;
    desc.name = "terrain.mip";
    desc.usage = hbn::asset::TextureUsage::TerrainAtlas;
    desc.width = 4;
    desc.height = 4;
    desc.pixels = pixels;
    std::string error;
    REQUIRE_MESSAGE(assets.addProceduralImage(guid, desc, &error), error);

    auto* scene = assets.scene();
    REQUIRE(scene != nullptr);
    REQUIRE(scene->images.size() == 1);
    CHECK(scene->images.front().width == 4);
    const std::uint64_t initialRevision = scene->imageRevisions.front();
    const auto info = assets.textureResidency().info(guid);
    REQUIRE(info.has_value());
    CHECK(info->mipCount == 3);
    CHECK(info->usage == hbn::asset::TextureUsage::TerrainAtlas);

    REQUIRE(assets.textureResidency().setTargetMip(guid, 2));
    REQUIRE_MESSAGE(assets.update(&error), error);
    CHECK(scene->images.front().width == 1);
    CHECK(scene->images.front().height == 1);
    CHECK(scene->imageRevisions.front() > initialRevision);

    REQUIRE(assets.textureResidency().setTargetMip(guid, 0));
    REQUIRE_MESSAGE(assets.update(&error), error);
    CHECK(scene->images.front().width == 4);
    CHECK(scene->images.front().height == 4);
}
#endif

TEST_CASE("render asset registry materializes a packaged scene") {
#if !defined(HBN_HAS_PARCEL) || !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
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

    parcel::assets::TextureAsset alphaTexture = texture;
    const parcel::core::AssetGuid alphaTextureGuid = GuidFrom("render-alpha-texture");
    const auto alphaTextureBytes = parcel::assets::EncodeAssetBytes(alphaTexture, registry);
    REQUIRE(alphaTextureBytes);
    WriteFile(cooked / "textures" / (alphaTextureGuid.ToHex() + ".prca"),
              alphaTextureBytes.Value());

    parcel::assets::SpriteAsset spriteAsset;
    spriteAsset.name = "render-sprite";
    spriteAsset.texture = textureGuid;
    spriteAsset.rect = {0.0f, 0.0f, 2.0f, 2.0f};
    spriteAsset.pivot = {0.25f, 0.75f};
    spriteAsset.pixels_per_unit = 8.0f;
    spriteAsset.border = {1.0f, 0.0f, 0.0f, 0.0f};
    spriteAsset.outline = {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
    spriteAsset.physics_shape = {{0.25f, 0.25f}, {0.75f, 0.25f}, {0.5f, 0.75f}};
    spriteAsset.physics_shapes = {{{0.05f, 0.05f}, {0.45f, 0.05f}, {0.45f, 0.45f}},
                                  {{0.55f, 0.55f}, {0.95f, 0.55f}, {0.95f, 0.95f}}};
    spriteAsset.secondary_textures = {{"_NormalMap", textureGuid}, {"_AlphaTex", alphaTextureGuid}};
    spriteAsset.bones = {{"root", "Root", "", {0.5f, 1.0f}, 0.0f, 1.0f},
                         {"tip", "Tip", "root", {0.5f, 0.0f}, 45.0f, 1.0f}};
    spriteAsset.skin.columns = 1;
    spriteAsset.skin.rows = 1;
    spriteAsset.skin.vertices.resize(4);
    for (std::size_t index = 0; index < spriteAsset.skin.vertices.size(); ++index) {
        spriteAsset.skin.vertices[index].count = 1;
        spriteAsset.skin.vertices[index].influences[0] =
            parcel::assets::SpriteSkinWeight{static_cast<std::uint16_t>(index % 2U), 1.0f};
    }
    const parcel::core::AssetGuid spriteGuid = GuidFrom("render-sprite");
    const auto spriteBytes = parcel::assets::EncodeAssetBytes(spriteAsset, registry);
    REQUIRE(spriteBytes);
    WriteFile(cooked / "sprites" / (spriteGuid.ToHex() + ".prca"), spriteBytes.Value());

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
         std::array<std::tuple<const char*, parcel::pack::CollectorType, const char*>, 4>{
             std::tuple{"materials", parcel::pack::CollectorType::Main, "materials"},
             std::tuple{"meshes", parcel::pack::CollectorType::Main, "meshes"},
             std::tuple{"textures", parcel::pack::CollectorType::Main, "textures"},
             std::tuple{"sprites", parcel::pack::CollectorType::Main, "sprites"}}) {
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
    const std::string spriteAddress = addressFor(spriteGuid);
    REQUIRE_FALSE(textureAddress.empty());
    REQUIRE_FALSE(materialAddress.empty());
    REQUIRE_FALSE(meshAddress.empty());
    REQUIRE_FALSE(spriteAddress.empty());
    const auto textureInfo = service.findByGuid(hbn::asset::AssetGuid{textureGuid.bytes});
    REQUIRE(textureInfo);
    CHECK(textureInfo->address == textureAddress);
    const hbn::asset::AssetHandle textureHandle =
        service.load(textureAddress, hbn::asset::AssetKind::Texture);
    const hbn::asset::AssetHandle materialHandle =
        service.load(materialAddress, hbn::asset::AssetKind::Material);
    const hbn::asset::AssetHandle meshHandle =
        service.load(meshAddress, hbn::asset::AssetKind::Mesh);
    const hbn::asset::AssetHandle spriteHandle =
        service.load(spriteAddress, hbn::asset::AssetKind::Sprite);
    REQUIRE(textureHandle.valid());
    REQUIRE(materialHandle.valid());
    REQUIRE(meshHandle.valid());
    REQUIRE(spriteHandle.valid());
    REQUIRE(waitFor(textureHandle));
    REQUIRE(waitFor(materialHandle));
    REQUIRE(waitFor(meshHandle));
    REQUIRE(waitFor(spriteHandle));

    hbn::asset::RenderAssetRegistry renderAssets;
    REQUIRE(renderAssets.addTexture(service, textureHandle, &error));
    REQUIRE(renderAssets.addMaterial(service, materialHandle, &error));
    const std::array<hbn::asset::AssetGuid, 1> meshMaterials{materialHandle.guid};
    REQUIRE(renderAssets.addMesh(service, meshHandle, meshMaterials, &error));
    REQUIRE(renderAssets.addSpriteAsync(service, spriteHandle, 0, &error));
    for (int frame = 0; frame < 2000 && renderAssets.sprite(spriteHandle.guid) == nullptr;
         ++frame) {
        service.update(1.0);
        REQUIRE(renderAssets.update(&error));
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const hbn::asset::SpriteView* spriteView = renderAssets.sprite(spriteHandle.guid);
    REQUIRE(spriteView != nullptr);
    CHECK(spriteView->valid);
    CHECK(spriteView->texture == textureHandle.guid);
    CHECK(spriteView->imageIndex == 0);
    CHECK(spriteView->textureWidth == 2);
    CHECK(spriteView->textureHeight == 2);
    CHECK(spriteView->rect == (hbn::Vec4{0.0f, 0.0f, 2.0f, 2.0f}));
    CHECK(spriteView->pivot == (hbn::Vec2{0.25f, 0.75f}));
    CHECK(spriteView->pixelsPerUnit == doctest::Approx(8.0f));
    CHECK(spriteView->border == (hbn::Vec4{1.0f, 0.0f, 0.0f, 0.0f}));
    CHECK(spriteView->outline.size() == 4);
    CHECK(spriteView->physicsShape.size() == 3);
    REQUIRE(spriteView->physicsShapes.size() == 2U);
    CHECK(spriteView->physicsShapes[1][2] == (hbn::Vec2{0.95f, 0.95f}));
    REQUIRE(spriteView->secondaryTextures.size() == 2);
    CHECK(spriteView->secondaryTextures[0].name == "_AlphaTex");
    CHECK(spriteView->secondaryTextures[0].slot == 0);
    CHECK(spriteView->secondaryTextures[0].valid);
    CHECK(spriteView->secondaryTextures[0].imageIndex == 1);
    CHECK(spriteView->secondaryTextures[1].name == "_NormalMap");
    CHECK(spriteView->secondaryTextures[1].slot == 1);
    CHECK(spriteView->secondaryTextures[1].valid);
    CHECK(spriteView->secondaryTextures[1].imageIndex == 0);
    REQUIRE(spriteView->bones.size() == 2U);
    CHECK(spriteView->bones[0].id == "root");
    CHECK(spriteView->bones[1].name == "Tip");
    CHECK(spriteView->bones[1].parentId == "root");
    CHECK(spriteView->skin.columns == 1U);
    CHECK(spriteView->skin.rows == 1U);
    REQUIRE(spriteView->skin.vertices.size() == 4U);
    CHECK(spriteView->skin.vertices[1].count == 1U);
    CHECK(spriteView->skin.vertices[1].influences[0].bone == 1U);

    hbn::World spriteWorld;
    entt::registry& spriteRegistry = spriteWorld.registry();
    const entt::entity spriteEntity = spriteRegistry.create();
#if defined(HBN_HAS_HBG)
    hbn::components::LocalToWorld spriteTransform;
#else
    hbn::WorldTransform spriteTransform;
#endif
    spriteTransform.value.values[12] = 1.0f;
    spriteTransform.value.values[13] = 2.0f;
    spriteTransform.value.values[14] = 3.0f;
    spriteRegistry.emplace<std::decay_t<decltype(spriteTransform)>>(spriteEntity, spriteTransform);
    hbn::SpriteRenderer spriteRenderer;
    spriteRenderer.sprite = spriteHandle.guid;
    spriteRenderer.color = hbn::Vec4{0.5f, 0.25f, 0.75f, 1.0f};
    spriteRenderer.flipX = true;
    spriteRenderer.alphaClip = true;
    spriteRenderer.alphaCutoff = 0.25f;
    spriteRenderer.sortingLayer = 2;
    spriteRenderer.sortingOrder = -1;
    spriteRenderer.rendererPriority = 4;
    spriteRegistry.emplace<hbn::SpriteRenderer>(spriteEntity, spriteRenderer);
    hbn::Collider spriteCollider;
    spriteCollider.shape = hbn::ColliderShape::Mesh;
    spriteRegistry.emplace<hbn::Collider>(spriteEntity, spriteCollider);
    hbn::scene::SpriteResolveSystem spriteResolver;
    REQUIRE(spriteResolver.update(spriteWorld, service, renderAssets, &error));
    spriteWorld.endFrame();
    CHECK(spriteResolver.stats().colliders == 1);
    const auto* bakedSpriteCollision = spriteRegistry.try_get<hbn::MeshCollision>(spriteEntity);
    REQUIRE(bakedSpriteCollision != nullptr);
    CHECK(bakedSpriteCollision->mesh == spriteHandle.guid);
    CHECK(bakedSpriteCollision->settings.doubleSided);
    REQUIRE(bakedSpriteCollision->vertices.size() == 6);
    REQUIRE(bakedSpriteCollision->indices.size() == 6);

    spriteRegistry.remove<hbn::Collider>(spriteEntity);
    hbn::RigidBody2D spriteBody2D;
    spriteBody2D.motionType = hbn::MotionType::Dynamic;
    spriteRegistry.emplace<hbn::RigidBody2D>(spriteEntity, spriteBody2D);
    REQUIRE(spriteResolver.update(spriteWorld, service, renderAssets, &error));
    spriteWorld.endFrame();
    const auto* autoSpriteCollision = spriteRegistry.try_get<hbn::MeshCollision>(spriteEntity);
    REQUIRE(autoSpriteCollision != nullptr);
    REQUIRE(autoSpriteCollision->vertices.size() == 6U);
    REQUIRE(autoSpriteCollision->indices.size() == 6U);

    auto* resolvedSpriteScene = renderAssets.scene();
    REQUIRE(resolvedSpriteScene != nullptr);
    REQUIRE(resolvedSpriteScene->sprites.size() == 1);
    const hbg::render::Sprite& resolvedSprite = resolvedSpriteScene->sprites.front();
    CHECK(resolvedSprite.imageIndex == 0);
    CHECK(resolvedSprite.uvRect.x == doctest::Approx(1.0f));
    CHECK(resolvedSprite.uvRect.z == doctest::Approx(0.0f));
    CHECK(resolvedSprite.size == (hbg::Vec2{0.25f, 0.25f}));
    CHECK(resolvedSprite.pivot == (hbg::Vec2{0.25f, 0.75f}));
    CHECK(resolvedSprite.color == (hbg::Vec4{0.5f, 0.25f, 0.75f, 1.0f}));
    CHECK(resolvedSprite.sortingLayer == 2);
    CHECK(resolvedSprite.sortingOrder == -1);
    CHECK(resolvedSprite.rendererPriority == 4);
    CHECK(resolvedSprite.alphaClip);
    CHECK(resolvedSprite.alphaCutoff == doctest::Approx(0.25f));
    CHECK(resolvedSprite.secondaryMask == 3U);
    CHECK(resolvedSprite.secondaryImageIndices[0] == 1);
    CHECK(resolvedSprite.secondaryImageIndices[1] == 0);
    CHECK(resolvedSprite.lit);
    CHECK(resolvedSprite.normalImageIndex == 0);
    CHECK(resolvedSprite.normalMapStrength == doctest::Approx(1.0f));
    CHECK(resolvedSprite.lightLayerMask == 0xffffU);
    CHECK(resolvedSprite.world.values[12] == doctest::Approx(1.0f));
    CHECK(resolvedSprite.world.values[13] == doctest::Approx(2.0f));
    CHECK(resolvedSprite.world.values[14] == doctest::Approx(3.0f));
    CHECK(resolvedSpriteScene->bounds.valid());
    CHECK(resolvedSpriteScene->bounds.min.x == doctest::Approx(0.9375f));
    CHECK(resolvedSpriteScene->bounds.min.y == doctest::Approx(1.8125f));
    CHECK(resolvedSpriteScene->bounds.max.x == doctest::Approx(1.1875f));
    CHECK(resolvedSpriteScene->bounds.max.y == doctest::Approx(2.0625f));
    CHECK(resolvedSpriteScene->bounds.max.z == doctest::Approx(3.0f));

    spriteRenderer.drawMode = hbn::SpriteDrawMode::Sliced;
    spriteRenderer.size = hbn::Vec2{0.5f, 0.5f};
    spriteRenderer.sortPoint = hbn::SpriteSortPoint::Pivot;
    spriteRenderer.lit = false;
    spriteRenderer.normalMapStrength = 0.3f;
    spriteRenderer.lightLayerMask = 0x0002U;
    spriteRegistry.emplace_or_replace<hbn::SpriteRenderer>(spriteEntity, spriteRenderer);
    REQUIRE(spriteResolver.update(spriteWorld, service, renderAssets, &error));
    REQUIRE(resolvedSpriteScene->sprites.size() == 2);
    for (const hbg::render::Sprite& quad : resolvedSpriteScene->sprites) {
        CHECK(quad.world.values[12] == doctest::Approx(1.0f));
        CHECK(quad.world.values[13] == doctest::Approx(2.0f));
        CHECK(quad.world.values[14] == doctest::Approx(3.0f));
        CHECK(quad.customSortPosition);
        CHECK(quad.sortPosition.x == doctest::Approx(1.0f));
        CHECK(quad.sortPosition.y == doctest::Approx(2.0f));
        CHECK(quad.sortPosition.z == doctest::Approx(3.0f));
        CHECK_FALSE(quad.lit);
        CHECK(quad.normalImageIndex == 0);
        CHECK(quad.normalMapStrength == doctest::Approx(0.3f));
        CHECK(quad.lightLayerMask == 0x0002U);
    }
    CHECK(resolvedSpriteScene->sprites.front().size == (hbg::Vec2{0.375f, 0.5f}));
    CHECK(resolvedSpriteScene->sprites.back().size == (hbg::Vec2{0.125f, 0.5f}));
    CHECK(renderAssets.sceneSpriteCount() == 2);
    renderAssets.truncateSceneSprites(1);
    CHECK(renderAssets.sceneSpriteCount() == 1);

    const entt::entity maskEntity = spriteRegistry.create();
    spriteRegistry.emplace<std::decay_t<decltype(spriteTransform)>>(maskEntity, spriteTransform);
    hbn::SpriteRenderer maskRenderer;
    maskRenderer.sprite = spriteHandle.guid;
    maskRenderer.sortingLayer = 2;
    maskRenderer.sortingOrder = -1;
    maskRenderer.size = hbn::Vec2{0.5f, 0.5f};
    spriteRegistry.emplace<hbn::SpriteRenderer>(maskEntity, maskRenderer);
    hbn::SpriteMask mask;
    mask.sprite = spriteHandle.guid;
    mask.alphaCutoff = 0.4f;
    spriteRegistry.emplace<hbn::SpriteMask>(maskEntity, mask);
    spriteRenderer.maskInteraction = hbn::SpriteMaskInteraction::VisibleInside;
    spriteRegistry.emplace_or_replace<hbn::SpriteRenderer>(spriteEntity, spriteRenderer);
    REQUIRE(spriteResolver.update(spriteWorld, service, renderAssets, &error));
    REQUIRE(resolvedSpriteScene->sprites.size() == 3);
    CHECK(spriteResolver.stats().masks == 1);
    const hbg::render::Sprite& maskSource = resolvedSpriteScene->sprites.front();
    CHECK(maskSource.maskSource);
    CHECK(maskSource.maskCutoff == doctest::Approx(0.4f));
    CHECK(maskSource.maskMode == hbg::render::SpriteMaskMode::None);
    for (std::size_t index = 1; index < resolvedSpriteScene->sprites.size(); ++index) {
        CHECK(resolvedSpriteScene->sprites[index].maskMode ==
              hbg::render::SpriteMaskMode::VisibleInside);
        CHECK(resolvedSpriteScene->sprites[index].maskDepth == 1);
    }

    mask.enabled = false;
    spriteRegistry.emplace_or_replace<hbn::SpriteMask>(maskEntity, mask);
    REQUIRE(spriteResolver.update(spriteWorld, service, renderAssets, &error));
    REQUIRE(resolvedSpriteScene->sprites.size() == 2);
    for (const hbg::render::Sprite& quad : resolvedSpriteScene->sprites) {
        CHECK(quad.maskMode == hbg::render::SpriteMaskMode::None);
        CHECK(quad.maskDepth == 0);
    }
    spriteResolver.reset();
    CHECK(renderAssets.imageCount() == 2);
    CHECK(renderAssets.materialCount() == 1);
    CHECK(renderAssets.meshCount() == 1);
    CHECK(renderAssets.imageId(textureHandle.guid) != 0);
    CHECK(renderAssets.materialId(materialHandle.guid) != 0);
    CHECK(renderAssets.meshId(meshHandle.guid) != 0);
    REQUIRE(renderAssets.imageIndex(textureHandle.guid));
    const hbn::asset::AssetGuid alphaImageGuid{alphaTextureGuid.bytes};
    REQUIRE(renderAssets.imageIndex(alphaImageGuid));
    REQUIRE(renderAssets.materialIndex(materialHandle.guid));
    REQUIRE(renderAssets.meshIndex(meshHandle.guid));
    CHECK(*renderAssets.imageIndex(textureHandle.guid) == 0);
    CHECK(*renderAssets.imageIndex(alphaImageGuid) == 1);
    CHECK(*renderAssets.materialIndex(materialHandle.guid) == 0);
    CHECK(*renderAssets.meshIndex(meshHandle.guid) == 0);

    auto* scene = renderAssets.scene();
    REQUIRE(scene != nullptr);
    REQUIRE(scene->images.size() == 2);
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
#if defined(HBN_HAS_HBG)
    CHECK(renderMesh.hasSkin);
    REQUIRE(renderMesh.skinInfluenceRanges.size() == 3);
    REQUIRE(renderMesh.boneWeights.size() == 3);
    CHECK(renderMesh.boneWeights[0].weights.x == doctest::Approx(0.75f));
    CHECK(renderMesh.boneWeights[0].weights.y == doctest::Approx(0.25f));
    CHECK(renderMesh.skinInfluences.size() == 4);
    CHECK(renderMesh.skinInfluenceRanges[0].count == 2);
    CHECK(renderMesh.skinInfluenceRanges[2].count == 1);
#else
    REQUIRE(renderMesh.skinVertices.size() == 3);
    CHECK(renderMesh.skinVertices[0].influenceCount == 2);
    CHECK(renderMesh.skinInfluences.size() >= 3);
#endif
    REQUIRE(renderMesh.morphTargets.size() == 1);
    CHECK(renderMesh.morphWeights.size() == 1);
    CHECK(renderMesh.morphTargets[0].positionDeltas.size() == 3);
    scene->meshes[0].submeshes.push_back(scene->meshes[0].submeshes.front());

#if defined(HBN_HAS_HBG)
    hbn::World resolveWorld;
    entt::registry& resolveRegistry = resolveWorld.registry();
    const entt::entity resolvedEntity = resolveRegistry.create();
    hbn::MeshRenderer resolvedRenderer;
    resolvedRenderer.mesh = meshHandle.guid;
    resolvedRenderer.materials = {materialHandle.guid};
    resolvedRenderer.submeshMaterials = {0};
    resolvedRenderer.castShadows = false;
    resolvedRenderer.lightLayerMask = 0x00ffU;
    resolveRegistry.emplace<hbn::MeshRenderer>(resolvedEntity, resolvedRenderer);
    resolveRegistry.emplace<hbn::Layer>(resolvedEntity, hbn::Layer{3});
    resolveRegistry.emplace<hbn::MorphWeights>(resolvedEntity, hbn::MorphWeights{{0.0f}, {}});

    const entt::entity defaultMorphEntity = resolveRegistry.create();
    resolveRegistry.emplace<hbn::MeshRenderer>(defaultMorphEntity, resolvedRenderer);

    const entt::entity unresolvedEntity = resolveRegistry.create();
    hbn::MeshRenderer unresolvedRenderer;
    unresolvedRenderer.mesh = meshHandle.guid;
    unresolvedRenderer.materials = {hbn::asset::AssetGuid{}};
    resolveRegistry.emplace<hbn::MeshRenderer>(unresolvedEntity, unresolvedRenderer);
    hbn::Collider unresolvedCollider;
    unresolvedCollider.shape = hbn::ColliderShape::Mesh;
    resolveRegistry.emplace<hbn::Collider>(unresolvedEntity, unresolvedCollider);
    hbn::MeshCollisionSettings collisionSettings;
    collisionSettings.doubleSided = true;
    collisionSettings.convex = true;
    collisionSettings.walkable = true;
    resolveRegistry.emplace<hbn::MeshCollisionSettings>(unresolvedEntity, collisionSettings);

    hbn::scene::SceneResolveSystem resolver;
    REQUIRE(resolver.update(resolveWorld, renderAssets, &error));
    CHECK(error.empty());
    CHECK(resolver.stats().renderers == 3);
    CHECK(resolver.stats().resolved == 2);
    CHECK(resolver.stats().skipped == 1);
    CHECK(resolver.stats().submeshesResolved == 4);
    CHECK(resolver.stats().morphsResolved == 2);
    resolveWorld.endFrame();

    REQUIRE(resolveRegistry.all_of<hbn::components::MaterialMeshInfo, hbn::components::RenderBounds,
                                   hbn::components::RenderFilterSettings>(resolvedEntity));
    const auto& resolvedInfo =
        resolveRegistry.get<hbn::components::MaterialMeshInfo>(resolvedEntity);
    CHECK(resolvedInfo.meshArrayIndex() == 0);
    CHECK(resolvedInfo.materialArrayIndex() == 0);
    CHECK(resolvedInfo.submesh == 0);
    CHECK(resolveRegistry.get<hbn::components::RenderBounds>(resolvedEntity).value.valid());
    REQUIRE(resolveRegistry.get<hbn::MorphWeights>(resolvedEntity).targetNames.size() == 1);
    CHECK(resolveRegistry.get<hbn::MorphWeights>(resolvedEntity).targetNames[0] == "bend");
    CHECK(resolveRegistry.get<hbn::MorphWeights>(resolvedEntity).weights[0] ==
          doctest::Approx(0.0f));
    REQUIRE(resolveRegistry.all_of<hbn::components::BlendShapeWeights>(resolvedEntity));
    CHECK(resolveRegistry.get<hbn::components::BlendShapeWeights>(resolvedEntity).count == 1);
    CHECK(resolveRegistry.get<hbn::components::BlendShapeWeights>(resolvedEntity).values[0] ==
          doctest::Approx(0.0f));
    REQUIRE(resolveRegistry.all_of<hbn::MorphWeights>(defaultMorphEntity));
    const hbn::MorphWeights& importedMorph =
        resolveRegistry.get<hbn::MorphWeights>(defaultMorphEntity);
    REQUIRE(importedMorph.targetNames.size() == 1);
    CHECK(importedMorph.targetNames[0] == "bend");
    REQUIRE(importedMorph.weights.size() == 1);
    CHECK(importedMorph.weights[0] == doctest::Approx(0.5f));
    REQUIRE(resolveRegistry.all_of<hbn::components::BlendShapeWeights>(defaultMorphEntity));
    CHECK(resolveRegistry.get<hbn::components::BlendShapeWeights>(defaultMorphEntity).count == 1);
    CHECK(resolveRegistry.get<hbn::components::BlendShapeWeights>(defaultMorphEntity).values[0] ==
          doctest::Approx(0.5f));
    const auto& resolvedFilter =
        resolveRegistry.get<hbn::components::RenderFilterSettings>(resolvedEntity);
    CHECK(resolvedFilter.layer == 3);
    CHECK(resolvedFilter.renderingLayerMask == 0x00ffU);
    CHECK(resolvedFilter.shadowCastingMode == hbg::ecs::ShadowCastingMode::Off);
    CHECK(resolvedFilter.receiveShadows);
    CHECK_FALSE(resolveRegistry.all_of<hbn::components::MaterialMeshInfo>(unresolvedEntity));
    REQUIRE(resolveRegistry.all_of<hbn::MeshCollision>(unresolvedEntity));
    const auto& bakedCollision = resolveRegistry.get<hbn::MeshCollision>(unresolvedEntity);
    CHECK(bakedCollision.mesh == meshHandle.guid);
    CHECK(bakedCollision.revision > 0);
    CHECK(bakedCollision.settings.doubleSided);
    CHECK(bakedCollision.settings.convex);
    CHECK(bakedCollision.settings.walkable);
    REQUIRE(bakedCollision.vertices.size() == 3);
    REQUIRE(bakedCollision.indices.size() == 3);
    CHECK(bakedCollision.vertices[1].x == doctest::Approx(1.0f));
    CHECK(bakedCollision.indices[2] == 2);

    REQUIRE(resolver.update(resolveWorld, renderAssets, &error));
    CHECK(resolver.stats().resolved == 2);
    CHECK(resolver.stats().skipped == 1);
    CHECK(resolver.stats().morphsResolved == 2);
    resolveWorld.endFrame();

    resolveWorld.commands().removeComponent<hbn::MeshRenderer>(resolvedEntity);
    resolveWorld.endFrame();
    REQUIRE(resolver.update(resolveWorld, renderAssets, &error));
    CHECK(resolver.stats().renderers == 2);
    CHECK(resolver.stats().resolved == 1);
    CHECK(resolver.stats().skipped == 1);
    CHECK(resolver.stats().morphsResolved == 1);
    resolveWorld.endFrame();
    CHECK_FALSE(resolveRegistry.all_of<hbn::components::MaterialMeshInfo>(resolvedEntity));

    const entt::entity ecsDecalEntity = resolveRegistry.create();
    hbn::Decal ecsDecal;
    ecsDecal.position = hbn::Vec3(1.0f, 2.0f, 3.0f);
    ecsDecal.rotation = hbn::Vec3(10.0f, 20.0f, 30.0f);
    ecsDecal.size = hbn::Vec3(2.0f, 3.0f, 4.0f);
    ecsDecal.opacity = 0.4f;
    resolveRegistry.emplace<hbn::Decal>(ecsDecalEntity, ecsDecal);

    const entt::entity ecsProbeEntity = resolveRegistry.create();
    hbn::ReflectionProbe ecsProbe;
    ecsProbe.position = hbn::Vec3(4.0f, 5.0f, 6.0f);
    ecsProbe.boxExtents = hbn::Vec3(7.0f, 8.0f, 9.0f);
    ecsProbe.blendDistance = 0.2f;
    ecsProbe.intensity = 0.8f;
    resolveRegistry.emplace<hbn::ReflectionProbe>(ecsProbeEntity, ecsProbe);

    const entt::entity ecsFogEntity = resolveRegistry.create();
    hbn::LocalFogVolume ecsFog;
    ecsFog.enabled = false;
    ecsFog.shape = hbn::LocalFogShape::Sphere;
    ecsFog.center = hbn::Vec3(-1.0f, -2.0f, -3.0f);
    ecsFog.meanFreePath = 15.0f;
    ecsFog.falloff = hbn::LocalFogFalloff::Exponential;
    ecsFog.maskPlane = hbn::LocalFogMaskPlane::YZ;
    resolveRegistry.emplace<hbn::LocalFogVolume>(ecsFogEntity, ecsFog);

    REQUIRE(resolver.update(resolveWorld, renderAssets, &error));
    REQUIRE(scene->decals.size() == 1);
    REQUIRE(scene->probes.size() == 1);
    REQUIRE(scene->localFogVolumes.size() == 1);
    CHECK(scene->decals[0].position.x == doctest::Approx(1.0f));
    CHECK(scene->decals[0].size.z == doctest::Approx(4.0f));
    CHECK(scene->decals[0].opacity == doctest::Approx(0.4f));
    CHECK(scene->probes[0].boxExtents.y == doctest::Approx(8.0f));
    CHECK(scene->probes[0].intensity == doctest::Approx(0.8f));
    CHECK_FALSE(scene->localFogVolumes[0].enabled);
    CHECK(scene->localFogVolumes[0].shape == hbg::render::LocalFogShape::Sphere);
    CHECK(scene->localFogVolumes[0].falloff == hbg::render::LocalFogFalloff::Exponential);
    CHECK(scene->localFogVolumes[0].maskPlane == hbg::render::LocalFogMaskPlane::YZ);
    CHECK(scene->localFogVolumes[0].meanFreePath == doctest::Approx(15.0f));
#elif defined(HBN_HAS_HDRP)
    hbn::World resolveWorld;
    entt::registry& resolveRegistry = resolveWorld.registry();

    const entt::entity resolvedEntity = resolveRegistry.create();
    hbn::LocalTransform resolvedTransform;
    resolvedTransform.position = hbn::Vec3(0.5f, 0.25f, 0.0f);
    resolveRegistry.emplace<hbn::LocalTransform>(resolvedEntity, resolvedTransform);
    hbn::MeshRenderer resolvedRenderer;
    resolvedRenderer.mesh = meshHandle.guid;
    resolvedRenderer.materials = {materialHandle.guid};
    resolvedRenderer.castShadows = false;
    resolvedRenderer.receiveShadows = false;
    resolvedRenderer.lightLayerMask = 0x00ffU;
    resolveRegistry.emplace<hbn::MeshRenderer>(resolvedEntity, resolvedRenderer);
    resolveRegistry.emplace<hbn::Layer>(resolvedEntity, hbn::Layer{3});
    resolveRegistry.emplace<hbn::MorphWeights>(resolvedEntity, hbn::MorphWeights{{0.75f}, {}});

    const hbn::PersistentId jointA = resolveWorld.commands().create();
    const hbn::PersistentId jointB = resolveWorld.commands().create();
    resolveWorld.endFrame();
    const entt::entity jointAEntity = resolveWorld.lookup(jointA);
    const entt::entity jointBEntity = resolveWorld.lookup(jointB);
    REQUIRE(resolveRegistry.valid(jointAEntity));
    REQUIRE(resolveRegistry.valid(jointBEntity));
    hbn::LocalTransform jointTransformA;
    jointTransformA.position = hbn::Vec3(0.0f, 0.5f, 0.0f);
    resolveRegistry.emplace<hbn::LocalTransform>(jointAEntity, jointTransformA);
    hbn::LocalTransform jointTransformB;
    jointTransformB.position = hbn::Vec3(0.0f, -0.5f, 0.0f);
    resolveRegistry.emplace<hbn::LocalTransform>(jointBEntity, jointTransformB);
    hbn::SkinBinding binding;
    binding.joints = {jointA, jointB};
    binding.inverseBindMatrices = {hbn::Mat4::identity(), hbn::Mat4::identity()};
    resolveRegistry.emplace<hbn::SkinBinding>(resolvedEntity, binding);

    const entt::entity unresolvedEntity = resolveRegistry.create();
    hbn::LocalTransform unresolvedTransform;
    resolveRegistry.emplace<hbn::LocalTransform>(unresolvedEntity, unresolvedTransform);
    hbn::MeshRenderer unresolvedRenderer = resolvedRenderer;
    unresolvedRenderer.materials = {hbn::asset::AssetGuid{}};
    resolveRegistry.emplace<hbn::MeshRenderer>(unresolvedEntity, unresolvedRenderer);

    REQUIRE(hbn::render::updateLocalToWorld(resolveRegistry, &error));
    const hbn::WorldTransform* syncedTransform =
        resolveRegistry.try_get<hbn::WorldTransform>(resolvedEntity);
    REQUIRE(syncedTransform != nullptr);
    CHECK(syncedTransform->value.values[12] == doctest::Approx(0.5f));
    CHECK(syncedTransform->value.values[13] == doctest::Approx(0.25f));

    hbn::scene::SceneResolveSystem resolver;
    REQUIRE(resolver.update(resolveWorld, renderAssets, &error));
    CHECK(resolver.stats().renderers == 2);
    CHECK(resolver.stats().resolved == 1);
    CHECK(resolver.stats().skipped == 1);
    CHECK(resolver.stats().submeshesResolved == 2);
    REQUIRE(scene->objects.size() == 1);
    const hbg::render::RenderObject& resolvedObject = scene->objects.front();
    CHECK(resolvedObject.meshIndex == 0);
    CHECK(resolvedObject.world.values[12] == doctest::Approx(0.5f));
    CHECK(resolvedObject.world.values[13] == doctest::Approx(0.25f));
    CHECK(resolvedObject.worldBounds.valid());
    CHECK(resolvedObject.lightLayerMask == 0x00ffU);
    CHECK(resolvedObject.layer == 3);
    CHECK(resolvedObject.shadowCastingMode == hbg::render::ShadowCastingMode::Off);
    CHECK_FALSE(resolvedObject.receiveShadows);
    CHECK_FALSE(resolvedObject.staticShadowCaster);
    REQUIRE(resolvedObject.morphWeights.size() == 1);
    CHECK(resolvedObject.morphWeights[0] == doctest::Approx(0.75f));
    CHECK(resolvedObject.skinIndex == 0);
    REQUIRE(scene->skins.size() == 1);
    REQUIRE(scene->nodes.size() == 2);
    REQUIRE(scene->skins[0].joints.size() == 2);
    CHECK(scene->skins[0].joints[0] == 0);
    CHECK(scene->skins[0].joints[1] == 1);
    CHECK(scene->skins[0].inverseBindMatrices.size() == 2);
    CHECK(scene->nodes[0].hasMatrix);
    CHECK(scene->nodes[0].matrix.values[13] == doctest::Approx(0.5f));
    CHECK(scene->nodes[1].matrix.values[13] == doctest::Approx(-0.5f));

    const entt::entity lightEntity = resolveRegistry.create();
    hbn::LocalTransform lightTransform;
    lightTransform.position = hbn::Vec3(0.0f, 1.0f, 2.0f);
    resolveRegistry.emplace<hbn::LocalTransform>(lightEntity, lightTransform);
    hbn::Light light;
    light.type = hbn::LightType::Spot;
    light.cookie = textureHandle.guid;
    light.cookieMode = hbn::LightCookieMode::Clamp;
    light.cookieType = hbn::LightCookieType::Spot2D;
    light.shadow.dimmer = 0.5f;
    light.shadow.fadeDistance = 25.0f;
    resolveRegistry.emplace<hbn::Light>(lightEntity, light);
    REQUIRE(hbn::render::updateLocalToWorld(resolveRegistry, &error));

    hbn::scene::LightSyncSystem lightSync;
    lightSync.setAssetRegistry(&renderAssets);
    REQUIRE(lightSync.update(resolveWorld, *scene, &error));
    REQUIRE(scene->lights.size() == 1);
    const hbg::render::Light& resolvedLight = scene->lights.front();
    CHECK(lightSync.stats().cookies == 1);
    CHECK(resolvedLight.cookieMode == hbg::render::LightCookieMode::Clamp);
    CHECK(resolvedLight.cookieType == hbg::render::LightCookieType::Spot2D);
    CHECK(resolvedLight.cookieNativeWidth >= 2);
    CHECK(resolvedLight.cookieNativeHeight >= 2);
    CHECK_FALSE(resolvedLight.cookieNative.empty());
    CHECK(resolvedLight.shadow.dimmer == doctest::Approx(0.5f));
    CHECK(resolvedLight.shadow.fadeDistance == doctest::Approx(25.0f));
    CHECK(resolvedLight.world.values[12] == doctest::Approx(0.0f));
    CHECK(resolvedLight.world.values[13] == doctest::Approx(1.0f));
    CHECK(resolvedLight.world.values[14] == doctest::Approx(2.0f));
#endif

    REQUIRE(renderAssets.ensurePlaceholders(&error));
    CHECK(renderAssets.imageCount() == 3);
    CHECK(renderAssets.materialCount() == 2);
    CHECK(renderAssets.meshCount() == 2);
    REQUIRE(scene->materials.size() == 2);
    CHECK(scene->materials[1].baseColorTexture.imageIndex == 2);
    REQUIRE(scene->meshes.size() == 2);
    CHECK(scene->meshes[1].submeshes[0].materialIndex == 1);

    REQUIRE(renderAssets.resolveMeshView(0, 0, 0, &error));
    CHECK(*renderAssets.resolveMeshView(0, 0, 0, &error) == 0);
    const std::size_t baseMeshCount = scene->meshes.size();
    const auto meshView = renderAssets.resolveMeshView(0, 1, 0, &error);
    REQUIRE(meshView);
    CHECK(*meshView == baseMeshCount);
    CHECK(scene->meshes.size() == baseMeshCount + 1);
    REQUIRE(scene->meshes[*meshView].submeshes.size() == 1);
    CHECK(scene->meshes[*meshView].submeshes[0].materialIndex == 1);
    const auto repeatedView = renderAssets.resolveMeshView(0, 1, 0, &error);
    REQUIRE(repeatedView);
    CHECK(*repeatedView == *meshView);

    const std::array<std::uint32_t, 2> matchingMaterials{0, 0};
    const auto matchingView = renderAssets.resolveMeshView(0, matchingMaterials, &error);
    REQUIRE(matchingView);
    CHECK(*matchingView == 0);

    const std::array<std::uint32_t, 2> overriddenMaterials{1, 1};
    const std::size_t countBeforeSubmeshView = scene->meshes.size();
    const auto submeshView = renderAssets.resolveMeshView(0, overriddenMaterials, &error);
    REQUIRE(submeshView);
    CHECK(*submeshView == countBeforeSubmeshView);
    CHECK(scene->meshes.size() == countBeforeSubmeshView + 1);
    REQUIRE(scene->meshes[*submeshView].submeshes.size() == 2);
    CHECK(scene->meshes[*submeshView].submeshes[0].materialIndex == 1);
    CHECK(scene->meshes[*submeshView].submeshes[1].materialIndex == 1);
    const auto repeatedSubmeshView = renderAssets.resolveMeshView(0, overriddenMaterials, &error);
    REQUIRE(repeatedSubmeshView);
    CHECK(*repeatedSubmeshView == *submeshView);

    renderAssets.clear();
    CHECK(renderAssets.imageCount() == 0);
    CHECK(renderAssets.materialCount() == 0);
    CHECK(renderAssets.meshCount() == 0);
    CHECK(renderAssets.meshId(meshHandle.guid) == 0);
    CHECK_FALSE(renderAssets.meshIndex(meshHandle.guid));
    CHECK_FALSE(renderAssets.materialIndex(materialHandle.guid));
    CHECK_FALSE(renderAssets.imageIndex(textureHandle.guid));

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
    REQUIRE(renderAssets.meshIndex(meshHandle.guid));
    REQUIRE(renderAssets.materialIndex(materialHandle.guid));
    CHECK(*renderAssets.meshIndex(meshHandle.guid) == 0);
    CHECK(*renderAssets.materialIndex(materialHandle.guid) == 0);
    CHECK(scene->materials.size() == 1);
    CHECK(scene->materials[0].baseColorTexture.imageIndex == 0);

    service.release(materialHandle);
    service.release(meshHandle);
    service.release(spriteHandle);
    service.shutdown();
    CHECK(service.leaks());
    std::filesystem::remove_all(root, fsError);
#endif
}

#if defined(HBN_HAS_HBG)
TEST_CASE("camera sync writes prioritized ECS cameras into the render scene") {
    hbn::World world;
    entt::registry& registry = world.registry();

    const auto addCamera = [&](const char* name, const std::int32_t priority,
                               const hbn::CameraProjection projection, const hbn::Vec3& position) {
        const entt::entity entity = registry.create();
        hbn::Camera camera;
        camera.projection = projection;
        camera.priority = priority;
        camera.yfov = 0.9f + static_cast<float>(priority) * 0.01f;
        camera.aspect = 1.5f;
        camera.nearClip = 0.2f;
        camera.farClip = 250.0f;
        camera.xmag = projection == hbn::CameraProjection::Orthographic ? 2.0f : 0.9f;
        camera.ymag = projection == hbn::CameraProjection::Orthographic ? 3.0f : 0.9f;
        camera.clearColor =
            hbn::Vec4{0.1f + static_cast<float>(priority) * 0.01f, 0.2f, 0.3f, 1.0f};
        camera.cullingMask = priority == 10 ? 0x00000005U : 0x00000003U;
        registry.emplace<hbn::Camera>(entity, camera);
        registry.emplace<hbn::Name>(entity, hbn::Name{name});
        hbn::components::LocalToWorld transform;
        transform.value = hbn::Mat4::identity();
        transform.value.values[12] = position.x;
        transform.value.values[13] = position.y;
        transform.value.values[14] = position.z;
        registry.emplace<hbn::components::LocalToWorld>(entity, transform);
        return entity;
    };

    addCamera("secondary", 0, hbn::CameraProjection::Perspective, hbn::Vec3{1.0f, 2.0f, 3.0f});
    addCamera("main", 10, hbn::CameraProjection::Orthographic, hbn::Vec3{4.0f, 5.0f, 6.0f});
    const entt::entity untransformed = registry.create();
    registry.emplace<hbn::Camera>(untransformed);

    hbg::render::RenderScene scene;
    scene.cameras.emplace_back();
    hbn::scene::CameraSyncSystem sync;
    std::string error = "stale";
    REQUIRE(sync.update(world, scene, &error));
    CHECK(error.empty());
    CHECK(sync.stats().cameras == 3);
    CHECK(sync.stats().synced == 2);
    CHECK(sync.stats().skipped == 1);
    REQUIRE(scene.cameras.size() == 2);
    CHECK(scene.cameras[0].name == "main");
    CHECK(scene.cameras[0].projection == hbg::render::Camera::Projection::Orthographic);
    CHECK(scene.cameras[0].xmag == doctest::Approx(2.0f));
    CHECK(scene.cameras[0].ymag == doctest::Approx(3.0f));
    CHECK(scene.cameras[0].world.values[12] == doctest::Approx(4.0f));
    CHECK(scene.cameras[0].world.values[13] == doctest::Approx(5.0f));
    CHECK(scene.cameras[0].world.values[14] == doctest::Approx(6.0f));
    CHECK(scene.cameras[1].name == "secondary");
    CHECK(scene.cameras[1].projection == hbg::render::Camera::Projection::Perspective);
    CHECK(scene.cameras[1].world.values[14] == doctest::Approx(3.0f));

    REQUIRE(sync.cameraStates().size() == 2);
    CHECK(sync.cameraStates()[0].priority == 10);
    CHECK(sync.cameraStates()[1].priority == 0);
    const hbn::scene::CameraViewState* active = sync.activeCamera();
    REQUIRE(active != nullptr);
    CHECK(active->clearColor.x == doctest::Approx(0.2f));
    CHECK(active->clearColor.y == doctest::Approx(0.2f));
    CHECK(active->clearColor.z == doctest::Approx(0.3f));
    CHECK(active->cullingMask == 0x00000005U);
    CHECK(active->priority == 10);

    const hbn::PersistentId cineId =
        world.commands().create({}, [&registry](const entt::entity entity) {
            registry.emplace<hbn::Name>(entity, hbn::Name{"cine"});
        });
    world.commands().flush(registry);
    const float quarterTurn = 3.14159265358979323846f * 0.25f;
    hbn::camera::CameraFrame frame;
    frame.hasCamera = true;
    frame.camera = cineId;
    frame.priority = 30;
    frame.position = hbn::Vec3{7.0f, 8.0f, 9.0f};
    frame.rotation = hbn::Quat{0.0f, std::sin(quarterTurn), 0.0f, std::cos(quarterTurn)};
    frame.fieldOfView = 0.9f;
    frame.nearClip = 0.3f;
    frame.farClip = 120.0f;
    frame.orthographic = true;
    frame.orthographicSize = 4.0f;
    frame.aspect = 2.0f;
    frame.cullingMask = 0x00000022U;
    frame.clearColor = hbn::Vec4{0.4f, 0.5f, 0.6f, 1.0f};
    sync.setCameraFrame(frame);
    REQUIRE(sync.update(world, scene, &error));
    CHECK(sync.stats().cameras == 3);
    CHECK(sync.stats().synced == 3);
    CHECK(sync.stats().overrides == 1);
    REQUIRE(scene.cameras.size() == 3);
    CHECK(scene.cameras[0].name == "cine");
    CHECK(scene.cameras[0].projection == hbg::render::Camera::Projection::Orthographic);
    CHECK(scene.cameras[0].yfov == doctest::Approx(0.9f));
    CHECK(scene.cameras[0].aspect == doctest::Approx(2.0f));
    CHECK(scene.cameras[0].nearClip == doctest::Approx(0.3f));
    CHECK(scene.cameras[0].farClip == doctest::Approx(120.0f));
    CHECK(scene.cameras[0].xmag == doctest::Approx(8.0f));
    CHECK(scene.cameras[0].ymag == doctest::Approx(4.0f));
    CHECK(scene.cameras[0].world.values[12] == doctest::Approx(7.0f));
    CHECK(scene.cameras[0].world.values[13] == doctest::Approx(8.0f));
    CHECK(scene.cameras[0].world.values[14] == doctest::Approx(9.0f));
    CHECK(scene.cameras[0].world.values[2] == doctest::Approx(-1.0f));
    CHECK(scene.cameras[0].world.values[8] == doctest::Approx(1.0f));
    CHECK(scene.cameras[1].name == "main");
    REQUIRE(sync.cameraStates().size() == 3);
    CHECK(sync.cameraStates()[0].priority == 30);
    CHECK(sync.cameraStates()[0].cullingMask == 0x00000022U);
    CHECK(sync.cameraStates()[0].clearColor.x == doctest::Approx(0.4f));
    CHECK(sync.cameraStates()[1].priority == 10);
    active = sync.activeCamera();
    REQUIRE(active != nullptr);
    CHECK(active->cullingMask == 0x00000022U);

    sync.clearCameraFrame();
    REQUIRE(sync.update(world, scene, &error));
    CHECK(sync.stats().synced == 2);
    CHECK(sync.stats().overrides == 0);
    REQUIRE(scene.cameras.size() == 2);
    CHECK(scene.cameras[0].name == "main");

    hbn::World empty;
    REQUIRE(sync.update(empty, scene, &error));
    CHECK(sync.stats().cameras == 0);
    CHECK(sync.stats().synced == 0);
    CHECK(scene.cameras.empty());
    CHECK(sync.cameraStates().empty());
    CHECK(sync.activeCamera() == nullptr);
}

TEST_CASE("camera pipeline updates rigs before syncing the render scene") {
    hbn::World world;
    hbn::scene::CameraPipeline pipeline;
    pipeline.cameraService().setAspect(2.0f);

    const hbn::PersistentId rig = world.commands().create({}, [&world](const entt::entity entity) {
        hbn::LocalTransform transform;
        transform.position = hbn::Vec3{3.0f, 4.0f, 5.0f};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::camera::CameraRig camera;
        camera.priority = 42;
        camera.fieldOfView = 0.8f;
        camera.nearClip = 0.2f;
        camera.farClip = 90.0f;
        camera.cullingMask = 0x00000005U;
        camera.clearColor = hbn::Vec4{0.2f, 0.3f, 0.4f, 1.0f};
        world.registry().emplace<hbn::camera::CameraRig>(entity, camera);
        world.registry().emplace<hbn::Name>(entity, hbn::Name{"rig"});
    });
    world.commands().flush(world.registry());

    hbg::render::RenderScene scene;
    scene.cameras.emplace_back();
    std::string error = "stale";
    REQUIRE(pipeline.update(world, scene, 0.1f, &error));
    CHECK(error.empty());
    CHECK(pipeline.frame().hasCamera);
    CHECK(pipeline.frame().camera == rig);
    CHECK(pipeline.rigStats().active == 1);
    CHECK(pipeline.sync().stats().overrides == 1);
    REQUIRE(scene.cameras.size() == 1);
    CHECK(scene.cameras[0].name == "rig");
    CHECK(scene.cameras[0].yfov == doctest::Approx(0.8f));
    CHECK(scene.cameras[0].aspect == doctest::Approx(2.0f));
    CHECK(scene.cameras[0].world.values[12] == doctest::Approx(3.0f));
    CHECK(scene.cameras[0].world.values[13] == doctest::Approx(4.0f));
    CHECK(scene.cameras[0].world.values[14] == doctest::Approx(5.0f));
    CHECK(pipeline.sync().cameraStates()[0].cullingMask == 0x00000005U);
    CHECK(pipeline.sync().cameraStates()[0].clearColor.x == doctest::Approx(0.2f));

    world.commands().destroy(rig);
    world.commands().flush(world.registry());
    REQUIRE(pipeline.update(world, scene, 0.1f, &error));
    CHECK(error.empty());
    CHECK_FALSE(pipeline.frame().hasCamera);
    CHECK(pipeline.sync().stats().overrides == 0);
    CHECK(scene.cameras.empty());
}

TEST_CASE("light sync writes ECS lights into the render scene") {
    hbn::World world;
    entt::registry& registry = world.registry();

    const auto addLight = [&](const char* name, const hbn::Light& source,
                              const hbn::Vec3& position) {
        const entt::entity entity = registry.create();
        registry.emplace<hbn::Light>(entity, source);
        registry.emplace<hbn::Name>(entity, hbn::Name{name});
        hbn::components::LocalToWorld transform;
        transform.value = hbn::Mat4::identity();
        transform.value.values[12] = position.x;
        transform.value.values[13] = position.y;
        transform.value.values[14] = position.z;
        registry.emplace<hbn::components::LocalToWorld>(entity, transform);
        return entity;
    };

    hbn::Light sun;
    sun.type = hbn::LightType::Directional;
    sun.color = hbn::Vec3{1.0f, 0.8f, 0.7f};
    sun.intensity = 4.0f;
    sun.castShadows = true;
    sun.shadowConfigured = true;
    sun.lightLayerMask = 0xff00U;
    sun.shadow.dimmer = 0.75f;
    sun.shadow.fadeDistance = 200.0f;
    sun.shadow.nearPlane = 0.25f;
    sun.shadow.resolution = 1024;
    sun.shadow.updateMode = hbn::ShadowUpdateMode::OnDemand;
    sun.shadow.contactShadows = false;
    sun.shadow.softness = 0.8f;
    sun.shadow.blockerSamples = 8;
    sun.shadow.filterSamples = 12;
    addLight("sun", sun, hbn::Vec3{1.0f, 2.0f, 3.0f});

    hbn::Light spot;
    spot.type = hbn::LightType::Spot;
    spot.color = hbn::Vec3{0.2f, 0.4f, 0.9f};
    spot.intensity = 12.0f;
    spot.range = 30.0f;
    spot.innerConeAngle = 0.1f;
    spot.outerConeAngle = 0.5f;
    spot.areaShape = hbn::LightAreaShape::Disc;
    spot.areaWidth = 2.0f;
    spot.areaHeight = 3.0f;
    spot.areaShadowCone = 90.0f;
    addLight("spot", spot, hbn::Vec3{7.0f, 8.0f, 9.0f});

    const entt::entity untransformed = registry.create();
    registry.emplace<hbn::Light>(untransformed);

    hbg::render::RenderScene scene;
    scene.lights.emplace_back();
    hbn::scene::LightSyncSystem sync;
    std::string error = "stale";
    REQUIRE(sync.update(world, scene, &error));
    CHECK(error.empty());
    CHECK(sync.stats().lights == 3);
    CHECK(sync.stats().synced == 2);
    CHECK(sync.stats().skipped == 1);
    REQUIRE(scene.lights.size() == 2);

    const hbg::render::Light* syncedSun = nullptr;
    const hbg::render::Light* syncedSpot = nullptr;
    for (const hbg::render::Light& light : scene.lights) {
        if (light.name == "sun") {
            syncedSun = &light;
        } else if (light.name == "spot") {
            syncedSpot = &light;
        }
    }
    REQUIRE(syncedSun != nullptr);
    REQUIRE(syncedSpot != nullptr);
    CHECK(syncedSun->type == hbg::render::LightType::Directional);
    CHECK(syncedSun->color.x == doctest::Approx(1.0f));
    CHECK(syncedSun->color.y == doctest::Approx(0.8f));
    CHECK(syncedSun->intensity == doctest::Approx(4.0f));
    CHECK(syncedSun->castShadows);
    CHECK(syncedSun->lightLayerMask == 0xff00U);
    CHECK(syncedSun->world.values[12] == doctest::Approx(1.0f));
    CHECK(syncedSun->shadow.dimmer == doctest::Approx(0.75f));
    CHECK(syncedSun->shadow.fadeDistance == doctest::Approx(200.0f));
    CHECK(syncedSun->shadow.nearPlane == doctest::Approx(0.25f));
    CHECK(syncedSun->shadow.resolution == 1024);
    CHECK(syncedSun->shadow.updateMode == hbg::render::ShadowUpdateMode::OnDemand);
    CHECK_FALSE(syncedSun->shadow.contactShadows);
    CHECK(syncedSun->shadow.softness == doctest::Approx(0.8f));
    CHECK(syncedSun->shadow.blockerSamples == 8);
    CHECK(syncedSun->shadow.filterSamples == 12);
    CHECK(syncedSpot->type == hbg::render::LightType::Spot);
    CHECK(syncedSpot->range == doctest::Approx(30.0f));
    CHECK(syncedSpot->innerConeAngle == doctest::Approx(0.1f));
    CHECK(syncedSpot->outerConeAngle == doctest::Approx(0.5f));
    CHECK(syncedSpot->areaShape == hbg::render::LightAreaShape::Disc);
    CHECK(syncedSpot->areaWidth == doctest::Approx(2.0f));
    CHECK(syncedSpot->areaHeight == doctest::Approx(3.0f));
    CHECK(syncedSpot->areaShadowCone == doctest::Approx(90.0f));
    CHECK(syncedSpot->world.values[14] == doctest::Approx(9.0f));

    hbn::World empty;
    REQUIRE(sync.update(empty, scene, &error));
    CHECK(sync.stats().lights == 0);
    CHECK(scene.lights.empty());
}

#if defined(HBN_HAS_PARCEL)
TEST_CASE("light sync bakes Cookie and IES assets from the render registry") {
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_light_asset_pack";
    std::filesystem::remove_all(root, fsError);
    const std::filesystem::path project = root / "project";
    const std::filesystem::path cooked = project / "cooked";
    const std::filesystem::path output = root / "build";
    std::filesystem::create_directories(cooked);

    parcel::assets::TypeRegistry registry;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(registry));

    parcel::assets::TextureAsset texture;
    texture.format = parcel::assets::TextureFormat::RGBA8;
    texture.mip_count = 2;
    parcel::assets::TextureMip mip;
    mip.width = 2;
    mip.height = 2;
    mip.row_pitch = 8;
    mip.data.assign(16, std::byte{128});
    texture.mips.push_back(std::move(mip));
    parcel::assets::TextureMip tail;
    tail.width = 1;
    tail.height = 1;
    tail.row_pitch = 4;
    tail.data.assign(4, std::byte{64});
    texture.mips.push_back(std::move(tail));
    const parcel::core::AssetGuid textureGuid = GuidFrom("cookie");
    const auto textureBytes = parcel::assets::EncodeAssetBytes(texture, registry);
    REQUIRE(textureBytes);
    const std::string textureAddress = "textures/" + textureGuid.ToHex() + ".prca";
    WriteFile(cooked / "textures" / (textureGuid.ToHex() + ".prca"), textureBytes.Value());

    parcel::assets::IesProfileAsset ies;
    ies.name = "spot.ies";
    ies.vertical_angles = {0.0f, 90.0f};
    ies.horizontal_angles = {0.0f};
    ies.values = {1.0f, 0.25f};
    const parcel::core::AssetGuid iesGuid = GuidFrom("ies");
    const auto iesBytes = parcel::assets::EncodeAssetBytes(ies, registry);
    REQUIRE(iesBytes);
    const std::string iesAddress = "ies/" + iesGuid.ToHex() + ".prca";
    WriteFile(cooked / "ies" / (iesGuid.ToHex() + ".prca"), iesBytes.Value());

    parcel::pack::PackConfig packConfig;
    packConfig.project_root = ToUtf8(project);
    packConfig.cooked_root = ToUtf8(cooked);
    packConfig.output_root = ToUtf8(output);
    packConfig.package_name = "hbn_light_asset_pack";
    packConfig.package_version = "1.0.0";
    packConfig.target = "windows";
    packConfig.jobs = 1;
    for (const auto& [name, path] : std::array<std::tuple<const char*, const char*>, 2>{
             std::tuple{"textures", "textures"}, std::tuple{"ies", "ies"}}) {
        parcel::pack::CollectorConfig collector;
        collector.name = name;
        collector.type = parcel::pack::CollectorType::Main;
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
    const hbn::asset::AssetHandle textureHandle =
        service.load(textureAddress, hbn::asset::AssetKind::Texture);
    const hbn::asset::AssetHandle iesHandle =
        service.load(iesAddress, hbn::asset::AssetKind::IesProfile);
    REQUIRE(textureHandle.valid());
    REQUIRE(iesHandle.valid());
    for (int frame = 0; frame < 2000; ++frame) {
        service.update(1.0);
        if (service.ready(textureHandle) && service.ready(iesHandle)) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    REQUIRE(service.ready(textureHandle));
    REQUIRE(service.ready(iesHandle));

    hbn::asset::RenderAssetRegistry assets;
    REQUIRE(assets.addTexture(service, textureHandle, &error));
    REQUIRE(assets.addIesProfile(service, iesHandle, &error));
    const auto residency = assets.textureResidency().info(textureHandle.guid);
    REQUIRE(residency.has_value());
    CHECK(residency->mipCount == 2);
    REQUIRE(assets.lightCookie(textureHandle.guid).has_value());
    REQUIRE(assets.lightIes(iesHandle.guid) != nullptr);

    hbn::World world;
    entt::registry& worldRegistry = world.registry();
    const entt::entity lightEntity = worldRegistry.create();
    hbn::Light light;
    light.type = hbn::LightType::Spot;
    light.cookie = textureHandle.guid;
    light.cookieMode = hbn::LightCookieMode::Clamp;
    light.cookieType = hbn::LightCookieType::Spot2D;
    light.cookieScale = {0.5f, 0.75f};
    light.cookieOffset = {0.1f, 0.2f};
    light.ies = iesHandle.guid;
    light.hasIes = true;
    worldRegistry.emplace<hbn::Light>(lightEntity, light);
    hbn::components::LocalToWorld transform;
    worldRegistry.emplace<hbn::components::LocalToWorld>(lightEntity, transform);

    hbg::render::RenderScene scene;
    hbn::scene::LightSyncSystem sync;
    sync.setAssetRegistry(&assets);
    REQUIRE(sync.update(world, scene, &error));
    CHECK(error.empty());
    REQUIRE(scene.lights.size() == 1);
    const hbg::render::Light& synced = scene.lights.front();
    CHECK(sync.stats().cookies == 1);
    CHECK(sync.stats().ies == 1);
    CHECK(sync.stats().missingAssets == 0);
    CHECK(synced.cookieMode == hbg::render::LightCookieMode::Clamp);
    CHECK(synced.cookieType == hbg::render::LightCookieType::Spot2D);
    CHECK(synced.cookieScale.x == doctest::Approx(0.5f));
    CHECK(synced.cookieOffset.y == doctest::Approx(0.2f));
    CHECK(synced.cookieSamples[0] == doctest::Approx(128.0f / 255.0f).epsilon(1.0e-3));
    CHECK(synced.cookieNativeWidth == 8);
    CHECK(synced.cookieNativeHeight == 8);
    REQUIRE(synced.cookieNative.size() == 64);
    CHECK(synced.cookieNative[0] == doctest::Approx(128.0f / 255.0f).epsilon(1.0e-3));
    CHECK(synced.hasIes);
    CHECK(synced.iesSamples[0] == doctest::Approx(1.0f));
    CHECK(synced.iesSamples[7] == doctest::Approx(0.25f));
    CHECK(synced.iesCut == doctest::Approx(0.0f).epsilon(1.0e-6));

    assets.clear();
    service.release(textureHandle);
    service.release(iesHandle);
    service.shutdown();
    CHECK(service.leaks());
    std::filesystem::remove_all(root, fsError);
}
#endif
#endif
