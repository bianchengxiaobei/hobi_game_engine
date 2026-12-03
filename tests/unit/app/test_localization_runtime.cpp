#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include <hbn/app/localization_runtime.hpp>
#include <hbn/asset/asset.hpp>
#include <hbn/l10n/localization.hpp>

#if defined(HBN_APP_TEST_HAS_LANG_PACK)
#include "lang_pack.hpp"
#endif

#if defined(HBN_APP_TEST_HAS_PARCEL)
#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/raw_file_asset.hpp>
#include <parcel/assets/serializers.hpp>
#include <parcel/core/hash.hpp>
#include <parcel/pack/pack.hpp>
#endif

namespace {

constexpr std::string_view kCatalog = R"json({
  "schema": 1,
  "default": "zh-Hans",
  "locales": [
    {"tag": "zh-Hans", "name": "简体中文"},
    {"tag": "en", "name": "English"},
    {"tag": "fr", "name": "Français"}
  ]
})json";

#if defined(HBN_APP_TEST_HAS_PARCEL)
hbn::asset::AssetGuid makeGuid(const std::uint8_t value) {
    hbn::asset::AssetGuid guid;
    guid.bytes[0] = value;
    guid.bytes[15] = static_cast<std::uint8_t>(value ^ 0x5aU);
    return guid;
}

struct PackedAsset {
    std::filesystem::path root;
    std::string address;
    hbn::asset::AssetGuid guid;
};

PackedAsset packBase(const std::filesystem::path& root) {
    const std::filesystem::path project = root / "project";
    const std::filesystem::path cooked = root / "cooked";
    const std::filesystem::path output = root / "build";
    std::filesystem::create_directories(project);
    std::filesystem::create_directories(cooked);

    parcel::assets::TypeRegistry registry;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(registry));
    parcel::assets::RawFileAsset raw;
    raw.name = "note.txt";
    const std::string text = "base note";
    raw.data.resize(text.size());
    for (std::size_t index = 0; index < text.size(); ++index) {
        raw.data[index] = static_cast<std::byte>(text[index]);
    }
    const auto encoded = parcel::assets::EncodeAssetBytes(raw, registry);
    REQUIRE(encoded);

    const hbn::asset::AssetGuid guid = makeGuid(51);
    parcel::core::AssetGuid parcelGuid;
    parcelGuid.bytes = guid.bytes;
    const std::filesystem::path cookedFile = cooked / (parcelGuid.ToHex() + ".prca");
    {
        std::ofstream file(cookedFile, std::ios::binary);
        REQUIRE(file);
        const std::vector<std::byte>& bytes = encoded.Value();
        file.write(reinterpret_cast<const char*>(bytes.data()),
                   static_cast<std::streamsize>(bytes.size()));
        REQUIRE(file);
    }

    parcel::pack::PackConfig pack;
    pack.project_root = project.string();
    pack.cooked_root = cooked.string();
    pack.output_root = output.string();
    pack.package_name = "hbn_app_l10n_base";
    pack.package_version = "1.0.0";
    pack.target = "windows";
    pack.jobs = 1;
    pack.use_source_path = false;
    pack.auto_collect_shaders = false;
    pack.clean_output = true;
    parcel::pack::CollectorConfig collector;
    collector.name = "note";
    collector.type = parcel::pack::CollectorType::Main;
    collector.files = {parcelGuid.ToHex() + ".prca"};
    collector.address_rule = parcel::pack::AddressRule::Address;
    collector.address = "text/note";
    collector.bundle = "note";
    collector.share = false;
    pack.collectors.push_back(std::move(collector));
    const auto packed = parcel::pack::RunPack(pack);
    if (!packed) {
        MESSAGE("app pack failed: " << packed.GetError().ToString());
    }
    REQUIRE(packed);
    return PackedAsset{std::filesystem::path(packed.Value().output_directory), "text/note", guid};
}
#endif

} // namespace

#if defined(HBN_APP_TEST_HAS_LANG_PACK) && defined(HBN_APP_TEST_HAS_PARCEL)
TEST_CASE("localization runtime switches packs and restores state on failure") {
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_app_localization_runtime";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root);

    const PackedAsset base = packBase(root / "base");
    {
        std::filesystem::create_directories(root);
        std::ofstream note(root / "en_note.txt", std::ios::binary);
        REQUIRE(note);
        note << "localized note";
        REQUIRE(note);
    }
    {
        std::ofstream resources(root / "resources.json", std::ios::binary);
        REQUIRE(resources);
        resources
            << R"({"schema":1,"resources":[{"address":"text/note","type":"text","sources":{"en":"en_note.txt"}}]})";
        REQUIRE(resources);
    }

    hbn::lang_pack::BuildOptions options;
    options.basePackage = base.root;
    options.resourcesFile = root / "resources.json";
    options.outputRoot = root / "languages";
    options.locale = "en";
    options.name = "English";
    options.jobs = 1;
    hbn::lang_pack::BuildReport packReport;
    std::string error;
    REQUIRE_MESSAGE(hbn::lang_pack::buildLanguagePack(options, packReport, &error), error);

    hbn::asset::AssetConfig config;
    config.packageName = "hbn_app_l10n_base";
    config.root = base.root.string();
    config.workerThreads = 1;
    hbn::asset::AssetService assets;
    REQUIRE(assets.initialize(config, &error));

    hbn::l10n::LocalizationService text;
    REQUIRE(text.loadCatalog(kCatalog, &error));

    std::string order;
    std::size_t reloadUiCalls = 0;
    std::size_t reloadTimelineCalls = 0;
    std::size_t onLocaleChangedCalls = 0;
    bool failUi = false;
    hbn::app::LocaleSwitchCallbacks callbacks;
    callbacks.pauseInput = [&order] { order += "pauseInput;"; };
    callbacks.pauseAudio = [&order] { order += "pauseAudio;"; };
    callbacks.pauseTimeline = [&order] { order += "pauseTimeline;"; };
    callbacks.resumeTimeline = [&order] { order += "resumeTimeline;"; };
    callbacks.resumeAudio = [&order] { order += "resumeAudio;"; };
    callbacks.resumeInput = [&order] { order += "resumeInput;"; };
    callbacks.reloadUi = [&order, &reloadUiCalls, &failUi](std::string*) {
        order += "reloadUi;";
        ++reloadUiCalls;
        return !failUi;
    };
    callbacks.reloadTimeline = [&order, &reloadTimelineCalls](std::string*) {
        order += "reloadTimeline;";
        ++reloadTimelineCalls;
        return true;
    };
    callbacks.onLocaleChanged = [&order, &onLocaleChangedCalls] {
        order += "onLocaleChanged;";
        ++onLocaleChangedCalls;
    };

    hbn::app::LocalizationRuntime runtime;
    REQUIRE(runtime.initialize(assets, text, std::move(callbacks), &error));
    CHECK(runtime.state().locale == "zh-Hans");
    CHECK(runtime.state().installed);
    CHECK(runtime.state().active);

    const hbn::asset::LanguagePackMount mount{packReport.packageName,
                                              packReport.assetsRoot.string(), "en"};
    REQUIRE(assets.mountLanguagePack(mount, &error));

    REQUIRE(runtime.setLocale("en", &error));
    CHECK(error.empty());
    CHECK(assets.activeLanguagePack() == "en");
    CHECK(text.locale() == "en");
    CHECK(runtime.state().locale == "en");
    CHECK(runtime.state().installed);
    CHECK(runtime.state().active);
    CHECK(reloadUiCalls == 1);
    CHECK(reloadTimelineCalls == 1);
    CHECK(onLocaleChangedCalls == 1);
    CHECK(order == "pauseInput;pauseAudio;pauseTimeline;reloadUi;reloadTimeline;onLocaleChanged;"
                   "resumeTimeline;resumeAudio;resumeInput;");

    order.clear();
    reloadUiCalls = 0;
    reloadTimelineCalls = 0;
    onLocaleChangedCalls = 0;
    REQUIRE(runtime.setLocale("zh-Hans", &error));
    CHECK(error.empty());
    CHECK(assets.activeLanguagePack() == "");
    CHECK(text.locale() == "zh-Hans");
    CHECK(runtime.state().locale == "zh-Hans");
    CHECK(reloadUiCalls == 1);
    CHECK(reloadTimelineCalls == 1);
    CHECK(onLocaleChangedCalls == 1);

    order.clear();
    reloadUiCalls = 0;
    reloadTimelineCalls = 0;
    onLocaleChangedCalls = 0;
    failUi = true;
    error.clear();
    CHECK_FALSE(runtime.setLocale("en", &error));
    CHECK_FALSE(error.empty());
    CHECK(assets.activeLanguagePack() == "");
    CHECK(text.locale() == "zh-Hans");
    CHECK(runtime.state().locale == "zh-Hans");
    CHECK(runtime.state().installed);
    CHECK(runtime.state().active);
    CHECK_FALSE(runtime.state().error.empty());
    CHECK(reloadUiCalls >= 2);
    CHECK(reloadTimelineCalls >= 1);
    CHECK(onLocaleChangedCalls >= 1);

    order.clear();
    failUi = false;
    error.clear();
    CHECK_FALSE(runtime.setLocale("fr", &error));
    CHECK_FALSE(error.empty());
    CHECK(runtime.state().locale == "fr");
    CHECK_FALSE(runtime.state().installed);
    CHECK_FALSE(runtime.state().active);
    CHECK(order.empty());

    assets.shutdown();
    CHECK(assets.leaks());
    std::filesystem::remove_all(root, fsError);
}
#endif