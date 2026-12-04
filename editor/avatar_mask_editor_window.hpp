#pragma once

#include <hbn/editor/editor_animator_document.hpp>
#include <hbn/editor/editor_avatar_mask_document.hpp>

#include <array>
#include <string>
#include <string_view>

namespace hbn::platform {
class IFileSystem;
}

namespace hbn::editor {

// Native AvatarMask Editor window. Edits `.hbnmask` documents and can copy the
// resulting bone weights into an Animator layer. Dock/menu integration is AE-150.
class AvatarMaskEditorWindow {
  public:
    void setVisible(bool visible) noexcept;
    [[nodiscard]] bool visible() const noexcept;
    void setFileSystem(platform::IFileSystem* files) noexcept;
    void setTargetAnimator(AnimatorDocument* animator, int layer) noexcept;

    bool createNew();
    bool openFile(std::string_view path, platform::IFileSystem& files,
                  std::string* error = nullptr);
    bool saveToFile(std::string_view path, platform::IFileSystem& files,
                    std::string* error = nullptr);
    bool applyToAnimatorLayer();

    [[nodiscard]] AvatarMaskDocument& document() noexcept;
    [[nodiscard]] const AvatarMaskDocument& document() const noexcept;
    void draw();

  private:
    void drawToolbar();
    void drawBones();
    void drawValidation();
    void reportStatus(std::string message);

    AvatarMaskDocument document_;
    platform::IFileSystem* files_ = nullptr;
    AnimatorDocument* animator_ = nullptr;
    int layer_ = 0;
    AvatarMaskValidationReport validation_;
    std::string status_;
    bool visible_ = false;
    std::array<char, 512> pathBuffer_{};
    std::array<char, 128> maskName_{"AvatarMask"};
    std::array<char, 128> boneName_{"Bone"};
    float newWeight_ = 1.0F;
};

} // namespace hbn::editor
