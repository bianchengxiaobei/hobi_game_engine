#include <hbn/editor/editor_animator_document.hpp>

#include <hbn/platform/file_system.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hbn::editor {
namespace {

void setError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

void clearError(std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
}

void addIssue(AnimatorValidationReport& report, const AnimatorIssueSeverity severity,
              std::string code, std::string message) {
    report.issues.push_back(AnimatorValidationIssue{severity, std::move(code), std::move(message)});
}

bool validIndex(const int index, const std::size_t size) {
    return index >= 0 && static_cast<std::size_t>(index) < size;
}

bool validClip(const scene::AnimatorControllerAsset& asset, const int clip) {
    return validIndex(clip, asset.clips.size());
}

bool validParameter(const AnimationGraph& graph, const int parameter) {
    return validIndex(parameter, graph.parameters.size());
}

bool stateNameExists(const AnimationGraphLayer& layer, const std::string& name, const int ignore) {
    for (std::size_t index = 0; index < layer.states.size(); ++index) {
        if (static_cast<int>(index) != ignore && layer.states[index].name == name) {
            return true;
        }
    }
    return false;
}

bool parameterNameExists(const AnimationGraph& graph, const std::string& name, const int ignore) {
    for (std::size_t index = 0; index < graph.parameters.size(); ++index) {
        if (static_cast<int>(index) != ignore && graph.parameters[index].name == name) {
            return true;
        }
    }
    return false;
}

bool layerNameExists(const AnimationGraph& graph, const std::string& name, const int ignore) {
    for (std::size_t index = 0; index < graph.layers.size(); ++index) {
        if (static_cast<int>(index) != ignore && graph.layers[index].name == name) {
            return true;
        }
    }
    return false;
}

bool validTransition(const scene::AnimatorControllerAsset& asset, const int layerIndex,
                     const AnimationGraphTransition& transition, std::string* error) {
    const AnimationGraphLayer& layer = asset.graph.layers[static_cast<std::size_t>(layerIndex)];
    if (transition.fromState < -1 || transition.fromState >= static_cast<int>(layer.states.size())) {
        setError(error, "transition from-state is out of range");
        return false;
    }
    if (!validIndex(transition.toState, layer.states.size())) {
        setError(error, "transition to-state is out of range");
        return false;
    }
    for (const AnimationTransitionCondition& condition : transition.conditions) {
        if (!validParameter(asset.graph, condition.parameter)) {
            setError(error, "transition condition references an unknown parameter");
            return false;
        }
    }
    return true;
}

} // namespace

bool AnimatorValidationReport::ok() const noexcept { return errorCount() == 0; }

std::size_t AnimatorValidationReport::errorCount() const noexcept {
    return static_cast<std::size_t>(std::count_if(issues.begin(), issues.end(), [](const auto& issue) {
        return issue.severity == AnimatorIssueSeverity::Error;
    }));
}

std::size_t AnimatorValidationReport::warningCount() const noexcept {
    return static_cast<std::size_t>(std::count_if(issues.begin(), issues.end(), [](const auto& issue) {
        return issue.severity == AnimatorIssueSeverity::Warning;
    }));
}

struct AnimatorDocument::Impl {
    struct Snapshot {
        std::vector<asset::AssetGuid> clips;
        AnimationGraph graph;
    };

    scene::AnimatorControllerAsset asset;
    std::string path;
    std::size_t undoLimit = 64;
    std::vector<Snapshot> undo;
    std::vector<Snapshot> redo;
    bool open = false;
    bool dirty = false;

    Snapshot snapshot() const { return Snapshot{asset.clips, asset.graph}; }

    void restore(const Snapshot& state) {
        asset.clips = state.clips;
        asset.graph = state.graph;
    }
};

AnimatorDocument::AnimatorDocument(const std::size_t undoLimit) : impl_(std::make_unique<Impl>()) {
    impl_->undoLimit = undoLimit;
}

AnimatorDocument::~AnimatorDocument() = default;

AnimatorDocument::AnimatorDocument(AnimatorDocument&&) noexcept = default;

AnimatorDocument& AnimatorDocument::operator=(AnimatorDocument&&) noexcept = default;

bool AnimatorDocument::createNew(std::vector<asset::AssetGuid> clips, std::string* error) {
    scene::AnimatorControllerAsset asset;
    asset.clips = std::move(clips);
    asset.graph.enabled = true;
    AnimationGraphLayer layer;
    layer.name = "Base";
    layer.defaultState = -1;
    asset.graph.layers.push_back(std::move(layer));

    impl_->asset = std::move(asset);
    impl_->path.clear();
    impl_->undo.clear();
    impl_->redo.clear();
    impl_->open = true;
    impl_->dirty = false;
    clearError(error);
    return true;
}

bool AnimatorDocument::loadFromText(const std::string_view text, std::string* error) {
    scene::AnimatorControllerAsset parsed;
    std::string parseError;
    if (!scene::parseAnimatorController(text, parsed, &parseError)) {
        setError(error, parseError);
        return false;
    }
    impl_->asset = std::move(parsed);
    impl_->path.clear();
    impl_->undo.clear();
    impl_->redo.clear();
    impl_->open = true;
    impl_->dirty = false;
    clearError(error);
    return true;
}

bool AnimatorDocument::loadFromFile(const std::string_view path, platform::IFileSystem& files,
                                    std::string* error) {
    if (path.empty()) {
        setError(error, "animator file path is empty");
        return false;
    }
    const auto bytes = files.readFile(path);
    if (!bytes) {
        setError(error, "failed to read animator file: " + bytes.error());
        return false;
    }
    const std::string_view text(reinterpret_cast<const char*>(bytes.value().data()),
                                bytes.value().size());
    if (!loadFromText(text, error)) {
        return false;
    }
    impl_->path = std::string(path);
    clearError(error);
    return true;
}

std::string AnimatorDocument::toText() const {
    if (!impl_->open) {
        return {};
    }
    std::string text;
    if (!scene::serializeAnimatorController(impl_->asset, text, nullptr)) {
        return {};
    }
    return text;
}

bool AnimatorDocument::saveToFile(const std::string_view path, platform::IFileSystem& files,
                                  std::string* error) const {
    if (!impl_->open) {
        setError(error, "no animator document is open");
        return false;
    }
    std::string text;
    std::string serializeError;
    if (!scene::serializeAnimatorController(impl_->asset, text, &serializeError)) {
        setError(error, serializeError);
        return false;
    }
    const std::string target(path);
    const std::string temporary = target + ".tmp";
    const auto bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(text.data()),
                                                  text.size());
    if (const auto write = files.writeFile(temporary, bytes); !write) {
        setError(error, "failed to write animator file: " + write.error());
        return false;
    }
    if (const auto replace = files.replaceFile(temporary, target); !replace) {
        (void)files.removeFile(temporary);
        setError(error, "failed to replace animator file: " + replace.error());
        return false;
    }
    impl_->path = target;
    impl_->dirty = false;
    clearError(error);
    return true;
}

bool AnimatorDocument::isOpen() const noexcept { return impl_ != nullptr && impl_->open; }

bool AnimatorDocument::isDirty() const noexcept { return impl_ != nullptr && impl_->dirty; }

const std::string& AnimatorDocument::path() const noexcept { return impl_->path; }

AnimatorDocumentSummary AnimatorDocument::summary() const {
    AnimatorDocumentSummary result;
    if (!impl_->open) {
        return result;
    }
    result.clips = impl_->asset.clips.size();
    result.parameters = impl_->asset.graph.parameters.size();
    result.layers = impl_->asset.graph.layers.size();
    for (const AnimationGraphLayer& layer : impl_->asset.graph.layers) {
        result.states += layer.states.size();
        result.transitions += layer.transitions.size();
    }
    return result;
}

bool AnimatorDocument::canUndo() const noexcept { return !impl_->undo.empty(); }

bool AnimatorDocument::canRedo() const noexcept { return !impl_->redo.empty(); }

bool AnimatorDocument::undo() {
    if (impl_->undo.empty()) {
        return false;
    }
    impl_->redo.push_back(impl_->snapshot());
    impl_->restore(impl_->undo.back());
    impl_->undo.pop_back();
    impl_->dirty = true;
    return true;
}

bool AnimatorDocument::redo() {
    if (impl_->redo.empty()) {
        return false;
    }
    if (!impl_->undo.empty() && impl_->undo.size() >= impl_->undoLimit) {
        impl_->undo.erase(impl_->undo.begin());
    }
    impl_->undo.push_back(impl_->snapshot());
    impl_->restore(impl_->redo.back());
    impl_->redo.pop_back();
    impl_->dirty = true;
    return true;
}

void AnimatorDocument::clearEditHistory() {
    impl_->undo.clear();
    impl_->redo.clear();
}

const scene::AnimatorControllerAsset& AnimatorDocument::asset() const noexcept {
    return impl_->asset;
}

int AnimatorDocument::addClip(const asset::AssetGuid guid, std::string* error) {
    if (!impl_->open) {
        setError(error, "no animator document is open");
        return -1;
    }
    if (impl_->undoLimit > 0) {
        impl_->undo.push_back(impl_->snapshot());
        if (impl_->undo.size() > impl_->undoLimit) {
            impl_->undo.erase(impl_->undo.begin());
        }
    }
    impl_->redo.clear();
    impl_->asset.clips.push_back(guid);
    impl_->dirty = true;
    clearError(error);
    return static_cast<int>(impl_->asset.clips.size()) - 1;
}

bool AnimatorDocument::removeClip(const int index, std::string* error) {
    if (!validClip(impl_->asset, index)) {
        setError(error, "clip index is out of range");
        return false;
    }
    for (const AnimationGraphLayer& layer : impl_->asset.graph.layers) {
        for (const AnimationGraphState& state : layer.states) {
            if (!state.useBlendTree && state.clipIndex == index) {
                setError(error, "clip is referenced by a graph state");
                return false;
            }
            for (const AnimationBlendSample& sample : state.samples) {
                if (sample.clipIndex == index) {
                    setError(error, "clip is referenced by a blend tree");
                    return false;
                }
            }
        }
    }
    if (impl_->undoLimit > 0) {
        impl_->undo.push_back(impl_->snapshot());
        if (impl_->undo.size() > impl_->undoLimit) {
            impl_->undo.erase(impl_->undo.begin());
        }
    }
    impl_->redo.clear();
    impl_->asset.clips.erase(impl_->asset.clips.begin() + index);
    for (AnimationGraphLayer& layer : impl_->asset.graph.layers) {
        for (AnimationGraphState& state : layer.states) {
            if (state.clipIndex > index) {
                --state.clipIndex;
            }
            for (AnimationBlendSample& sample : state.samples) {
                if (sample.clipIndex > index) {
                    --sample.clipIndex;
                }
            }
        }
    }
    impl_->dirty = true;
    clearError(error);
    return true;
}

int AnimatorDocument::addParameter(std::string name, const AnimationParameterType type,
                                   const float defaultValue, const bool defaultBool,
                                   std::string* error) {
    if (name.empty()) {
        setError(error, "parameter name must not be empty");
        return -1;
    }
    if (parameterNameExists(impl_->asset.graph, name, -1)) {
        setError(error, "parameter name must be unique");
        return -1;
    }
    if (impl_->undoLimit > 0) {
        impl_->undo.push_back(impl_->snapshot());
        if (impl_->undo.size() > impl_->undoLimit) {
            impl_->undo.erase(impl_->undo.begin());
        }
    }
    impl_->redo.clear();
    AnimationParameter parameter;
    parameter.name = std::move(name);
    parameter.type = type;
    parameter.defaultValue = defaultValue;
    parameter.defaultBool = defaultBool;
    impl_->asset.graph.parameters.push_back(std::move(parameter));
    impl_->asset.graph.parameterValues.push_back(defaultValue);
    impl_->asset.graph.parameterFlags.push_back(defaultBool ? 1 : 0);
    impl_->dirty = true;
    clearError(error);
    return static_cast<int>(impl_->asset.graph.parameters.size()) - 1;
}

bool AnimatorDocument::removeParameter(const int index, std::string* error) {
    if (!validParameter(impl_->asset.graph, index)) {
        setError(error, "parameter index is out of range");
        return false;
    }
    for (const AnimationGraphLayer& layer : impl_->asset.graph.layers) {
        for (const AnimationGraphState& state : layer.states) {
            if (state.blendParameterX == index || state.blendParameterY == index) {
                setError(error, "parameter is referenced by a blend tree");
                return false;
            }
        }
        for (const AnimationGraphTransition& transition : layer.transitions) {
            for (const AnimationTransitionCondition& condition : transition.conditions) {
                if (condition.parameter == index) {
                    setError(error, "parameter is referenced by a transition condition");
                    return false;
                }
            }
        }
    }
    if (impl_->undoLimit > 0) {
        impl_->undo.push_back(impl_->snapshot());
        if (impl_->undo.size() > impl_->undoLimit) {
            impl_->undo.erase(impl_->undo.begin());
        }
    }
    impl_->redo.clear();
    impl_->asset.graph.parameters.erase(impl_->asset.graph.parameters.begin() + index);
    if (validIndex(index, impl_->asset.graph.parameterValues.size())) {
        impl_->asset.graph.parameterValues.erase(impl_->asset.graph.parameterValues.begin() + index);
    }
    if (validIndex(index, impl_->asset.graph.parameterFlags.size())) {
        impl_->asset.graph.parameterFlags.erase(impl_->asset.graph.parameterFlags.begin() + index);
    }
    for (AnimationGraphLayer& layer : impl_->asset.graph.layers) {
        for (AnimationGraphState& state : layer.states) {
            if (state.blendParameterX > index) --state.blendParameterX;
            if (state.blendParameterY > index) --state.blendParameterY;
        }
        for (AnimationGraphTransition& transition : layer.transitions) {
            for (AnimationTransitionCondition& condition : transition.conditions) {
                if (condition.parameter > index) --condition.parameter;
            }
        }
    }
    impl_->dirty = true;
    clearError(error);
    return true;
}

bool AnimatorDocument::updateParameter(const int index, std::string name,
                                       const AnimationParameterType type,
                                       const float defaultValue, const bool defaultBool,
                                       std::string* error) {
    if (!validParameter(impl_->asset.graph, index)) {
        setError(error, "parameter index is out of range");
        return false;
    }
    if (name.empty() || parameterNameExists(impl_->asset.graph, name, index)) {
        setError(error, "parameter name must be non-empty and unique");
        return false;
    }
    if (impl_->undoLimit > 0) {
        impl_->undo.push_back(impl_->snapshot());
        if (impl_->undo.size() > impl_->undoLimit) {
            impl_->undo.erase(impl_->undo.begin());
        }
    }
    impl_->redo.clear();
    AnimationParameter& parameter = impl_->asset.graph.parameters[static_cast<std::size_t>(index)];
    parameter.name = std::move(name);
    parameter.type = type;
    parameter.defaultValue = defaultValue;
    parameter.defaultBool = defaultBool;
    if (validIndex(index, impl_->asset.graph.parameterValues.size())) {
        impl_->asset.graph.parameterValues[static_cast<std::size_t>(index)] = defaultValue;
    }
    if (validIndex(index, impl_->asset.graph.parameterFlags.size())) {
        impl_->asset.graph.parameterFlags[static_cast<std::size_t>(index)] = defaultBool ? 1 : 0;
    }
    impl_->dirty = true;
    clearError(error);
    return true;
}

int AnimatorDocument::addLayer(std::string name, std::string* error) {
    if (name.empty() || layerNameExists(impl_->asset.graph, name, -1)) {
        setError(error, "layer name must be non-empty and unique");
        return -1;
    }
    if (impl_->undoLimit > 0) {
        impl_->undo.push_back(impl_->snapshot());
        if (impl_->undo.size() > impl_->undoLimit) {
            impl_->undo.erase(impl_->undo.begin());
        }
    }
    impl_->redo.clear();
    AnimationGraphLayer layer;
    layer.name = std::move(name);
    layer.defaultState = -1;
    impl_->asset.graph.layers.push_back(std::move(layer));
    impl_->dirty = true;
    clearError(error);
    return static_cast<int>(impl_->asset.graph.layers.size()) - 1;
}

bool AnimatorDocument::removeLayer(const int index, std::string* error) {
    if (!validIndex(index, impl_->asset.graph.layers.size())) {
        setError(error, "layer index is out of range");
        return false;
    }
    if (impl_->asset.graph.layers.size() <= 1) {
        setError(error, "an animator controller must keep at least one layer");
        return false;
    }
    if (impl_->undoLimit > 0) {
        impl_->undo.push_back(impl_->snapshot());
        if (impl_->undo.size() > impl_->undoLimit) {
            impl_->undo.erase(impl_->undo.begin());
        }
    }
    impl_->redo.clear();
    impl_->asset.graph.layers.erase(impl_->asset.graph.layers.begin() + index);
    impl_->dirty = true;
    clearError(error);
    return true;
}

bool AnimatorDocument::updateLayer(const int index, std::string name, const bool additive,
                                   const float weight, const float targetWeight,
                                   const float fadeSpeed, const std::vector<float>& boneMask,
                                   std::string* error) {
    if (!validIndex(index, impl_->asset.graph.layers.size())) {
        setError(error, "layer index is out of range");
        return false;
    }
    if (name.empty() || layerNameExists(impl_->asset.graph, name, index)) {
        setError(error, "layer name must be non-empty and unique");
        return false;
    }
    if (!std::isfinite(weight) || !std::isfinite(targetWeight) || !std::isfinite(fadeSpeed)) {
        setError(error, "layer weights must be finite");
        return false;
    }
    for (const float value : boneMask) {
        if (!std::isfinite(value)) {
            setError(error, "bone mask values must be finite");
            return false;
        }
    }
    if (impl_->undoLimit > 0) {
        impl_->undo.push_back(impl_->snapshot());
        if (impl_->undo.size() > impl_->undoLimit) {
            impl_->undo.erase(impl_->undo.begin());
        }
    }
    impl_->redo.clear();
    AnimationGraphLayer& layer = impl_->asset.graph.layers[static_cast<std::size_t>(index)];
    layer.name = std::move(name);
    layer.additive = additive;
    layer.weight = weight;
    layer.targetWeight = targetWeight;
    layer.fadeSpeed = fadeSpeed;
    layer.boneMask = boneMask;
    impl_->dirty = true;
    clearError(error);
    return true;
}

int AnimatorDocument::addState(const int layerIndex, std::string name, const int clip,
                               std::string* error) {
    if (!validIndex(layerIndex, impl_->asset.graph.layers.size())) {
        setError(error, "layer index is out of range");
        return -1;
    }
    AnimationGraphLayer& layer = impl_->asset.graph.layers[static_cast<std::size_t>(layerIndex)];
    if (name.empty() || stateNameExists(layer, name, -1)) {
        setError(error, "state name must be non-empty and unique within the layer");
        return -1;
    }
    if (!validClip(impl_->asset, clip)) {
        setError(error, "state clip index is out of range");
        return -1;
    }
    if (impl_->undoLimit > 0) {
        impl_->undo.push_back(impl_->snapshot());
        if (impl_->undo.size() > impl_->undoLimit) {
            impl_->undo.erase(impl_->undo.begin());
        }
    }
    impl_->redo.clear();
    AnimationGraphState state;
    state.name = std::move(name);
    state.clipIndex = clip;
    layer.states.push_back(std::move(state));
    if (layer.defaultState < 0) {
        layer.defaultState = 0;
    }
    impl_->dirty = true;
    clearError(error);
    return static_cast<int>(layer.states.size()) - 1;
}

bool AnimatorDocument::removeState(const int layerIndex, const int stateIndex,
                                   std::string* error) {
    if (!validIndex(layerIndex, impl_->asset.graph.layers.size())) {
        setError(error, "layer index is out of range");
        return false;
    }
    AnimationGraphLayer& layer = impl_->asset.graph.layers[static_cast<std::size_t>(layerIndex)];
    if (!validIndex(stateIndex, layer.states.size())) {
        setError(error, "state index is out of range");
        return false;
    }
    if (impl_->undoLimit > 0) {
        impl_->undo.push_back(impl_->snapshot());
        if (impl_->undo.size() > impl_->undoLimit) {
            impl_->undo.erase(impl_->undo.begin());
        }
    }
    impl_->redo.clear();
    layer.transitions.erase(
        std::remove_if(layer.transitions.begin(), layer.transitions.end(),
                       [stateIndex](const AnimationGraphTransition& transition) {
                           return transition.fromState == stateIndex ||
                                  transition.toState == stateIndex;
                       }),
        layer.transitions.end());
    for (AnimationGraphTransition& transition : layer.transitions) {
        if (transition.fromState > stateIndex) --transition.fromState;
        if (transition.toState > stateIndex) --transition.toState;
    }
    layer.states.erase(layer.states.begin() + stateIndex);
    if (layer.defaultState == stateIndex) {
        layer.defaultState = layer.states.empty() ? -1 : 0;
    } else if (layer.defaultState > stateIndex) {
        --layer.defaultState;
    }
    if (layer.currentState == stateIndex) {
        layer.currentState = layer.defaultState;
    } else if (layer.currentState > stateIndex) {
        --layer.currentState;
    }
    impl_->dirty = true;
    clearError(error);
    return true;
}

bool AnimatorDocument::updateState(const int layerIndex, const int stateIndex, std::string name,
                                   const int clip, const float speed, const bool loop,
                                   std::string* error) {
    if (!validIndex(layerIndex, impl_->asset.graph.layers.size())) {
        setError(error, "layer index is out of range");
        return false;
    }
    AnimationGraphLayer& layer = impl_->asset.graph.layers[static_cast<std::size_t>(layerIndex)];
    if (!validIndex(stateIndex, layer.states.size())) {
        setError(error, "state index is out of range");
        return false;
    }
    if (name.empty() || stateNameExists(layer, name, stateIndex)) {
        setError(error, "state name must be non-empty and unique within the layer");
        return false;
    }
    if (!validClip(impl_->asset, clip)) {
        setError(error, "state clip index is out of range");
        return false;
    }
    if (!std::isfinite(speed)) {
        setError(error, "state speed must be finite");
        return false;
    }
    if (impl_->undoLimit > 0) {
        impl_->undo.push_back(impl_->snapshot());
        if (impl_->undo.size() > impl_->undoLimit) {
            impl_->undo.erase(impl_->undo.begin());
        }
    }
    impl_->redo.clear();
    AnimationGraphState& state = layer.states[static_cast<std::size_t>(stateIndex)];
    state.name = std::move(name);
    state.clipIndex = clip;
    state.speed = speed;
    state.loop = loop;
    impl_->dirty = true;
    clearError(error);
    return true;
}

bool AnimatorDocument::setStateBlendTree(const int layerIndex, const int stateIndex,
                                         const AnimationBlendMode mode, const int parameterX,
                                         const int parameterY, const bool synchronizePhase,
                                         std::vector<AnimationBlendSample> samples,
                                         std::string* error) {
    if (!validIndex(layerIndex, impl_->asset.graph.layers.size())) {
        setError(error, "layer index is out of range");
        return false;
    }
    AnimationGraphLayer& layer = impl_->asset.graph.layers[static_cast<std::size_t>(layerIndex)];
    if (!validIndex(stateIndex, layer.states.size())) {
        setError(error, "state index is out of range");
        return false;
    }
    if (samples.empty()) {
        setError(error, "blend tree must contain at least one sample");
        return false;
    }
    if (parameterX >= 0 && !validParameter(impl_->asset.graph, parameterX)) {
        setError(error, "blend tree parameterX is out of range");
        return false;
    }
    if (parameterY >= 0 && !validParameter(impl_->asset.graph, parameterY)) {
        setError(error, "blend tree parameterY is out of range");
        return false;
    }
    for (const AnimationBlendSample& sample : samples) {
        if (!validClip(impl_->asset, sample.clipIndex)) {
            setError(error, "blend tree sample clip index is out of range");
            return false;
        }
        if (!std::isfinite(sample.x) || !std::isfinite(sample.y)) {
            setError(error, "blend tree sample coordinates must be finite");
            return false;
        }
    }
    if (impl_->undoLimit > 0) {
        impl_->undo.push_back(impl_->snapshot());
        if (impl_->undo.size() > impl_->undoLimit) {
            impl_->undo.erase(impl_->undo.begin());
        }
    }
    impl_->redo.clear();
    AnimationGraphState& state = layer.states[static_cast<std::size_t>(stateIndex)];
    state.useBlendTree = true;
    state.blendMode = mode;
    state.blendParameterX = parameterX;
    state.blendParameterY = parameterY;
    state.synchronizePhase = synchronizePhase;
    state.samples = std::move(samples);
    impl_->dirty = true;
    clearError(error);
    return true;
}

bool AnimatorDocument::setLayerDefaultState(const int layerIndex, const int stateIndex,
                                            std::string* error) {
    if (!validIndex(layerIndex, impl_->asset.graph.layers.size())) {
        setError(error, "layer index is out of range");
        return false;
    }
    AnimationGraphLayer& layer = impl_->asset.graph.layers[static_cast<std::size_t>(layerIndex)];
    if (!validIndex(stateIndex, layer.states.size())) {
        setError(error, "state index is out of range");
        return false;
    }
    if (impl_->undoLimit > 0) {
        impl_->undo.push_back(impl_->snapshot());
        if (impl_->undo.size() > impl_->undoLimit) {
            impl_->undo.erase(impl_->undo.begin());
        }
    }
    impl_->redo.clear();
    layer.defaultState = stateIndex;
    layer.currentState = stateIndex;
    impl_->dirty = true;
    clearError(error);
    return true;
}

int AnimatorDocument::addTransition(const int layerIndex, const int fromState, const int toState,
                                    std::string* error) {
    if (!validIndex(layerIndex, impl_->asset.graph.layers.size())) {
        setError(error, "layer index is out of range");
        return -1;
    }
    AnimationGraphLayer& layer = impl_->asset.graph.layers[static_cast<std::size_t>(layerIndex)];
    AnimationGraphTransition transition;
    transition.fromState = fromState;
    transition.toState = toState;
    if (!validTransition(impl_->asset, layerIndex, transition, error)) {
        return -1;
    }
    if (impl_->undoLimit > 0) {
        impl_->undo.push_back(impl_->snapshot());
        if (impl_->undo.size() > impl_->undoLimit) {
            impl_->undo.erase(impl_->undo.begin());
        }
    }
    impl_->redo.clear();
    layer.transitions.push_back(std::move(transition));
    impl_->dirty = true;
    clearError(error);
    return static_cast<int>(layer.transitions.size()) - 1;
}

bool AnimatorDocument::removeTransition(const int layerIndex, const int transitionIndex,
                                        std::string* error) {
    if (!validIndex(layerIndex, impl_->asset.graph.layers.size())) {
        setError(error, "layer index is out of range");
        return false;
    }
    AnimationGraphLayer& layer = impl_->asset.graph.layers[static_cast<std::size_t>(layerIndex)];
    if (!validIndex(transitionIndex, layer.transitions.size())) {
        setError(error, "transition index is out of range");
        return false;
    }
    if (impl_->undoLimit > 0) {
        impl_->undo.push_back(impl_->snapshot());
        if (impl_->undo.size() > impl_->undoLimit) {
            impl_->undo.erase(impl_->undo.begin());
        }
    }
    impl_->redo.clear();
    layer.transitions.erase(layer.transitions.begin() + transitionIndex);
    impl_->dirty = true;
    clearError(error);
    return true;
}

bool AnimatorDocument::updateTransition(const int layerIndex, const int transitionIndex,
                                        AnimationGraphTransition value, std::string* error) {
    if (!validIndex(layerIndex, impl_->asset.graph.layers.size())) {
        setError(error, "layer index is out of range");
        return false;
    }
    AnimationGraphLayer& layer = impl_->asset.graph.layers[static_cast<std::size_t>(layerIndex)];
    if (!validIndex(transitionIndex, layer.transitions.size())) {
        setError(error, "transition index is out of range");
        return false;
    }
    if (!validTransition(impl_->asset, layerIndex, value, error)) {
        return false;
    }
    if (impl_->undoLimit > 0) {
        impl_->undo.push_back(impl_->snapshot());
        if (impl_->undo.size() > impl_->undoLimit) {
            impl_->undo.erase(impl_->undo.begin());
        }
    }
    impl_->redo.clear();
    layer.transitions[static_cast<std::size_t>(transitionIndex)] = std::move(value);
    impl_->dirty = true;
    clearError(error);
    return true;
}

bool AnimatorDocument::validate(AnimatorValidationReport& report) const {
    report.issues.clear();
    if (!impl_->open) {
        addIssue(report, AnimatorIssueSeverity::Error, "no-document", "no animator document is open");
        return false;
    }
    const scene::AnimatorControllerAsset& asset = impl_->asset;
    if (asset.clips.empty()) {
        addIssue(report, AnimatorIssueSeverity::Error, "empty-clips",
                 "animator controller has no clips");
    }
    for (std::size_t index = 0; index < asset.graph.parameters.size(); ++index) {
        const AnimationParameter& parameter = asset.graph.parameters[index];
        if (parameter.name.empty()) {
            addIssue(report, AnimatorIssueSeverity::Error, "empty-parameter",
                     "parameter " + std::to_string(index) + " has an empty name");
        }
        if (parameterNameExists(asset.graph, parameter.name, static_cast<int>(index))) {
            addIssue(report, AnimatorIssueSeverity::Error, "duplicate-parameter",
                     "parameter name '" + parameter.name + "' is duplicated");
        }
    }
    if (asset.graph.layers.empty()) {
        addIssue(report, AnimatorIssueSeverity::Error, "empty-layers",
                 "animator controller has no layers");
        return false;
    }
    for (std::size_t layerIndex = 0; layerIndex < asset.graph.layers.size(); ++layerIndex) {
        const AnimationGraphLayer& layer = asset.graph.layers[layerIndex];
        const std::string prefix = "layer " + std::to_string(layerIndex);
        if (layer.name.empty()) {
            addIssue(report, AnimatorIssueSeverity::Error, "empty-layer", prefix + " has no name");
        }
        if (layerNameExists(asset.graph, layer.name, static_cast<int>(layerIndex))) {
            addIssue(report, AnimatorIssueSeverity::Error, "duplicate-layer",
                     "layer name '" + layer.name + "' is duplicated");
        }
        if (!std::isfinite(layer.weight) || !std::isfinite(layer.targetWeight) ||
            !std::isfinite(layer.fadeSpeed)) {
            addIssue(report, AnimatorIssueSeverity::Error, "invalid-layer-weight",
                     prefix + " has non-finite weights");
        }
        if (!layer.states.empty() &&
            (layer.defaultState < 0 || !validIndex(layer.defaultState, layer.states.size()))) {
            addIssue(report, AnimatorIssueSeverity::Error, "invalid-default-state",
                     prefix + " has an invalid default state");
        }
        for (std::size_t stateIndex = 0; stateIndex < layer.states.size(); ++stateIndex) {
            const AnimationGraphState& state = layer.states[stateIndex];
            const std::string statePrefix = prefix + " state " + std::to_string(stateIndex);
            if (state.name.empty()) {
                addIssue(report, AnimatorIssueSeverity::Error, "empty-state",
                         statePrefix + " has no name");
            }
            if (stateNameExists(layer, state.name, static_cast<int>(stateIndex))) {
                addIssue(report, AnimatorIssueSeverity::Error, "duplicate-state",
                         statePrefix + " duplicates name '" + state.name + "'");
            }
            if (!std::isfinite(state.speed)) {
                addIssue(report, AnimatorIssueSeverity::Error, "invalid-state-speed",
                         statePrefix + " has a non-finite speed");
            }
            if (state.useBlendTree) {
                if (state.samples.empty()) {
                    addIssue(report, AnimatorIssueSeverity::Error, "empty-blend-tree",
                             statePrefix + " has an empty blend tree");
                }
                if (state.blendParameterX >= 0 &&
                    !validParameter(asset.graph, state.blendParameterX)) {
                    addIssue(report, AnimatorIssueSeverity::Error, "invalid-blend-parameter",
                             statePrefix + " has an invalid parameterX");
                }
                if (state.blendParameterY >= 0 &&
                    !validParameter(asset.graph, state.blendParameterY)) {
                    addIssue(report, AnimatorIssueSeverity::Error, "invalid-blend-parameter",
                             statePrefix + " has an invalid parameterY");
                }
                for (const AnimationBlendSample& sample : state.samples) {
                    if (!validClip(asset, sample.clipIndex)) {
                        addIssue(report, AnimatorIssueSeverity::Error, "invalid-blend-clip",
                                 statePrefix + " has an invalid sample clip");
                    }
                    if (!std::isfinite(sample.x) || !std::isfinite(sample.y)) {
                        addIssue(report, AnimatorIssueSeverity::Error, "invalid-blend-sample",
                                 statePrefix + " has a non-finite sample coordinate");
                    }
                }
            } else if (!validClip(asset, state.clipIndex)) {
                addIssue(report, AnimatorIssueSeverity::Error, "invalid-state-clip",
                         statePrefix + " has an invalid clip");
            }
        }
        for (std::size_t transitionIndex = 0; transitionIndex < layer.transitions.size();
             ++transitionIndex) {
            const AnimationGraphTransition& transition = layer.transitions[transitionIndex];
            std::string transitionError;
            if (!validTransition(asset, static_cast<int>(layerIndex), transition,
                                 &transitionError)) {
                addIssue(report, AnimatorIssueSeverity::Error, "invalid-transition",
                         prefix + " transition " + std::to_string(transitionIndex) + ": " +
                             transitionError);
            }
        }
        if (!layer.states.empty()) {
            std::vector<bool> reachable(layer.states.size(), false);
            std::vector<int> queue;
            if (validIndex(layer.defaultState, layer.states.size())) {
                queue.push_back(layer.defaultState);
                reachable[static_cast<std::size_t>(layer.defaultState)] = true;
            }
            for (std::size_t cursor = 0; cursor < queue.size(); ++cursor) {
                const int current = queue[cursor];
                for (const AnimationGraphTransition& transition : layer.transitions) {
                    if (transition.fromState == current || transition.fromState < 0) {
                        if (validIndex(transition.toState, layer.states.size()) &&
                            !reachable[static_cast<std::size_t>(transition.toState)]) {
                            reachable[static_cast<std::size_t>(transition.toState)] = true;
                            queue.push_back(transition.toState);
                        }
                    }
                }
            }
            for (std::size_t index = 0; index < reachable.size(); ++index) {
                if (!reachable[index]) {
                    addIssue(report, AnimatorIssueSeverity::Warning, "unreachable-state",
                             prefix + " state '" + layer.states[index].name + "' is unreachable");
                }
            }
        }
    }
    return report.ok();
}

AnimationGraph AnimatorDocument::bakeSnapshot() const {
    AnimationGraph graph = impl_->asset.graph;
    graph.enabled = true;
    graph.parameterValues.clear();
    graph.parameterFlags.clear();
    for (AnimationGraphLayer& layer : graph.layers) {
        layer.currentState = layer.defaultState;
        layer.time = 0.0f;
    }
    return graph;
}

bool AnimatorDocument::applyBaked(World& world, const entt::entity entity, std::string* error) const {
    if (!world.registry().valid(entity)) {
        setError(error, "cannot apply animator to an invalid entity");
        return false;
    }
    AnimationGraph graph = bakeSnapshot();
    world.registry().emplace_or_replace<AnimationGraph>(entity, std::move(graph));
    clearError(error);
    return true;
}

} // namespace hbn::editor
