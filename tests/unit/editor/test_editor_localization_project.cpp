#include <hbn/editor/editor_localization_project.hpp>

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

#if defined(HBN_EDITOR_TEST_HAS_L10N)
namespace {

std::filesystem::path temporaryProjectRoot() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
           ("hbn-localization-project-" + std::to_string(stamp));
}

void writeFile(const std::filesystem::path& path, std::string_view text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    REQUIRE(output.good());
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
}

} // namespace
#endif

#if !defined(HBN_EDITOR_TEST_HAS_L10N)
TEST_CASE("localization project reports disabled support") {
    hbn::editor::LocalizationProject project;
    std::string error;
    CHECK_FALSE(project.load("localization", &error));
    CHECK_FALSE(error.empty());
}
#else

TEST_CASE("localization project loads and validates rows") {
    const std::filesystem::path root = temporaryProjectRoot();
    const std::filesystem::path localization = root / "localization";
    writeFile(localization / "catalog.json", R"json({
      "default": "en",
      "locales": [
        {"tag": "en", "name": "English"},
        {"tag": "zh-Hans", "name": "Chinese", "fallback": ["en"]}
      ]
    })json");
    writeFile(localization / "en.json", R"json({
      "title": "Title",
      "score": "Score {0}",
      "unused": "Unused"
    })json");
    writeFile(localization / "zh-Hans.json", R"json({
      "title": "\u6807\u9898",
      "score": "\u5206\u6570"
    })json");

    hbn::editor::LocalizationProject project;
    std::string error;
    REQUIRE(project.load(localization.string(), &error));
    CHECK(project.loaded());
    CHECK(project.defaultLocale() == "en");
    REQUIRE(project.locales().size() == 2U);
    REQUIRE(project.rows().size() == 3U);
    CHECK(project.rows()[0].key == "score");
    CHECK(project.rows()[1].key == "title");
    CHECK(project.rows()[2].key == "unused");

    const hbn::editor::LocalizationRow* score = project.findRow("score");
    REQUIRE(score != nullptr);
    REQUIRE(score->statuses.size() == 2U);
    CHECK(score->statuses[0] == hbn::editor::LocalizationStatus::Translated);
    CHECK(score->statuses[1] == hbn::editor::LocalizationStatus::PlaceholderMismatch);

    const hbn::editor::LocalizationRow* unused = project.findRow("unused");
    REQUIRE(unused != nullptr);
    CHECK(unused->statuses[1] == hbn::editor::LocalizationStatus::Missing);

    hbn::editor::LocalizationValidation validation;
    REQUIRE(project.validate(validation));
    CHECK(validation.missing == 1U);
    CHECK(validation.extra == 0U);
    CHECK(validation.placeholderMismatches == 1U);
    CHECK(validation.unusedKeys == 0U);

    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("localization project mutations support undo and redo") {
    const std::filesystem::path root = temporaryProjectRoot();
    const std::filesystem::path localization = root / "localization";
    writeFile(localization / "catalog.json", R"json({
      "default": "en",
      "locales": [
        {"tag": "en", "name": "English"},
        {"tag": "zh-Hans", "name": "Chinese"}
      ]
    })json");
    writeFile(localization / "en.json", R"json({"title": "Title"})json");
    writeFile(localization / "zh-Hans.json", R"json({"title": "T"})json");

    hbn::editor::LocalizationProject project;
    REQUIRE(project.load(localization.string()));
    REQUIRE(project.addKey("new.key"));
    const hbn::editor::LocalizationRow* added = project.findRow("new.key");
    REQUIRE(added != nullptr);
    REQUIRE(added->statuses.size() == 2U);
    CHECK(added->statuses[0] == hbn::editor::LocalizationStatus::Missing);
    CHECK(added->statuses[1] == hbn::editor::LocalizationStatus::Missing);
    CHECK(project.canUndo());
    REQUIRE(project.undo());
    CHECK(project.findRow("new.key") == nullptr);
    REQUIRE(project.redo());
    CHECK(project.findRow("new.key") != nullptr);

    REQUIRE(project.renameKey("title", "heading"));
    CHECK(project.findRow("title") == nullptr);
    CHECK(project.findRow("heading") != nullptr);
    REQUIRE(project.undo());
    CHECK(project.findRow("title") != nullptr);

    REQUIRE(project.copyDefaultTo("zh-Hans"));
    const hbn::editor::LocalizationRow* row = project.findRow("title");
    REQUIRE(row != nullptr);
    CHECK(row->statuses[1] == hbn::editor::LocalizationStatus::Translated);

    REQUIRE(project.removeKey("new.key"));
    CHECK(project.findRow("new.key") == nullptr);

    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("localization project saves stable files and scans RML usage") {
    const std::filesystem::path root = temporaryProjectRoot();
    const std::filesystem::path localization = root / "localization";
    writeFile(localization / "catalog.json", R"json({
      "default": "en",
      "locales": [
        {"tag": "en", "name": "English"},
        {"tag": "zh-Hans", "name": "Chinese"}
      ]
    })json");
    writeFile(localization / "en.json", R"json({"title": "Title", "unused": "Unused"})json");
    writeFile(localization / "zh-Hans.json", R"json({"title": "T"})json");
    writeFile(root / "ui" / "screen.rml",
              "<div data-l10n=\"title\">Title</div><div data-l10n='missing'>X</div>");

    hbn::editor::LocalizationProject project;
    REQUIRE(project.load(localization.string()));
    REQUIRE(project.scanRmlUsage(root.string()));
    CHECK(project.usageScanned());
    const hbn::editor::LocalizationRow* title = project.findRow("title");
    const hbn::editor::LocalizationRow* unused = project.findRow("unused");
    REQUIRE(title != nullptr);
    REQUIRE(unused != nullptr);
    CHECK(title->usedInRml);
    CHECK_FALSE(unused->usedInRml);

    hbn::editor::LocalizationValidation validation;
    REQUIRE(project.validate(validation));
    CHECK(validation.unusedKeys == 1U);

    REQUIRE(project.save());
    CHECK_FALSE(project.dirty());

    hbn::editor::LocalizationProject reloaded;
    REQUIRE(reloaded.load(localization.string()));
    REQUIRE(reloaded.findRow("title") != nullptr);
    REQUIRE(reloaded.findRow("unused") != nullptr);
    CHECK(reloaded.findRow("unused")->values[0] == "Unused");
    CHECK_FALSE(reloaded.dirty());

    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
}

#if defined(HBN_EDITOR_TEST_HAS_L10N) && defined(HBN_EDITOR_HAS_PARCEL_JSON)
TEST_CASE("localization project loads and saves resources") {
    const std::filesystem::path root = temporaryProjectRoot();
    const std::filesystem::path localization = root / "localization";
    writeFile(localization / "catalog.json", R"json({
      "default": "en",
      "locales": [
        {"tag": "en", "name": "English"},
        {"tag": "zh-Hans", "name": "Chinese"}
      ]
    })json");
    writeFile(localization / "en.json", "{}");
    writeFile(localization / "zh-Hans.json", "{}");
    writeFile(root / "Assets" / "en" / "logo.png", "png");
    writeFile(root / "Assets" / "zh-Hans" / "logo.png", "png");
    writeFile(root / "Assets" / "en" / "vo.ogg", "ogg");
    writeFile(root / "Assets" / "en" / "font.ttf", "font");
    writeFile(root / "Assets" / "en" / "cutscene.json", "{}");
    writeFile(localization / "resources.json", R"json({
      "schema": 1,
      "resources": [
        {"address": "ui/logo", "type": "image", "sources": {
          "en": "Assets/en/logo.png", "zh-Hans": "Assets/zh-Hans/logo.png"}},
        {"address": "audio/vo", "type": "audio", "sources": {
          "en": "Assets/en/vo.ogg"}},
        {"address": "timelines/cutscene", "type": "timeline", "sources": {
          "en": "Assets/en/cutscene.json", "zh-Hans": "Assets/zh-Hans/missing.json"}},
        {"address": "fonts/main", "type": "font", "sources": {
          "en": "Assets/en/font.ttf"}}
      ]
    })json");

    hbn::editor::LocalizationProject project;
    std::string error;
    REQUIRE(project.load(localization.string(), &error));
    REQUIRE(project.loadResources(root.string(), &error));
    CHECK(project.resourcesLoaded());
    REQUIRE(project.resources().size() == 4U);
    CHECK(project.resources()[0].address == "ui/logo");
    CHECK(project.resources()[0].defaultSource == "Assets/en/logo.png");
    CHECK(project.resources()[0].statuses[0] == hbn::editor::LocalizationResourceStatus::Ok);
    CHECK(project.resources()[0].statuses[1] == hbn::editor::LocalizationResourceStatus::Ok);

    hbn::editor::LocalizationResourceValidation validation;
    REQUIRE(project.validateResources(validation));
    CHECK(validation.missingDefaults == 0U);
    CHECK(validation.missingSources == 1U);
    CHECK(validation.fallbackSources == 2U);
    CHECK(validation.unknownTypes == 0U);
    CHECK(validation.missingAddresses == 0U);
    REQUIRE(project.validateResources(
        validation, [](std::string_view address) { return address != "timelines/cutscene"; }));
    CHECK(validation.missingAddresses == 1U);

    const hbn::editor::LocalizationBuildOptions options{
        .toolPath = "hbn_lang_pack",
        .basePackage = "build/base",
        .outputRoot = "build/languages",
        .name = "English",
        .force = true,
    };
    const std::string command = project.buildCommand("en", options, &error);
    CHECK(error.empty());
    CHECK(command.find("hbn_lang_pack") != std::string::npos);
    CHECK(command.find("--base-package=") != std::string::npos);
    CHECK(command.find("--resources=") != std::string::npos);
    CHECK(command.find("--locale=en") != std::string::npos);
    CHECK(command.find("--output=") != std::string::npos);
    CHECK(command.find("--force") != std::string::npos);
    hbn::editor::LocalizationBuildOptions invalid = options;
    invalid.outputRoot.clear();
    CHECK(project.buildCommand("en", invalid, &error).empty());
    CHECK_FALSE(error.empty());

    REQUIRE(project.saveResources(&error));
    hbn::editor::LocalizationProject reloaded;
    REQUIRE(reloaded.load(localization.string(), &error));
    REQUIRE(reloaded.loadResources(root.string(), &error));
    REQUIRE(reloaded.resources().size() == 4U);
    CHECK(reloaded.resources()[1].sources[1].empty());

    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
}
#endif
#endif
