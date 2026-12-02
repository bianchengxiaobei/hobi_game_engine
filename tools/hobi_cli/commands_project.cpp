#include "commands.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>

namespace hobi::cli {
namespace {

std::filesystem::path absolutePath(const std::filesystem::path& path) {
    std::error_code error;
    const std::filesystem::path result = std::filesystem::absolute(path, error);
    return (error ? path : result).lexically_normal();
}

JsonValue doctorJson(const hbn::editor::ProjectDoctorReport& report) {
    JsonValue result = makeObject();
    addMember(result, "ok", makeBool(report.ok()));
    JsonValue checks = makeArray();
    for (const hbn::editor::ProjectDoctorCheck& check : report.checks) {
        JsonValue item = makeObject();
        addMember(item, "field", makeString(check.field));
        addMember(item, "path", makeString(check.path));
        addMember(item, "exists", makeBool(check.exists));
        addMember(item, "required", makeBool(check.required));
        addElement(checks, std::move(item));
    }
    addMember(result, "checks", std::move(checks));
    JsonValue errors = makeArray();
    for (const std::string& error : report.errors) {
        addElement(errors, makeString(error));
    }
    addMember(result, "errors", std::move(errors));
    return result;
}

bool writePackFile(const std::filesystem::path& path, Response& error) {
    std::error_code code;
    if (std::filesystem::exists(path, code)) {
        return true;
    }
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        error = failure("project.new", "io_error", "cannot create " + path.string(),
                        static_cast<int>(ExitCode::Runtime));
        return false;
    }
    stream << "{\n  \"schema\": 1\n}\n";
    if (!stream) {
        error = failure("project.new", "io_error", "failed to write " + path.string(),
                        static_cast<int>(ExitCode::Runtime));
        return false;
    }
    return true;
}

Response projectNew(const Options& options) {
    std::string target = options.value("dir");
    if (target.empty() && options.positionals.size() > 2U) {
        target = options.positionals[2];
    }
    std::string name = options.value("name");
    if (target.empty() && !name.empty()) {
        target = name;
    }
    if (target.empty()) {
        return failure("project.new", "invalid_argument",
                       "project.new requires a directory or --dir/--name",
                       static_cast<int>(ExitCode::Usage));
    }

    const std::filesystem::path root = absolutePath(target);
    if (name.empty()) {
        name = root.filename().string();
    }
    if (name.empty()) {
        return failure("project.new", "invalid_argument", "project name is empty",
                       static_cast<int>(ExitCode::Usage));
    }

    std::error_code code;
    if (std::filesystem::exists(root, code)) {
        if (!std::filesystem::is_directory(root, code)) {
            return failure("project.new", "validation_failed",
                           "project path is not a directory: " + root.string(),
                           static_cast<int>(ExitCode::Invalid));
        }
        if (!options.flag("force") && !std::filesystem::is_empty(root, code)) {
            return failure("project.new", "validation_failed",
                           "project directory is not empty: " + root.string(),
                           static_cast<int>(ExitCode::Invalid));
        }
    }

    JsonValue planned = makeObject();
    addMember(planned, "root", makeString(root.string()));
    addMember(planned, "projectFile", makeString((root / "hobi.project.json").string()));
    addMember(planned, "scene", makeString((root / "scenes" / "main.hbnscene").string()));
    addMember(planned, "name", makeString(name));
    addMember(planned, "dryRun", makeBool(options.dryRun()));
    if (options.dryRun()) {
        addMember(planned, "created", makeBool(false));
        return success("project.new", std::move(planned), "would create project " + root.string());
    }

    const auto create = std::filesystem::create_directories(root / "Assets", code);
    if (!create && code) {
        return failure("project.new", "io_error",
                       "failed to create project directories: " + code.message(),
                       static_cast<int>(ExitCode::Runtime));
    }
    std::filesystem::create_directories(root / "cooked", code);
    std::filesystem::create_directories(root / "scripts", code);
    std::filesystem::create_directories(root / "scenes", code);
    std::filesystem::create_directories(root / "build", code);

    hbn::editor::ProjectConfig project;
    project.schema = 1;
    project.name = name;
    project.version = "0.1.0";
    project.scene = "scenes/main.hbnscene";
    project.assets.package = name;
    project.assets.version = project.version;

    std::string message;
    const std::filesystem::path projectFile = root / "hobi.project.json";
    if (!project.save(projectFile.string(), &message)) {
        return failure("project.new", "save_failed",
                       "failed to write " + projectFile.string() + ": " + message,
                       static_cast<int>(ExitCode::Runtime));
    }
    Response packError;
    if (!writePackFile(root / "pack.json", packError)) {
        return packError;
    }

    hbn::editor::SceneDocument document;
    document.createNew();
    const std::filesystem::path scenePath = root / "scenes" / "main.hbnscene";
    if (!document.save(scenePath.string(), &message)) {
        return failure("project.new", "save_failed",
                       "failed to write " + scenePath.string() + ": " + message,
                       static_cast<int>(ExitCode::Runtime));
    }

    JsonValue result = std::move(planned);
    addMember(result, "created", makeBool(true));
    return success("project.new", std::move(result), "created project " + root.string());
}

Response projectInfo(const Options& options) {
    hbn::editor::ProjectConfig project;
    Response error;
    if (!loadProject(options, project, error)) {
        return error;
    }

    JsonValue result = makeObject();
    addMember(result, "project", projectJson(project));

    hbn::editor::ToolchainConfig toolchain;
    bool toolchainLoaded = false;
    Response toolchainError;
    if (!loadToolchain(options, project, toolchain, toolchainLoaded, toolchainError)) {
        return toolchainError;
    }
    JsonValue toolchainValue = makeObject();
    addMember(toolchainValue, "loaded", makeBool(toolchainLoaded));
    if (toolchainLoaded) {
        addMember(toolchainValue, "file", makeString(toolchain.toolchainFile));
        addMember(toolchainValue, "buildDir", makeString(toolchain.buildDir));
        addMember(toolchainValue, "renderer", makeString(toolchain.renderer));
    }
    addMember(result, "toolchain", std::move(toolchainValue));
    return success("project.info", std::move(result), "project " + project.name);
}

Response projectValidate(const Options& options) {
    hbn::editor::ProjectConfig project;
    Response error;
    if (!loadProject(options, project, error)) {
        return error;
    }

    hbn::editor::ToolchainConfig toolchain;
    bool toolchainLoaded = false;
    if (!loadToolchain(options, project, toolchain, toolchainLoaded, error)) {
        return error;
    }
    const hbn::editor::ProjectDoctorReport report =
        project.doctor(toolchainLoaded ? &toolchain : nullptr);

    JsonValue result = makeObject();
    addMember(result, "project", projectJson(project));
    addMember(result, "doctor", doctorJson(report));

    SceneSession session;
    std::filesystem::path scenePath = project.resolve(project.scene);
    std::error_code code;
    bool sceneOk = std::filesystem::exists(scenePath, code);
    JsonValue scene = makeObject();
    addMember(scene, "path", makeString(scenePath.string()));
    if (sceneOk) {
        if (!openScene(options, session, error)) {
            if (JsonValue* value = mutableMember(error.json, "command"); value != nullptr) {
                *value = makeString("project.validate");
            }
            return error;
        }
        hbn::editor::SceneValidationReport sceneReport;
        const bool valid = session.assetsReady
                               ? session.document.validate(*session.assets, sceneReport)
                               : session.document.validate(sceneReport);
        sceneOk = valid;
        JsonValue issues = makeArray();
        for (const hbn::editor::SceneValidationIssue& issue : sceneReport.issues) {
            JsonValue item = makeObject();
            addMember(item, "severity",
                      makeString(issue.severity == hbn::editor::SceneIssueSeverity::Error
                                     ? "error"
                                     : "warning"));
            addMember(item, "code", makeString(issue.code));
            addMember(item, "message", makeString(issue.message));
            addMember(item, "entity", makeNumber(static_cast<double>(issue.entity.value)));
            addElement(issues, std::move(item));
        }
        addMember(scene, "ok", makeBool(valid));
        addMember(scene, "issues", std::move(issues));
    } else {
        sceneOk = false;
        addMember(scene, "ok", makeBool(false));
        addMember(scene, "issues", makeArray());
        addMember(scene, "error", makeString("scene file not found"));
    }
    addMember(result, "scene", std::move(scene));

    const bool ok = report.ok() && sceneOk;
    addMember(result, "ok", makeBool(ok));
    Response response = success("project.validate", std::move(result),
                                ok ? "project is valid" : "project validation failed");
    if (!ok) {
        markFailure(response, "validation_failed", "project validation failed",
                    static_cast<int>(ExitCode::Invalid));
    }
    return response;
}

Response projectDoctor(const Options& options) {
    hbn::editor::ProjectConfig project;
    Response error;
    if (!loadProject(options, project, error)) {
        return error;
    }

    hbn::editor::ToolchainConfig toolchain;
    bool toolchainLoaded = false;
    if (!loadToolchain(options, project, toolchain, toolchainLoaded, error)) {
        return error;
    }
    const hbn::editor::ProjectDoctorReport report =
        project.doctor(toolchainLoaded ? &toolchain : nullptr);

    JsonValue result = doctorJson(report);
    addMember(result, "toolchainLoaded", makeBool(toolchainLoaded));
    if (toolchainLoaded) {
        addMember(result, "toolchainFile", makeString(toolchain.toolchainFile));
    }
    Response response = success("project.doctor", std::move(result),
                                report.ok() ? "doctor checks passed" : "doctor found problems");
    if (!report.ok()) {
        markFailure(response, "validation_failed", "doctor found problems",
                    static_cast<int>(ExitCode::Invalid));
    }
    return response;
}

} // namespace

Response runProject(const Options& options) {
    const std::string subcommand =
        options.positionals.size() > 1U ? options.positionals[1] : std::string{};
    if (subcommand == "new") {
        return projectNew(options);
    }
    if (subcommand == "info") {
        return projectInfo(options);
    }
    if (subcommand == "validate") {
        return projectValidate(options);
    }
    if (subcommand == "doctor") {
        return projectDoctor(options);
    }
    return failure("project", "unknown_command",
                   "unknown project command: " + subcommand +
                       " (expected new, info, validate, doctor)",
                   static_cast<int>(ExitCode::Usage));
}

} // namespace hobi::cli
