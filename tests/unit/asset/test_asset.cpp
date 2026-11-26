#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <hbn/asset/asset.hpp>
#include <hbn/asset/render_assets.hpp>
#include <hbn/scene/camera_pipeline.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_resolve.hpp>
#include <hbn/world/world.hpp>

#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <thread>
#include <tuple>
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
#include <parcel/assets/texture_asset.hpp>
#include <parcel/core/hash.hpp>
#include <parcel/pack/pack.hpp>
#include <parcel/serialize/manifest.hpp>
#endif

#if defined(HBN_HAS_HBG)
#include <hbn/camera/camera.hpp>
#include <hbn/components/render.hpp>
#include <hbn/scene/render_sync.hpp>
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
    REQUIRE(renderAssets.imageIndex(textureHandle.guid));
    REQUIRE(renderAssets.materialIndex(materialHandle.guid));
    REQUIRE(renderAssets.meshIndex(meshHandle.guid));
    CHECK(*renderAssets.imageIndex(textureHandle.guid) == 0);
    CHECK(*renderAssets.materialIndex(materialHandle.guid) == 0);
    CHECK(*renderAssets.meshIndex(meshHandle.guid) == 0);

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
    scene->meshes[0].submeshes.push_back(scene->meshes[0].submeshes.front());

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

    REQUIRE(renderAssets.ensurePlaceholders(&error));
    CHECK(renderAssets.imageCount() == 2);
    CHECK(renderAssets.materialCount() == 2);
    CHECK(renderAssets.meshCount() == 2);
    REQUIRE(scene->materials.size() == 2);
    CHECK(scene->materials[1].baseColorTexture.imageIndex == 1);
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
    texture.mip_count = 1;
    parcel::assets::TextureMip mip;
    mip.width = 2;
    mip.height = 2;
    mip.row_pitch = 8;
    mip.data.assign(16, std::byte{128});
    texture.mips.push_back(std::move(mip));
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