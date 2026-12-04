#pragma once

#include <parcel/assets/json.hpp>

#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hobi::cli {

using JsonValue = parcel::assets::JsonValue;

enum class ExitCode : int {
    Success = 0,
    Usage = 2,
    NotFound = 3,
    Invalid = 4,
    Runtime = 5,
    Package = 6,
    Environment = 7,
    ScreenshotUnavailable = 77,
};

struct Options {
    std::string executable;
    std::vector<std::string> positionals;
    std::map<std::string, std::string> values;
    std::set<std::string> flags;
    std::vector<std::pair<std::string, std::string>> repeated;

    bool has(std::string_view key) const;
    std::vector<std::string> repeatedValues(std::string_view key) const;
    bool flag(std::string_view key) const;
    std::string value(std::string_view key, std::string fallback = {}) const;
    std::optional<std::string> optionalValue(std::string_view key) const;
    bool json() const { return flag("json"); }
    bool dryRun() const { return flag("dry-run"); }
};

struct Response {
    bool ok = false;
    int exitCode = static_cast<int>(ExitCode::Success);
    JsonValue json;
    std::string text;
};

JsonValue makeObject();
JsonValue makeArray();
JsonValue makeString(std::string value);
JsonValue makeNumber(double value);
JsonValue makeBool(bool value);
void addMember(JsonValue& object, std::string key, JsonValue value);
void addElement(JsonValue& array, JsonValue value);
JsonValue* mutableMember(JsonValue& object, std::string_view key);

std::string serialize(const JsonValue& value, bool pretty = false);
std::optional<JsonValue> parseJson(std::string_view text);
std::optional<JsonValue> parseJsonObject(std::string_view text);

Response success(std::string_view command, JsonValue result = makeObject(), std::string text = {});
Response failure(std::string_view command, std::string code, std::string message, int exitCode);
void markFailure(Response& response, std::string code, std::string message, int exitCode);
Response fromCommandResult(std::string_view command, bool ok, std::string_view json,
                           std::string_view text);
int exitCodeForError(std::string_view code);

std::optional<std::vector<double>> parseNumberList(std::string_view text);
std::optional<double> parseNumber(std::string_view text);
std::optional<bool> parseBool(std::string_view text);
std::optional<int> parseInt(std::string_view text);
std::string readTextFile(const std::filesystem::path& path);

} // namespace hobi::cli
