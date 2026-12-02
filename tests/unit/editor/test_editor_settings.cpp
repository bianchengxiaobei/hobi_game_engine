#include <hbn/editor/editor_settings.hpp>

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

namespace {

std::filesystem::path temporarySettingsPath() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
           ("hbn-editor-settings-" + std::to_string(stamp) + ".ini");
}

} // namespace

TEST_CASE("editor settings round-trip and missing file") {
    const std::filesystem::path path = temporarySettingsPath();
    std::error_code error;
    std::filesystem::remove(path, error);

    hbn::editor::EditorSettings settings;
    bool found = true;
    REQUIRE(hbn::editor::loadEditorSettings(path.string(), settings, &found));
    CHECK_FALSE(found);
    CHECK(settings.language.empty());

    settings.language = "zh-Hans";
    REQUIRE(hbn::editor::saveEditorSettings(path.string(), settings));
    hbn::editor::EditorSettings loaded;
    REQUIRE(hbn::editor::loadEditorSettings(path.string(), loaded, &found));
    CHECK(found);
    CHECK(loaded.language == "zh-Hans");

    std::filesystem::remove(path, error);
}

TEST_CASE("editor settings ignore malformed and unknown entries") {
    const std::filesystem::path path = temporarySettingsPath();
    {
        std::ofstream output(path, std::ios::binary);
        REQUIRE(output.good());
        output << "\xEF\xBB\xBF# comment\n"
                  "unknown=value\n"
                  "broken line\n"
                  " editor-language = \"en\" \n"
                  "editor-language=zh_CN\n";
    }

    hbn::editor::EditorSettings settings;
    bool found = false;
    REQUIRE(hbn::editor::loadEditorSettings(path.string(), settings, &found));
    CHECK(found);
    CHECK(settings.language == "zh_CN");

    std::error_code error;
    std::filesystem::remove(path, error);
}

TEST_CASE("editor startup language precedence") {
    hbn::editor::EditorSettings settings;
    settings.language = "zh-Hans";

    hbn::editor::EditorLanguageResolution requested =
        hbn::editor::resolveEditorLanguage("en", settings, true, "zh-Hans");
    CHECK(requested.language == "en");
    CHECK_FALSE(requested.persist);

    hbn::editor::EditorLanguageResolution persisted =
        hbn::editor::resolveEditorLanguage({}, settings, true, "en");
    CHECK(persisted.language == "zh-Hans");
    CHECK_FALSE(persisted.persist);

    hbn::editor::EditorLanguageResolution system =
        hbn::editor::resolveEditorLanguage({}, {}, false, "zh-Hans");
    CHECK(system.language == "zh-Hans");
    CHECK(system.persist);
}