#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>

#include <hbn/editor/editor_water_panel.hpp>

TEST_CASE("editor water panel creates and edits volumes") {
    hbn::editor::EditorWaterPanel panel;
    CHECK(panel.create("lake"));
    CHECK(panel.volumeCount() == 1);
    CHECK(panel.dirty());
    REQUIRE(panel.selectedVolume() != nullptr);
    CHECK(panel.selectedVolume()->name == "Water");

    std::string error;
    CHECK_FALSE(panel.addVolume("bad", {}, hbn::Vec3{0.0f, 0.0f, 0.0f}, 0.0f, &error));
    CHECK_FALSE(error.empty());
    error.clear();
    CHECK(panel.addVolume("bay", hbn::Vec3{30.0f, 0.0f, 10.0f}, hbn::Vec3{8.0f, 0.0f, 12.0f}, 2.0f,
                          &error));
    CHECK(panel.volumeCount() == 2);
    CHECK(panel.selected() == 1);
    REQUIRE(panel.selectedVolume() != nullptr);
    CHECK(panel.selectedVolume()->center.x == doctest::Approx(30.0f));

    hbn::water::WaterVolume volume = *panel.selectedVolume();
    volume.depth = 0.0f;
    CHECK_FALSE(panel.replaceSelected(volume, &error));
    volume.depth = 3.0f;
    CHECK(panel.replaceSelected(volume, &error));
    CHECK(panel.selectedVolume()->depth == doctest::Approx(3.0f));
    CHECK(panel.removeSelected());
    CHECK(panel.volumeCount() == 1);
    CHECK(panel.selected() == 0);
}

TEST_CASE("editor water panel saves and reloads a sidecar") {
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "hbn_editor_water_panel_test.hbnwater";
    std::error_code ignored;
    std::filesystem::remove(path, ignored);

    hbn::editor::EditorWaterPanel panel;
    REQUIRE(panel.create("river"));
    hbn::water::WaterVolume volume = *panel.selectedVolume();
    volume.name = "river_main";
    volume.center = hbn::Vec3{4.0f, 0.0f, -3.0f};
    volume.extents = hbn::Vec3{20.0f, 0.0f, 6.0f};
    volume.surfaceHeight = 1.5f;
    volume.depth = 2.5f;
    std::string error;
    REQUIRE(panel.replaceSelected(volume, &error));

    CHECK(panel.save(path.string(), &error));
    CHECK_FALSE(panel.dirty());
    CHECK(panel.path() == path.string());
    CHECK(std::filesystem::is_regular_file(path));

    hbn::editor::EditorWaterPanel loaded;
    REQUIRE(loaded.load(path.string(), &error));
    CHECK(loaded.volumeCount() == 1);
    REQUIRE(loaded.selectedVolume() != nullptr);
    CHECK(loaded.selectedVolume()->name == "river_main");
    CHECK(loaded.selectedVolume()->surfaceHeight == doctest::Approx(1.5f));
    CHECK_FALSE(loaded.dirty());

    CHECK(loaded.save(&error));
    std::filesystem::remove(path, ignored);
}

TEST_CASE("editor water panel reports invalid save and load paths") {
    hbn::editor::EditorWaterPanel panel;
    std::string error;
    CHECK_FALSE(panel.save(&error));
    CHECK(error.find("source path") != std::string::npos);

    error.clear();
    CHECK_FALSE(panel.load("missing_water_sidecar.hbnwater", &error));
    CHECK_FALSE(error.empty());

    REQUIRE(panel.create());
    CHECK_FALSE(panel.save("", &error));
    CHECK(error.find("path") != std::string::npos);
}
