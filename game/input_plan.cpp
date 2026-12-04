#include "input_plan.hpp"

#include <parcel/assets/json.hpp>

#include <array>
#include <cmath>
#include <fstream>
#include <limits>
#include <string_view>
#include <utility>

namespace hbn::game {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

bool isKnownField(const std::string_view field) {
    static constexpr std::array<std::string_view, 7> kFields = {
        "frame", "player", "action", "button", "value", "axis", "comment",
    };
    for (const std::string_view candidate : kFields) {
        if (candidate == field) {
            return true;
        }
    }
    return false;
}

bool parseNonNegativeInteger(const parcel::assets::JsonValue& value, std::uint64_t& out) {
    if (!value.IsNumber() || value.number_value < 0.0 ||
        std::floor(value.number_value) != value.number_value ||
        value.number_value > static_cast<double>(std::numeric_limits<std::uint64_t>::max())) {
        return false;
    }
    out = static_cast<std::uint64_t>(value.number_value);
    return true;
}

} // namespace

bool parseInputPlanFile(const std::filesystem::path& path, InputPlan& plan, std::string* error) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return fail(error, "cannot open input plan: " + path.string());
    }

    plan = {};
    std::string text;
    std::size_t lineNumber = 0;
    while (std::getline(stream, text)) {
        ++lineNumber;
        const std::size_t first = text.find_first_not_of(" \t\r");
        if (first == std::string::npos || text[first] == '#') {
            continue;
        }

        const auto parsed = parcel::assets::ParseJson(text);
        if (!parsed || !parsed.Value().IsObject()) {
            return fail(error,
                        "input plan line " + std::to_string(lineNumber) + ": invalid JSON object");
        }
        const parcel::assets::JsonValue& object = parsed.Value();
        for (const auto& [field, unused] : object.object_value) {
            (void)unused;
            if (!isKnownField(field)) {
                return fail(error, "input plan line " + std::to_string(lineNumber) +
                                       ": unknown field '" + field + "'");
            }
        }

        InputPlanLine line;
        line.sourceLine = lineNumber;
        const parcel::assets::JsonValue* frame = object.Find("frame");
        if (frame == nullptr || !parseNonNegativeInteger(*frame, line.frame)) {
            return fail(error, "input plan line " + std::to_string(lineNumber) +
                                   ": frame must be a non-negative integer");
        }

        if (const parcel::assets::JsonValue* player = object.Find("player"); player != nullptr) {
            std::uint64_t parsedPlayer = 0;
            if (!parseNonNegativeInteger(*player, parsedPlayer) ||
                parsedPlayer > std::numeric_limits<std::uint32_t>::max()) {
                return fail(error, "input plan line " + std::to_string(lineNumber) +
                                       ": player must be a non-negative integer");
            }
            line.player = static_cast<std::uint32_t>(parsedPlayer);
        }

        const parcel::assets::JsonValue* action = object.Find("action");
        if (action == nullptr || !action->IsString() || action->string_value.empty()) {
            return fail(error, "input plan line " + std::to_string(lineNumber) +
                                   ": action must be a non-empty string");
        }
        line.action = action->string_value;

        const parcel::assets::JsonValue* button = object.Find("button");
        const parcel::assets::JsonValue* value = object.Find("value");
        const parcel::assets::JsonValue* axis = object.Find("axis");
        const int valueCount =
            (button != nullptr ? 1 : 0) + (value != nullptr ? 1 : 0) + (axis != nullptr ? 1 : 0);
        if (valueCount != 1) {
            return fail(error, "input plan line " + std::to_string(lineNumber) +
                                   ": exactly one of button/value/axis is required");
        }

        if (button != nullptr) {
            if (!button->IsBool()) {
                return fail(error, "input plan line " + std::to_string(lineNumber) +
                                       ": button must be a boolean");
            }
            line.hasButton = true;
            line.button = button->bool_value;
        } else if (value != nullptr) {
            if (!value->IsNumber()) {
                return fail(error, "input plan line " + std::to_string(lineNumber) +
                                       ": value must be a number");
            }
            line.hasValue = true;
            line.value = static_cast<float>(value->number_value);
        } else {
            if (!axis->IsArray() || axis->array_value.size() != 2 ||
                !axis->array_value[0].IsNumber() || !axis->array_value[1].IsNumber()) {
                return fail(error, "input plan line " + std::to_string(lineNumber) +
                                       ": axis must be [x, y] numbers");
            }
            line.hasAxis = true;
            line.axisX = static_cast<float>(axis->array_value[0].number_value);
            line.axisY = static_cast<float>(axis->array_value[1].number_value);
        }

        plan.lines.push_back(std::move(line));
        ++plan.lineCount;
    }

    if (!stream.eof()) {
        return fail(error, "failed to read input plan: " + path.string());
    }
    return true;
}

} // namespace hbn::game
