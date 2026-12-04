#include "commands.hpp"

#include <system_error>
#include <utility>

namespace hobi::cli {
namespace {

std::filesystem::path absolutePath(const std::filesystem::path& path) {
    std::error_code error;
    const std::filesystem::path result = std::filesystem::absolute(path, error);
    return (error ? path : result).lexically_normal();
}

std::string resolveProjectPath(const hbn::editor::ProjectConfig& project,
                               const std::string_view value) {
    return project.resolve(value);
}

} // namespace

bool findProjectFile(const Options& options, std::filesystem::path& path, Response& error) {
    if (const auto configured = options.optionalValue("project"); configured.has_value()) {
        std::filesystem::path candidate = absolutePath(*configured);
        std::error_code code;
        if (std::filesystem::is_directory(candidate, code)) {
            candidate /= "hobi.project.json";
        } else if (!candidate.has_extension()) {
            candidate /= "hobi.project.json";
        }
        path = candidate.lexically_normal();
        return true;
    }

    std::error_code code;
    std::filesystem::path current = std::filesystem::current_path(code);
    if (code) {
        error = failure("project", "io_error", "cannot read current directory",
                        static_cast<int>(ExitCode::Runtime));
        return false;
    }
    while (!current.empty()) {
        const std::filesystem::path candidate = current / "hobi.project.json";
        if (std::filesystem::exists(candidate, code)) {
            path = candidate;
            return true;
        }
        const std::filesystem::path parent = current.parent_path();
        if (parent == current) {
            break;
        }
        current = parent;
    }

    error = failure("project", "project_not_found",
                    "no hobi.project.json found; pass --project or run inside a project",
                    static_cast<int>(ExitCode::NotFound));
    return false;
}

bool loadProject(const Options& options, hbn::editor::ProjectConfig& project, Response& error) {
    std::filesystem::path projectFile;
    if (!findProjectFile(options, projectFile, error)) {
        return false;
    }

    std::error_code code;
    if (!std::filesystem::exists(projectFile, code)) {
        error = failure("project", "project_not_found",
                        "project file not found: " + projectFile.string(),
                        static_cast<int>(ExitCode::NotFound));
        return false;
    }

    std::string message;
    if (!project.load(projectFile.string(), &message)) {
        error = failure("project", "invalid_project",
                        "failed to load " + projectFile.string() + ": " + message,
                        static_cast<int>(ExitCode::Invalid));
        return false;
    }
    return true;
}

bool openScene(const Options& options, SceneSession& session, Response& error) {
    if (!loadProject(options, session.project, error)) {
        return false;
    }

    std::string scenePath = options.value("scene");
    if (scenePath.empty()) {
        scenePath = session.project.scene;
    }
    scenePath = resolveProjectPath(session.project, scenePath);
    session.scenePath = scenePath;

    const hbn::editor::ProjectConfig& project = session.project;
    const bool configuredRoot = !project.assets.root.empty();
    std::string root = configuredRoot ? project.assets.root : project.assets.cooked;
    if (!root.empty()) {
        root = project.resolve(root);
        std::error_code code;
        if (std::filesystem::is_directory(root, code)) {
            const bool hasManifest =
                std::filesystem::exists(std::filesystem::path(root) / "manifest.bytes", code);
            if (hasManifest || configuredRoot) {
                hbn::asset::AssetConfig config;
                config.packageName =
                    project.assets.package.empty() ? project.name : project.assets.package;
                config.root = root;
                auto assets = std::make_unique<hbn::asset::AssetService>();
                std::string message;
                if (assets->initialize(config, &message)) {
                    session.assets = std::move(assets);
                    session.assetsReady = true;
                } else {
                    session.assetWarning = "asset service unavailable at " + root + ": " + message;
                }
            }
        } else if (configuredRoot) {
            session.assetWarning = "asset root not found: " + root;
        }
    }

    std::error_code code;
    if (!std::filesystem::exists(scenePath, code)) {
        error = failure("scene", "scene_not_found", "scene file not found: " + scenePath,
                        static_cast<int>(ExitCode::NotFound));
        return false;
    }

    std::string message;
    const bool loaded = session.assetsReady
                            ? session.document.load(scenePath, *session.assets, &message)
                            : session.document.load(scenePath, &message);
    if (!loaded) {
        error = failure("scene", "invalid_scene", "failed to load " + scenePath + ": " + message,
                        static_cast<int>(ExitCode::Invalid));
        return false;
    }
    return true;
}

bool saveScene(SceneSession& session, Response& error) {
    if (session.scenePath.empty()) {
        error = failure("scene", "validation_failed", "scene path is empty",
                        static_cast<int>(ExitCode::Invalid));
        return false;
    }
    std::string message;
    if (!session.document.save(session.scenePath, &message)) {
        error =
            failure("scene", "save_failed", "failed to save " + session.scenePath + ": " + message,
                    static_cast<int>(ExitCode::Runtime));
        return false;
    }
    return true;
}

bool loadToolchain(const Options& options, const hbn::editor::ProjectConfig& project,
                   hbn::editor::ToolchainConfig& toolchain, bool& loaded, Response& error) {
    loaded = false;
    std::filesystem::path path;
    bool required = false;

    if (const auto configured = options.optionalValue("toolchain");
        configured.has_value() && !configured->empty()) {
        path = absolutePath(*configured);
        required = true;
    } else if (!project.engine.toolchain.empty()) {
        path = project.resolve(project.engine.toolchain);
        required = true;
    } else {
        std::string message;
        if (hbn::editor::ToolchainConfig::discover(options.executable, toolchain, &message)) {
            loaded = true;
        }
        return true;
    }

    std::error_code code;
    if (!std::filesystem::exists(path, code)) {
        if (required) {
            error = failure("doctor", "toolchain_not_found",
                            "toolchain file not found: " + path.string(),
                            static_cast<int>(ExitCode::Environment));
            return false;
        }
        return true;
    }

    std::string message;
    if (!toolchain.load(path.string(), &message)) {
        error = failure("doctor", "toolchain_invalid",
                        "failed to load " + path.string() + ": " + message,
                        static_cast<int>(ExitCode::Environment));
        return false;
    }
    loaded = true;
    return true;
}

JsonValue settingsJson(const hbn::scene::SceneSettingsReferences& settings) {
    JsonValue result = makeObject();
    addMember(result, "pipelineSettings", makeString(settings.pipelineSettings.toHex()));
    addMember(result, "frameSettings", makeString(settings.frameSettings.toHex()));
    addMember(result, "postProcessProfile", makeString(settings.postProcessProfile.toHex()));
    addMember(result, "shadowSettings", makeString(settings.shadowSettings.toHex()));
    addMember(result, "volumetricFogProfile", makeString(settings.volumetricFogProfile.toHex()));
    return result;
}

Response executeSceneCommand(const Options& options, std::string command, JsonValue args,
                             const bool writes) {
    SceneSession session;
    Response error;
    if (!openScene(options, session, error)) {
        if (JsonValue* value = mutableMember(error.json, "command"); value != nullptr) {
            *value = makeString(command);
        }
        return error;
    }

    hbn::editor::CommandContext context;
    context.world = &session.document.world();
    context.assets = session.assetsReady ? session.assets.get() : nullptr;
    context.settings = &session.document.settings();

    hbn::editor::EditorCommandService service;
    const hbn::editor::CommandResult result = service.execute(command, serialize(args), context);
    Response response = fromCommandResult(command, result.ok, result.json,
                                          result.text.empty() ? command : result.text);
    if (!response.ok) {
        return response;
    }

    if (writes && !options.dryRun()) {
        if (!saveScene(session, error)) {
            return error;
        }
    }
    if (writes && options.dryRun()) {
        response.text += " (dry-run)";
    }
    return response;
}

JsonValue projectJson(const hbn::editor::ProjectConfig& project) {
    JsonValue result = makeObject();
    addMember(result, "name", makeString(project.name));
    addMember(result, "version", makeString(project.version));
    addMember(result, "root", makeString(project.projectRoot));
    addMember(result, "projectFile", makeString(project.projectFile));
    addMember(result, "scene", makeString(project.resolve(project.scene)));

    JsonValue assets = makeObject();
    addMember(assets, "source", makeString(project.resolve(project.assets.source)));
    addMember(assets, "cooked", makeString(project.resolve(project.assets.cooked)));
    addMember(assets, "database", makeString(project.resolve(project.assets.database)));
    addMember(assets, "root", makeString(project.resolve(project.assets.root)));
    addMember(assets, "package", makeString(project.assets.package));
    addMember(assets, "version", makeString(project.assets.version));
    addMember(assets, "packConfig", makeString(project.resolve(project.assets.packConfig)));
    addMember(result, "assets", std::move(assets));

    JsonValue scripts = makeObject();
    addMember(scripts, "project", makeString(project.resolve(project.scripts.project)));
    addMember(scripts, "output", makeString(project.resolve(project.scripts.output)));
    addMember(scripts, "assembly", makeString(project.resolve(project.scripts.assembly)));
    addMember(scripts, "runtimeConfig", makeString(project.resolve(project.scripts.runtimeConfig)));
    addMember(scripts, "bootstrap", makeString(project.resolve(project.scripts.bootstrap)));
    addMember(result, "scripts", std::move(scripts));

    JsonValue input = makeObject();
    addMember(input, "asset", makeString(project.resolve(project.input.asset)));
    addMember(input, "cooked", makeString(project.resolve(project.input.cooked)));
    addMember(input, "overrides", makeString(project.resolve(project.input.overrides)));
    addMember(input, "players", makeNumber(project.input.players));
    addMember(input, "defaultMap", makeString(project.input.defaultMap));
    JsonValue inputBackends = makeObject();
    addMember(inputBackends, "rawInput", makeBool(project.input.backends.rawInput));
    addMember(inputBackends, "xinput", makeBool(project.input.backends.xinput));
    addMember(inputBackends, "hid", makeBool(project.input.backends.hid));
    addMember(input, "backends", std::move(inputBackends));
    addMember(result, "input", std::move(input));

    JsonValue run = makeObject();
    addMember(run, "frames", makeNumber(project.run.frames));
    addMember(run, "width", makeNumber(project.run.width));
    addMember(run, "height", makeNumber(project.run.height));
    addMember(run, "fixedDelta", makeNumber(project.run.fixedDelta));
    addMember(result, "run", std::move(run));

    JsonValue package = makeObject();
    addMember(package, "output", makeString(project.resolve(project.package.output)));
    addMember(result, "package", std::move(package));

    JsonValue parcel = makeObject();
    JsonValue import = makeObject();
    addMember(import, "target", makeString(project.parcel.importConfig.target));
    addMember(import, "jobs", makeNumber(project.parcel.importConfig.jobs));
    addMember(import, "shaderManifest",
              makeString(project.resolve(project.parcel.importConfig.shaderManifest)));
    addMember(parcel, "import", std::move(import));
    JsonValue pack = makeObject();
    addMember(pack, "config", makeString(project.resolve(project.parcel.packConfig.config)));
    addMember(parcel, "pack", std::move(pack));
    addMember(result, "parcel", std::move(parcel));

    if (!project.engine.toolchain.empty()) {
        addMember(result, "toolchain", makeString(project.resolve(project.engine.toolchain)));
    }
    return result;
}

} // namespace hobi::cli
