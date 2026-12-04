#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <hbn/editor/editor_asset_import.hpp>
#include <hbn/editor/editor_console.hpp>

#if defined(HBN_EDITOR_TEST_ASSET_IMPORT)
#include <hbn/asset_import/asset_import.hpp>
#endif

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>

namespace {

class TempDirectory {
  public:
    TempDirectory() {
        static std::atomic<std::uint64_t> counter{0};
        path_ = std::filesystem::temp_directory_path() /
                ("hbn_editor_asset_import_" + std::to_string(counter.fetch_add(1)));
        std::filesystem::remove_all(path_);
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

void writeText(const std::filesystem::path& path, std::string_view text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    REQUIRE(output);
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
    REQUIRE(output);
}

} // namespace

TEST_CASE("editor asset import validates required paths") {
    hbn::editor::EditorConsole console;
    hbn::editor::EditorAssetImport model(console, {});
    std::string error;
    CHECK_FALSE(model.configured());
    CHECK_FALSE(model.initialize(&error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(model.initialized());
}

#if defined(HBN_EDITOR_TEST_ASSET_IMPORT)
TEST_CASE("editor asset import scans sources and resolves rule settings") {
    if (!hbn::asset_import::capabilities().sourceScan) {
        MESSAGE("Parcel asset import is unavailable");
        return;
    }

    const TempDirectory temp;
    writeText(temp.path() / "Assets/icon.png", "");
    writeText(temp.path() / "rules.json", R"({
        "schema": 1,
        "defaults": {
            "texture": { "sRGB": true }
        },
        "rules": [
            {
                "match": "Assets/*.png",
                "importer": "texture",
                "settings": { "compression": "bc7" }
            }
        ]
    })");

    hbn::editor::EditorConsole console;
    hbn::editor::EditorAssetImportConfig config;
    config.projectRoot = temp.path().string();
    config.sourceRoot = "Assets";
    config.cookedRoot = "cooked";
    config.database = "import.db";
    config.importRules = "rules.json";
    hbn::editor::EditorAssetImport model(console, config);

    std::string error;
    REQUIRE_MESSAGE(model.initialize(&error), error);
    CHECK(model.initialized());
    CHECK(model.configured());
    REQUIRE(model.sources().size() == 1);
    CHECK(model.sources().front().path == "Assets/icon.png");
    CHECK(model.sources().front().state == hbn::editor::EditorImportSourceState::NotImported);

    REQUIRE(model.selected() != nullptr);
    CHECK(model.selected()->path == "Assets/icon.png");
    REQUIRE_MESSAGE(model.settings().ok(), model.settings().error);
    CHECK(model.settings().matchedRule == "Assets/*.png");
    bool foundCompression = false;
    for (const hbn::editor::EditorImportSettingView& setting : model.settings().settings) {
        if (setting.name == "compression") {
            CHECK(setting.valueJson.find("bc7") != std::string::npos);
            CHECK(setting.origin == "Rule");
            foundCompression = true;
        }
    }
    CHECK(foundCompression);
    CHECK(model.graph().error.find("not found") != std::string::npos);

    model.setFilter("missing");
    CHECK(model.filteredSources().empty());
    model.setFilter("");
    CHECK(model.filteredSources().size() == 1);
}

TEST_CASE("editor asset import reimports material children when parent changes") {
    if (!hbn::asset_import::capabilities().assetSync) {
        MESSAGE("Parcel asset sync is unavailable");
        return;
    }

    const TempDirectory temp;
    writeText(temp.path() / "Assets/Materials/Base.hbnmaterial", R"({
        "schema": 1,
        "name": "Base",
        "roughness": 0.25
    })");
    writeText(temp.path() / "Assets/Materials/Child.hbnmaterial", R"({
        "schema": 1,
        "name": "Child",
        "parent": "Base.hbnmaterial",
        "metallic": 0.5
    })");
    writeText(temp.path() / "pack.json", R"({
        "package": "hbn_editor_material_parent",
        "version": "0.1.0",
        "target": "windows",
        "source": "Assets",
        "cooked": "cooked",
        "output": "package"
    })");

    hbn::editor::EditorConsole console;
    hbn::editor::EditorAssetImportConfig config;
    config.projectRoot = temp.path().string();
    config.sourceRoot = "Assets";
    config.cookedRoot = "cooked";
    config.database = "import.db";
    config.packConfig = "pack.json";
    hbn::editor::EditorAssetImport model(console, config);

    std::string error;
    REQUIRE_MESSAGE(model.initialize(&error), error);
    REQUIRE_MESSAGE(model.syncPackage(&error), error);
    const auto childDependencies =
        model.graph().dependencies.find("Assets/Materials/Child.hbnmaterial");
    REQUIRE(childDependencies != model.graph().dependencies.end());
    CHECK(std::find(childDependencies->second.begin(), childDependencies->second.end(),
                    "Assets/Materials/Base.hbnmaterial") != childDependencies->second.end());

    writeText(temp.path() / "Assets/Materials/Base.hbnmaterial", R"({
        "schema": 1,
        "name": "Base",
        "roughness": 0.75
    })");
    REQUIRE_MESSAGE(model.reimportChangedSources({"Materials/Base.hbnmaterial"}, &error), error);

    bool childImported = false;
    for (const hbn::editor::EditorImportEntryView& entry : model.lastImportSummary().entries) {
        if (entry.source == "Assets/Materials/Child.hbnmaterial" && entry.status == "imported") {
            childImported = true;
        }
    }
    CHECK(childImported);
}

TEST_CASE("editor asset import syncs a package from the project config") {
    if (!hbn::asset_import::capabilities().assetSync) {
        MESSAGE("Parcel asset sync is unavailable");
        return;
    }

    const TempDirectory temp;
    writeText(temp.path() / "Assets/a.txt", "synced from editor");
    writeText(temp.path() / "pack.json", R"({
        "package": "hbn_editor_sync",
        "version": "0.1.0",
        "target": "windows",
        "source": "Assets",
        "cooked": "cooked",
        "output": "package"
    })");

    hbn::editor::EditorConsole console;
    hbn::editor::EditorAssetImportConfig config;
    config.projectRoot = temp.path().string();
    config.sourceRoot = "Assets";
    config.cookedRoot = "cooked";
    config.database = "import.db";
    config.packConfig = "pack.json";
    hbn::editor::EditorAssetImport model(console, config);

    std::string error;
    REQUIRE_MESSAGE(model.initialize(&error), error);
    REQUIRE_MESSAGE(model.syncPackage(&error), error);
    CHECK(model.lastImportSummary().imported >= 1);
    CHECK(std::filesystem::is_directory(temp.path() / "package"));
    REQUIRE_MESSAGE(model.reimportChangedSources({"a.txt"}, &error), error);
    CHECK(model.lastImportSummary().imported >= 1);
    const std::vector<hbn::editor::EditorReloadedAssetView> reloaded =
        model.assetsForSources({"a.txt"});
    REQUIRE_FALSE(reloaded.empty());
    CHECK(reloaded.front().guid.valid());
    CHECK_FALSE(reloaded.front().type.empty());
    REQUIRE(model.selected() != nullptr);

    REQUIRE_MESSAGE(model.setSelectedSetting("customFlag", "true", &error), error);
    bool found = false;
    for (const hbn::editor::EditorImportSettingView& setting : model.settings().settings) {
        if (setting.name == "customFlag") {
            CHECK(setting.valueJson == "true");
            CHECK(setting.origin == "Meta");
            found = true;
        }
    }
    CHECK(found);

    REQUIRE_MESSAGE(model.resetSelectedSetting("customFlag", &error), error);
    for (const hbn::editor::EditorImportSettingView& setting : model.settings().settings) {
        CHECK(setting.name != "customFlag");
    }

    REQUIRE_MESSAGE(model.startWatching(&error), error);
    CHECK(model.watching());
    CHECK(model.reloadStatus().watching);
    model.stopWatching();
    CHECK_FALSE(model.watching());
}
#endif
