#include <hbn/editor/editor_vfx_asset.hpp>

#include <filesystem>
#include <utility>

#if defined(HBN_EDITOR_HAS_VFX)
namespace hbn::editor {
namespace {

bool metadataEqual(const hbn::vfx::VfxEffectAssetMetadata& left,
                   const hbn::vfx::VfxEffectAssetMetadata& right) {
    return left.gpuAssetPath == right.gpuAssetPath;
}

} // namespace

bool EditorVfxAssetEditor::openFile(const std::string_view path, std::string* error) {
    hbn::vfx::VfxEffectDesc effect;
    hbn::vfx::VfxEffectAssetMetadata metadata;
    std::string loadError;
    if (!hbn::vfx::loadVfxEffectAssetFile(std::string(path), effect, metadata, &loadError)) {
        return fail(std::move(loadError), error);
    }
    effect_ = std::move(effect);
    metadata_ = std::move(metadata);
    appliedEffect_ = effect_;
    appliedMetadata_ = metadata_;
    sourcePath_ = std::string(path);
    open_ = true;
    clearHistory();
    error_.clear();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorVfxAssetEditor::openJson(const std::string_view json, std::string sourcePath,
                                    std::string* error) {
    hbn::vfx::VfxEffectDesc effect;
    hbn::vfx::VfxEffectAssetMetadata metadata;
    std::string parseError;
    if (!hbn::vfx::parseVfxEffectAsset(json, effect, metadata, &parseError)) {
        return fail(std::move(parseError), error);
    }
    effect_ = std::move(effect);
    metadata_ = std::move(metadata);
    appliedEffect_ = effect_;
    appliedMetadata_ = metadata_;
    sourcePath_ = std::move(sourcePath);
    open_ = true;
    clearHistory();
    error_.clear();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorVfxAssetEditor::open(hbn::vfx::VfxEffectDesc effect,
                                hbn::vfx::VfxEffectAssetMetadata metadata, std::string sourcePath,
                                std::string* error) {
    std::string validationError;
    if (!hbn::vfx::validateVfxEffectAsset(effect, &validationError)) {
        return fail(std::move(validationError), error);
    }
    effect_ = std::move(effect);
    metadata_ = std::move(metadata);
    appliedEffect_ = effect_;
    appliedMetadata_ = metadata_;
    sourcePath_ = std::move(sourcePath);
    open_ = true;
    clearHistory();
    error_.clear();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void EditorVfxAssetEditor::close() {
    effect_ = {};
    appliedEffect_ = {};
    metadata_ = {};
    appliedMetadata_ = {};
    sourcePath_.clear();
    error_.clear();
    clearHistory();
    open_ = false;
}

bool EditorVfxAssetEditor::isOpen() const noexcept { return open_; }

hbn::vfx::VfxEffectDesc& EditorVfxAssetEditor::effect() noexcept { return effect_; }

const hbn::vfx::VfxEffectDesc& EditorVfxAssetEditor::effect() const noexcept { return effect_; }

hbn::vfx::VfxEffectAssetMetadata& EditorVfxAssetEditor::metadata() noexcept { return metadata_; }

const hbn::vfx::VfxEffectAssetMetadata& EditorVfxAssetEditor::metadata() const noexcept {
    return metadata_;
}

const std::string& EditorVfxAssetEditor::sourcePath() const noexcept { return sourcePath_; }

bool EditorVfxAssetEditor::dirty() const noexcept {
    return effect_ != appliedEffect_ || !metadataEqual(metadata_, appliedMetadata_);
}

void EditorVfxAssetEditor::recordUndo() {
    if (open_) {
        pushUndo(Snapshot{effect_, metadata_});
    }
}

void EditorVfxAssetEditor::recordUndo(const hbn::vfx::VfxEffectDesc& effect,
                                      const hbn::vfx::VfxEffectAssetMetadata& metadata) {
    if (open_) {
        pushUndo(Snapshot{effect, metadata});
    }
}

void EditorVfxAssetEditor::pushUndo(Snapshot snapshot) {
    if (!undoStack_.empty() && undoStack_.back().effect == snapshot.effect &&
        metadataEqual(undoStack_.back().metadata, snapshot.metadata)) {
        redoStack_.clear();
        return;
    }
    if (undoStack_.size() >= kUndoLimit) {
        undoStack_.erase(undoStack_.begin());
    }
    undoStack_.push_back(std::move(snapshot));
    redoStack_.clear();
}

void EditorVfxAssetEditor::clearHistory() {
    undoStack_.clear();
    redoStack_.clear();
}

bool EditorVfxAssetEditor::canUndo() const noexcept { return open_ && !undoStack_.empty(); }

bool EditorVfxAssetEditor::canRedo() const noexcept { return open_ && !redoStack_.empty(); }

bool EditorVfxAssetEditor::undo() {
    if (!canUndo()) {
        return false;
    }
    if (redoStack_.size() >= kUndoLimit) {
        redoStack_.erase(redoStack_.begin());
    }
    redoStack_.push_back(Snapshot{effect_, metadata_});
    effect_ = undoStack_.back().effect;
    metadata_ = undoStack_.back().metadata;
    undoStack_.pop_back();
    error_.clear();
    return true;
}

bool EditorVfxAssetEditor::redo() {
    if (!canRedo()) {
        return false;
    }
    if (undoStack_.size() >= kUndoLimit) {
        undoStack_.erase(undoStack_.begin());
    }
    undoStack_.push_back(Snapshot{effect_, metadata_});
    effect_ = redoStack_.back().effect;
    metadata_ = redoStack_.back().metadata;
    redoStack_.pop_back();
    error_.clear();
    return true;
}

bool EditorVfxAssetEditor::validate(std::string* error) const {
    return hbn::vfx::validateVfxEffectAsset(effect_, error);
}

bool EditorVfxAssetEditor::save(std::string* error) {
    if (!open_) {
        return fail("vfx asset editor is not open", error);
    }
    if (sourcePath_.empty()) {
        return fail("vfx asset has no source path; use saveAs", error);
    }
    return saveAs(sourcePath_, error);
}

bool EditorVfxAssetEditor::saveAs(const std::string_view path, std::string* error) {
    if (!open_) {
        return fail("vfx asset editor is not open", error);
    }
    if (path.empty()) {
        return fail("vfx asset save path is empty", error);
    }
    std::string validationError;
    if (!validate(&validationError)) {
        return fail(std::move(validationError), error);
    }
    std::string saveError;
    if (!hbn::vfx::saveVfxEffectAssetFile(std::string(path), effect_, metadata_, true,
                                          &saveError)) {
        return fail(std::move(saveError), error);
    }
    appliedEffect_ = effect_;
    appliedMetadata_ = metadata_;
    sourcePath_ = std::string(path);
    error_.clear();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorVfxAssetEditor::reload(std::string* error) {
    if (!open_) {
        return fail("vfx asset editor is not open", error);
    }
    if (sourcePath_.empty()) {
        return fail("vfx asset has no source path", error);
    }
    return openFile(sourcePath_, error);
}

bool EditorVfxAssetEditor::revert() {
    if (!open_) {
        return false;
    }
    effect_ = appliedEffect_;
    metadata_ = appliedMetadata_;
    clearHistory();
    error_.clear();
    return true;
}

const std::string& EditorVfxAssetEditor::error() const noexcept { return error_; }

void EditorVfxAssetEditor::clearError() noexcept { error_.clear(); }

bool EditorVfxAssetEditor::fail(std::string message, std::string* error) {
    error_ = std::move(message);
    if (error != nullptr) {
        *error = error_;
    }
    return false;
}

} // namespace hbn::editor

#else

namespace hbn::editor {

bool EditorVfxAssetEditor::openFile(std::string_view, std::string* error) {
    if (error != nullptr) {
        *error = "vfx module is disabled";
    }
    return false;
}

bool EditorVfxAssetEditor::openJson(std::string_view, std::string, std::string* error) {
    if (error != nullptr) {
        *error = "vfx module is disabled";
    }
    return false;
}

bool EditorVfxAssetEditor::open(hbn::vfx::VfxEffectDesc, hbn::vfx::VfxEffectAssetMetadata,
                                std::string, std::string* error) {
    if (error != nullptr) {
        *error = "vfx module is disabled";
    }
    return false;
}

void EditorVfxAssetEditor::close() { open_ = false; }
bool EditorVfxAssetEditor::isOpen() const noexcept { return false; }
hbn::vfx::VfxEffectDesc& EditorVfxAssetEditor::effect() noexcept { return effect_; }
const hbn::vfx::VfxEffectDesc& EditorVfxAssetEditor::effect() const noexcept { return effect_; }
hbn::vfx::VfxEffectAssetMetadata& EditorVfxAssetEditor::metadata() noexcept { return metadata_; }
const hbn::vfx::VfxEffectAssetMetadata& EditorVfxAssetEditor::metadata() const noexcept {
    return metadata_;
}
const std::string& EditorVfxAssetEditor::sourcePath() const noexcept { return sourcePath_; }
bool EditorVfxAssetEditor::dirty() const noexcept { return false; }
void EditorVfxAssetEditor::recordUndo() {}
void EditorVfxAssetEditor::recordUndo(const hbn::vfx::VfxEffectDesc&,
                                      const hbn::vfx::VfxEffectAssetMetadata&) {}
void EditorVfxAssetEditor::pushUndo(Snapshot) {}
void EditorVfxAssetEditor::clearHistory() {}
bool EditorVfxAssetEditor::canUndo() const noexcept { return false; }
bool EditorVfxAssetEditor::canRedo() const noexcept { return false; }
bool EditorVfxAssetEditor::undo() { return false; }
bool EditorVfxAssetEditor::redo() { return false; }
bool EditorVfxAssetEditor::validate(std::string* error) const {
    if (error != nullptr) {
        *error = "vfx module is disabled";
    }
    return false;
}
bool EditorVfxAssetEditor::save(std::string* error) { return saveAs({}, error); }
bool EditorVfxAssetEditor::saveAs(std::string_view, std::string* error) {
    if (error != nullptr) {
        *error = "vfx module is disabled";
    }
    return false;
}
bool EditorVfxAssetEditor::reload(std::string* error) {
    if (error != nullptr) {
        *error = "vfx module is disabled";
    }
    return false;
}
bool EditorVfxAssetEditor::revert() { return false; }
const std::string& EditorVfxAssetEditor::error() const noexcept { return error_; }
void EditorVfxAssetEditor::clearError() noexcept { error_.clear(); }
bool EditorVfxAssetEditor::fail(std::string message, std::string* error) {
    error_ = std::move(message);
    if (error != nullptr) {
        *error = error_;
    }
    return false;
}

} // namespace hbn::editor

#endif

namespace hbn::editor {

VfxAssetAuditResult auditVfxAssets(const std::string_view assetRoot) {
    VfxAssetAuditResult result;
#if defined(HBN_EDITOR_HAS_VFX)
    if (assetRoot.empty()) {
        return result;
    }
    const std::filesystem::path root(assetRoot);
    std::error_code fsError;
    std::filesystem::recursive_directory_iterator iterator(
        root, std::filesystem::directory_options::skip_permission_denied, fsError);
    const std::filesystem::recursive_directory_iterator end;
    for (; !fsError && iterator != end; iterator.increment(fsError)) {
        std::error_code fileError;
        if (!iterator->is_regular_file(fileError) || fileError) {
            continue;
        }
        const std::filesystem::path path = iterator->path();
        if (!path.filename().string().ends_with(".vfx.json")) {
            continue;
        }
        ++result.scanned;
        std::string displayPath = path.generic_string();
        std::error_code relativeError;
        const std::filesystem::path relative = std::filesystem::relative(path, root, relativeError);
        if (!relativeError && !relative.empty()) {
            displayPath = relative.generic_string();
        }

        hbn::vfx::VfxEffectDesc effect;
        hbn::vfx::VfxEffectAssetMetadata metadata;
        std::string error;
        if (!hbn::vfx::loadVfxEffectAssetFile(path.string(), effect, metadata, &error)) {
            result.issues.push_back(VfxAssetAuditIssue{displayPath, std::move(error)});
            continue;
        }
        bool valid = true;
        if (!metadata.gpuAssetPath.empty()) {
            std::string resolved;
            if (!hbn::vfx::resolveVfxCompanionPath(path.string(), metadata.gpuAssetPath, assetRoot,
                                                   resolved)) {
                result.issues.push_back(
                    VfxAssetAuditIssue{displayPath, "missing GPU companion: " + resolved});
                valid = false;
            }
        }
        if (valid) {
            ++result.valid;
        }
    }
#else
    (void)assetRoot;
#endif
    return result;
}

} // namespace hbn::editor
