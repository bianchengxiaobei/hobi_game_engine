#include <hbn/script_csharp/script_compiler.hpp>

#include "script_compiler_backend.hpp"

#include <filesystem>
#include <string>
#include <system_error>
#include <utility>

namespace hbn::script {
namespace {

void setError(std::string* error, const std::string& message) {
    if (error != nullptr) {
        *error = message;
    }
}

} // namespace

bool ScriptCompiler::build(const ScriptCompileConfig& config, ScriptCompileResult& result,
                           std::string* error) {
    result = {};
    if (config.projectPath.empty()) {
        setError(error, "script project path is required");
        return false;
    }
    if (config.outputDirectory.empty()) {
        setError(error, "script output directory is required");
        return false;
    }

    std::error_code filesystemError;
    const std::filesystem::path projectPath =
        std::filesystem::absolute(config.projectPath, filesystemError);
    if (filesystemError) {
        setError(error, "could not resolve script project path: " + filesystemError.message());
        return false;
    }
    const std::filesystem::path outputDirectory =
        std::filesystem::absolute(config.outputDirectory, filesystemError);
    if (filesystemError) {
        setError(error, "could not resolve script output directory: " + filesystemError.message());
        return false;
    }
    std::filesystem::create_directories(outputDirectory, filesystemError);
    if (filesystemError) {
        setError(error, "could not create script output directory: " + filesystemError.message());
        return false;
    }

    detail::ScriptBuildRequest request;
    request.projectPath = projectPath.string();
    request.outputDirectory = outputDirectory.string();
    request.configuration = config.configuration;
    request.dotnetExecutable = config.dotnetExecutable;
    request.scriptingAssemblyPath = config.scriptingAssemblyPath;

    detail::ScriptBuildProcessResult process;
    if (!detail::runScriptBuild(request, process, error)) {
        result.output = std::move(process.output);
        result.exitCode = process.exitCode;
        return false;
    }

    result.output = std::move(process.output);
    result.exitCode = process.exitCode;
    if (process.exitCode != 0) {
        setError(error, "script build failed with exit code " + std::to_string(process.exitCode));
        return false;
    }

    std::string assemblyName = config.assemblyName;
    if (assemblyName.empty()) {
        assemblyName = projectPath.stem().string();
    }
    result.assemblyPath = (outputDirectory / (assemblyName + ".dll")).string();
    if (!std::filesystem::is_regular_file(result.assemblyPath, filesystemError)) {
        setError(error, "script build did not produce " + result.assemblyPath);
        return false;
    }
    result.success = true;
    return true;
}

} // namespace hbn::script
