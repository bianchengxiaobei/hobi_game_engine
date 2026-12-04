#pragma once

#include <hbn/animation/authoring.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::platform {
class IFileSystem;
}

namespace hbn::animation {
class HumanoidAvatar;
struct Pose;
struct Skeleton;
}

namespace hbn::editor {

enum class ClipIssueSeverity : std::uint8_t {
    Warning,
    Error,
};

struct ClipValidationIssue {
    ClipIssueSeverity severity = ClipIssueSeverity::Error;
    std::string code;
    std::string message;
};

struct ClipValidationReport {
    std::vector<ClipValidationIssue> issues;

    [[nodiscard]] bool ok() const noexcept;
    [[nodiscard]] std::size_t errorCount() const noexcept;
    [[nodiscard]] std::size_t warningCount() const noexcept;
};

struct ClipDocumentSummary {
    bool humanoid = false;
    float length = 0.0f;
    std::size_t bones = 0;
    std::size_t properties = 0;
    std::size_t morphs = 0;
    std::size_t events = 0;
    std::size_t muscles = 0;
};

// Headless model for the Clip Editor. It owns an AuthoringClip and supports
// channel/event edits, validation, undo/redo and `.ab/.abh` load/save. The
// ImGui window and live preview layer on top; runtime playback keeps consuming
// the decoded AnimationClip.
class ClipDocument {
  public:
    explicit ClipDocument(std::size_t undoLimit = 64);
    ~ClipDocument();

    ClipDocument(const ClipDocument&) = delete;
    ClipDocument& operator=(const ClipDocument&) = delete;
    ClipDocument(ClipDocument&&) noexcept;
    ClipDocument& operator=(ClipDocument&&) noexcept;

    bool createNew(float length = 1.0f, bool looping = false, std::string* error = nullptr);

    bool loadFromBytes(std::span<const std::byte> bytes, bool* wasCompressed = nullptr,
                       std::string* error = nullptr);
    bool loadFromFile(std::string_view path, platform::IFileSystem& files,
                      bool* wasCompressed = nullptr, std::string* error = nullptr);
    bool toBytes(bool compressed, std::vector<std::byte>& out,
                 std::string* error = nullptr) const;
    bool saveToFile(std::string_view path, platform::IFileSystem& files, bool compressed,
                    std::string* error = nullptr) const;

    [[nodiscard]] bool isOpen() const noexcept;
    [[nodiscard]] bool isDirty() const noexcept;
    [[nodiscard]] const std::string& path() const noexcept;
    [[nodiscard]] ClipDocumentSummary summary() const;
    [[nodiscard]] const animation::AuthoringClip& clip() const noexcept;

    [[nodiscard]] bool canUndo() const noexcept;
    [[nodiscard]] bool canRedo() const noexcept;
    bool undo();
    bool redo();
    void clearEditHistory();

    bool setLength(float length, std::string* error = nullptr);
    bool setLooping(bool looping, std::string* error = nullptr);
    bool setAverageSpeed(float speed, std::string* error = nullptr);

    int addBoneChannel(int boneIndex, bool position, bool rotation, bool scale,
                       std::string* error = nullptr);
    bool removeBoneChannel(int index, std::string* error = nullptr);
    bool setBoneChannel(int index, animation::AuthoringBoneChannel channel,
                        std::string* error = nullptr);

    int addPropertyChannel(std::uint64_t path, std::uint64_t attribute,
                           std::string* error = nullptr);
    bool removePropertyChannel(int index, std::string* error = nullptr);
    bool setPropertyChannel(int index, animation::AuthoringPropertyChannel channel,
                            std::string* error = nullptr);

    int addMorphChannel(std::uint32_t morphIndex, std::string* error = nullptr);
    bool removeMorphChannel(int index, std::string* error = nullptr);
    bool setMorphChannel(int index, animation::AuthoringMorphChannel channel,
                         std::string* error = nullptr);

    int addEvent(float normalizedTime, std::uint64_t nameHash, std::string* error = nullptr);
    bool removeEvent(int index, std::string* error = nullptr);
    bool setEvent(int index, animation::AuthoringEvent event, std::string* error = nullptr);

    // Enables/disables humanoid authoring. The data copy lets the editor edit
    // all 95 muscle curves plus root/foot/hand curves as one undo step.
    bool setHumanoidData(bool enabled, animation::AuthoringHumanoid data,
                         std::string* error = nullptr);
    bool setMuscleCurve(int index, animation::AuthoringCurve curve,
                        std::string* error = nullptr);

    bool validate(ClipValidationReport& report) const;

    // Offline preview: encodes the authoring clip, decodes it into the runtime
    // representation and samples the requested time. Humanoid clips require a
    // valid avatar; the pose is written only to the caller's Pose.
    bool previewPose(const animation::Skeleton& skeleton, float time, animation::Pose& pose,
                     const animation::HumanoidAvatar* avatar = nullptr,
                     std::string* error = nullptr) const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::editor
