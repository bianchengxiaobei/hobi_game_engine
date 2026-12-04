#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::platform {
class IFileSystem;
}

namespace hbn::editor {

struct AvatarMaskBone {
    std::string name;
    float weight = 1.0f;
};

enum class AvatarMaskIssueSeverity : std::uint8_t {
    Warning,
    Error,
};

struct AvatarMaskValidationIssue {
    AvatarMaskIssueSeverity severity = AvatarMaskIssueSeverity::Error;
    std::string code;
    std::string message;
};

struct AvatarMaskValidationReport {
    std::vector<AvatarMaskValidationIssue> issues;

    [[nodiscard]] bool ok() const noexcept;
    [[nodiscard]] std::size_t errorCount() const noexcept;
    [[nodiscard]] std::size_t warningCount() const noexcept;
};

// Editable `.hbnmask` document shared by Animator layers and Timeline tracks.
// `boneWeights` mirrors the bone order in `bones`; both are written on save.
class AvatarMaskDocument {
  public:
    explicit AvatarMaskDocument(std::size_t undoLimit = 64);
    ~AvatarMaskDocument();

    AvatarMaskDocument(const AvatarMaskDocument&) = delete;
    AvatarMaskDocument& operator=(const AvatarMaskDocument&) = delete;
    AvatarMaskDocument(AvatarMaskDocument&&) noexcept;
    AvatarMaskDocument& operator=(AvatarMaskDocument&&) noexcept;

    bool createNew(std::string name = "AvatarMask", std::string* error = nullptr);
    bool loadFromText(std::string_view text, std::string* error = nullptr);
    bool loadFromFile(std::string_view path, platform::IFileSystem& files,
                      std::string* error = nullptr);
    [[nodiscard]] std::string toText() const;
    bool saveToFile(std::string_view path, platform::IFileSystem& files,
                    std::string* error = nullptr) const;

    [[nodiscard]] bool isOpen() const noexcept;
    [[nodiscard]] bool isDirty() const noexcept;
    [[nodiscard]] const std::string& path() const noexcept;
    [[nodiscard]] const std::string& name() const noexcept;
    [[nodiscard]] const std::vector<AvatarMaskBone>& bones() const noexcept;

    [[nodiscard]] bool canUndo() const noexcept;
    [[nodiscard]] bool canRedo() const noexcept;
    bool undo();
    bool redo();
    void clearEditHistory();

    bool setName(std::string name, std::string* error = nullptr);
    int addBone(std::string name, float weight, std::string* error = nullptr);
    bool removeBone(int index, std::string* error = nullptr);
    bool setBone(int index, std::string name, float weight, std::string* error = nullptr);
    bool setBoneWeight(int index, float weight, std::string* error = nullptr);

    // Name-heuristic presets; missing bones simply do not contribute.
    void applyUpperBodyPreset();
    void applyLowerBodyPreset();
    void applyLeftSidePreset();
    void applyRightSidePreset();

    [[nodiscard]] std::vector<float> boneWeights() const;
    bool validate(AvatarMaskValidationReport& report) const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::editor
