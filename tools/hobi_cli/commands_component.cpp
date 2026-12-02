#include "commands.hpp"

#include <filesystem>
#include <string>
#include <utility>

namespace hobi::cli {
namespace {

std::optional<JsonValue> readValues(const Options& options, Response& error,
                                    const std::string_view command) {
    std::string text;
    if (const auto inlineValues = options.optionalValue("json-args");
        inlineValues.has_value() && !inlineValues->empty()) {
        text = *inlineValues;
    } else if (const auto file = options.optionalValue("json-file");
               file.has_value() && !file->empty()) {
        const std::filesystem::path path(*file);
        std::error_code code;
        if (!std::filesystem::exists(path, code)) {
            error = failure(command, "file_not_found", "JSON file not found: " + path.string(),
                            static_cast<int>(ExitCode::NotFound));
            return std::nullopt;
        }
        text = readTextFile(path);
        if (text.empty()) {
            error = failure(command, "invalid_json",
                            "JSON file is empty or unreadable: " + path.string(),
                            static_cast<int>(ExitCode::Invalid));
            return std::nullopt;
        }
    } else if (const auto values = options.optionalValue("values");
               values.has_value() && !values->empty()) {
        text = *values;
    } else {
        return makeObject();
    }

    const auto parsed = parseJsonObject(text);
    if (!parsed) {
        error = failure(command, "invalid_argument", "--json-args/--values must be a JSON object",
                        static_cast<int>(ExitCode::Usage));
        return std::nullopt;
    }
    return parsed;
}

std::optional<std::string> entityId(const Options& options, Response& error,
                                    const std::string_view command) {
    const std::string value = options.value("entity");
    if (value.empty()) {
        error = failure(command, "invalid_argument", "missing required --entity",
                        static_cast<int>(ExitCode::Usage));
        return std::nullopt;
    }
    return value;
}

std::optional<std::string> componentType(const Options& options, Response& error,
                                         const std::string_view command) {
    const std::string value = options.value("type");
    if (value.empty()) {
        error = failure(command, "invalid_argument", "missing required --type",
                        static_cast<int>(ExitCode::Usage));
        return std::nullopt;
    }
    return value;
}

} // namespace

Response runComponent(const Options& options) {
    const std::string name =
        options.positionals.size() > 1U ? options.positionals[1] : std::string{};
    const std::string command = "component." + name;
    Response error;

    if (name == "schema") {
        JsonValue args = makeObject();
        const std::string type = options.value("type");
        if (!type.empty()) {
            addMember(args, "type", makeString(type));
        }
        hbn::editor::EditorCommandService service;
        const hbn::editor::CommandResult result = service.execute(command, serialize(args), {});
        return fromCommandResult(command, result.ok, result.json,
                                 result.text.empty() ? command : result.text);
    }

    JsonValue args = makeObject();
    if (name == "list" || name == "get" || name == "set" || name == "add" || name == "remove") {
        const auto entity = entityId(options, error, command);
        if (!entity) {
            return error;
        }
        addMember(args, "entity", makeString(*entity));
    } else {
        return failure("component", "unknown_command",
                       "unknown component command: " + name +
                           " (expected schema, list, get, set, add, remove)",
                       static_cast<int>(ExitCode::Usage));
    }

    if (name == "get" || name == "remove") {
        const auto type = componentType(options, error, command);
        if (!type) {
            return error;
        }
        addMember(args, "type", makeString(*type));
        return executeSceneCommand(options, command, std::move(args), name == "remove");
    }

    if (name == "set" || name == "add") {
        const auto type = componentType(options, error, command);
        if (!type) {
            return error;
        }
        addMember(args, "type", makeString(*type));
        const auto values = readValues(options, error, command);
        if (!values) {
            return error;
        }
        if (!values->object_value.empty()) {
            addMember(args, "values", *values);
        }
        return executeSceneCommand(options, command, std::move(args), true);
    }

    return executeSceneCommand(options, command, std::move(args), false);
}

} // namespace hobi::cli
