#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <hbn/editor/editor_input_panel.hpp>

#include <filesystem>
#include <string>

namespace {

std::filesystem::path overridePath() {
    return std::filesystem::temp_directory_path() / "hbn_editor_input_panel_overrides.json";
}

} // namespace

TEST_CASE("editor input panel loads saves and resets overrides") {
    const std::filesystem::path overrides = overridePath();
    std::error_code code;
    std::filesystem::remove(overrides, code);

    hbn::editor::EditorInputPanel panel;
    std::string error;
    REQUIRE(panel.load({}, overrides.string(), &error));
    CHECK(panel.loaded());
    CHECK(panel.actions().size() >= 3U);

    const auto jumpBindings = panel.bindings("Jump");
    REQUIRE(!jumpBindings.empty());
    const std::string bindingId = jumpBindings.front().id;
    const std::string defaultPath = jumpBindings.front().path;

    panel.beginCapture("Jump", bindingId);
    CHECK(panel.captureActive());
    REQUIRE(panel.applyCapturedPath("<Keyboard>/enter", &error));
    CHECK_FALSE(panel.captureActive());
    CHECK(std::filesystem::is_regular_file(overrides));

    REQUIRE(panel.reload(&error));
    const auto reloaded = panel.bindings("Jump");
    REQUIRE(!reloaded.empty());
    CHECK(reloaded.front().path == "<Keyboard>/enter");

    REQUIRE(panel.resetBinding("Jump", bindingId, &error));
    REQUIRE(panel.reload(&error));
    const auto reset = panel.bindings("Jump");
    REQUIRE(!reset.empty());
    CHECK(reset.front().path == defaultPath);

    std::filesystem::remove(overrides, code);
}

TEST_CASE("editor input panel rejects capture without binding") {
    hbn::editor::EditorInputPanel panel;
    std::string error;
    REQUIRE(panel.load({}, overridePath().string(), &error));
    CHECK_FALSE(panel.applyCapturedPath("<Keyboard>/space", &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(panel.captureActive());
}
