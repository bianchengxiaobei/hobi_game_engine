#pragma once

#include <hbn/editor/editor_clip_document.hpp>
#include <hbn/world/components.hpp>

#include <entt/entity/entity.hpp>

#include <array>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace hbn {
class World;
namespace animation {
class HumanoidAvatar;
struct Pose;
struct Skeleton;
} // namespace animation
} // namespace hbn

namespace hbn::platform {
class IFileSystem;
}

namespace hbn::editor {

// Native Clip Editor window over ClipDocument. Covers channel tree, key edits,
// event track, humanoid state and validation. Live entity preview is wired by
// AE-150; the document remains the single editing model.
class ClipEditorWindow {
  public:
    ClipEditorWindow();
    ~ClipEditorWindow();

    void setVisible(bool visible) noexcept;
    [[nodiscard]] bool visible() const noexcept;
    void setFileSystem(platform::IFileSystem* files) noexcept;
    void setTarget(hbn::World* world, entt::entity entity) noexcept;

    bool createNew();
    bool openFile(std::string_view path, platform::IFileSystem& files,
                  std::string* error = nullptr);
    bool saveToFile(std::string_view path, platform::IFileSystem& files,
                    std::string* error = nullptr);

    [[nodiscard]] ClipDocument& document() noexcept;
    [[nodiscard]] const ClipDocument& document() const noexcept;
    void draw();

  private:
    enum class SelectionKind { None, Bone, Property, Morph, Humanoid };

    void drawToolbar();
    void drawChannelTree();
    void drawCurveEditor();
    void drawEvents();
    void drawValidation();
    void stopPreview();
    void applyPreview();
    [[nodiscard]] const animation::AuthoringCurve* selectedCurve() const;
    bool applySelectedCurve(animation::AuthoringCurve curve);
    void reportStatus(std::string message);

    struct PreviewJoint {
        entt::entity entity = entt::null;
        int boneIndex = -1;
        hbn::LocalTransform transform;
    };

    ClipDocument document_;
    platform::IFileSystem* files_ = nullptr;
    hbn::World* world_ = nullptr;
    entt::entity target_ = entt::null;
    std::unique_ptr<animation::Skeleton> skeleton_;
    std::unique_ptr<animation::Pose> pose_;
    std::unique_ptr<animation::HumanoidAvatar> avatar_;
    std::vector<PreviewJoint> previewJoints_;
    ClipValidationReport validation_;
    std::string status_;
    float previewTime_ = 0.0F;
    bool previewEnabled_ = false;
    bool visible_ = false;
    bool compressed_ = false;

    SelectionKind selection_ = SelectionKind::None;
    int selectedBone_ = -1;
    int selectedProperty_ = -1;
    int selectedMorph_ = -1;
    int selectedComponent_ = 0;
    int selectedAxis_ = 0;
    int selectedKey_ = -1;
    int selectedEvent_ = -1;
    float newKeyTime_ = 0.0F;
    float newKeyValue_ = 0.0F;
    float newEventTime_ = 0.5F;
    std::array<char, 512> pathBuffer_{};
    std::array<char, 64> eventName_{"event"};
};

} // namespace hbn::editor
