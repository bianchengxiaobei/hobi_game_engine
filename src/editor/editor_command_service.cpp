#include <hbn/editor/editor_command_service.hpp>

#include <hbn/asset/asset.hpp>
#include <hbn/scene/components.hpp>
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
                        {"clip", "bus", "volume", "pitch", "loop", "playOnAwake", "spatial",
                         "minDistance", "maxDistance"},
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
        !readFloat(values, "volume", source.volume, "AudioSource.volume", issue) ||
        !readFloat(values, "pitch", source.pitch, "AudioSource.pitch", issue) ||
        !readBool(values, "loop", source.loop, false, "AudioSource.loop", issue) ||
        !readBool(values, "playOnAwake", source.playOnAwake, false, "AudioSource.playOnAwake",
                  issue) ||
        !readBool(values, "spatial", source.spatial, false, "AudioSource.spatial", issue) ||
        !readFloat(values, "minDistance", source.minDistance, "AudioSource.minDistance", issue) ||
        !readFloat(values, "maxDistance", source.maxDistance, "AudioSource.maxDistance", issue)) {
        return false;
    }
    if (source.volume < 0.0F || !(source.pitch > 0.0F) || source.minDistance < 0.0F ||
        !(source.maxDistance > source.minDistance)) {
        setIssue(issue, "invalid_argument", "AudioSource volume/pitch/distance is invalid");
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
    addMember(out, "volume", makeNumber(source->volume));
    addMember(out, "pitch", makeNumber(source->pitch));
    addMember(out, "loop", makeBool(source->loop));
    addMember(out, "playOnAwake", makeBool(source->playOnAwake));
    addMember(out, "spatial", makeBool(source->spatial));
    addMember(out, "minDistance", makeNumber(source->minDistance));
    addMember(out, "maxDistance", makeNumber(source->maxDistance));
    return true;
}

bool validateAnimationPlayer(const JsonValue& values, const hbn::asset::AssetService* assets,
                             Issue* issue) {
    if (!validateFields(
            values, {"clips", "clipIndex", "speed", "time", "playing", "loop", "applyRootMotion"},
            "AnimationPlayer", issue)) {
        return false;
    }
    if (const JsonValue* clips = values.Find("clips")) {
        std::vector<hbn::asset::AssetGuid> guids;
        if (!readAssetGuidArray(*clips, assets, guids, "AnimationPlayer.clips", issue)) {
            return false;
        }
    }
    hbn::AnimationPlayer player;
    bool loop = false;
    if (!readI32(values, "clipIndex", player.clipIndex, false, "AnimationPlayer.clipIndex",
                 issue) ||
        !readFloat(values, "speed", player.speed, "AnimationPlayer.speed", issue) ||
        !readFloat(values, "time", player.time, "AnimationPlayer.time", issue) ||
        !readBool(values, "playing", player.playing, false, "AnimationPlayer.playing", issue) ||
        !readBool(values, "loop", loop, false, "AnimationPlayer.loop", issue) ||
        !readBool(values, "applyRootMotion", player.applyRootMotion, false,
                  "AnimationPlayer.applyRootMotion", issue)) {
        return false;
    }
    if (player.clipIndex < 0 || !std::isfinite(player.speed) || !std::isfinite(player.time)) {
        setIssue(issue, "invalid_argument", "AnimationPlayer clipIndex/speed/time is invalid");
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
    static_cast<void>(
        readI32(values, "clipIndex", player.clipIndex, false, "AnimationPlayer.clipIndex", issue));
    static_cast<void>(readFloat(values, "speed", player.speed, "AnimationPlayer.speed", issue));
    static_cast<void>(readFloat(values, "time", player.time, "AnimationPlayer.time", issue));
    static_cast<void>(
        readBool(values, "playing", player.playing, false, "AnimationPlayer.playing", issue));
    bool loop = player.sequenceMode == hbn::AnimationSequenceMode::Loop;
    if (values.Find("loop") != nullptr) {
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
    addMember(out, "clipIndex", makeNumber(player->clipIndex));
    addMember(out, "speed", makeNumber(player->speed));
    addMember(out, "time", makeNumber(player->time));
    addMember(out, "playing", makeBool(player->playing));
    addMember(out, "loop", makeBool(player->sequenceMode == hbn::AnimationSequenceMode::Loop));
    addMember(out, "applyRootMotion", makeBool(player->applyRootMotion));
    return true;
}

#if defined(HBN_EDITOR_HAS_VFX)
bool validateVfxEmitter(const JsonValue& values, const hbn::asset::AssetService* assets,
                        Issue* issue) {
    (void)assets;
    if (!validateFields(
            values,
            {"assetPath", "emissionRate", "lifetime", "startSpeed", "size", "color", "playing"},
            "VfxEmitter", issue)) {
        return false;
    }
    std::string assetPath;
    hbn::vfx::VfxEmitter emitter;
    if (!readString(values, "assetPath", assetPath, false, "VfxEmitter.assetPath", issue) ||
        !readFloat(values, "emissionRate", emitter.effect.emissionRate, "VfxEmitter.emissionRate",
                   issue) ||
        !readFloat(values, "lifetime", emitter.effect.lifetime, "VfxEmitter.lifetime", issue) ||
        !readFloat(values, "startSpeed", emitter.effect.startSpeed, "VfxEmitter.startSpeed",
                   issue) ||
        !readFloat(values, "size", emitter.effect.size, "VfxEmitter.size", issue) ||
        !readBool(values, "playing", emitter.playing, false, "VfxEmitter.playing", issue)) {
        return false;
    }
    if (const JsonValue* color = values.Find("color")) {
        if (!readVec4(*color, "VfxEmitter.color", emitter.effect.color, issue)) {
            return false;
        }
    }
    if (emitter.effect.emissionRate < 0.0F || !(emitter.effect.lifetime > 0.0F) ||
        emitter.effect.startSpeed < 0.0F || emitter.effect.size < 0.0F) {
        setIssue(issue, "invalid_argument", "VfxEmitter emission/lifetime/speed/size is invalid");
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
        readString(values, "assetPath", emitter.assetPath, false, "VfxEmitter.assetPath", issue));
    static_cast<void>(readFloat(values, "emissionRate", emitter.effect.emissionRate,
                                "VfxEmitter.emissionRate", issue));
    static_cast<void>(
        readFloat(values, "lifetime", emitter.effect.lifetime, "VfxEmitter.lifetime", issue));
    static_cast<void>(
        readFloat(values, "startSpeed", emitter.effect.startSpeed, "VfxEmitter.startSpeed", issue));
    static_cast<void>(readFloat(values, "size", emitter.effect.size, "VfxEmitter.size", issue));
    if (const JsonValue* color = values.Find("color")) {
        static_cast<void>(readVec4(*color, "VfxEmitter.color", emitter.effect.color, issue));
    }
    static_cast<void>(
        readBool(values, "playing", emitter.playing, false, "VfxEmitter.playing", issue));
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
    addMember(out, "assetPath", makeString(emitter->assetPath));
    addMember(out, "emissionRate", makeNumber(emitter->effect.emissionRate));
    addMember(out, "lifetime", makeNumber(emitter->effect.lifetime));
    addMember(out, "startSpeed", makeNumber(emitter->effect.startSpeed));
    addMember(out, "size", makeNumber(emitter->effect.size));
    addMember(out, "color", vec4Json(emitter->effect.color));
    addMember(out, "playing", makeBool(emitter->playing));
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
constexpr FieldSpec kAudioSourceFields[] = {
    {"clip", "asset"},   {"bus", "string"},         {"volume", "number"},
    {"pitch", "number"}, {"loop", "bool"},          {"playOnAwake", "bool"},
    {"spatial", "bool"}, {"minDistance", "number"}, {"maxDistance", "number"}};
constexpr FieldSpec kAnimationPlayerFields[] = {
    {"clips", "asset[]"}, {"clipIndex", "int32"}, {"speed", "number"},        {"time", "number"},
    {"playing", "bool"},  {"loop", "bool"},       {"applyRootMotion", "bool"}};
#if defined(HBN_EDITOR_HAS_VFX)
constexpr FieldSpec kVfxEmitterFields[] = {{"assetPath", "string"}, {"emissionRate", "number"},
                                           {"lifetime", "number"},  {"startSpeed", "number"},
                                           {"size", "number"},      {"color", "vec4"},
                                           {"playing", "bool"}};
#endif

const ComponentSpec kComponentSpecs[] = {
    ComponentSpec{"Name", true, std::span<const FieldSpec>(kNameFields), &validateName, &setName,
                  &getName, &hasComponent<hbn::Name>, &addDefaultComponent<hbn::Name>,
                  &removeComponent<hbn::Name>},
    ComponentSpec{"Layer", true, std::span<const FieldSpec>(kLayerFields), &validateLayer,
                  &setLayer, &getLayer, &hasComponent<hbn::Layer>, &addDefaultComponent<hbn::Layer>,
                  &removeComponent<hbn::Layer>},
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
    ComponentSpec{"AnimationPlayer", true, std::span<const FieldSpec>(kAnimationPlayerFields),
                  &validateAnimationPlayer, &setAnimationPlayer, &getAnimationPlayer,
                  &hasComponent<hbn::AnimationPlayer>, &addDefaultComponent<hbn::AnimationPlayer>,
                  &removeComponent<hbn::AnimationPlayer>},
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
    copyComponent<hbn::AnimationPlayer>(sourceRegistry, source, targetRegistry, target);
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

std::string EditorCommandService::schemaJson() const {
#if defined(HBN_EDITOR_HAS_PARCEL_JSON)
    return parcel::assets::SerializeJson(schemaValue());
#else
    return R"({"ok":false,"error":{"code":"unavailable","message":"Parcel JSON support is unavailable"}})";
#endif
}

} // namespace hbn::editor
