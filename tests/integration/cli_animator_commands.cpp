#include "commands.hpp"

#include <hbn/scene/animator.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/world.hpp>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>

namespace {

using hobi::cli::JsonValue;
using hobi::cli::Options;
using hobi::cli::Response;

bool check(const bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "cli animator commands: %s\n", message);
    }
    return condition;
}

const JsonValue* resultOf(const Response& response) { return response.json.Find("result"); }

const JsonValue* numberField(const JsonValue& object, const std::string_view name) {
    const JsonValue* value = object.Find(name);
    return value != nullptr && value->IsNumber() ? value : nullptr;
}

bool hasError(const Response& response, const std::string_view code, const int exitCode) {
    const JsonValue* error = response.json.Find("error");
    if (error == nullptr || !error->IsObject() || response.exitCode != exitCode) {
        return false;
    }
    const JsonValue* value = error->Find("code");
    return value != nullptr && value->IsString() && value->string_value == code;
}

Options animatorOptions(const std::string_view subcommand, const hbn::PersistentId entity) {
    Options options;
    options.positionals = {"animator", std::string(subcommand)};
    options.values["entity"] = std::to_string(entity.value);
    return options;
}

} // namespace

int main() {
    hobi::cli::SceneSession session;
    hbn::World& world = session.document.world();
    const hbn::asset::AssetGuid clip = [] {
        hbn::asset::AssetGuid guid;
        guid.bytes[0] = 0x42;
        guid.bytes[15] = 0x7a;
        return guid;
    }();

    const hbn::PersistentId entityId = world.commands().create(
        {}, [&world, clip](const entt::entity entity) {
            hbn::AnimationPlayer player;
            player.clips = {clip};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));

            hbn::AnimationGraph graph;
            graph.enabled = true;
            graph.parameters = {
                hbn::AnimationParameter{"speed", hbn::AnimationParameterType::Float, 0.0f, false},
                hbn::AnimationParameter{"grounded", hbn::AnimationParameterType::Bool, 0.0f, true},
                hbn::AnimationParameter{"jump", hbn::AnimationParameterType::Trigger, 0.0f,
                                        false}};
            graph.parameterValues = {0.0f, 1.0f, 0.0f};
            graph.parameterFlags = {0, 0, 0};
            hbn::AnimationGraphLayer layer;
            layer.name = "Base";
            layer.weight = 1.0f;
            layer.targetWeight = 1.0f;
            layer.time = 0.5f;
            hbn::AnimationGraphState state;
            state.name = "idle";
            state.clipIndex = 0;
            layer.states.push_back(state);
            graph.layers.push_back(std::move(layer));
            world.registry().emplace<hbn::AnimationGraph>(entity, std::move(graph));
        });
    world.commands().flush(world.registry());

    {
        Options options = animatorOptions("set-float", entityId);
        options.values["name"] = "speed";
        options.values["value"] = "1.5";
        const Response response = hobi::cli::runAnimator(options, session);
        const auto* graph = world.registry().try_get<hbn::AnimationGraph>(world.lookup(entityId));
        if (!check(response.ok, "set-float failed") || graph == nullptr ||
            !check(graph->parameterValues[0] == 1.5f, "set-float did not update the parameter")) {
            return 1;
        }
    }

    {
        Options options = animatorOptions("set-bool", entityId);
        options.values["name"] = "grounded";
        options.values["value"] = "false";
        const Response response = hobi::cli::runAnimator(options, session);
        const auto* graph = world.registry().try_get<hbn::AnimationGraph>(world.lookup(entityId));
        if (!check(response.ok, "set-bool failed") || graph == nullptr ||
            !check(graph->parameterValues[1] == 0.0f, "set-bool did not update the parameter")) {
            return 1;
        }
    }

    {
        Options options = animatorOptions("trigger", entityId);
        options.values["name"] = "jump";
        const Response response = hobi::cli::runAnimator(options, session);
        const auto* graph = world.registry().try_get<hbn::AnimationGraph>(world.lookup(entityId));
        if (!check(response.ok, "trigger failed") || graph == nullptr ||
            !check(graph->parameterFlags[2] == 1, "trigger did not set the parameter flag")) {
            return 1;
        }
    }

    {
        Options options = animatorOptions("state", entityId);
        options.values["layer"] = "0";
        const Response response = hobi::cli::runAnimator(options, session);
        const JsonValue* result = resultOf(response);
        const JsonValue* time = result != nullptr ? numberField(*result, "time") : nullptr;
        const JsonValue* clipIndex =
            result != nullptr ? numberField(*result, "clipIndex") : nullptr;
        if (!check(response.ok, "state failed") || time == nullptr || clipIndex == nullptr ||
            !check(time->number_value == 0.5, "state reported the wrong time") ||
            !check(clipIndex->number_value == 0.0, "state reported the wrong clip")) {
            return 1;
        }
    }

    {
        Options options = animatorOptions("set-float", entityId);
        options.values["name"] = "missing";
        options.values["value"] = "1.0";
        const Response response = hobi::cli::runAnimator(options, session);
        if (!check(hasError(response, "animator_failed",
                            static_cast<int>(hobi::cli::ExitCode::Runtime)),
                   "missing parameter did not fail")) {
            return 1;
        }
    }

    {
        Options options = animatorOptions("state", entityId);
        options.values["layer"] = "4";
        const Response response = hobi::cli::runAnimator(options, session);
        if (!check(hasError(response, "animator_failed",
                            static_cast<int>(hobi::cli::ExitCode::Runtime)),
                   "missing layer did not fail")) {
            return 1;
        }
    }

#if defined(HBN_ANIMATOR_CLI_PROJECT)
    {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        const std::filesystem::path scenePath =
            std::filesystem::temp_directory_path() /
            ("hbn_cli_animator_" + std::to_string(stamp) + ".hbnscene");
        std::string saveError;
        if (!check(session.document.save(scenePath.string(), &saveError),
                   "could not save the animator scene fixture")) {
            std::fprintf(stderr, "cli animator commands: %s\n", saveError.c_str());
            return 1;
        }
        Options options = animatorOptions("set-float", entityId);
        options.values["name"] = "speed";
        options.values["value"] = "2.0";
        options.values["project"] = HBN_ANIMATOR_CLI_PROJECT;
        options.values["scene"] = scenePath.string();
        const Response response = hobi::cli::runAnimator(options);
        std::error_code removeError;
        std::filesystem::remove(scenePath, removeError);
        if (!check(response.ok, "file-backed animator command failed")) {
            const JsonValue* error = response.json.Find("error");
            const JsonValue* code = error != nullptr ? error->Find("code") : nullptr;
            const JsonValue* message = error != nullptr ? error->Find("message") : nullptr;
            std::fprintf(stderr, "cli animator commands: exit=%d scene=%s code=%s message=%s\n",
                         response.exitCode, scenePath.string().c_str(),
                         code != nullptr && code->IsString() ? code->string_value.c_str() : "?",
                         message != nullptr && message->IsString()
                             ? message->string_value.c_str()
                             : "?");
            return 1;
        }
    }
#endif

    return 0;
}
