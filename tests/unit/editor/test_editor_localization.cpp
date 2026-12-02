#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <hbn/editor/editor_localization.hpp>

#include <doctest/doctest.h>

#include <string>

TEST_CASE("editor localization loads zh-Hans and preserves fallback") {
#if defined(HBN_EDITOR_TEST_HAS_L10N)
    std::string error;
    REQUIRE(hbn::editor::setEditorLanguage("zh-Hans", {}, &error));
    CHECK(error.empty());
    CHECK(std::string(hbn::editor::editorLanguage()) == "zh-Hans");
    CHECK(std::string(hbn::editor::tr("File")) == "文件");
    CHECK(std::string(hbn::editor::tr("New scene")) == "新建场景");
    CHECK(std::string(hbn::editor::tr("scene saved: demo")) == "场景已保存：demo");
    CHECK(hbn::editor::hasEditorTranslation("File"));
    CHECK(std::string(hbn::editor::tr("not a translation key")) == "not a translation key");
    CHECK(hbn::editor::trId("File", "file-menu") == "文件###file-menu");

    REQUIRE(hbn::editor::setEditorLanguage("en", {}, &error));
    CHECK(std::string(hbn::editor::editorLanguage()) == "en");
    CHECK(std::string(hbn::editor::tr("File")) == "File");
#else
    CHECK(true);
#endif
}

TEST_CASE("editor localization reports missing tables and falls back to English") {
#if defined(HBN_EDITOR_TEST_HAS_L10N)
    std::string error;
    CHECK_FALSE(hbn::editor::setEditorLanguage("zh-Hans", "missing-editor-l10n.json", &error));
    CHECK_FALSE(error.empty());
    CHECK(std::string(hbn::editor::editorLanguage()) == "en");
    CHECK(std::string(hbn::editor::tr("File")) == "File");
#else
    CHECK(true);
#endif
}