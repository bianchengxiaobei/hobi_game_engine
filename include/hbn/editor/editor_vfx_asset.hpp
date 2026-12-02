#pragma once

#include <hbn/vfx/vfx_asset.hpp>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::editor {

struct VfxAssetAuditIssue {
    std::string path;
    std::string message;
};

struct VfxAssetAuditResult {
    std::size_t scanned = 0;
    std::size_t valid = 0;
    std::vector<VfxAssetAuditIssue> issues;
};

// Scans every `.vfx.json` below an asset root, parses it, validates the effect,
// and reports missing GPU companions.
VfxAssetAuditResult auditVfxAssets(std::string_view assetRoot);

// Headless authoring session for one portable `.vfx.json` effect. The editor
// window lives in the executable; this class owns load/save, dirty tracking,
// validation, and revert semantics so they can be tested without ImGui.
class EditorVfxAssetEditor {
  public:
    bool openFile(std::string_view path, std::string* error = nullptr);
    bool openJson(std::string_view json, std::string sourcePath = {}, std::string* error = nullptr);
    bool open(hbn::vfx::VfxEffectDesc effect, hbn::vfx::VfxEffectAssetMetadata metadata,
              std::string sourcePath = {}, std::string* error = nullptr);
    void close();

    [[nodiscard]] bool isOpen() const noexcept;
    [[nodiscard]] hbn::vfx::VfxEffectDesc& effect() noexcept;
    [[nodiscard]] const hbn::vfx::VfxEffectDesc& effect() const noexcept;
    [[nodiscard]] hbn::vfx::VfxEffectAssetMetadata& metadata() noexcept;
    [[nodiscard]] const hbn::vfx::VfxEffectAssetMetadata& metadata() const noexcept;
    [[nodiscard]] const std::string& sourcePath() const noexcept;

    [[nodiscard]] bool dirty() const noexcept;
    // Captures the current effect/metadata before an edit. Call once per UI
    // edit gesture; continuous drags should not push every frame.
    void recordUndo();
    void recordUndo(const hbn::vfx::VfxEffectDesc& effect,
                    const hbn::vfx::VfxEffectAssetMetadata& metadata);
    [[nodiscard]] bool canUndo() const noexcept;
    [[nodiscard]] bool canRedo() const noexcept;
    bool undo();
    bool redo();
    [[nodiscard]] bool validate(std::string* error = nullptr) const;
    bool save(std::string* error = nullptr);
    bool saveAs(std::string_view path, std::string* error = nullptr);
    bool reload(std::string* error = nullptr);
    bool revert();

    [[nodiscard]] const std::string& error() const noexcept;
    void clearError() noexcept;

  private:
    struct Snapshot {
        hbn::vfx::VfxEffectDesc effect;
        hbn::vfx::VfxEffectAssetMetadata metadata;
    };

    bool fail(std::string message, std::string* error);
    void pushUndo(Snapshot snapshot);
    void clearHistory();

    hbn::vfx::VfxEffectDesc effect_;
    hbn::vfx::VfxEffectDesc appliedEffect_;
    hbn::vfx::VfxEffectAssetMetadata metadata_;
    hbn::vfx::VfxEffectAssetMetadata appliedMetadata_;
    std::string sourcePath_;
    std::string error_;
    std::vector<Snapshot> undoStack_;
    std::vector<Snapshot> redoStack_;
    static constexpr std::size_t kUndoLimit = 128;
    bool open_ = false;
};

} // namespace hbn::editor
