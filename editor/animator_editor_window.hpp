#pragma once

#include <hbn/editor/editor_animator_document.hpp>

#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace hbn {
class World;
}

namespace hbn::platform {
class IFileSystem;
}

namespace hbn::editor {

// Native Animator Editor window. The document is the editing model; this class
// covers the layer/parameter/state/BlendTree/transition inspector surface and
// Apply/Bake. It is not docked into the editor shell yet; AE-150 owns layout,
// asset-browser entry points and localization.
class AnimatorEditorWindow {
  public:
    void setVisible(bool visible) noexcept;
    [[nodiscard]] bool visible() const noexcept;
    void setFileSystem(platform::IFileSystem* files) noexcept;
    void setTarget(World* world, entt::entity entity) noexcept;

    bool createNew(std::vector<asset::AssetGuid> clips);
    bool openFile(std::string_view path, platform::IFileSystem& files,
                  std::string* error = nullptr);
    bool saveToFile(std::string_view path, platform::IFileSystem& files,
                    std::string* error = nullptr);

    [[nodiscard]] AnimatorDocument& document() noexcept;
    [[nodiscard]] const AnimatorDocument& document() const noexcept;

    void draw();

  private:
    void drawToolbar();
    void drawParameters();
    void drawLayers();
    void drawStateInspector();
    void drawTransitionInspector();
    void drawValidation();
    void syncNameBuffers();
    void validate();
    void reportStatus(std::string message);

    AnimatorDocument document_;
    platform::IFileSystem* files_ = nullptr;
    World* world_ = nullptr;
    entt::entity target_ = entt::null;
    AnimatorValidationReport validation_;
    std::string status_;
    bool visible_ = false;

    int selectedLayer_ = 0;
    int selectedState_ = -1;
    int selectedTransition_ = -1;
    std::array<char, 512> pathBuffer_{};
    std::array<char, 128> layerName_{"Layer"};
    std::array<char, 128> stateName_{"State"};
    std::array<char, 128> parameterName_{"Parameter"};
    std::array<char, 256> clipGuid_{};
    int newStateClip_ = 0;
    int newParameterType_ = 1;
    std::vector<int> transitionConditionParameters_;
};

} // namespace hbn::editor
