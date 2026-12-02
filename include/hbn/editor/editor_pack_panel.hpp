#pragma once

#include <hbn/editor/editor_console.hpp>

#include <functional>
#include <string>
#include <string_view>

namespace hbn::editor {

struct EditorPackConfig {
    std::string packagerPath;
    std::string gamePath;
    std::string assetsRoot;
    std::string outputDirectory;
    std::string package = "hbn_sample";
    std::string version = "1.0.0";
    std::string scriptAssembly;
    std::string scriptRuntimeConfig;
    std::string scriptBootstrap;
    std::string scriptClass;
    bool force = true;
};

struct EditorPackProcessResult {
    bool started = true;
    int exitCode = -1;
    std::string output;
};

struct EditorPackResult {
    bool success = false;
    int exitCode = -1;
    std::string output;
    std::string error;
};

using EditorPackRunner = std::function<EditorPackProcessResult(const std::string&)>;

class EditorPackPanel {
  public:
    EditorPackPanel(EditorConsole& console, EditorPackConfig config);
    EditorPackPanel(EditorConsole& console, EditorPackConfig config, EditorPackRunner runner);

    bool package(std::string* error = nullptr);

    void setOutputDirectory(std::string directory);
    [[nodiscard]] bool configured() const noexcept;
    [[nodiscard]] const EditorPackConfig& config() const noexcept;
    [[nodiscard]] const EditorPackResult& lastResult() const noexcept;
    [[nodiscard]] std::string commandLine() const;

    static std::string quoteArgument(std::string_view value);

  private:
    EditorConsole* console_ = nullptr;
    EditorPackConfig config_;
    EditorPackRunner runner_;
    EditorPackResult lastResult_;
};

} // namespace hbn::editor
