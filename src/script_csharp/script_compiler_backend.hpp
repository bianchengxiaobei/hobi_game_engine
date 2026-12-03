#pragma once

#include <string>

namespace hbn::script::detail {

struct ScriptBuildRequest {
    std::string projectPath;
    std::string outputDirectory;
    std::string configuration;
    std::string dotnetExecutable;
    std::string scriptingAssemblyPath;
};

struct ScriptBuildProcessResult {
    int exitCode = -1;
    std::string output;
};

bool runScriptBuild(const ScriptBuildRequest& request, ScriptBuildProcessResult& result,
                    std::string* error);

} // namespace hbn::script::detail
