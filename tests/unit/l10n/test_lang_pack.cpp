#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "lang_pack.hpp"

#include "../../support/unique_temp_path.hpp"

#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/json.hpp>
#include <parcel/assets/raw_file_asset.hpp>
#include <parcel/assets/serializers.hpp>
#include <parcel/assets/texture_asset.hpp>
#include <parcel/core/guid.hpp>
#include <parcel/core/hash.hpp>
#include <parcel/pack/pack.hpp>
#include <parcel/serialize/manifest.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

namespace fs = std::filesystem;

std::string ToUtf8(const fs::path& path) {
    const std::u8string value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

parcel::core::AssetGuid GuidFrom(std::string_view name) {
    const parcel::core::Hash256 hash =
        parcel::core::Sha256("hbn.lang_pack.test:" + std::string(name));
    std::array<std::byte, 16> bytes{};
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        bytes[index] = static_cast<std::byte>(hash.bytes[index]);
    }
    return parcel::core::Guid128::FromBytes(std::span<const std::byte, 16>(bytes));
}

void WriteBytes(const fs::path& path, std::span<const std::byte> bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary);
    REQUIRE(file);
    file.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    REQUIRE(file);
}

void WriteText(const fs::path& path, std::string_view text) {
    WriteBytes(path, std::span<const std::byte>(reinterpret_cast<const std::byte*>(text.data()),
                                                text.size()));
}

std::string ReadText(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    REQUIRE(file);
    file.seekg(0, std::ios::end);
    const std::streampos end = file.tellg();
    REQUIRE(end >= 0);
    file.seekg(0, std::ios::beg);
    std::string text(static_cast<std::size_t>(end), '\0');
    if (!text.empty()) {
        file.read(text.data(), static_cast<std::streamsize>(text.size()));
        REQUIRE(file);
    }
    return text;
}

void WriteTga(const fs::path& path, const std::uint16_t width, const std::uint16_t height,
              std::span<const std::uint8_t> rgba) {
    std::vector<std::uint8_t> file(18, 0);
    file[2] = 2;
    file[12] = static_cast<std::uint8_t>(width);
    file[13] = static_cast<std::uint8_t>(width >> 8U);
    file[14] = static_cast<std::uint8_t>(height);
    file[15] = static_cast<std::uint8_t>(height >> 8U);
    file[16] = 32;
    file[17] = 8;
    for (std::size_t index = 0; index < rgba.size(); index += 4) {
        file.push_back(rgba[index + 2]);
        file.push_back(rgba[index + 1]);
        file.push_back(rgba[index]);
        file.push_back(rgba[index + 3]);
    }
    WriteBytes(path, std::span<const std::byte>(reinterpret_cast<const std::byte*>(file.data()),
                                                file.size()));
}

struct BaseAsset {
    std::string address;
    parcel::core::AssetGuid guid;
    std::string type;
};

struct Fixture {
    fs::path root;
    fs::path basePackage;
    fs::path resources;
    std::vector<BaseAsset> assets;
};

Fixture CreateFixture(const fs::path& root) {
    std::error_code fsError;
    fs::remove_all(root, fsError);
    fs::create_directories(root);

    Fixture fixture;
    fixture.root = root;
    const fs::path project = root / "base" / "project";
    const fs::path cooked = root / "base" / "cooked";
    const fs::path output = root / "base" / "package";
    fs::create_directories(project);
    fs::create_directories(cooked);
    parcel::assets::TypeRegistry registry;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(registry));

    parcel::assets::RawFileAsset logo;
    logo.name = "logo.bin";
    constexpr std::string_view kBaseLogo = "base logo";
    logo.data.assign(reinterpret_cast<const std::byte*>(kBaseLogo.data()),
                     reinterpret_cast<const std::byte*>(kBaseLogo.data()) + kBaseLogo.size());
    const parcel::core::AssetGuid logoGuid = GuidFrom("logo");
    const auto logoBytes = parcel::assets::EncodeAssetBytes(logo, registry);
    REQUIRE(logoBytes);
    WriteBytes(cooked / (logoGuid.ToHex() + ".prca"), logoBytes.Value());

    parcel::assets::TextAsset timeline;
    timeline.name = "timeline.json";
    timeline.text = R"({"base":true})";
    const parcel::core::AssetGuid timelineGuid = GuidFrom("timeline");
    const auto timelineBytes = parcel::assets::EncodeAssetBytes(timeline, registry);
    REQUIRE(timelineBytes);
    WriteBytes(cooked / (timelineGuid.ToHex() + ".prca"), timelineBytes.Value());

    parcel::assets::TextureAsset icon;
    icon.format = parcel::assets::TextureFormat::RGBA8;
    icon.mip_count = 1;
    parcel::assets::TextureMip mip;
    mip.width = 1;
    mip.height = 1;
    mip.row_pitch = 4;
    mip.data = {std::byte{255}, std::byte{0}, std::byte{0}, std::byte{255}};
    icon.mips.push_back(std::move(mip));
    const parcel::core::AssetGuid iconGuid = GuidFrom("icon");
    const auto iconBytes = parcel::assets::EncodeAssetBytes(icon, registry);
    REQUIRE(iconBytes);
    WriteBytes(cooked / (iconGuid.ToHex() + ".prca"), iconBytes.Value());

    fixture.assets = {{"l10n/logo", logoGuid, "RawFileAsset"},
                      {"l10n/timeline", timelineGuid, "TextAsset"},
                      {"l10n/icon", iconGuid, "TextureAsset"}};

    parcel::pack::PackConfig pack;
    pack.project_root = ToUtf8(project);
    pack.cooked_root = ToUtf8(cooked);
    pack.output_root = ToUtf8(output);
    pack.package_name = "hbn_lang_base";
    pack.package_version = "1.0.0";
    pack.target = "windows";
    pack.jobs = 1;
    pack.use_source_path = false;
    pack.auto_collect_shaders = false;
    pack.clean_output = true;
    for (std::size_t index = 0; index < fixture.assets.size(); ++index) {
        parcel::pack::CollectorConfig collector;
        collector.name = "base_" + std::to_string(index);
        collector.type = parcel::pack::CollectorType::Main;
        collector.files = {fixture.assets[index].guid.ToHex() + ".prca"};
        collector.address_rule = parcel::pack::AddressRule::Address;
        collector.address = fixture.assets[index].address;
        collector.bundle = "base_" + std::to_string(index);
        collector.share = false;
        pack.collectors.push_back(std::move(collector));
    }
    const auto packed = parcel::pack::RunPack(pack);
    if (!packed) {
        MESSAGE("base pack failed: " << packed.GetError().ToString());
    }
    REQUIRE(packed);
    fixture.basePackage = packed.Value().output_directory;

    const fs::path localization = root / "localization";
    WriteBytes(localization / "Assets" / "en" / "logo.bin",
               std::span<const std::byte>(reinterpret_cast<const std::byte*>("localized logo"),
                                          sizeof("localized logo") - 1));
    WriteText(localization / "Assets" / "en" / "timeline.json", R"({"localized":true})");
    const std::array<std::uint8_t, 16> pixels{0,   255, 0, 255, 0,   0, 255, 255,
                                              255, 255, 0, 255, 255, 0, 255, 255};
    WriteTga(localization / "Assets" / "en" / "icon.tga", 2, 2, pixels);
    fixture.resources = localization / "resources.json";
    WriteText(fixture.resources, R"({
  "schema": 1,
  "resources": [
    {"address": "l10n/logo", "type": "image", "sources": {"en": "Assets/en/logo.bin"}},
    {"address": "l10n/timeline", "type": "timeline", "sources": {"en": "Assets/en/timeline.json"}},
    {"address": "l10n/icon", "type": "image", "sources": {"en": "Assets/en/icon.tga"}}
  ]
})");
    WriteText(localization / "catalog.json", R"({
  "schema": 1,
  "default": "zh-Hans",
  "locales": [
    {"tag": "en", "name": "English", "fallback": ["zh-Hans"],
     "fonts": ["fonts/NotoSans.ttf"]}
  ]
})");
    WriteText(localization / "en.json", R"({"z":"Zulu","hello":"Hello"})");
    return fixture;
}

hbn::lang_pack::BuildOptions MakeOptions(const Fixture& fixture) {
    hbn::lang_pack::BuildOptions options;
    options.basePackage = fixture.basePackage;
    options.resourcesFile = fixture.resources;
    options.outputRoot = fixture.root / "languages";
    options.locale = "en";
    options.engine = ">=0.9";
    options.baseUrl = "https://example.invalid/languages/{locale}";
    options.jobs = 1;
    return options;
}

} // namespace

TEST_CASE("language pack builder preserves base addresses and GUIDs") {
    const fs::path root = hbn::test::uniqueTempPath("hbn_lang_pack_builder");
    const Fixture fixture = CreateFixture(root);
    const hbn::lang_pack::BuildOptions options = MakeOptions(fixture);

    hbn::lang_pack::BuildReport report;
    std::string error;
    REQUIRE_MESSAGE(hbn::lang_pack::buildLanguagePack(options, report, &error), error);
    CHECK(report.packageName == "hbn_lang_en");
    CHECK(report.assets.size() == fixture.assets.size());
    CHECK(report.languageRoot == options.outputRoot / "en");
    CHECK(fs::is_regular_file(report.assetsRoot / "manifest.bytes"));
    CHECK_FALSE(fs::exists(report.languageRoot / "project"));
    CHECK_FALSE(fs::exists(report.languageRoot / "cooked"));
    CHECK(report.localeManifest == report.languageRoot / "locale.json");
    CHECK(report.translationTable == report.languageRoot / "l10n.json");
    CHECK(report.filesManifest == report.languageRoot / "files.json");
    CHECK(report.languagesManifest == options.outputRoot.parent_path() / "languages.json");
    CHECK(report.packSize > 0);

    const auto localeJson = parcel::assets::ParseJson(ReadText(report.localeManifest));
    REQUIRE(localeJson);
    const auto* tag = localeJson.Value().Find("tag");
    const auto* name = localeJson.Value().Find("name");
    const auto* version = localeJson.Value().Find("version");
    const auto* engine = localeJson.Value().Find("engine");
    const auto* fallback = localeJson.Value().Find("fallback");
    const auto* package = localeJson.Value().Find("package");
    const auto* rootField = localeJson.Value().Find("root");
    const auto* fonts = localeJson.Value().Find("fonts");
    REQUIRE(tag != nullptr);
    REQUIRE(name != nullptr);
    REQUIRE(version != nullptr);
    REQUIRE(engine != nullptr);
    REQUIRE(fallback != nullptr);
    REQUIRE(package != nullptr);
    REQUIRE(rootField != nullptr);
    REQUIRE(fonts != nullptr);
    CHECK(tag->string_value == "en");
    CHECK(name->string_value == "English");
    CHECK(version->string_value == "1.0.0");
    CHECK(engine->string_value == ">=0.9");
    CHECK(fallback->string_value == "zh-Hans");
    CHECK(package->string_value == "hbn_lang_en");
    CHECK(rootField->string_value == "assets");
    REQUIRE(fonts->array_value.size() == 1);
    CHECK(fonts->array_value.front().string_value == "fonts/NotoSans.ttf");

    const std::string tableText = ReadText(report.translationTable);
    const auto tableJson = parcel::assets::ParseJson(tableText);
    REQUIRE(tableJson);
    const auto* hello = tableJson.Value().Find("hello");
    REQUIRE(hello != nullptr);
    CHECK(hello->string_value == "Hello");
    CHECK(tableText.find("\"hello\"") < tableText.find("\"z\""));

    const auto filesJson = parcel::assets::ParseJson(ReadText(report.filesManifest));
    REQUIRE(filesJson);
    const auto* fileList = filesJson.Value().Find("files");
    REQUIRE(fileList != nullptr);
    bool sawLocale = false;
    bool sawTable = false;
    bool sawManifest = false;
    bool sawFilesManifest = false;
    for (const auto& file : fileList->array_value) {
        REQUIRE(file.IsObject());
        const auto* filePath = file.Find("path");
        const auto* fileSize = file.Find("size");
        const auto* sha256 = file.Find("sha256");
        REQUIRE(filePath != nullptr);
        REQUIRE(fileSize != nullptr);
        REQUIRE(sha256 != nullptr);
        CHECK(fileSize->number_value >= 0.0);
        CHECK(sha256->string_value.size() == 64U);
        if (filePath->string_value == "locale.json") {
            CHECK(fileSize->number_value ==
                  static_cast<double>(fs::file_size(report.localeManifest)));
            const auto digest = parcel::core::Sha256File(ToUtf8(report.localeManifest));
            REQUIRE(digest);
            CHECK(sha256->string_value == digest.Value().ToHex());
        }
        sawLocale = sawLocale || filePath->string_value == "locale.json";
        sawTable = sawTable || filePath->string_value == "l10n.json";
        sawManifest = sawManifest || filePath->string_value == "assets/manifest.bytes";
        sawFilesManifest = sawFilesManifest || filePath->string_value == "files.json";
    }
    CHECK(sawLocale);
    CHECK(sawTable);
    CHECK(sawManifest);
    CHECK_FALSE(sawFilesManifest);

    const auto languagesJson = parcel::assets::ParseJson(ReadText(report.languagesManifest));
    REQUIRE(languagesJson);
    const auto* defaultLocale = languagesJson.Value().Find("default");
    const auto* packs = languagesJson.Value().Find("packs");
    REQUIRE(defaultLocale != nullptr);
    REQUIRE(packs != nullptr);
    CHECK(defaultLocale->string_value == "zh-Hans");
    REQUIRE(packs->array_value.size() == 1);
    const auto& pack = packs->array_value.front();
    const auto* packTag = pack.Find("tag");
    const auto* packName = pack.Find("name");
    const auto* packVersion = pack.Find("version");
    const auto* baseUrl = pack.Find("baseUrl");
    const auto* packSize = pack.Find("size");
    REQUIRE(packTag != nullptr);
    REQUIRE(packName != nullptr);
    REQUIRE(packVersion != nullptr);
    REQUIRE(baseUrl != nullptr);
    REQUIRE(packSize != nullptr);
    CHECK(packTag->string_value == "en");
    CHECK(packName->string_value == "English");
    CHECK(packVersion->string_value == "1.0.0");
    CHECK(baseUrl->string_value == "https://example.invalid/languages/en");
    CHECK(packSize->number_value == static_cast<double>(report.packSize));

    auto languageManifest =
        parcel::serialize::LoadManifestFile(ToUtf8(report.assetsRoot / "manifest.bytes"), true);
    REQUIRE(languageManifest);
    CHECK(languageManifest.Value().PackageName() == "hbn_lang_en");
    for (const BaseAsset& expected : fixture.assets) {
        const auto* actual = languageManifest.Value().FindAssetByAddress(expected.address);
        REQUIRE(actual != nullptr);
        CHECK(actual->asset_guid == expected.guid);
        CHECK(actual->type_name == expected.type);
    }
    CHECK(parcel::pack::VerifyPackOutput(ToUtf8(report.assetsRoot)));

    hbn::lang_pack::BuildReport duplicate;
    CHECK_FALSE(hbn::lang_pack::buildLanguagePack(options, duplicate, &error));
    CHECK(error.find("already exists") != std::string::npos);

    hbn::lang_pack::BuildOptions forced = options;
    forced.force = true;
    CHECK(hbn::lang_pack::buildLanguagePack(forced, duplicate, &error));

    std::filesystem::remove_all(root);
}

TEST_CASE("language pack builder rejects missing localized sources") {
    const fs::path root = hbn::test::uniqueTempPath("hbn_lang_pack_builder_missing");
    const Fixture fixture = CreateFixture(root);
    hbn::lang_pack::BuildOptions options = MakeOptions(fixture);
    WriteText(fixture.resources, R"({
  "schema": 1,
  "resources": [
    {"address": "l10n/logo", "type": "image", "sources": {"en": "Assets/en/missing.bin"}}
  ]
})");

    hbn::lang_pack::BuildReport report;
    std::string error;
    CHECK_FALSE(hbn::lang_pack::buildLanguagePack(options, report, &error));
    CHECK(error.find("missing") != std::string::npos);
    CHECK_FALSE(fs::exists(options.outputRoot / "en"));

    std::filesystem::remove_all(root);
}

TEST_CASE("language pack builder rejects invalid translation metadata") {
    const fs::path root = hbn::test::uniqueTempPath("hbn_lang_pack_builder_metadata");
    const Fixture fixture = CreateFixture(root);
    hbn::lang_pack::BuildOptions options = MakeOptions(fixture);
    WriteText(fixture.root / "localization" / "en.json", R"({"hello": 1})");

    hbn::lang_pack::BuildReport report;
    std::string error;
    CHECK_FALSE(hbn::lang_pack::buildLanguagePack(options, report, &error));
    CHECK(error.find("must be a string") != std::string::npos);
    CHECK_FALSE(fs::exists(options.outputRoot / "en"));

    options.l10nFile = fixture.root / "missing.json";
    CHECK_FALSE(hbn::lang_pack::buildLanguagePack(options, report, &error));
    CHECK_MESSAGE(error.find("translation table is missing") != std::string::npos, error);
    CHECK_FALSE(fs::exists(options.outputRoot / "en"));

    std::filesystem::remove_all(root);
}