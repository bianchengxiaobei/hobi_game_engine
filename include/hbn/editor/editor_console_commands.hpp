#pragma once

#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>

#include <hbn/diagnostics/console.hpp>

namespace hbn {

class World;

namespace asset {
class AssetService;
}

namespace scene {
struct SceneSettingsReferences;
}

} // namespace hbn

namespace hbn::editor {

class EditorCommandService;
class EditorCommandStack;

struct EditorConsoleCommandContext {
    std::function<hbn::World*()> activeWorld;
    std::function<hbn::asset::AssetService*()> assets;
    std::function<hbn::scene::SceneSettingsReferences*()> settings;
    std::function<bool()> pieActive;
};

class EditorConsoleCommands {
  public:
    EditorConsoleCommands(hbn::diagnostics::ConsoleService& console, EditorCommandService& service,
                          EditorCommandStack& history);
    ~EditorConsoleCommands();

    EditorConsoleCommands(const EditorConsoleCommands&) = delete;
    EditorConsoleCommands& operator=(const EditorConsoleCommands&) = delete;

    void setContext(EditorConsoleCommandContext context);
    bool registerCommands();
    bool isWriteCommand(std::string_view name) const;
    hbn::diagnostics::ConsoleResult execute(std::string_view command,
                                            std::span<const std::string_view> args);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::editor
