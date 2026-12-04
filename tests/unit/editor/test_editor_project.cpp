#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <hbn/editor/editor_project.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

std::filesystem::path testDirectory(const std::string_view name) {
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / ("hbn_editor_project_" + std::string(name));
    std::error_code error;
    std::filesystem::remove_all(path, error);
    std::filesystem::create_directories(path, error);
    return path;
}

void writeText(const std::filesystem::path& path, const std::string_view text) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    REQUIRE(output);
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
    REQUIRE(output);
}

bool errorContains(const std::string& error, const std::string_view needle) {
    return error.find(needle) != std::string::npos;
}

} // namespace

TEST_CASE("editor project resolves project-relative and absolute paths") {
    hbn::editor::ProjectConfig config;
    const std::filesystem::path root = std::filesystem::temp_directory_path() / "hbn_project_root";
    config.projectRoot = root.string();

    CHECK(config.resolve("scenes/main.hbnscene") ==
          (root / "scenes/main.hbnscene").lexically_normal().string());

    const std::filesystem::path absolute =
        std::filesystem::temp_directory_path() / "outside.hbnscene";
    CHECK(config.resolve(absolute.string()) == absolute.lexically_normal().string());
    CHECK(config.resolve("").empty());
}

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)

TEST_CASE("editor project loads defaults and checks paths") {
    const std::filesystem::path directory = testDirectory("load");
    std::error_code fsError;
    std::filesystem::create_directories(directory / "Assets/input", fsError);
    std::filesystem::create_directories(directory / "cooked/input", fsError);
    std::filesystem::create_directories(directory / "scenes", fsError);
    std::filesystem::create_directories(directory / "user/input", fsError);
    writeText(directory / "scenes/main.hbnscene", "scene");
    writeText(directory / "Assets/input/player.insys.json", "{}");
    writeText(directory / "cooked/input/player.insysb", "binary");
    writeText(directory / "user/input/bindings.json", "{}");
    writeText(directory / "pack.json", "{}");
    writeText(directory / "toolchain.json", "{}");

    writeText(directory / "hobi.project.json", R"json({
        "schema": 1,
        "name": "demo",
        "version": "1.2.3",
        "scene": "scenes/main.hbnscene",
        "assets": {
            "source": "Assets",
            "package": "demo_pkg"
        },
        "input": {
            "asset": "Assets/input/player.insys.json",
            "cooked": "cooked/input/player.insysb",
            "overrides": "user/input/bindings.json",
            "players": 1,
            "backends": {
                "rawInput": false,
                "xinput": true,
                "hid": false
            },
            "defaultMap": "Player"
        },
        "run": {
            "frames": 5,
            "width": 640,
            "height": 360,
            "fixedDelta": 0.02
        },
        "parcel": {
            "import": {
                "target": "windows",
                "jobs": 2
            }
        },
        "engine": {
            "toolchain": "toolchain.json"
        }
    })json");

    hbn::editor::ProjectConfig config;
    std::string error;
    REQUIRE_MESSAGE(config.load((directory / "hobi.project.json").string(), &error), error);

    CHECK(config.name == "demo");
    CHECK(config.version == "1.2.3");
    CHECK(config.scene == "scenes/main.hbnscene");
    CHECK(config.assets.source == "Assets");
    CHECK(config.assets.cooked == "cooked");
    CHECK(config.assets.database == "import.db");
    CHECK(config.assets.package == "demo_pkg");
    CHECK(config.assets.version == "1.2.3");
    CHECK(config.assets.packConfig == "pack.json");
    CHECK(config.assets.importRules.empty());
    CHECK(config.assets.variants.empty());
    CHECK(config.assets.variantGroups.empty());
    CHECK(config.input.asset == "Assets/input/player.insys.json");
    CHECK(config.input.cooked == "cooked/input/player.insysb");
    CHECK(config.input.overrides == "user/input/bindings.json");
    CHECK(config.input.players == 1);
    CHECK_FALSE(config.input.backends.rawInput);
    CHECK(config.input.backends.xinput);
    CHECK_FALSE(config.input.backends.hid);
    CHECK(config.input.defaultMap == "Player");
    CHECK(config.run.frames == 5);
    CHECK(config.run.width == 640);
    CHECK(config.run.height == 360);
    CHECK(config.run.fixedDelta == doctest::Approx(0.02));
    CHECK(config.parcel.importConfig.target == "windows");
    CHECK(config.parcel.importConfig.jobs == 2);
    CHECK(config.engine.toolchain == "toolchain.json");
    CHECK(config.projectRoot == directory.lexically_normal().string());
    CHECK(config.projectFile == (directory / "hobi.project.json").string());

    const hbn::editor::ProjectDoctorReport report = config.doctor();
    CHECK(report.ok());
    CHECK_FALSE(report.checks.empty());

    std::filesystem::create_directories(directory / "build", fsError);
    writeText(directory / "game.exe", "");
    writeText(directory / "packager.exe", "");
    hbn::editor::ToolchainConfig toolchain;
    toolchain.buildDir = (directory / "build").string();
    toolchain.game = (directory / "game.exe").string();
    toolchain.packager = (directory / "packager.exe").string();
    CHECK(config.doctor(&toolchain).ok());

    std::filesystem::remove_all(directory, fsError);
}

TEST_CASE("editor project loads from a project directory") {
    const std::filesystem::path directory = testDirectory("directory");
    writeText(directory / "hobi.project.json", R"json({
        "schema": 1,
        "name": "directory-demo",
        "version": "2.0.0",
        "scene": "scenes/main.hbnscene",
        "assets": {"source": "Assets", "package": "directory-demo"}
    })json");

    hbn::editor::ProjectConfig config;
    std::string error;
    REQUIRE_MESSAGE(config.load(directory.string(), &error), error);
    CHECK(config.name == "directory-demo");
    CHECK(config.projectFile == (directory / "hobi.project.json").lexically_normal().string());
    CHECK(config.projectRoot == directory.lexically_normal().string());

    std::error_code fsError;
    std::filesystem::remove_all(directory, fsError);
}

TEST_CASE("editor project loads and saves asset import settings") {
    const std::filesystem::path directory = testDirectory("asset-import");
    std::error_code fsError;
    std::filesystem::create_directories(directory / "Assets/Materials", fsError);
    std::filesystem::create_directories(directory / "Assets/Textures", fsError);
    std::filesystem::create_directories(directory / "config", fsError);
    std::filesystem::create_directories(directory / "scenes", fsError);
    writeText(directory / "scenes/main.hbnscene", "scene");
    writeText(directory / "pack.json", "{}");
    writeText(directory / "config/asset_import_rules.json", "{}");
    writeText(directory / "Assets/Materials/Hero_Body.hbnmaterial", "{}");
    writeText(directory / "Assets/Textures/Hero.png", "png");

    writeText(directory / "hobi.project.json", R"json({
        "schema": 1,
        "name": "demo",
        "scene": "scenes/main.hbnscene",
        "assets": {
            "source": "Assets",
            "importRules": "config/asset_import_rules.json",
            "variants": ["default", "low", "high"],
            "variantGroups": {
                "HeroOutfit": [
                    "Assets/Materials/Hero_Body.hbnmaterial",
                    "Assets/Textures/Hero.png"
                ]
            }
        }
    })json");

    hbn::editor::ProjectConfig config;
    std::string error;
    REQUIRE_MESSAGE(config.load((directory / "hobi.project.json").string(), &error), error);
    CHECK(config.assets.importRules == "config/asset_import_rules.json");
    REQUIRE(config.assets.variants.size() == 3);
    CHECK(config.assets.variants[0] == "default");
    CHECK(config.assets.variants[1] == "low");
    CHECK(config.assets.variants[2] == "high");
    REQUIRE(config.assets.variantGroups.size() == 1);
    REQUIRE(config.assets.variantGroups.contains("HeroOutfit"));
    const std::vector<std::string>& outfit = config.assets.variantGroups["HeroOutfit"];
    REQUIRE(outfit.size() == 2);
    CHECK(outfit[0] == "Assets/Materials/Hero_Body.hbnmaterial");
    CHECK(outfit[1] == "Assets/Textures/Hero.png");
    CHECK(config.doctor().ok());

    REQUIRE_MESSAGE(config.save((directory / "saved.json").string(), &error), error);
    hbn::editor::ProjectConfig loaded;
    REQUIRE_MESSAGE(loaded.load((directory / "saved.json").string(), &error), error);
    CHECK(loaded.assets.importRules == config.assets.importRules);
    CHECK(loaded.assets.variants == config.assets.variants);
    CHECK(loaded.assets.variantGroups == config.assets.variantGroups);

    std::filesystem::remove_all(directory, fsError);
}

TEST_CASE("editor project rejects invalid asset import settings") {
    const std::filesystem::path directory = testDirectory("asset-import-invalid");

    writeText(directory / "duplicate-variant.json", R"json({
        "schema": 1,
        "name": "demo",
        "scene": "scenes/main.hbnscene",
        "assets": {
            "source": "Assets",
            "variants": ["default", "low", "low"]
        }
    })json");
    hbn::editor::ProjectConfig config;
    std::string error;
    CHECK_FALSE(config.load((directory / "duplicate-variant.json").string(), &error));
    CHECK(errorContains(error, "duplicate variant name"));

    writeText(directory / "invalid-variant.json", R"json({
        "schema": 1,
        "name": "demo",
        "scene": "scenes/main.hbnscene",
        "assets": {
            "source": "Assets",
            "variants": ["bad name"]
        }
    })json");
    error.clear();
    CHECK_FALSE(config.load((directory / "invalid-variant.json").string(), &error));
    CHECK(errorContains(error, "assets.variants[0]"));

    const std::string absoluteGroupAsset =
        (std::filesystem::temp_directory_path() / "outside.png").generic_string();
    writeText(directory / "absolute-group.json", std::string(R"json({
        "schema": 1,
        "name": "demo",
        "scene": "scenes/main.hbnscene",
        "assets": {
            "source": "Assets",
            "variantGroups": {
                "HeroOutfit": [")json") + absoluteGroupAsset +
                                                     R"json("]
            }
        }
    })json");
    error.clear();
    CHECK_FALSE(config.load((directory / "absolute-group.json").string(), &error));
    CHECK(errorContains(error, "project-relative"));

    writeText(directory / "duplicate-group.json", R"json({
        "schema": 1,
        "name": "demo",
        "scene": "scenes/main.hbnscene",
        "assets": {
            "source": "Assets",
            "variantGroups": {
                "HeroOutfit": ["Assets/Hero.png", "Assets/Hero.png"]
            }
        }
    })json");
    error.clear();
    CHECK_FALSE(config.load((directory / "duplicate-group.json").string(), &error));
    CHECK(errorContains(error, "duplicate asset in variant group"));

    std::error_code fsError;
    std::filesystem::remove_all(directory, fsError);
}

TEST_CASE("editor project rejects missing fields and absolute paths") {
    const std::filesystem::path directory = testDirectory("invalid");

    writeText(directory / "missing-scene.json", R"json({
        "schema": 1,
        "name": "demo"
    })json");
    hbn::editor::ProjectConfig config;
    std::string error;
    CHECK_FALSE(config.load((directory / "missing-scene.json").string(), &error));
    CHECK(errorContains(error, "scene"));

    writeText(directory / "bad-schema.json", R"json({
        "schema": 2,
        "name": "demo",
        "scene": "scenes/main.hbnscene"
    })json");
    error.clear();
    CHECK_FALSE(config.load((directory / "bad-schema.json").string(), &error));
    CHECK(errorContains(error, "unsupported project schema"));

    const std::string absoluteScene =
        (std::filesystem::temp_directory_path() / "outside.hbnscene").generic_string();
    writeText(directory / "absolute.json", std::string(R"json({
        "schema": 1,
        "name": "demo",
        "scene": ")json") + absoluteScene + R"json("
    })json");
    error.clear();
    CHECK_FALSE(config.load((directory / "absolute.json").string(), &error));
    CHECK(errorContains(error, "project-relative"));

    writeText(directory / "bad-input.json", R"json({
        "schema": 1,
        "name": "demo",
        "scene": "scenes/main.hbnscene",
        "input": {
            "players": 0
        }
    })json");
    error.clear();
    CHECK_FALSE(config.load((directory / "bad-input.json").string(), &error));
    CHECK(errorContains(error, "input.players"));

    writeText(directory / "bad-input-backend.json", R"json({
        "schema": 1,
        "name": "demo",
        "scene": "scenes/main.hbnscene",
        "input": {
            "players": 1,
            "backends": {
                "rawInput": "yes"
            }
        }
    })json");
    error.clear();
    CHECK_FALSE(config.load((directory / "bad-input-backend.json").string(), &error));
    CHECK(errorContains(error, "input.backends.rawInput"));

    hbn::editor::ProjectConfig absolute;
    absolute.name = "demo";
    absolute.scene = absoluteScene;
    absolute.assets.source = "Assets";
    error.clear();
    CHECK_FALSE(absolute.save((directory / "absolute-save.json").string(), &error));
    CHECK(errorContains(error, "project-relative"));
    CHECK_FALSE(std::filesystem::exists(directory / "absolute-save.json"));

    hbn::editor::ProjectConfig invalidInput;
    invalidInput.name = "demo";
    invalidInput.scene = "scenes/main.hbnscene";
    invalidInput.assets.source = "Assets";
    invalidInput.input.players = 0;
    error.clear();
    CHECK_FALSE(invalidInput.save((directory / "invalid-input-save.json").string(), &error));
    CHECK(errorContains(error, "input.players"));
    CHECK_FALSE(std::filesystem::exists(directory / "invalid-input-save.json"));

    std::error_code fsError;
    std::filesystem::remove_all(directory, fsError);
}

TEST_CASE("editor project saves and reloads a configuration") {
    const std::filesystem::path directory = testDirectory("save");
    const std::filesystem::path path = directory / "hobi.project.json";

    hbn::editor::ProjectConfig config;
    config.name = "demo";
    config.version = "0.2.0";
    config.scene = "scenes/main.hbnscene";
    config.assets.source = "Assets";
    config.assets.package = "demo";
    config.scripts.project = "scripts/Demo.csproj";
    config.input.asset = "Assets/input/player.insys.json";
    config.input.cooked = "cooked/input/player.insysb";
    config.input.overrides = "user/input/bindings.json";
    config.input.players = 2;
    config.input.backends.rawInput = false;
    config.input.backends.xinput = false;
    config.input.backends.hid = true;
    config.input.defaultMap = "UI";
    config.engine.toolchain = "toolchain.json";

    std::string error;
    REQUIRE_MESSAGE(config.save(path.string(), &error), error);
    CHECK(config.projectFile == path.string());

    hbn::editor::ProjectConfig loaded;
    REQUIRE_MESSAGE(loaded.load(path.string(), &error), error);
    CHECK(loaded.name == "demo");
    CHECK(loaded.version == "0.2.0");
    CHECK(loaded.scene == "scenes/main.hbnscene");
    CHECK(loaded.assets.source == "Assets");
    CHECK(loaded.assets.package == "demo");
    CHECK(loaded.assets.version == "0.2.0");
    CHECK(loaded.scripts.project == "scripts/Demo.csproj");
    CHECK(loaded.input.asset == "Assets/input/player.insys.json");
    CHECK(loaded.input.cooked == "cooked/input/player.insysb");
    CHECK(loaded.input.overrides == "user/input/bindings.json");
    CHECK(loaded.input.players == 2);
    CHECK_FALSE(loaded.input.backends.rawInput);
    CHECK_FALSE(loaded.input.backends.xinput);
    CHECK(loaded.input.backends.hid);
    CHECK(loaded.input.defaultMap == "UI");
    CHECK(loaded.engine.toolchain == "toolchain.json");

    std::error_code fsError;
    std::filesystem::remove_all(directory, fsError);
}

TEST_CASE("editor toolchain loads and discovers the file next to the executable") {
    const std::filesystem::path directory = testDirectory("toolchain");
    const std::filesystem::path path = directory / "hobi_toolchain.json";
    writeText(path, R"json({
        "schema": 1,
        "engineVersion": "0.1.0",
        "buildDir": "E:/hobi/build",
        "game": "E:/hobi/build/game.exe",
        "packager": "E:/hobi/build/packager.exe",
        "editor": "E:/hobi/build/editor.exe",
        "scripting": {
            "bootstrap": "E:/hobi/build/Hobi.Scripting.dll",
            "runtimeConfig": "E:/hobi/build/Hobi.Scripting.runtimeconfig.json"
        },
        "renderer": "ecs"
    })json");

    hbn::editor::ToolchainConfig config;
    std::string error;
    REQUIRE_MESSAGE(config.load(path.string(), &error), error);
    CHECK(config.schema == 1);
    CHECK(config.engineVersion == "0.1.0");
    CHECK(config.game == "E:/hobi/build/game.exe");
    CHECK(config.packager == "E:/hobi/build/packager.exe");
    CHECK(config.scripting.bootstrap == "E:/hobi/build/Hobi.Scripting.dll");
    CHECK(config.renderer == "ecs");
    CHECK(config.toolchainFile == path.string());

    hbn::editor::ToolchainConfig discovered;
    REQUIRE_MESSAGE(hbn::editor::ToolchainConfig::discover((directory / "hobi_cli.exe").string(),
                                                           discovered, &error),
                    error);
    CHECK(discovered.game == config.game);

    writeText(directory / "missing-game.json", R"json({
        "schema": 1,
        "engineVersion": "0.1.0",
        "buildDir": "E:/hobi/build"
    })json");
    error.clear();
    CHECK_FALSE(config.load((directory / "missing-game.json").string(), &error));
    CHECK(errorContains(error, "game"));

    writeText(directory / "bad-renderer.json", R"json({
        "schema": 1,
        "engineVersion": "0.1.0",
        "buildDir": "E:/hobi/build",
        "game": "E:/hobi/build/game.exe",
        "renderer": "unknown"
    })json");
    error.clear();
    CHECK_FALSE(config.load((directory / "bad-renderer.json").string(), &error));
    CHECK(errorContains(error, "unsupported toolchain renderer"));

    writeText(directory / "partial-scripting.json", R"json({
        "schema": 1,
        "engineVersion": "0.1.0",
        "buildDir": "E:/hobi/build",
        "game": "E:/hobi/build/game.exe",
        "scripting": {
            "bootstrap": "E:/hobi/build/Hobi.Scripting.dll"
        }
    })json");
    error.clear();
    CHECK_FALSE(config.load((directory / "partial-scripting.json").string(), &error));
    CHECK(errorContains(error, "configured together"));

    std::error_code fsError;
    std::filesystem::remove_all(directory, fsError);
}

TEST_CASE("editor project doctor reports a missing scene") {
    const std::filesystem::path directory = testDirectory("doctor");
    std::error_code fsError;
    std::filesystem::create_directories(directory / "Assets", fsError);
    writeText(directory / "scene.hbnscene", "scene");
    writeText(directory / "pack.json", "{}");
    writeText(directory / "hobi.project.json", R"json({
        "schema": 1,
        "name": "demo",
        "scene": "scene.hbnscene"
    })json");

    hbn::editor::ProjectConfig config;
    std::string error;
    REQUIRE_MESSAGE(config.load((directory / "hobi.project.json").string(), &error), error);
    CHECK(config.input.asset.empty());
    CHECK(config.input.players == 1);
    CHECK(config.input.backends.rawInput);
    CHECK(config.input.backends.xinput);
    CHECK(config.input.backends.hid);
    CHECK(config.input.defaultMap == "Player");
    CHECK(config.doctor().ok());

    std::filesystem::remove(directory / "scene.hbnscene", fsError);
    const hbn::editor::ProjectDoctorReport report = config.doctor();
    CHECK_FALSE(report.ok());
    CHECK(errorContains(report.errors.front(), "scene"));

    std::filesystem::remove_all(directory, fsError);
}

TEST_CASE("editor project doctor reports a missing input source asset") {
    const std::filesystem::path directory = testDirectory("doctor-input");
    std::error_code fsError;
    std::filesystem::create_directories(directory / "Assets/input", fsError);
    writeText(directory / "scene.hbnscene", "scene");
    writeText(directory / "pack.json", "{}");
    writeText(directory / "hobi.project.json", R"json({
        "schema": 1,
        "name": "demo",
        "scene": "scene.hbnscene",
        "input": {
            "asset": "Assets/input/player.insys.json"
        }
    })json");

    hbn::editor::ProjectConfig config;
    std::string error;
    REQUIRE_MESSAGE(config.load((directory / "hobi.project.json").string(), &error), error);
    const hbn::editor::ProjectDoctorReport missing = config.doctor();
    CHECK_FALSE(missing.ok());
    bool foundInputError = false;
    for (const std::string& message : missing.errors) {
        foundInputError = foundInputError || errorContains(message, "input.asset");
    }
    CHECK(foundInputError);

    writeText(directory / "Assets/input/player.insys.json", "{}");
    CHECK(config.doctor().ok());

    std::filesystem::remove_all(directory, fsError);
}

TEST_CASE("editor project doctor checks import rules and variant group sources") {
    const std::filesystem::path directory = testDirectory("doctor-asset-import");
    std::error_code fsError;
    std::filesystem::create_directories(directory / "Assets", fsError);
    writeText(directory / "scene.hbnscene", "scene");
    writeText(directory / "pack.json", "{}");
    writeText(directory / "hobi.project.json", R"json({
        "schema": 1,
        "name": "demo",
        "scene": "scene.hbnscene",
        "assets": {
            "source": "Assets",
            "importRules": "asset_import_rules.json",
            "variantGroups": {
                "HeroOutfit": ["Assets/Hero.png"]
            }
        }
    })json");

    hbn::editor::ProjectConfig config;
    std::string error;
    REQUIRE_MESSAGE(config.load((directory / "hobi.project.json").string(), &error), error);
    const hbn::editor::ProjectDoctorReport missing = config.doctor();
    CHECK_FALSE(missing.ok());
    bool foundImportRules = false;
    bool foundVariantGroup = false;
    for (const std::string& message : missing.errors) {
        foundImportRules = foundImportRules || errorContains(message, "assets.importRules");
        foundVariantGroup = foundVariantGroup || errorContains(message, "variantGroups");
    }
    CHECK(foundImportRules);
    CHECK(foundVariantGroup);

    writeText(directory / "asset_import_rules.json", "{}");
    writeText(directory / "Assets/Hero.png", "png");
    CHECK(config.doctor().ok());

    std::filesystem::remove_all(directory, fsError);
}

#endif
