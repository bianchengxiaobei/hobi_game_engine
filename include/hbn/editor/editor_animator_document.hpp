#pragma once

#include <hbn/asset/asset.hpp>
#include <hbn/scene/animator_controller.hpp>
#include <hbn/scene/components.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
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

enum class AnimatorIssueSeverity : std::uint8_t {
    Warning,
    Error,
};

struct AnimatorValidationIssue {
    AnimatorIssueSeverity severity = AnimatorIssueSeverity::Error;
    std::string code;
    std::string message;
};

struct AnimatorValidationReport {
    std::vector<AnimatorValidationIssue> issues;

    [[nodiscard]] bool ok() const noexcept;
    [[nodiscard]] std::size_t errorCount() const noexcept;
    [[nodiscard]] std::size_t warningCount() const noexcept;
};

struct AnimatorDocumentSummary {
    std::size_t clips = 0;
    std::size_t parameters = 0;
    std::size_t layers = 0;
    std::size_t states = 0;
    std::size_t transitions = 0;
};

// Owns one editable `.animator.json` controller. This is the AE-110 editing
// model: parameter/layer/state/transition changes, validation, undo/redo and
// Apply/Bake snapshots. The ImGui window layers on top of this document; the
// runtime still consumes AnimationGraph/AnimatorController components.
class AnimatorDocument {
  public:
    explicit AnimatorDocument(std::size_t undoLimit = 64);
    ~AnimatorDocument();

    AnimatorDocument(const AnimatorDocument&) = delete;
    AnimatorDocument& operator=(const AnimatorDocument&) = delete;
    AnimatorDocument(AnimatorDocument&&) noexcept;
    AnimatorDocument& operator=(AnimatorDocument&&) noexcept;

    // Creates a controller with one Base layer and no states. At least one clip
    // is required before the document can be saved.
    bool createNew(std::vector<asset::AssetGuid> clips, std::string* error = nullptr);

    bool loadFromText(std::string_view text, std::string* error = nullptr);
    bool loadFromFile(std::string_view path, platform::IFileSystem& files,
                      std::string* error = nullptr);
    [[nodiscard]] std::string toText() const;
    bool saveToFile(std::string_view path, platform::IFileSystem& files,
                    std::string* error = nullptr) const;

    [[nodiscard]] bool isOpen() const noexcept;
    [[nodiscard]] bool isDirty() const noexcept;
    [[nodiscard]] const std::string& path() const noexcept;
    [[nodiscard]] AnimatorDocumentSummary summary() const;

    [[nodiscard]] bool canUndo() const noexcept;
    [[nodiscard]] bool canRedo() const noexcept;
    bool undo();
    bool redo();
    void clearEditHistory();

    [[nodiscard]] const scene::AnimatorControllerAsset& asset() const noexcept;

    int addClip(asset::AssetGuid guid, std::string* error = nullptr);
    bool removeClip(int index, std::string* error = nullptr);

    int addParameter(std::string name, AnimationParameterType type, float defaultValue,
                     bool defaultBool, std::string* error = nullptr);
    bool removeParameter(int index, std::string* error = nullptr);
    bool updateParameter(int index, std::string name, AnimationParameterType type,
                         float defaultValue, bool defaultBool, std::string* error = nullptr);

    int addLayer(std::string name, std::string* error = nullptr);
    bool removeLayer(int index, std::string* error = nullptr);
    bool updateLayer(int index, std::string name, bool additive, float weight,
                     float targetWeight, float fadeSpeed,
                     const std::vector<float>& boneMask, std::string* error = nullptr);

    int addState(int layer, std::string name, int clip, std::string* error = nullptr);
    bool removeState(int layer, int state, std::string* error = nullptr);
    bool updateState(int layer, int state, std::string name, int clip, float speed, bool loop,
                     std::string* error = nullptr);
    bool setStateBlendTree(int layer, int state, AnimationBlendMode mode, int parameterX,
                           int parameterY, bool synchronizePhase,
                           std::vector<AnimationBlendSample> samples, std::string* error = nullptr);
    bool setLayerDefaultState(int layer, int state, std::string* error = nullptr);

    int addTransition(int layer, int fromState, int toState, std::string* error = nullptr);
    bool removeTransition(int layer, int transition, std::string* error = nullptr);
    bool updateTransition(int layer, int transition, AnimationGraphTransition value,
                          std::string* error = nullptr);

    // Checks names, clip/parameter/state references, blend trees, transition
    // endpoints and unreachable states. Warnings do not block Apply/Bake.
    bool validate(AnimatorValidationReport& report) const;

    // Copy of the graph with runtime-only fields removed. Apply writes it to the
    // entity's AnimationGraph; controller references stay authoritative at runtime.
    [[nodiscard]] AnimationGraph bakeSnapshot() const;
    bool applyBaked(World& world, entt::entity entity, std::string* error = nullptr) const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::editor
