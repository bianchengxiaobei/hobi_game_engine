#include "commands.hpp"

#include <hbn/scene/animator.hpp>

#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <system_error>

namespace hobi::cli {
namespace {

bool parseEntityId(const std::string_view text, hbn::PersistentId& entity) {
    if (text.empty()) {
        return false;
    }
    std::uint64_t value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || value == 0) {
        return false;
    }
    entity = hbn::PersistentId{value};
    return true;
}

Response animatorCommand(const Options& options, const std::string& command,
                         SceneSession& session) {
    const std::string entityText = options.value("entity");
    hbn::PersistentId entity;
    if (!parseEntityId(entityText, entity)) {
        return failure(command, "invalid_argument", "--entity must be a nonzero entity id",
                       static_cast<int>(ExitCode::Usage));
    }
    const int layer = parseInt(options.value("layer", "0")).value_or(0);
    hbn::scene::AnimatorSystem animator;
    std::string error;
    if (command == "animator.set-float") {
        const std::string name = options.value("name");
        const auto value = parseNumber(options.value("value"));
        if (name.empty() || !value) {
            return failure(command, "invalid_argument", "--name and numeric --value are required",
                           static_cast<int>(ExitCode::Usage));
        }
        if (!animator.setParameterFloat(session.document.world(), entity, name,
                                        static_cast<float>(*value), &error)) {
            return failure(command, "animator_failed", error,
                           static_cast<int>(ExitCode::Runtime));
        }
    } else if (command == "animator.set-bool") {
        const std::string name = options.value("name");
        const auto value = parseBool(options.value("value"));
        if (name.empty() || !value) {
            return failure(command, "invalid_argument", "--name and boolean --value are required",
                           static_cast<int>(ExitCode::Usage));
        }
        if (!animator.setParameterBool(session.document.world(), entity, name, *value,
                                       &error)) {
            return failure(command, "animator_failed", error,
                           static_cast<int>(ExitCode::Runtime));
        }
    } else if (command == "animator.trigger") {
        if (!animator.setTrigger(session.document.world(), entity, options.value("name"),
                                 &error)) {
            return failure(command, "animator_failed", error,
                           static_cast<int>(ExitCode::Runtime));
        }
    } else if (command == "animator.state") {
        hbn::scene::AnimatorLayerState state;
        if (!animator.tryGetLayerState(session.document.world(), entity, layer, state,
                                       &error)) {
            return failure(command, "animator_failed", error,
                           static_cast<int>(ExitCode::Runtime));
        }
        JsonValue result = makeObject();
        addMember(result, "entity", makeNumber(static_cast<double>(entity.value)));
        addMember(result, "layer", makeNumber(layer));
        addMember(result, "clipIndex", makeNumber(state.clipIndex));
        addMember(result, "time", makeNumber(state.time));
        addMember(result, "speed", makeNumber(state.speed));
        addMember(result, "weight", makeNumber(state.weight));
        addMember(result, "targetWeight", makeNumber(state.targetWeight));
        addMember(result, "additive", makeBool(state.additive));
        return success(command, std::move(result), "animator state");
    } else {
        return failure(command, "unknown_command", "unknown animator command", 
                       static_cast<int>(ExitCode::Usage));
    }

    JsonValue result = makeObject();
    addMember(result, "entity", makeNumber(static_cast<double>(entity.value)));
    addMember(result, "applied", makeBool(true));
    return success(command, std::move(result), "animator parameter applied");
}

} // namespace

Response runAnimator(const Options& options, SceneSession& session) {
    if (options.positionals.size() < 2) {
        return failure("animator", "invalid_argument",
                       "animator requires a subcommand (set-float, set-bool, trigger, state)",
                       static_cast<int>(ExitCode::Usage));
    }
    const std::string& subcommand = options.positionals[1];
    std::string command = "animator." + subcommand;
    if (subcommand != "set-float" && subcommand != "set-bool" && subcommand != "trigger" &&
        subcommand != "state") {
        return failure(command, "unknown_command", "unknown animator command: " + subcommand,
                       static_cast<int>(ExitCode::Usage));
    }
    return animatorCommand(options, command, session);
}

Response runAnimator(const Options& options) {
    if (options.positionals.size() < 2) {
        return failure("animator", "invalid_argument",
                       "animator requires a subcommand (set-float, set-bool, trigger, state)",
                       static_cast<int>(ExitCode::Usage));
    }
    const std::string& subcommand = options.positionals[1];
    if (subcommand != "set-float" && subcommand != "set-bool" && subcommand != "trigger" &&
        subcommand != "state") {
        return failure("animator." + subcommand, "unknown_command",
                       "unknown animator command: " + subcommand,
                       static_cast<int>(ExitCode::Usage));
    }
    SceneSession session;
    Response error;
    if (!openScene(options, session, error)) {
        return error;
    }
    return runAnimator(options, session);
}

} // namespace hobi::cli
