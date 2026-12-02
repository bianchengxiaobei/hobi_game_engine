#pragma once

#include <hbn/editor/editor_console.hpp>
#include <hbn/script_csharp/script_compiler.hpp>
#include <hbn/script_csharp/script_hot_reload.hpp>

#include <string>

namespace hbn::script {
class ScriptService;
}

namespace hbn::editor {

class ScriptBuildPanel {
  public:
    ScriptBuildPanel(EditorConsole& console, hbn::script::ScriptService& service,
                     hbn::script::ScriptCompileConfig config);

    bool compile(std::string* error = nullptr);
    bool startWatch(const hbn::script::ScriptHotReloadConfig& config, std::string* error = nullptr);
    void stopWatch();
    bool poll(std::string* error = nullptr);

    [[nodiscard]] bool watching() const noexcept;
    [[nodiscard]] const hbn::script::ScriptCompileResult& lastBuild() const noexcept;
    [[nodiscard]] const hbn::script::ScriptHotReloadStatus& status() const noexcept;

  private:
    EditorConsole* console_ = nullptr;
    hbn::script::ScriptService* service_ = nullptr;
    hbn::script::ScriptCompileConfig config_;
    hbn::script::ScriptCompiler compiler_;
    hbn::script::ScriptHotReloadController controller_;
    hbn::script::ScriptCompileResult lastBuild_;
};

} // namespace hbn::editor
