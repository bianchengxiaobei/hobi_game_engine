#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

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

struct CommandContext {
    hbn::World* world = nullptr;
    hbn::asset::AssetService* assets = nullptr;
    hbn::scene::SceneSettingsReferences* settings = nullptr;
    std::function<void()> beforeMutation;
    std::function<void()> afterMutation;
};

struct CommandResult {
    bool ok = false;
    std::string text;
    std::string json;
    std::string errorCode;
    std::string error;
};

struct EditorCommandInfo {
    std::string name;
    std::string summary;
    bool writes = false;
};

// Executes scene editing commands on the main thread. Structural changes are
// queued through the world command buffer and flushed before execute returns,
// so callers can immediately look up ids created by the command. The service
// never retains the context pointers. Public headers do not expose Parcel or
// hbg types; JSON parsing stays in the implementation.
class EditorCommandService {
  public:
    CommandResult execute(std::string_view command, std::string_view argsJson,
                          const CommandContext& context);
    std::vector<EditorCommandInfo> commands() const;
    std::string schemaJson() const;
};

} // namespace hbn::editor
