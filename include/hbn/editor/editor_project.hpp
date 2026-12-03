#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::platform {
class IFileSystem;
}

namespace hbn::editor {

struct ProjectEngineConfig {
    std::string toolchain;
};

struct ProjectAssetsConfig {
    std::string source = "Assets";
    std::string cooked = "cooked";
    std::string database = "import.db";
    std::string root;
    std::string package;
    std::string version;
    std::string packConfig = "pack.json";
    // Empty importRules disables rule-file checks. Empty variants means the implicit default only.
    std::string importRules;
    std::vector<std::string> variants;
    std::map<std::string, std::vector<std::string>> variantGroups;
};

struct ProjectScriptsConfig {
    std::string project;
    std::string output;
    std::string assembly;
    std::string runtimeConfig;
    std::string bootstrap;
};

struct ProjectInputBackendsConfig {
    bool rawInput = true;
    bool xinput = true;
    bool hid = true;
};

struct ProjectInputConfig {
    std::string asset;
    std::string cooked;
    std::string overrides;
    int players = 1;
    ProjectInputBackendsConfig backends;
    std::string defaultMap = "Player";
};

struct ProjectRunConfig {
    int frames = 3;
    int width = 1280;
    int height = 720;
    double fixedDelta = 1.0 / 60.0;
};

struct ProjectPackageConfig {
    std::string output = "build/package";
};

struct ProjectParcelImportConfig {
    std::string target = "windows";
    int jobs = 4;
    std::string shaderManifest;
};

struct ProjectParcelPackConfig {
    std::string config = "pack.json";
};

struct ProjectParcelConfig {
    ProjectParcelImportConfig importConfig;
    ProjectParcelPackConfig packConfig;
};

struct ProjectDoctorCheck {
    std::string field;
    std::string path;
    bool exists = false;
    bool required = true;
};

struct ProjectDoctorReport {
    std::vector<ProjectDoctorCheck> checks;
    std::vector<std::string> errors;

    bool ok() const noexcept;
};

class ToolchainConfig;

class ProjectConfig {
  public:
    int schema = 1;
    std::string name;
    std::string version = "0.1.0";
    std::string scene;
    ProjectAssetsConfig assets;
    ProjectScriptsConfig scripts;
    ProjectInputConfig input;
    ProjectRunConfig run;
    ProjectPackageConfig package;
    ProjectParcelConfig parcel;
    ProjectEngineConfig engine;

    std::string projectRoot;
    std::string projectFile;

    bool load(std::string_view path, std::string* error = nullptr);
    bool load(std::string_view path, platform::IFileSystem& files, std::string* error = nullptr);

    bool save(std::string_view path, std::string* error = nullptr);
    bool save(std::string_view path, platform::IFileSystem& files, std::string* error = nullptr);

    // Resolves a project-relative path against projectRoot. Absolute paths are
    // returned unchanged.
    std::string resolve(std::string_view path) const;

    // Checks the project file, scene, source assets, pack config, and any
    // explicitly configured script or toolchain paths. Generated outputs are
    // reported but not treated as required.
    ProjectDoctorReport doctor(const ToolchainConfig* toolchain = nullptr) const;
};

struct ToolchainScriptingConfig {
    std::string bootstrap;
    std::string runtimeConfig;
};

class ToolchainConfig {
  public:
    int schema = 1;
    std::string engineVersion;
    std::string buildDir;
    std::string game;
    std::string packager;
    std::string editor;
    ToolchainScriptingConfig scripting;
    std::string renderer = "ecs";
    std::string toolchainFile;

    bool load(std::string_view path, std::string* error = nullptr);
    bool load(std::string_view path, platform::IFileSystem& files, std::string* error = nullptr);

    // Loads <executablePath's directory>/hobi_toolchain.json.
    static bool discover(std::string_view executablePath, ToolchainConfig& out,
                         std::string* error = nullptr);
};

} // namespace hbn::editor
