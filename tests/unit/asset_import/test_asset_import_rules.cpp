#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>

#include <hbn/asset_import/asset_import.hpp>

namespace {

using hbn::asset_import::ApplyImportRulesResult;
using hbn::asset_import::ImportRules;
using hbn::asset_import::ImportSetting;
using hbn::asset_import::ImportSettingOrigin;
using hbn::asset_import::ImportSettingsResult;

constexpr std::string_view kRulesText = R"({
  "schema": 1,
  "defaults": {
    "texture": { "sRGB": true, "generateMips": true, "compression": "auto" }
  },
  "rules": [
    {
      "match": "Textures/**/*.png",
      "importer": "texture",
      "settings": { "compression": "bc7", "compressionQuality": "best" }
    },
    {
      "match": "Textures/UI/**/*",
      "importer": "texture",
      "settings": { "format": "rgba8", "compression": "none", "sRGB": true }
    },
    {
      "match": "Textures/UI/**/*.png",
      "importer": "texture",
      "settings": { "compression": "bc5" }
    },
    {
      "match": "UI/**/*",
      "importer": "texture",
      "settings": { "format": "rgba8", "compression": "none", "sRGB": true }
    }
  ]
})";

constexpr std::string_view kMetaText = R"({
  "version": 1,
  "sourceGuid": "0123456789abcdef0123456789abcdef",
  "importer": "texture",
  "importerVersion": 3,
  "settings": {
    "compression": "none",
    "customSetting": { "preserve": true }
  },
  "assets": [],
  "dependencies": [],
  "customTopLevel": { "preserve": true }
})";

class TempDirectory {
  public:
    TempDirectory() {
        static std::atomic<std::uint64_t> counter{0};
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
                ("hbn_asset_import_rules_" + std::to_string(stamp) + "_" +
                 std::to_string(counter.fetch_add(1)));
        std::filesystem::create_directories(path_);
    }

    ~TempDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    TempDirectory(const TempDirectory&) = delete;
    TempDirectory& operator=(const TempDirectory&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

  private:
    std::filesystem::path path_;
};

void WriteText(const std::filesystem::path& path, std::string_view text) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
}

const ImportSetting* FindSetting(const ImportSettingsResult& result, std::string_view name) {
    for (const ImportSetting& setting : result.settings) {
        if (setting.name == name) {
            return &setting;
        }
    }
    return nullptr;
}

} // namespace

TEST_CASE("import rules resolve defaults and overlapping globs") {
    if (!hbn::asset_import::capabilities().importRules) {
        return;
    }

    const ImportRules rules = hbn::asset_import::parseImportRules(kRulesText);
    REQUIRE(rules.ok());
    CHECK(rules.schema == 1);
    CHECK(rules.defaults.size() == 1);
    CHECK(rules.rules.size() == 4);

    const ImportSettingsResult hero =
        hbn::asset_import::resolveImportSettings(rules, "Textures/Hero.png", "texture");
    REQUIRE(hero.ok());
    REQUIRE(hero.matchedRuleIndex.has_value());
    CHECK(*hero.matchedRuleIndex == 0);
    CHECK(hero.matchedRule == "Textures/**/*.png");
    const ImportSetting* hero_compression = FindSetting(hero, "compression");
    const ImportSetting* hero_quality = FindSetting(hero, "compressionQuality");
    const ImportSetting* hero_srgb = FindSetting(hero, "sRGB");
    REQUIRE(hero_compression != nullptr);
    REQUIRE(hero_quality != nullptr);
    REQUIRE(hero_srgb != nullptr);
    CHECK(hero_compression->valueJson == "\"bc7\"");
    CHECK(hero_compression->origin == ImportSettingOrigin::Rule);
    CHECK(hero_quality->valueJson == "\"best\"");
    CHECK(hero_quality->origin == ImportSettingOrigin::Rule);
    CHECK(hero_srgb->valueJson == "true");
    CHECK(hero_srgb->origin == ImportSettingOrigin::Default);

    const ImportSettingsResult icon =
        hbn::asset_import::resolveImportSettings(rules, "Textures/UI/Icon.png", "texture");
    REQUIRE(icon.ok());
    REQUIRE(icon.matchedRuleIndex.has_value());
    CHECK(*icon.matchedRuleIndex == 2);
    CHECK(icon.matchedRule == "Textures/UI/**/*.png");
    const ImportSetting* icon_format = FindSetting(icon, "format");
    const ImportSetting* icon_compression = FindSetting(icon, "compression");
    const ImportSetting* icon_quality = FindSetting(icon, "compressionQuality");
    const ImportSetting* icon_srgb = FindSetting(icon, "sRGB");
    REQUIRE(icon_format != nullptr);
    REQUIRE(icon_compression != nullptr);
    REQUIRE(icon_quality != nullptr);
    REQUIRE(icon_srgb != nullptr);
    CHECK(icon_format->valueJson == "\"rgba8\"");
    CHECK(icon_format->origin == ImportSettingOrigin::Rule);
    CHECK(icon_compression->valueJson == "\"bc5\"");
    CHECK(icon_compression->origin == ImportSettingOrigin::Rule);
    CHECK(icon_quality->valueJson == "\"best\"");
    CHECK(icon_srgb->valueJson == "true");

    const ImportSettingsResult button =
        hbn::asset_import::resolveImportSettings(rules, "UI/Button.png", "texture");
    REQUIRE(button.ok());
    REQUIRE(button.matchedRuleIndex.has_value());
    CHECK(*button.matchedRuleIndex == 3);
    const ImportSetting* button_format = FindSetting(button, "format");
    REQUIRE(button_format != nullptr);
    CHECK(button_format->valueJson == "\"rgba8\"");
}

TEST_CASE("import rules apply meta overrides and preserve unknown fields") {
    if (!hbn::asset_import::capabilities().importRules) {
        return;
    }

    TempDirectory temp;
    const std::filesystem::path meta_path = temp.path() / "Textures" / "Hero.png.parcelmeta";
    std::string error;
    REQUIRE(hbn::asset_import::writeMetaFile(meta_path.string(), kMetaText, &error));
    CHECK(error.empty());

    const std::filesystem::path rules_path = temp.path() / "asset_import_rules.json";
    WriteText(rules_path, kRulesText);
    const ImportRules rules = hbn::asset_import::loadImportRules(rules_path.string());
    REQUIRE(rules.ok());
    const ApplyImportRulesResult applied = hbn::asset_import::applyImportRulesToMetaFile(
        rules, meta_path.string(), "Textures/Hero.png", "texture");
    REQUIRE(applied.ok());
    CHECK(applied.settings.ok());
    REQUIRE(applied.settings.matchedRuleIndex.has_value());
    CHECK(*applied.settings.matchedRuleIndex == 0);

    const ImportSetting* compression = FindSetting(applied.settings, "compression");
    const ImportSetting* quality = FindSetting(applied.settings, "compressionQuality");
    const ImportSetting* custom_setting = FindSetting(applied.settings, "customSetting");
    REQUIRE(compression != nullptr);
    REQUIRE(quality != nullptr);
    REQUIRE(custom_setting != nullptr);
    CHECK(compression->valueJson == "\"none\"");
    CHECK(compression->origin == ImportSettingOrigin::Meta);
    CHECK(quality->valueJson == "\"best\"");
    CHECK(quality->origin == ImportSettingOrigin::Rule);
    CHECK(custom_setting->origin == ImportSettingOrigin::Meta);

    const hbn::asset_import::MetaDocument document =
        hbn::asset_import::readMetaFile(meta_path.string());
    REQUIRE(document.summary.valid);
    CHECK(document.text.find("customTopLevel") != std::string::npos);
    CHECK(document.text.find("customSetting") != std::string::npos);
    CHECK(document.text.find("\"none\"") != std::string::npos);
    CHECK(document.text.find("\"bc5\"") == std::string::npos);
}

TEST_CASE("import rules reject malformed configuration") {
    if (!hbn::asset_import::capabilities().importRules) {
        return;
    }

    CHECK_FALSE(hbn::asset_import::parseImportRules("{").ok());
    CHECK_FALSE(hbn::asset_import::parseImportRules(R"({"schema":2})").ok());
    CHECK_FALSE(hbn::asset_import::parseImportRules(R"({"defaults":{"texture":[]}})").ok());
    CHECK_FALSE(hbn::asset_import::parseImportRules(R"({"rules":[{"settings":{}}]})").ok());
}

TEST_CASE("import rules report the stub backend") {
    if (hbn::asset_import::capabilities().importRules) {
        return;
    }

    CHECK_FALSE(hbn::asset_import::parseImportRules("{}").ok());
    CHECK_FALSE(hbn::asset_import::loadImportRules("missing.json").ok());
    CHECK_FALSE(hbn::asset_import::resolveImportSettings({}, "Textures/Hero.png", "texture").ok());
}
