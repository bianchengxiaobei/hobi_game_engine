#pragma once

#include <hbn/input/input_actions.hpp>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::editor {

struct EditorInputActionRow {
    std::string map;
    std::string name;
    hbn::InputActionType type = hbn::InputActionType::Button;
    std::string controlType;
    std::size_t bindingCount = 0;
};

struct EditorInputBindingRow {
    std::string action;
    std::string id;
    std::string path;
    std::string defaultPath;
    std::string groups;
    std::string processors;
    std::string interactions;
    int index = -1;
    bool composite = false;
    bool partOfComposite = false;
};

/// Editor-side view of an InputActionAsset and its user override file.
/// Loads project/default assets, captures rebinds, and saves overrides atomically.
class EditorInputPanel {
  public:
    EditorInputPanel();
    ~EditorInputPanel();

    EditorInputPanel(const EditorInputPanel&) = delete;
    EditorInputPanel& operator=(const EditorInputPanel&) = delete;

    bool load(std::string assetPath, std::string overridesPath, std::string* error = nullptr);
    bool reload(std::string* error = nullptr);
    bool save(std::string* error = nullptr);

    void beginCapture(std::string action, std::string bindingId);
    void cancelCapture();
    bool captureActive() const noexcept { return captureActive_; }
    const std::string& captureAction() const noexcept { return captureAction_; }
    const std::string& captureBindingId() const noexcept { return captureBindingId_; }

    bool applyCapturedPath(std::string_view path, std::string* error = nullptr);
    bool resetBinding(std::string_view action, std::string_view bindingId,
                      std::string* error = nullptr);

    bool loaded() const noexcept { return loaded_; }
    bool dirty() const noexcept { return dirty_; }
    const std::string& assetPath() const noexcept { return assetPath_; }
    const std::string& overridesPath() const noexcept { return overridesPath_; }
    const std::string& source() const noexcept { return source_; }
    const std::string& status() const noexcept { return status_; }
    const std::vector<EditorInputActionRow>& actions() const noexcept { return actions_; }
    std::vector<EditorInputBindingRow> bindings(std::string_view action = {}) const;
    const hbn::InputActionAsset& asset() const noexcept { return asset_; }

  private:
    void refreshRows();
    bool loadAsset(std::string* error);
    bool loadOverrides(std::string* error);

    hbn::InputActionAsset asset_;
    std::string assetPath_;
    std::string overridesPath_;
    std::string source_;
    std::string status_;
    std::vector<EditorInputActionRow> actions_;
    std::vector<EditorInputBindingRow> bindings_;
    std::string captureAction_;
    std::string captureBindingId_;
    bool loaded_ = false;
    bool dirty_ = false;
    bool captureActive_ = false;
};

} // namespace hbn::editor
