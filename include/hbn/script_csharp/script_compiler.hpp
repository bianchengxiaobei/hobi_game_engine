#pragma once

#include <string>

namespace hbn::script {

struct ScriptCompileConfig {
    std::string projectPath;
    std::string outputDirectory;
    std::string configuration = "Release";
    std::string dotnetExecutable = "dotnet";
    std::string assemblyName;
    std::string scriptingAssemblyPath;
};

struct ScriptCompileResult {
    bool success = false;
    int exitCode = -1;
    std::string output;
    std::string assemblyPath;
};

class ScriptCompiler {
  public:
    bool build(const ScriptCompileConfig& config, ScriptCompileResult& result,
               std::string* error = nullptr);
};

} // namespace hbn::script
