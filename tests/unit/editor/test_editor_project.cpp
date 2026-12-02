#include <hbn/editor/editor_project.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>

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
    std::filesystem::create_directories(directory / "Assets", fsError);
    std::filesystem::create_directories(directory / "scenes", fsError);
    writeText(directory / "scenes/main.hbnscene", "scene");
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

    hbn::editor::ProjectConfig absolute;
    absolute.name = "demo";
    absolute.scene = absoluteScene;
    absolute.assets.source = "Assets";
    error.clear();
    CHECK_FALSE(absolute.save((directory / "absolute-save.json").string(), &error));
    CHECK(errorContains(error, "project-relative"));
    CHECK_FALSE(std::filesystem::exists(directory / "absolute-save.json"));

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
    CHECK(config.doctor().ok());

    std::filesystem::remove(directory / "scene.hbnscene", fsError);
    const hbn::editor::ProjectDoctorReport report = config.doctor();
    CHECK_FALSE(report.ok());
    CHECK(errorContains(report.errors.front(), "scene"));

    std::filesystem::remove_all(directory, fsError);
}

#endif
