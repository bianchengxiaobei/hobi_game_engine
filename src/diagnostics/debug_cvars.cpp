#include <hbn/diagnostics/debug_cvars.hpp>

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace hbn::diagnostics {

namespace {

bool defineOne(CvarRegistry& registry, const CvarType type, const char* name,
               const char* defaultValue, const char* description, std::string* error) {
    CvarDesc desc;
    desc.name = name;
    desc.type = type;
    desc.defaultValue = defaultValue;
    desc.description = description;
    return registry.define(desc, error);
}

std::string joinArguments(const std::span<const std::string_view> args, const std::size_t begin) {
    std::string result;
    for (std::size_t index = begin; index < args.size(); ++index) {
        if (!result.empty()) {
            result.push_back(' ');
        }
        result.append(args[index]);
    }
    return result;
}

std::string describe(const CvarInfo& info) {
    std::string result = info.name;
    result.append(" = ");
    result.append(info.value);
    return result;
}

} // namespace

bool registerFirstBatchCvars(CvarRegistry& registry, const FirstBatchCvarDefaults& defaults,
                             std::string* error) {
    std::string localError;
    if (error == nullptr) {
        error = &localError;
    }

    const bool ok =
        defineOne(registry, CvarType::Bool, "r.shadows", "true", "Enable shadow rendering",
                  error) &&
        defineOne(registry, CvarType::Bool, "r.gpu_deformation", "true",
                  "Enable GPU skin deformation", error) &&
        defineOne(registry, CvarType::String, "r.debug_view", "none", "Renderer debug view mode",
                  error) &&
        defineOne(registry, CvarType::Float, "time.scale", "1", "Simulation time scale", error) &&
        defineOne(registry, CvarType::Bool, "time.paused", "false", "Pause simulation time",
                  error) &&
        defineOne(registry, CvarType::Bool, "profile.enabled", "true",
                  "Enable frame profiler capture", error) &&
        defineOne(registry, CvarType::Bool, "debugdraw.enabled", "true",
                  "Enable debug draw submission", error) &&
        defineOne(registry, CvarType::Bool, "debugdraw.depth_test", "true",
                  "Depth-test debug draw lines", error) &&
        defineOne(registry, CvarType::Bool, "gpu.markers", "true", "Enable engine GPU markers",
                  error) &&
        defineOne(registry, CvarType::Bool, "r.pso.cache", "true",
                  "Enable PSO disk cache", error) &&
        defineOne(registry, CvarType::Bool, "r.pso.warmup", "true",
                  "Enable startup pipeline warmup", error) &&
        defineOne(registry, CvarType::Bool, "console.enabled",
                  defaults.consoleEnabled ? "true" : "false", "Enable the runtime console", error);
    return ok;
}

bool registerCvarConsoleCommands(ConsoleService& console, CvarRegistry& registry) {
    bool registered = true;

    const bool listRegistered = console.registerCommand(
        ConsoleCommandDesc{"cvar.list", "cvar.list [prefix]", "List registered CVars", "cvar",
                           false},
        [&registry](const std::span<const std::string_view> args) {
            if (args.size() > 1) {
                return ConsoleResult{false, {}, "usage: cvar.list [prefix]"};
            }
            std::string output;
            for (const CvarInfo& info :
                 registry.list(args.empty() ? std::string_view{} : args[0])) {
                if (!output.empty()) {
                    output.push_back('\n');
                }
                output.append(describe(info));
            }
            return ConsoleResult{true, std::move(output), {}};
        });
    registered = listRegistered && registered;

    const bool getRegistered = console.registerCommand(
        ConsoleCommandDesc{"cvar.get", "cvar.get <name>", "Print a CVar value", "cvar", false},
        [&registry](const std::span<const std::string_view> args) {
            if (args.size() != 1) {
                return ConsoleResult{false, {}, "usage: cvar.get <name>"};
            }
            const std::optional<CvarInfo> info = registry.find(args[0]);
            if (!info.has_value()) {
                return ConsoleResult{false, {}, "unknown cvar '" + std::string(args[0]) + "'"};
            }
            return ConsoleResult{true, describe(*info), {}};
        });
    registered = getRegistered && registered;

    const bool setRegistered = console.registerCommand(
        ConsoleCommandDesc{"cvar.set", "cvar.set <name> <value...>", "Set a CVar value", "cvar",
                           false},
        [&registry](const std::span<const std::string_view> args) {
            if (args.size() < 2) {
                return ConsoleResult{false, {}, "usage: cvar.set <name> <value...>"};
            }
            const std::string value = joinArguments(args, 1);
            std::string error;
            if (!registry.set(args[0], value, &error)) {
                return ConsoleResult{false, {}, std::move(error)};
            }
            const std::optional<CvarInfo> info = registry.find(args[0]);
            return ConsoleResult{true, info.has_value() ? describe(*info) : std::string{}, {}};
        });
    registered = setRegistered && registered;

    const bool resetRegistered = console.registerCommand(
        ConsoleCommandDesc{"cvar.reset", "cvar.reset <name>", "Reset a CVar to its default", "cvar",
                           false},
        [&registry](const std::span<const std::string_view> args) {
            if (args.size() != 1) {
                return ConsoleResult{false, {}, "usage: cvar.reset <name>"};
            }
            const std::optional<CvarInfo> before = registry.find(args[0]);
            if (!before.has_value()) {
                return ConsoleResult{false, {}, "unknown cvar '" + std::string(args[0]) + "'"};
            }
            if (before->readOnly) {
                return ConsoleResult{false, {}, "cvar '" + before->name + "' is read-only"};
            }
            if (!registry.reset(args[0])) {
                return ConsoleResult{false, {}, "failed to reset cvar '" + before->name + "'"};
            }
            const std::optional<CvarInfo> after = registry.find(args[0]);
            return ConsoleResult{true, after.has_value() ? describe(*after) : std::string{}, {}};
        });
    registered = resetRegistered && registered;

    const bool timeScaleRegistered = console.registerCommand(
        ConsoleCommandDesc{"time.scale", "time.scale <value>", "Set simulation time scale", "time",
                           false},
        [&registry](const std::span<const std::string_view> args) {
            if (args.size() != 1) {
                return ConsoleResult{false, {}, "usage: time.scale <value>"};
            }
            std::string error;
            if (!registry.set("time.scale", args[0], &error)) {
                return ConsoleResult{false, {}, std::move(error)};
            }
            const std::optional<CvarInfo> info = registry.find("time.scale");
            return ConsoleResult{true, info.has_value() ? describe(*info) : std::string{}, {}};
        });
    registered = timeScaleRegistered && registered;

    const bool timePausedRegistered = console.registerCommand(
        ConsoleCommandDesc{"time.paused", "time.paused <0|1>", "Pause or resume simulation", "time",
                           false},
        [&registry](const std::span<const std::string_view> args) {
            if (args.size() != 1) {
                return ConsoleResult{false, {}, "usage: time.paused <0|1>"};
            }
            std::string error;
            if (!registry.set("time.paused", args[0], &error)) {
                return ConsoleResult{false, {}, std::move(error)};
            }
            const std::optional<CvarInfo> info = registry.find("time.paused");
            return ConsoleResult{true, info.has_value() ? describe(*info) : std::string{}, {}};
        });
    registered = timePausedRegistered && registered;

    return registered;
}

} // namespace hbn::diagnostics
