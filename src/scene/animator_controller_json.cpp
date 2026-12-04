#include <hbn/scene/animator_controller.hpp>

#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>

namespace hbn::scene {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

void appendQuoted(std::string& out, std::string_view text) {
    out.push_back('"');
    constexpr char kHex[] = "0123456789abcdef";
    for (const unsigned char value : text) {
        switch (value) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (value < 0x20) {
                out += "\\u00";
                out.push_back(kHex[value >> 4]);
                out.push_back(kHex[value & 0x0f]);
            } else {
                out.push_back(static_cast<char>(value));
            }
            break;
        }
    }
    out.push_back('"');
}

void appendNumber(std::string& out, const float value) {
    char buffer[48];
    std::snprintf(buffer, sizeof(buffer), "%.9g", static_cast<double>(value));
    out += buffer;
}

std::string guidString(const asset::AssetGuid& guid) {
    constexpr char kHex[] = "0123456789abcdef";
    std::string result = "guid:";
    result.reserve(37);
    for (const std::uint8_t byte : guid.bytes) {
        result.push_back(kHex[byte >> 4]);
        result.push_back(kHex[byte & 0x0f]);
    }
    return result;
}

const char* parameterTypeName(const AnimationParameterType type) {
    switch (type) {
    case AnimationParameterType::Bool: return "Bool";
    case AnimationParameterType::Float: return "Float";
    case AnimationParameterType::Trigger: return "Trigger";
    }
    return "Float";
}

const char* blendModeName(const AnimationBlendMode mode) {
    switch (mode) {
    case AnimationBlendMode::Linear1D: return "Linear1D";
    case AnimationBlendMode::Directional2D: return "Directional2D";
    case AnimationBlendMode::Cartesian2D: return "Cartesian2D";
    }
    return "Linear1D";
}

const char* fadeModeName(const AnimationFadeMode mode) {
    switch (mode) {
    case AnimationFadeMode::FixedSpeed: return "FixedSpeed";
    case AnimationFadeMode::FixedDuration: return "FixedDuration";
    case AnimationFadeMode::FromStart: return "FromStart";
    case AnimationFadeMode::NormalizedSpeed: return "NormalizedSpeed";
    case AnimationFadeMode::NormalizedDuration: return "NormalizedDuration";
    case AnimationFadeMode::NormalizedFromStart: return "NormalizedFromStart";
    }
    return "FixedDuration";
}

const char* conditionOpName(const AnimationConditionOp op) {
    switch (op) {
    case AnimationConditionOp::Greater: return "Greater";
    case AnimationConditionOp::Less: return "Less";
    case AnimationConditionOp::Equals: return "Equals";
    case AnimationConditionOp::NotEquals: return "NotEquals";
    case AnimationConditionOp::True: return "True";
    case AnimationConditionOp::False: return "False";
    case AnimationConditionOp::Trigger: return "Trigger";
    }
    return "Greater";
}

bool validClipIndex(const AnimatorControllerAsset& controller, const std::int32_t index) {
    return index >= 0 && static_cast<std::size_t>(index) < controller.clips.size();
}

void appendClipRef(std::string& out, const std::int32_t index) {
    appendQuoted(out, "clip" + std::to_string(index));
}

void appendBlendSample(std::string& out, const AnimationBlendSample& sample) {
    out.push_back('{');
    appendQuoted(out, "clip");
    out.push_back(':');
    appendClipRef(out, sample.clipIndex);
    out += ",\"x\":";
    appendNumber(out, sample.x);
    out += ",\"y\":";
    appendNumber(out, sample.y);
    out.push_back('}');
}

void appendState(std::string& out, const AnimatorControllerAsset& controller,
                 const AnimationGraphState& state, std::string* error) {
    out.push_back('{');
    appendQuoted(out, "name");
    out.push_back(':');
    appendQuoted(out, state.name);
    if (state.useBlendTree) {
        if (state.samples.empty()) {
            fail(error, "animator state blend tree has no samples");
        }
        out += ",\"blendTree\":{";
        appendQuoted(out, "mode");
        out.push_back(':');
        appendQuoted(out, blendModeName(state.blendMode));
        if (state.blendParameterX >= 0) {
            out += ",\"parameterX\":";
            out += std::to_string(state.blendParameterX);
        }
        if (state.blendParameterY >= 0) {
            out += ",\"parameterY\":";
            out += std::to_string(state.blendParameterY);
        }
        out += ",\"synchronizePhase\":";
        out += state.synchronizePhase ? "true" : "false";
        out += ",\"samples\":[";
        for (std::size_t index = 0; index < state.samples.size(); ++index) {
            if (index != 0) out.push_back(',');
            appendBlendSample(out, state.samples[index]);
        }
        out += "]}";
    } else {
        if (!validClipIndex(controller, state.clipIndex)) {
            fail(error, "animator state references an invalid clip");
        }
        out += ",\"clip\":";
        appendClipRef(out, state.clipIndex);
    }
    out += ",\"speed\":";
    appendNumber(out, state.speed);
    out += ",\"loop\":";
    out += state.loop ? "true" : "false";
    out.push_back('}');
}

void appendTransition(std::string& out, const AnimationGraphTransition& transition) {
    out.push_back('{');
    if (transition.fromState >= 0) {
        out += "\"from\":";
        out += std::to_string(transition.fromState);
        out.push_back(',');
    }
    out += "\"to\":";
    out += std::to_string(transition.toState);
    out += ",\"trigger\":";
    out += transition.trigger == AnimationStateTrigger::Marker ? "\"Marker\"" : "\"End\"";
    if (transition.trigger == AnimationStateTrigger::Marker) {
        out += ",\"marker\":";
        out += std::to_string(transition.marker);
    }
    out += ",\"hasExitTime\":";
    out += transition.hasExitTime ? "true" : "false";
    out += ",\"exitTime\":";
    appendNumber(out, transition.exitTime);
    out += ",\"synchronizePhase\":";
    out += transition.synchronizePhase ? "true" : "false";
    out += ",\"fadeDuration\":";
    appendNumber(out, transition.fadeDuration);
    out += ",\"fadeMode\":";
    appendQuoted(out, fadeModeName(transition.fadeMode));
    out += ",\"conditions\":[";
    for (std::size_t index = 0; index < transition.conditions.size(); ++index) {
        if (index != 0) out.push_back(',');
        const AnimationTransitionCondition& condition = transition.conditions[index];
        out.push_back('{');
        out += "\"parameter\":";
        out += std::to_string(condition.parameter);
        out += ",\"op\":";
        appendQuoted(out, conditionOpName(condition.op));
        out += ",\"threshold\":";
        appendNumber(out, condition.threshold);
        out.push_back('}');
    }
    out += "]}";
}

} // namespace

bool serializeAnimatorController(const AnimatorControllerAsset& controller, std::string& out,
                                 std::string* error) {
    if (controller.clips.empty()) {
        return fail(error, "animator controller has no clips");
    }
    if (controller.graph.layers.empty()) {
        return fail(error, "animator controller has no layers");
    }
    std::string result;
    result.reserve(1024);
    result += "{\"version\":1,\"clips\":[";
    for (std::size_t index = 0; index < controller.clips.size(); ++index) {
        if (index != 0) result.push_back(',');
        result += "{\"id\":";
        appendQuoted(result, "clip" + std::to_string(index));
        result += ",\"asset\":";
        appendQuoted(result, guidString(controller.clips[index]));
        result.push_back('}');
    }
    result += "],\"parameters\":[";
    for (std::size_t index = 0; index < controller.graph.parameters.size(); ++index) {
        if (index != 0) result.push_back(',');
        const AnimationParameter& parameter = controller.graph.parameters[index];
        result.push_back('{');
        appendQuoted(result, "name");
        result.push_back(':');
        appendQuoted(result, parameter.name);
        result += ",\"type\":";
        appendQuoted(result, parameterTypeName(parameter.type));
        if (parameter.type == AnimationParameterType::Bool) {
            result += ",\"default\":";
            result += parameter.defaultBool ? "true" : "false";
        } else if (parameter.type == AnimationParameterType::Float) {
            result += ",\"default\":";
            appendNumber(result, parameter.defaultValue);
        }
        result.push_back('}');
    }
    result += "],\"layers\":[";
    for (std::size_t layerIndex = 0; layerIndex < controller.graph.layers.size(); ++layerIndex) {
        if (layerIndex != 0) result.push_back(',');
        const AnimationGraphLayer& layer = controller.graph.layers[layerIndex];
        result.push_back('{');
        appendQuoted(result, "name");
        result.push_back(':');
        appendQuoted(result, layer.name);
        result += ",\"additive\":";
        result += layer.additive ? "true" : "false";
        result += ",\"weight\":";
        appendNumber(result, layer.weight);
        result += ",\"targetWeight\":";
        appendNumber(result, layer.targetWeight);
        result += ",\"fadeSpeed\":";
        appendNumber(result, layer.fadeSpeed);
        result += ",\"boneMask\":[";
        for (std::size_t index = 0; index < layer.boneMask.size(); ++index) {
            if (index != 0) result.push_back(',');
            appendNumber(result, layer.boneMask[index]);
        }
        result += "],\"defaultState\":";
        result += std::to_string(layer.defaultState);
        result += ",\"states\":[";
        for (std::size_t index = 0; index < layer.states.size(); ++index) {
            if (index != 0) result.push_back(',');
            appendState(result, controller, layer.states[index], error);
        }
        result += "],\"transitions\":[";
        for (std::size_t index = 0; index < layer.transitions.size(); ++index) {
            if (index != 0) result.push_back(',');
            appendTransition(result, layer.transitions[index]);
        }
        result += "]}";
    }
    result += "]}";
    if (error != nullptr && !error->empty()) {
        return false;
    }
    out = std::move(result);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace hbn::scene
