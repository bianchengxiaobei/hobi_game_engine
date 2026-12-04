#include <hbn/editor/editor_input_panel.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

namespace hbn::editor {
namespace {

bool setError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

bool readTextFile(const std::string& path, std::string& text, std::string* error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return setError(error, "failed to open " + path);
    }
    text.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    return true;
}

bool writeTextFileAtomically(const std::string& path, std::string_view text, std::string* error) {
    std::error_code code;
    const std::filesystem::path target(path);
    if (target.has_parent_path()) {
        std::filesystem::create_directories(target.parent_path(), code);
        if (code) {
            return setError(error, "failed to create " + target.parent_path().string() + ": " +
                                       code.message());
        }
    }
    const std::filesystem::path temporary = target.string() + ".tmp";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        if (!file) {
            return setError(error, "failed to open " + temporary.string());
        }
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        if (!file) {
            return setError(error, "failed to write " + temporary.string());
        }
    }
    std::filesystem::remove(target, code);
    code.clear();
    std::filesystem::rename(temporary, target, code);
    if (code) {
        return setError(error, "failed to replace " + path + ": " + code.message());
    }
    return true;
}

} // namespace

EditorInputPanel::EditorInputPanel() = default;
EditorInputPanel::~EditorInputPanel() = default;

bool EditorInputPanel::load(std::string assetPath, std::string overridesPath, std::string* error) {
    assetPath_ = std::move(assetPath);
    overridesPath_ = std::move(overridesPath);
    loaded_ = false;
    dirty_ = false;
    captureActive_ = false;
    captureAction_.clear();
    captureBindingId_.clear();
    if (!loadAsset(error)) {
        return false;
    }
    if (!loadOverrides(error)) {
        return false;
    }
    loaded_ = true;
    refreshRows();
    status_ = "loaded " + source_ + " (" + std::to_string(actions_.size()) + " actions)";
    return true;
}

bool EditorInputPanel::reload(std::string* error) {
    const std::string asset = assetPath_;
    const std::string overrides = overridesPath_;
    return load(asset, overrides, error);
}

bool EditorInputPanel::loadAsset(std::string* error) {
    if (assetPath_.empty()) {
        source_ = "builtin";
        return hbn::InputActionAsset::loadFromDefault(asset_, error);
    }
    source_ = "file";
    return hbn::InputActionAsset::loadFromFile(assetPath_, asset_, error);
}

bool EditorInputPanel::loadOverrides(std::string* error) {
    if (overridesPath_.empty()) {
        return true;
    }
    std::error_code code;
    if (!std::filesystem::is_regular_file(overridesPath_, code)) {
        return true;
    }
    std::string json;
    if (!readTextFile(overridesPath_, json, error)) {
        return false;
    }
    std::vector<std::string> warnings;
    if (!asset_.loadOverrides(json, &warnings, error)) {
        return false;
    }
    if (!warnings.empty()) {
        status_ = warnings.front();
    }
    return true;
}

void EditorInputPanel::refreshRows() {
    actions_.clear();
    bindings_.clear();
    for (const hbn::InputActionInfo& action : asset_.actions()) {
        EditorInputActionRow row;
        row.map = action.map;
        row.name = action.name;
        row.type = action.type;
        row.controlType = action.controlType;
        row.bindingCount = 0;
        actions_.push_back(std::move(row));
    }
    for (const hbn::InputBindingInfo& binding : asset_.bindings()) {
        EditorInputBindingRow row;
        row.action = binding.action;
        row.id = binding.id;
        row.path = binding.path;
        row.defaultPath = binding.defaultPath;
        row.groups = binding.groups;
        row.processors = binding.processors;
        row.interactions = binding.interactions;
        row.index = binding.index;
        row.composite = binding.composite;
        row.partOfComposite = binding.partOfComposite;
        bindings_.push_back(std::move(row));
    }
    for (EditorInputActionRow& action : actions_) {
        action.bindingCount = static_cast<std::size_t>(std::count_if(
            bindings_.begin(), bindings_.end(), [&action](const EditorInputBindingRow& binding) {
                return binding.action == action.name;
            }));
    }
}

std::vector<EditorInputBindingRow> EditorInputPanel::bindings(std::string_view action) const {
    std::vector<EditorInputBindingRow> result;
    for (const EditorInputBindingRow& binding : bindings_) {
        if (action.empty() || binding.action == action) {
            result.push_back(binding);
        }
    }
    return result;
}

void EditorInputPanel::beginCapture(std::string action, std::string bindingId) {
    captureAction_ = std::move(action);
    captureBindingId_ = std::move(bindingId);
    captureActive_ = !captureAction_.empty() && !captureBindingId_.empty();
    if (captureActive_) {
        status_ = "press a key or mouse button for " + captureAction_;
    }
}

void EditorInputPanel::cancelCapture() {
    captureActive_ = false;
    captureAction_.clear();
    captureBindingId_.clear();
    status_ = "capture canceled";
}

bool EditorInputPanel::applyCapturedPath(std::string_view path, std::string* error) {
    if (!captureActive_) {
        return setError(error, "no binding capture is active");
    }
    if (path.empty()) {
        return setError(error, "captured input path is empty");
    }
    if (!asset_.setBindingOverride(captureAction_, captureBindingId_, path, error)) {
        return false;
    }
    captureActive_ = false;
    dirty_ = true;
    refreshRows();
    if (!save(error)) {
        return false;
    }
    status_ = "bound " + captureAction_ + " to " + std::string(path);
    captureAction_.clear();
    captureBindingId_.clear();
    return true;
}

bool EditorInputPanel::resetBinding(std::string_view action, std::string_view bindingId,
                                    std::string* error) {
    if (!asset_.resetBindingOverride(action, bindingId, error)) {
        return false;
    }
    dirty_ = true;
    refreshRows();
    if (!save(error)) {
        return false;
    }
    status_ = "reset " + std::string(action);
    return true;
}

bool EditorInputPanel::save(std::string* error) {
    if (overridesPath_.empty()) {
        return setError(error, "overrides path is empty");
    }
    std::string json;
    if (!asset_.saveOverrides(json, error)) {
        return false;
    }
    if (!writeTextFileAtomically(overridesPath_, json, error)) {
        return false;
    }
    dirty_ = false;
    status_ = "saved " + overridesPath_;
    return true;
}

} // namespace hbn::editor
