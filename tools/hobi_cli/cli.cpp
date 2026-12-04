#include "cli.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>
#include <utility>

namespace hobi::cli {
namespace {

std::string trim(std::string_view text) {
    std::size_t begin = 0;
    while (begin < text.size() && std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
        ++begin;
    }
    std::size_t end = text.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

const JsonValue* errorField(const JsonValue& root, std::string_view field) {
    const JsonValue* error = root.Find("error");
    if (error == nullptr || !error->IsObject()) {
        return nullptr;
    }
    return error->Find(field);
}

} // namespace

bool Options::has(const std::string_view key) const {
    return values.find(std::string(key)) != values.end() ||
           flags.find(std::string(key)) != flags.end();
}

bool Options::flag(const std::string_view key) const {
    return flags.find(std::string(key)) != flags.end();
}

std::string Options::value(const std::string_view key, std::string fallback) const {
    const auto found = values.find(std::string(key));
    return found == values.end() ? std::move(fallback) : found->second;
}

std::optional<std::string> Options::optionalValue(const std::string_view key) const {
    const auto found = values.find(std::string(key));
    if (found == values.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::vector<std::string> Options::repeatedValues(const std::string_view key) const {
    std::vector<std::string> result;
    for (const auto& [name, value] : repeated) {
        if (name == key) {
            result.push_back(value);
        }
    }
    return result;
}

JsonValue makeObject() {
    JsonValue value;
    value.type = parcel::assets::JsonType::Object;
    return value;
}

JsonValue makeArray() {
    JsonValue value;
    value.type = parcel::assets::JsonType::Array;
    return value;
}

JsonValue makeString(std::string value) {
    JsonValue result;
    result.type = parcel::assets::JsonType::String;
    result.string_value = std::move(value);
    return result;
}

JsonValue makeNumber(const double value) {
    JsonValue result;
    result.type = parcel::assets::JsonType::Number;
    result.number_value = value;
    return result;
}

JsonValue makeBool(const bool value) {
    JsonValue result;
    result.type = parcel::assets::JsonType::Bool;
    result.bool_value = value;
    return result;
}

void addMember(JsonValue& object, std::string key, JsonValue value) {
    object.object_value.emplace_back(std::move(key), std::move(value));
}

void addElement(JsonValue& array, JsonValue value) {
    array.array_value.push_back(std::move(value));
}

JsonValue* mutableMember(JsonValue& object, const std::string_view key) {
    for (auto& [name, value] : object.object_value) {
        if (name == key) {
            return &value;
        }
    }
    return nullptr;
}

std::string serialize(const JsonValue& value, const bool pretty) {
    return parcel::assets::SerializeJson(value, pretty);
}

std::optional<JsonValue> parseJson(const std::string_view text) {
    auto parsed = parcel::assets::ParseJson(text);
    if (!parsed) {
        return std::nullopt;
    }
    return parsed.Value();
}

std::optional<JsonValue> parseJsonObject(const std::string_view text) {
    auto parsed = parseJson(text);
    if (!parsed || !parsed->IsObject()) {
        return std::nullopt;
    }
    return parsed;
}

Response success(const std::string_view command, JsonValue result, std::string text) {
    Response response;
    response.ok = true;
    response.exitCode = static_cast<int>(ExitCode::Success);
    response.json = makeObject();
    addMember(response.json, "ok", makeBool(true));
    addMember(response.json, "command", makeString(std::string(command)));
    addMember(response.json, "result", std::move(result));
    response.text = text.empty() ? std::string(command) : std::move(text);
    return response;
}

Response failure(const std::string_view command, std::string code, std::string message,
                 const int exitCode) {
    Response response;
    response.ok = false;
    response.exitCode = exitCode;
    response.json = makeObject();
    addMember(response.json, "ok", makeBool(false));
    addMember(response.json, "command", makeString(std::string(command)));
    JsonValue error = makeObject();
    addMember(error, "code", makeString(std::move(code)));
    addMember(error, "message", makeString(std::move(message)));
    addMember(response.json, "error", std::move(error));
    response.text = "error";
    return response;
}

void markFailure(Response& response, std::string code, std::string message, const int exitCode) {
    response.ok = false;
    response.exitCode = exitCode;
    if (JsonValue* value = mutableMember(response.json, "ok"); value != nullptr) {
        *value = makeBool(false);
    }
    if (response.json.object_value.empty()) {
        response.json = makeObject();
    }
    if (mutableMember(response.json, "error") == nullptr) {
        JsonValue error = makeObject();
        addMember(error, "code", makeString(std::move(code)));
        addMember(error, "message", makeString(std::move(message)));
        addMember(response.json, "error", std::move(error));
    }
}

Response fromCommandResult(const std::string_view command, const bool ok,
                           const std::string_view json, const std::string_view text) {
    const auto parsed = parseJson(json);
    if (!parsed) {
        return failure(command, "invalid_response", "command returned invalid JSON",
                       static_cast<int>(ExitCode::Runtime));
    }

    if (!ok) {
        std::string code = "command_failed";
        std::string message = "command failed";
        if (const JsonValue* codeValue = errorField(*parsed, "code");
            codeValue != nullptr && codeValue->IsString()) {
            code = codeValue->string_value;
        }
        if (const JsonValue* messageValue = errorField(*parsed, "message");
            messageValue != nullptr && messageValue->IsString()) {
            message = messageValue->string_value;
        }
        const int exitCode = exitCodeForError(code);
        return failure(command, std::move(code), std::move(message), exitCode);
    }

    Response response;
    response.ok = true;
    response.exitCode = static_cast<int>(ExitCode::Success);
    response.text = std::string(text);
    if (command == "schema") {
        response.json = *parsed;
        return response;
    }

    JsonValue result = makeObject();
    if (const JsonValue* payload = parsed->Find("result");
        payload != nullptr && payload->IsObject()) {
        result = *payload;
    } else if (parsed->IsObject()) {
        for (const auto& [key, value] : parsed->object_value) {
            if (key != "ok" && key != "command" && key != "result") {
                addMember(result, key, value);
            }
        }
    }
    response.json = makeObject();
    addMember(response.json, "ok", makeBool(true));
    addMember(response.json, "command", makeString(std::string(command)));
    addMember(response.json, "result", std::move(result));
    return response;
}

int exitCodeForError(const std::string_view code) {
    if (code == "invalid_argument" || code == "invalid_json" || code == "unknown_command" ||
        code == "unknown_field" || code == "unknown_component" || code == "missing_field" ||
        code == "unsupported_argument") {
        return static_cast<int>(ExitCode::Usage);
    }
    if (code == "not_found" || code == "entity_not_found" || code == "component_not_found" ||
        code == "parent_not_found" || code == "project_not_found" || code == "file_not_found" ||
        code == "scene_not_found") {
        return static_cast<int>(ExitCode::NotFound);
    }
    if (code == "asset_not_found" || code == "validation_failed" || code == "invalid_scene" ||
        code == "invalid_project" || code == "component_exists" || code == "cycle_detected" ||
        code == "batch_failed") {
        return static_cast<int>(ExitCode::Invalid);
    }
    if (code == "unavailable" || code == "asset_service_unavailable" ||
        code == "toolchain_not_found" || code == "toolchain_invalid") {
        return static_cast<int>(ExitCode::Environment);
    }
    if (code == "screenshot_unavailable" || code == "screenshot_failed") {
        return static_cast<int>(ExitCode::ScreenshotUnavailable);
    }
    if (code == "io_error" || code == "save_failed" || code == "runtime_error" ||
        code == "script_build_failed") {
        return static_cast<int>(ExitCode::Runtime);
    }
    return static_cast<int>(ExitCode::Runtime);
}

std::optional<std::vector<double>> parseNumberList(const std::string_view text) {
    std::string normalized;
    normalized.reserve(text.size());
    bool previousSeparator = true;
    for (const char value : text) {
        const bool separator = value == ',' || value == '[' || value == ']' || value == '(' ||
                               value == ')' || std::isspace(static_cast<unsigned char>(value)) != 0;
        if (separator) {
            if (!previousSeparator) {
                normalized.push_back(' ');
            }
            previousSeparator = true;
            continue;
        }
        normalized.push_back(value);
        previousSeparator = false;
    }

    std::istringstream stream(normalized);
    std::vector<double> numbers;
    double value = 0.0;
    while (stream >> value) {
        if (!std::isfinite(value)) {
            return std::nullopt;
        }
        numbers.push_back(value);
    }
    if (!stream.eof() || numbers.empty()) {
        return std::nullopt;
    }
    return numbers;
}

std::optional<double> parseNumber(const std::string_view text) {
    const std::string value = trim(text);
    if (value.empty()) {
        return std::nullopt;
    }
    char* end = nullptr;
    errno = 0;
    const double result = std::strtod(value.c_str(), &end);
    if (errno != 0 || end != value.c_str() + value.size() || !std::isfinite(result)) {
        return std::nullopt;
    }
    return result;
}

std::optional<bool> parseBool(const std::string_view text) {
    std::string lowered(text);
    std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](const char value) {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(value)));
    });
    if (lowered == "true" || lowered == "1" || lowered == "yes" || lowered == "on") {
        return true;
    }
    if (lowered == "false" || lowered == "0" || lowered == "no" || lowered == "off") {
        return false;
    }
    return std::nullopt;
}

std::optional<int> parseInt(const std::string_view text) {
    const std::string value = trim(text);
    if (value.empty()) {
        return std::nullopt;
    }
    int result = 0;
    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), result);
    if (error != std::errc{} || end != value.data() + value.size()) {
        return std::nullopt;
    }
    return result;
}

std::string readTextFile(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return {};
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    return buffer.str();
}

} // namespace hobi::cli
