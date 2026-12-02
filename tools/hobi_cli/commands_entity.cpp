#include "commands.hpp"

#include <cmath>
#include <filesystem>
#include <numbers>
#include <string>
#include <system_error>
#include <utility>

namespace hobi::cli {
namespace {

std::optional<std::vector<double>> readNumbers(const Options& options, const std::string_view key,
                                               const std::size_t expected, Response& error,
                                               const std::string_view command) {
    const auto value = options.optionalValue(key);
    if (!value.has_value()) {
        return std::vector<double>{};
    }
    const auto numbers = parseNumberList(*value);
    if (!numbers || numbers->size() != expected) {
        error = failure(command, "invalid_argument",
                        "--" + std::string(key) + " must contain " + std::to_string(expected) +
                            " numbers",
                        static_cast<int>(ExitCode::Usage));
        return std::nullopt;
    }
    return numbers;
}

JsonValue numberArray(const std::vector<double>& values) {
    JsonValue result = makeArray();
    for (const double value : values) {
        addElement(result, makeNumber(value));
    }
    return result;
}

JsonValue quatJson(const std::vector<double>& values) {
    if (values.size() == 4U) {
        return numberArray(values);
    }

    const double halfToRadians = std::numbers::pi / 360.0;
    const double roll = values[0] * halfToRadians;
    const double pitch = values[1] * halfToRadians;
    const double yaw = values[2] * halfToRadians;
    const double cr = std::cos(roll);
    const double sr = std::sin(roll);
    const double cp = std::cos(pitch);
    const double sp = std::sin(pitch);
    const double cy = std::cos(yaw);
    const double sy = std::sin(yaw);

    JsonValue result = makeArray();
    addElement(result, makeNumber(sr * cp * cy - cr * sp * sy));
    addElement(result, makeNumber(cr * sp * cy + sr * cp * sy));
    addElement(result, makeNumber(cr * cp * sy - sr * sp * cy));
    addElement(result, makeNumber(cr * cp * cy + sr * sp * sy));
    return result;
}

bool addTransform(JsonValue& args, const Options& options, Response& error,
                  const std::string_view command) {
    const auto position = readNumbers(options, "position", 3U, error, command);
    if (!position) {
        return false;
    }
    const auto scale = readNumbers(options, "scale", 3U, error, command);
    if (!scale) {
        return false;
    }

    const auto rotationText = options.optionalValue("rotation");
    std::optional<std::vector<double>> rotation;
    if (rotationText.has_value()) {
        rotation = parseNumberList(*rotationText);
        if (!rotation || (rotation->size() != 3U && rotation->size() != 4U)) {
            error = failure(command, "invalid_argument",
                            "--rotation must contain 3 Euler angles or 4 quaternion values",
                            static_cast<int>(ExitCode::Usage));
            return false;
        }
    }

    if (position->empty() && scale->empty() && !rotation.has_value()) {
        return true;
    }

    JsonValue transform = makeObject();
    if (!position->empty()) {
        addMember(transform, "position", numberArray(*position));
    }
    if (rotation.has_value()) {
        addMember(transform, "rotation", quatJson(*rotation));
    }
    if (!scale->empty()) {
        addMember(transform, "scale", numberArray(*scale));
    }
    addMember(args, "transform", std::move(transform));
    return true;
}

std::optional<std::string> requiredValue(const Options& options, const std::string_view key,
                                         Response& error, const std::string_view command) {
    const std::string value = options.value(key);
    if (value.empty()) {
        error = failure(command, "invalid_argument", "missing required --" + std::string(key),
                        static_cast<int>(ExitCode::Usage));
        return std::nullopt;
    }
    return value;
}

bool addOptionalId(JsonValue& args, const Options& options, const std::string_view key) {
    const std::string value = options.value(key);
    if (!value.empty()) {
        addMember(args, std::string(key), makeString(value));
    }
    return true;
}

bool addComponents(JsonValue& args, const Options& options, Response& error,
                   const std::string_view command) {
    std::string text;
    if (const auto value = options.optionalValue("components");
        value.has_value() && !value->empty()) {
        text = *value;
    } else if (const auto file = options.optionalValue("components-file");
               file.has_value() && !file->empty()) {
        std::error_code code;
        if (!std::filesystem::exists(*file, code)) {
            error = failure(command, "file_not_found", "components file not found: " + *file,
                            static_cast<int>(ExitCode::NotFound));
            return false;
        }
        text = readTextFile(*file);
        if (text.empty()) {
            error =
                failure(command, "invalid_json", "components file is empty or unreadable: " + *file,
                        static_cast<int>(ExitCode::Invalid));
            return false;
        }
    } else {
        return true;
    }

    const auto components = parseJsonObject(text);
    if (!components) {
        error = failure(command, "invalid_argument", "--components must be a JSON object",
                        static_cast<int>(ExitCode::Usage));
        return false;
    }
    addMember(args, "components", *components);
    return true;
}

} // namespace

Response runEntity(const Options& options) {
    const std::string name =
        options.positionals.size() > 1U ? options.positionals[1] : std::string{};
    const std::string command = "entity." + name;
    JsonValue args = makeObject();
    Response error;

    if (name == "create") {
        const auto entityName = requiredValue(options, "name", error, command);
        if (!entityName) {
            return error;
        }
        addMember(args, "name", makeString(*entityName));
        addOptionalId(args, options, "parent");
        if (!addTransform(args, options, error, command) ||
            !addComponents(args, options, error, command)) {
            return error;
        }
        return executeSceneCommand(options, command, std::move(args), true);
    }

    if (name == "destroy") {
        const auto id = requiredValue(options, "id", error, command);
        if (!id) {
            return error;
        }
        addMember(args, "id", makeString(*id));
        return executeSceneCommand(options, command, std::move(args), true);
    }

    if (name == "duplicate" || name == "reparent") {
        const auto id = requiredValue(options, "id", error, command);
        if (!id) {
            return error;
        }
        addMember(args, "id", makeString(*id));
        addOptionalId(args, options, "parent");
        return executeSceneCommand(options, command, std::move(args), true);
    }

    if (name == "rename") {
        const auto id = requiredValue(options, "id", error, command);
        const auto newName = requiredValue(options, "name", error, command);
        if (!id || !newName) {
            return error;
        }
        addMember(args, "id", makeString(*id));
        addMember(args, "name", makeString(*newName));
        return executeSceneCommand(options, command, std::move(args), true);
    }

    if (name == "transform") {
        const auto id = requiredValue(options, "id", error, command);
        if (!id) {
            return error;
        }
        addMember(args, "id", makeString(*id));
        if (!addTransform(args, options, error, command)) {
            return error;
        }
        return executeSceneCommand(options, command, std::move(args), true);
    }

    if (name == "enable") {
        const auto id = requiredValue(options, "id", error, command);
        if (!id) {
            return error;
        }
        const auto enabledText = options.optionalValue("enabled");
        if (!enabledText.has_value()) {
            return failure(command, "invalid_argument", "missing required --enabled",
                           static_cast<int>(ExitCode::Usage));
        }
        const auto enabled = parseBool(*enabledText);
        if (!enabled) {
            return failure(command, "invalid_argument", "--enabled must be a boolean",
                           static_cast<int>(ExitCode::Usage));
        }
        addMember(args, "id", makeString(*id));
        addMember(args, "enabled", makeBool(*enabled));
        return executeSceneCommand(options, command, std::move(args), true);
    }

    if (name == "get") {
        const auto id = requiredValue(options, "id", error, command);
        if (!id) {
            return error;
        }
        addMember(args, "id", makeString(*id));
        const std::string mode = options.value("components", "full");
        addMember(args, "components", makeString(mode));
        return executeSceneCommand(options, command, std::move(args), false);
    }

    if (name == "list") {
        const std::string filter = options.value("filter");
        if (!filter.empty()) {
            addMember(args, "filter", makeString(filter));
        }
        return executeSceneCommand(options, command, std::move(args), false);
    }

    return failure("entity", "unknown_command",
                   "unknown entity command: " + name +
                       " (expected create, destroy, duplicate, reparent, rename, transform, "
                       "enable, get, list)",
                   static_cast<int>(ExitCode::Usage));
}

} // namespace hobi::cli
