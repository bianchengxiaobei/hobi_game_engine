#include <hbn/editor/editor_plugin_panel.hpp>

#include <doctest/doctest.h>

#include <string>
#include <utility>
#include <vector>

namespace {

hbn::editor::EditorPluginView makeView(std::string name, bool enabled = true) {
    hbn::editor::EditorPluginView view;
    view.name = std::move(name);
    view.version = "1.0.0";
    view.state = enabled ? "Active" : "Unloaded";
    view.enabled = enabled;
    view.canReload = enabled;
    return view;
}

} // namespace

TEST_CASE("editor plugin panel refreshes and reports actions") {
    bool loaded = false;
    bool refreshed = false;
    hbn::editor::EditorPluginActions actions;
    actions.refresh = [&refreshed]() {
        refreshed = true;
        std::vector<hbn::editor::EditorPluginView> views;
        views.push_back(makeView("hello"));
        views.push_back(makeView("disabled", false));
        return views;
    };
    actions.load = [&loaded](std::string_view name, std::string* error) {
        if (name == "hello") {
            loaded = true;
            return true;
        }
        if (error != nullptr) {
            *error = "unknown plugin";
        }
        return false;
    };
    actions.unload = [](std::string_view, std::string*) { return true; };
    actions.reload = [](std::string_view, std::string*) { return true; };
    actions.setEnabled = [](std::string_view, bool, std::string*) { return true; };

    hbn::editor::EditorPluginPanel panel(std::move(actions));
    panel.refresh();
    CHECK(refreshed);
    REQUIRE(panel.entries().size() == 2);
    CHECK(panel.entries()[0].name == "hello");
    CHECK(panel.entries()[1].enabled == false);

    std::string error;
    CHECK(panel.load("hello", &error));
    CHECK(loaded);
    CHECK(error.empty());
    CHECK(panel.status() == "loaded: hello");

    CHECK_FALSE(panel.load("missing", &error));
    CHECK(error == "unknown plugin");
    CHECK(panel.lastError() == "unknown plugin");

    CHECK(panel.setEnabled("hello", false, &error));
    CHECK(panel.status() == "disabled: hello");
}

TEST_CASE("editor plugin panel handles unavailable actions") {
    hbn::editor::EditorPluginPanel panel;
    panel.refresh();
    CHECK(panel.entries().empty());
    CHECK(panel.lastError().find("unavailable") != std::string::npos);

    std::string error;
    CHECK_FALSE(panel.reload("hello", &error));
    CHECK(error.find("unavailable") != std::string::npos);
}
