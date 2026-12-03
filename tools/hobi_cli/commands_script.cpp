#include "commands.hpp"

#include <hbn/script_csharp/script_compiler.hpp>

#include <filesystem>
#include <string>
#include <system_error>
#include <utility>

namespace hobi::cli {
namespace {

Response relabel(Response response, const std::string& command) {
    if (JsonValue* value = mutableMember(response.json, "command"); value != nullptr) {
        *value = makeString(command);
    }
    return response;
}

Response scriptBuild(const Options& options) {
    hbn::editor::ProjectConfig project;
    Response error;
    if (!loadProject(options, project, error)) {
        return relabel(std::move(error), "script.build");
    }

    if (project.scripts.project.empty()) {
        return failure("script.build", "invalid_project",
                       "project does not configure scripts.project",
                       static_cast<int>(ExitCode::Invalid));
    }

    const std::filesystem::path projectPath = project.resolve(project.scripts.project);
    std::error_code filesystemError;
    if (!std::filesystem::is_regular_file(projectPath, filesystemError)) {
        return failure("script.build", "not_found",
                       "script project not found: " + projectPath.string(),
                       static_cast<int>(ExitCode::NotFound));
    }

    std::string outputValue = options.value("output");
    if (outputValue.empty()) {
        outputValue = project.scripts.output;
    }
    if (outputValue.empty() && !project.scripts.assembly.empty()) {
        outputValue = std::filesystem::path(project.scripts.assembly).parent_path().string();
    }
    if (outputValue.empty()) {
        return failure("script.build", "invalid_project",
                       "project does not configure scripts.output",
                       static_cast<int>(ExitCode::Invalid));
    }

    const std::filesystem::path outputDirectory = project.resolve(outputValue);
    std::string assemblyName = options.value("assembly-name");
    if (assemblyName.empty() && !project.scripts.assembly.empty()) {
        assemblyName = std::filesystem::path(project.scripts.assembly).stem().string();
    }

    std::string bootstrapValue = project.scripts.bootstrap;
    if (bootstrapValue.empty()) {
        hbn::editor::ToolchainConfig toolchain;
        bool toolchainLoaded = false;
        Response toolchainError;
        if (!loadToolchain(options, project, toolchain, toolchainLoaded, toolchainError)) {
            return relabel(std::move(toolchainError), "script.build");
        }
        if (toolchainLoaded) {
            bootstrapValue = toolchain.scripting.bootstrap;
        }
    }
    if (!bootstrapValue.empty()) {
        const std::filesystem::path bootstrapPath = project.resolve(bootstrapValue);
        if (!std::filesystem::is_regular_file(bootstrapPath, filesystemError)) {
            return failure("script.build", "not_found",
                           "script bootstrap assembly not found: " + bootstrapPath.string(),
                           static_cast<int>(ExitCode::NotFound));
        }
    }

    hbn::script::ScriptCompileConfig config;
    config.projectPath = projectPath.string();
    config.outputDirectory = outputDirectory.string();
    config.configuration = options.value("config", "Release");
    config.assemblyName = assemblyName;
    if (!bootstrapValue.empty()) {
        config.scriptingAssemblyPath = project.resolve(bootstrapValue);
    }

    std::filesystem::path plannedAssembly = outputDirectory;
    if (!assemblyName.empty()) {
        plannedAssembly /= assemblyName + ".dll";
    } else {
        plannedAssembly /= projectPath.stem().string() + ".dll";
    }

    JsonValue result = makeObject();
    addMember(result, "project", makeString(projectPath.string()));
    addMember(result, "configuration", makeString(config.configuration));
    addMember(result, "output", makeString(outputDirectory.string()));
    addMember(result, "assembly", makeString(plannedAssembly.string()));
    addMember(result, "dryRun", makeBool(options.dryRun()));

    if (options.dryRun()) {
        addMember(result, "built", makeBool(false));
        return success("script.build", std::move(result),
                       "would build scripts for " + projectPath.string());
    }

    hbn::script::ScriptCompiler compiler;
    hbn::script::ScriptCompileResult compiled;
    std::string message;
    const bool ok = compiler.build(config, compiled, &message);
    if (!compiled.assemblyPath.empty()) {
        if (JsonValue* value = mutableMember(result, "assembly"); value != nullptr) {
            *value = makeString(compiled.assemblyPath);
        }
    }
    addMember(result, "built", makeBool(ok));
    addMember(result, "success", makeBool(compiled.success));
    addMember(result, "exitCode", makeNumber(compiled.exitCode));
    addMember(result, "compilerOutput", makeString(compiled.output));

    Response response =
        success("script.build", std::move(result),
                ok ? "built scripts " + compiled.assemblyPath : "script build failed");
    if (!ok) {
        markFailure(response, "script_build_failed",
                    message.empty() ? "script build failed" : message,
                    static_cast<int>(ExitCode::Runtime));
    }
    return response;
}

} // namespace

Response runScript(const Options& options) {
    const std::string subcommand =
        options.positionals.size() > 1U ? options.positionals[1] : std::string{};
    if (subcommand == "build") {
        return scriptBuild(options);
    }
    return failure("script", "unknown_command",
                   "unknown script command: " + subcommand + " (expected build)",
                   static_cast<int>(ExitCode::Usage));
}

} // namespace hobi::cli
