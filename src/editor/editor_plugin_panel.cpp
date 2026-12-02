#include <hbn/editor/editor_plugin_panel.hpp>

#include <utility>

namespace hbn::editor {
namespace {

void setError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

} // namespace

EditorPluginPanel::EditorPluginPanel() = default;

EditorPluginPanel::EditorPluginPanel(EditorPluginActions actions) : actions_(std::move(actions)) {}

void EditorPluginPanel::setActions(EditorPluginActions actions) { actions_ = std::move(actions); }

void EditorPluginPanel::refresh() {
    if (!actions_.refresh) {
        entries_.clear();
        lastError_ = "plugin panel actions are unavailable";
        return;
    }
    entries_ = actions_.refresh();
}

bool EditorPluginPanel::runAction(const std::function<bool(std::string_view, std::string*)>& action,
                                  std::string_view name, const char* success, std::string* error) {
    if (!action) {
        setError(error, "plugin panel action is unavailable");
        lastError_ = "plugin panel action is unavailable";
        return false;
    }

    std::string actionError;
    if (!action(name, &actionError)) {
        lastError_ = actionError;
        setError(error, actionError);
        return false;
    }

    status_ = std::string(success) + ": " + std::string(name);
    lastError_.clear();
    refresh();
    return true;
}

bool EditorPluginPanel::runToggleAction(std::string_view name, bool enabled, std::string* error) {
    if (!actions_.setEnabled) {
        setError(error, "plugin panel action is unavailable");
        lastError_ = "plugin panel action is unavailable";
        return false;
    }

    std::string actionError;
    if (!actions_.setEnabled(name, enabled, &actionError)) {
        lastError_ = actionError;
        setError(error, actionError);
        return false;
    }

    status_ = std::string(enabled ? "enabled" : "disabled") + ": " + std::string(name);
    lastError_.clear();
    refresh();
    return true;
}

bool EditorPluginPanel::load(std::string_view name, std::string* error) {
    return runAction(actions_.load, name, "loaded", error);
}

bool EditorPluginPanel::unload(std::string_view name, std::string* error) {
    return runAction(actions_.unload, name, "unloaded", error);
}

bool EditorPluginPanel::reload(std::string_view name, std::string* error) {
    return runAction(actions_.reload, name, "reloaded", error);
}

bool EditorPluginPanel::setEnabled(std::string_view name, bool enabled, std::string* error) {
    return runToggleAction(name, enabled, error);
}

const std::vector<EditorPluginView>& EditorPluginPanel::entries() const noexcept {
    return entries_;
}

const std::string& EditorPluginPanel::status() const noexcept { return status_; }

const std::string& EditorPluginPanel::lastError() const noexcept { return lastError_; }

} // namespace hbn::editor
