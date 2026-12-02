#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::editor {

struct EditorPluginAllocation {
    std::string name;
    std::size_t count = 0;
    std::size_t bytes = 0;
};

struct EditorPluginView {
    std::string name;
    std::string version;
    std::string path;
    std::string state;
    std::string lastError;
    std::uint32_t apiVersion = 0;
    std::size_t entities = 0;
    std::size_t componentTypes = 0;
    std::size_t componentBytes = 0;
    std::size_t systems = 0;
    std::size_t assets = 0;
    std::size_t assetTypes = 0;
    std::size_t maxEntities = 0;
    std::size_t maxComponentTypes = 0;
    std::size_t maxComponentBytes = 0;
    std::size_t maxSystems = 0;
    std::size_t maxAssets = 0;
    double maxSystemUpdateMs = 0.0;
    int maxConsecutiveOverBudget = 0;
    std::vector<EditorPluginAllocation> componentAllocations;
    std::vector<EditorPluginAllocation> leakedAllocations;
    std::size_t hostRefs = 0;
    bool sticky = false;
    bool libraryLoaded = false;
    bool enabled = true;
    bool quarantined = false;
    bool canReload = false;
};

struct EditorPluginActions {
    std::function<std::vector<EditorPluginView>()> refresh;
    std::function<bool(std::string_view name, std::string* error)> load;
    std::function<bool(std::string_view name, std::string* error)> unload;
    std::function<bool(std::string_view name, std::string* error)> reload;
    std::function<bool(std::string_view name, bool enabled, std::string* error)> setEnabled;
};

class EditorPluginPanel {
  public:
    EditorPluginPanel();
    explicit EditorPluginPanel(EditorPluginActions actions);

    void setActions(EditorPluginActions actions);
    void refresh();

    bool load(std::string_view name, std::string* error = nullptr);
    bool unload(std::string_view name, std::string* error = nullptr);
    bool reload(std::string_view name, std::string* error = nullptr);
    bool setEnabled(std::string_view name, bool enabled, std::string* error = nullptr);

    const std::vector<EditorPluginView>& entries() const noexcept;
    const std::string& status() const noexcept;
    const std::string& lastError() const noexcept;

  private:
    bool runAction(const std::function<bool(std::string_view, std::string*)>& action,
                   std::string_view name, const char* success, std::string* error);
    bool runToggleAction(std::string_view name, bool enabled, std::string* error);

    EditorPluginActions actions_;
    std::vector<EditorPluginView> entries_;
    std::string status_;
    std::string lastError_;
};

} // namespace hbn::editor
