#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <hbn/asset/asset.hpp>
#include <hbn/asset/language_pack.hpp>

#include <doctest/doctest.h>

#if defined(HBN_HAS_PARCEL)
#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/raw_file_asset.hpp>
#include <parcel/assets/serializers.hpp>
#include <parcel/core/hash.hpp>
#include <parcel/pack/pack.hpp>
#endif

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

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

hbn::asset::AssetGuid ToEngineGuid(const parcel::core::AssetGuid& guid) {
    hbn::asset::AssetGuid result;
    for (std::size_t index = 0; index < result.bytes.size(); ++index) {
        result.bytes[index] = guid.bytes[index];
    }
    return result;
}

void WriteFile(const std::filesystem::path& path, std::span<const std::byte> data) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary);
    REQUIRE(file);
    file.write(reinterpret_cast<const char*>(data.data()),
               static_cast<std::streamsize>(data.size()));
    REQUIRE(file);
}

void WriteText(const std::filesystem::path& path, std::string_view text) {
    WriteFile(path, std::span<const std::byte>(reinterpret_cast<const std::byte*>(text.data()),
                                               text.size()));
}

struct RawPackItem {
    std::string name;
    std::string guidSeed;
    std::vector<std::byte> data;
};

struct PackedRawAssets {
    std::filesystem::path root;
    std::vector<std::string> addresses;
    std::vector<hbn::asset::AssetGuid> guids;
};

PackedRawAssets PackRawAssets(const std::filesystem::path& root, std::string_view packageName,
                              const std::vector<RawPackItem>& items) {
    const std::filesystem::path project = root / "project";
    const std::filesystem::path cooked = project / "cooked";
    const std::filesystem::path output = root / "build";
    std::filesystem::create_directories(cooked);

    parcel::assets::TypeRegistry registry;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(registry));

    PackedRawAssets result;
    for (const RawPackItem& item : items) {
        parcel::assets::RawFileAsset raw;
        raw.name = item.name;
        raw.data = item.data;
        const parcel::core::AssetGuid guid = GuidFrom(item.guidSeed);
        const auto encoded = parcel::assets::EncodeAssetBytes(raw, registry);
        REQUIRE(encoded);
        const std::string address = "raw/" + guid.ToHex() + ".prca";
        WriteFile(cooked / "raw" / (guid.ToHex() + ".prca"), encoded.Value());
        result.addresses.push_back(address);
        result.guids.push_back(ToEngineGuid(guid));
    }

    parcel::pack::PackConfig packConfig;
    packConfig.project_root = ToUtf8(project);
    packConfig.cooked_root = ToUtf8(cooked);
    packConfig.output_root = ToUtf8(output);
    packConfig.package_name = std::string(packageName);
    packConfig.package_version = "1.0.0";
    packConfig.target = "windows";
    packConfig.jobs = 1;
    packConfig.build_bundle_type = 3;
    parcel::pack::CollectorConfig collector;
    collector.name = "raw";
    collector.type = parcel::pack::CollectorType::Main;
    collector.path = "raw";
    collector.address_rule = parcel::pack::AddressRule::AssetPath;
    collector.bundle = "raw";
    packConfig.collectors.push_back(collector);
    const auto packResult = parcel::pack::RunPack(packConfig);
    if (!packResult) {
        MESSAGE("pack failed: " << packResult.GetError().ToString());
    }
    REQUIRE(packResult);
    result.root = std::filesystem::path(packResult.Value().output_directory);
    return result;
}

} // namespace
#endif

TEST_CASE("language pack mount overrides and falls back") {
#if !defined(HBN_HAS_PARCEL)
    MESSAGE("Parcel runtime is unavailable");
#else
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_asset_language_pack";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root);

    const PackedRawAssets base =
        PackRawAssets(root / "base", "hbn_asset_lang_base",
                      {{"base-shared", "shared-guid", {std::byte{1}, std::byte{2}}},
                       {"base-only", "base-only-guid", {std::byte{3}, std::byte{4}}}});
    const PackedRawAssets language =
        PackRawAssets(root / "language", "hbn_asset_lang_en",
                      {{"language-shared", "shared-guid", {std::byte{9}, std::byte{8}}},
                       {"language-only", "language-only-guid", {std::byte{7}}}});
    REQUIRE(base.addresses.size() == 2);
    REQUIRE(language.addresses.size() == 2);
    REQUIRE(language.addresses.front() == base.addresses.front());

    hbn::asset::AssetConfig config;
    config.packageName = "hbn_asset_lang_base";
    config.root = base.root.string();
    config.workerThreads = 1;
    config.frameBudgetMs = 2.0;
    hbn::asset::AssetService service;
    std::string error;
    REQUIRE(service.initialize(config, &error));
    CHECK(service.assets().size() == 2);

    const auto readAll = [&service](std::string_view address, std::vector<std::byte>& out) {
        std::string readError;
        auto reader = service.openRaw(address, &readError);
        if (!reader) {
            return false;
        }
        out.resize(static_cast<std::size_t>(reader->size()));
        return out.empty() ||
               reader->read(0, std::span<std::byte>(out.data(), out.size()), &readError);
    };

    std::vector<std::byte> data;
    REQUIRE(readAll(base.addresses.front(), data));
    REQUIRE(data.size() == 2);
    CHECK(data[0] == std::byte{1});
    CHECK(data[1] == std::byte{2});
    REQUIRE(service.findByGuid(base.guids.front()).has_value());

    const hbn::asset::LanguagePackMount mount{"hbn_asset_lang_en", language.root.string(), "en"};
    REQUIRE(service.mountLanguagePack(mount, &error));
    CHECK(service.activeLanguagePack().empty());
    const auto mounted = service.mountedLanguagePacks();
    REQUIRE(mounted.size() == 1);
    CHECK(mounted.front().locale == "en");
    CHECK(mounted.front().root == language.root.string());
    CHECK_FALSE(service.mountLanguagePack(mount, &error));
    CHECK_FALSE(service.unmountLanguagePack("ja", &error));
    REQUIRE(readAll(base.addresses.front(), data));
    REQUIRE(data.size() == 2);
    CHECK(data[0] == std::byte{1});
    CHECK(data[1] == std::byte{2});

    REQUIRE(service.setActiveLanguagePack("en"));
    CHECK(service.activeLanguagePack() == "en");
    REQUIRE(readAll(base.addresses.front(), data));
    REQUIRE(data.size() == 2);
    CHECK(data[0] == std::byte{9});
    CHECK(data[1] == std::byte{8});
    REQUIRE(readAll(base.addresses.back(), data));
    REQUIRE(data.size() == 2);
    CHECK(data[0] == std::byte{3});
    CHECK(data[1] == std::byte{4});

    auto busyReader = service.openRaw(base.addresses.front(), &error);
    REQUIRE(busyReader);
    CHECK_FALSE(service.unmountLanguagePack("en", &error));
    CHECK(error.find("in use") != std::string::npos);
    busyReader.reset();

    hbn::asset::AssetHandle handle = service.load(base.addresses.front());
    REQUIRE(handle.valid());
    for (int frame = 0; frame < 2000 && !service.ready(handle); ++frame) {
        service.update(1.0);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    REQUIRE(service.ready(handle));
    const auto localizedBytes = service.bytes(handle);
    REQUIRE(localizedBytes.size() == 2);
    CHECK(localizedBytes[0] == std::byte{9});
    CHECK(localizedBytes[1] == std::byte{8});
    CHECK_FALSE(service.unmountLanguagePack("en", &error));
    service.release(handle);

    const auto sharedInfo = service.findByGuid(base.guids.front());
    REQUIRE(sharedInfo.has_value());
    CHECK(sharedInfo->address == base.addresses.front());
    const auto baseOnlyInfo = service.findByGuid(base.guids.back());
    REQUIRE(baseOnlyInfo.has_value());
    CHECK(baseOnlyInfo->address == base.addresses.back());
    CHECK(service.assets().size() == 3);
    CHECK(service.findByGuid(language.guids.back()).has_value());
    CHECK_FALSE(service.setActiveLanguagePack("ja"));
    CHECK(service.activeLanguagePack() == "en");

    REQUIRE(service.unmountLanguagePack("en", &error));
    CHECK(service.activeLanguagePack().empty());
    CHECK(service.mountedLanguagePacks().empty());
    CHECK_FALSE(service.findByGuid(language.guids.back()).has_value());
    CHECK(service.assets().size() == 2);
    REQUIRE(readAll(base.addresses.front(), data));
    REQUIRE(data.size() == 2);
    CHECK(data[0] == std::byte{1});
    CHECK(data[1] == std::byte{2});

    service.shutdown();
    CHECK(service.leaks());
    std::filesystem::remove_all(root, fsError);
#endif
}

TEST_CASE("language pack scan validates installed packs") {
#if !defined(HBN_HAS_PARCEL) || !defined(HBN_ASSET_TEST_L10N)
    MESSAGE("Parcel runtime or localization support is unavailable");
#else
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_asset_language_pack_scan";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root);

    const PackedRawAssets base =
        PackRawAssets(root / "package", "hbn_asset_scan_base",
                      {{"base-shared", "scan-shared", {std::byte{1}, std::byte{2}}},
                       {"base-only", "scan-base-only", {std::byte{3}}}});
    const std::filesystem::path packageRoot = root / "package";
    const std::filesystem::path baseAssets = packageRoot / "assets";
    std::filesystem::rename(base.root, baseAssets, fsError);
    REQUIRE_FALSE(fsError);

    const std::filesystem::path enPack = packageRoot / "languages" / "en";
    const PackedRawAssets en =
        PackRawAssets(enPack, "hbn_asset_scan_en",
                      {{"language-shared", "scan-shared", {std::byte{9}, std::byte{8}}}});
    std::filesystem::rename(en.root, enPack / "assets", fsError);
    REQUIRE_FALSE(fsError);
    REQUIRE(en.addresses.front() == base.addresses.front());

    WriteText(enPack / "locale.json",
              R"({"schema":1,"tag":"en","name":"English","version":"1.0.0","fallback":"zh-Hans",)"
              R"("package":"hbn_asset_scan_en","root":"assets","fonts":["fonts/NotoSans.ttf"]})");
    WriteText(enPack / "l10n.json", R"({"hello":"Hello"})");

    const std::filesystem::path jaPack = root / "userdata" / "languages" / "ja";
    const PackedRawAssets ja =
        PackRawAssets(jaPack, "hbn_asset_scan_ja", {{"ja-only", "scan-ja-only", {std::byte{4}}}});
    std::filesystem::rename(ja.root, jaPack / "assets", fsError);
    REQUIRE_FALSE(fsError);
    WriteText(jaPack / "locale.json",
              R"({"schema":1,"tag":"ja","name":"Japanese","version":"2.0.0",)"
              R"("package":"hbn_asset_scan_ja","root":"assets"})");
    WriteText(jaPack / "l10n.json", R"({"hello":"Konnichiwa"})");

    const std::array<hbn::asset::LanguagePackRoot, 2> roots{{
        {ToUtf8(packageRoot / "languages"), hbn::asset::LanguagePackSource::Package},
        {ToUtf8(root / "userdata" / "languages"), hbn::asset::LanguagePackSource::UserData},
    }};
    auto scan = hbn::asset::scanLanguagePacks(roots);
    REQUIRE(scan.installed.size() == 2);
    CHECK(scan.issues.empty());
    const auto* enInfo = scan.find("en");
    REQUIRE(enInfo != nullptr);
    CHECK(enInfo->name == "English");
    CHECK(enInfo->version == "1.0.0");
    CHECK(enInfo->fallback == "zh-Hans");
    CHECK(enInfo->package == "hbn_asset_scan_en");
    CHECK(enInfo->source == hbn::asset::LanguagePackSource::Package);
    CHECK(std::filesystem::path(enInfo->root).filename() == "assets");
    REQUIRE(enInfo->fonts.size() == 1);
    const auto* jaInfo = scan.find("ja");
    REQUIRE(jaInfo != nullptr);
    CHECK(jaInfo->source == hbn::asset::LanguagePackSource::UserData);

    hbn::asset::AssetConfig config;
    config.packageName = "hbn_asset_scan_base";
    config.root = baseAssets.string();
    config.workerThreads = 1;
    hbn::asset::AssetService service;
    std::string error;
    REQUIRE(service.initialize(config, &error));
    REQUIRE(service.mountLanguagePack(enInfo->mount(), &error));
    REQUIRE(service.setActiveLanguagePack("en"));
    auto reader = service.openRaw(base.addresses.front(), &error);
    REQUIRE(reader);
    std::vector<std::byte> data(static_cast<std::size_t>(reader->size()));
    REQUIRE(reader->read(0, std::span<std::byte>(data.data(), data.size()), &error));
    REQUIRE(data.size() == 2);
    CHECK(data[0] == std::byte{9});
    CHECK(data[1] == std::byte{8});
    reader.reset();
    service.shutdown();
    CHECK(service.leaks());

    std::filesystem::copy(enPack, root / "userdata" / "languages" / "en",
                          std::filesystem::copy_options::recursive, fsError);
    REQUIRE_FALSE(fsError);
    auto overridden = hbn::asset::scanLanguagePacks(roots);
    const auto* overriddenEn = overridden.find("en");
    REQUIRE(overriddenEn != nullptr);
    CHECK(overriddenEn->source == hbn::asset::LanguagePackSource::UserData);

    WriteText(packageRoot / "languages" / "bad-json" / "locale.json", "{");
    WriteText(packageRoot / "languages" / "bad-manifest" / "locale.json",
              R"({"schema":1,"tag":"bad-manifest","name":"Bad Manifest","package":)"
              R"("bad-manifest-pack","root":"assets"})");
    WriteText(packageRoot / "languages" / "bad-manifest" / "l10n.json", "{}");

    const std::filesystem::path badL10n = packageRoot / "languages" / "bad-l10n";
    WriteText(badL10n / "locale.json", R"({"schema":1,"tag":"bad-l10n","name":"Bad Table",)"
                                       R"("package":"hbn_asset_scan_en","root":"assets"})");
    WriteText(badL10n / "l10n.json", "{");
    std::filesystem::copy(enPack / "assets", badL10n / "assets",
                          std::filesystem::copy_options::recursive, fsError);
    REQUIRE_FALSE(fsError);

    const std::filesystem::path badPackage = packageRoot / "languages" / "bad-package";
    WriteText(badPackage / "locale.json", R"({"schema":1,"tag":"bad-package","name":"Bad Package",)"
                                          R"("package":"wrong-package","root":"assets"})");
    WriteText(badPackage / "l10n.json", "{}");
    std::filesystem::copy(enPack / "assets", badPackage / "assets",
                          std::filesystem::copy_options::recursive, fsError);
    REQUIRE_FALSE(fsError);

    WriteText(packageRoot / "languages" / "bad-root" / "locale.json",
              R"({"schema":1,"tag":"bad-root","name":"Bad Root",)"
              R"("package":"hbn_asset_scan_en","root":"../outside"})");
    WriteText(packageRoot / "languages" / "bad-root" / "l10n.json", "{}");
    WriteText(packageRoot / "languages" / "bad tag" / "locale.json", "{}");

    auto invalid = hbn::asset::scanLanguagePacks(roots);
    CHECK(invalid.installed.size() == 2);
    REQUIRE(invalid.issues.size() == 6);
    const auto* badJson = invalid.findIssue("bad-json");
    REQUIRE(badJson != nullptr);
    CHECK(badJson->error.find("invalid locale.json") != std::string::npos);
    const auto* badManifest = invalid.findIssue("bad-manifest");
    REQUIRE(badManifest != nullptr);
    CHECK(badManifest->error.find("manifest") != std::string::npos);
    const auto* badTable = invalid.findIssue("bad-l10n");
    REQUIRE(badTable != nullptr);
    CHECK(badTable->error.find("invalid l10n.json") != std::string::npos);
    const auto* badPackageIssue = invalid.findIssue("bad-package");
    REQUIRE(badPackageIssue != nullptr);
    CHECK(badPackageIssue->error.find("package name") != std::string::npos);
    const auto* badRoot = invalid.findIssue("bad-root");
    REQUIRE(badRoot != nullptr);
    CHECK(badRoot->error.find("relative path") != std::string::npos);
    const auto* badName = invalid.findIssue("bad tag");
    REQUIRE(badName != nullptr);
    CHECK(badName->error.find("directory name") != std::string::npos);

    std::filesystem::remove_all(root, fsError);
#endif
}
