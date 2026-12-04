#include <hbn/editor/editor_command_service.hpp>

#include <hbn/asset/asset.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/timeline_config.hpp>
#include <hbn/scene/video_components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_EDITOR_HAS_VFX)
#include <hbn/scene/vfx_components.hpp>
#endif

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)
#include <parcel/assets/json.hpp>
#endif

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hbn::editor {
#if defined(HBN_EDITOR_HAS_PARCEL_JSON)

namespace {

using JsonValue = parcel::assets::JsonValue;

struct Issue {
    std::string code;
    std::string message;
};

void setIssue(Issue* issue, std::string code, std::string message) {
    if (issue != nullptr) {
        issue->code = std::move(code);
        issue->message = std::move(message);
    }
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

JsonValue makeString(std::string_view text) {
    JsonValue value;
    value.type = parcel::assets::JsonType::String;
    value.string_value = std::string(text);
    return value;
}

JsonValue makeNumber(const double number) {
    JsonValue value;
    value.type = parcel::assets::JsonType::Number;
    value.number_value = number;
    return value;
}

JsonValue makeBool(const bool flag) {
    JsonValue value;
    value.type = parcel::assets::JsonType::Bool;
    value.bool_value = flag;
    return value;
}

void addMember(JsonValue& object, std::string name, JsonValue value) {
    object.object_value.emplace_back(std::move(name), std::move(value));
}

void addElement(JsonValue& array, JsonValue value) {
    array.array_value.push_back(std::move(value));
}

std::string fieldName(const std::string_view prefix, const std::string_view name) {
    if (prefix.empty()) {
        return std::string(name);
    }
    return std::string(prefix) + "." + std::string(name);
}

bool validateFields(const JsonValue& object, const std::initializer_list<std::string_view> allowed,
                    const std::string_view prefix, Issue* issue) {
    if (!object.IsObject()) {
        setIssue(issue, "invalid_argument", "expected an object");
        return false;
    }
    for (const auto& [key, value] : object.object_value) {
        (void)value;
        const bool known = std::any_of(allowed.begin(), allowed.end(),
                                       [&key](const std::string_view name) { return key == name; });
        if (!known) {
            setIssue(issue, "unknown_field", "unknown field: " + fieldName(prefix, key));
            return false;
        }
    }
    return true;
}

bool readString(const JsonValue& object, const std::string_view key, std::string& out,
                const bool required, const std::string_view field, Issue* issue) {
    const JsonValue* value = object.Find(key);
    if (value == nullptr) {
        if (required) {
            setIssue(issue, "invalid_argument", "missing required field: " + std::string(field));
            return false;
        }
        return true;
    }
    if (!value->IsString()) {
        setIssue(issue, "invalid_argument", std::string(field) + " must be a string");
        return false;
    }
    out = value->string_value;
    return true;
}

bool readBool(const JsonValue& object, const std::string_view key, bool& out, const bool required,
              const std::string_view field, Issue* issue) {
    const JsonValue* value = object.Find(key);
    if (value == nullptr) {
        if (required) {
            setIssue(issue, "invalid_argument", "missing required field: " + std::string(field));
            return false;
        }
        return true;
    }
    if (!value->IsBool()) {
        setIssue(issue, "invalid_argument", std::string(field) + " must be a boolean");
        return false;
    }
    out = value->bool_value;
    return true;
}

bool readU32(const JsonValue& object, const std::string_view key, std::uint32_t& out,
             const bool required, const std::string_view field, Issue* issue) {
    const JsonValue* value = object.Find(key);
    if (value == nullptr) {
        if (required) {
            setIssue(issue, "invalid_argument", "missing required field: " + std::string(field));
            return false;
        }
        return true;
    }
    if (!value->IsNumber() || !std::isfinite(value->number_value) ||
        std::floor(value->number_value) != value->number_value || value->number_value < 0.0 ||
        value->number_value > static_cast<double>(std::numeric_limits<std::uint32_t>::max())) {
        setIssue(issue, "invalid_argument",
                 std::string(field) + " must be an unsigned 32-bit integer");
        return false;
    }
    out = static_cast<std::uint32_t>(value->number_value);
    return true;
}

bool parseIdValue(const JsonValue& value, const std::string_view field, hbn::PersistentId& out,
                  Issue* issue) {
    if (value.IsNull()) {
        out = hbn::PersistentId::invalid();
        return true;
    }
    if (value.IsString()) {
        const std::string& text = value.string_value;
        if (text.empty()) {
            setIssue(issue, "invalid_argument", std::string(field) + " must not be empty");
            return false;
        }
        std::uint64_t number = 0;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
        if (error != std::errc{} || end != text.data() + text.size()) {
            setIssue(issue, "invalid_argument", std::string(field) + " must be a uint64 id");
            return false;
        }
        out = hbn::PersistentId(number);
        return true;
    }
    if (value.IsNumber() && std::isfinite(value.number_value) &&
        std::floor(value.number_value) == value.number_value && value.number_value >= 0.0 &&
        value.number_value <= 9007199254740991.0) {
        out = hbn::PersistentId(static_cast<std::uint64_t>(value.number_value));
        return true;
    }
    setIssue(issue, "invalid_argument",
             std::string(field) + " must be a uint64 number or decimal string");
    return false;
}

bool readId(const JsonValue& object, const std::string_view key, hbn::PersistentId& out,
            const bool required, bool& present, const std::string_view field, Issue* issue) {
    const JsonValue* value = object.Find(key);
    if (value == nullptr) {
        present = false;
        if (required) {
            setIssue(issue, "invalid_argument", "missing required field: " + std::string(field));
            return false;
        }
        return true;
    }
    present = true;
    return parseIdValue(*value, field, out, issue);
}

bool readFiniteNumber(const JsonValue& value, const std::string_view field, double& out,
                      Issue* issue) {
    if (!value.IsNumber() || !std::isfinite(value.number_value)) {
        setIssue(issue, "invalid_argument", std::string(field) + " must be a finite number");
        return false;
    }
    out = value.number_value;
    return true;
}

bool readObjectNumber(const JsonValue& object, const std::string_view key,
                      const std::string_view field, double& out, Issue* issue) {
    const JsonValue* value = object.Find(key);
    if (value == nullptr) {
        setIssue(issue, "invalid_argument", "missing required field: " + std::string(field));
        return false;
    }
    return readFiniteNumber(*value, field, out, issue);
}

bool readVec3(const JsonValue& value, const std::string_view field, hbn::Vec3& out, Issue* issue) {
    if (value.IsArray()) {
        if (value.array_value.size() != 3U) {
            setIssue(issue, "invalid_argument", std::string(field) + " must contain 3 numbers");
            return false;
        }
        double numbers[3] = {};
        for (std::size_t index = 0; index < 3U; ++index) {
            if (!readFiniteNumber(value.array_value[index], fieldName(field, std::to_string(index)),
                                  numbers[index], issue)) {
                return false;
            }
        }
        out = hbn::Vec3{static_cast<float>(numbers[0]), static_cast<float>(numbers[1]),
                        static_cast<float>(numbers[2])};
        return true;
    }
    if (value.IsObject()) {
        if (!validateFields(value, {"x", "y", "z"}, field, issue)) {
            return false;
        }
        double x = 0.0;
        double y = 0.0;
        double z = 0.0;
        if (!readObjectNumber(value, "x", fieldName(field, "x"), x, issue) ||
            !readObjectNumber(value, "y", fieldName(field, "y"), y, issue) ||
            !readObjectNumber(value, "z", fieldName(field, "z"), z, issue)) {
            return false;
        }
        out = hbn::Vec3{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)};
        return true;
    }
    setIssue(issue, "invalid_argument", std::string(field) + " must be [x, y, z] or an object");
    return false;
}

bool readQuat(const JsonValue& value, const std::string_view field, hbn::Quat& out, Issue* issue) {
    if (value.IsArray()) {
        if (value.array_value.size() != 4U) {
            setIssue(issue, "invalid_argument", std::string(field) + " must contain 4 numbers");
            return false;
        }
        double numbers[4] = {};
        for (std::size_t index = 0; index < 4U; ++index) {
            if (!readFiniteNumber(value.array_value[index], fieldName(field, std::to_string(index)),
                                  numbers[index], issue)) {
                return false;
            }
        }
        out = hbn::Quat{static_cast<float>(numbers[0]), static_cast<float>(numbers[1]),
                        static_cast<float>(numbers[2]), static_cast<float>(numbers[3])};
        return true;
    }
    if (value.IsObject()) {
        if (!validateFields(value, {"x", "y", "z", "w"}, field, issue)) {
            return false;
        }
        double x = 0.0;
        double y = 0.0;
        double z = 0.0;
        double w = 1.0;
        if (!readObjectNumber(value, "x", fieldName(field, "x"), x, issue) ||
            !readObjectNumber(value, "y", fieldName(field, "y"), y, issue) ||
            !readObjectNumber(value, "z", fieldName(field, "z"), z, issue) ||
            !readObjectNumber(value, "w", fieldName(field, "w"), w, issue)) {
            return false;
        }
        out = hbn::Quat{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z),
                        static_cast<float>(w)};
        return true;
    }
    setIssue(issue, "invalid_argument", std::string(field) + " must be [x, y, z, w] or an object");
    return false;
}

bool readVec2(const JsonValue& value, const std::string_view field, hbn::Vec2& out, Issue* issue) {
    if (value.IsArray()) {
        if (value.array_value.size() != 2U) {
            setIssue(issue, "invalid_argument", std::string(field) + " must contain 2 numbers");
            return false;
        }
        double numbers[2] = {};
        for (std::size_t index = 0; index < 2U; ++index) {
            if (!readFiniteNumber(value.array_value[index], fieldName(field, std::to_string(index)),
                                  numbers[index], issue)) {
                return false;
            }
        }
        out = hbn::Vec2{static_cast<float>(numbers[0]), static_cast<float>(numbers[1])};
        return true;
    }
    if (value.IsObject()) {
        if (!validateFields(value, {"x", "y"}, field, issue)) {
            return false;
        }
        double x = 0.0;
        double y = 0.0;
        if (!readObjectNumber(value, "x", fieldName(field, "x"), x, issue) ||
            !readObjectNumber(value, "y", fieldName(field, "y"), y, issue)) {
            return false;
        }
        out = hbn::Vec2{static_cast<float>(x), static_cast<float>(y)};
        return true;
    }
    setIssue(issue, "invalid_argument", std::string(field) + " must be [x, y] or an object");
    return false;
}

bool readVec4(const JsonValue& value, const std::string_view field, hbn::Vec4& out, Issue* issue) {
    if (value.IsArray()) {
        if (value.array_value.size() != 4U) {
            setIssue(issue, "invalid_argument", std::string(field) + " must contain 4 numbers");
            return false;
        }
        double numbers[4] = {};
        for (std::size_t index = 0; index < 4U; ++index) {
            if (!readFiniteNumber(value.array_value[index], fieldName(field, std::to_string(index)),
                                  numbers[index], issue)) {
                return false;
            }
        }
        out = hbn::Vec4{static_cast<float>(numbers[0]), static_cast<float>(numbers[1]),
                        static_cast<float>(numbers[2]), static_cast<float>(numbers[3])};
        return true;
    }
    if (value.IsObject()) {
        if (!validateFields(value, {"x", "y", "z", "w"}, field, issue)) {
            return false;
        }
        double x = 0.0;
        double y = 0.0;
        double z = 0.0;
        double w = 0.0;
        if (!readObjectNumber(value, "x", fieldName(field, "x"), x, issue) ||
            !readObjectNumber(value, "y", fieldName(field, "y"), y, issue) ||
            !readObjectNumber(value, "z", fieldName(field, "z"), z, issue) ||
            !readObjectNumber(value, "w", fieldName(field, "w"), w, issue)) {
            return false;
        }
        out = hbn::Vec4{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z),
                        static_cast<float>(w)};
        return true;
    }
    setIssue(issue, "invalid_argument", std::string(field) + " must be [x, y, z, w] or an object");
    return false;
}

bool readI32(const JsonValue& object, const std::string_view key, std::int32_t& out,
             const bool required, const std::string_view field, Issue* issue) {
    const JsonValue* value = object.Find(key);
    if (value == nullptr) {
        if (required) {
            setIssue(issue, "invalid_argument", "missing required field: " + std::string(field));
            return false;
        }
        return true;
    }
    if (!value->IsNumber() || !std::isfinite(value->number_value) ||
        std::floor(value->number_value) != value->number_value ||
        value->number_value < static_cast<double>(std::numeric_limits<std::int32_t>::min()) ||
        value->number_value > static_cast<double>(std::numeric_limits<std::int32_t>::max())) {
        setIssue(issue, "invalid_argument",
                 std::string(field) + " must be a signed 32-bit integer");
        return false;
    }
    out = static_cast<std::int32_t>(value->number_value);
    return true;
}

bool readU16(const JsonValue& object, const std::string_view key, std::uint16_t& out,
             const bool required, const std::string_view field, Issue* issue) {
    const JsonValue* value = object.Find(key);
    if (value == nullptr) {
        if (required) {
            setIssue(issue, "invalid_argument", "missing required field: " + std::string(field));
            return false;
        }
        return true;
    }
    if (!value->IsNumber() || !std::isfinite(value->number_value) ||
        std::floor(value->number_value) != value->number_value || value->number_value < 0.0 ||
        value->number_value > static_cast<double>(std::numeric_limits<std::uint16_t>::max())) {
        setIssue(issue, "invalid_argument",
                 std::string(field) + " must be an unsigned 16-bit integer");
        return false;
    }
    out = static_cast<std::uint16_t>(value->number_value);
    return true;
}

bool readFloat(const JsonValue& object, const std::string_view key, float& out,
               const std::string_view field, Issue* issue) {
    const JsonValue* value = object.Find(key);
    if (value == nullptr) {
        return true;
    }
    double number = 0.0;
    if (!readFiniteNumber(*value, field, number, issue)) {
        return false;
    }
    out = static_cast<float>(number);
    return true;
}

int hexDigit(const char value) {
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

bool parseGuidHex(const std::string_view text, hbn::asset::AssetGuid& out) {
    if (text.size() != 32U) {
        return false;
    }
    for (std::size_t index = 0; index < out.bytes.size(); ++index) {
        const int high = hexDigit(text[index * 2U]);
        const int low = hexDigit(text[index * 2U + 1U]);
        if (high < 0 || low < 0) {
            return false;
        }
        out.bytes[index] = static_cast<std::uint8_t>((high << 4) | low);
    }
    return true;
}

bool readAssetGuid(const JsonValue& value, const hbn::asset::AssetService* assets,
                   hbn::asset::AssetGuid& out, const std::string_view field, Issue* issue) {
    if (value.IsNull()) {
        out = {};
        return true;
    }
    if (!value.IsString()) {
        setIssue(issue, "invalid_argument",
                 std::string(field) + " must be an asset address or GUID");
        return false;
    }
    const std::string& text = value.string_value;
    if (text.empty()) {
        out = {};
        return true;
    }
    if (parseGuidHex(text, out)) {
        return true;
    }
    if (assets == nullptr) {
        setIssue(issue, "asset_service_unavailable", "asset service is unavailable");
        return false;
    }
    const auto info = assets->find(text);
    if (!info) {
        setIssue(issue, "asset_not_found", "asset not found: " + text);
        return false;
    }
    out = info->guid;
    return true;
}

bool readAssetGuidArray(const JsonValue& value, const hbn::asset::AssetService* assets,
                        std::vector<hbn::asset::AssetGuid>& out, const std::string_view field,
                        Issue* issue) {
    if (!value.IsArray()) {
        setIssue(issue, "invalid_argument", std::string(field) + " must be an array");
        return false;
    }
    out.clear();
    out.reserve(value.array_value.size());
    for (std::size_t index = 0; index < value.array_value.size(); ++index) {
        hbn::asset::AssetGuid guid;
        if (!readAssetGuid(value.array_value[index], assets, guid,
                           fieldName(field, std::to_string(index)), issue)) {
            return false;
        }
        out.push_back(guid);
    }
    return true;
}

bool readVec2Array(const JsonValue& value, std::vector<hbn::Vec2>& out,
                   const std::string_view field, Issue* issue) {
    if (!value.IsArray()) {
        setIssue(issue, "invalid_argument", std::string(field) + " must be an array");
        return false;
    }
    out.clear();
    out.reserve(value.array_value.size());
    for (std::size_t index = 0; index < value.array_value.size(); ++index) {
        hbn::Vec2 point;
        if (!readVec2(value.array_value[index], fieldName(field, std::to_string(index)), point,
                      issue)) {
            return false;
        }
        out.push_back(point);
    }
    return true;
}

bool readInt32Array(const JsonValue& value, std::vector<std::int32_t>& out,
                    const std::string_view field, Issue* issue) {
    if (!value.IsArray()) {
        setIssue(issue, "invalid_argument", std::string(field) + " must be an array");
        return false;
    }
    out.clear();
    out.reserve(value.array_value.size());
    for (std::size_t index = 0; index < value.array_value.size(); ++index) {
        const JsonValue& item = value.array_value[index];
        if (!item.IsNumber() || !std::isfinite(item.number_value) ||
            std::floor(item.number_value) != item.number_value ||
            item.number_value < static_cast<double>(std::numeric_limits<std::int32_t>::min()) ||
            item.number_value > static_cast<double>(std::numeric_limits<std::int32_t>::max())) {
            setIssue(issue, "invalid_argument",
                     fieldName(field, std::to_string(index)) + " must be an int32");
            return false;
        }
        out.push_back(static_cast<std::int32_t>(item.number_value));
    }
    return true;
}

bool readFloatArray(const JsonValue& value, std::vector<float>& out, const std::string_view field,
                    Issue* issue) {
    if (!value.IsArray()) {
        setIssue(issue, "invalid_argument", std::string(field) + " must be an array");
        return false;
    }
    out.clear();
    out.reserve(value.array_value.size());
    for (std::size_t index = 0; index < value.array_value.size(); ++index) {
        double number = 0.0;
        if (!readFiniteNumber(value.array_value[index], fieldName(field, std::to_string(index)),
                              number, issue)) {
            return false;
        }
        out.push_back(static_cast<float>(number));
    }
    return true;
}

bool readStringArray(const JsonValue& value, std::vector<std::string>& out,
                     const std::string_view field, Issue* issue) {
    if (!value.IsArray()) {
        setIssue(issue, "invalid_argument", std::string(field) + " must be an array");
        return false;
    }
    out.clear();
    out.reserve(value.array_value.size());
    for (std::size_t index = 0; index < value.array_value.size(); ++index) {
        const JsonValue& item = value.array_value[index];
        if (!item.IsString()) {
            setIssue(issue, "invalid_argument",
                     fieldName(field, std::to_string(index)) + " must be a string");
            return false;
        }
        out.push_back(item.string_value);
    }
    return true;
}

bool readIdArray(const JsonValue& value, std::vector<hbn::PersistentId>& out,
                 const std::string_view field, Issue* issue) {
    if (!value.IsArray()) {
        setIssue(issue, "invalid_argument", std::string(field) + " must be an array");
        return false;
    }
    out.clear();
    out.reserve(value.array_value.size());
    for (std::size_t index = 0; index < value.array_value.size(); ++index) {
        hbn::PersistentId id;
        if (!parseIdValue(value.array_value[index], fieldName(field, std::to_string(index)), id,
                          issue)) {
            return false;
        }
        out.push_back(id);
    }
    return true;
}

template <typename Enum, std::size_t N>
bool readEnum(const JsonValue& object, const std::string_view key,
              const std::array<std::pair<std::string_view, Enum>, N>& names, Enum& out,
              const bool required, const std::string_view field, Issue* issue) {
    const JsonValue* value = object.Find(key);
    if (value == nullptr) {
        if (required) {
            setIssue(issue, "invalid_argument", "missing required field: " + std::string(field));
            return false;
        }
        return true;
    }
    if (!value->IsString()) {
        setIssue(issue, "invalid_argument", std::string(field) + " must be a string");
        return false;
    }
    for (const auto& [name, enumValue] : names) {
        if (value->string_value == name) {
            out = enumValue;
            return true;
        }
    }
    setIssue(issue, "invalid_argument",
             "invalid value for " + std::string(field) + ": " + value->string_value);
    return false;
}

template <typename Enum, std::size_t N>
std::string_view enumName(const Enum value,
                          const std::array<std::pair<std::string_view, Enum>, N>& names) {
    for (const auto& [name, enumValue] : names) {
        if (enumValue == value) {
            return name;
        }
    }
    return "unknown";
}

struct TransformInput {
    hbn::Vec3 position{};
    hbn::Quat rotation{};
    hbn::Vec3 scale{1.0f, 1.0f, 1.0f};
    bool hasPosition = false;
    bool hasRotation = false;
    bool hasScale = false;

    bool any() const noexcept { return hasPosition || hasRotation || hasScale; }
};

bool readTransformFields(const JsonValue& object, const std::string_view prefix,
                         TransformInput& out, Issue* issue) {
    if (!validateFields(object, {"position", "rotation", "scale"}, prefix, issue)) {
        return false;
    }
    if (const JsonValue* position = object.Find("position")) {
        if (!readVec3(*position, fieldName(prefix, "position"), out.position, issue)) {
            return false;
        }
        out.hasPosition = true;
    }
    if (const JsonValue* rotation = object.Find("rotation")) {
        if (!readQuat(*rotation, fieldName(prefix, "rotation"), out.rotation, issue)) {
            return false;
        }
        out.hasRotation = true;
    }
    if (const JsonValue* scale = object.Find("scale")) {
        if (!readVec3(*scale, fieldName(prefix, "scale"), out.scale, issue)) {
            return false;
        }
        out.hasScale = true;
    }
    return true;
}

bool readDirectTransformFields(const JsonValue& object, TransformInput& out, Issue* issue) {
    if (const JsonValue* position = object.Find("position")) {
        if (!readVec3(*position, "position", out.position, issue)) {
            return false;
        }
        out.hasPosition = true;
    }
    if (const JsonValue* rotation = object.Find("rotation")) {
        if (!readQuat(*rotation, "rotation", out.rotation, issue)) {
            return false;
        }
        out.hasRotation = true;
    }
    if (const JsonValue* scale = object.Find("scale")) {
        if (!readVec3(*scale, "scale", out.scale, issue)) {
            return false;
        }
        out.hasScale = true;
    }
    return true;
}

void applyTransform(const TransformInput& input, hbn::LocalTransform& transform) {
    if (input.hasPosition) {
        transform.position = input.position;
    }
    if (input.hasRotation) {
        transform.rotation = input.rotation;
    }
    if (input.hasScale) {
        transform.scale = input.scale;
    }
}

JsonValue vec3Json(const hbn::Vec3& value) {
    JsonValue array = makeArray();
    addElement(array, makeNumber(value.x));
    addElement(array, makeNumber(value.y));
    addElement(array, makeNumber(value.z));
    return array;
}

JsonValue vec2Json(const hbn::Vec2& value) {
    JsonValue array = makeArray();
    addElement(array, makeNumber(value.x));
    addElement(array, makeNumber(value.y));
    return array;
}

JsonValue vec4Json(const hbn::Vec4& value) {
    JsonValue array = makeArray();
    addElement(array, makeNumber(value.x));
    addElement(array, makeNumber(value.y));
    addElement(array, makeNumber(value.z));
    addElement(array, makeNumber(value.w));
    return array;
}

JsonValue vec2ArrayJson(const std::vector<hbn::Vec2>& values) {
    JsonValue array = makeArray();
    for (const hbn::Vec2& value : values) {
        addElement(array, vec2Json(value));
    }
    return array;
}

JsonValue assetGuidJson(const hbn::asset::AssetGuid& guid) {
    return makeString(guid.valid() ? guid.toHex() : std::string{});
}

JsonValue assetGuidArrayJson(const std::vector<hbn::asset::AssetGuid>& guids) {
    JsonValue array = makeArray();
    for (const hbn::asset::AssetGuid& guid : guids) {
        addElement(array, assetGuidJson(guid));
    }
    return array;
}

JsonValue int32ArrayJson(const std::vector<std::int32_t>& values) {
    JsonValue array = makeArray();
    for (const std::int32_t value : values) {
        addElement(array, makeNumber(value));
    }
    return array;
}

JsonValue floatArrayJson(const std::vector<float>& values) {
    JsonValue array = makeArray();
    for (const float value : values) {
        addElement(array, makeNumber(value));
    }
    return array;
}

JsonValue stringArrayJson(const std::vector<std::string>& values) {
    JsonValue array = makeArray();
    for (const std::string& value : values) {
        addElement(array, makeString(value));
    }
    return array;
}

JsonValue idArrayJson(const std::vector<hbn::PersistentId>& values) {
    JsonValue array = makeArray();
    for (const hbn::PersistentId& value : values) {
        addElement(array, makeNumber(static_cast<double>(value.value)));
    }
    return array;
}

JsonValue quatJson(const hbn::Quat& value) {
    JsonValue array = makeArray();
    addElement(array, makeNumber(value.x));
    addElement(array, makeNumber(value.y));
    addElement(array, makeNumber(value.z));
    addElement(array, makeNumber(value.w));
    return array;
}

JsonValue transformJson(const hbn::LocalTransform& transform) {
    JsonValue object = makeObject();
    addMember(object, "position", vec3Json(transform.position));
    addMember(object, "rotation", quatJson(transform.rotation));
    addMember(object, "scale", vec3Json(transform.scale));
    return object;
}

bool validateName(const JsonValue& values, const hbn::asset::AssetService* assets, Issue* issue) {
    (void)assets;
    if (!validateFields(values, {"name"}, "Name", issue)) {
        return false;
    }
    std::string name;
    if (!readString(values, "name", name, false, "Name.name", issue)) {
        return false;
    }
    if (values.Find("name") != nullptr && name.empty()) {
        setIssue(issue, "invalid_argument", "Name.name must not be empty");
        return false;
    }
    return true;
}

bool setName(entt::registry& registry, const entt::entity entity, const JsonValue& values,
             const hbn::asset::AssetService* assets, Issue* issue) {
    if (!validateName(values, assets, issue)) {
        return false;
    }
    if (const JsonValue* name = values.Find("name")) {
        registry.get<hbn::Name>(entity).value = name->string_value;
    }
    return true;
}

bool getName(const entt::registry& registry, const entt::entity entity, JsonValue& out,
             Issue* issue) {
    const auto* name = registry.try_get<hbn::Name>(entity);
    if (name == nullptr) {
        setIssue(issue, "not_found", "component not found: Name");
        return false;
    }
    out = makeObject();
    addMember(out, "name", makeString(name->value));
    return true;
}

bool validateLayer(const JsonValue& values, const hbn::asset::AssetService* assets, Issue* issue) {
    (void)assets;
    if (!validateFields(values, {"layer"}, "Layer", issue)) {
        return false;
    }
    std::uint32_t layer = 0;
    return readU32(values, "layer", layer, false, "Layer.layer", issue);
}

bool setLayer(entt::registry& registry, const entt::entity entity, const JsonValue& values,
              const hbn::asset::AssetService* assets, Issue* issue) {
    if (!validateLayer(values, assets, issue)) {
        return false;
    }
    if (const JsonValue* layer = values.Find("layer")) {
        registry.get<hbn::Layer>(entity).value = static_cast<std::uint32_t>(layer->number_value);
    }
    return true;
}

bool getLayer(const entt::registry& registry, const entt::entity entity, JsonValue& out,
              Issue* issue) {
    const auto* layer = registry.try_get<hbn::Layer>(entity);
    if (layer == nullptr) {
        setIssue(issue, "not_found", "component not found: Layer");
        return false;
    }
    out = makeObject();
    addMember(out, "layer", makeNumber(layer->value));
    return true;
}

bool validateDisabled(const JsonValue& values, const hbn::asset::AssetService* assets,
                      Issue* issue) {
    (void)assets;
    if (!validateFields(values, {"disabled"}, "Disabled", issue)) {
        return false;
    }
    bool disabled = false;
    return readBool(values, "disabled", disabled, false, "Disabled.disabled", issue);
}

bool setDisabled(entt::registry& registry, const entt::entity entity, const JsonValue& values,
                 const hbn::asset::AssetService* assets, Issue* issue) {
    if (!validateDisabled(values, assets, issue)) {
        return false;
    }
    if (const JsonValue* disabled = values.Find("disabled")) {
        registry.get<hbn::Disabled>(entity).flags = disabled->bool_value ? 1U : 0U;
    }
    return true;
}

bool getDisabled(const entt::registry& registry, const entt::entity entity, JsonValue& out,
                 Issue* issue) {
    const auto* disabled = registry.try_get<hbn::Disabled>(entity);
    if (disabled == nullptr) {
        setIssue(issue, "not_found", "component not found: Disabled");
        return false;
    }
    out = makeObject();
    addMember(out, "disabled", makeBool(disabled->disabled()));
    return true;
}

bool validateLocalTransform(const JsonValue& values, const hbn::asset::AssetService* assets,
                            Issue* issue) {
    (void)assets;
    TransformInput input;
    return readTransformFields(values, "LocalTransform", input, issue);
}

bool setLocalTransform(entt::registry& registry, const entt::entity entity, const JsonValue& values,
                       const hbn::asset::AssetService* assets, Issue* issue) {
    if (!validateLocalTransform(values, assets, issue)) {
        return false;
    }
    TransformInput input;
    if (!readTransformFields(values, "LocalTransform", input, issue)) {
        return false;
    }
    auto& transform = registry.get_or_emplace<hbn::LocalTransform>(entity);
    applyTransform(input, transform);
    return true;
}

bool getLocalTransform(const entt::registry& registry, const entt::entity entity, JsonValue& out,
                       Issue* issue) {
    const auto* transform = registry.try_get<hbn::LocalTransform>(entity);
    if (transform == nullptr) {
        setIssue(issue, "not_found", "component not found: LocalTransform");
        return false;
    }
    out = transformJson(*transform);
    return true;
}

constexpr std::array<std::pair<std::string_view, hbn::CameraProjection>, 2> kCameraProjectionNames =
    {std::pair{"perspective", hbn::CameraProjection::Perspective},
     std::pair{"orthographic", hbn::CameraProjection::Orthographic}};

constexpr std::array<std::pair<std::string_view, hbn::LightType>, 4> kLightTypeNames = {
    std::pair{"directional", hbn::LightType::Directional},
    std::pair{"point", hbn::LightType::Point}, std::pair{"spot", hbn::LightType::Spot},
    std::pair{"area", hbn::LightType::Area}};

bool validateCamera(const JsonValue& values, const hbn::asset::AssetService* assets, Issue* issue) {
    (void)assets;
    if (!validateFields(values,
                        {"projection", "yfovDegrees", "aspect", "nearClip", "farClip", "xmag",
                         "ymag", "clearColor", "cullingMask", "priority"},
                        "Camera", issue)) {
        return false;
    }
    hbn::CameraProjection projection = hbn::CameraProjection::Perspective;
    float yfovDegrees = 60.0F;
    float aspect = 1.7777778F;
    float nearClip = 0.1F;
    float farClip = 1000.0F;
    float xmag = 1.0F;
    float ymag = 1.0F;
    std::uint32_t cullingMask = 0xffffffffU;
    std::int32_t priority = 0;
    if (!readEnum(values, "projection", kCameraProjectionNames, projection, false,
                  "Camera.projection", issue) ||
        !readFloat(values, "yfovDegrees", yfovDegrees, "Camera.yfovDegrees", issue) ||
        !readFloat(values, "aspect", aspect, "Camera.aspect", issue) ||
        !readFloat(values, "nearClip", nearClip, "Camera.nearClip", issue) ||
        !readFloat(values, "farClip", farClip, "Camera.farClip", issue) ||
        !readFloat(values, "xmag", xmag, "Camera.xmag", issue) ||
        !readFloat(values, "ymag", ymag, "Camera.ymag", issue) ||
        !readU32(values, "cullingMask", cullingMask, false, "Camera.cullingMask", issue) ||
        !readI32(values, "priority", priority, false, "Camera.priority", issue)) {
        return false;
    }
    if (const JsonValue* clearColor = values.Find("clearColor")) {
        hbn::Vec4 color;
        if (!readVec4(*clearColor, "Camera.clearColor", color, issue)) {
            return false;
        }
    }
    if (!std::isfinite(yfovDegrees) || !(yfovDegrees > 0.0F) || yfovDegrees >= 180.0F) {
        setIssue(issue, "invalid_argument", "Camera.yfovDegrees must be between 0 and 180");
        return false;
    }
    if (!std::isfinite(aspect) || !(aspect > 0.0F)) {
        setIssue(issue, "invalid_argument", "Camera.aspect must be positive");
        return false;
    }
    if (!std::isfinite(nearClip) || !(nearClip > 0.0F) || !std::isfinite(farClip) ||
        !(farClip > nearClip)) {
        setIssue(issue, "invalid_argument", "Camera clip planes are invalid");
        return false;
    }
    if (!std::isfinite(xmag) || !(xmag > 0.0F) || !std::isfinite(ymag) || !(ymag > 0.0F)) {
        setIssue(issue, "invalid_argument", "Camera xmag/ymag must be positive");
        return false;
    }
    return true;
}

bool setCamera(entt::registry& registry, const entt::entity entity, const JsonValue& values,
               const hbn::asset::AssetService* assets, Issue* issue) {
    if (!validateCamera(values, assets, issue)) {
        return false;
    }
    hbn::Camera& camera = registry.get_or_emplace<hbn::Camera>(entity);
    if (values.Find("projection") != nullptr) {
        static_cast<void>(readEnum(values, "projection", kCameraProjectionNames, camera.projection,
                                   true, "Camera.projection", issue));
    }
    if (values.Find("yfovDegrees") != nullptr) {
        float degrees = 60.0F;
        static_cast<void>(readFloat(values, "yfovDegrees", degrees, "Camera.yfovDegrees", issue));
        camera.yfov = degrees * 0.017453292519943295F;
    }
    static_cast<void>(readFloat(values, "aspect", camera.aspect, "Camera.aspect", issue));
    static_cast<void>(readFloat(values, "nearClip", camera.nearClip, "Camera.nearClip", issue));
    static_cast<void>(readFloat(values, "farClip", camera.farClip, "Camera.farClip", issue));
    static_cast<void>(readFloat(values, "xmag", camera.xmag, "Camera.xmag", issue));
    static_cast<void>(readFloat(values, "ymag", camera.ymag, "Camera.ymag", issue));
    static_cast<void>(
        readU32(values, "cullingMask", camera.cullingMask, false, "Camera.cullingMask", issue));
    static_cast<void>(
        readI32(values, "priority", camera.priority, false, "Camera.priority", issue));
    if (const JsonValue* clearColor = values.Find("clearColor")) {
        static_cast<void>(readVec4(*clearColor, "Camera.clearColor", camera.clearColor, issue));
    }
    return true;
}

bool getCamera(const entt::registry& registry, const entt::entity entity, JsonValue& out,
               Issue* issue) {
    const auto* camera = registry.try_get<hbn::Camera>(entity);
    if (camera == nullptr) {
        setIssue(issue, "not_found", "component not found: Camera");
        return false;
    }
    out = makeObject();
    addMember(out, "projection", makeString(enumName(camera->projection, kCameraProjectionNames)));
    addMember(out, "yfovDegrees", makeNumber(camera->yfov / 0.017453292519943295));
    addMember(out, "aspect", makeNumber(camera->aspect));
    addMember(out, "nearClip", makeNumber(camera->nearClip));
    addMember(out, "farClip", makeNumber(camera->farClip));
    addMember(out, "xmag", makeNumber(camera->xmag));
    addMember(out, "ymag", makeNumber(camera->ymag));
    addMember(out, "clearColor", vec4Json(camera->clearColor));
    addMember(out, "cullingMask", makeNumber(camera->cullingMask));
    addMember(out, "priority", makeNumber(camera->priority));
    return true;
}

bool validateLight(const JsonValue& values, const hbn::asset::AssetService* assets, Issue* issue) {
    (void)assets;
    if (!validateFields(values,
                        {"type", "color", "intensity", "range", "innerConeDegrees",
                         "outerConeDegrees", "castShadows", "lightLayerMask"},
                        "Light", issue)) {
        return false;
    }
    hbn::Light light;
    float innerConeDegrees = 0.0F;
    float outerConeDegrees = 45.0F;
    if (!readEnum(values, "type", kLightTypeNames, light.type, false, "Light.type", issue) ||
        !readFloat(values, "intensity", light.intensity, "Light.intensity", issue) ||
        !readFloat(values, "range", light.range, "Light.range", issue) ||
        !readFloat(values, "innerConeDegrees", innerConeDegrees, "Light.innerConeDegrees", issue) ||
        !readFloat(values, "outerConeDegrees", outerConeDegrees, "Light.outerConeDegrees", issue) ||
        !readBool(values, "castShadows", light.castShadows, false, "Light.castShadows", issue) ||
        !readU16(values, "lightLayerMask", light.lightLayerMask, false, "Light.lightLayerMask",
                 issue)) {
        return false;
    }
    if (const JsonValue* color = values.Find("color")) {
        if (!readVec3(*color, "Light.color", light.color, issue)) {
            return false;
        }
    }
    if (!std::isfinite(light.intensity) || light.intensity < 0.0F || !std::isfinite(light.range) ||
        !(light.range > 0.0F)) {
        setIssue(issue, "invalid_argument", "Light intensity/range is invalid");
        return false;
    }
    if (!std::isfinite(innerConeDegrees) || !std::isfinite(outerConeDegrees) ||
        innerConeDegrees < 0.0F || outerConeDegrees < 0.0F || outerConeDegrees > 180.0F ||
        innerConeDegrees > outerConeDegrees) {
        setIssue(issue, "invalid_argument", "Light cone angles are invalid");
        return false;
    }
    return true;
}

bool setLight(entt::registry& registry, const entt::entity entity, const JsonValue& values,
              const hbn::asset::AssetService* assets, Issue* issue) {
    if (!validateLight(values, assets, issue)) {
        return false;
    }
    hbn::Light& light = registry.get_or_emplace<hbn::Light>(entity);
    static_cast<void>(
        readEnum(values, "type", kLightTypeNames, light.type, false, "Light.type", issue));
    if (const JsonValue* color = values.Find("color")) {
        static_cast<void>(readVec3(*color, "Light.color", light.color, issue));
    }
    static_cast<void>(readFloat(values, "intensity", light.intensity, "Light.intensity", issue));
    static_cast<void>(readFloat(values, "range", light.range, "Light.range", issue));
    float inner = light.innerConeAngle / 0.017453292519943295F;
    float outer = light.outerConeAngle / 0.017453292519943295F;
    static_cast<void>(
        readFloat(values, "innerConeDegrees", inner, "Light.innerConeDegrees", issue));
    static_cast<void>(
        readFloat(values, "outerConeDegrees", outer, "Light.outerConeDegrees", issue));
    if (values.Find("innerConeDegrees") != nullptr || values.Find("outerConeDegrees") != nullptr) {
        light.innerConeAngle = inner * 0.017453292519943295F;
        light.outerConeAngle = outer * 0.017453292519943295F;
    }
    static_cast<void>(
        readBool(values, "castShadows", light.castShadows, false, "Light.castShadows", issue));
    static_cast<void>(readU16(values, "lightLayerMask", light.lightLayerMask, false,
                              "Light.lightLayerMask", issue));
    return true;
}

bool getLight(const entt::registry& registry, const entt::entity entity, JsonValue& out,
              Issue* issue) {
    const auto* light = registry.try_get<hbn::Light>(entity);
    if (light == nullptr) {
        setIssue(issue, "not_found", "component not found: Light");
        return false;
    }
    out = makeObject();
    addMember(out, "type", makeString(enumName(light->type, kLightTypeNames)));
    addMember(out, "color", vec3Json(light->color));
    addMember(out, "intensity", makeNumber(light->intensity));
    addMember(out, "range", makeNumber(light->range));
    addMember(out, "innerConeDegrees", makeNumber(light->innerConeAngle / 0.017453292519943295));
    addMember(out, "outerConeDegrees", makeNumber(light->outerConeAngle / 0.017453292519943295));
    addMember(out, "castShadows", makeBool(light->castShadows));
    addMember(out, "lightLayerMask", makeNumber(light->lightLayerMask));
    return true;
}

constexpr std::array<std::pair<std::string_view, hbn::SpriteDrawMode>, 3> kSpriteDrawModeNames = {
    std::pair{"simple", hbn::SpriteDrawMode::Simple},
    std::pair{"sliced", hbn::SpriteDrawMode::Sliced},
    std::pair{"tiled", hbn::SpriteDrawMode::Tiled}};

constexpr std::array<std::pair<std::string_view, hbn::SpriteTileMode>, 2> kSpriteTileModeNames = {
    std::pair{"continuous", hbn::SpriteTileMode::Continuous},
    std::pair{"adaptive", hbn::SpriteTileMode::Adaptive}};

constexpr std::array<std::pair<std::string_view, hbn::SpriteSortPoint>, 2> kSpriteSortPointNames = {
    std::pair{"center", hbn::SpriteSortPoint::Center},
    std::pair{"pivot", hbn::SpriteSortPoint::Pivot}};

constexpr std::array<std::pair<std::string_view, hbn::PlanarLightShape>, 4> kPlanarLightShapeNames =
    {std::pair{"freeform", hbn::PlanarLightShape::Freeform},
     std::pair{"sprite", hbn::PlanarLightShape::Sprite},
     std::pair{"point", hbn::PlanarLightShape::Point},
     std::pair{"global", hbn::PlanarLightShape::Global}};

constexpr std::array<std::pair<std::string_view, hbn::PlanarLightBlendMode>, 3>
    kPlanarLightBlendModeNames = {std::pair{"additive", hbn::PlanarLightBlendMode::Additive},
                                  std::pair{"multiply", hbn::PlanarLightBlendMode::Multiply},
                                  std::pair{"subtractive", hbn::PlanarLightBlendMode::Subtractive}};

constexpr std::array<std::pair<std::string_view, hbn::PlanarLightMaskChannel>, 9>
    kPlanarLightMaskChannelNames = {std::pair{"none", hbn::PlanarLightMaskChannel::None},
                                    std::pair{"r", hbn::PlanarLightMaskChannel::R},
                                    std::pair{"g", hbn::PlanarLightMaskChannel::G},
                                    std::pair{"b", hbn::PlanarLightMaskChannel::B},
                                    std::pair{"a", hbn::PlanarLightMaskChannel::A},
                                    std::pair{"oneMinusR", hbn::PlanarLightMaskChannel::OneMinusR},
                                    std::pair{"oneMinusG", hbn::PlanarLightMaskChannel::OneMinusG},
                                    std::pair{"oneMinusB", hbn::PlanarLightMaskChannel::OneMinusB},
                                    std::pair{"oneMinusA", hbn::PlanarLightMaskChannel::OneMinusA}};

constexpr std::array<std::pair<std::string_view, hbn::PlanarLightOverlapOperation>, 2>
    kPlanarLightOverlapOperationNames = {
        std::pair{"additive", hbn::PlanarLightOverlapOperation::Additive},
        std::pair{"alphaBlend", hbn::PlanarLightOverlapOperation::AlphaBlend}};

constexpr std::array<std::pair<std::string_view, hbn::MotionType>, 3> kMotionTypeNames = {
    std::pair{"static", hbn::MotionType::Static},
    std::pair{"kinematic", hbn::MotionType::Kinematic},
    std::pair{"dynamic", hbn::MotionType::Dynamic}};

constexpr std::array<std::pair<std::string_view, hbn::RigidBodyInterpolation>, 3>
    kRigidBodyInterpolationNames = {
        std::pair{"none", hbn::RigidBodyInterpolation::None},
        std::pair{"interpolate", hbn::RigidBodyInterpolation::Interpolate},
        std::pair{"extrapolate", hbn::RigidBodyInterpolation::Extrapolate}};

constexpr std::array<std::pair<std::string_view, hbn::ColliderShape>, 5> kColliderShapeNames = {
    std::pair{"box", hbn::ColliderShape::Box}, std::pair{"sphere", hbn::ColliderShape::Sphere},
    std::pair{"capsule", hbn::ColliderShape::Capsule}, std::pair{"mesh", hbn::ColliderShape::Mesh},
    std::pair{"convexHull", hbn::ColliderShape::ConvexHull}};

constexpr std::array<std::pair<std::string_view, hbn::AudioBus>, 4> kAudioBusNames = {
    std::pair{"master", hbn::AudioBus::Master}, std::pair{"music", hbn::AudioBus::Music},
    std::pair{"sfx", hbn::AudioBus::Sfx}, std::pair{"voice", hbn::AudioBus::Voice}};

constexpr std::array<std::pair<std::string_view, hbn::AudioRolloffMode>, 2> kAudioRolloffModeNames =
    {std::pair{"logarithmic", hbn::AudioRolloffMode::Logarithmic},
     std::pair{"linear", hbn::AudioRolloffMode::Linear}};

constexpr std::array<std::pair<std::string_view, hbn::AudioReverbPreset>, 6>
    kAudioReverbPresetNames = {std::pair{"off", hbn::AudioReverbPreset::Off},
                               std::pair{"generic", hbn::AudioReverbPreset::Generic},
                               std::pair{"room", hbn::AudioReverbPreset::Room},
                               std::pair{"hall", hbn::AudioReverbPreset::Hall},
                               std::pair{"cave", hbn::AudioReverbPreset::Cave},
                               std::pair{"outdoor", hbn::AudioReverbPreset::Outdoor}};

constexpr std::array<std::pair<std::string_view, hbn::AnimationFadeMode>, 6>
    kAnimationFadeModeNames = {
        std::pair{"fixedSpeed", hbn::AnimationFadeMode::FixedSpeed},
        std::pair{"fixedDuration", hbn::AnimationFadeMode::FixedDuration},
        std::pair{"fromStart", hbn::AnimationFadeMode::FromStart},
        std::pair{"normalizedSpeed", hbn::AnimationFadeMode::NormalizedSpeed},
        std::pair{"normalizedDuration", hbn::AnimationFadeMode::NormalizedDuration},
        std::pair{"normalizedFromStart", hbn::AnimationFadeMode::NormalizedFromStart}};

constexpr std::array<std::pair<std::string_view, hbn::AnimationSequenceMode>, 3>
    kAnimationSequenceModeNames = {std::pair{"single", hbn::AnimationSequenceMode::Single},
                                   std::pair{"once", hbn::AnimationSequenceMode::Once},
                                   std::pair{"loop", hbn::AnimationSequenceMode::Loop}};

constexpr std::array<std::pair<std::string_view, hbn::AnimationBlendMode>, 3>
    kAnimationBlendModeNames = {std::pair{"linear1D", hbn::AnimationBlendMode::Linear1D},
                                std::pair{"directional2D", hbn::AnimationBlendMode::Directional2D},
                                std::pair{"cartesian2D", hbn::AnimationBlendMode::Cartesian2D}};

constexpr std::array<std::pair<std::string_view, hbn::AnimationIKSpace>, 2> kAnimationIKSpaceNames =
    {std::pair{"entity", hbn::AnimationIKSpace::Entity},
     std::pair{"world", hbn::AnimationIKSpace::World}};

constexpr std::array<std::pair<std::string_view, hbn::AnimationBoneRole>, 19>
    kAnimationBoneRoleNames = {std::pair{"hips", hbn::AnimationBoneRole::Hips},
                               std::pair{"spine", hbn::AnimationBoneRole::Spine},
                               std::pair{"chest", hbn::AnimationBoneRole::Chest},
                               std::pair{"neck", hbn::AnimationBoneRole::Neck},
                               std::pair{"head", hbn::AnimationBoneRole::Head},
                               std::pair{"leftUpperArm", hbn::AnimationBoneRole::LeftUpperArm},
                               std::pair{"leftLowerArm", hbn::AnimationBoneRole::LeftLowerArm},
                               std::pair{"leftHand", hbn::AnimationBoneRole::LeftHand},
                               std::pair{"rightUpperArm", hbn::AnimationBoneRole::RightUpperArm},
                               std::pair{"rightLowerArm", hbn::AnimationBoneRole::RightLowerArm},
                               std::pair{"rightHand", hbn::AnimationBoneRole::RightHand},
                               std::pair{"leftUpperLeg", hbn::AnimationBoneRole::LeftUpperLeg},
                               std::pair{"leftLowerLeg", hbn::AnimationBoneRole::LeftLowerLeg},
                               std::pair{"leftFoot", hbn::AnimationBoneRole::LeftFoot},
                               std::pair{"rightUpperLeg", hbn::AnimationBoneRole::RightUpperLeg},
                               std::pair{"rightLowerLeg", hbn::AnimationBoneRole::RightLowerLeg},
                               std::pair{"rightFoot", hbn::AnimationBoneRole::RightFoot},
                               std::pair{"leftEye", hbn::AnimationBoneRole::LeftEye},
                               std::pair{"rightEye", hbn::AnimationBoneRole::RightEye}};

constexpr std::array<std::pair<std::string_view, hbn::NavAgentAvoidance>, 3>
    kNavAgentAvoidanceNames = {std::pair{"none", hbn::NavAgentAvoidance::None},
                               std::pair{"steering", hbn::NavAgentAvoidance::Steering},
                               std::pair{"crowd", hbn::NavAgentAvoidance::Crowd}};

constexpr std::array<std::pair<std::string_view, hbn::NavMeshVolumeSource>, 3>
    kNavMeshVolumeSourceNames = {std::pair{"render", hbn::NavMeshVolumeSource::Render},
                                 std::pair{"collision", hbn::NavMeshVolumeSource::Collision},
                                 std::pair{"both", hbn::NavMeshVolumeSource::Both}};

constexpr std::array<std::pair<std::string_view, hbn::BlackboardValueType>, 5>
    kBlackboardValueTypeNames = {std::pair{"bool", hbn::BlackboardValueType::Bool},
                                 std::pair{"int", hbn::BlackboardValueType::Int},
                                 std::pair{"float", hbn::BlackboardValueType::Float},
                                 std::pair{"string", hbn::BlackboardValueType::String},
                                 std::pair{"vec3", hbn::BlackboardValueType::Vec3}};

constexpr std::array<std::pair<std::string_view, hbn::VideoRenderMode>, 2> kVideoRenderModeNames = {
    std::pair{"fullscreen", hbn::VideoRenderMode::Fullscreen},
    std::pair{"surface", hbn::VideoRenderMode::Surface}};

constexpr std::array<std::pair<std::string_view, hbn::VideoAspectMode>, 3> kVideoAspectModeNames = {
    std::pair{"fit", hbn::VideoAspectMode::Fit}, std::pair{"cover", hbn::VideoAspectMode::Cover},
    std::pair{"stretch", hbn::VideoAspectMode::Stretch}};

bool validateMeshRenderer(const JsonValue& values, const hbn::asset::AssetService* assets,
                          Issue* issue) {
    if (!validateFields(values,
                        {"mesh", "materials", "submeshMaterials", "castShadows", "receiveShadows",
                         "sortingLayer", "sortingOrder", "lightLayerMask"},
                        "MeshRenderer", issue)) {
        return false;
    }
    if (const JsonValue* mesh = values.Find("mesh")) {
        hbn::asset::AssetGuid guid;
        if (!readAssetGuid(*mesh, assets, guid, "MeshRenderer.mesh", issue)) {
            return false;
        }
    }
    if (const JsonValue* materials = values.Find("materials")) {
        std::vector<hbn::asset::AssetGuid> guids;
        if (!readAssetGuidArray(*materials, assets, guids, "MeshRenderer.materials", issue)) {
            return false;
        }
    }
    if (const JsonValue* submeshes = values.Find("submeshMaterials")) {
        std::vector<std::int32_t> indexes;
        if (!readInt32Array(*submeshes, indexes, "MeshRenderer.submeshMaterials", issue)) {
            return false;
        }
    }
    bool flag = false;
    std::int32_t number = 0;
    std::uint16_t mask = 0;
    return readBool(values, "castShadows", flag, false, "MeshRenderer.castShadows", issue) &&
           readBool(values, "receiveShadows", flag, false, "MeshRenderer.receiveShadows", issue) &&
           readI32(values, "sortingLayer", number, false, "MeshRenderer.sortingLayer", issue) &&
           readI32(values, "sortingOrder", number, false, "MeshRenderer.sortingOrder", issue) &&
           readU16(values, "lightLayerMask", mask, false, "MeshRenderer.lightLayerMask", issue);
}

bool setMeshRenderer(entt::registry& registry, const entt::entity entity, const JsonValue& values,
                     const hbn::asset::AssetService* assets, Issue* issue) {
    if (!validateMeshRenderer(values, assets, issue)) {
        return false;
    }
    hbn::MeshRenderer& renderer = registry.get_or_emplace<hbn::MeshRenderer>(entity);
    if (const JsonValue* mesh = values.Find("mesh")) {
        static_cast<void>(readAssetGuid(*mesh, assets, renderer.mesh, "MeshRenderer.mesh", issue));
    }
    if (const JsonValue* materials = values.Find("materials")) {
        static_cast<void>(readAssetGuidArray(*materials, assets, renderer.materials,
                                             "MeshRenderer.materials", issue));
    }
    if (const JsonValue* submeshes = values.Find("submeshMaterials")) {
        static_cast<void>(readInt32Array(*submeshes, renderer.submeshMaterials,
                                         "MeshRenderer.submeshMaterials", issue));
    }
    static_cast<void>(readBool(values, "castShadows", renderer.castShadows, false,
                               "MeshRenderer.castShadows", issue));
    static_cast<void>(readBool(values, "receiveShadows", renderer.receiveShadows, false,
                               "MeshRenderer.receiveShadows", issue));
    static_cast<void>(readI32(values, "sortingLayer", renderer.sortingLayer, false,
                              "MeshRenderer.sortingLayer", issue));
    static_cast<void>(readI32(values, "sortingOrder", renderer.sortingOrder, false,
                              "MeshRenderer.sortingOrder", issue));
    static_cast<void>(readU16(values, "lightLayerMask", renderer.lightLayerMask, false,
                              "MeshRenderer.lightLayerMask", issue));
    return true;
}

bool getMeshRenderer(const entt::registry& registry, const entt::entity entity, JsonValue& out,
                     Issue* issue) {
    const auto* renderer = registry.try_get<hbn::MeshRenderer>(entity);
    if (renderer == nullptr) {
        setIssue(issue, "not_found", "component not found: MeshRenderer");
        return false;
    }
    out = makeObject();
    addMember(out, "mesh", assetGuidJson(renderer->mesh));
    addMember(out, "materials", assetGuidArrayJson(renderer->materials));
    addMember(out, "submeshMaterials", int32ArrayJson(renderer->submeshMaterials));
    addMember(out, "castShadows", makeBool(renderer->castShadows));
    addMember(out, "receiveShadows", makeBool(renderer->receiveShadows));
    addMember(out, "sortingLayer", makeNumber(renderer->sortingLayer));
    addMember(out, "sortingOrder", makeNumber(renderer->sortingOrder));
    addMember(out, "lightLayerMask", makeNumber(renderer->lightLayerMask));
    return true;
}

bool validateSpriteRenderer(const JsonValue& values, const hbn::asset::AssetService* assets,
                            Issue* issue) {
    if (!validateFields(values,
                        {"sprite", "color", "flipX", "flipY", "alphaClip", "alphaCutoff",
                         "sortingLayer", "sortingOrder", "size", "drawMode", "tileMode",
                         "sortPoint"},
                        "SpriteRenderer", issue)) {
        return false;
    }
    if (const JsonValue* sprite = values.Find("sprite")) {
        hbn::asset::AssetGuid guid;
        if (!readAssetGuid(*sprite, assets, guid, "SpriteRenderer.sprite", issue)) {
            return false;
        }
    }
    if (const JsonValue* color = values.Find("color")) {
        hbn::Vec4 parsed;
        if (!readVec4(*color, "SpriteRenderer.color", parsed, issue)) {
            return false;
        }
    }
    if (const JsonValue* size = values.Find("size")) {
        hbn::Vec2 parsed;
        if (!readVec2(*size, "SpriteRenderer.size", parsed, issue)) {
            return false;
        }
    }
    bool flag = false;
    float alphaCutoff = 0.5F;
    std::int32_t number = 0;
    hbn::SpriteDrawMode drawMode = hbn::SpriteDrawMode::Simple;
    hbn::SpriteTileMode tileMode = hbn::SpriteTileMode::Continuous;
    hbn::SpriteSortPoint sortPoint = hbn::SpriteSortPoint::Center;
    if (!readBool(values, "flipX", flag, false, "SpriteRenderer.flipX", issue) ||
        !readBool(values, "flipY", flag, false, "SpriteRenderer.flipY", issue) ||
        !readBool(values, "alphaClip", flag, false, "SpriteRenderer.alphaClip", issue) ||
        !readFloat(values, "alphaCutoff", alphaCutoff, "SpriteRenderer.alphaCutoff", issue) ||
        !readI32(values, "sortingLayer", number, false, "SpriteRenderer.sortingLayer", issue) ||
        !readI32(values, "sortingOrder", number, false, "SpriteRenderer.sortingOrder", issue) ||
        !readEnum(values, "drawMode", kSpriteDrawModeNames, drawMode, false,
                  "SpriteRenderer.drawMode", issue) ||
        !readEnum(values, "tileMode", kSpriteTileModeNames, tileMode, false,
                  "SpriteRenderer.tileMode", issue) ||
        !readEnum(values, "sortPoint", kSpriteSortPointNames, sortPoint, false,
                  "SpriteRenderer.sortPoint", issue)) {
        return false;
    }
    if (!std::isfinite(alphaCutoff) || alphaCutoff < 0.0F || alphaCutoff > 1.0F) {
        setIssue(issue, "invalid_argument", "SpriteRenderer.alphaCutoff must be in [0, 1]");
        return false;
    }
    return true;
}

bool setSpriteRenderer(entt::registry& registry, const entt::entity entity, const JsonValue& values,
                       const hbn::asset::AssetService* assets, Issue* issue) {
    if (!validateSpriteRenderer(values, assets, issue)) {
        return false;
    }
    hbn::SpriteRenderer& renderer = registry.get_or_emplace<hbn::SpriteRenderer>(entity);
    if (const JsonValue* sprite = values.Find("sprite")) {
        static_cast<void>(
            readAssetGuid(*sprite, assets, renderer.sprite, "SpriteRenderer.sprite", issue));
    }
    if (const JsonValue* color = values.Find("color")) {
        static_cast<void>(readVec4(*color, "SpriteRenderer.color", renderer.color, issue));
    }
    static_cast<void>(
        readBool(values, "flipX", renderer.flipX, false, "SpriteRenderer.flipX", issue));
    static_cast<void>(
        readBool(values, "flipY", renderer.flipY, false, "SpriteRenderer.flipY", issue));
    static_cast<void>(readBool(values, "alphaClip", renderer.alphaClip, false,
                               "SpriteRenderer.alphaClip", issue));
    static_cast<void>(readFloat(values, "alphaCutoff", renderer.alphaCutoff,
                                "SpriteRenderer.alphaCutoff", issue));
    static_cast<void>(readI32(values, "sortingLayer", renderer.sortingLayer, false,
                              "SpriteRenderer.sortingLayer", issue));
    static_cast<void>(readI32(values, "sortingOrder", renderer.sortingOrder, false,
                              "SpriteRenderer.sortingOrder", issue));
    if (const JsonValue* size = values.Find("size")) {
        static_cast<void>(readVec2(*size, "SpriteRenderer.size", renderer.size, issue));
    }
    static_cast<void>(readEnum(values, "drawMode", kSpriteDrawModeNames, renderer.drawMode, false,
                               "SpriteRenderer.drawMode", issue));
    static_cast<void>(readEnum(values, "tileMode", kSpriteTileModeNames, renderer.tileMode, false,
                               "SpriteRenderer.tileMode", issue));
    static_cast<void>(readEnum(values, "sortPoint", kSpriteSortPointNames, renderer.sortPoint,
                               false, "SpriteRenderer.sortPoint", issue));
    return true;
}

bool getSpriteRenderer(const entt::registry& registry, const entt::entity entity, JsonValue& out,
                       Issue* issue) {
    const auto* renderer = registry.try_get<hbn::SpriteRenderer>(entity);
    if (renderer == nullptr) {
        setIssue(issue, "not_found", "component not found: SpriteRenderer");
        return false;
    }
    out = makeObject();
    addMember(out, "sprite", assetGuidJson(renderer->sprite));
    addMember(out, "color", vec4Json(renderer->color));
    addMember(out, "flipX", makeBool(renderer->flipX));
    addMember(out, "flipY", makeBool(renderer->flipY));
    addMember(out, "alphaClip", makeBool(renderer->alphaClip));
    addMember(out, "alphaCutoff", makeNumber(renderer->alphaCutoff));
    addMember(out, "sortingLayer", makeNumber(renderer->sortingLayer));
    addMember(out, "sortingOrder", makeNumber(renderer->sortingOrder));
    addMember(out, "size", vec2Json(renderer->size));
    addMember(out, "drawMode", makeString(enumName(renderer->drawMode, kSpriteDrawModeNames)));
    addMember(out, "tileMode", makeString(enumName(renderer->tileMode, kSpriteTileModeNames)));
    addMember(out, "sortPoint", makeString(enumName(renderer->sortPoint, kSpriteSortPointNames)));
    return true;
}

JsonValue planarLightStyleJson(const hbn::PlanarLightStyle& style) {
    JsonValue out = makeObject();
    addMember(out, "enabled", makeBool(style.enabled));
    addMember(out, "blendMode", makeString(enumName(style.blendMode, kPlanarLightBlendModeNames)));
    addMember(out, "maskChannel",
              makeString(enumName(style.maskChannel, kPlanarLightMaskChannelNames)));
    return out;
}

JsonValue
planarLightStylesJson(const std::array<hbn::PlanarLightStyle, hbn::kMaxPlanarLightStyles>& styles) {
    JsonValue array = makeArray();
    for (const hbn::PlanarLightStyle& style : styles) {
        addElement(array, planarLightStyleJson(style));
    }
    return array;
}

bool readPlanarLightStyle(const JsonValue& value, hbn::PlanarLightStyle& out,
                          const std::string_view field, Issue* issue) {
    if (!validateFields(value, {"enabled", "blendMode", "maskChannel"}, field, issue)) {
        return false;
    }
    return readBool(value, "enabled", out.enabled, false, fieldName(field, "enabled"), issue) &&
           readEnum(value, "blendMode", kPlanarLightBlendModeNames, out.blendMode, false,
                    fieldName(field, "blendMode"), issue) &&
           readEnum(value, "maskChannel", kPlanarLightMaskChannelNames, out.maskChannel, false,
                    fieldName(field, "maskChannel"), issue);
}

bool readPlanarLightStyles(const JsonValue& value,
                           std::array<hbn::PlanarLightStyle, hbn::kMaxPlanarLightStyles>& out,
                           const std::string_view field, Issue* issue) {
    if (!value.IsArray()) {
        setIssue(issue, "invalid_argument", std::string(field) + " must be an array");
        return false;
    }
    if (value.array_value.size() > out.size()) {
        setIssue(issue, "invalid_argument", std::string(field) + " has too many entries");
        return false;
    }
    for (std::size_t index = 0; index < value.array_value.size(); ++index) {
        if (!readPlanarLightStyle(value.array_value[index], out[index],
                                  fieldName(field, std::to_string(index)), issue)) {
            return false;
        }
    }
    return true;
}

bool validatePlanarLight(const JsonValue& values, const hbn::asset::AssetService* assets,
                         Issue* issue) {
    if (!validateFields(values,
                        {"shape",
                         "color",
                         "intensity",
                         "falloffIntensity",
                         "falloffDistance",
                         "pointInnerRadius",
                         "pointOuterRadius",
                         "pointInnerAngle",
                         "pointOuterAngle",
                         "shapePath",
                         "cookie",
                         "blendStyle",
                         "lightOrder",
                         "overlapOperation",
                         "useNormalMap",
                         "normalMapDistance",
                         "shadowsEnabled",
                         "shadowIntensity",
                         "shadowSoftness",
                         "shadowSoftnessFalloff",
                         "volumetricEnabled",
                         "volumeIntensity",
                         "volumetricShadows",
                         "shadowVolumeIntensity",
                         "targetSortingLayers",
                         "lightLayerMask",
                         "enabled"},
                        "PlanarLight", issue)) {
        return false;
    }
    hbn::PlanarLight light;
    if (!readEnum(values, "shape", kPlanarLightShapeNames, light.shape, false, "PlanarLight.shape",
                  issue) ||
        !readEnum(values, "overlapOperation", kPlanarLightOverlapOperationNames,
                  light.overlapOperation, false, "PlanarLight.overlapOperation", issue) ||
        !readFloat(values, "intensity", light.intensity, "PlanarLight.intensity", issue) ||
        !readFloat(values, "falloffIntensity", light.falloffIntensity,
                   "PlanarLight.falloffIntensity", issue) ||
        !readFloat(values, "falloffDistance", light.falloffDistance, "PlanarLight.falloffDistance",
                   issue) ||
        !readFloat(values, "pointInnerRadius", light.pointInnerRadius,
                   "PlanarLight.pointInnerRadius", issue) ||
        !readFloat(values, "pointOuterRadius", light.pointOuterRadius,
                   "PlanarLight.pointOuterRadius", issue) ||
        !readFloat(values, "pointInnerAngle", light.pointInnerAngle, "PlanarLight.pointInnerAngle",
                   issue) ||
        !readFloat(values, "pointOuterAngle", light.pointOuterAngle, "PlanarLight.pointOuterAngle",
                   issue) ||
        !readI32(values, "blendStyle", light.blendStyle, false, "PlanarLight.blendStyle", issue) ||
        !readI32(values, "lightOrder", light.lightOrder, false, "PlanarLight.lightOrder", issue) ||
        !readBool(values, "useNormalMap", light.useNormalMap, false, "PlanarLight.useNormalMap",
                  issue) ||
        !readFloat(values, "normalMapDistance", light.normalMapDistance,
                   "PlanarLight.normalMapDistance", issue) ||
        !readBool(values, "shadowsEnabled", light.shadowsEnabled, false,
                  "PlanarLight.shadowsEnabled", issue) ||
        !readFloat(values, "shadowIntensity", light.shadowIntensity, "PlanarLight.shadowIntensity",
                   issue) ||
        !readFloat(values, "shadowSoftness", light.shadowSoftness, "PlanarLight.shadowSoftness",
                   issue) ||
        !readFloat(values, "shadowSoftnessFalloff", light.shadowSoftnessFalloff,
                   "PlanarLight.shadowSoftnessFalloff", issue) ||
        !readBool(values, "volumetricEnabled", light.volumetricEnabled, false,
                  "PlanarLight.volumetricEnabled", issue) ||
        !readFloat(values, "volumeIntensity", light.volumeIntensity, "PlanarLight.volumeIntensity",
                   issue) ||
        !readBool(values, "volumetricShadows", light.volumetricShadows, false,
                  "PlanarLight.volumetricShadows", issue) ||
        !readFloat(values, "shadowVolumeIntensity", light.shadowVolumeIntensity,
                   "PlanarLight.shadowVolumeIntensity", issue) ||
        !readU16(values, "lightLayerMask", light.lightLayerMask, false,
                 "PlanarLight.lightLayerMask", issue) ||
        !readBool(values, "enabled", light.enabled, false, "PlanarLight.enabled", issue)) {
        return false;
    }
    if (const JsonValue* color = values.Find("color")) {
        if (!readVec4(*color, "PlanarLight.color", light.color, issue)) {
            return false;
        }
    }
    if (const JsonValue* cookie = values.Find("cookie")) {
        hbn::asset::AssetGuid guid;
        if (!readAssetGuid(*cookie, assets, guid, "PlanarLight.cookie", issue)) {
            return false;
        }
    }
    if (const JsonValue* path = values.Find("shapePath")) {
        std::vector<hbn::Vec2> shapePath;
        if (!readVec2Array(*path, shapePath, "PlanarLight.shapePath", issue)) {
            return false;
        }
        if (shapePath.size() > hbn::kMaxPlanarShapePoints) {
            setIssue(issue, "invalid_argument", "PlanarLight.shapePath exceeds 256 points");
            return false;
        }
    }
    if (const JsonValue* layers = values.Find("targetSortingLayers")) {
        std::vector<std::int32_t> targetLayers;
        if (!readInt32Array(*layers, targetLayers, "PlanarLight.targetSortingLayers", issue)) {
            return false;
        }
        if (targetLayers.size() > hbn::kMaxPlanarTargetSortingLayers) {
            setIssue(issue, "invalid_argument",
                     "PlanarLight.targetSortingLayers exceeds 16 entries");
            return false;
        }
    }
    if (light.blendStyle < 0 ||
        light.blendStyle >= static_cast<std::int32_t>(hbn::kMaxPlanarLightStyles)) {
        setIssue(issue, "invalid_argument", "PlanarLight.blendStyle must be in [0, 3]");
        return false;
    }
    if (!std::isfinite(light.intensity) || light.intensity < 0.0F ||
        !std::isfinite(light.falloffIntensity) || light.falloffIntensity < 0.0F ||
        light.falloffIntensity > 1.0F || !std::isfinite(light.falloffDistance) ||
        light.falloffDistance < 0.0F || !std::isfinite(light.pointInnerRadius) ||
        light.pointInnerRadius < 0.0F || !std::isfinite(light.pointOuterRadius) ||
        light.pointOuterRadius < 0.0F || light.pointInnerRadius > light.pointOuterRadius) {
        setIssue(issue, "invalid_argument", "PlanarLight radius/falloff values are invalid");
        return false;
    }
    if (!std::isfinite(light.pointInnerAngle) || !std::isfinite(light.pointOuterAngle) ||
        light.pointInnerAngle < 0.0F || light.pointOuterAngle < 0.0F ||
        light.pointOuterAngle > 360.0F || light.pointInnerAngle > light.pointOuterAngle) {
        setIssue(issue, "invalid_argument", "PlanarLight point angles are invalid");
        return false;
    }
    if (!std::isfinite(light.normalMapDistance) || light.normalMapDistance < 0.0F ||
        !std::isfinite(light.shadowIntensity) || light.shadowIntensity < 0.0F ||
        light.shadowIntensity > 1.0F || !std::isfinite(light.shadowSoftness) ||
        light.shadowSoftness < 0.0F || light.shadowSoftness > 1.0F ||
        !std::isfinite(light.shadowSoftnessFalloff) || light.shadowSoftnessFalloff < 0.0F ||
        light.shadowSoftnessFalloff > 1.0F || !std::isfinite(light.volumeIntensity) ||
        light.volumeIntensity < 0.0F || !std::isfinite(light.shadowVolumeIntensity) ||
        light.shadowVolumeIntensity < 0.0F || light.shadowVolumeIntensity > 1.0F) {
        setIssue(issue, "invalid_argument", "PlanarLight shadow/volume values are invalid");
        return false;
    }
    if (!std::isfinite(light.color.x) || !std::isfinite(light.color.y) ||
        !std::isfinite(light.color.z) || !std::isfinite(light.color.w)) {
        setIssue(issue, "invalid_argument", "PlanarLight.color contains a non-finite value");
        return false;
    }
    return true;
}

bool setPlanarLight(entt::registry& registry, const entt::entity entity, const JsonValue& values,
                    const hbn::asset::AssetService* assets, Issue* issue) {
    if (!validatePlanarLight(values, assets, issue)) {
        return false;
    }
    hbn::PlanarLight& light = registry.get_or_emplace<hbn::PlanarLight>(entity);
    static_cast<void>(readEnum(values, "shape", kPlanarLightShapeNames, light.shape, false,
                               "PlanarLight.shape", issue));
    if (const JsonValue* color = values.Find("color")) {
        static_cast<void>(readVec4(*color, "PlanarLight.color", light.color, issue));
    }
    static_cast<void>(
        readFloat(values, "intensity", light.intensity, "PlanarLight.intensity", issue));
    static_cast<void>(readFloat(values, "falloffIntensity", light.falloffIntensity,
                                "PlanarLight.falloffIntensity", issue));
    static_cast<void>(readFloat(values, "falloffDistance", light.falloffDistance,
                                "PlanarLight.falloffDistance", issue));
    static_cast<void>(readFloat(values, "pointInnerRadius", light.pointInnerRadius,
                                "PlanarLight.pointInnerRadius", issue));
    static_cast<void>(readFloat(values, "pointOuterRadius", light.pointOuterRadius,
                                "PlanarLight.pointOuterRadius", issue));
    static_cast<void>(readFloat(values, "pointInnerAngle", light.pointInnerAngle,
                                "PlanarLight.pointInnerAngle", issue));
    static_cast<void>(readFloat(values, "pointOuterAngle", light.pointOuterAngle,
                                "PlanarLight.pointOuterAngle", issue));
    if (const JsonValue* path = values.Find("shapePath")) {
        static_cast<void>(readVec2Array(*path, light.shapePath, "PlanarLight.shapePath", issue));
    }
    if (const JsonValue* cookie = values.Find("cookie")) {
        static_cast<void>(
            readAssetGuid(*cookie, assets, light.cookie, "PlanarLight.cookie", issue));
    }
    static_cast<void>(
        readI32(values, "blendStyle", light.blendStyle, false, "PlanarLight.blendStyle", issue));
    static_cast<void>(
        readI32(values, "lightOrder", light.lightOrder, false, "PlanarLight.lightOrder", issue));
    static_cast<void>(readEnum(values, "overlapOperation", kPlanarLightOverlapOperationNames,
                               light.overlapOperation, false, "PlanarLight.overlapOperation",
                               issue));
    static_cast<void>(readBool(values, "useNormalMap", light.useNormalMap, false,
                               "PlanarLight.useNormalMap", issue));
    static_cast<void>(readFloat(values, "normalMapDistance", light.normalMapDistance,
                                "PlanarLight.normalMapDistance", issue));
    static_cast<void>(readBool(values, "shadowsEnabled", light.shadowsEnabled, false,
                               "PlanarLight.shadowsEnabled", issue));
    static_cast<void>(readFloat(values, "shadowIntensity", light.shadowIntensity,
                                "PlanarLight.shadowIntensity", issue));
    static_cast<void>(readFloat(values, "shadowSoftness", light.shadowSoftness,
                                "PlanarLight.shadowSoftness", issue));
    static_cast<void>(readFloat(values, "shadowSoftnessFalloff", light.shadowSoftnessFalloff,
                                "PlanarLight.shadowSoftnessFalloff", issue));
    static_cast<void>(readBool(values, "volumetricEnabled", light.volumetricEnabled, false,
                               "PlanarLight.volumetricEnabled", issue));
    static_cast<void>(readFloat(values, "volumeIntensity", light.volumeIntensity,
                                "PlanarLight.volumeIntensity", issue));
    static_cast<void>(readBool(values, "volumetricShadows", light.volumetricShadows, false,
                               "PlanarLight.volumetricShadows", issue));
    static_cast<void>(readFloat(values, "shadowVolumeIntensity", light.shadowVolumeIntensity,
                                "PlanarLight.shadowVolumeIntensity", issue));
    if (const JsonValue* layers = values.Find("targetSortingLayers")) {
        std::vector<std::int32_t> targetLayers;
        static_cast<void>(
            readInt32Array(*layers, targetLayers, "PlanarLight.targetSortingLayers", issue));
        light.targetSortingLayerCount = static_cast<std::uint8_t>(targetLayers.size());
        light.targetSortingLayers.fill(0);
        std::copy(targetLayers.begin(), targetLayers.end(), light.targetSortingLayers.begin());
    }
    static_cast<void>(readU16(values, "lightLayerMask", light.lightLayerMask, false,
                              "PlanarLight.lightLayerMask", issue));
    static_cast<void>(
        readBool(values, "enabled", light.enabled, false, "PlanarLight.enabled", issue));
    return true;
}

bool getPlanarLight(const entt::registry& registry, const entt::entity entity, JsonValue& out,
                    Issue* issue) {
    const auto* light = registry.try_get<hbn::PlanarLight>(entity);
    if (light == nullptr) {
        setIssue(issue, "not_found", "component not found: PlanarLight");
        return false;
    }
    out = makeObject();
    addMember(out, "shape", makeString(enumName(light->shape, kPlanarLightShapeNames)));
    addMember(out, "color", vec4Json(light->color));
    addMember(out, "intensity", makeNumber(light->intensity));
    addMember(out, "falloffIntensity", makeNumber(light->falloffIntensity));
    addMember(out, "falloffDistance", makeNumber(light->falloffDistance));
    addMember(out, "pointInnerRadius", makeNumber(light->pointInnerRadius));
    addMember(out, "pointOuterRadius", makeNumber(light->pointOuterRadius));
    addMember(out, "pointInnerAngle", makeNumber(light->pointInnerAngle));
    addMember(out, "pointOuterAngle", makeNumber(light->pointOuterAngle));
    addMember(out, "shapePath", vec2ArrayJson(light->shapePath));
    addMember(out, "cookie", assetGuidJson(light->cookie));
    addMember(out, "blendStyle", makeNumber(light->blendStyle));
    addMember(out, "lightOrder", makeNumber(light->lightOrder));
    addMember(out, "overlapOperation",
              makeString(enumName(light->overlapOperation, kPlanarLightOverlapOperationNames)));
    addMember(out, "useNormalMap", makeBool(light->useNormalMap));
    addMember(out, "normalMapDistance", makeNumber(light->normalMapDistance));
    addMember(out, "shadowsEnabled", makeBool(light->shadowsEnabled));
    addMember(out, "shadowIntensity", makeNumber(light->shadowIntensity));
    addMember(out, "shadowSoftness", makeNumber(light->shadowSoftness));
    addMember(out, "shadowSoftnessFalloff", makeNumber(light->shadowSoftnessFalloff));
    addMember(out, "volumetricEnabled", makeBool(light->volumetricEnabled));
    addMember(out, "volumeIntensity", makeNumber(light->volumeIntensity));
    addMember(out, "volumetricShadows", makeBool(light->volumetricShadows));
    addMember(out, "shadowVolumeIntensity", makeNumber(light->shadowVolumeIntensity));
    const std::size_t layerCount =
        std::min<std::size_t>(light->targetSortingLayerCount, light->targetSortingLayers.size());
    std::vector<std::int32_t> targetLayers(light->targetSortingLayers.begin(),
                                           light->targetSortingLayers.begin() + layerCount);
    addMember(out, "targetSortingLayers", int32ArrayJson(targetLayers));
    addMember(out, "lightLayerMask", makeNumber(light->lightLayerMask));
    addMember(out, "enabled", makeBool(light->enabled));
    return true;
}

bool validatePlanarShadowCaster(const JsonValue& values, const hbn::asset::AssetService* assets,
                                Issue* issue) {
    if (!validateFields(values,
                        {"sprite", "shapePath", "alphaCutoff", "castsShadows", "selfShadows",
                         "targetSortingLayers", "lightLayerMask", "enabled"},
                        "PlanarShadowCaster", issue)) {
        return false;
    }
    if (const JsonValue* sprite = values.Find("sprite")) {
        hbn::asset::AssetGuid guid;
        if (!readAssetGuid(*sprite, assets, guid, "PlanarShadowCaster.sprite", issue)) {
            return false;
        }
    }
    if (const JsonValue* path = values.Find("shapePath")) {
        std::vector<hbn::Vec2> shapePath;
        if (!readVec2Array(*path, shapePath, "PlanarShadowCaster.shapePath", issue)) {
            return false;
        }
        if (shapePath.size() > hbn::kMaxPlanarShapePoints) {
            setIssue(issue, "invalid_argument", "PlanarShadowCaster.shapePath exceeds 256 points");
            return false;
        }
    }
    if (const JsonValue* layers = values.Find("targetSortingLayers")) {
        std::vector<std::int32_t> targetLayers;
        if (!readInt32Array(*layers, targetLayers, "PlanarShadowCaster.targetSortingLayers",
                            issue)) {
            return false;
        }
        if (targetLayers.size() > hbn::kMaxPlanarTargetSortingLayers) {
            setIssue(issue, "invalid_argument",
                     "PlanarShadowCaster.targetSortingLayers exceeds 16 entries");
            return false;
        }
    }
    bool flag = false;
    float alphaCutoff = 0.1F;
    std::uint16_t mask = 0;
    if (!readBool(values, "castsShadows", flag, false, "PlanarShadowCaster.castsShadows", issue) ||
        !readBool(values, "selfShadows", flag, false, "PlanarShadowCaster.selfShadows", issue) ||
        !readFloat(values, "alphaCutoff", alphaCutoff, "PlanarShadowCaster.alphaCutoff", issue) ||
        !readU16(values, "lightLayerMask", mask, false, "PlanarShadowCaster.lightLayerMask",
                 issue) ||
        !readBool(values, "enabled", flag, false, "PlanarShadowCaster.enabled", issue)) {
        return false;
    }
    if (!std::isfinite(alphaCutoff) || alphaCutoff < 0.0F || alphaCutoff > 1.0F) {
        setIssue(issue, "invalid_argument", "PlanarShadowCaster.alphaCutoff must be in [0, 1]");
        return false;
    }
    return true;
}

bool setPlanarShadowCaster(entt::registry& registry, const entt::entity entity,
                           const JsonValue& values, const hbn::asset::AssetService* assets,
                           Issue* issue) {
    if (!validatePlanarShadowCaster(values, assets, issue)) {
        return false;
    }
    hbn::PlanarShadowCaster& caster = registry.get_or_emplace<hbn::PlanarShadowCaster>(entity);
    if (const JsonValue* sprite = values.Find("sprite")) {
        static_cast<void>(
            readAssetGuid(*sprite, assets, caster.sprite, "PlanarShadowCaster.sprite", issue));
    }
    if (const JsonValue* path = values.Find("shapePath")) {
        static_cast<void>(
            readVec2Array(*path, caster.shapePath, "PlanarShadowCaster.shapePath", issue));
    }
    static_cast<void>(readFloat(values, "alphaCutoff", caster.alphaCutoff,
                                "PlanarShadowCaster.alphaCutoff", issue));
    static_cast<void>(readBool(values, "castsShadows", caster.castsShadows, false,
                               "PlanarShadowCaster.castsShadows", issue));
    static_cast<void>(readBool(values, "selfShadows", caster.selfShadows, false,
                               "PlanarShadowCaster.selfShadows", issue));
    if (const JsonValue* layers = values.Find("targetSortingLayers")) {
        std::vector<std::int32_t> targetLayers;
        static_cast<void>(
            readInt32Array(*layers, targetLayers, "PlanarShadowCaster.targetSortingLayers", issue));
        caster.targetSortingLayerCount = static_cast<std::uint8_t>(targetLayers.size());
        caster.targetSortingLayers.fill(0);
        std::copy(targetLayers.begin(), targetLayers.end(), caster.targetSortingLayers.begin());
    }
    static_cast<void>(readU16(values, "lightLayerMask", caster.lightLayerMask, false,
                              "PlanarShadowCaster.lightLayerMask", issue));
    static_cast<void>(
        readBool(values, "enabled", caster.enabled, false, "PlanarShadowCaster.enabled", issue));
    return true;
}

bool getPlanarShadowCaster(const entt::registry& registry, const entt::entity entity,
                           JsonValue& out, Issue* issue) {
    const auto* caster = registry.try_get<hbn::PlanarShadowCaster>(entity);
    if (caster == nullptr) {
        setIssue(issue, "not_found", "component not found: PlanarShadowCaster");
        return false;
    }
    out = makeObject();
    addMember(out, "sprite", assetGuidJson(caster->sprite));
    addMember(out, "shapePath", vec2ArrayJson(caster->shapePath));
    addMember(out, "alphaCutoff", makeNumber(caster->alphaCutoff));
    addMember(out, "castsShadows", makeBool(caster->castsShadows));
    addMember(out, "selfShadows", makeBool(caster->selfShadows));
    const std::size_t layerCount =
        std::min<std::size_t>(caster->targetSortingLayerCount, caster->targetSortingLayers.size());
    std::vector<std::int32_t> targetLayers(caster->targetSortingLayers.begin(),
                                           caster->targetSortingLayers.begin() + layerCount);
    addMember(out, "targetSortingLayers", int32ArrayJson(targetLayers));
    addMember(out, "lightLayerMask", makeNumber(caster->lightLayerMask));
    addMember(out, "enabled", makeBool(caster->enabled));
    return true;
}

bool validatePlanarLightSettings(const JsonValue& values, const hbn::asset::AssetService* assets,
                                 Issue* issue) {
    (void)assets;
    if (!validateFields(values, {"styles"}, "PlanarLightSettings", issue)) {
        return false;
    }
    if (const JsonValue* styles = values.Find("styles")) {
        std::array<hbn::PlanarLightStyle, hbn::kMaxPlanarLightStyles> parsed{};
        if (!readPlanarLightStyles(*styles, parsed, "PlanarLightSettings.styles", issue)) {
            return false;
        }
    }
    return true;
}

bool setPlanarLightSettings(entt::registry& registry, const entt::entity entity,
                            const JsonValue& values, const hbn::asset::AssetService* assets,
                            Issue* issue) {
    if (!validatePlanarLightSettings(values, assets, issue)) {
        return false;
    }
    hbn::PlanarLightSettings& settings = registry.get_or_emplace<hbn::PlanarLightSettings>(entity);
    if (const JsonValue* styles = values.Find("styles")) {
        static_cast<void>(
            readPlanarLightStyles(*styles, settings.styles, "PlanarLightSettings.styles", issue));
    }
    return true;
}

bool getPlanarLightSettings(const entt::registry& registry, const entt::entity entity,
                            JsonValue& out, Issue* issue) {
    const auto* settings = registry.try_get<hbn::PlanarLightSettings>(entity);
    if (settings == nullptr) {
        setIssue(issue, "not_found", "component not found: PlanarLightSettings");
        return false;
    }
    out = makeObject();
    addMember(out, "styles", planarLightStylesJson(settings->styles));
    return true;
}

bool validateRigidBody(const JsonValue& values, const hbn::asset::AssetService* assets,
                       Issue* issue) {
    (void)assets;
    if (!validateFields(values,
                        {"type", "motionType", "mass", "drag", "angularDrag", "useGravity",
                         "constraints", "interpolation"},
                        "RigidBody", issue)) {
        return false;
    }
    hbn::MotionType type = hbn::MotionType::Dynamic;
    hbn::RigidBodyInterpolation interpolation = hbn::RigidBodyInterpolation::None;
    float mass = 1.0F;
    float drag = 0.0F;
    float angularDrag = 0.05F;
    bool useGravity = true;
    std::uint32_t constraints = 0;
    if (!readEnum(values, "type", kMotionTypeNames, type, false, "RigidBody.type", issue) ||
        !readEnum(values, "motionType", kMotionTypeNames, type, false, "RigidBody.motionType",
                  issue) ||
        !readFloat(values, "mass", mass, "RigidBody.mass", issue) ||
        !readFloat(values, "drag", drag, "RigidBody.drag", issue) ||
        !readFloat(values, "angularDrag", angularDrag, "RigidBody.angularDrag", issue) ||
        !readBool(values, "useGravity", useGravity, false, "RigidBody.useGravity", issue) ||
        !readU32(values, "constraints", constraints, false, "RigidBody.constraints", issue) ||
        !readEnum(values, "interpolation", kRigidBodyInterpolationNames, interpolation, false,
                  "RigidBody.interpolation", issue)) {
        return false;
    }
    if (!std::isfinite(mass) || mass < 0.0F || !std::isfinite(drag) || drag < 0.0F ||
        !std::isfinite(angularDrag) || angularDrag < 0.0F) {
        setIssue(issue, "invalid_argument", "RigidBody mass/drag is invalid");
        return false;
    }
    return true;
}

bool setRigidBody(entt::registry& registry, const entt::entity entity, const JsonValue& values,
                  const hbn::asset::AssetService* assets, Issue* issue) {
    if (!validateRigidBody(values, assets, issue)) {
        return false;
    }
    hbn::RigidBody& body = registry.get_or_emplace<hbn::RigidBody>(entity);
    if (values.Find("type") != nullptr || values.Find("motionType") != nullptr) {
        static_cast<void>(readEnum(values, "type", kMotionTypeNames, body.motionType, false,
                                   "RigidBody.type", issue));
        static_cast<void>(readEnum(values, "motionType", kMotionTypeNames, body.motionType, false,
                                   "RigidBody.motionType", issue));
    }
    static_cast<void>(readFloat(values, "mass", body.mass, "RigidBody.mass", issue));
    static_cast<void>(readFloat(values, "drag", body.drag, "RigidBody.drag", issue));
    static_cast<void>(
        readFloat(values, "angularDrag", body.angularDrag, "RigidBody.angularDrag", issue));
    static_cast<void>(
        readBool(values, "useGravity", body.useGravity, false, "RigidBody.useGravity", issue));
    static_cast<void>(
        readU32(values, "constraints", body.constraints, false, "RigidBody.constraints", issue));
    static_cast<void>(readEnum(values, "interpolation", kRigidBodyInterpolationNames,
                               body.interpolation, false, "RigidBody.interpolation", issue));
    return true;
}

bool getRigidBody(const entt::registry& registry, const entt::entity entity, JsonValue& out,
                  Issue* issue) {
    const auto* body = registry.try_get<hbn::RigidBody>(entity);
    if (body == nullptr) {
        setIssue(issue, "not_found", "component not found: RigidBody");
        return false;
    }
    out = makeObject();
    addMember(out, "type", makeString(enumName(body->motionType, kMotionTypeNames)));
    addMember(out, "mass", makeNumber(body->mass));
    addMember(out, "drag", makeNumber(body->drag));
    addMember(out, "angularDrag", makeNumber(body->angularDrag));
    addMember(out, "useGravity", makeBool(body->useGravity));
    addMember(out, "constraints", makeNumber(body->constraints));
    addMember(out, "interpolation",
              makeString(enumName(body->interpolation, kRigidBodyInterpolationNames)));
    return true;
}

bool validateCollider(const JsonValue& values, const hbn::asset::AssetService* assets,
                      Issue* issue) {
    (void)assets;
    if (!validateFields(
            values,
            {"shape", "size", "center", "trigger", "friction", "restitution", "layer", "mask"},
            "Collider", issue)) {
        return false;
    }
    hbn::Collider collider;
    if (!readEnum(values, "shape", kColliderShapeNames, collider.shape, false, "Collider.shape",
                  issue) ||
        !readBool(values, "trigger", collider.trigger, false, "Collider.trigger", issue) ||
        !readFloat(values, "friction", collider.friction, "Collider.friction", issue) ||
        !readFloat(values, "restitution", collider.restitution, "Collider.restitution", issue) ||
        !readU32(values, "layer", collider.layer, false, "Collider.layer", issue) ||
        !readU32(values, "mask", collider.mask, false, "Collider.mask", issue)) {
        return false;
    }
    if (const JsonValue* size = values.Find("size")) {
        if (!readVec3(*size, "Collider.size", collider.size, issue)) {
            return false;
        }
    }
    if (const JsonValue* center = values.Find("center")) {
        if (!readVec3(*center, "Collider.center", collider.center, issue)) {
            return false;
        }
    }
    if (!(collider.size.x > 0.0F) || !(collider.size.y > 0.0F) || !(collider.size.z > 0.0F) ||
        collider.friction < 0.0F || collider.restitution < 0.0F || collider.restitution > 1.0F) {
        setIssue(issue, "invalid_argument", "Collider size/friction/restitution is invalid");
        return false;
    }
    return true;
}

bool setCollider(entt::registry& registry, const entt::entity entity, const JsonValue& values,
                 const hbn::asset::AssetService* assets, Issue* issue) {
    if (!validateCollider(values, assets, issue)) {
        return false;
    }
    hbn::Collider& collider = registry.get_or_emplace<hbn::Collider>(entity);
    static_cast<void>(readEnum(values, "shape", kColliderShapeNames, collider.shape, false,
                               "Collider.shape", issue));
    if (const JsonValue* size = values.Find("size")) {
        static_cast<void>(readVec3(*size, "Collider.size", collider.size, issue));
    }
    if (const JsonValue* center = values.Find("center")) {
        static_cast<void>(readVec3(*center, "Collider.center", collider.center, issue));
    }
    static_cast<void>(
        readBool(values, "trigger", collider.trigger, false, "Collider.trigger", issue));
    static_cast<void>(readFloat(values, "friction", collider.friction, "Collider.friction", issue));
    static_cast<void>(
        readFloat(values, "restitution", collider.restitution, "Collider.restitution", issue));
    static_cast<void>(readU32(values, "layer", collider.layer, false, "Collider.layer", issue));
    static_cast<void>(readU32(values, "mask", collider.mask, false, "Collider.mask", issue));
    return true;
}

bool getCollider(const entt::registry& registry, const entt::entity entity, JsonValue& out,
                 Issue* issue) {
    const auto* collider = registry.try_get<hbn::Collider>(entity);
    if (collider == nullptr) {
        setIssue(issue, "not_found", "component not found: Collider");
        return false;
    }
    out = makeObject();
    addMember(out, "shape", makeString(enumName(collider->shape, kColliderShapeNames)));
    addMember(out, "size", vec3Json(collider->size));
    addMember(out, "center", vec3Json(collider->center));
    addMember(out, "trigger", makeBool(collider->trigger));
    addMember(out, "friction", makeNumber(collider->friction));
    addMember(out, "restitution", makeNumber(collider->restitution));
    addMember(out, "layer", makeNumber(collider->layer));
    addMember(out, "mask", makeNumber(collider->mask));
    return true;
}

bool validateCharacterController(const JsonValue& values, const hbn::asset::AssetService* assets,
                                 Issue* issue) {
    (void)assets;
    if (!validateFields(
            values,
            {"radius", "height", "mass", "maxStrength", "maxSlopeAngle", "mask", "useGravity"},
            "CharacterController", issue)) {
        return false;
    }
    hbn::CharacterController controller;
    if (!readFloat(values, "radius", controller.radius, "CharacterController.radius", issue) ||
        !readFloat(values, "height", controller.height, "CharacterController.height", issue) ||
        !readFloat(values, "mass", controller.mass, "CharacterController.mass", issue) ||
        !readFloat(values, "maxStrength", controller.maxStrength, "CharacterController.maxStrength",
                   issue) ||
        !readFloat(values, "maxSlopeAngle", controller.maxSlopeAngle,
                   "CharacterController.maxSlopeAngle", issue) ||
        !readU32(values, "mask", controller.mask, false, "CharacterController.mask", issue) ||
        !readBool(values, "useGravity", controller.useGravity, false,
                  "CharacterController.useGravity", issue)) {
        return false;
    }
    if (!(controller.radius > 0.0F) || !(controller.height > 0.0F) || !(controller.mass > 0.0F) ||
        controller.maxStrength < 0.0F || controller.maxSlopeAngle < 0.0F ||
        controller.maxSlopeAngle > 90.0F) {
        setIssue(issue, "invalid_argument", "CharacterController dimensions/slope is invalid");
        return false;
    }
    return true;
}

bool setCharacterController(entt::registry& registry, const entt::entity entity,
                            const JsonValue& values, const hbn::asset::AssetService* assets,
                            Issue* issue) {
    if (!validateCharacterController(values, assets, issue)) {
        return false;
    }
    hbn::CharacterController& controller =
        registry.get_or_emplace<hbn::CharacterController>(entity);
    static_cast<void>(
        readFloat(values, "radius", controller.radius, "CharacterController.radius", issue));
    static_cast<void>(
        readFloat(values, "height", controller.height, "CharacterController.height", issue));
    static_cast<void>(
        readFloat(values, "mass", controller.mass, "CharacterController.mass", issue));
    static_cast<void>(readFloat(values, "maxStrength", controller.maxStrength,
                                "CharacterController.maxStrength", issue));
    static_cast<void>(readFloat(values, "maxSlopeAngle", controller.maxSlopeAngle,
                                "CharacterController.maxSlopeAngle", issue));
    static_cast<void>(
        readU32(values, "mask", controller.mask, false, "CharacterController.mask", issue));
    static_cast<void>(readBool(values, "useGravity", controller.useGravity, false,
                               "CharacterController.useGravity", issue));
    return true;
}

bool getCharacterController(const entt::registry& registry, const entt::entity entity,
                            JsonValue& out, Issue* issue) {
    const auto* controller = registry.try_get<hbn::CharacterController>(entity);
    if (controller == nullptr) {
        setIssue(issue, "not_found", "component not found: CharacterController");
        return false;
    }
    out = makeObject();
    addMember(out, "radius", makeNumber(controller->radius));
    addMember(out, "height", makeNumber(controller->height));
    addMember(out, "mass", makeNumber(controller->mass));
    addMember(out, "maxStrength", makeNumber(controller->maxStrength));
    addMember(out, "maxSlopeAngle", makeNumber(controller->maxSlopeAngle));
    addMember(out, "mask", makeNumber(controller->mask));
    addMember(out, "useGravity", makeBool(controller->useGravity));
    return true;
}

constexpr std::array<std::pair<std::string_view, hbn::ScriptPropertyType>, 8>
    kScriptPropertyTypeNames = {std::pair{"bool", hbn::ScriptPropertyType::Bool},
                                std::pair{"int", hbn::ScriptPropertyType::Int},
                                std::pair{"float", hbn::ScriptPropertyType::Float},
                                std::pair{"string", hbn::ScriptPropertyType::String},
                                std::pair{"vec2", hbn::ScriptPropertyType::Vec2},
                                std::pair{"vec3", hbn::ScriptPropertyType::Vec3},
                                std::pair{"vec4", hbn::ScriptPropertyType::Vec4},
                                std::pair{"guid", hbn::ScriptPropertyType::Guid}};

JsonValue scriptPropertyJson(const hbn::ScriptProperty& property) {
    JsonValue object = makeObject();
    addMember(object, "name", makeString(property.name));
    addMember(object, "type", makeString(enumName(property.type, kScriptPropertyTypeNames)));
    switch (property.type) {
    case hbn::ScriptPropertyType::Bool:
        addMember(object, "value", makeBool(property.boolValue));
        break;
    case hbn::ScriptPropertyType::Int:
        addMember(object, "value", makeNumber(static_cast<double>(property.intValue)));
        break;
    case hbn::ScriptPropertyType::Float:
        addMember(object, "value", makeNumber(property.floatValue));
        break;
    case hbn::ScriptPropertyType::String:
        addMember(object, "value", makeString(property.stringValue));
        break;
    case hbn::ScriptPropertyType::Vec2:
        addMember(object, "value", vec2Json(property.vec2Value));
        break;
    case hbn::ScriptPropertyType::Vec3:
        addMember(object, "value", vec3Json(property.vec3Value));
        break;
    case hbn::ScriptPropertyType::Vec4:
        addMember(object, "value", vec4Json(property.vec4Value));
        break;
    case hbn::ScriptPropertyType::Guid:
        addMember(object, "value", assetGuidJson(property.guidValue));
        break;
    }
    return object;
}

bool readScriptProperty(const JsonValue& value, const hbn::asset::AssetService* assets,
                        hbn::ScriptProperty& out, const std::string_view field, Issue* issue) {
    if (!value.IsObject()) {
        setIssue(issue, "invalid_argument", std::string(field) + " must be an object");
        return false;
    }
    if (!validateFields(value, {"name", "type", "value"}, field, issue)) {
        return false;
    }
    if (!readString(value, "name", out.name, true, fieldName(field, "name"), issue)) {
        return false;
    }
    if (out.name.empty()) {
        setIssue(issue, "invalid_argument", fieldName(field, "name") + " must not be empty");
        return false;
    }
    if (!readEnum(value, "type", kScriptPropertyTypeNames, out.type, true, fieldName(field, "type"),
                  issue)) {
        return false;
    }
    const JsonValue* propertyValue = value.Find("value");
    if (propertyValue == nullptr) {
        return true;
    }
    switch (out.type) {
    case hbn::ScriptPropertyType::Bool:
        return readBool(value, "value", out.boolValue, true, fieldName(field, "value"), issue);
    case hbn::ScriptPropertyType::Int: {
        if (!propertyValue->IsNumber() || !std::isfinite(propertyValue->number_value) ||
            std::floor(propertyValue->number_value) != propertyValue->number_value ||
            propertyValue->number_value < -9007199254740991.0 ||
            propertyValue->number_value > 9007199254740991.0) {
            setIssue(issue, "invalid_argument", fieldName(field, "value") + " must be an integer");
            return false;
        }
        out.intValue = static_cast<std::int64_t>(propertyValue->number_value);
        return true;
    }
    case hbn::ScriptPropertyType::Float: {
        double number = 0.0;
        if (!readFiniteNumber(*propertyValue, fieldName(field, "value"), number, issue)) {
            return false;
        }
        out.floatValue = static_cast<float>(number);
        return true;
    }
    case hbn::ScriptPropertyType::String:
        return readString(value, "value", out.stringValue, true, fieldName(field, "value"), issue);
    case hbn::ScriptPropertyType::Vec2:
        return readVec2(*propertyValue, fieldName(field, "value"), out.vec2Value, issue);
    case hbn::ScriptPropertyType::Vec3:
        return readVec3(*propertyValue, fieldName(field, "value"), out.vec3Value, issue);
    case hbn::ScriptPropertyType::Vec4:
        return readVec4(*propertyValue, fieldName(field, "value"), out.vec4Value, issue);
    case hbn::ScriptPropertyType::Guid:
        return readAssetGuid(*propertyValue, assets, out.guidValue, fieldName(field, "value"),
                             issue);
    }
    return false;
}

bool readScriptProperties(const JsonValue& value, const hbn::asset::AssetService* assets,
                          std::vector<hbn::ScriptProperty>& out, const std::string_view field,
                          Issue* issue) {
    if (!value.IsArray()) {
        setIssue(issue, "invalid_argument", std::string(field) + " must be an array");
        return false;
    }
    out.clear();
    out.reserve(value.array_value.size());
    for (std::size_t index = 0; index < value.array_value.size(); ++index) {
        hbn::ScriptProperty property;
        if (!readScriptProperty(value.array_value[index], assets, property,
                                fieldName(field, std::to_string(index)), issue)) {
            return false;
        }
        out.push_back(std::move(property));
    }
    return true;
}

bool validateScript(const JsonValue& values, const hbn::asset::AssetService* assets, Issue* issue) {
    if (!validateFields(values, {"className", "enabled", "properties"}, "Script", issue)) {
        return false;
    }
    std::string className;
    bool enabled = true;
    if (!readString(values, "className", className, false, "Script.className", issue) ||
        !readBool(values, "enabled", enabled, false, "Script.enabled", issue)) {
        return false;
    }
    if (const JsonValue* properties = values.Find("properties")) {
        std::vector<hbn::ScriptProperty> parsed;
        if (!readScriptProperties(*properties, assets, parsed, "Script.properties", issue)) {
            return false;
        }
    }
    return true;
}

bool setScript(entt::registry& registry, const entt::entity entity, const JsonValue& values,
               const hbn::asset::AssetService* assets, Issue* issue) {
    if (!validateScript(values, assets, issue)) {
        return false;
    }
    hbn::Script& script = registry.get_or_emplace<hbn::Script>(entity);
    static_cast<void>(
        readString(values, "className", script.className, false, "Script.className", issue));
    static_cast<void>(readBool(values, "enabled", script.enabled, false, "Script.enabled", issue));
    if (const JsonValue* properties = values.Find("properties")) {
        static_cast<void>(readScriptProperties(*properties, assets, script.properties,
                                               "Script.properties", issue));
    }
    return true;
}

bool getScript(const entt::registry& registry, const entt::entity entity, JsonValue& out,
               Issue* issue) {
    const auto* script = registry.try_get<hbn::Script>(entity);
    if (script == nullptr) {
        setIssue(issue, "not_found", "component not found: Script");
        return false;
    }
    out = makeObject();
    addMember(out, "className", makeString(script->className));
    addMember(out, "enabled", makeBool(script->enabled));
    JsonValue properties = makeArray();
    for (const hbn::ScriptProperty& property : script->properties) {
        addElement(properties, scriptPropertyJson(property));
    }
    addMember(out, "properties", std::move(properties));
    return true;
}

bool validateAudioSource(const JsonValue& values, const hbn::asset::AssetService* assets,
                         Issue* issue) {
    if (!validateFields(values,
                        {"clip", "bus", "priority", "volume", "pitch", "loop", "playOnAwake",
                         "spatial", "minDistance", "maxDistance", "rolloff", "occlusionEnabled",
                         "occlusionGain", "occlusionLowPassGain",
                         "occlusionLowPassGainHighFrequency"},
                        "AudioSource", issue)) {
        return false;
    }
    if (const JsonValue* clip = values.Find("clip")) {
        hbn::asset::AssetGuid guid;
        if (!readAssetGuid(*clip, assets, guid, "AudioSource.clip", issue)) {
            return false;
        }
    }
    hbn::AudioSource source;
    if (!readEnum(values, "bus", kAudioBusNames, source.bus, false, "AudioSource.bus", issue) ||
        !readI32(values, "priority", source.priority, false, "AudioSource.priority", issue) ||
        !readFloat(values, "volume", source.volume, "AudioSource.volume", issue) ||
        !readFloat(values, "pitch", source.pitch, "AudioSource.pitch", issue) ||
        !readBool(values, "loop", source.loop, false, "AudioSource.loop", issue) ||
        !readBool(values, "playOnAwake", source.playOnAwake, false, "AudioSource.playOnAwake",
                  issue) ||
        !readBool(values, "spatial", source.spatial, false, "AudioSource.spatial", issue) ||
        !readFloat(values, "minDistance", source.minDistance, "AudioSource.minDistance", issue) ||
        !readFloat(values, "maxDistance", source.maxDistance, "AudioSource.maxDistance", issue) ||
        !readEnum(values, "rolloff", kAudioRolloffModeNames, source.rolloff, false,
                  "AudioSource.rolloff", issue) ||
        !readBool(values, "occlusionEnabled", source.occlusionEnabled, false,
                  "AudioSource.occlusionEnabled", issue) ||
        !readFloat(values, "occlusionGain", source.occlusionGain, "AudioSource.occlusionGain",
                   issue) ||
        !readFloat(values, "occlusionLowPassGain", source.occlusionLowPassGain,
                   "AudioSource.occlusionLowPassGain", issue) ||
        !readFloat(values, "occlusionLowPassGainHighFrequency",
                   source.occlusionLowPassGainHighFrequency,
                   "AudioSource.occlusionLowPassGainHighFrequency", issue)) {
        return false;
    }
    const auto inUnitRange = [](const float value) { return value >= 0.0F && value <= 1.0F; };
    if (source.volume < 0.0F || !(source.pitch > 0.0F) || source.minDistance < 0.0F ||
        !(source.maxDistance > source.minDistance) || !inUnitRange(source.occlusionGain) ||
        !inUnitRange(source.occlusionLowPassGain) ||
        !inUnitRange(source.occlusionLowPassGainHighFrequency)) {
        setIssue(issue, "invalid_argument",
                 "AudioSource volume/pitch/distance/occlusion is invalid");
        return false;
    }
    return true;
}

bool setAudioSource(entt::registry& registry, const entt::entity entity, const JsonValue& values,
                    const hbn::asset::AssetService* assets, Issue* issue) {
    if (!validateAudioSource(values, assets, issue)) {
        return false;
    }
    hbn::AudioSource& source = registry.get_or_emplace<hbn::AudioSource>(entity);
    if (const JsonValue* clip = values.Find("clip")) {
        static_cast<void>(readAssetGuid(*clip, assets, source.clip, "AudioSource.clip", issue));
    }
    static_cast<void>(
        readEnum(values, "bus", kAudioBusNames, source.bus, false, "AudioSource.bus", issue));
    static_cast<void>(
        readI32(values, "priority", source.priority, false, "AudioSource.priority", issue));
    static_cast<void>(readFloat(values, "volume", source.volume, "AudioSource.volume", issue));
    static_cast<void>(readFloat(values, "pitch", source.pitch, "AudioSource.pitch", issue));
    static_cast<void>(readBool(values, "loop", source.loop, false, "AudioSource.loop", issue));
    static_cast<void>(readBool(values, "playOnAwake", source.playOnAwake, false,
                               "AudioSource.playOnAwake", issue));
    static_cast<void>(
        readBool(values, "spatial", source.spatial, false, "AudioSource.spatial", issue));
    static_cast<void>(
        readFloat(values, "minDistance", source.minDistance, "AudioSource.minDistance", issue));
    static_cast<void>(
        readFloat(values, "maxDistance", source.maxDistance, "AudioSource.maxDistance", issue));
    static_cast<void>(readEnum(values, "rolloff", kAudioRolloffModeNames, source.rolloff, false,
                               "AudioSource.rolloff", issue));
    static_cast<void>(readBool(values, "occlusionEnabled", source.occlusionEnabled, false,
                               "AudioSource.occlusionEnabled", issue));
    static_cast<void>(readFloat(values, "occlusionGain", source.occlusionGain,
                                "AudioSource.occlusionGain", issue));
    static_cast<void>(readFloat(values, "occlusionLowPassGain", source.occlusionLowPassGain,
                                "AudioSource.occlusionLowPassGain", issue));
    static_cast<void>(readFloat(values, "occlusionLowPassGainHighFrequency",
                                source.occlusionLowPassGainHighFrequency,
                                "AudioSource.occlusionLowPassGainHighFrequency", issue));
    return true;
}

bool getAudioSource(const entt::registry& registry, const entt::entity entity, JsonValue& out,
                    Issue* issue) {
    const auto* source = registry.try_get<hbn::AudioSource>(entity);
    if (source == nullptr) {
        setIssue(issue, "not_found", "component not found: AudioSource");
        return false;
    }
    out = makeObject();
    addMember(out, "clip", assetGuidJson(source->clip));
    addMember(out, "bus", makeString(enumName(source->bus, kAudioBusNames)));
    addMember(out, "priority", makeNumber(source->priority));
    addMember(out, "volume", makeNumber(source->volume));
    addMember(out, "pitch", makeNumber(source->pitch));
    addMember(out, "loop", makeBool(source->loop));
    addMember(out, "playOnAwake", makeBool(source->playOnAwake));
    addMember(out, "spatial", makeBool(source->spatial));
    addMember(out, "minDistance", makeNumber(source->minDistance));
    addMember(out, "maxDistance", makeNumber(source->maxDistance));
    addMember(out, "rolloff", makeString(enumName(source->rolloff, kAudioRolloffModeNames)));
    addMember(out, "occlusionEnabled", makeBool(source->occlusionEnabled));
    addMember(out, "occlusionGain", makeNumber(source->occlusionGain));
    addMember(out, "occlusionLowPassGain", makeNumber(source->occlusionLowPassGain));
    addMember(out, "occlusionLowPassGainHighFrequency",
              makeNumber(source->occlusionLowPassGainHighFrequency));
    return true;
}

bool validateAudioListener(const JsonValue& values, const hbn::asset::AssetService* assets,
                           Issue* issue) {
    (void)assets;
    if (!validateFields(values, {"enabled"}, "AudioListener", issue)) {
        return false;
    }
    bool enabled = true;
    return readBool(values, "enabled", enabled, false, "AudioListener.enabled", issue);
}

bool setAudioListener(entt::registry& registry, const entt::entity entity, const JsonValue& values,
                      const hbn::asset::AssetService* assets, Issue* issue) {
    if (!validateAudioListener(values, assets, issue)) {
        return false;
    }
    hbn::AudioListener& listener = registry.get_or_emplace<hbn::AudioListener>(entity);
    static_cast<void>(
        readBool(values, "enabled", listener.enabled, false, "AudioListener.enabled", issue));
    return true;
}

bool getAudioListener(const entt::registry& registry, const entt::entity entity, JsonValue& out,
                      Issue* issue) {
    const auto* listener = registry.try_get<hbn::AudioListener>(entity);
    if (listener == nullptr) {
        setIssue(issue, "not_found", "component not found: AudioListener");
        return false;
    }
    out = makeObject();
    addMember(out, "enabled", makeBool(listener->enabled));
    return true;
}

bool validateAudioReverbZone(const JsonValue& values, const hbn::asset::AssetService* assets,
                             Issue* issue) {
    (void)assets;
    if (!validateFields(values,
                        {"halfExtents", "preset", "priority", "transitionSeconds", "enabled"},
                        "AudioReverbZone", issue)) {
        return false;
    }
    hbn::AudioReverbZone zone;
    if (const JsonValue* halfExtents = values.Find("halfExtents")) {
        if (!readVec3(*halfExtents, "AudioReverbZone.halfExtents", zone.halfExtents, issue)) {
            return false;
        }
    }
    if (!readEnum(values, "preset", kAudioReverbPresetNames, zone.preset, false,
                  "AudioReverbZone.preset", issue) ||
        !readI32(values, "priority", zone.priority, false, "AudioReverbZone.priority", issue) ||
        !readFloat(values, "transitionSeconds", zone.transitionSeconds,
                   "AudioReverbZone.transitionSeconds", issue) ||
        !readBool(values, "enabled", zone.enabled, false, "AudioReverbZone.enabled", issue)) {
        return false;
    }
    if (zone.halfExtents.x < 0.0F || zone.halfExtents.y < 0.0F || zone.halfExtents.z < 0.0F ||
        zone.transitionSeconds < 0.0F) {
        setIssue(issue, "invalid_argument", "AudioReverbZone extents/transition is invalid");
        return false;
    }
    return true;
}

bool setAudioReverbZone(entt::registry& registry, const entt::entity entity,
                        const JsonValue& values, const hbn::asset::AssetService* assets,
                        Issue* issue) {
    if (!validateAudioReverbZone(values, assets, issue)) {
        return false;
    }
    hbn::AudioReverbZone& zone = registry.get_or_emplace<hbn::AudioReverbZone>(entity);
    if (const JsonValue* halfExtents = values.Find("halfExtents")) {
        static_cast<void>(
            readVec3(*halfExtents, "AudioReverbZone.halfExtents", zone.halfExtents, issue));
    }
    static_cast<void>(readEnum(values, "preset", kAudioReverbPresetNames, zone.preset, false,
                               "AudioReverbZone.preset", issue));
    static_cast<void>(
        readI32(values, "priority", zone.priority, false, "AudioReverbZone.priority", issue));
    static_cast<void>(readFloat(values, "transitionSeconds", zone.transitionSeconds,
                                "AudioReverbZone.transitionSeconds", issue));
    static_cast<void>(
        readBool(values, "enabled", zone.enabled, false, "AudioReverbZone.enabled", issue));
    return true;
}

bool getAudioReverbZone(const entt::registry& registry, const entt::entity entity, JsonValue& out,
                        Issue* issue) {
    const auto* zone = registry.try_get<hbn::AudioReverbZone>(entity);
    if (zone == nullptr) {
        setIssue(issue, "not_found", "component not found: AudioReverbZone");
        return false;
    }
    out = makeObject();
    addMember(out, "halfExtents", vec3Json(zone->halfExtents));
    addMember(out, "preset", makeString(enumName(zone->preset, kAudioReverbPresetNames)));
    addMember(out, "priority", makeNumber(zone->priority));
    addMember(out, "transitionSeconds", makeNumber(zone->transitionSeconds));
    addMember(out, "enabled", makeBool(zone->enabled));
    return true;
}

bool readAnimationLayers(const JsonValue& value, std::vector<hbn::AnimationLayer>& out,
                         const std::string_view field, Issue* issue) {
    if (!value.IsArray()) {
        setIssue(issue, "invalid_argument", std::string(field) + " must be an array");
        return false;
    }
    out.clear();
    out.reserve(value.array_value.size());
    for (std::size_t index = 0; index < value.array_value.size(); ++index) {
        const JsonValue& item = value.array_value[index];
        const std::string layerField = fieldName(field, std::to_string(index));
        if (!item.IsObject()) {
            setIssue(issue, "invalid_argument", layerField + " must be an object");
            return false;
        }
        if (!validateFields(item,
                            {"clipIndex", "time", "speed", "weight", "targetWeight", "fadeSpeed",
                             "additive", "boneMask"},
                            layerField, issue)) {
            return false;
        }
        hbn::AnimationLayer layer;
        if (!readI32(item, "clipIndex", layer.clipIndex, false, fieldName(layerField, "clipIndex"),
                     issue) ||
            !readFloat(item, "time", layer.time, fieldName(layerField, "time"), issue) ||
            !readFloat(item, "speed", layer.speed, fieldName(layerField, "speed"), issue) ||
            !readFloat(item, "weight", layer.weight, fieldName(layerField, "weight"), issue) ||
            !readFloat(item, "targetWeight", layer.targetWeight,
                       fieldName(layerField, "targetWeight"), issue) ||
            !readFloat(item, "fadeSpeed", layer.fadeSpeed, fieldName(layerField, "fadeSpeed"),
                       issue) ||
            !readBool(item, "additive", layer.additive, false, fieldName(layerField, "additive"),
                      issue)) {
            return false;
        }
        if (const JsonValue* boneMask = item.Find("boneMask")) {
            if (!readFloatArray(*boneMask, layer.boneMask, fieldName(layerField, "boneMask"),
                                issue)) {
                return false;
            }
        }
        if (layer.clipIndex < 0 || layer.speed < 0.0F || !std::isfinite(layer.time) ||
            layer.weight < 0.0F || layer.targetWeight < 0.0F || layer.fadeSpeed < 0.0F) {
            setIssue(issue, "invalid_argument", layerField + " has invalid values");
            return false;
        }
        out.push_back(std::move(layer));
    }
    return true;
}

JsonValue animationLayerJson(const hbn::AnimationLayer& layer) {
    JsonValue object = makeObject();
    addMember(object, "clipIndex", makeNumber(layer.clipIndex));
    addMember(object, "time", makeNumber(layer.time));
    addMember(object, "speed", makeNumber(layer.speed));
    addMember(object, "weight", makeNumber(layer.weight));
    addMember(object, "targetWeight", makeNumber(layer.targetWeight));
    addMember(object, "fadeSpeed", makeNumber(layer.fadeSpeed));
    addMember(object, "additive", makeBool(layer.additive));
    addMember(object, "boneMask", floatArrayJson(layer.boneMask));
    return object;
}

JsonValue animationLayersJson(const std::vector<hbn::AnimationLayer>& layers) {
    JsonValue array = makeArray();
    for (const hbn::AnimationLayer& layer : layers) {
        addElement(array, animationLayerJson(layer));
    }
    return array;
}

bool validateAnimationPlayer(const JsonValue& values, const hbn::asset::AssetService* assets,
                             Issue* issue) {
    if (!validateFields(values,
                        {"clips", "layers", "clipIndex", "speed", "time", "fadeDuration",
                         "fadeMode", "sequenceMode", "playing", "loop", "applyRootMotion"},
                        "AnimationPlayer", issue)) {
        return false;
    }
    if (const JsonValue* clips = values.Find("clips")) {
        std::vector<hbn::asset::AssetGuid> guids;
        if (!readAssetGuidArray(*clips, assets, guids, "AnimationPlayer.clips", issue)) {
            return false;
        }
    }
    if (const JsonValue* layers = values.Find("layers")) {
        std::vector<hbn::AnimationLayer> parsed;
        if (!readAnimationLayers(*layers, parsed, "AnimationPlayer.layers", issue)) {
            return false;
        }
    }
    hbn::AnimationPlayer player;
    bool loop = false;
    if (!readI32(values, "clipIndex", player.clipIndex, false, "AnimationPlayer.clipIndex",
                 issue) ||
        !readFloat(values, "speed", player.speed, "AnimationPlayer.speed", issue) ||
        !readFloat(values, "time", player.time, "AnimationPlayer.time", issue) ||
        !readFloat(values, "fadeDuration", player.fadeDuration, "AnimationPlayer.fadeDuration",
                   issue) ||
        !readEnum(values, "fadeMode", kAnimationFadeModeNames, player.fadeMode, false,
                  "AnimationPlayer.fadeMode", issue) ||
        !readEnum(values, "sequenceMode", kAnimationSequenceModeNames, player.sequenceMode, false,
                  "AnimationPlayer.sequenceMode", issue) ||
        !readBool(values, "playing", player.playing, false, "AnimationPlayer.playing", issue) ||
        !readBool(values, "loop", loop, false, "AnimationPlayer.loop", issue) ||
        !readBool(values, "applyRootMotion", player.applyRootMotion, false,
                  "AnimationPlayer.applyRootMotion", issue)) {
        return false;
    }
    if (player.clipIndex < 0 || !std::isfinite(player.speed) || !std::isfinite(player.time) ||
        player.fadeDuration < 0.0F || player.speed < 0.0F) {
        setIssue(issue, "invalid_argument", "AnimationPlayer clipIndex/speed/time/fade is invalid");
        return false;
    }
    return true;
}

bool setAnimationPlayer(entt::registry& registry, const entt::entity entity,
                        const JsonValue& values, const hbn::asset::AssetService* assets,
                        Issue* issue) {
    if (!validateAnimationPlayer(values, assets, issue)) {
        return false;
    }
    hbn::AnimationPlayer& player = registry.get_or_emplace<hbn::AnimationPlayer>(entity);
    if (const JsonValue* clips = values.Find("clips")) {
        static_cast<void>(
            readAssetGuidArray(*clips, assets, player.clips, "AnimationPlayer.clips", issue));
    }
    if (const JsonValue* layers = values.Find("layers")) {
        static_cast<void>(
            readAnimationLayers(*layers, player.layers, "AnimationPlayer.layers", issue));
    }
    static_cast<void>(
        readI32(values, "clipIndex", player.clipIndex, false, "AnimationPlayer.clipIndex", issue));
    static_cast<void>(readFloat(values, "speed", player.speed, "AnimationPlayer.speed", issue));
    static_cast<void>(readFloat(values, "time", player.time, "AnimationPlayer.time", issue));
    static_cast<void>(readFloat(values, "fadeDuration", player.fadeDuration,
                                "AnimationPlayer.fadeDuration", issue));
    static_cast<void>(readEnum(values, "fadeMode", kAnimationFadeModeNames, player.fadeMode, false,
                               "AnimationPlayer.fadeMode", issue));
    static_cast<void>(
        readBool(values, "playing", player.playing, false, "AnimationPlayer.playing", issue));
    if (values.Find("sequenceMode") != nullptr) {
        static_cast<void>(readEnum(values, "sequenceMode", kAnimationSequenceModeNames,
                                   player.sequenceMode, true, "AnimationPlayer.sequenceMode",
                                   issue));
    } else if (values.Find("loop") != nullptr) {
        bool loop = player.sequenceMode == hbn::AnimationSequenceMode::Loop;
        static_cast<void>(readBool(values, "loop", loop, true, "AnimationPlayer.loop", issue));
        player.sequenceMode =
            loop ? hbn::AnimationSequenceMode::Loop : hbn::AnimationSequenceMode::Single;
    }
    static_cast<void>(readBool(values, "applyRootMotion", player.applyRootMotion, false,
                               "AnimationPlayer.applyRootMotion", issue));
    return true;
}

bool getAnimationPlayer(const entt::registry& registry, const entt::entity entity, JsonValue& out,
                        Issue* issue) {
    const auto* player = registry.try_get<hbn::AnimationPlayer>(entity);
    if (player == nullptr) {
        setIssue(issue, "not_found", "component not found: AnimationPlayer");
        return false;
    }
    out = makeObject();
    addMember(out, "clips", assetGuidArrayJson(player->clips));
    addMember(out, "layers", animationLayersJson(player->layers));
    addMember(out, "clipIndex", makeNumber(player->clipIndex));
    addMember(out, "speed", makeNumber(player->speed));
    addMember(out, "time", makeNumber(player->time));
    addMember(out, "fadeDuration", makeNumber(player->fadeDuration));
    addMember(out, "fadeMode", makeString(enumName(player->fadeMode, kAnimationFadeModeNames)));
    addMember(out, "sequenceMode",
              makeString(enumName(player->sequenceMode, kAnimationSequenceModeNames)));
    addMember(out, "playing", makeBool(player->playing));
    addMember(out, "loop", makeBool(player->sequenceMode == hbn::AnimationSequenceMode::Loop));
    addMember(out, "applyRootMotion", makeBool(player->applyRootMotion));
    return true;
}

bool readAnimationTarget(const JsonValue& value, hbn::AnimationIKTarget& out,
                         const std::string_view field, Issue* issue) {
    if (!value.IsObject()) {
        setIssue(issue, "invalid_argument", std::string(field) + " must be an object");
        return false;
    }
    if (!validateFields(
            value, {"space", "entity", "position", "rotation", "positionWeight", "rotationWeight"},
            field, issue)) {
        return false;
    }
    if (!readEnum(value, "space", kAnimationIKSpaceNames, out.space, false,
                  fieldName(field, "space"), issue) ||
        !readFloat(value, "positionWeight", out.positionWeight, fieldName(field, "positionWeight"),
                   issue) ||
        !readFloat(value, "rotationWeight", out.rotationWeight, fieldName(field, "rotationWeight"),
                   issue)) {
        return false;
    }
    bool entityPresent = false;
    if (!readId(value, "entity", out.entity, false, entityPresent, fieldName(field, "entity"),
                issue)) {
        return false;
    }
    if (const JsonValue* position = value.Find("position")) {
        if (!readVec3(*position, fieldName(field, "position"), out.position, issue)) {
            return false;
        }
    }
    if (const JsonValue* rotation = value.Find("rotation")) {
        if (!readQuat(*rotation, fieldName(field, "rotation"), out.rotation, issue)) {
            return false;
        }
    }
    if (out.positionWeight < 0.0F || out.positionWeight > 1.0F || out.rotationWeight < 0.0F ||
        out.rotationWeight > 1.0F) {
        setIssue(issue, "invalid_argument", std::string(field) + " weights must be in [0, 1]");
        return false;
    }
    return true;
}

JsonValue animationTargetJson(const hbn::AnimationIKTarget& target) {
    JsonValue object = makeObject();
    addMember(object, "space", makeString(enumName(target.space, kAnimationIKSpaceNames)));
    addMember(object, "entity", makeNumber(static_cast<double>(target.entity.value)));
    addMember(object, "position", vec3Json(target.position));
    addMember(object, "rotation", quatJson(target.rotation));
    addMember(object, "positionWeight", makeNumber(target.positionWeight));
    addMember(object, "rotationWeight", makeNumber(target.rotationWeight));
    return object;
}

bool readAnimationRigBindings(const JsonValue& value, std::vector<hbn::AnimationBoneBinding>& out,
                              const std::string_view field, Issue* issue) {
    if (!value.IsArray()) {
        setIssue(issue, "invalid_argument", std::string(field) + " must be an array");
        return false;
    }
    out.clear();
    out.reserve(value.array_value.size());
    for (std::size_t index = 0; index < value.array_value.size(); ++index) {
        const JsonValue& item = value.array_value[index];
        const std::string bindingField = fieldName(field, std::to_string(index));
        if (!item.IsObject()) {
            setIssue(issue, "invalid_argument", bindingField + " must be an object");
            return false;
        }
        if (!validateFields(item, {"role", "bone"}, bindingField, issue)) {
            return false;
        }
        hbn::AnimationBoneBinding binding;
        if (!readEnum(item, "role", kAnimationBoneRoleNames, binding.role, true,
                      fieldName(bindingField, "role"), issue) ||
            !readString(item, "bone", binding.bone, true, fieldName(bindingField, "bone"), issue)) {
            return false;
        }
        if (binding.bone.empty()) {
            setIssue(issue, "invalid_argument",
                     fieldName(bindingField, "bone") + " must not be empty");
            return false;
        }
        out.push_back(std::move(binding));
    }
    return true;
}

JsonValue animationRigJson(const std::vector<hbn::AnimationBoneBinding>& bones) {
    JsonValue array = makeArray();
    for (const hbn::AnimationBoneBinding& binding : bones) {
        JsonValue object = makeObject();
        addMember(object, "role", makeString(enumName(binding.role, kAnimationBoneRoleNames)));
        addMember(object, "bone", makeString(binding.bone));
        addElement(array, std::move(object));
    }
    return array;
}

bool readAnimationBlendSamples(const JsonValue& value, std::vector<hbn::AnimationBlendSample>& out,
                               const std::string_view field, Issue* issue) {
    if (!value.IsArray()) {
        setIssue(issue, "invalid_argument", std::string(field) + " must be an array");
        return false;
    }
    out.clear();
    out.reserve(value.array_value.size());
    for (std::size_t index = 0; index < value.array_value.size(); ++index) {
        const JsonValue& item = value.array_value[index];
        const std::string sampleField = fieldName(field, std::to_string(index));
        if (!item.IsObject()) {
            setIssue(issue, "invalid_argument", sampleField + " must be an object");
            return false;
        }
        if (!validateFields(item, {"clipIndex", "x", "y"}, sampleField, issue)) {
            return false;
        }
        hbn::AnimationBlendSample sample;
        if (!readI32(item, "clipIndex", sample.clipIndex, true, fieldName(sampleField, "clipIndex"),
                     issue) ||
            !readFloat(item, "x", sample.x, fieldName(sampleField, "x"), issue) ||
            !readFloat(item, "y", sample.y, fieldName(sampleField, "y"), issue)) {
            return false;
        }
        if (sample.clipIndex < 0) {
            setIssue(issue, "invalid_argument", sampleField + ".clipIndex must be non-negative");
            return false;
        }
        out.push_back(sample);
    }
    return true;
}

JsonValue animationBlendSamplesJson(const std::vector<hbn::AnimationBlendSample>& samples) {
    JsonValue array = makeArray();
    for (const hbn::AnimationBlendSample& sample : samples) {
        JsonValue object = makeObject();
        addMember(object, "clipIndex", makeNumber(sample.clipIndex));
        addMember(object, "x", makeNumber(sample.x));
        addMember(object, "y", makeNumber(sample.y));
        addElement(array, std::move(object));
    }
    return array;
}

bool validateAnimationBlendTree(const JsonValue& values, const hbn::asset::AssetService* assets,
                                Issue* issue) {
    (void)assets;
    if (!validateFields(
            values, {"enabled", "mode", "parameterX", "parameterY", "synchronizePhase", "samples"},
            "AnimationBlendTree", issue)) {
        return false;
    }
    hbn::AnimationBlendTree tree;
    if (!readBool(values, "enabled", tree.enabled, false, "AnimationBlendTree.enabled", issue) ||
        !readEnum(values, "mode", kAnimationBlendModeNames, tree.mode, false,
                  "AnimationBlendTree.mode", issue) ||
        !readFloat(values, "parameterX", tree.parameterX, "AnimationBlendTree.parameterX", issue) ||
        !readFloat(values, "parameterY", tree.parameterY, "AnimationBlendTree.parameterY", issue) ||
        !readBool(values, "synchronizePhase", tree.synchronizePhase, false,
                  "AnimationBlendTree.synchronizePhase", issue)) {
        return false;
    }
    if (const JsonValue* samples = values.Find("samples")) {
        if (!readAnimationBlendSamples(*samples, tree.samples, "AnimationBlendTree.samples",
                                       issue)) {
            return false;
        }
    }
    return true;
}

bool setAnimationBlendTree(entt::registry& registry, const entt::entity entity,
                           const JsonValue& values, const hbn::asset::AssetService* assets,
                           Issue* issue) {
    if (!validateAnimationBlendTree(values, assets, issue)) {
        return false;
    }
    hbn::AnimationBlendTree& tree = registry.get_or_emplace<hbn::AnimationBlendTree>(entity);
    static_cast<void>(
        readBool(values, "enabled", tree.enabled, false, "AnimationBlendTree.enabled", issue));
    static_cast<void>(readEnum(values, "mode", kAnimationBlendModeNames, tree.mode, false,
                               "AnimationBlendTree.mode", issue));
    static_cast<void>(
        readFloat(values, "parameterX", tree.parameterX, "AnimationBlendTree.parameterX", issue));
    static_cast<void>(
        readFloat(values, "parameterY", tree.parameterY, "AnimationBlendTree.parameterY", issue));
    static_cast<void>(readBool(values, "synchronizePhase", tree.synchronizePhase, false,
                               "AnimationBlendTree.synchronizePhase", issue));
    if (const JsonValue* samples = values.Find("samples")) {
        static_cast<void>(
            readAnimationBlendSamples(*samples, tree.samples, "AnimationBlendTree.samples", issue));
    }
    return true;
}

bool getAnimationBlendTree(const entt::registry& registry, const entt::entity entity,
                           JsonValue& out, Issue* issue) {
    const auto* tree = registry.try_get<hbn::AnimationBlendTree>(entity);
    if (tree == nullptr) {
        setIssue(issue, "not_found", "component not found: AnimationBlendTree");
        return false;
    }
    out = makeObject();
    addMember(out, "enabled", makeBool(tree->enabled));
    addMember(out, "mode", makeString(enumName(tree->mode, kAnimationBlendModeNames)));
    addMember(out, "parameterX", makeNumber(tree->parameterX));
    addMember(out, "parameterY", makeNumber(tree->parameterY));
    addMember(out, "synchronizePhase", makeBool(tree->synchronizePhase));
    addMember(out, "samples", animationBlendSamplesJson(tree->samples));
    return true;
}

bool validateAnimationLOD(const JsonValue& values, const hbn::asset::AssetService* assets,
                          Issue* issue) {
    (void)assets;
    if (!validateFields(values,
                        {"enabled", "fullRateDistance", "halfRateDistance", "lowRateDistance",
                         "cullDistance", "maxUpdateStride"},
                        "AnimationLOD", issue)) {
        return false;
    }
    hbn::AnimationLOD lod;
    std::uint32_t maxStride = lod.maxUpdateStride;
    if (!readBool(values, "enabled", lod.enabled, false, "AnimationLOD.enabled", issue) ||
        !readFloat(values, "fullRateDistance", lod.fullRateDistance,
                   "AnimationLOD.fullRateDistance", issue) ||
        !readFloat(values, "halfRateDistance", lod.halfRateDistance,
                   "AnimationLOD.halfRateDistance", issue) ||
        !readFloat(values, "lowRateDistance", lod.lowRateDistance, "AnimationLOD.lowRateDistance",
                   issue) ||
        !readFloat(values, "cullDistance", lod.cullDistance, "AnimationLOD.cullDistance", issue) ||
        !readU32(values, "maxUpdateStride", maxStride, false, "AnimationLOD.maxUpdateStride",
                 issue)) {
        return false;
    }
    if (lod.fullRateDistance < 0.0F || lod.halfRateDistance < lod.fullRateDistance ||
        lod.lowRateDistance < lod.halfRateDistance || lod.cullDistance < lod.lowRateDistance ||
        maxStride < 1U || maxStride > 255U) {
        setIssue(issue, "invalid_argument", "AnimationLOD distances/stride is invalid");
        return false;
    }
    return true;
}

bool setAnimationLOD(entt::registry& registry, const entt::entity entity, const JsonValue& values,
                     const hbn::asset::AssetService* assets, Issue* issue) {
    if (!validateAnimationLOD(values, assets, issue)) {
        return false;
    }
    hbn::AnimationLOD& lod = registry.get_or_emplace<hbn::AnimationLOD>(entity);
    static_cast<void>(
        readBool(values, "enabled", lod.enabled, false, "AnimationLOD.enabled", issue));
    static_cast<void>(readFloat(values, "fullRateDistance", lod.fullRateDistance,
                                "AnimationLOD.fullRateDistance", issue));
    static_cast<void>(readFloat(values, "halfRateDistance", lod.halfRateDistance,
                                "AnimationLOD.halfRateDistance", issue));
    static_cast<void>(readFloat(values, "lowRateDistance", lod.lowRateDistance,
                                "AnimationLOD.lowRateDistance", issue));
    static_cast<void>(
        readFloat(values, "cullDistance", lod.cullDistance, "AnimationLOD.cullDistance", issue));
    std::uint32_t maxStride = lod.maxUpdateStride;
    static_cast<void>(readU32(values, "maxUpdateStride", maxStride, false,
                              "AnimationLOD.maxUpdateStride", issue));
    lod.maxUpdateStride = static_cast<std::uint8_t>(maxStride);
    return true;
}

bool getAnimationLOD(const entt::registry& registry, const entt::entity entity, JsonValue& out,
                     Issue* issue) {
    const auto* lod = registry.try_get<hbn::AnimationLOD>(entity);
    if (lod == nullptr) {
        setIssue(issue, "not_found", "component not found: AnimationLOD");
        return false;
    }
    out = makeObject();
    addMember(out, "enabled", makeBool(lod->enabled));
    addMember(out, "fullRateDistance", makeNumber(lod->fullRateDistance));
    addMember(out, "halfRateDistance", makeNumber(lod->halfRateDistance));
    addMember(out, "lowRateDistance", makeNumber(lod->lowRateDistance));
    addMember(out, "cullDistance", makeNumber(lod->cullDistance));
    addMember(out, "maxUpdateStride", makeNumber(lod->maxUpdateStride));
    return true;
}

bool validateAnimationRig(const JsonValue& values, const hbn::asset::AssetService* assets,
                          Issue* issue) {
    (void)assets;
    if (!validateFields(values, {"bones"}, "AnimationRig", issue)) {
        return false;
    }
    if (const JsonValue* bones = values.Find("bones")) {
        std::vector<hbn::AnimationBoneBinding> parsed;
        if (!readAnimationRigBindings(*bones, parsed, "AnimationRig.bones", issue)) {
            return false;
        }
    }
    return true;
}

bool setAnimationRig(entt::registry& registry, const entt::entity entity, const JsonValue& values,
                     const hbn::asset::AssetService* assets, Issue* issue) {
    if (!validateAnimationRig(values, assets, issue)) {
        return false;
    }
    hbn::AnimationRig& rig = registry.get_or_emplace<hbn::AnimationRig>(entity);
    if (const JsonValue* bones = values.Find("bones")) {
        static_cast<void>(readAnimationRigBindings(*bones, rig.bones, "AnimationRig.bones", issue));
    }
    return true;
}

bool getAnimationRig(const entt::registry& registry, const entt::entity entity, JsonValue& out,
                     Issue* issue) {
    const auto* rig = registry.try_get<hbn::AnimationRig>(entity);
    if (rig == nullptr) {
        setIssue(issue, "not_found", "component not found: AnimationRig");
        return false;
    }
    out = makeObject();
    addMember(out, "bones", animationRigJson(rig->bones));
    return true;
}

bool validateAnimationFootIK(const JsonValue& values, const hbn::asset::AssetService* assets,
                             Issue* issue) {
    (void)assets;
    if (!validateFields(values,
                        {"enabled", "left", "right", "useGroundQuery", "groundLayerMask",
                         "maxStepHeight", "footOffset", "hipOffset", "weight"},
                        "AnimationFootIK", issue)) {
        return false;
    }
    hbn::AnimationFootIK foot;
    if (!readBool(values, "enabled", foot.enabled, false, "AnimationFootIK.enabled", issue) ||
        !readBool(values, "useGroundQuery", foot.useGroundQuery, false,
                  "AnimationFootIK.useGroundQuery", issue) ||
        !readU32(values, "groundLayerMask", foot.groundLayerMask, false,
                 "AnimationFootIK.groundLayerMask", issue) ||
        !readFloat(values, "maxStepHeight", foot.maxStepHeight, "AnimationFootIK.maxStepHeight",
                   issue) ||
        !readFloat(values, "footOffset", foot.footOffset, "AnimationFootIK.footOffset", issue) ||
        !readFloat(values, "hipOffset", foot.hipOffset, "AnimationFootIK.hipOffset", issue) ||
        !readFloat(values, "weight", foot.weight, "AnimationFootIK.weight", issue)) {
        return false;
    }
    if (const JsonValue* left = values.Find("left")) {
        if (!readAnimationTarget(*left, foot.left, "AnimationFootIK.left", issue)) {
            return false;
        }
    }
    if (const JsonValue* right = values.Find("right")) {
        if (!readAnimationTarget(*right, foot.right, "AnimationFootIK.right", issue)) {
            return false;
        }
    }
    if (foot.maxStepHeight < 0.0F || foot.footOffset < 0.0F || foot.hipOffset < 0.0F ||
        foot.weight < 0.0F || foot.weight > 1.0F) {
        setIssue(issue, "invalid_argument", "AnimationFootIK values are invalid");
        return false;
    }
    return true;
}

bool setAnimationFootIK(entt::registry& registry, const entt::entity entity,
                        const JsonValue& values, const hbn::asset::AssetService* assets,
                        Issue* issue) {
    if (!validateAnimationFootIK(values, assets, issue)) {
        return false;
    }
    hbn::AnimationFootIK& foot = registry.get_or_emplace<hbn::AnimationFootIK>(entity);
    static_cast<void>(
        readBool(values, "enabled", foot.enabled, false, "AnimationFootIK.enabled", issue));
    static_cast<void>(readBool(values, "useGroundQuery", foot.useGroundQuery, false,
                               "AnimationFootIK.useGroundQuery", issue));
    static_cast<void>(readU32(values, "groundLayerMask", foot.groundLayerMask, false,
                              "AnimationFootIK.groundLayerMask", issue));
    static_cast<void>(readFloat(values, "maxStepHeight", foot.maxStepHeight,
                                "AnimationFootIK.maxStepHeight", issue));
    static_cast<void>(
        readFloat(values, "footOffset", foot.footOffset, "AnimationFootIK.footOffset", issue));
    static_cast<void>(
        readFloat(values, "hipOffset", foot.hipOffset, "AnimationFootIK.hipOffset", issue));
    static_cast<void>(readFloat(values, "weight", foot.weight, "AnimationFootIK.weight", issue));
    if (const JsonValue* left = values.Find("left")) {
        static_cast<void>(readAnimationTarget(*left, foot.left, "AnimationFootIK.left", issue));
    }
    if (const JsonValue* right = values.Find("right")) {
        static_cast<void>(readAnimationTarget(*right, foot.right, "AnimationFootIK.right", issue));
    }
    return true;
}

bool getAnimationFootIK(const entt::registry& registry, const entt::entity entity, JsonValue& out,
                        Issue* issue) {
    const auto* foot = registry.try_get<hbn::AnimationFootIK>(entity);
    if (foot == nullptr) {
        setIssue(issue, "not_found", "component not found: AnimationFootIK");
        return false;
    }
    out = makeObject();
    addMember(out, "enabled", makeBool(foot->enabled));
    addMember(out, "left", animationTargetJson(foot->left));
    addMember(out, "right", animationTargetJson(foot->right));
    addMember(out, "useGroundQuery", makeBool(foot->useGroundQuery));
    addMember(out, "groundLayerMask", makeNumber(foot->groundLayerMask));
    addMember(out, "maxStepHeight", makeNumber(foot->maxStepHeight));
    addMember(out, "footOffset", makeNumber(foot->footOffset));
    addMember(out, "hipOffset", makeNumber(foot->hipOffset));
    addMember(out, "weight", makeNumber(foot->weight));
    return true;
}

bool validateAnimationHandIK(const JsonValue& values, const hbn::asset::AssetService* assets,
                             Issue* issue) {
    (void)assets;
    if (!validateFields(values, {"enabled", "left", "right", "weight"}, "AnimationHandIK", issue)) {
        return false;
    }
    hbn::AnimationHandIK hand;
    if (!readBool(values, "enabled", hand.enabled, false, "AnimationHandIK.enabled", issue) ||
        !readFloat(values, "weight", hand.weight, "AnimationHandIK.weight", issue)) {
        return false;
    }
    if (const JsonValue* left = values.Find("left")) {
        if (!readAnimationTarget(*left, hand.left, "AnimationHandIK.left", issue)) {
            return false;
        }
    }
    if (const JsonValue* right = values.Find("right")) {
        if (!readAnimationTarget(*right, hand.right, "AnimationHandIK.right", issue)) {
            return false;
        }
    }
    if (hand.weight < 0.0F || hand.weight > 1.0F) {
        setIssue(issue, "invalid_argument", "AnimationHandIK.weight must be in [0, 1]");
        return false;
    }
    return true;
}

bool setAnimationHandIK(entt::registry& registry, const entt::entity entity,
                        const JsonValue& values, const hbn::asset::AssetService* assets,
                        Issue* issue) {
    if (!validateAnimationHandIK(values, assets, issue)) {
        return false;
    }
    hbn::AnimationHandIK& hand = registry.get_or_emplace<hbn::AnimationHandIK>(entity);
    static_cast<void>(
        readBool(values, "enabled", hand.enabled, false, "AnimationHandIK.enabled", issue));
    static_cast<void>(readFloat(values, "weight", hand.weight, "AnimationHandIK.weight", issue));
    if (const JsonValue* left = values.Find("left")) {
        static_cast<void>(readAnimationTarget(*left, hand.left, "AnimationHandIK.left", issue));
    }
    if (const JsonValue* right = values.Find("right")) {
        static_cast<void>(readAnimationTarget(*right, hand.right, "AnimationHandIK.right", issue));
    }
    return true;
}

bool getAnimationHandIK(const entt::registry& registry, const entt::entity entity, JsonValue& out,
                        Issue* issue) {
    const auto* hand = registry.try_get<hbn::AnimationHandIK>(entity);
    if (hand == nullptr) {
        setIssue(issue, "not_found", "component not found: AnimationHandIK");
        return false;
    }
    out = makeObject();
    addMember(out, "enabled", makeBool(hand->enabled));
    addMember(out, "left", animationTargetJson(hand->left));
    addMember(out, "right", animationTargetJson(hand->right));
    addMember(out, "weight", makeNumber(hand->weight));
    return true;
}

bool validateAnimationLookAtIK(const JsonValue& values, const hbn::asset::AssetService* assets,
                               Issue* issue) {
    (void)assets;
    if (!validateFields(values,
                        {"enabled", "target", "bodyWeight", "headWeight", "eyesWeight",
                         "clampWeight", "maxYawDegrees", "maxPitchDegrees"},
                        "AnimationLookAtIK", issue)) {
        return false;
    }
    hbn::AnimationLookAtIK lookAt;
    if (!readBool(values, "enabled", lookAt.enabled, false, "AnimationLookAtIK.enabled", issue) ||
        !readFloat(values, "bodyWeight", lookAt.bodyWeight, "AnimationLookAtIK.bodyWeight",
                   issue) ||
        !readFloat(values, "headWeight", lookAt.headWeight, "AnimationLookAtIK.headWeight",
                   issue) ||
        !readFloat(values, "eyesWeight", lookAt.eyesWeight, "AnimationLookAtIK.eyesWeight",
                   issue) ||
        !readFloat(values, "clampWeight", lookAt.clampWeight, "AnimationLookAtIK.clampWeight",
                   issue) ||
        !readFloat(values, "maxYawDegrees", lookAt.maxYawDegrees, "AnimationLookAtIK.maxYawDegrees",
                   issue) ||
        !readFloat(values, "maxPitchDegrees", lookAt.maxPitchDegrees,
                   "AnimationLookAtIK.maxPitchDegrees", issue)) {
        return false;
    }
    if (const JsonValue* target = values.Find("target")) {
        if (!readAnimationTarget(*target, lookAt.target, "AnimationLookAtIK.target", issue)) {
            return false;
        }
    }
    const auto inUnitRange = [](const float value) { return value >= 0.0F && value <= 1.0F; };
    if (!inUnitRange(lookAt.bodyWeight) || !inUnitRange(lookAt.headWeight) ||
        !inUnitRange(lookAt.eyesWeight) || !inUnitRange(lookAt.clampWeight) ||
        lookAt.maxYawDegrees < 0.0F || lookAt.maxPitchDegrees < 0.0F) {
        setIssue(issue, "invalid_argument", "AnimationLookAtIK values are invalid");
        return false;
    }
    return true;
}

bool setAnimationLookAtIK(entt::registry& registry, const entt::entity entity,
                          const JsonValue& values, const hbn::asset::AssetService* assets,
                          Issue* issue) {
    if (!validateAnimationLookAtIK(values, assets, issue)) {
        return false;
    }
    hbn::AnimationLookAtIK& lookAt = registry.get_or_emplace<hbn::AnimationLookAtIK>(entity);
    static_cast<void>(
        readBool(values, "enabled", lookAt.enabled, false, "AnimationLookAtIK.enabled", issue));
    static_cast<void>(
        readFloat(values, "bodyWeight", lookAt.bodyWeight, "AnimationLookAtIK.bodyWeight", issue));
    static_cast<void>(
        readFloat(values, "headWeight", lookAt.headWeight, "AnimationLookAtIK.headWeight", issue));
    static_cast<void>(
        readFloat(values, "eyesWeight", lookAt.eyesWeight, "AnimationLookAtIK.eyesWeight", issue));
    static_cast<void>(readFloat(values, "clampWeight", lookAt.clampWeight,
                                "AnimationLookAtIK.clampWeight", issue));
    static_cast<void>(readFloat(values, "maxYawDegrees", lookAt.maxYawDegrees,
                                "AnimationLookAtIK.maxYawDegrees", issue));
    static_cast<void>(readFloat(values, "maxPitchDegrees", lookAt.maxPitchDegrees,
                                "AnimationLookAtIK.maxPitchDegrees", issue));
    if (const JsonValue* target = values.Find("target")) {
        static_cast<void>(
            readAnimationTarget(*target, lookAt.target, "AnimationLookAtIK.target", issue));
    }
    return true;
}

bool getAnimationLookAtIK(const entt::registry& registry, const entt::entity entity, JsonValue& out,
                          Issue* issue) {
    const auto* lookAt = registry.try_get<hbn::AnimationLookAtIK>(entity);
    if (lookAt == nullptr) {
        setIssue(issue, "not_found", "component not found: AnimationLookAtIK");
        return false;
    }
    out = makeObject();
    addMember(out, "enabled", makeBool(lookAt->enabled));
    addMember(out, "target", animationTargetJson(lookAt->target));
    addMember(out, "bodyWeight", makeNumber(lookAt->bodyWeight));
    addMember(out, "headWeight", makeNumber(lookAt->headWeight));
    addMember(out, "eyesWeight", makeNumber(lookAt->eyesWeight));
    addMember(out, "clampWeight", makeNumber(lookAt->clampWeight));
    addMember(out, "maxYawDegrees", makeNumber(lookAt->maxYawDegrees));
    addMember(out, "maxPitchDegrees", makeNumber(lookAt->maxPitchDegrees));
    return true;
}

bool validateMorphWeights(const JsonValue& values, const hbn::asset::AssetService* assets,
                          Issue* issue) {
    (void)assets;
    if (!validateFields(values, {"weights", "targetNames"}, "MorphWeights", issue)) {
        return false;
    }
    std::vector<float> weights;
    std::vector<std::string> names;
    if (const JsonValue* value = values.Find("weights")) {
        if (!readFloatArray(*value, weights, "MorphWeights.weights", issue)) {
            return false;
        }
    }
    if (const JsonValue* value = values.Find("targetNames")) {
        if (!readStringArray(*value, names, "MorphWeights.targetNames", issue)) {
            return false;
        }
    }
    if (!weights.empty() && !names.empty() && weights.size() != names.size()) {
        setIssue(issue, "invalid_argument", "MorphWeights weights/targetNames length mismatch");
        return false;
    }
    return true;
}

bool setMorphWeights(entt::registry& registry, const entt::entity entity, const JsonValue& values,
                     const hbn::asset::AssetService* assets, Issue* issue) {
    if (!validateMorphWeights(values, assets, issue)) {
        return false;
    }
    hbn::MorphWeights& morph = registry.get_or_emplace<hbn::MorphWeights>(entity);
    if (const JsonValue* weights = values.Find("weights")) {
        static_cast<void>(readFloatArray(*weights, morph.weights, "MorphWeights.weights", issue));
    }
    if (const JsonValue* names = values.Find("targetNames")) {
        static_cast<void>(
            readStringArray(*names, morph.targetNames, "MorphWeights.targetNames", issue));
    }
    return true;
}

bool getMorphWeights(const entt::registry& registry, const entt::entity entity, JsonValue& out,
                     Issue* issue) {
    const auto* morph = registry.try_get<hbn::MorphWeights>(entity);
    if (morph == nullptr) {
        setIssue(issue, "not_found", "component not found: MorphWeights");
        return false;
    }
    out = makeObject();
    addMember(out, "weights", floatArrayJson(morph->weights));
    addMember(out, "targetNames", stringArrayJson(morph->targetNames));
    return true;
}

bool validatePrefabSource(const JsonValue& values, const hbn::asset::AssetService* assets,
                          Issue* issue) {
    if (!validateFields(values, {"guid", "sourceId", "root"}, "PrefabSource", issue)) {
        return false;
    }
    if (const JsonValue* guid = values.Find("guid")) {
        hbn::asset::AssetGuid parsed;
        if (!readAssetGuid(*guid, assets, parsed, "PrefabSource.guid", issue)) {
            return false;
        }
    }
    hbn::PersistentId sourceId;
    bool present = false;
    if (!readId(values, "sourceId", sourceId, false, present, "PrefabSource.sourceId", issue)) {
        return false;
    }
    bool root = false;
    return readBool(values, "root", root, false, "PrefabSource.root", issue);
}

bool setPrefabSource(entt::registry& registry, const entt::entity entity, const JsonValue& values,
                     const hbn::asset::AssetService* assets, Issue* issue) {
    if (!validatePrefabSource(values, assets, issue)) {
        return false;
    }
    hbn::PrefabSource& source = registry.get_or_emplace<hbn::PrefabSource>(entity);
    if (const JsonValue* guid = values.Find("guid")) {
        static_cast<void>(readAssetGuid(*guid, assets, source.guid, "PrefabSource.guid", issue));
    }
    bool present = false;
    static_cast<void>(readId(values, "sourceId", source.sourceId, false, present,
                             "PrefabSource.sourceId", issue));
    static_cast<void>(readBool(values, "root", source.root, false, "PrefabSource.root", issue));
    return true;
}

bool getPrefabSource(const entt::registry& registry, const entt::entity entity, JsonValue& out,
                     Issue* issue) {
    const auto* source = registry.try_get<hbn::PrefabSource>(entity);
    if (source == nullptr) {
        setIssue(issue, "not_found", "component not found: PrefabSource");
        return false;
    }
    out = makeObject();
    addMember(out, "guid", assetGuidJson(source->guid));
    addMember(out, "sourceId", makeNumber(static_cast<double>(source->sourceId.value)));
    addMember(out, "root", makeBool(source->root));
    return true;
}

bool validateNavAgent(const JsonValue& values, const hbn::asset::AssetService* assets,
                      Issue* issue) {
    (void)assets;
    if (!validateFields(values,
                        {"agentType", "radius", "height", "speed", "acceleration", "angularSpeed",
                         "stoppingDistance", "areaMask", "avoidance", "enabled", "destination",
                         "destinationSet"},
                        "NavAgent", issue)) {
        return false;
    }
    hbn::NavAgent agent;
    if (!readU32(values, "agentType", agent.agentType, false, "NavAgent.agentType", issue) ||
        !readFloat(values, "radius", agent.radius, "NavAgent.radius", issue) ||
        !readFloat(values, "height", agent.height, "NavAgent.height", issue) ||
        !readFloat(values, "speed", agent.speed, "NavAgent.speed", issue) ||
        !readFloat(values, "acceleration", agent.acceleration, "NavAgent.acceleration", issue) ||
        !readFloat(values, "angularSpeed", agent.angularSpeed, "NavAgent.angularSpeed", issue) ||
        !readFloat(values, "stoppingDistance", agent.stoppingDistance, "NavAgent.stoppingDistance",
                   issue) ||
        !readU32(values, "areaMask", agent.areaMask, false, "NavAgent.areaMask", issue) ||
        !readEnum(values, "avoidance", kNavAgentAvoidanceNames, agent.avoidance, false,
                  "NavAgent.avoidance", issue) ||
        !readBool(values, "enabled", agent.enabled, false, "NavAgent.enabled", issue) ||
        !readBool(values, "destinationSet", agent.destinationSet, false, "NavAgent.destinationSet",
                  issue)) {
        return false;
    }
    if (const JsonValue* destination = values.Find("destination")) {
        if (!readVec3(*destination, "NavAgent.destination", agent.destination, issue)) {
            return false;
        }
    }
    if (agent.radius < 0.0F || agent.height < 0.0F || agent.speed < 0.0F ||
        agent.acceleration < 0.0F || agent.angularSpeed < 0.0F || agent.stoppingDistance < 0.0F) {
        setIssue(issue, "invalid_argument", "NavAgent dimensions/speeds are invalid");
        return false;
    }
    return true;
}

bool setNavAgent(entt::registry& registry, const entt::entity entity, const JsonValue& values,
                 const hbn::asset::AssetService* assets, Issue* issue) {
    if (!validateNavAgent(values, assets, issue)) {
        return false;
    }
    hbn::NavAgent& agent = registry.get_or_emplace<hbn::NavAgent>(entity);
    static_cast<void>(
        readU32(values, "agentType", agent.agentType, false, "NavAgent.agentType", issue));
    static_cast<void>(readFloat(values, "radius", agent.radius, "NavAgent.radius", issue));
    static_cast<void>(readFloat(values, "height", agent.height, "NavAgent.height", issue));
    static_cast<void>(readFloat(values, "speed", agent.speed, "NavAgent.speed", issue));
    static_cast<void>(
        readFloat(values, "acceleration", agent.acceleration, "NavAgent.acceleration", issue));
    static_cast<void>(
        readFloat(values, "angularSpeed", agent.angularSpeed, "NavAgent.angularSpeed", issue));
    static_cast<void>(readFloat(values, "stoppingDistance", agent.stoppingDistance,
                                "NavAgent.stoppingDistance", issue));
    static_cast<void>(
        readU32(values, "areaMask", agent.areaMask, false, "NavAgent.areaMask", issue));
    static_cast<void>(readEnum(values, "avoidance", kNavAgentAvoidanceNames, agent.avoidance, false,
                               "NavAgent.avoidance", issue));
    static_cast<void>(readBool(values, "enabled", agent.enabled, false, "NavAgent.enabled", issue));
    static_cast<void>(readBool(values, "destinationSet", agent.destinationSet, false,
                               "NavAgent.destinationSet", issue));
    if (const JsonValue* destination = values.Find("destination")) {
        static_cast<void>(readVec3(*destination, "NavAgent.destination", agent.destination, issue));
    }
    return true;
}

bool getNavAgent(const entt::registry& registry, const entt::entity entity, JsonValue& out,
                 Issue* issue) {
    const auto* agent = registry.try_get<hbn::NavAgent>(entity);
    if (agent == nullptr) {
        setIssue(issue, "not_found", "component not found: NavAgent");
        return false;
    }
    out = makeObject();
    addMember(out, "agentType", makeNumber(agent->agentType));
    addMember(out, "radius", makeNumber(agent->radius));
    addMember(out, "height", makeNumber(agent->height));
    addMember(out, "speed", makeNumber(agent->speed));
    addMember(out, "acceleration", makeNumber(agent->acceleration));
    addMember(out, "angularSpeed", makeNumber(agent->angularSpeed));
    addMember(out, "stoppingDistance", makeNumber(agent->stoppingDistance));
    addMember(out, "areaMask", makeNumber(agent->areaMask));
    addMember(out, "avoidance", makeString(enumName(agent->avoidance, kNavAgentAvoidanceNames)));
    addMember(out, "enabled", makeBool(agent->enabled));
    addMember(out, "destination", vec3Json(agent->destination));
    addMember(out, "destinationSet", makeBool(agent->destinationSet));
    return true;
}

bool validateNavMeshVolume(const JsonValue& values, const hbn::asset::AssetService* assets,
                           Issue* issue) {
    (void)assets;
    if (!validateFields(values,
                        {"center", "extents", "agentType", "area", "includeLayers", "excludeLayers",
                         "source", "enabled"},
                        "NavMeshVolume", issue)) {
        return false;
    }
    hbn::NavMeshVolume volume;
    std::uint32_t area = volume.area;
    if (!readU32(values, "agentType", volume.agentType, false, "NavMeshVolume.agentType", issue) ||
        !readU32(values, "area", area, false, "NavMeshVolume.area", issue) ||
        !readU32(values, "includeLayers", volume.includeLayers, false,
                 "NavMeshVolume.includeLayers", issue) ||
        !readU32(values, "excludeLayers", volume.excludeLayers, false,
                 "NavMeshVolume.excludeLayers", issue) ||
        !readEnum(values, "source", kNavMeshVolumeSourceNames, volume.source, false,
                  "NavMeshVolume.source", issue) ||
        !readBool(values, "enabled", volume.enabled, false, "NavMeshVolume.enabled", issue)) {
        return false;
    }
    volume.area = static_cast<std::uint8_t>(area);
    if (const JsonValue* center = values.Find("center")) {
        if (!readVec3(*center, "NavMeshVolume.center", volume.center, issue)) {
            return false;
        }
    }
    if (const JsonValue* extents = values.Find("extents")) {
        if (!readVec3(*extents, "NavMeshVolume.extents", volume.extents, issue)) {
            return false;
        }
    }
    if (area > 255U || volume.extents.x < 0.0F || volume.extents.y < 0.0F ||
        volume.extents.z < 0.0F) {
        setIssue(issue, "invalid_argument", "NavMeshVolume area/extents is invalid");
        return false;
    }
    return true;
}

bool setNavMeshVolume(entt::registry& registry, const entt::entity entity, const JsonValue& values,
                      const hbn::asset::AssetService* assets, Issue* issue) {
    if (!validateNavMeshVolume(values, assets, issue)) {
        return false;
    }
    hbn::NavMeshVolume& volume = registry.get_or_emplace<hbn::NavMeshVolume>(entity);
    static_cast<void>(
        readU32(values, "agentType", volume.agentType, false, "NavMeshVolume.agentType", issue));
    std::uint32_t area = volume.area;
    static_cast<void>(readU32(values, "area", area, false, "NavMeshVolume.area", issue));
    volume.area = static_cast<std::uint8_t>(area);
    static_cast<void>(readU32(values, "includeLayers", volume.includeLayers, false,
                              "NavMeshVolume.includeLayers", issue));
    static_cast<void>(readU32(values, "excludeLayers", volume.excludeLayers, false,
                              "NavMeshVolume.excludeLayers", issue));
    static_cast<void>(readEnum(values, "source", kNavMeshVolumeSourceNames, volume.source, false,
                               "NavMeshVolume.source", issue));
    static_cast<void>(
        readBool(values, "enabled", volume.enabled, false, "NavMeshVolume.enabled", issue));
    if (const JsonValue* center = values.Find("center")) {
        static_cast<void>(readVec3(*center, "NavMeshVolume.center", volume.center, issue));
    }
    if (const JsonValue* extents = values.Find("extents")) {
        static_cast<void>(readVec3(*extents, "NavMeshVolume.extents", volume.extents, issue));
    }
    return true;
}

bool getNavMeshVolume(const entt::registry& registry, const entt::entity entity, JsonValue& out,
                      Issue* issue) {
    const auto* volume = registry.try_get<hbn::NavMeshVolume>(entity);
    if (volume == nullptr) {
        setIssue(issue, "not_found", "component not found: NavMeshVolume");
        return false;
    }
    out = makeObject();
    addMember(out, "center", vec3Json(volume->center));
    addMember(out, "extents", vec3Json(volume->extents));
    addMember(out, "agentType", makeNumber(volume->agentType));
    addMember(out, "area", makeNumber(volume->area));
    addMember(out, "includeLayers", makeNumber(volume->includeLayers));
    addMember(out, "excludeLayers", makeNumber(volume->excludeLayers));
    addMember(out, "source", makeString(enumName(volume->source, kNavMeshVolumeSourceNames)));
    addMember(out, "enabled", makeBool(volume->enabled));
    return true;
}

bool readBlackboardValue(const JsonValue& value, hbn::BlackboardValue& out,
                         const std::string_view field, Issue* issue) {
    if (!value.IsObject()) {
        setIssue(issue, "invalid_argument", std::string(field) + " must be an object");
        return false;
    }
    if (!validateFields(value, {"name", "type", "value"}, field, issue)) {
        return false;
    }
    if (!readString(value, "name", out.name, true, fieldName(field, "name"), issue) ||
        !readEnum(value, "type", kBlackboardValueTypeNames, out.type, true,
                  fieldName(field, "type"), issue)) {
        return false;
    }
    if (out.name.empty()) {
        setIssue(issue, "invalid_argument", fieldName(field, "name") + " must not be empty");
        return false;
    }
    const JsonValue* entry = value.Find("value");
    if (entry == nullptr) {
        return true;
    }
    switch (out.type) {
    case hbn::BlackboardValueType::Bool:
        return readBool(value, "value", out.boolValue, true, fieldName(field, "value"), issue);
    case hbn::BlackboardValueType::Int: {
        if (!entry->IsNumber() || !std::isfinite(entry->number_value) ||
            std::floor(entry->number_value) != entry->number_value ||
            entry->number_value < -9007199254740991.0 || entry->number_value > 9007199254740991.0) {
            setIssue(issue, "invalid_argument", fieldName(field, "value") + " must be an integer");
            return false;
        }
        out.intValue = static_cast<std::int64_t>(entry->number_value);
        return true;
    }
    case hbn::BlackboardValueType::Float: {
        double number = 0.0;
        if (!readFiniteNumber(*entry, fieldName(field, "value"), number, issue)) {
            return false;
        }
        out.floatValue = static_cast<float>(number);
        return true;
    }
    case hbn::BlackboardValueType::String:
        return readString(value, "value", out.stringValue, true, fieldName(field, "value"), issue);
    case hbn::BlackboardValueType::Vec3:
        return readVec3(*entry, fieldName(field, "value"), out.vec3Value, issue);
    }
    return false;
}

JsonValue blackboardValueJson(const hbn::BlackboardValue& value) {
    JsonValue object = makeObject();
    addMember(object, "name", makeString(value.name));
    addMember(object, "type", makeString(enumName(value.type, kBlackboardValueTypeNames)));
    switch (value.type) {
    case hbn::BlackboardValueType::Bool:
        addMember(object, "value", makeBool(value.boolValue));
        break;
    case hbn::BlackboardValueType::Int:
        addMember(object, "value", makeNumber(static_cast<double>(value.intValue)));
        break;
    case hbn::BlackboardValueType::Float:
        addMember(object, "value", makeNumber(value.floatValue));
        break;
    case hbn::BlackboardValueType::String:
        addMember(object, "value", makeString(value.stringValue));
        break;
    case hbn::BlackboardValueType::Vec3:
        addMember(object, "value", vec3Json(value.vec3Value));
        break;
    }
    return object;
}

bool readBlackboard(const JsonValue& value, std::vector<hbn::BlackboardValue>& out,
                    const std::string_view field, Issue* issue) {
    if (!value.IsArray()) {
        setIssue(issue, "invalid_argument", std::string(field) + " must be an array");
        return false;
    }
    out.clear();
    out.reserve(value.array_value.size());
    for (std::size_t index = 0; index < value.array_value.size(); ++index) {
        hbn::BlackboardValue entry;
        if (!readBlackboardValue(value.array_value[index], entry,
                                 fieldName(field, std::to_string(index)), issue)) {
            return false;
        }
        out.push_back(std::move(entry));
    }
    return true;
}

JsonValue blackboardJson(const std::vector<hbn::BlackboardValue>& values) {
    JsonValue array = makeArray();
    for (const hbn::BlackboardValue& value : values) {
        addElement(array, blackboardValueJson(value));
    }
    return array;
}

bool validateBehaviorTreeAgent(const JsonValue& values, const hbn::asset::AssetService* assets,
                               Issue* issue) {
    if (!validateFields(values, {"asset", "tickInterval", "enabled", "blackboard"},
                        "BehaviorTreeAgent", issue)) {
        return false;
    }
    if (const JsonValue* asset = values.Find("asset")) {
        hbn::asset::AssetGuid guid;
        if (!readAssetGuid(*asset, assets, guid, "BehaviorTreeAgent.asset", issue)) {
            return false;
        }
    }
    hbn::BehaviorTreeAgent agent;
    if (!readFloat(values, "tickInterval", agent.tickInterval, "BehaviorTreeAgent.tickInterval",
                   issue) ||
        !readBool(values, "enabled", agent.enabled, false, "BehaviorTreeAgent.enabled", issue)) {
        return false;
    }
    if (const JsonValue* blackboard = values.Find("blackboard")) {
        std::vector<hbn::BlackboardValue> parsed;
        if (!readBlackboard(*blackboard, parsed, "BehaviorTreeAgent.blackboard", issue)) {
            return false;
        }
    }
    if (!(agent.tickInterval > 0.0F)) {
        setIssue(issue, "invalid_argument", "BehaviorTreeAgent.tickInterval must be positive");
        return false;
    }
    return true;
}

bool setBehaviorTreeAgent(entt::registry& registry, const entt::entity entity,
                          const JsonValue& values, const hbn::asset::AssetService* assets,
                          Issue* issue) {
    if (!validateBehaviorTreeAgent(values, assets, issue)) {
        return false;
    }
    hbn::BehaviorTreeAgent& agent = registry.get_or_emplace<hbn::BehaviorTreeAgent>(entity);
    if (const JsonValue* asset = values.Find("asset")) {
        static_cast<void>(
            readAssetGuid(*asset, assets, agent.asset, "BehaviorTreeAgent.asset", issue));
    }
    static_cast<void>(readFloat(values, "tickInterval", agent.tickInterval,
                                "BehaviorTreeAgent.tickInterval", issue));
    static_cast<void>(
        readBool(values, "enabled", agent.enabled, false, "BehaviorTreeAgent.enabled", issue));
    if (const JsonValue* blackboard = values.Find("blackboard")) {
        static_cast<void>(
            readBlackboard(*blackboard, agent.blackboard, "BehaviorTreeAgent.blackboard", issue));
    }
    return true;
}

bool getBehaviorTreeAgent(const entt::registry& registry, const entt::entity entity, JsonValue& out,
                          Issue* issue) {
    const auto* agent = registry.try_get<hbn::BehaviorTreeAgent>(entity);
    if (agent == nullptr) {
        setIssue(issue, "not_found", "component not found: BehaviorTreeAgent");
        return false;
    }
    out = makeObject();
    addMember(out, "asset", assetGuidJson(agent->asset));
    addMember(out, "tickInterval", makeNumber(agent->tickInterval));
    addMember(out, "enabled", makeBool(agent->enabled));
    addMember(out, "blackboard", blackboardJson(agent->blackboard));
    return true;
}

bool validateTimelinePlayerConfig(const JsonValue& values, const hbn::asset::AssetService* assets,
                                  Issue* issue) {
    if (!validateFields(values, {"asset", "loop", "speed", "bindings", "startTime"},
                        "TimelinePlayerConfig", issue)) {
        return false;
    }
    if (const JsonValue* asset = values.Find("asset")) {
        hbn::asset::AssetGuid guid;
        if (!readAssetGuid(*asset, assets, guid, "TimelinePlayerConfig.asset", issue)) {
            return false;
        }
    }
    hbn::TimelinePlayerConfig config;
    if (!readBool(values, "loop", config.loop, false, "TimelinePlayerConfig.loop", issue) ||
        !readFloat(values, "speed", config.speed, "TimelinePlayerConfig.speed", issue)) {
        return false;
    }
    if (const JsonValue* bindings = values.Find("bindings")) {
        std::vector<hbn::PersistentId> parsed;
        if (!readIdArray(*bindings, parsed, "TimelinePlayerConfig.bindings", issue)) {
            return false;
        }
    }
    if (const JsonValue* startTime = values.Find("startTime")) {
        if (!readFiniteNumber(*startTime, "TimelinePlayerConfig.startTime", config.startTime,
                              issue)) {
            return false;
        }
    }
    if (!(config.speed >= 0.0F) || config.startTime < 0.0) {
        setIssue(issue, "invalid_argument", "TimelinePlayerConfig speed/startTime is invalid");
        return false;
    }
    return true;
}

bool setTimelinePlayerConfig(entt::registry& registry, const entt::entity entity,
                             const JsonValue& values, const hbn::asset::AssetService* assets,
                             Issue* issue) {
    if (!validateTimelinePlayerConfig(values, assets, issue)) {
        return false;
    }
    hbn::TimelinePlayerConfig& config = registry.get_or_emplace<hbn::TimelinePlayerConfig>(entity);
    if (const JsonValue* asset = values.Find("asset")) {
        static_cast<void>(
            readAssetGuid(*asset, assets, config.asset, "TimelinePlayerConfig.asset", issue));
    }
    static_cast<void>(
        readBool(values, "loop", config.loop, false, "TimelinePlayerConfig.loop", issue));
    static_cast<void>(
        readFloat(values, "speed", config.speed, "TimelinePlayerConfig.speed", issue));
    if (const JsonValue* bindings = values.Find("bindings")) {
        static_cast<void>(
            readIdArray(*bindings, config.bindings, "TimelinePlayerConfig.bindings", issue));
    }
    if (const JsonValue* startTime = values.Find("startTime")) {
        static_cast<void>(readFiniteNumber(*startTime, "TimelinePlayerConfig.startTime",
                                           config.startTime, issue));
    }
    return true;
}

bool getTimelinePlayerConfig(const entt::registry& registry, const entt::entity entity,
                             JsonValue& out, Issue* issue) {
    const auto* config = registry.try_get<hbn::TimelinePlayerConfig>(entity);
    if (config == nullptr) {
        setIssue(issue, "not_found", "component not found: TimelinePlayerConfig");
        return false;
    }
    out = makeObject();
    addMember(out, "asset", assetGuidJson(config->asset));
    addMember(out, "loop", makeBool(config->loop));
    addMember(out, "speed", makeNumber(config->speed));
    addMember(out, "bindings", idArrayJson(config->bindings));
    addMember(out, "startTime", makeNumber(config->startTime));
    return true;
}

bool validateVideoPlayer(const JsonValue& values, const hbn::asset::AssetService* assets,
                         Issue* issue) {
    if (!validateFields(values,
                        {"asset", "assetPath", "playOnAwake", "paused", "loop", "muted",
                         "muteEmbeddedAudio", "volume", "playbackSpeed", "renderMode", "aspectMode",
                         "surfaceSize", "doubleSided", "receiveScenePostProcess", "subtitlePath",
                         "subtitlesEnabled", "sortingLayer", "sortingOrder", "rendererPriority"},
                        "VideoPlayer", issue)) {
        return false;
    }
    if (const JsonValue* asset = values.Find("asset")) {
        hbn::asset::AssetGuid guid;
        if (!readAssetGuid(*asset, assets, guid, "VideoPlayer.asset", issue)) {
            return false;
        }
    }
    hbn::VideoPlayer player;
    if (!readString(values, "assetPath", player.assetPath, false, "VideoPlayer.assetPath", issue) ||
        !readBool(values, "playOnAwake", player.playOnAwake, false, "VideoPlayer.playOnAwake",
                  issue) ||
        !readBool(values, "paused", player.paused, false, "VideoPlayer.paused", issue) ||
        !readBool(values, "loop", player.loop, false, "VideoPlayer.loop", issue) ||
        !readBool(values, "muted", player.muted, false, "VideoPlayer.muted", issue) ||
        !readBool(values, "muteEmbeddedAudio", player.muteEmbeddedAudio, false,
                  "VideoPlayer.muteEmbeddedAudio", issue) ||
        !readFloat(values, "volume", player.volume, "VideoPlayer.volume", issue) ||
        !readFloat(values, "playbackSpeed", player.playbackSpeed, "VideoPlayer.playbackSpeed",
                   issue) ||
        !readEnum(values, "renderMode", kVideoRenderModeNames, player.renderMode, false,
                  "VideoPlayer.renderMode", issue) ||
        !readEnum(values, "aspectMode", kVideoAspectModeNames, player.aspectMode, false,
                  "VideoPlayer.aspectMode", issue) ||
        !readBool(values, "doubleSided", player.doubleSided, false, "VideoPlayer.doubleSided",
                  issue) ||
        !readBool(values, "receiveScenePostProcess", player.receiveScenePostProcess, false,
                  "VideoPlayer.receiveScenePostProcess", issue) ||
        !readString(values, "subtitlePath", player.subtitlePath, false, "VideoPlayer.subtitlePath",
                    issue) ||
        !readBool(values, "subtitlesEnabled", player.subtitlesEnabled, false,
                  "VideoPlayer.subtitlesEnabled", issue) ||
        !readI32(values, "sortingLayer", player.sortingLayer, false, "VideoPlayer.sortingLayer",
                 issue) ||
        !readI32(values, "sortingOrder", player.sortingOrder, false, "VideoPlayer.sortingOrder",
                 issue) ||
        !readI32(values, "rendererPriority", player.rendererPriority, false,
                 "VideoPlayer.rendererPriority", issue)) {
        return false;
    }
    if (const JsonValue* surfaceSize = values.Find("surfaceSize")) {
        if (!readVec2(*surfaceSize, "VideoPlayer.surfaceSize", player.surfaceSize, issue)) {
            return false;
        }
    }
    if (player.volume < 0.0F || player.volume > 1.0F || !(player.playbackSpeed > 0.0F)) {
        setIssue(issue, "invalid_argument", "VideoPlayer volume/playbackSpeed is invalid");
        return false;
    }
    return true;
}

bool setVideoPlayer(entt::registry& registry, const entt::entity entity, const JsonValue& values,
                    const hbn::asset::AssetService* assets, Issue* issue) {
    if (!validateVideoPlayer(values, assets, issue)) {
        return false;
    }
    hbn::VideoPlayer& player = registry.get_or_emplace<hbn::VideoPlayer>(entity);
    if (const JsonValue* asset = values.Find("asset")) {
        static_cast<void>(readAssetGuid(*asset, assets, player.clip, "VideoPlayer.asset", issue));
    }
    static_cast<void>(
        readString(values, "assetPath", player.assetPath, false, "VideoPlayer.assetPath", issue));
    static_cast<void>(readBool(values, "playOnAwake", player.playOnAwake, false,
                               "VideoPlayer.playOnAwake", issue));
    static_cast<void>(
        readBool(values, "paused", player.paused, false, "VideoPlayer.paused", issue));
    static_cast<void>(readBool(values, "loop", player.loop, false, "VideoPlayer.loop", issue));
    static_cast<void>(readBool(values, "muted", player.muted, false, "VideoPlayer.muted", issue));
    static_cast<void>(readBool(values, "muteEmbeddedAudio", player.muteEmbeddedAudio, false,
                               "VideoPlayer.muteEmbeddedAudio", issue));
    static_cast<void>(readFloat(values, "volume", player.volume, "VideoPlayer.volume", issue));
    static_cast<void>(readFloat(values, "playbackSpeed", player.playbackSpeed,
                                "VideoPlayer.playbackSpeed", issue));
    static_cast<void>(readEnum(values, "renderMode", kVideoRenderModeNames, player.renderMode,
                               false, "VideoPlayer.renderMode", issue));
    static_cast<void>(readEnum(values, "aspectMode", kVideoAspectModeNames, player.aspectMode,
                               false, "VideoPlayer.aspectMode", issue));
    if (const JsonValue* surfaceSize = values.Find("surfaceSize")) {
        static_cast<void>(
            readVec2(*surfaceSize, "VideoPlayer.surfaceSize", player.surfaceSize, issue));
    }
    static_cast<void>(readBool(values, "doubleSided", player.doubleSided, false,
                               "VideoPlayer.doubleSided", issue));
    static_cast<void>(readBool(values, "receiveScenePostProcess", player.receiveScenePostProcess,
                               false, "VideoPlayer.receiveScenePostProcess", issue));
    static_cast<void>(readString(values, "subtitlePath", player.subtitlePath, false,
                                 "VideoPlayer.subtitlePath", issue));
    static_cast<void>(readBool(values, "subtitlesEnabled", player.subtitlesEnabled, false,
                               "VideoPlayer.subtitlesEnabled", issue));
    static_cast<void>(readI32(values, "sortingLayer", player.sortingLayer, false,
                              "VideoPlayer.sortingLayer", issue));
    static_cast<void>(readI32(values, "sortingOrder", player.sortingOrder, false,
                              "VideoPlayer.sortingOrder", issue));
    static_cast<void>(readI32(values, "rendererPriority", player.rendererPriority, false,
                              "VideoPlayer.rendererPriority", issue));
    return true;
}

bool getVideoPlayer(const entt::registry& registry, const entt::entity entity, JsonValue& out,
                    Issue* issue) {
    const auto* player = registry.try_get<hbn::VideoPlayer>(entity);
    if (player == nullptr) {
        setIssue(issue, "not_found", "component not found: VideoPlayer");
        return false;
    }
    out = makeObject();
    addMember(out, "asset", assetGuidJson(player->clip));
    addMember(out, "assetPath", makeString(player->assetPath));
    addMember(out, "playOnAwake", makeBool(player->playOnAwake));
    addMember(out, "paused", makeBool(player->paused));
    addMember(out, "loop", makeBool(player->loop));
    addMember(out, "muted", makeBool(player->muted));
    addMember(out, "muteEmbeddedAudio", makeBool(player->muteEmbeddedAudio));
    addMember(out, "volume", makeNumber(player->volume));
    addMember(out, "playbackSpeed", makeNumber(player->playbackSpeed));
    addMember(out, "renderMode", makeString(enumName(player->renderMode, kVideoRenderModeNames)));
    addMember(out, "aspectMode", makeString(enumName(player->aspectMode, kVideoAspectModeNames)));
    addMember(out, "surfaceSize", vec2Json(player->surfaceSize));
    addMember(out, "doubleSided", makeBool(player->doubleSided));
    addMember(out, "receiveScenePostProcess", makeBool(player->receiveScenePostProcess));
    addMember(out, "subtitlePath", makeString(player->subtitlePath));
    addMember(out, "subtitlesEnabled", makeBool(player->subtitlesEnabled));
    addMember(out, "sortingLayer", makeNumber(player->sortingLayer));
    addMember(out, "sortingOrder", makeNumber(player->sortingOrder));
    addMember(out, "rendererPriority", makeNumber(player->rendererPriority));
    return true;
}

#if defined(HBN_EDITOR_HAS_VFX)
bool validateVfxEmitter(const JsonValue& values, const hbn::asset::AssetService* assets,
                        Issue* issue) {
    (void)assets;
    if (!validateFields(values,
                        {"name",
                         "assetPath",
                         "emissionRate",
                         "lifetime",
                         "startSpeed",
                         "gravity",
                         "size",
                         "duration",
                         "looping",
                         "maxParticles",
                         "seed",
                         "color",
                         "softParticles",
                         "softDistance",
                         "unlit",
                         "playing",
                         "playOnAwake",
                         "playRate",
                         "gpuUseEffectDesc",
                         "sortingLayer",
                         "sortingOrder",
                         "rendererPriority"},
                        "VfxEmitter", issue)) {
        return false;
    }
    hbn::vfx::VfxEmitter emitter;
    std::uint32_t maxParticles = emitter.effect.maxParticles;
    if (!readString(values, "name", emitter.effect.name, false, "VfxEmitter.name", issue) ||
        !readString(values, "assetPath", emitter.assetPath, false, "VfxEmitter.assetPath", issue) ||
        !readFloat(values, "emissionRate", emitter.effect.emissionRate, "VfxEmitter.emissionRate",
                   issue) ||
        !readFloat(values, "lifetime", emitter.effect.lifetime, "VfxEmitter.lifetime", issue) ||
        !readFloat(values, "startSpeed", emitter.effect.startSpeed, "VfxEmitter.startSpeed",
                   issue) ||
        !readFloat(values, "size", emitter.effect.size, "VfxEmitter.size", issue) ||
        !readFloat(values, "duration", emitter.effect.duration, "VfxEmitter.duration", issue) ||
        !readBool(values, "looping", emitter.effect.looping, false, "VfxEmitter.looping", issue) ||
        !readU32(values, "maxParticles", maxParticles, false, "VfxEmitter.maxParticles", issue) ||
        !readU32(values, "seed", emitter.effect.seed, false, "VfxEmitter.seed", issue) ||
        !readBool(values, "softParticles", emitter.effect.softParticles, false,
                  "VfxEmitter.softParticles", issue) ||
        !readFloat(values, "softDistance", emitter.effect.softDistance, "VfxEmitter.softDistance",
                   issue) ||
        !readBool(values, "unlit", emitter.effect.unlit, false, "VfxEmitter.unlit", issue) ||
        !readBool(values, "playing", emitter.playing, false, "VfxEmitter.playing", issue) ||
        !readBool(values, "playOnAwake", emitter.playOnAwake, false, "VfxEmitter.playOnAwake",
                  issue) ||
        !readFloat(values, "playRate", emitter.playRate, "VfxEmitter.playRate", issue) ||
        !readBool(values, "gpuUseEffectDesc", emitter.gpuUseEffectDesc, false,
                  "VfxEmitter.gpuUseEffectDesc", issue) ||
        !readI32(values, "sortingLayer", emitter.sortingLayer, false, "VfxEmitter.sortingLayer",
                 issue) ||
        !readI32(values, "sortingOrder", emitter.sortingOrder, false, "VfxEmitter.sortingOrder",
                 issue) ||
        !readI32(values, "rendererPriority", emitter.rendererPriority, false,
                 "VfxEmitter.rendererPriority", issue)) {
        return false;
    }
    emitter.effect.maxParticles = maxParticles;
    if (const JsonValue* gravity = values.Find("gravity")) {
        if (!readVec3(*gravity, "VfxEmitter.gravity", emitter.effect.gravity, issue)) {
            return false;
        }
    }
    if (const JsonValue* color = values.Find("color")) {
        if (!readVec4(*color, "VfxEmitter.color", emitter.effect.color, issue)) {
            return false;
        }
    }
    if (emitter.effect.emissionRate < 0.0F || !(emitter.effect.lifetime > 0.0F) ||
        emitter.effect.startSpeed < 0.0F || emitter.effect.size < 0.0F ||
        !(emitter.effect.duration > 0.0F) || maxParticles == 0U ||
        emitter.effect.softDistance < 0.0F || !(emitter.playRate >= 0.0F)) {
        setIssue(issue, "invalid_argument",
                 "VfxEmitter rate/lifetime/speed/size/duration/playRate is invalid");
        return false;
    }
    return true;
}

bool setVfxEmitter(entt::registry& registry, const entt::entity entity, const JsonValue& values,
                   const hbn::asset::AssetService* assets, Issue* issue) {
    if (!validateVfxEmitter(values, assets, issue)) {
        return false;
    }
    hbn::vfx::VfxEmitter& emitter = registry.get_or_emplace<hbn::vfx::VfxEmitter>(entity);
    static_cast<void>(
        readString(values, "name", emitter.effect.name, false, "VfxEmitter.name", issue));
    static_cast<void>(
        readString(values, "assetPath", emitter.assetPath, false, "VfxEmitter.assetPath", issue));
    static_cast<void>(readFloat(values, "emissionRate", emitter.effect.emissionRate,
                                "VfxEmitter.emissionRate", issue));
    static_cast<void>(
        readFloat(values, "lifetime", emitter.effect.lifetime, "VfxEmitter.lifetime", issue));
    static_cast<void>(
        readFloat(values, "startSpeed", emitter.effect.startSpeed, "VfxEmitter.startSpeed", issue));
    static_cast<void>(readFloat(values, "size", emitter.effect.size, "VfxEmitter.size", issue));
    static_cast<void>(
        readFloat(values, "duration", emitter.effect.duration, "VfxEmitter.duration", issue));
    static_cast<void>(
        readBool(values, "looping", emitter.effect.looping, false, "VfxEmitter.looping", issue));
    static_cast<void>(readU32(values, "maxParticles", emitter.effect.maxParticles, false,
                              "VfxEmitter.maxParticles", issue));
    static_cast<void>(
        readU32(values, "seed", emitter.effect.seed, false, "VfxEmitter.seed", issue));
    static_cast<void>(readBool(values, "softParticles", emitter.effect.softParticles, false,
                               "VfxEmitter.softParticles", issue));
    static_cast<void>(readFloat(values, "softDistance", emitter.effect.softDistance,
                                "VfxEmitter.softDistance", issue));
    static_cast<void>(
        readBool(values, "unlit", emitter.effect.unlit, false, "VfxEmitter.unlit", issue));
    if (const JsonValue* gravity = values.Find("gravity")) {
        static_cast<void>(readVec3(*gravity, "VfxEmitter.gravity", emitter.effect.gravity, issue));
    }
    if (const JsonValue* color = values.Find("color")) {
        static_cast<void>(readVec4(*color, "VfxEmitter.color", emitter.effect.color, issue));
    }
    static_cast<void>(
        readBool(values, "playing", emitter.playing, false, "VfxEmitter.playing", issue));
    static_cast<void>(readBool(values, "playOnAwake", emitter.playOnAwake, false,
                               "VfxEmitter.playOnAwake", issue));
    static_cast<void>(
        readFloat(values, "playRate", emitter.playRate, "VfxEmitter.playRate", issue));
    static_cast<void>(readBool(values, "gpuUseEffectDesc", emitter.gpuUseEffectDesc, false,
                               "VfxEmitter.gpuUseEffectDesc", issue));
    static_cast<void>(readI32(values, "sortingLayer", emitter.sortingLayer, false,
                              "VfxEmitter.sortingLayer", issue));
    static_cast<void>(readI32(values, "sortingOrder", emitter.sortingOrder, false,
                              "VfxEmitter.sortingOrder", issue));
    static_cast<void>(readI32(values, "rendererPriority", emitter.rendererPriority, false,
                              "VfxEmitter.rendererPriority", issue));
    return true;
}

bool getVfxEmitter(const entt::registry& registry, const entt::entity entity, JsonValue& out,
                   Issue* issue) {
    const auto* emitter = registry.try_get<hbn::vfx::VfxEmitter>(entity);
    if (emitter == nullptr) {
        setIssue(issue, "not_found", "component not found: VfxEmitter");
        return false;
    }
    out = makeObject();
    addMember(out, "name", makeString(emitter->effect.name));
    addMember(out, "assetPath", makeString(emitter->assetPath));
    addMember(out, "emissionRate", makeNumber(emitter->effect.emissionRate));
    addMember(out, "lifetime", makeNumber(emitter->effect.lifetime));
    addMember(out, "startSpeed", makeNumber(emitter->effect.startSpeed));
    addMember(out, "gravity", vec3Json(emitter->effect.gravity));
    addMember(out, "size", makeNumber(emitter->effect.size));
    addMember(out, "duration", makeNumber(emitter->effect.duration));
    addMember(out, "looping", makeBool(emitter->effect.looping));
    addMember(out, "maxParticles", makeNumber(emitter->effect.maxParticles));
    addMember(out, "seed", makeNumber(emitter->effect.seed));
    addMember(out, "color", vec4Json(emitter->effect.color));
    addMember(out, "softParticles", makeBool(emitter->effect.softParticles));
    addMember(out, "softDistance", makeNumber(emitter->effect.softDistance));
    addMember(out, "unlit", makeBool(emitter->effect.unlit));
    addMember(out, "playing", makeBool(emitter->playing));
    addMember(out, "playOnAwake", makeBool(emitter->playOnAwake));
    addMember(out, "playRate", makeNumber(emitter->playRate));
    addMember(out, "gpuUseEffectDesc", makeBool(emitter->gpuUseEffectDesc));
    addMember(out, "sortingLayer", makeNumber(emitter->sortingLayer));
    addMember(out, "sortingOrder", makeNumber(emitter->sortingOrder));
    addMember(out, "rendererPriority", makeNumber(emitter->rendererPriority));
    return true;
}
#endif

template <typename T> bool hasComponent(const entt::registry& registry, const entt::entity entity) {
    return registry.try_get<T>(entity) != nullptr;
}

template <typename T>
void addDefaultComponent(entt::registry& registry, const entt::entity entity) {
    registry.emplace_or_replace<T>(entity, T{});
}

template <typename T> void removeComponent(entt::registry& registry, const entt::entity entity) {
    registry.remove<T>(entity);
}

struct FieldSpec {
    std::string_view name;
    std::string_view type;
};

struct ComponentSpec {
    std::string_view name;
    bool supported = false;
    std::span<const FieldSpec> fields;
    bool (*validate)(const JsonValue&, const hbn::asset::AssetService*, Issue*) = nullptr;
    bool (*set)(entt::registry&, entt::entity, const JsonValue&, const hbn::asset::AssetService*,
                Issue*) = nullptr;
    bool (*get)(const entt::registry&, entt::entity, JsonValue&, Issue*) = nullptr;
    bool (*has)(const entt::registry&, entt::entity) = nullptr;
    void (*add)(entt::registry&, entt::entity) = nullptr;
    void (*remove)(entt::registry&, entt::entity) = nullptr;
};

constexpr FieldSpec kNameFields[] = {{"name", "string"}};
constexpr FieldSpec kLayerFields[] = {{"layer", "uint32"}};
constexpr FieldSpec kDisabledFields[] = {{"disabled", "bool"}};
constexpr FieldSpec kLocalTransformFields[] = {
    {"position", "vec3"}, {"rotation", "quat"}, {"scale", "vec3"}};
constexpr FieldSpec kCameraFields[] = {{"projection", "string"},  {"yfovDegrees", "number"},
                                       {"aspect", "number"},      {"nearClip", "number"},
                                       {"farClip", "number"},     {"xmag", "number"},
                                       {"ymag", "number"},        {"clearColor", "vec4"},
                                       {"cullingMask", "uint32"}, {"priority", "int32"}};
constexpr FieldSpec kLightFields[] = {{"type", "string"},
                                      {"color", "vec3"},
                                      {"intensity", "number"},
                                      {"range", "number"},
                                      {"innerConeDegrees", "number"},
                                      {"outerConeDegrees", "number"},
                                      {"castShadows", "bool"},
                                      {"lightLayerMask", "uint16"}};
constexpr FieldSpec kMeshRendererFields[] = {
    {"mesh", "asset"},         {"materials", "asset[]"},    {"submeshMaterials", "int32[]"},
    {"castShadows", "bool"},   {"receiveShadows", "bool"},  {"sortingLayer", "int32"},
    {"sortingOrder", "int32"}, {"lightLayerMask", "uint16"}};
constexpr FieldSpec kSpriteRendererFields[] = {
    {"sprite", "asset"},       {"color", "vec4"},         {"flipX", "bool"},
    {"flipY", "bool"},         {"alphaClip", "bool"},     {"alphaCutoff", "number"},
    {"sortingLayer", "int32"}, {"sortingOrder", "int32"}, {"size", "vec2"},
    {"drawMode", "string"},    {"tileMode", "string"},    {"sortPoint", "string"}};
constexpr FieldSpec kPlanarLightFields[] = {{"shape", "string"},
                                            {"color", "vec4"},
                                            {"intensity", "number"},
                                            {"falloffIntensity", "number"},
                                            {"falloffDistance", "number"},
                                            {"pointInnerRadius", "number"},
                                            {"pointOuterRadius", "number"},
                                            {"pointInnerAngle", "number"},
                                            {"pointOuterAngle", "number"},
                                            {"shapePath", "vec2[]"},
                                            {"cookie", "asset"},
                                            {"blendStyle", "int32"},
                                            {"lightOrder", "int32"},
                                            {"overlapOperation", "string"},
                                            {"useNormalMap", "bool"},
                                            {"normalMapDistance", "number"},
                                            {"shadowsEnabled", "bool"},
                                            {"shadowIntensity", "number"},
                                            {"shadowSoftness", "number"},
                                            {"shadowSoftnessFalloff", "number"},
                                            {"volumetricEnabled", "bool"},
                                            {"volumeIntensity", "number"},
                                            {"volumetricShadows", "bool"},
                                            {"shadowVolumeIntensity", "number"},
                                            {"targetSortingLayers", "int32[]"},
                                            {"lightLayerMask", "uint16"},
                                            {"enabled", "bool"}};
constexpr FieldSpec kPlanarShadowCasterFields[] = {
    {"sprite", "asset"},          {"shapePath", "vec2[]"}, {"alphaCutoff", "number"},
    {"castsShadows", "bool"},     {"selfShadows", "bool"}, {"targetSortingLayers", "int32[]"},
    {"lightLayerMask", "uint16"}, {"enabled", "bool"}};
constexpr FieldSpec kPlanarLightSettingsFields[] = {{"styles", "object[]"}};
constexpr FieldSpec kRigidBodyFields[] = {{"type", "string"},        {"motionType", "string"},
                                          {"mass", "number"},        {"drag", "number"},
                                          {"angularDrag", "number"}, {"useGravity", "bool"},
                                          {"constraints", "uint32"}, {"interpolation", "string"}};
constexpr FieldSpec kColliderFields[] = {
    {"shape", "string"},    {"size", "vec3"},          {"center", "vec3"},  {"trigger", "bool"},
    {"friction", "number"}, {"restitution", "number"}, {"layer", "uint32"}, {"mask", "uint32"}};
constexpr FieldSpec kCharacterControllerFields[] = {
    {"radius", "number"},      {"height", "number"},        {"mass", "number"},
    {"maxStrength", "number"}, {"maxSlopeAngle", "number"}, {"mask", "uint32"},
    {"useGravity", "bool"}};
constexpr FieldSpec kScriptFields[] = {
    {"className", "string"}, {"enabled", "bool"}, {"properties", "object[]"}};
constexpr FieldSpec kPrefabSourceFields[] = {
    {"guid", "asset"}, {"sourceId", "entity"}, {"root", "bool"}};
constexpr FieldSpec kAudioSourceFields[] = {{"clip", "asset"},
                                            {"bus", "string"},
                                            {"priority", "int32"},
                                            {"volume", "number"},
                                            {"pitch", "number"},
                                            {"loop", "bool"},
                                            {"playOnAwake", "bool"},
                                            {"spatial", "bool"},
                                            {"minDistance", "number"},
                                            {"maxDistance", "number"},
                                            {"rolloff", "string"},
                                            {"occlusionEnabled", "bool"},
                                            {"occlusionGain", "number"},
                                            {"occlusionLowPassGain", "number"},
                                            {"occlusionLowPassGainHighFrequency", "number"}};
constexpr FieldSpec kAudioListenerFields[] = {{"enabled", "bool"}};
constexpr FieldSpec kAudioReverbZoneFields[] = {{"halfExtents", "vec3"},
                                                {"preset", "string"},
                                                {"priority", "int32"},
                                                {"transitionSeconds", "number"},
                                                {"enabled", "bool"}};
constexpr FieldSpec kAnimationPlayerFields[] = {
    {"clips", "asset[]"},   {"layers", "object[]"},     {"clipIndex", "int32"},
    {"speed", "number"},    {"time", "number"},         {"fadeDuration", "number"},
    {"fadeMode", "string"}, {"sequenceMode", "string"}, {"playing", "bool"},
    {"loop", "bool"},       {"applyRootMotion", "bool"}};
constexpr FieldSpec kAnimationBlendTreeFields[] = {
    {"enabled", "bool"},      {"mode", "string"},           {"parameterX", "number"},
    {"parameterY", "number"}, {"synchronizePhase", "bool"}, {"samples", "object[]"}};
constexpr FieldSpec kAnimationLODFields[] = {
    {"enabled", "bool"},           {"fullRateDistance", "number"}, {"halfRateDistance", "number"},
    {"lowRateDistance", "number"}, {"cullDistance", "number"},     {"maxUpdateStride", "uint32"}};
constexpr FieldSpec kAnimationRigFields[] = {{"bones", "object[]"}};
constexpr FieldSpec kAnimationFootIKFields[] = {
    {"enabled", "bool"},           {"left", "object"},
    {"right", "object"},           {"useGroundQuery", "bool"},
    {"groundLayerMask", "uint32"}, {"maxStepHeight", "number"},
    {"footOffset", "number"},      {"hipOffset", "number"},
    {"weight", "number"}};
constexpr FieldSpec kAnimationHandIKFields[] = {
    {"enabled", "bool"}, {"left", "object"}, {"right", "object"}, {"weight", "number"}};
constexpr FieldSpec kAnimationLookAtIKFields[] = {
    {"enabled", "bool"},         {"target", "object"},         {"bodyWeight", "number"},
    {"headWeight", "number"},    {"eyesWeight", "number"},     {"clampWeight", "number"},
    {"maxYawDegrees", "number"}, {"maxPitchDegrees", "number"}};
constexpr FieldSpec kMorphWeightsFields[] = {{"weights", "number[]"}, {"targetNames", "string[]"}};
constexpr FieldSpec kNavAgentFields[] = {
    {"agentType", "uint32"},        {"radius", "number"},
    {"height", "number"},           {"speed", "number"},
    {"acceleration", "number"},     {"angularSpeed", "number"},
    {"stoppingDistance", "number"}, {"areaMask", "uint32"},
    {"avoidance", "string"},        {"enabled", "bool"},
    {"destination", "vec3"},        {"destinationSet", "bool"}};
constexpr FieldSpec kNavMeshVolumeFields[] = {
    {"center", "vec3"},   {"extents", "vec3"},         {"agentType", "uint32"},
    {"area", "uint32"},   {"includeLayers", "uint32"}, {"excludeLayers", "uint32"},
    {"source", "string"}, {"enabled", "bool"}};
constexpr FieldSpec kBehaviorTreeAgentFields[] = {{"asset", "asset"},
                                                  {"tickInterval", "number"},
                                                  {"enabled", "bool"},
                                                  {"blackboard", "object[]"}};
constexpr FieldSpec kTimelinePlayerConfigFields[] = {{"asset", "asset"},
                                                     {"loop", "bool"},
                                                     {"speed", "number"},
                                                     {"bindings", "entity[]"},
                                                     {"startTime", "number"}};
constexpr FieldSpec kVideoPlayerFields[] = {{"asset", "asset"},
                                            {"assetPath", "string"},
                                            {"playOnAwake", "bool"},
                                            {"paused", "bool"},
                                            {"loop", "bool"},
                                            {"muted", "bool"},
                                            {"muteEmbeddedAudio", "bool"},
                                            {"volume", "number"},
                                            {"playbackSpeed", "number"},
                                            {"renderMode", "string"},
                                            {"aspectMode", "string"},
                                            {"surfaceSize", "vec2"},
                                            {"doubleSided", "bool"},
                                            {"receiveScenePostProcess", "bool"},
                                            {"subtitlePath", "string"},
                                            {"subtitlesEnabled", "bool"},
                                            {"sortingLayer", "int32"},
                                            {"sortingOrder", "int32"},
                                            {"rendererPriority", "int32"}};
#if defined(HBN_EDITOR_HAS_VFX)
constexpr FieldSpec kVfxEmitterFields[] = {
    {"name", "string"},           {"assetPath", "string"},    {"emissionRate", "number"},
    {"lifetime", "number"},       {"startSpeed", "number"},   {"gravity", "vec3"},
    {"size", "number"},           {"duration", "number"},     {"looping", "bool"},
    {"maxParticles", "uint32"},   {"seed", "uint32"},         {"color", "vec4"},
    {"softParticles", "bool"},    {"softDistance", "number"}, {"unlit", "bool"},
    {"playing", "bool"},          {"playOnAwake", "bool"},    {"playRate", "number"},
    {"gpuUseEffectDesc", "bool"}, {"sortingLayer", "int32"},  {"sortingOrder", "int32"},
    {"rendererPriority", "int32"}};
#endif

const ComponentSpec kComponentSpecs[] = {
    ComponentSpec{"Name", true, std::span<const FieldSpec>(kNameFields), &validateName, &setName,
                  &getName, &hasComponent<hbn::Name>, &addDefaultComponent<hbn::Name>,
                  &removeComponent<hbn::Name>},
    ComponentSpec{"Layer", true, std::span<const FieldSpec>(kLayerFields), &validateLayer,
                  &setLayer, &getLayer, &hasComponent<hbn::Layer>, &addDefaultComponent<hbn::Layer>,
                  &removeComponent<hbn::Layer>},
    ComponentSpec{"PrefabSource", true, std::span<const FieldSpec>(kPrefabSourceFields),
                  &validatePrefabSource, &setPrefabSource, &getPrefabSource,
                  &hasComponent<hbn::PrefabSource>, &addDefaultComponent<hbn::PrefabSource>,
                  &removeComponent<hbn::PrefabSource>},
    ComponentSpec{"Disabled", true, std::span<const FieldSpec>(kDisabledFields), &validateDisabled,
                  &setDisabled, &getDisabled, &hasComponent<hbn::Disabled>,
                  &addDefaultComponent<hbn::Disabled>, &removeComponent<hbn::Disabled>},
    ComponentSpec{"LocalTransform", true, std::span<const FieldSpec>(kLocalTransformFields),
                  &validateLocalTransform, &setLocalTransform, &getLocalTransform,
                  &hasComponent<hbn::LocalTransform>, &addDefaultComponent<hbn::LocalTransform>,
                  &removeComponent<hbn::LocalTransform>},
    ComponentSpec{"Camera", true, std::span<const FieldSpec>(kCameraFields), &validateCamera,
                  &setCamera, &getCamera, &hasComponent<hbn::Camera>,
                  &addDefaultComponent<hbn::Camera>, &removeComponent<hbn::Camera>},
    ComponentSpec{"Light", true, std::span<const FieldSpec>(kLightFields), &validateLight,
                  &setLight, &getLight, &hasComponent<hbn::Light>, &addDefaultComponent<hbn::Light>,
                  &removeComponent<hbn::Light>},
    ComponentSpec{"MeshRenderer", true, std::span<const FieldSpec>(kMeshRendererFields),
                  &validateMeshRenderer, &setMeshRenderer, &getMeshRenderer,
                  &hasComponent<hbn::MeshRenderer>, &addDefaultComponent<hbn::MeshRenderer>,
                  &removeComponent<hbn::MeshRenderer>},
    ComponentSpec{"SpriteRenderer", true, std::span<const FieldSpec>(kSpriteRendererFields),
                  &validateSpriteRenderer, &setSpriteRenderer, &getSpriteRenderer,
                  &hasComponent<hbn::SpriteRenderer>, &addDefaultComponent<hbn::SpriteRenderer>,
                  &removeComponent<hbn::SpriteRenderer>},
    ComponentSpec{"PlanarLight", true, std::span<const FieldSpec>(kPlanarLightFields),
                  &validatePlanarLight, &setPlanarLight, &getPlanarLight,
                  &hasComponent<hbn::PlanarLight>, &addDefaultComponent<hbn::PlanarLight>,
                  &removeComponent<hbn::PlanarLight>},
    ComponentSpec{"PlanarShadowCaster", true, std::span<const FieldSpec>(kPlanarShadowCasterFields),
                  &validatePlanarShadowCaster, &setPlanarShadowCaster, &getPlanarShadowCaster,
                  &hasComponent<hbn::PlanarShadowCaster>,
                  &addDefaultComponent<hbn::PlanarShadowCaster>,
                  &removeComponent<hbn::PlanarShadowCaster>},
    ComponentSpec{
        "PlanarLightSettings", true, std::span<const FieldSpec>(kPlanarLightSettingsFields),
        &validatePlanarLightSettings, &setPlanarLightSettings, &getPlanarLightSettings,
        &hasComponent<hbn::PlanarLightSettings>, &addDefaultComponent<hbn::PlanarLightSettings>,
        &removeComponent<hbn::PlanarLightSettings>},
    ComponentSpec{"RigidBody", true, std::span<const FieldSpec>(kRigidBodyFields),
                  &validateRigidBody, &setRigidBody, &getRigidBody, &hasComponent<hbn::RigidBody>,
                  &addDefaultComponent<hbn::RigidBody>, &removeComponent<hbn::RigidBody>},
    ComponentSpec{"Collider", true, std::span<const FieldSpec>(kColliderFields), &validateCollider,
                  &setCollider, &getCollider, &hasComponent<hbn::Collider>,
                  &addDefaultComponent<hbn::Collider>, &removeComponent<hbn::Collider>},
    ComponentSpec{
        "CharacterController", true, std::span<const FieldSpec>(kCharacterControllerFields),
        &validateCharacterController, &setCharacterController, &getCharacterController,
        &hasComponent<hbn::CharacterController>, &addDefaultComponent<hbn::CharacterController>,
        &removeComponent<hbn::CharacterController>},
    ComponentSpec{"Script", true, std::span<const FieldSpec>(kScriptFields), &validateScript,
                  &setScript, &getScript, &hasComponent<hbn::Script>,
                  &addDefaultComponent<hbn::Script>, &removeComponent<hbn::Script>},
    ComponentSpec{"AudioSource", true, std::span<const FieldSpec>(kAudioSourceFields),
                  &validateAudioSource, &setAudioSource, &getAudioSource,
                  &hasComponent<hbn::AudioSource>, &addDefaultComponent<hbn::AudioSource>,
                  &removeComponent<hbn::AudioSource>},
    ComponentSpec{"AudioListener", true, std::span<const FieldSpec>(kAudioListenerFields),
                  &validateAudioListener, &setAudioListener, &getAudioListener,
                  &hasComponent<hbn::AudioListener>, &addDefaultComponent<hbn::AudioListener>,
                  &removeComponent<hbn::AudioListener>},
    ComponentSpec{"AudioReverbZone", true, std::span<const FieldSpec>(kAudioReverbZoneFields),
                  &validateAudioReverbZone, &setAudioReverbZone, &getAudioReverbZone,
                  &hasComponent<hbn::AudioReverbZone>, &addDefaultComponent<hbn::AudioReverbZone>,
                  &removeComponent<hbn::AudioReverbZone>},
    ComponentSpec{"AnimationPlayer", true, std::span<const FieldSpec>(kAnimationPlayerFields),
                  &validateAnimationPlayer, &setAnimationPlayer, &getAnimationPlayer,
                  &hasComponent<hbn::AnimationPlayer>, &addDefaultComponent<hbn::AnimationPlayer>,
                  &removeComponent<hbn::AnimationPlayer>},
    ComponentSpec{"AnimationBlendTree", true, std::span<const FieldSpec>(kAnimationBlendTreeFields),
                  &validateAnimationBlendTree, &setAnimationBlendTree, &getAnimationBlendTree,
                  &hasComponent<hbn::AnimationBlendTree>,
                  &addDefaultComponent<hbn::AnimationBlendTree>,
                  &removeComponent<hbn::AnimationBlendTree>},
    ComponentSpec{"AnimationLOD", true, std::span<const FieldSpec>(kAnimationLODFields),
                  &validateAnimationLOD, &setAnimationLOD, &getAnimationLOD,
                  &hasComponent<hbn::AnimationLOD>, &addDefaultComponent<hbn::AnimationLOD>,
                  &removeComponent<hbn::AnimationLOD>},
    ComponentSpec{"AnimationRig", true, std::span<const FieldSpec>(kAnimationRigFields),
                  &validateAnimationRig, &setAnimationRig, &getAnimationRig,
                  &hasComponent<hbn::AnimationRig>, &addDefaultComponent<hbn::AnimationRig>,
                  &removeComponent<hbn::AnimationRig>},
    ComponentSpec{"AnimationFootIK", true, std::span<const FieldSpec>(kAnimationFootIKFields),
                  &validateAnimationFootIK, &setAnimationFootIK, &getAnimationFootIK,
                  &hasComponent<hbn::AnimationFootIK>, &addDefaultComponent<hbn::AnimationFootIK>,
                  &removeComponent<hbn::AnimationFootIK>},
    ComponentSpec{"AnimationHandIK", true, std::span<const FieldSpec>(kAnimationHandIKFields),
                  &validateAnimationHandIK, &setAnimationHandIK, &getAnimationHandIK,
                  &hasComponent<hbn::AnimationHandIK>, &addDefaultComponent<hbn::AnimationHandIK>,
                  &removeComponent<hbn::AnimationHandIK>},
    ComponentSpec{"AnimationLookAtIK", true, std::span<const FieldSpec>(kAnimationLookAtIKFields),
                  &validateAnimationLookAtIK, &setAnimationLookAtIK, &getAnimationLookAtIK,
                  &hasComponent<hbn::AnimationLookAtIK>,
                  &addDefaultComponent<hbn::AnimationLookAtIK>,
                  &removeComponent<hbn::AnimationLookAtIK>},
    ComponentSpec{"MorphWeights", true, std::span<const FieldSpec>(kMorphWeightsFields),
                  &validateMorphWeights, &setMorphWeights, &getMorphWeights,
                  &hasComponent<hbn::MorphWeights>, &addDefaultComponent<hbn::MorphWeights>,
                  &removeComponent<hbn::MorphWeights>},
    ComponentSpec{"NavAgent", true, std::span<const FieldSpec>(kNavAgentFields), &validateNavAgent,
                  &setNavAgent, &getNavAgent, &hasComponent<hbn::NavAgent>,
                  &addDefaultComponent<hbn::NavAgent>, &removeComponent<hbn::NavAgent>},
    ComponentSpec{"NavMeshVolume", true, std::span<const FieldSpec>(kNavMeshVolumeFields),
                  &validateNavMeshVolume, &setNavMeshVolume, &getNavMeshVolume,
                  &hasComponent<hbn::NavMeshVolume>, &addDefaultComponent<hbn::NavMeshVolume>,
                  &removeComponent<hbn::NavMeshVolume>},
    ComponentSpec{"BehaviorTreeAgent", true, std::span<const FieldSpec>(kBehaviorTreeAgentFields),
                  &validateBehaviorTreeAgent, &setBehaviorTreeAgent, &getBehaviorTreeAgent,
                  &hasComponent<hbn::BehaviorTreeAgent>,
                  &addDefaultComponent<hbn::BehaviorTreeAgent>,
                  &removeComponent<hbn::BehaviorTreeAgent>},
    ComponentSpec{
        "TimelinePlayerConfig", true, std::span<const FieldSpec>(kTimelinePlayerConfigFields),
        &validateTimelinePlayerConfig, &setTimelinePlayerConfig, &getTimelinePlayerConfig,
        &hasComponent<hbn::TimelinePlayerConfig>, &addDefaultComponent<hbn::TimelinePlayerConfig>,
        &removeComponent<hbn::TimelinePlayerConfig>},
    ComponentSpec{"VideoPlayer", true, std::span<const FieldSpec>(kVideoPlayerFields),
                  &validateVideoPlayer, &setVideoPlayer, &getVideoPlayer,
                  &hasComponent<hbn::VideoPlayer>, &addDefaultComponent<hbn::VideoPlayer>,
                  &removeComponent<hbn::VideoPlayer>},
#if defined(HBN_EDITOR_HAS_VFX)
    ComponentSpec{"VfxEmitter", true, std::span<const FieldSpec>(kVfxEmitterFields),
                  &validateVfxEmitter, &setVfxEmitter, &getVfxEmitter,
                  &hasComponent<hbn::vfx::VfxEmitter>, &addDefaultComponent<hbn::vfx::VfxEmitter>,
                  &removeComponent<hbn::vfx::VfxEmitter>},
#endif
};

const ComponentSpec* findComponentSpec(const std::string_view name) {
    for (const ComponentSpec& spec : kComponentSpecs) {
        if (spec.name == name) {
            return &spec;
        }
    }
    return nullptr;
}

bool requireWorld(const CommandContext& context, Issue* issue) {
    if (context.world == nullptr) {
        setIssue(issue, "no_world", "no world is available");
        return false;
    }
    return true;
}

bool lookupEntity(const CommandContext& context, const hbn::PersistentId id, entt::entity& out,
                  Issue* issue) {
    if (!requireWorld(context, issue)) {
        return false;
    }
    if (!id.valid()) {
        setIssue(issue, "invalid_argument", "entity id is required");
        return false;
    }
    out = context.world->lookup(id);
    if (out == entt::null) {
        setIssue(issue, "not_found", "entity " + std::to_string(id.value) + " not found");
        return false;
    }
    return true;
}

char lowerAscii(const char value) {
    return value >= 'A' && value <= 'Z' ? static_cast<char>(value - 'A' + 'a') : value;
}

bool containsFold(const std::string& text, const std::string_view needle) {
    if (needle.empty()) {
        return true;
    }
    if (needle.size() > text.size()) {
        return false;
    }
    for (std::size_t index = 0; index + needle.size() <= text.size(); ++index) {
        bool match = true;
        for (std::size_t offset = 0; offset < needle.size(); ++offset) {
            if (lowerAscii(text[index + offset]) != lowerAscii(needle[offset])) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}

void notifyBefore(const CommandContext& context) {
    if (context.beforeMutation) {
        context.beforeMutation();
    }
}

void notifyAfter(const CommandContext& context) {
    if (context.afterMutation) {
        context.afterMutation();
    }
}

CommandResult failure(const std::string_view command, const Issue& issue) {
    CommandResult result;
    result.ok = false;
    result.errorCode = issue.code;
    result.error = issue.message;
    result.text = issue.message;

    JsonValue root = makeObject();
    addMember(root, "ok", makeBool(false));
    addMember(root, "command", makeString(command));
    JsonValue error = makeObject();
    addMember(error, "code", makeString(issue.code));
    addMember(error, "message", makeString(issue.message));
    addMember(root, "error", std::move(error));
    result.json = parcel::assets::SerializeJson(root);
    return result;
}

CommandResult success(std::string text, JsonValue json) {
    CommandResult result;
    result.ok = true;
    result.text = std::move(text);
    result.json = parcel::assets::SerializeJson(json);
    return result;
}

JsonValue successJson() {
    JsonValue root = makeObject();
    addMember(root, "ok", makeBool(true));
    return root;
}

bool parseArgs(const std::string_view argsJson, JsonValue& out, Issue* issue) {
    if (argsJson.empty()) {
        out = makeObject();
        return true;
    }
    auto parsed = parcel::assets::ParseJson(argsJson);
    if (!parsed) {
        setIssue(issue, "invalid_json", parsed.GetError().ToString());
        return false;
    }
    if (!parsed.Value().IsObject()) {
        setIssue(issue, "invalid_argument", "arguments must be a JSON object");
        return false;
    }
    out = std::move(parsed.Value());
    return true;
}

struct ArgSpec {
    std::string_view name;
    std::string_view type;
    bool required = false;
};

void addCommand(JsonValue& commands, const std::string_view name, const bool writes,
                const std::initializer_list<ArgSpec> args) {
    JsonValue command = makeObject();
    addMember(command, "name", makeString(name));
    addMember(command, "writes", makeBool(writes));
    JsonValue argsObject = makeObject();
    for (const ArgSpec& arg : args) {
        JsonValue argObject = makeObject();
        addMember(argObject, "type", makeString(arg.type));
        addMember(argObject, "required", makeBool(arg.required));
        addMember(argsObject, std::string(arg.name), std::move(argObject));
    }
    addMember(command, "args", std::move(argsObject));
    addElement(commands, std::move(command));
}

JsonValue componentFieldsJson(const ComponentSpec& spec) {
    JsonValue fields = makeObject();
    for (const FieldSpec& field : spec.fields) {
        JsonValue fieldObject = makeObject();
        addMember(fieldObject, "type", makeString(field.type));
        addMember(fields, std::string(field.name), std::move(fieldObject));
    }
    return fields;
}

JsonValue componentSchemaJson(const ComponentSpec& spec) {
    JsonValue object = makeObject();
    addMember(object, "name", makeString(spec.name));
    addMember(object, "supported", makeBool(spec.supported));
    addMember(object, "fields", componentFieldsJson(spec));
    return object;
}

JsonValue componentSchemaArray() {
    JsonValue components = makeArray();
    for (const ComponentSpec& spec : kComponentSpecs) {
        addElement(components, componentSchemaJson(spec));
    }
    return components;
}

JsonValue schemaValue() {
    JsonValue root = successJson();
    JsonValue commands = makeArray();
    addCommand(commands, "schema", false, {});
    addCommand(commands, "entity.create", true,
               {{"name", "string", true},
                {"parent", "uint64", false},
                {"transform", "Transform", false},
                {"position", "vec3", false},
                {"rotation", "quat", false},
                {"scale", "vec3", false},
                {"components", "object<type,component>", false}});
    addCommand(commands, "entity.destroy", true, {{"id", "uint64", true}});
    addCommand(commands, "entity.duplicate", true,
               {{"id", "uint64", true}, {"parent", "uint64", false}});
    addCommand(commands, "entity.reparent", true,
               {{"id", "uint64", true}, {"parent", "uint64", false}});
    addCommand(commands, "entity.rename", true, {{"id", "uint64", true}, {"name", "string", true}});
    addCommand(commands, "entity.transform", true,
               {{"id", "uint64", true},
                {"transform", "Transform", false},
                {"position", "vec3", false},
                {"rotation", "quat", false},
                {"scale", "vec3", false}});
    addCommand(commands, "entity.enable", true,
               {{"id", "uint64", true}, {"enabled", "bool", true}});
    addCommand(commands, "entity.get", false,
               {{"id", "uint64", true}, {"components", "string", false}});
    addCommand(commands, "entity.list", false, {{"filter", "string", false}});
    addCommand(commands, "component.schema", false, {{"type", "string", false}});
    addCommand(commands, "component.list", false, {{"entity", "uint64", true}});
    addCommand(commands, "component.get", false,
               {{"entity", "uint64", true}, {"type", "string", true}});
    addCommand(commands, "component.set", true,
               {{"entity", "uint64", true}, {"type", "string", true}, {"values", "object", false}});
    addCommand(commands, "component.add", true,
               {{"entity", "uint64", true}, {"type", "string", true}, {"values", "object", false}});
    addCommand(commands, "component.remove", true,
               {{"entity", "uint64", true}, {"type", "string", true}});
    addMember(root, "commands", std::move(commands));
    addMember(root, "components", componentSchemaArray());
    return root;
}

bool readComponentValues(const JsonValue& args, JsonValue& values, Issue* issue) {
    const JsonValue* nested = args.Find("values");
    if (nested != nullptr) {
        if (!validateFields(args, {"entity", "type", "values"}, {}, issue)) {
            return false;
        }
        if (!nested->IsObject()) {
            setIssue(issue, "invalid_argument", "values must be an object");
            return false;
        }
        values = *nested;
        return true;
    }

    values = makeObject();
    for (const auto& [key, value] : args.object_value) {
        if (key == "entity" || key == "type") {
            continue;
        }
        values.object_value.emplace_back(key, value);
    }
    return true;
}

bool readComponentType(const JsonValue& args, const ComponentSpec*& spec, std::string& type,
                       Issue* issue) {
    if (!readString(args, "type", type, true, "type", issue)) {
        return false;
    }
    if (type.empty()) {
        setIssue(issue, "invalid_argument", "type must not be empty");
        return false;
    }
    spec = findComponentSpec(type);
    if (spec == nullptr) {
        setIssue(issue, "unknown_component", "unknown component: " + type);
        return false;
    }
    return true;
}

bool readEntityArg(const JsonValue& args, const CommandContext& context, hbn::PersistentId& id,
                   entt::entity& entity, Issue* issue) {
    bool present = false;
    if (!readId(args, "entity", id, true, present, "entity", issue)) {
        return false;
    }
    (void)present;
    return lookupEntity(context, id, entity, issue);
}

bool queueComponentAdd(hbn::World& world, const hbn::PersistentId id, const ComponentSpec& spec,
                       const JsonValue& values, const hbn::asset::AssetService* assets,
                       const bool allowExisting, Issue* issue) {
    const entt::entity entity = world.lookup(id);
    if (entity == entt::null) {
        setIssue(issue, "not_found", "entity " + std::to_string(id.value) + " not found");
        return false;
    }
    const bool exists = spec.has != nullptr && spec.has(world.registry(), entity);
    if (!allowExisting && exists) {
        setIssue(issue, "component_exists", "component already exists: " + std::string(spec.name));
        return false;
    }
    if (!values.object_value.empty()) {
        if (spec.validate == nullptr || !spec.validate(values, assets, issue)) {
            if (spec.validate == nullptr) {
                setIssue(issue, "unsupported_component",
                         "component codec is not implemented: " + std::string(spec.name));
            }
            return false;
        }
    }
    hbn::World* worldPtr = &world;
    const ComponentSpec* specPtr = &spec;
    world.commands().withComponent(
        id, [worldPtr, specPtr, values, assets, exists](const entt::entity target) {
            auto& registry = worldPtr->registry();
            if (!exists) {
                specPtr->add(registry, target);
            }
            if (!values.object_value.empty() && specPtr->set != nullptr) {
                static_cast<void>(specPtr->set(registry, target, values, assets, nullptr));
            }
        });
    return true;
}

template <typename T>
void copyComponent(const entt::registry& sourceRegistry, const entt::entity source,
                   entt::registry& targetRegistry, const entt::entity target) {
    if (const auto* component = sourceRegistry.try_get<T>(source)) {
        targetRegistry.emplace_or_replace<T>(target, *component);
    }
}

void copyKnownComponents(const entt::registry& sourceRegistry, const entt::entity source,
                         entt::registry& targetRegistry, const entt::entity target) {
    copyComponent<hbn::Name>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::Layer>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::Disabled>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::LocalTransform>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::Camera>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::Light>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::MeshRenderer>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::SpriteRenderer>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::RigidBody>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::Collider>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::CharacterController>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::Script>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::AudioSource>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::AudioListener>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::AudioReverbZone>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::AnimationPlayer>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::AnimationBlendTree>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::AnimationLOD>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::AnimationRig>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::AnimationFootIK>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::AnimationHandIK>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::AnimationLookAtIK>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::MorphWeights>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::NavAgent>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::NavMeshVolume>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::BehaviorTreeAgent>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::TimelinePlayerConfig>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::VideoPlayer>(sourceRegistry, source, targetRegistry, target);
    copyComponent<hbn::PrefabSource>(sourceRegistry, source, targetRegistry, target);
#if defined(HBN_EDITOR_HAS_VFX)
    copyComponent<hbn::vfx::VfxEmitter>(sourceRegistry, source, targetRegistry, target);
#endif
}

hbn::PersistentId duplicateSubtree(hbn::World& world, const entt::entity source,
                                   const hbn::PersistentId parent) {
    const hbn::PersistentId clone =
        world.commands().create(parent, [&world, source, parent](const entt::entity target) {
            auto& registry = world.registry();
            copyKnownComponents(registry, source, registry, target);
            if (auto* name = registry.try_get<hbn::Name>(target)) {
                name->value += " Copy";
            } else {
                registry.emplace<hbn::Name>(target, hbn::Name{"Copy"});
            }
            if (parent.valid()) {
                const entt::entity parentEntity = world.lookup(parent);
                if (parentEntity != entt::null) {
                    auto& children = registry.get_or_emplace<hbn::Children>(parentEntity);
                    children.value.push_back(target);
                }
            }
        });

    const auto* children = world.registry().try_get<hbn::Children>(source);
    if (children != nullptr) {
        for (const entt::entity child : children->value) {
            if (world.registry().valid(child)) {
                static_cast<void>(duplicateSubtree(world, child, clone));
            }
        }
    }
    return clone;
}

bool readTransformArg(const JsonValue& args, const std::string_view objectKey, TransformInput& out,
                      Issue* issue) {
    if (!readDirectTransformFields(args, out, issue)) {
        return false;
    }
    if (const JsonValue* transform = args.Find(objectKey)) {
        if (!transform->IsObject()) {
            setIssue(issue, "invalid_argument", std::string(objectKey) + " must be an object");
            return false;
        }
        if (!readTransformFields(*transform, objectKey, out, issue)) {
            return false;
        }
    }
    return true;
}

CommandResult executeEntityCreate(std::string_view command, const JsonValue& args,
                                  const CommandContext& context) {
    Issue issue;
    if (!validateFields(
            args, {"name", "parent", "transform", "position", "rotation", "scale", "components"},
            {}, &issue)) {
        return failure(command, issue);
    }

    hbn::PersistentId parent;
    bool parentPresent = false;
    if (!readId(args, "parent", parent, false, parentPresent, "parent", &issue)) {
        return failure(command, issue);
    }
    if (parentPresent && parent.valid() && context.world->lookup(parent) == entt::null) {
        setIssue(&issue, "not_found",
                 "parent entity " + std::to_string(parent.value) + " not found");
        return failure(command, issue);
    }

    TransformInput transform;
    if (!readTransformArg(args, "transform", transform, &issue)) {
        return failure(command, issue);
    }

    std::vector<std::pair<const ComponentSpec*, JsonValue>> components;
    if (const JsonValue* componentObject = args.Find("components")) {
        if (!componentObject->IsObject()) {
            setIssue(&issue, "invalid_argument", "components must be an object");
            return failure(command, issue);
        }
        for (const auto& [type, values] : componentObject->object_value) {
            const ComponentSpec* spec = findComponentSpec(type);
            if (spec == nullptr) {
                setIssue(&issue, "unknown_component", "unknown component: " + type);
                return failure(command, issue);
            }
            if (!values.IsObject()) {
                setIssue(&issue, "invalid_argument", "component " + type + " must be an object");
                return failure(command, issue);
            }
            if (!values.object_value.empty() && spec->validate == nullptr) {
                setIssue(&issue, "unsupported_component",
                         "component codec is not implemented: " + type);
                return failure(command, issue);
            }
            if (!values.object_value.empty() && !spec->validate(values, context.assets, &issue)) {
                return failure(command, issue);
            }
            components.emplace_back(spec, values);
        }
    }

    std::string name;
    if (!readString(args, "name", name, true, "name", &issue)) {
        return failure(command, issue);
    }
    if (name.empty()) {
        setIssue(&issue, "invalid_argument", "name must not be empty");
        return failure(command, issue);
    }

    notifyBefore(context);
    hbn::World& world = *context.world;
    const hbn::PersistentId created = world.commands().create(
        parent, [&world, name, transform, parent](const entt::entity target) {
            auto& registry = world.registry();
            registry.emplace<hbn::Name>(target, hbn::Name{name});
            hbn::LocalTransform local;
            applyTransform(transform, local);
            registry.emplace<hbn::LocalTransform>(target, local);
            if (parent.valid()) {
                const entt::entity parentEntity = world.lookup(parent);
                if (parentEntity != entt::null) {
                    auto& children = registry.get_or_emplace<hbn::Children>(parentEntity);
                    children.value.push_back(target);
                }
            }
        });
    world.endFrame(0.0F);

    Issue runtimeIssue;
    for (const auto& [spec, values] : components) {
        if (!queueComponentAdd(world, created, *spec, values, context.assets, true,
                               &runtimeIssue)) {
            world.commands().destroy(created);
            world.endFrame(0.0F);
            return failure(command, runtimeIssue);
        }
    }
    world.endFrame(0.0F);
    notifyAfter(context);

    JsonValue result = successJson();
    addMember(result, "id", makeNumber(static_cast<double>(created.value)));
    addMember(result, "name", makeString(name));
    if (parent.valid()) {
        addMember(result, "parent", makeNumber(static_cast<double>(parent.value)));
    }
    return success("created entity " + std::to_string(created.value), std::move(result));
}

CommandResult executeEntityDestroy(std::string_view command, const JsonValue& args,
                                   const CommandContext& context) {
    Issue issue;
    if (!validateFields(args, {"id"}, {}, &issue)) {
        return failure(command, issue);
    }
    bool present = false;
    hbn::PersistentId id;
    if (!readId(args, "id", id, true, present, "id", &issue)) {
        return failure(command, issue);
    }
    (void)present;
    entt::entity entity = entt::null;
    if (!lookupEntity(context, id, entity, &issue)) {
        return failure(command, issue);
    }

    notifyBefore(context);
    hbn::World& world = *context.world;
    const auto* parent = world.registry().try_get<hbn::Parent>(entity);
    const entt::entity parentEntity = parent != nullptr ? parent->value : entt::null;

    std::vector<hbn::PersistentId> doomed;
    std::unordered_set<entt::entity> visited;
    std::vector<entt::entity> pending{entity};
    while (!pending.empty()) {
        const entt::entity current = pending.back();
        pending.pop_back();
        if (!world.registry().valid(current) || !visited.insert(current).second) {
            continue;
        }
        doomed.push_back(world.persistentId(current));
        if (const auto* children = world.registry().try_get<hbn::Children>(current)) {
            for (const entt::entity child : children->value) {
                if (world.registry().valid(child)) {
                    pending.push_back(child);
                }
            }
        }
    }
    for (const hbn::PersistentId doomedId : doomed) {
        if (doomedId.valid()) {
            world.commands().destroy(doomedId);
        }
    }
    world.endFrame(0.0F);
    if (parentEntity != entt::null && world.registry().valid(parentEntity)) {
        auto* children = world.registry().try_get<hbn::Children>(parentEntity);
        if (children != nullptr) {
            children->value.erase(
                std::remove(children->value.begin(), children->value.end(), entity),
                children->value.end());
        }
    }
    notifyAfter(context);

    JsonValue result = successJson();
    addMember(result, "id", makeNumber(static_cast<double>(id.value)));
    return success("destroyed entity " + std::to_string(id.value), std::move(result));
}

CommandResult executeEntityDuplicate(std::string_view command, const JsonValue& args,
                                     const CommandContext& context) {
    Issue issue;
    if (!validateFields(args, {"id", "parent"}, {}, &issue)) {
        return failure(command, issue);
    }
    bool idPresent = false;
    hbn::PersistentId sourceId;
    if (!readId(args, "id", sourceId, true, idPresent, "id", &issue)) {
        return failure(command, issue);
    }
    (void)idPresent;
    entt::entity source = entt::null;
    if (!lookupEntity(context, sourceId, source, &issue)) {
        return failure(command, issue);
    }

    bool parentPresent = false;
    hbn::PersistentId parent;
    if (!readId(args, "parent", parent, false, parentPresent, "parent", &issue)) {
        return failure(command, issue);
    }
    if (!parentPresent) {
        if (const auto* sourceParent = context.world->registry().try_get<hbn::Parent>(source)) {
            if (sourceParent->value != entt::null) {
                parent = context.world->persistentId(sourceParent->value);
            }
        }
    }
    if (parent.valid() && context.world->lookup(parent) == entt::null) {
        setIssue(&issue, "not_found",
                 "parent entity " + std::to_string(parent.value) + " not found");
        return failure(command, issue);
    }

    notifyBefore(context);
    hbn::World& world = *context.world;
    const hbn::PersistentId clone = duplicateSubtree(world, source, parent);
    world.endFrame(0.0F);
    notifyAfter(context);

    JsonValue result = successJson();
    addMember(result, "id", makeNumber(static_cast<double>(clone.value)));
    addMember(result, "source", makeNumber(static_cast<double>(sourceId.value)));
    return success("duplicated entity " + std::to_string(sourceId.value), std::move(result));
}

CommandResult executeEntityReparent(std::string_view command, const JsonValue& args,
                                    const CommandContext& context) {
    Issue issue;
    if (!validateFields(args, {"id", "parent"}, {}, &issue)) {
        return failure(command, issue);
    }
    bool idPresent = false;
    hbn::PersistentId id;
    if (!readId(args, "id", id, true, idPresent, "id", &issue)) {
        return failure(command, issue);
    }
    (void)idPresent;
    entt::entity child = entt::null;
    if (!lookupEntity(context, id, child, &issue)) {
        return failure(command, issue);
    }

    bool parentPresent = false;
    hbn::PersistentId parent;
    if (!readId(args, "parent", parent, false, parentPresent, "parent", &issue)) {
        return failure(command, issue);
    }
    (void)parentPresent;
    if (parent.valid() && context.world->lookup(parent) == entt::null) {
        setIssue(&issue, "not_found",
                 "parent entity " + std::to_string(parent.value) + " not found");
        return failure(command, issue);
    }
    if (id == parent) {
        setIssue(&issue, "invalid_argument", "cannot parent an entity to itself");
        return failure(command, issue);
    }

    hbn::World& world = *context.world;
    const entt::entity parentEntity = parent.valid() ? world.lookup(parent) : entt::null;
    std::unordered_set<entt::entity> visited;
    for (entt::entity cursor = parentEntity; cursor != entt::null;) {
        if (cursor == child) {
            setIssue(&issue, "invalid_argument", "reparent would create a cycle");
            return failure(command, issue);
        }
        if (!visited.insert(cursor).second) {
            setIssue(&issue, "invalid_argument", "existing hierarchy contains a cycle");
            return failure(command, issue);
        }
        const auto* parentOfCursor = world.registry().try_get<hbn::Parent>(cursor);
        cursor = parentOfCursor != nullptr ? parentOfCursor->value : entt::null;
    }

    const auto* previous = world.registry().try_get<hbn::Parent>(child);
    const entt::entity oldParent = previous != nullptr ? previous->value : entt::null;
    if (oldParent == parentEntity) {
        notifyBefore(context);
        notifyAfter(context);
        JsonValue result = successJson();
        addMember(result, "id", makeNumber(static_cast<double>(id.value)));
        return success("entity " + std::to_string(id.value) + " already has that parent",
                       std::move(result));
    }

    notifyBefore(context);
    world.commands().withComponent(
        id, [&world, child, oldParent, parentEntity](const entt::entity target) {
            auto& registry = world.registry();
            if (!registry.valid(target)) {
                return;
            }
            const auto removeChild = [child](entt::registry& current, const entt::entity parent) {
                if (parent == entt::null || !current.valid(parent)) {
                    return;
                }
                auto* children = current.try_get<hbn::Children>(parent);
                if (children == nullptr) {
                    return;
                }
                children->value.erase(
                    std::remove(children->value.begin(), children->value.end(), child),
                    children->value.end());
            };
            removeChild(registry, oldParent);
            if (parentEntity != entt::null) {
                registry.emplace_or_replace<hbn::Parent>(child, hbn::Parent{parentEntity});
                auto& children = registry.get_or_emplace<hbn::Children>(parentEntity);
                if (std::find(children.value.begin(), children.value.end(), child) ==
                    children.value.end()) {
                    children.value.push_back(child);
                }
            } else {
                registry.remove<hbn::Parent>(child);
            }
        });
    world.endFrame(0.0F);
    notifyAfter(context);

    JsonValue result = successJson();
    addMember(result, "id", makeNumber(static_cast<double>(id.value)));
    if (parent.valid()) {
        addMember(result, "parent", makeNumber(static_cast<double>(parent.value)));
    }
    return success("reparented entity " + std::to_string(id.value), std::move(result));
}

CommandResult executeEntityRename(std::string_view command, const JsonValue& args,
                                  const CommandContext& context) {
    Issue issue;
    if (!validateFields(args, {"id", "name"}, {}, &issue)) {
        return failure(command, issue);
    }
    bool idPresent = false;
    hbn::PersistentId id;
    if (!readId(args, "id", id, true, idPresent, "id", &issue)) {
        return failure(command, issue);
    }
    (void)idPresent;
    entt::entity entity = entt::null;
    if (!lookupEntity(context, id, entity, &issue)) {
        return failure(command, issue);
    }
    std::string name;
    if (!readString(args, "name", name, true, "name", &issue)) {
        return failure(command, issue);
    }
    if (name.empty()) {
        setIssue(&issue, "invalid_argument", "name must not be empty");
        return failure(command, issue);
    }

    notifyBefore(context);
    hbn::World& world = *context.world;
    world.commands().withComponent(id, [&world, name](const entt::entity target) {
        world.registry().get_or_emplace<hbn::Name>(target).value = name;
    });
    world.endFrame(0.0F);
    notifyAfter(context);

    JsonValue result = successJson();
    addMember(result, "id", makeNumber(static_cast<double>(id.value)));
    addMember(result, "name", makeString(name));
    return success("renamed entity " + std::to_string(id.value), std::move(result));
}

CommandResult executeEntityTransform(std::string_view command, const JsonValue& args,
                                     const CommandContext& context) {
    Issue issue;
    if (!validateFields(args, {"id", "transform", "position", "rotation", "scale"}, {}, &issue)) {
        return failure(command, issue);
    }
    bool idPresent = false;
    hbn::PersistentId id;
    if (!readId(args, "id", id, true, idPresent, "id", &issue)) {
        return failure(command, issue);
    }
    (void)idPresent;
    entt::entity entity = entt::null;
    if (!lookupEntity(context, id, entity, &issue)) {
        return failure(command, issue);
    }
    TransformInput input;
    if (!readTransformArg(args, "transform", input, &issue)) {
        return failure(command, issue);
    }
    if (!input.any()) {
        setIssue(&issue, "invalid_argument",
                 "at least one of position, rotation, or scale is required");
        return failure(command, issue);
    }

    notifyBefore(context);
    hbn::World& world = *context.world;
    world.commands().withComponent(id, [&world, input](const entt::entity target) {
        auto& transform = world.registry().get_or_emplace<hbn::LocalTransform>(target);
        applyTransform(input, transform);
    });
    world.endFrame(0.0F);
    notifyAfter(context);

    JsonValue result = successJson();
    addMember(result, "id", makeNumber(static_cast<double>(id.value)));
    return success("transformed entity " + std::to_string(id.value), std::move(result));
}

CommandResult executeEntityEnable(std::string_view command, const JsonValue& args,
                                  const CommandContext& context) {
    Issue issue;
    if (!validateFields(args, {"id", "enabled"}, {}, &issue)) {
        return failure(command, issue);
    }
    bool idPresent = false;
    hbn::PersistentId id;
    if (!readId(args, "id", id, true, idPresent, "id", &issue)) {
        return failure(command, issue);
    }
    (void)idPresent;
    entt::entity entity = entt::null;
    if (!lookupEntity(context, id, entity, &issue)) {
        return failure(command, issue);
    }
    bool enabled = true;
    if (!readBool(args, "enabled", enabled, true, "enabled", &issue)) {
        return failure(command, issue);
    }

    notifyBefore(context);
    hbn::World& world = *context.world;
    world.commands().withComponent(id, [&world, enabled](const entt::entity target) {
        if (enabled) {
            world.registry().remove<hbn::Disabled>(target);
        } else {
            world.registry().emplace_or_replace<hbn::Disabled>(target, hbn::Disabled{1});
        }
    });
    world.endFrame(0.0F);
    notifyAfter(context);

    JsonValue result = successJson();
    addMember(result, "id", makeNumber(static_cast<double>(id.value)));
    addMember(result, "enabled", makeBool(enabled));
    return success(std::string(enabled ? "enabled" : "disabled") + " entity " +
                       std::to_string(id.value),
                   std::move(result));
}

CommandResult executeEntityGet(std::string_view command, const JsonValue& args,
                               const CommandContext& context) {
    Issue issue;
    if (!validateFields(args, {"id", "components"}, {}, &issue)) {
        return failure(command, issue);
    }
    bool idPresent = false;
    hbn::PersistentId id;
    if (!readId(args, "id", id, true, idPresent, "id", &issue)) {
        return failure(command, issue);
    }
    (void)idPresent;
    entt::entity entity = entt::null;
    if (!lookupEntity(context, id, entity, &issue)) {
        return failure(command, issue);
    }
    std::string componentsMode = "full";
    if (!readString(args, "components", componentsMode, false, "components", &issue)) {
        return failure(command, issue);
    }
    if (componentsMode != "none" && componentsMode != "types" && componentsMode != "full") {
        setIssue(&issue, "invalid_argument", "components must be none, types, or full");
        return failure(command, issue);
    }

    const hbn::World& world = *context.world;
    const entt::registry& registry = world.registry();
    JsonValue result = successJson();
    addMember(result, "id", makeNumber(static_cast<double>(id.value)));
    const auto* parent = registry.try_get<hbn::Parent>(entity);
    if (parent != nullptr && parent->value != entt::null) {
        addMember(result, "parent",
                  makeNumber(static_cast<double>(world.persistentId(parent->value).value)));
    } else {
        addMember(result, "parent", makeNumber(0.0));
    }
    const auto* name = registry.try_get<hbn::Name>(entity);
    addMember(result, "name", makeString(name != nullptr ? name->value : std::string{}));
    addMember(result, "disabled", makeBool(registry.try_get<hbn::Disabled>(entity) != nullptr));

    if (componentsMode != "none") {
        JsonValue types = makeArray();
        for (const ComponentSpec& spec : kComponentSpecs) {
            if (spec.has != nullptr && spec.has(registry, entity)) {
                addElement(types, makeString(spec.name));
            }
        }
        addMember(result, "componentTypes", std::move(types));
    }
    if (componentsMode == "full") {
        JsonValue components = makeObject();
        for (const ComponentSpec& spec : kComponentSpecs) {
            if (spec.get == nullptr || spec.has == nullptr || !spec.has(registry, entity)) {
                continue;
            }
            JsonValue component;
            if (!spec.get(registry, entity, component, &issue)) {
                return failure(command, issue);
            }
            addMember(components, std::string(spec.name), std::move(component));
        }
        addMember(result, "components", std::move(components));
    }
    return success("entity " + std::to_string(id.value), std::move(result));
}

CommandResult executeEntityList(std::string_view command, const JsonValue& args,
                                const CommandContext& context) {
    Issue issue;
    if (!validateFields(args, {"filter"}, {}, &issue)) {
        return failure(command, issue);
    }
    std::string filter;
    if (!readString(args, "filter", filter, false, "filter", &issue)) {
        return failure(command, issue);
    }

    const hbn::World& world = *context.world;
    struct Row {
        hbn::PersistentId id;
        std::string name;
        hbn::PersistentId parent;
        bool disabled = false;
    };
    std::vector<Row> rows;
    for (const auto [entity, id] : world.registry().view<const hbn::PersistentId>().each()) {
        const auto* name = world.registry().try_get<hbn::Name>(entity);
        const std::string entityName = name != nullptr ? name->value : std::string{};
        if (!containsFold(entityName, filter)) {
            continue;
        }
        Row row;
        row.id = id;
        row.name = entityName;
        if (const auto* parent = world.registry().try_get<hbn::Parent>(entity);
            parent != nullptr && parent->value != entt::null) {
            row.parent = world.persistentId(parent->value);
        }
        row.disabled = world.registry().try_get<hbn::Disabled>(entity) != nullptr;
        rows.push_back(std::move(row));
    }
    std::sort(rows.begin(), rows.end(),
              [](const Row& left, const Row& right) { return left.id.value < right.id.value; });

    JsonValue result = successJson();
    JsonValue entities = makeArray();
    for (const Row& row : rows) {
        JsonValue item = makeObject();
        addMember(item, "id", makeNumber(static_cast<double>(row.id.value)));
        addMember(item, "name", makeString(row.name));
        addMember(item, "parent", makeNumber(static_cast<double>(row.parent.value)));
        addMember(item, "disabled", makeBool(row.disabled));
        addElement(entities, std::move(item));
    }
    addMember(result, "entities", std::move(entities));
    return success(std::to_string(rows.size()) + " entities", std::move(result));
}

CommandResult executeComponentList(std::string_view command, const JsonValue& args,
                                   const CommandContext& context) {
    Issue issue;
    if (!validateFields(args, {"entity"}, {}, &issue)) {
        return failure(command, issue);
    }
    hbn::PersistentId id;
    entt::entity entity = entt::null;
    if (!readEntityArg(args, context, id, entity, &issue)) {
        return failure(command, issue);
    }

    JsonValue result = successJson();
    addMember(result, "entity", makeNumber(static_cast<double>(id.value)));
    JsonValue components = makeArray();
    for (const ComponentSpec& spec : kComponentSpecs) {
        if (spec.has != nullptr && spec.has(context.world->registry(), entity)) {
            addElement(components, makeString(spec.name));
        }
    }
    addMember(result, "components", std::move(components));
    return success("components of " + std::to_string(id.value), std::move(result));
}

CommandResult executeComponentSchema(std::string_view command, const JsonValue& args,
                                     const CommandContext& context) {
    (void)context;
    Issue issue;
    if (!validateFields(args, {"type"}, {}, &issue)) {
        return failure(command, issue);
    }
    std::string type;
    if (!readString(args, "type", type, false, "type", &issue)) {
        return failure(command, issue);
    }
    JsonValue result = successJson();
    if (type.empty()) {
        addMember(result, "components", componentSchemaArray());
        return success("component schema", std::move(result));
    }
    const ComponentSpec* spec = findComponentSpec(type);
    if (spec == nullptr) {
        setIssue(&issue, "unknown_component", "unknown component: " + type);
        return failure(command, issue);
    }
    addMember(result, "type", makeString(spec->name));
    addMember(result, "supported", makeBool(spec->supported));
    addMember(result, "fields", componentFieldsJson(*spec));
    return success(type, std::move(result));
}

CommandResult executeComponentGet(std::string_view command, const JsonValue& args,
                                  const CommandContext& context) {
    Issue issue;
    if (!validateFields(args, {"entity", "type"}, {}, &issue)) {
        return failure(command, issue);
    }
    hbn::PersistentId id;
    entt::entity entity = entt::null;
    if (!readEntityArg(args, context, id, entity, &issue)) {
        return failure(command, issue);
    }
    const ComponentSpec* spec = nullptr;
    std::string type;
    if (!readComponentType(args, spec, type, &issue)) {
        return failure(command, issue);
    }
    if (spec->has == nullptr || !spec->has(context.world->registry(), entity)) {
        setIssue(&issue, "not_found", "component not found: " + type);
        return failure(command, issue);
    }
    if (spec->get == nullptr) {
        setIssue(&issue, "unsupported_component", "component codec is not implemented: " + type);
        return failure(command, issue);
    }

    JsonValue component;
    if (!spec->get(context.world->registry(), entity, component, &issue)) {
        return failure(command, issue);
    }
    JsonValue result = successJson();
    addMember(result, "entity", makeNumber(static_cast<double>(id.value)));
    addMember(result, "type", makeString(spec->name));
    addMember(result, "component", std::move(component));
    return success(type + " of " + std::to_string(id.value), std::move(result));
}

CommandResult executeComponentSet(std::string_view command, const JsonValue& args,
                                  const CommandContext& context) {
    Issue issue;
    hbn::PersistentId id;
    entt::entity entity = entt::null;
    if (!readEntityArg(args, context, id, entity, &issue)) {
        return failure(command, issue);
    }
    const ComponentSpec* spec = nullptr;
    std::string type;
    if (!readComponentType(args, spec, type, &issue)) {
        return failure(command, issue);
    }
    JsonValue values;
    if (!readComponentValues(args, values, &issue)) {
        return failure(command, issue);
    }
    if (spec->has == nullptr || !spec->has(context.world->registry(), entity)) {
        setIssue(&issue, "not_found", "component not found: " + type);
        return failure(command, issue);
    }
    if (spec->set == nullptr) {
        setIssue(&issue, "unsupported_component", "component codec is not implemented: " + type);
        return failure(command, issue);
    }
    if (!values.object_value.empty() && !spec->validate(values, context.assets, &issue)) {
        return failure(command, issue);
    }

    notifyBefore(context);
    hbn::World& world = *context.world;
    const ComponentSpec* capturedSpec = spec;
    const hbn::asset::AssetService* assets = context.assets;
    world.commands().withComponent(
        id, [&world, capturedSpec, values, assets](const entt::entity target) {
            static_cast<void>(capturedSpec->set(world.registry(), target, values, assets, nullptr));
        });
    world.endFrame(0.0F);
    notifyAfter(context);

    JsonValue result = successJson();
    addMember(result, "entity", makeNumber(static_cast<double>(id.value)));
    addMember(result, "type", makeString(spec->name));
    return success("set " + type + " on " + std::to_string(id.value), std::move(result));
}

CommandResult executeComponentAdd(std::string_view command, const JsonValue& args,
                                  const CommandContext& context) {
    Issue issue;
    hbn::PersistentId id;
    entt::entity entity = entt::null;
    if (!readEntityArg(args, context, id, entity, &issue)) {
        return failure(command, issue);
    }
    const ComponentSpec* spec = nullptr;
    std::string type;
    if (!readComponentType(args, spec, type, &issue)) {
        return failure(command, issue);
    }
    JsonValue values;
    if (!readComponentValues(args, values, &issue)) {
        return failure(command, issue);
    }
    if (spec->has != nullptr && spec->has(context.world->registry(), entity)) {
        setIssue(&issue, "component_exists", "component already exists: " + type);
        return failure(command, issue);
    }
    if (!values.object_value.empty() && spec->validate == nullptr) {
        setIssue(&issue, "unsupported_component", "component codec is not implemented: " + type);
        return failure(command, issue);
    }
    if (!values.object_value.empty() && !spec->validate(values, context.assets, &issue)) {
        return failure(command, issue);
    }

    notifyBefore(context);
    hbn::World& world = *context.world;
    const ComponentSpec* capturedSpec = spec;
    const hbn::asset::AssetService* assets = context.assets;
    world.commands().withComponent(
        id, [&world, capturedSpec, values, assets](const entt::entity target) {
            auto& registry = world.registry();
            capturedSpec->add(registry, target);
            if (!values.object_value.empty() && capturedSpec->set != nullptr) {
                static_cast<void>(capturedSpec->set(registry, target, values, assets, nullptr));
            }
        });
    world.endFrame(0.0F);
    notifyAfter(context);

    JsonValue result = successJson();
    addMember(result, "entity", makeNumber(static_cast<double>(id.value)));
    addMember(result, "type", makeString(spec->name));
    return success("added " + type + " to " + std::to_string(id.value), std::move(result));
}

CommandResult executeComponentRemove(std::string_view command, const JsonValue& args,
                                     const CommandContext& context) {
    Issue issue;
    if (!validateFields(args, {"entity", "type"}, {}, &issue)) {
        return failure(command, issue);
    }
    hbn::PersistentId id;
    entt::entity entity = entt::null;
    if (!readEntityArg(args, context, id, entity, &issue)) {
        return failure(command, issue);
    }
    const ComponentSpec* spec = nullptr;
    std::string type;
    if (!readComponentType(args, spec, type, &issue)) {
        return failure(command, issue);
    }
    if (spec->has == nullptr || !spec->has(context.world->registry(), entity)) {
        setIssue(&issue, "not_found", "component not found: " + type);
        return failure(command, issue);
    }

    notifyBefore(context);
    hbn::World& world = *context.world;
    const ComponentSpec* capturedSpec = spec;
    world.commands().withComponent(id, [&world, capturedSpec](const entt::entity target) {
        capturedSpec->remove(world.registry(), target);
    });
    world.endFrame(0.0F);
    notifyAfter(context);

    JsonValue result = successJson();
    addMember(result, "entity", makeNumber(static_cast<double>(id.value)));
    addMember(result, "type", makeString(spec->name));
    return success("removed " + type + " from " + std::to_string(id.value), std::move(result));
}

} // namespace

#endif

CommandResult EditorCommandService::execute(const std::string_view command,
                                            const std::string_view argsJson,
                                            const CommandContext& context) {
#if !defined(HBN_EDITOR_HAS_PARCEL_JSON)
    (void)command;
    (void)argsJson;
    (void)context;
    CommandResult result;
    result.errorCode = "unavailable";
    result.error = "Parcel JSON support is unavailable";
    result.text = result.error;
    result.json = schemaJson();
    return result;
#else
    if (command == "schema") {
        CommandResult result;
        result.ok = true;
        result.text = "schema";
        result.json = schemaJson();
        return result;
    }

    Issue issue;
    JsonValue args;
    if (!parseArgs(argsJson, args, &issue)) {
        return failure(command, issue);
    }

    if (command == "component.schema") {
        return executeComponentSchema(command, args, context);
    }

    if (!requireWorld(context, &issue)) {
        return failure(command, issue);
    }

    if (command == "entity.create") {
        return executeEntityCreate(command, args, context);
    }
    if (command == "entity.destroy") {
        return executeEntityDestroy(command, args, context);
    }
    if (command == "entity.duplicate") {
        return executeEntityDuplicate(command, args, context);
    }
    if (command == "entity.reparent") {
        return executeEntityReparent(command, args, context);
    }
    if (command == "entity.rename") {
        return executeEntityRename(command, args, context);
    }
    if (command == "entity.transform") {
        return executeEntityTransform(command, args, context);
    }
    if (command == "entity.enable") {
        return executeEntityEnable(command, args, context);
    }
    if (command == "entity.get") {
        return executeEntityGet(command, args, context);
    }
    if (command == "entity.list") {
        return executeEntityList(command, args, context);
    }
    if (command == "component.list") {
        return executeComponentList(command, args, context);
    }
    if (command == "component.get") {
        return executeComponentGet(command, args, context);
    }
    if (command == "component.set") {
        return executeComponentSet(command, args, context);
    }
    if (command == "component.add") {
        return executeComponentAdd(command, args, context);
    }
    if (command == "component.remove") {
        return executeComponentRemove(command, args, context);
    }

    setIssue(&issue, "unknown_command", "unknown command: " + std::string(command));
    return failure(command, issue);
#endif
}

std::vector<EditorCommandInfo> EditorCommandService::commands() const {
    return {
        {"schema", "describe command and component schema", false},
        {"entity.create", "create an entity", true},
        {"entity.destroy", "destroy an entity", true},
        {"entity.duplicate", "duplicate an entity", true},
        {"entity.reparent", "change an entity parent", true},
        {"entity.rename", "rename an entity", true},
        {"entity.transform", "edit entity transform", true},
        {"entity.enable", "enable or disable an entity", true},
        {"entity.get", "read an entity", false},
        {"entity.list", "list entities", false},
        {"component.schema", "describe a component", false},
        {"component.list", "list entity components", false},
        {"component.get", "read an entity component", false},
        {"component.set", "edit an entity component", true},
        {"component.add", "add an entity component", true},
        {"component.remove", "remove an entity component", true},
    };
}

std::string EditorCommandService::schemaJson() const {
#if defined(HBN_EDITOR_HAS_PARCEL_JSON)
    return parcel::assets::SerializeJson(schemaValue());
#else
    return R"({"ok":false,"error":{"code":"unavailable","message":"Parcel JSON support is unavailable"}})";
#endif
}

} // namespace hbn::editor
