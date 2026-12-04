#include <hbn/scene/animator_controller.hpp>

#include <hbn/core/ids.hpp>

#if defined(HBN_HAS_PARCEL)
#include <parcel/assets/json.hpp>
#endif

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace hbn::scene {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

std::string childPath(std::string_view path, std::string_view key) {
    std::string result(path);
    if (!result.empty()) {
        result.push_back('.');
    }
    result.append(key);
    return result;
}

std::string indexPath(std::string_view path, std::size_t index) {
    return std::string(path) + "[" + std::to_string(index) + "]";
}

std::string lower(std::string_view text) {
    std::string result(text);
    std::transform(result.begin(), result.end(), result.begin(), [](const char value) {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(value)));
    });
    return result;
}

int hexValue(const char value) {
    if (value >= '0' && value <= '9') {
        return value - '0';
    }
    if (value >= 'a' && value <= 'f') {
        return value - 'a' + 10;
    }
    if (value >= 'A' && value <= 'F') {
        return value - 'A' + 10;
    }
    return -1;
}

bool parseGuid(std::string_view text, asset::AssetGuid& out) {
    constexpr std::string_view prefix = "guid:";
    if (text.starts_with(prefix)) {
        text.remove_prefix(prefix.size());
    }
    if (text.size() != 32) {
        return false;
    }
    for (std::size_t index = 0; index < 16; ++index) {
        const int high = hexValue(text[index * 2]);
        const int low = hexValue(text[index * 2 + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        out.bytes[index] = static_cast<std::uint8_t>((high << 4) | low);
    }
    return true;
}

#if defined(HBN_HAS_PARCEL)

using Json = parcel::assets::JsonValue;

bool readString(const Json& value, std::string& out, std::string_view path, std::string* error) {
    if (!value.IsString()) {
        return fail(error, std::string(path) + " must be a string");
    }
    out = value.string_value;
    return true;
}

bool readBool(const Json& value, bool& out, std::string_view path, std::string* error) {
    if (!value.IsBool()) {
        return fail(error, std::string(path) + " must be a boolean");
    }
    out = value.bool_value;
    return true;
}

bool readFloat(const Json& value, float& out, std::string_view path, std::string* error) {
    if (!value.IsNumber() || !std::isfinite(value.number_value)) {
        return fail(error, std::string(path) + " must be a finite number");
    }
    out = static_cast<float>(value.number_value);
    return true;
}

bool readInt(const Json& value, std::int32_t& out, std::string_view path, std::string* error) {
    if (!value.IsNumber() || !std::isfinite(value.number_value) ||
        std::floor(value.number_value) != value.number_value ||
        value.number_value < static_cast<double>(std::numeric_limits<std::int32_t>::min()) ||
        value.number_value > static_cast<double>(std::numeric_limits<std::int32_t>::max())) {
        return fail(error, std::string(path) + " must be an int32");
    }
    out = static_cast<std::int32_t>(value.number_value);
    return true;
}

bool readParameterIndex(const std::string& value,
                        const std::unordered_map<std::string, std::int32_t>& parameters,
                        std::int32_t& out, std::string_view path, std::string* error) {
    const auto found = parameters.find(value);
    if (found == parameters.end()) {
        return fail(error, std::string(path) + " references an unknown parameter");
    }
    out = found->second;
    return true;
}

bool readStateIndex(const Json& value, const std::vector<std::string>& stateNames,
                    std::int32_t& out, std::string_view path, std::string* error) {
    if (value.IsNumber()) {
        return readInt(value, out, path, error);
    }
    std::string name;
    if (!readString(value, name, path, error)) {
        return false;
    }
    const auto found = std::find(stateNames.begin(), stateNames.end(), name);
    if (found == stateNames.end()) {
        return fail(error, std::string(path) + " references an unknown state");
    }
    out = static_cast<std::int32_t>(std::distance(stateNames.begin(), found));
    return true;
}

bool readParameterRef(const Json& value,
                      const std::unordered_map<std::string, std::int32_t>& parameters,
                      std::int32_t& out, std::string_view path, std::string* error) {
    if (value.IsNumber()) {
        return readInt(value, out, path, error);
    }
    std::string name;
    if (!readString(value, name, path, error)) {
        return false;
    }
    return readParameterIndex(name, parameters, out, path, error);
}

bool parseParameterType(std::string_view text, AnimationParameterType& out) {
    const std::string type = lower(text);
    if (type == "float") {
        out = AnimationParameterType::Float;
        return true;
    }
    if (type == "bool" || type == "boolean") {
        out = AnimationParameterType::Bool;
        return true;
    }
    if (type == "trigger") {
        out = AnimationParameterType::Trigger;
        return true;
    }
    return false;
}

bool parseBlendMode(std::string_view text, AnimationBlendMode& out) {
    const std::string mode = lower(text);
    if (mode == "linear1d" || mode == "linear") {
        out = AnimationBlendMode::Linear1D;
        return true;
    }
    if (mode == "directional2d" || mode == "directional") {
        out = AnimationBlendMode::Directional2D;
        return true;
    }
    if (mode == "cartesian2d" || mode == "cartesian") {
        out = AnimationBlendMode::Cartesian2D;
        return true;
    }
    return false;
}

bool parseConditionOp(std::string_view text, AnimationConditionOp& out) {
    const std::string op = lower(text);
    if (op == "greater") {
        out = AnimationConditionOp::Greater;
        return true;
    }
    if (op == "less") {
        out = AnimationConditionOp::Less;
        return true;
    }
    if (op == "equals") {
        out = AnimationConditionOp::Equals;
        return true;
    }
    if (op == "notequals" || op == "not-equals") {
        out = AnimationConditionOp::NotEquals;
        return true;
    }
    if (op == "true") {
        out = AnimationConditionOp::True;
        return true;
    }
    if (op == "false") {
        out = AnimationConditionOp::False;
        return true;
    }
    if (op == "trigger") {
        out = AnimationConditionOp::Trigger;
        return true;
    }
    return false;
}

bool parseFadeMode(std::string_view text, AnimationFadeMode& out) {
    const std::string mode = lower(text);
    if (mode == "fixedspeed") {
        out = AnimationFadeMode::FixedSpeed;
        return true;
    }
    if (mode == "fixedduration") {
        out = AnimationFadeMode::FixedDuration;
        return true;
    }
    if (mode == "fromstart") {
        out = AnimationFadeMode::FromStart;
        return true;
    }
    if (mode == "normalizedspeed") {
        out = AnimationFadeMode::NormalizedSpeed;
        return true;
    }
    if (mode == "normalizedduration") {
        out = AnimationFadeMode::NormalizedDuration;
        return true;
    }
    if (mode == "normalizedfromstart") {
        out = AnimationFadeMode::NormalizedFromStart;
        return true;
    }
    return false;
}

bool parseSamples(const Json& value,
                  const std::unordered_map<std::string, std::int32_t>& clipIds,
                  std::vector<AnimationBlendSample>& out, std::string_view path,
                  std::string* error) {
    if (!value.IsArray()) {
        return fail(error, std::string(path) + " must be an array");
    }
    out.clear();
    for (std::size_t index = 0; index < value.array_value.size(); ++index) {
        const Json& object = value.array_value[index];
        const std::string itemPath = indexPath(path, index);
        if (!object.IsObject()) {
            return fail(error, itemPath + " must be an object");
        }
        std::string clipId;
        const Json* clip = object.Find("clip");
        if (clip == nullptr || !readString(*clip, clipId, childPath(itemPath, "clip"), error)) {
            return false;
        }
        const auto found = clipIds.find(clipId);
        if (found == clipIds.end()) {
            return fail(error, itemPath + ".clip references an unknown clip");
        }
        AnimationBlendSample sample;
        sample.clipIndex = found->second;
        if (const Json* x = object.Find("x");
            x != nullptr && !readFloat(*x, sample.x, childPath(itemPath, "x"), error)) {
            return false;
        }
        if (const Json* y = object.Find("y");
            y != nullptr && !readFloat(*y, sample.y, childPath(itemPath, "y"), error)) {
            return false;
        }
        out.push_back(sample);
    }
    return true;
}

bool parseState(const Json& object, const std::unordered_map<std::string, std::int32_t>& clipIds,
                const std::unordered_map<std::string, std::int32_t>& parameters,
                AnimationGraphState& out, std::string_view path, std::string* error) {
    if (!object.IsObject()) {
        return fail(error, std::string(path) + " must be an object");
    }
    if (const Json* name = object.Find("name");
        name != nullptr && !readString(*name, out.name, childPath(path, "name"), error)) {
        return false;
    }
    if (out.name.empty()) {
        return fail(error, std::string(path) + ".name must not be empty");
    }
    const Json* blendTree = object.Find("blendTree");
    if (blendTree == nullptr) {
        std::string clipId;
        const Json* clip = object.Find("clip");
        if (clip == nullptr || !readString(*clip, clipId, childPath(path, "clip"), error)) {
            return false;
        }
        const auto found = clipIds.find(clipId);
        if (found == clipIds.end()) {
            return fail(error, std::string(path) + ".clip references an unknown clip");
        }
        out.clipIndex = found->second;
    } else {
        if (!blendTree->IsObject()) {
            return fail(error, std::string(path) + ".blendTree must be an object");
        }
        out.useBlendTree = true;
        out.clipIndex = -1;
        const std::string treePath = childPath(path, "blendTree");
        if (const Json* mode = blendTree->Find("mode")) {
            std::string modeText;
            if (!readString(*mode, modeText, childPath(treePath, "mode"), error) ||
                !parseBlendMode(modeText, out.blendMode)) {
                return fail(error, childPath(treePath, "mode") + " is not a supported blend mode");
            }
        }
        if (const Json* parameterX = blendTree->Find("parameterX");
            parameterX != nullptr &&
            !readParameterRef(*parameterX, parameters, out.blendParameterX,
                              childPath(treePath, "parameterX"), error)) {
            return false;
        }
        if (const Json* parameterY = blendTree->Find("parameterY");
            parameterY != nullptr &&
            !readParameterRef(*parameterY, parameters, out.blendParameterY,
                              childPath(treePath, "parameterY"), error)) {
            return false;
        }
        if (const Json* synchronize = blendTree->Find("synchronizePhase");
            synchronize != nullptr &&
            !readBool(*synchronize, out.synchronizePhase,
                      childPath(treePath, "synchronizePhase"), error)) {
            return false;
        }
        const Json* samples = blendTree->Find("samples");
        if (samples == nullptr ||
            !parseSamples(*samples, clipIds, out.samples, childPath(treePath, "samples"), error)) {
            return false;
        }
    }
    if (const Json* speed = object.Find("speed");
        speed != nullptr && !readFloat(*speed, out.speed, childPath(path, "speed"), error)) {
        return false;
    }
    if (const Json* loop = object.Find("loop");
        loop != nullptr && !readBool(*loop, out.loop, childPath(path, "loop"), error)) {
        return false;
    }
    return true;
}

bool parseCondition(const Json& object,
                    const std::unordered_map<std::string, std::int32_t>& parameters,
                    AnimationTransitionCondition& out, std::string_view path,
                    std::string* error) {
    if (!object.IsObject()) {
        return fail(error, std::string(path) + " must be an object");
    }
    const Json* parameter = object.Find("parameter");
    if (parameter == nullptr ||
        !readParameterRef(*parameter, parameters, out.parameter,
                          childPath(path, "parameter"), error)) {
        return false;
    }
    const Json* op = object.Find("op");
    std::string opName;
    if (op == nullptr || !readString(*op, opName, childPath(path, "op"), error) ||
        !parseConditionOp(opName, out.op)) {
        return fail(error, childPath(path, "op") + " is not a supported condition op");
    }
    if (const Json* threshold = object.Find("threshold");
        threshold != nullptr &&
        !readFloat(*threshold, out.threshold, childPath(path, "threshold"), error)) {
        return false;
    }
    return true;
}

bool parseTransition(const Json& object, const std::vector<std::string>& stateNames,
                     const std::unordered_map<std::string, std::int32_t>& parameters,
                     AnimationGraphTransition& out, std::string_view path,
                     std::string* error) {
    if (!object.IsObject()) {
        return fail(error, std::string(path) + " must be an object");
    }
    if (const Json* from = object.Find("from"); from != nullptr && !from->IsNull()) {
        if (!readStateIndex(*from, stateNames, out.fromState, childPath(path, "from"), error)) {
            return false;
        }
    }
    const Json* to = object.Find("to");
    if (to == nullptr ||
        !readStateIndex(*to, stateNames, out.toState, childPath(path, "to"), error)) {
        return false;
    }
    if (const Json* trigger = object.Find("trigger")) {
        std::string triggerName;
        if (!readString(*trigger, triggerName, childPath(path, "trigger"), error)) {
            return false;
        }
        if (lower(triggerName) == "marker") {
            out.trigger = AnimationStateTrigger::Marker;
        } else if (lower(triggerName) == "end") {
            out.trigger = AnimationStateTrigger::End;
        } else {
            return fail(error, childPath(path, "trigger") + " must be End or Marker");
        }
    }
    if (const Json* marker = object.Find("marker")) {
        if (marker->IsString()) {
            out.marker = fnv1a64(marker->string_value);
        } else {
            std::int32_t numeric = 0;
            if (!readInt(*marker, numeric, childPath(path, "marker"), error) || numeric < 0) {
                return fail(error, childPath(path, "marker") + " must be a non-negative integer");
            }
            out.marker = static_cast<std::uint64_t>(numeric);
        }
    }
    if (const Json* exitTime = object.Find("hasExitTime");
        exitTime != nullptr &&
        !readBool(*exitTime, out.hasExitTime, childPath(path, "hasExitTime"), error)) {
        return false;
    }
    if (const Json* exitTime = object.Find("exitTime");
        exitTime != nullptr &&
        !readFloat(*exitTime, out.exitTime, childPath(path, "exitTime"), error)) {
        return false;
    }
    if (const Json* synchronize = object.Find("synchronizePhase");
        synchronize != nullptr &&
        !readBool(*synchronize, out.synchronizePhase,
                  childPath(path, "synchronizePhase"), error)) {
        return false;
    }
    if (const Json* fadeDuration = object.Find("fadeDuration");
        fadeDuration != nullptr &&
        !readFloat(*fadeDuration, out.fadeDuration, childPath(path, "fadeDuration"), error)) {
        return false;
    }
    if (const Json* fadeMode = object.Find("fadeMode")) {
        std::string mode;
        if (!readString(*fadeMode, mode, childPath(path, "fadeMode"), error) ||
            !parseFadeMode(mode, out.fadeMode)) {
            return fail(error, childPath(path, "fadeMode") + " is not a supported fade mode");
        }
    }
    if (const Json* conditions = object.Find("conditions")) {
        if (!conditions->IsArray()) {
            return fail(error, childPath(path, "conditions") + " must be an array");
        }
        for (std::size_t index = 0; index < conditions->array_value.size(); ++index) {
            AnimationTransitionCondition condition;
            if (!parseCondition(conditions->array_value[index], parameters, condition,
                                indexPath(childPath(path, "conditions"), index), error)) {
                return false;
            }
            out.conditions.push_back(condition);
        }
    }
    return true;
}

bool parseLayer(const Json& object, std::size_t layerIndex,
                const std::unordered_map<std::string, std::int32_t>& clipIds,
                const std::unordered_map<std::string, std::int32_t>& parameters,
                AnimationGraphLayer& out, std::string_view path, std::string* error) {
    if (!object.IsObject()) {
        return fail(error, std::string(path) + " must be an object");
    }
    if (const Json* name = object.Find("name");
        name != nullptr && !readString(*name, out.name, childPath(path, "name"), error)) {
        return false;
    }
    if (const Json* additive = object.Find("additive");
        additive != nullptr &&
        !readBool(*additive, out.additive, childPath(path, "additive"), error)) {
        return false;
    }
    if (const Json* weight = object.Find("weight");
        weight != nullptr && !readFloat(*weight, out.weight, childPath(path, "weight"), error)) {
        return false;
    }
    if (const Json* targetWeight = object.Find("targetWeight");
        targetWeight != nullptr &&
        !readFloat(*targetWeight, out.targetWeight, childPath(path, "targetWeight"), error)) {
        return false;
    }
    if (const Json* fadeSpeed = object.Find("fadeSpeed");
        fadeSpeed != nullptr &&
        !readFloat(*fadeSpeed, out.fadeSpeed, childPath(path, "fadeSpeed"), error)) {
        return false;
    }
    if (const Json* boneMask = object.Find("boneMask")) {
        if (!boneMask->IsArray()) {
            return fail(error, childPath(path, "boneMask") + " must be an array");
        }
        out.boneMask.reserve(boneMask->array_value.size());
        for (std::size_t index = 0; index < boneMask->array_value.size(); ++index) {
            float value = 0.0f;
            if (!readFloat(boneMask->array_value[index], value,
                           indexPath(childPath(path, "boneMask"), index), error)) {
                return false;
            }
            out.boneMask.push_back(value);
        }
    }

    const Json* states = object.Find("states");
    if (states == nullptr || !states->IsArray() || states->array_value.empty()) {
        return fail(error, childPath(path, "states") + " must be a non-empty array");
    }
    std::vector<std::string> stateNames;
    stateNames.reserve(states->array_value.size());
    out.states.reserve(states->array_value.size());
    for (std::size_t index = 0; index < states->array_value.size(); ++index) {
        AnimationGraphState state;
        if (!parseState(states->array_value[index], clipIds, parameters, state,
                        indexPath(childPath(path, "states"), index), error)) {
            return false;
        }
        if (std::find(stateNames.begin(), stateNames.end(), state.name) != stateNames.end()) {
            return fail(error, indexPath(childPath(path, "states"), index) +
                                 ".name must be unique within the layer");
        }
        stateNames.push_back(state.name);
        out.states.push_back(std::move(state));
    }

    if (const Json* defaultState = object.Find("defaultState")) {
        if (!readStateIndex(*defaultState, stateNames, out.defaultState,
                            childPath(path, "defaultState"), error)) {
            return false;
        }
    } else {
        out.defaultState = 0;
    }

    if (const Json* transitions = object.Find("transitions")) {
        if (!transitions->IsArray()) {
            return fail(error, childPath(path, "transitions") + " must be an array");
        }
        for (std::size_t index = 0; index < transitions->array_value.size(); ++index) {
            AnimationGraphTransition transition;
            if (!parseTransition(transitions->array_value[index], stateNames, parameters,
                                 transition,
                                 indexPath(childPath(path, "transitions"), index), error)) {
                return false;
            }
            out.transitions.push_back(std::move(transition));
        }
    }
    if (layerIndex == 0 && out.currentState < 0) {
        out.currentState = out.defaultState;
    }
    return true;
}

bool parseRoot(const Json& root, AnimatorControllerAsset& out, std::string* error) {
    if (!root.IsObject()) {
        return fail(error, "animator controller root must be an object");
    }
    if (const Json* version = root.Find("version")) {
        std::int32_t value = 0;
        if (!readInt(*version, value, "version", error) || value != 1) {
            return fail(error, "animator controller version must be 1");
        }
    }

    const Json* clips = root.Find("clips");
    if (clips == nullptr || !clips->IsArray()) {
        return fail(error, "animator controller clips must be an array");
    }
    std::unordered_map<std::string, std::int32_t> clipIds;
    for (std::size_t index = 0; index < clips->array_value.size(); ++index) {
        const Json& object = clips->array_value[index];
        const std::string path = indexPath("clips", index);
        if (!object.IsObject()) {
            return fail(error, path + " must be an object");
        }
        std::string id;
        std::string assetText;
        const Json* idValue = object.Find("id");
        const Json* assetValue = object.Find("asset");
        if (idValue == nullptr || !readString(*idValue, id, path + ".id", error) ||
            assetValue == nullptr || !readString(*assetValue, assetText, path + ".asset", error)) {
            return false;
        }
        if (id.empty() || clipIds.find(id) != clipIds.end()) {
            return fail(error, path + ".id must be unique and non-empty");
        }
        asset::AssetGuid guid;
        if (!parseGuid(assetText, guid)) {
            return fail(error, path + ".asset must be a guid:<32 hex> value");
        }
        clipIds.emplace(id, static_cast<std::int32_t>(out.clips.size()));
        out.clips.push_back(guid);
    }
    if (out.clips.empty()) {
        return fail(error, "animator controller clips must not be empty");
    }

    std::unordered_map<std::string, std::int32_t> parameters;
    if (const Json* parameterArray = root.Find("parameters")) {
        if (!parameterArray->IsArray()) {
            return fail(error, "parameters must be an array");
        }
        for (std::size_t index = 0; index < parameterArray->array_value.size(); ++index) {
            const Json& object = parameterArray->array_value[index];
            const std::string path = indexPath("parameters", index);
            if (!object.IsObject()) {
                return fail(error, path + " must be an object");
            }
            AnimationParameter parameter;
            const Json* name = object.Find("name");
            const Json* type = object.Find("type");
            std::string typeText;
            if (name == nullptr || !readString(*name, parameter.name, path + ".name", error) ||
                parameter.name.empty()) {
                return fail(error, path + ".name must be non-empty");
            }
            if (type == nullptr || !readString(*type, typeText, path + ".type", error) ||
                !parseParameterType(typeText, parameter.type)) {
                return fail(error, path + ".type is not a supported parameter type");
            }
            if (parameters.find(parameter.name) != parameters.end()) {
                return fail(error, path + ".name must be unique");
            }
            if (const Json* defaultValue = object.Find("default")) {
                if (parameter.type == AnimationParameterType::Bool) {
                    if (!readBool(*defaultValue, parameter.defaultBool, path + ".default", error)) {
                        return false;
                    }
                    parameter.defaultValue = parameter.defaultBool ? 1.0f : 0.0f;
                } else if (parameter.type == AnimationParameterType::Float) {
                    if (!readFloat(*defaultValue, parameter.defaultValue, path + ".default",
                                   error)) {
                        return false;
                    }
                }
            }
            parameters.emplace(parameter.name, static_cast<std::int32_t>(out.graph.parameters.size()));
            out.graph.parameters.push_back(std::move(parameter));
        }
    }

    const Json* layers = root.Find("layers");
    if (layers == nullptr || !layers->IsArray() || layers->array_value.empty()) {
        return fail(error, "layers must be a non-empty array");
    }
    for (std::size_t index = 0; index < layers->array_value.size(); ++index) {
        AnimationGraphLayer layer;
        if (!parseLayer(layers->array_value[index], index, clipIds, parameters, layer,
                        indexPath("layers", index), error)) {
            return false;
        }
        out.graph.layers.push_back(std::move(layer));
    }
    out.graph.enabled = true;
    return true;
}

#endif

} // namespace

bool parseAnimatorController(std::string_view json, AnimatorControllerAsset& out,
                             std::string* error) {
#if defined(HBN_HAS_PARCEL)
    auto parsed = parcel::assets::ParseJson(json);
    if (!parsed) {
        return fail(error, "animator controller JSON parse failed: " + parsed.GetError().ToString());
    }
    AnimatorControllerAsset result;
    if (!parseRoot(parsed.Value(), result, error)) {
        return false;
    }
    out = std::move(result);
    return true;
#else
    (void)json;
    (void)out;
    return fail(error, "Parcel JSON runtime is unavailable");
#endif
}

} // namespace hbn::scene
