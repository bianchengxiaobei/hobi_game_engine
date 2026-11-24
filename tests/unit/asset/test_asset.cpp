#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <hbn/asset/asset.hpp>

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#if defined(HBN_HAS_PARCEL)
#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/raw_file_asset.hpp>
#include <parcel/assets/serializers.hpp>
#include <parcel/core/hash.hpp>
#include <parcel/pack/pack.hpp>
#include <parcel/serialize/manifest.hpp>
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
