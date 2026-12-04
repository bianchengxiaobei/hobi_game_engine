#include <hbn/vfx/vfx.hpp>

#include "vfx_gpu_backend.hpp"

#include <hbn/vfx/vfx_asset.hpp>

#include <hbn/asset/render_assets.hpp>
#include <hbn/core/log.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
#include <render/scene/render_scene.h>
#endif

#if defined(HBN_HAS_HBG)
#include <hbn/components/render.hpp>
#endif

#if defined(HBN_HAS_HDRP)
#include <hbn/render/world_transform.hpp>
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hbn::vfx {
namespace {

struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string string;
    std::vector<JsonValue> array;
    std::vector<std::pair<std::string, JsonValue>> object;

    const JsonValue* find(const std::string_view key) const noexcept {
        if (type != Type::Object) {
            return nullptr;
        }
        for (const auto& [name, value] : object) {
            if (name == key) {
                return &value;
            }
        }
        return nullptr;
    }
};

bool jsonFail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

class JsonParser {
  public:
    explicit JsonParser(const std::string_view text) : text_(text) {}

    bool parse(JsonValue& value, std::string* error) {
        skipWhitespace();
        if (!parseValue(value, 0)) {
            if (error != nullptr) {
                *error = errorText();
            }
            return false;
        }
        skipWhitespace();
        if (position_ != text_.size()) {
            if (error != nullptr) {
                *error = errorText("unexpected trailing characters");
            }
            return false;
        }
        return true;
    }

  private:
    bool parseValue(JsonValue& value, const int depth) {
        if (depth > 64) {
            return fail("nesting is too deep");
        }
        if (position_ >= text_.size()) {
            return fail("unexpected end of input");
        }
        switch (text_[position_]) {
        case '{':
            return parseObject(value, depth + 1);
        case '[':
            return parseArray(value, depth + 1);
        case '"':
            value.type = JsonValue::Type::String;
            return parseString(value.string);
        case 't':
            if (text_.substr(position_, 4) == "true") {
                value.type = JsonValue::Type::Bool;
                value.boolean = true;
                position_ += 4;
                return true;
            }
            return fail("invalid literal");
        case 'f':
            if (text_.substr(position_, 5) == "false") {
                value.type = JsonValue::Type::Bool;
                value.boolean = false;
                position_ += 5;
                return true;
            }
            return fail("invalid literal");
        case 'n':
            if (text_.substr(position_, 4) == "null") {
                value.type = JsonValue::Type::Null;
                position_ += 4;
                return true;
            }
            return fail("invalid literal");
        default:
            return parseNumber(value);
        }
    }

    bool parseObject(JsonValue& value, const int depth) {
        value.type = JsonValue::Type::Object;
        ++position_;
        skipWhitespace();
        if (position_ < text_.size() && text_[position_] == '}') {
            ++position_;
            return true;
        }
        while (position_ < text_.size()) {
            if (text_[position_] != '"') {
                return fail("object keys must be strings");
            }
            std::string key;
            if (!parseString(key)) {
                return false;
            }
            skipWhitespace();
            if (position_ >= text_.size() || text_[position_] != ':') {
                return fail("expected ':' after object key");
            }
            ++position_;
            skipWhitespace();
            JsonValue child;
            if (!parseValue(child, depth)) {
                return false;
            }
            value.object.emplace_back(std::move(key), std::move(child));
            skipWhitespace();
            if (position_ >= text_.size()) {
                return fail("unterminated object");
            }
            if (text_[position_] == '}') {
                ++position_;
                return true;
            }
            if (text_[position_] != ',') {
                return fail("expected ',' or '}' in object");
            }
            ++position_;
            skipWhitespace();
        }
        return fail("unterminated object");
    }

    bool parseArray(JsonValue& value, const int depth) {
        value.type = JsonValue::Type::Array;
        ++position_;
        skipWhitespace();
        if (position_ < text_.size() && text_[position_] == ']') {
            ++position_;
            return true;
        }
        while (position_ < text_.size()) {
            JsonValue child;
            if (!parseValue(child, depth)) {
                return false;
            }
            value.array.push_back(std::move(child));
            skipWhitespace();
            if (position_ >= text_.size()) {
                return fail("unterminated array");
            }
            if (text_[position_] == ']') {
                ++position_;
                return true;
            }
            if (text_[position_] != ',') {
                return fail("expected ',' or ']' in array");
            }
            ++position_;
            skipWhitespace();
        }
        return fail("unterminated array");
    }

    bool parseString(std::string& out) {
        if (position_ >= text_.size() || text_[position_] != '"') {
            return fail("expected string");
        }
        ++position_;
        out.clear();
        while (position_ < text_.size()) {
            const unsigned char value = static_cast<unsigned char>(text_[position_++]);
            if (value == '"') {
                return true;
            }
            if (value < 0x20U) {
                return fail("string contains a control character");
            }
            if (value != '\\') {
                out.push_back(static_cast<char>(value));
                continue;
            }
            if (position_ >= text_.size()) {
                return fail("unterminated string escape");
            }
            const char escape = text_[position_++];
            switch (escape) {
            case '"':
                out.push_back('"');
                break;
            case '\\':
                out.push_back('\\');
                break;
            case '/':
                out.push_back('/');
                break;
            case 'b':
                out.push_back('\b');
                break;
            case 'f':
                out.push_back('\f');
                break;
            case 'n':
                out.push_back('\n');
                break;
            case 'r':
                out.push_back('\r');
                break;
            case 't':
                out.push_back('\t');
                break;
            case 'u': {
                std::uint32_t codePoint = 0;
                if (!parseHex4(codePoint)) {
                    return false;
                }
                if (codePoint >= 0xD800U && codePoint <= 0xDBFFU && position_ + 1 < text_.size() &&
                    text_[position_] == '\\' && text_[position_ + 1] == 'u') {
                    position_ += 2;
                    std::uint32_t low = 0;
                    if (!parseHex4(low) || low < 0xDC00U || low > 0xDFFFU) {
                        return fail("invalid UTF-16 surrogate pair");
                    }
                    codePoint = 0x10000U + ((codePoint - 0xD800U) << 10U) + (low - 0xDC00U);
                }
                appendUtf8(out, codePoint);
                break;
            }
            default:
                return fail("invalid string escape");
            }
        }
        return fail("unterminated string");
    }

    bool parseHex4(std::uint32_t& value) {
        if (position_ + 4 > text_.size()) {
            return fail("truncated unicode escape");
        }
        value = 0;
        for (int index = 0; index < 4; ++index) {
            const char digit = text_[position_++];
            value <<= 4U;
            if (digit >= '0' && digit <= '9') {
                value |= static_cast<std::uint32_t>(digit - '0');
            } else if (digit >= 'a' && digit <= 'f') {
                value |= static_cast<std::uint32_t>(digit - 'a' + 10);
            } else if (digit >= 'A' && digit <= 'F') {
                value |= static_cast<std::uint32_t>(digit - 'A' + 10);
            } else {
                return fail("invalid unicode escape");
            }
        }
        return true;
    }

    static void appendUtf8(std::string& out, const std::uint32_t codePoint) {
        if (codePoint <= 0x7FU) {
            out.push_back(static_cast<char>(codePoint));
        } else if (codePoint <= 0x7FFU) {
            out.push_back(static_cast<char>(0xC0U | (codePoint >> 6U)));
            out.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
        } else if (codePoint <= 0xFFFFU) {
            out.push_back(static_cast<char>(0xE0U | (codePoint >> 12U)));
            out.push_back(static_cast<char>(0x80U | ((codePoint >> 6U) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
        } else {
            out.push_back(static_cast<char>(0xF0U | (codePoint >> 18U)));
            out.push_back(static_cast<char>(0x80U | ((codePoint >> 12U) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | ((codePoint >> 6U) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
        }
    }

    bool parseNumber(JsonValue& value) {
        const std::size_t start = position_;
        if (position_ < text_.size() && text_[position_] == '-') {
            ++position_;
        }
        if (position_ >= text_.size()) {
            return fail("invalid number");
        }
        if (text_[position_] == '0') {
            ++position_;
        } else if (text_[position_] >= '1' && text_[position_] <= '9') {
            while (position_ < text_.size() && text_[position_] >= '0' && text_[position_] <= '9') {
                ++position_;
            }
        } else {
            return fail("invalid number");
        }
        if (position_ < text_.size() && text_[position_] == '.') {
            ++position_;
            const std::size_t digits = position_;
            while (position_ < text_.size() && text_[position_] >= '0' && text_[position_] <= '9') {
                ++position_;
            }
            if (digits == position_) {
                return fail("invalid number fraction");
            }
        }
        if (position_ < text_.size() && (text_[position_] == 'e' || text_[position_] == 'E')) {
            ++position_;
            if (position_ < text_.size() && (text_[position_] == '+' || text_[position_] == '-')) {
                ++position_;
            }
            const std::size_t digits = position_;
            while (position_ < text_.size() && text_[position_] >= '0' && text_[position_] <= '9') {
                ++position_;
            }
            if (digits == position_) {
                return fail("invalid number exponent");
            }
        }
        const std::string token(text_.substr(start, position_ - start));
        char* end = nullptr;
        const double number = std::strtod(token.c_str(), &end);
        if (end != token.c_str() + token.size() || !std::isfinite(number)) {
            return fail("invalid number");
        }
        value.type = JsonValue::Type::Number;
        value.number = number;
        return true;
    }

    void skipWhitespace() {
        while (position_ < text_.size()) {
            const char value = text_[position_];
            if (value != ' ' && value != '\t' && value != '\n' && value != '\r') {
                return;
            }
            ++position_;
        }
    }

    [[nodiscard]] std::string errorText(const std::string_view message = {}) const {
        std::string result = message.empty() ? error_ : std::string(message);
        if (result.empty()) {
            result = "invalid JSON";
        }
        result += " at byte " + std::to_string(position_);
        return result;
    }

    bool fail(std::string message) {
        error_ = std::move(message);
        return false;
    }

    std::string_view text_;
    std::size_t position_ = 0;
    std::string error_;
};

bool readJsonFloat(const JsonValue& value, float& out, const char* name, std::string* error) {
    if (value.type != JsonValue::Type::Number || !std::isfinite(value.number) ||
        std::abs(value.number) > 1.0e30) {
        return jsonFail(error, std::string(name) + " must be a finite number");
    }
    out = static_cast<float>(value.number);
    return true;
}

bool readJsonBool(const JsonValue& value, bool& out, const char* name, std::string* error) {
    if (value.type != JsonValue::Type::Bool) {
        return jsonFail(error, std::string(name) + " must be a boolean");
    }
    out = value.boolean;
    return true;
}

bool readJsonU32(const JsonValue& value, std::uint32_t& out, const char* name, std::string* error) {
    if (value.type != JsonValue::Type::Number || !std::isfinite(value.number) ||
        value.number < 0.0 || value.number > 4294967295.0 ||
        std::floor(value.number) != value.number) {
        return jsonFail(error, std::string(name) + " must be a non-negative integer");
    }
    out = static_cast<std::uint32_t>(value.number);
    return true;
}

bool readJsonVec4(const JsonValue& value, Vec4& out, const char* name, std::string* error) {
    if (value.type != JsonValue::Type::Array || value.array.size() != 4) {
        return jsonFail(error, std::string(name) + " must contain four numbers");
    }
    std::array<float, 4> values{};
    for (std::size_t index = 0; index < values.size(); ++index) {
        if (!readJsonFloat(value.array[index], values[index], name, error)) {
            return false;
        }
    }
    out = Vec4{values[0], values[1], values[2], values[3]};
    return true;
}

bool readJsonVec3(const JsonValue& value, Vec3& out, const char* name, std::string* error) {
    if (value.type != JsonValue::Type::Array || value.array.size() != 3) {
        return jsonFail(error, std::string(name) + " must contain three numbers");
    }
    std::array<float, 3> values{};
    for (std::size_t index = 0; index < values.size(); ++index) {
        if (!readJsonFloat(value.array[index], values[index], name, error)) {
            return false;
        }
    }
    out = Vec3{values[0], values[1], values[2]};
    return true;
}

const JsonValue* curveKeys(const JsonValue& value) {
    if (value.type == JsonValue::Type::Object) {
        return value.find("keys");
    }
    return &value;
}

bool readFloatCurve(const JsonValue& value, VfxFloatCurve& out, const char* name,
                    std::string* error) {
    const JsonValue* keys = curveKeys(value);
    if (keys == nullptr || keys->type != JsonValue::Type::Array) {
        return jsonFail(error, std::string(name) + " must be an array or an object with keys");
    }
    if (keys->array.size() > VfxFloatCurve::kMaxKeys) {
        return jsonFail(error, std::string(name) + " has too many keys");
    }
    out = {};
    float previousTime = -1.0f;
    for (const JsonValue& key : keys->array) {
        if (key.type != JsonValue::Type::Object) {
            return jsonFail(error, std::string(name) + " keys must be objects");
        }
        const JsonValue* time = key.find("time");
        const JsonValue* valueNode = key.find("value");
        if (time == nullptr || valueNode == nullptr) {
            return jsonFail(error, std::string(name) + " key needs time and value");
        }
        float keyTime = 0.0f;
        float keyValue = 0.0f;
        if (!readJsonFloat(*time, keyTime, "curve time", error) ||
            !readJsonFloat(*valueNode, keyValue, "curve value", error)) {
            return false;
        }
        if (keyTime < 0.0f || keyTime > 1.0f || keyTime < previousTime) {
            return jsonFail(error, std::string(name) + " keys must be sorted within [0, 1]");
        }
        out.keys[out.count++] = VfxCurveKey{keyTime, keyValue};
        previousTime = keyTime;
    }
    return true;
}

bool readColorGradient(const JsonValue& value, VfxColorGradient& out, const char* name,
                       std::string* error) {
    const JsonValue* keys = curveKeys(value);
    if (keys == nullptr || keys->type != JsonValue::Type::Array) {
        return jsonFail(error, std::string(name) + " must be an array or an object with keys");
    }
    if (keys->array.size() > VfxColorGradient::kMaxKeys) {
        return jsonFail(error, std::string(name) + " has too many keys");
    }
    out = {};
    float previousTime = -1.0f;
    for (const JsonValue& key : keys->array) {
        if (key.type != JsonValue::Type::Object) {
            return jsonFail(error, std::string(name) + " keys must be objects");
        }
        const JsonValue* time = key.find("time");
        const JsonValue* color = key.find("color");
        if (time == nullptr || color == nullptr) {
            return jsonFail(error, std::string(name) + " key needs time and color");
        }
        float keyTime = 0.0f;
        Vec4 keyColor{};
        if (!readJsonFloat(*time, keyTime, "curve time", error) ||
            !readJsonVec4(*color, keyColor, "color", error)) {
            return false;
        }
        if (keyTime < 0.0f || keyTime > 1.0f || keyTime < previousTime) {
            return jsonFail(error, std::string(name) + " keys must be sorted within [0, 1]");
        }
        out.keys[out.count++] = VfxColorKey{keyTime, keyColor};
        previousTime = keyTime;
    }
    return true;
}

bool isVfxEffectAssetPath(const std::string& path) {
    std::string lower = path;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](const unsigned char value) {
        return static_cast<char>(std::tolower(value));
    });
    return lower.ends_with(".vfx.json");
}

bool readTextFile(const std::filesystem::path& path, std::string& out, std::string* error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return jsonFail(error, "failed to open " + path.string());
    }
    out.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    if (!file.eof() && file.fail()) {
        return jsonFail(error, "failed to read " + path.string());
    }
    return true;
}

constexpr std::uint32_t kSoftImageSize = 32;

asset::AssetGuid makeGuid(const std::uint64_t salt, const std::uint64_t serial) {
    asset::AssetGuid guid;
    guid.bytes[0] = 0x56; // 'V'
    guid.bytes[1] = 0x46; // 'F'
    guid.bytes[2] = 0x58; // 'X'
    for (std::size_t index = 0; index < sizeof(serial); ++index) {
        guid.bytes[3 + index] = static_cast<std::uint8_t>((serial >> (index * 8u)) & 0xffu);
    }
    for (std::size_t index = 0; index < 5; ++index) {
        guid.bytes[11 + index] = static_cast<std::uint8_t>((salt >> (index * 8u)) & 0xffu);
    }
    return guid;
}

Mat4 localTransformMatrix(const LocalTransform& transform) {
    Quat rotation = transform.rotation;
    const float lengthSquared = rotation.x * rotation.x + rotation.y * rotation.y +
                                rotation.z * rotation.z + rotation.w * rotation.w;
    if (lengthSquared > 1.0e-12f) {
        const float inverseLength = 1.0f / std::sqrt(lengthSquared);
        rotation.x *= inverseLength;
        rotation.y *= inverseLength;
        rotation.z *= inverseLength;
        rotation.w *= inverseLength;
    } else {
        rotation = Quat::identity();
    }

    const float x = rotation.x;
    const float y = rotation.y;
    const float z = rotation.z;
    const float w = rotation.w;
    Mat4 matrix = Mat4::identity();
    matrix.values[0] = (1.0f - 2.0f * (y * y + z * z)) * transform.scale.x;
    matrix.values[1] = (2.0f * (x * y + z * w)) * transform.scale.x;
    matrix.values[2] = (2.0f * (x * z - y * w)) * transform.scale.x;
    matrix.values[4] = (2.0f * (x * y - z * w)) * transform.scale.y;
    matrix.values[5] = (1.0f - 2.0f * (x * x + z * z)) * transform.scale.y;
    matrix.values[6] = (2.0f * (y * z + x * w)) * transform.scale.y;
    matrix.values[8] = (2.0f * (x * z + y * w)) * transform.scale.z;
    matrix.values[9] = (2.0f * (y * z - x * w)) * transform.scale.z;
    matrix.values[10] = (1.0f - 2.0f * (x * x + y * y)) * transform.scale.z;
    matrix.values[12] = transform.position.x;
    matrix.values[13] = transform.position.y;
    matrix.values[14] = transform.position.z;
    return matrix;
}

Mat4 entityWorldMatrixRecursive(const World& world, const entt::entity entity,
                                std::unordered_set<entt::entity>& visiting) {
    if (entity == entt::null || !world.registry().valid(entity) ||
        !visiting.insert(entity).second) {
        return Mat4::identity();
    }
    const auto& registry = world.registry();
#if defined(HBN_HAS_HBG)
    if (const auto* transform = registry.try_get<components::LocalToWorld>(entity)) {
        visiting.erase(entity);
        return transform->value;
    }
#elif defined(HBN_HAS_HDRP)
    if (const WorldTransform* transform = registry.try_get<WorldTransform>(entity)) {
        visiting.erase(entity);
        return transform->value;
    }
#endif
    Mat4 matrix = Mat4::identity();
    if (const LocalTransform* transform = registry.try_get<LocalTransform>(entity)) {
        matrix = localTransformMatrix(*transform);
    }
    if (const Parent* parent = registry.try_get<Parent>(entity);
        parent != nullptr && parent->value != entt::null) {
        matrix = entityWorldMatrixRecursive(world, parent->value, visiting) * matrix;
    }
    visiting.erase(entity);
    return matrix;
}

Mat4 entityWorldMatrix(const World& world, const entt::entity entity) {
    std::unordered_set<entt::entity> visiting;
    return entityWorldMatrixRecursive(world, entity, visiting);
}

Vec3 transformPosition(const Mat4& matrix, const Vec3& value) {
    return Vec3{matrix.values[0] * value.x + matrix.values[4] * value.y +
                    matrix.values[8] * value.z + matrix.values[12],
                matrix.values[1] * value.x + matrix.values[5] * value.y +
                    matrix.values[9] * value.z + matrix.values[13],
                matrix.values[2] * value.x + matrix.values[6] * value.y +
                    matrix.values[10] * value.z + matrix.values[14]};
}

Vec3 normalize(const Vec3& value, const Vec3& fallback) {
    const float lengthSquared = value.x * value.x + value.y * value.y + value.z * value.z;
    if (!(lengthSquared > 1.0e-12f)) {
        return fallback;
    }
    const float inverse = 1.0f / std::sqrt(lengthSquared);
    return Vec3{value.x * inverse, value.y * inverse, value.z * inverse};
}

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
struct CameraBasis {
    Vec3 right{1.0f, 0.0f, 0.0f};
    Vec3 up{0.0f, 1.0f, 0.0f};
    Vec3 forward{0.0f, 0.0f, 1.0f};
};

CameraBasis cameraBasis(const World& world) {
    CameraBasis basis;
    const auto& registry = world.registry();
    const Camera* best = nullptr;
    entt::entity bestEntity = entt::null;
    for (const entt::entity entity : registry.view<const Camera>()) {
        const Camera& camera = registry.get<Camera>(entity);
        if (best == nullptr || camera.priority > best->priority) {
            best = &camera;
            bestEntity = entity;
        }
    }
    if (best == nullptr || bestEntity == entt::null) {
        return basis;
    }
    const Mat4 matrix = entityWorldMatrix(world, bestEntity);
    basis.right =
        normalize(Vec3{matrix.values[0], matrix.values[1], matrix.values[2]}, basis.right);
    basis.up = normalize(Vec3{matrix.values[4], matrix.values[5], matrix.values[6]}, basis.up);
    basis.forward =
        normalize(Vec3{matrix.values[8], matrix.values[9], matrix.values[10]}, basis.forward);
    return basis;
}

Mat4 billboardMatrix(const Vec3& position, const CameraBasis& basis) {
    Mat4 matrix = Mat4::identity();
    matrix.values[0] = basis.right.x;
    matrix.values[1] = basis.right.y;
    matrix.values[2] = basis.right.z;
    matrix.values[4] = basis.up.x;
    matrix.values[5] = basis.up.y;
    matrix.values[6] = basis.up.z;
    matrix.values[8] = basis.forward.x;
    matrix.values[9] = basis.forward.y;
    matrix.values[10] = basis.forward.z;
    matrix.values[12] = position.x;
    matrix.values[13] = position.y;
    matrix.values[14] = position.z;
    return matrix;
}

hbg::Bounds spriteBounds(const Vec3& position, const float size) {
    const float extent = std::max(std::abs(size) * 0.5f, 1.0e-4f);
    hbg::Bounds bounds;
    bounds.min = hbg::Vec3{position.x - extent, position.y - extent, position.z - extent};
    bounds.max = hbg::Vec3{position.x + extent, position.y + extent, position.z + extent};
    return bounds;
}
#endif

VfxGpuInstance toGpuInstance(const World& world, const entt::entity entity,
                             const VfxEmitter& emitter, const VfxEffectDesc& effect,
                             const std::string& assetPath) {
    VfxGpuInstance instance;
    instance.name = effect.name;
    instance.assetPath = assetPath;
    instance.hasWorldTransform = true;
    instance.worldTransform = entityWorldMatrix(world, entity);
    instance.enabled = emitter.playing;
    instance.playOnAwake = emitter.playOnAwake;
    instance.playRate = emitter.playRate;
    instance.randomSeed = effect.seed;
    instance.properties.reserve(emitter.properties.size() + 2u);
    const auto appendProperty = [&instance](const VfxProperty& property) {
        VfxGpuProperty value;
        value.name = property.name;
        value.kind = property.kind;
        value.values = property.values;
        instance.properties.push_back(std::move(value));
    };
    for (const VfxProperty& property : emitter.properties) {
        appendProperty(property);
    }
    if (emitter.gpuUseEffectDesc) {
        const auto hasProperty = [&emitter](const char* name) {
            return std::any_of(
                emitter.properties.begin(), emitter.properties.end(),
                [name](const VfxProperty& property) { return property.name == name; });
        };
        if (!hasProperty("Tint")) {
            VfxProperty tint;
            tint.name = "Tint";
            tint.kind = VfxPropertyKind::Color;
            tint.values = {effect.color.x, effect.color.y, effect.color.z, effect.color.w};
            appendProperty(tint);
        }
        if (!hasProperty("Size")) {
            VfxProperty size;
            size.name = "Size";
            size.kind = VfxPropertyKind::Float;
            size.values = {effect.size, 0.0f, 0.0f, 0.0f};
            appendProperty(size);
        }
    }
    return instance;
}

bool gpuAssetExists(const std::string& assetPath) {
    if (assetPath.empty()) {
        return false;
    }
    std::error_code error;
    return std::filesystem::is_regular_file(std::filesystem::path(assetPath), error) && !error;
}

std::string assetFloatText(const float value) {
    std::ostringstream out;
    out << std::setprecision(9) << value;
    return out.str();
}

std::string assetStringText(const std::string_view value) {
    std::string out;
    out.reserve(value.size() + 2U);
    out.push_back('"');
    for (const char character : value) {
        const auto byte = static_cast<unsigned char>(character);
        switch (character) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (byte < 0x20U) {
                out += "\\u00";
                constexpr char kHex[] = "0123456789abcdef";
                out.push_back(kHex[(byte >> 4U) & 0x0fU]);
                out.push_back(kHex[byte & 0x0fU]);
            } else {
                out.push_back(character);
            }
            break;
        }
    }
    out.push_back('"');
    return out;
}

std::string assetVec3Text(const Vec3& value) {
    return "[" + assetFloatText(value.x) + ", " + assetFloatText(value.y) + ", " +
           assetFloatText(value.z) + "]";
}

std::string assetVec4Text(const Vec4& value) {
    return "[" + assetFloatText(value.x) + ", " + assetFloatText(value.y) + ", " +
           assetFloatText(value.z) + ", " + assetFloatText(value.w) + "]";
}

std::string assetFloatCurveText(const VfxFloatCurve& curve) {
    std::string out = "[";
    for (std::uint32_t index = 0; index < curve.count; ++index) {
        if (index != 0U) {
            out += ", ";
        }
        out += "{\"time\": " + assetFloatText(curve.keys[index].time) +
               ", \"value\": " + assetFloatText(curve.keys[index].value) + "}";
    }
    out += "]";
    return out;
}

std::string assetColorGradientText(const VfxColorGradient& gradient) {
    std::string out = "[";
    for (std::uint32_t index = 0; index < gradient.count; ++index) {
        if (index != 0U) {
            out += ", ";
        }
        out += "{\"time\": " + assetFloatText(gradient.keys[index].time) +
               ", \"color\": " + assetVec4Text(gradient.keys[index].color) + "}";
    }
    out += "]";
    return out;
}

bool validateEffectDesc(const VfxEffectDesc& effect, std::string* error) {
    const auto fail = [error](const char* message) {
        if (error != nullptr) {
            *error = message;
        }
        return false;
    };
    if (!std::isfinite(effect.emissionRate) || effect.emissionRate < 0.0f) {
        return fail("emissionRate must be finite and non-negative");
    }
    if (!std::isfinite(effect.lifetime) || effect.lifetime <= 0.0f) {
        return fail("lifetime must be finite and positive");
    }
    if (!std::isfinite(effect.startSpeed) || !std::isfinite(effect.size) || effect.size < 0.0f ||
        !std::isfinite(effect.duration) || effect.duration < 0.0f ||
        !std::isfinite(effect.softDistance) || effect.softDistance < 0.0f) {
        return fail("vfx effect contains a non-finite or out-of-range value");
    }
    if (effect.maxParticles == 0U) {
        return fail("maxParticles must be positive");
    }
    const auto validateFloatCurve = [&](const VfxFloatCurve& curve, const char* name) {
        if (curve.count > VfxFloatCurve::kMaxKeys) {
            if (error != nullptr) {
                *error = std::string(name) + " has too many keys";
            }
            return false;
        }
        float previous = -1.0f;
        for (std::uint32_t index = 0; index < curve.count; ++index) {
            const float time = curve.keys[index].time;
            if (!std::isfinite(time) || !std::isfinite(curve.keys[index].value) || time < 0.0f ||
                time > 1.0f || time < previous) {
                if (error != nullptr) {
                    *error = std::string(name) + " keys must be sorted within [0, 1]";
                }
                return false;
            }
            previous = time;
        }
        return true;
    };
    if (!validateFloatCurve(effect.sizeOverLife, "sizeOverLife") ||
        !validateFloatCurve(effect.alphaOverLife, "alphaOverLife") ||
        !validateFloatCurve(effect.emissionOverLife, "emissionOverLife") ||
        !validateFloatCurve(effect.lifetimeOverLife, "lifetimeOverLife")) {
        return false;
    }
    if (effect.colorOverLife.count > VfxColorGradient::kMaxKeys) {
        return fail("colorOverLife has too many keys");
    }
    float previousTime = -1.0f;
    for (std::uint32_t index = 0; index < effect.colorOverLife.count; ++index) {
        const VfxColorKey& key = effect.colorOverLife.keys[index];
        if (!std::isfinite(key.time) || !std::isfinite(key.color.x) ||
            !std::isfinite(key.color.y) || !std::isfinite(key.color.z) ||
            !std::isfinite(key.color.w) || key.time < 0.0f || key.time > 1.0f ||
            key.time < previousTime) {
            return fail("colorOverLife keys must be sorted within [0, 1]");
        }
        previousTime = key.time;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace

bool validateVfxEffectAsset(const VfxEffectDesc& effect, std::string* error) {
    return validateEffectDesc(effect, error);
}

bool parseVfxEffectAsset(const std::string_view json, VfxEffectDesc& effect,
                         VfxEffectAssetMetadata& metadata, std::string* error) {
    JsonValue root;
    JsonParser parser(json);
    if (!parser.parse(root, error)) {
        return false;
    }
    if (root.type != JsonValue::Type::Object) {
        return jsonFail(error, "vfx effect asset must be a JSON object");
    }

    VfxEffectDesc parsed;
    VfxEffectAssetMetadata parsedMetadata;
    if (const JsonValue* value = root.find("name")) {
        if (value->type != JsonValue::Type::String) {
            return jsonFail(error, "name must be a string");
        }
        parsed.name = value->string;
    }
    const auto readStringField = [&](const char* field, std::string& target) {
        const JsonValue* value = root.find(field);
        if (value == nullptr) {
            return true;
        }
        if (value->type != JsonValue::Type::String) {
            return jsonFail(error, std::string(field) + " must be a string");
        }
        target = value->string;
        return true;
    };
    const auto readFloatField = [&](const char* field, float& target) {
        const JsonValue* value = root.find(field);
        return value == nullptr || readJsonFloat(*value, target, field, error);
    };
    const auto readBoolField = [&](const char* field, bool& target) {
        const JsonValue* value = root.find(field);
        return value == nullptr || readJsonBool(*value, target, field, error);
    };
    const auto readU32Field = [&](const char* field, std::uint32_t& target) {
        const JsonValue* value = root.find(field);
        return value == nullptr || readJsonU32(*value, target, field, error);
    };

    if (!readStringField("gpuAsset", parsedMetadata.gpuAssetPath) ||
        !readStringField("gpuAssetPath", parsedMetadata.gpuAssetPath) ||
        !readFloatField("emissionRate", parsed.emissionRate) ||
        !readFloatField("lifetime", parsed.lifetime) ||
        !readFloatField("startSpeed", parsed.startSpeed) || !readFloatField("size", parsed.size) ||
        !readFloatField("duration", parsed.duration) ||
        !readFloatField("softDistance", parsed.softDistance) ||
        !readBoolField("looping", parsed.looping) ||
        !readU32Field("maxParticles", parsed.maxParticles) || !readU32Field("seed", parsed.seed) ||
        !readBoolField("softParticles", parsed.softParticles) ||
        !readBoolField("unlit", parsed.unlit)) {
        return false;
    }
    if (parsed.emissionRate < 0.0f || parsed.lifetime <= 0.0f || parsed.size < 0.0f ||
        parsed.duration < 0.0f || parsed.softDistance < 0.0f || parsed.maxParticles == 0) {
        return jsonFail(error, "vfx effect contains an out-of-range value");
    }
    if (const JsonValue* value = root.find("gravity")) {
        if (!readJsonVec3(*value, parsed.gravity, "gravity", error)) {
            return false;
        }
    }
    if (const JsonValue* value = root.find("color")) {
        if (!readJsonVec4(*value, parsed.color, "color", error)) {
            return false;
        }
    }
    if (const JsonValue* value = root.find("colorOverLife")) {
        if (!readColorGradient(*value, parsed.colorOverLife, "colorOverLife", error)) {
            return false;
        }
    }
    if (const JsonValue* value = root.find("sizeOverLife")) {
        if (!readFloatCurve(*value, parsed.sizeOverLife, "sizeOverLife", error)) {
            return false;
        }
    }
    if (const JsonValue* value = root.find("alphaOverLife")) {
        if (!readFloatCurve(*value, parsed.alphaOverLife, "alphaOverLife", error)) {
            return false;
        }
    }
    if (const JsonValue* value = root.find("emissionOverLife")) {
        if (!readFloatCurve(*value, parsed.emissionOverLife, "emissionOverLife", error)) {
            return false;
        }
    }
    if (const JsonValue* value = root.find("lifetimeOverLife")) {
        if (!readFloatCurve(*value, parsed.lifetimeOverLife, "lifetimeOverLife", error)) {
            return false;
        }
    }
    if (!validateEffectDesc(parsed, error)) {
        return false;
    }
    effect = std::move(parsed);
    metadata = std::move(parsedMetadata);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool parseVfxEffectAsset(const std::string_view json, VfxEffectDesc& effect, std::string* error) {
    VfxEffectAssetMetadata metadata;
    return parseVfxEffectAsset(json, effect, metadata, error);
}

bool resolveVfxCompanionPath(const std::string_view sourcePath,
                             const std::string_view companionPath, const std::string_view assetRoot,
                             std::string& resolvedPath) {
    resolvedPath.clear();
    if (companionPath.empty()) {
        return false;
    }
    const std::filesystem::path companion(companionPath);
    const auto exists = [](const std::filesystem::path& path) {
        std::error_code error;
        return std::filesystem::is_regular_file(path, error) && !error;
    };
    if (companion.is_absolute()) {
        resolvedPath = companion.lexically_normal().string();
        return exists(companion);
    }
    const std::filesystem::path source(sourcePath);
    const std::filesystem::path sibling = source.parent_path() / companion;
    if (exists(sibling)) {
        resolvedPath = sibling.lexically_normal().string();
        return true;
    }
    if (!assetRoot.empty()) {
        const std::filesystem::path rooted = std::filesystem::path(assetRoot) / companion;
        if (exists(rooted)) {
            resolvedPath = rooted.lexically_normal().string();
            return true;
        }
        resolvedPath = rooted.lexically_normal().string();
        return false;
    }
    resolvedPath = sibling.lexically_normal().string();
    return false;
}

bool loadVfxEffectAssetFile(const std::string& path, VfxEffectDesc& effect,
                            VfxEffectAssetMetadata& metadata, std::string* error) {
    std::string text;
    std::string loadError;
    if (!readTextFile(path, text, &loadError)) {
        if (error != nullptr) {
            *error = loadError.empty() ? "failed to read " + path : loadError;
        }
        return false;
    }
    if (!parseVfxEffectAsset(text, effect, metadata, error)) {
        if (error != nullptr && !error->empty()) {
            *error = path + ": " + *error;
        }
        return false;
    }
    return true;
}

bool loadVfxEffectAssetFile(const std::string& path, VfxEffectDesc& effect, std::string* error) {
    VfxEffectAssetMetadata metadata;
    return loadVfxEffectAssetFile(path, effect, metadata, error);
}

std::string serializeVfxEffectAsset(const VfxEffectDesc& effect,
                                    const VfxEffectAssetMetadata& metadata, const bool pretty) {
    std::vector<std::string> fields;
    fields.reserve(22U);
    fields.push_back("\"name\": " + assetStringText(effect.name));
    if (!metadata.gpuAssetPath.empty()) {
        fields.push_back("\"gpuAsset\": " + assetStringText(metadata.gpuAssetPath));
    }
    fields.push_back("\"emissionRate\": " + assetFloatText(effect.emissionRate));
    fields.push_back("\"lifetime\": " + assetFloatText(effect.lifetime));
    fields.push_back("\"startSpeed\": " + assetFloatText(effect.startSpeed));
    fields.push_back("\"gravity\": " + assetVec3Text(effect.gravity));
    fields.push_back("\"size\": " + assetFloatText(effect.size));
    fields.push_back("\"duration\": " + assetFloatText(effect.duration));
    fields.push_back("\"looping\": " + std::string(effect.looping ? "true" : "false"));
    fields.push_back("\"maxParticles\": " + std::to_string(effect.maxParticles));
    fields.push_back("\"seed\": " + std::to_string(effect.seed));
    fields.push_back("\"color\": " + assetVec4Text(effect.color));
    fields.push_back("\"colorOverLife\": " + assetColorGradientText(effect.colorOverLife));
    fields.push_back("\"sizeOverLife\": " + assetFloatCurveText(effect.sizeOverLife));
    fields.push_back("\"alphaOverLife\": " + assetFloatCurveText(effect.alphaOverLife));
    fields.push_back("\"emissionOverLife\": " + assetFloatCurveText(effect.emissionOverLife));
    fields.push_back("\"lifetimeOverLife\": " + assetFloatCurveText(effect.lifetimeOverLife));
    fields.push_back("\"softParticles\": " + std::string(effect.softParticles ? "true" : "false"));
    fields.push_back("\"softDistance\": " + assetFloatText(effect.softDistance));
    fields.push_back("\"unlit\": " + std::string(effect.unlit ? "true" : "false"));

    std::ostringstream out;
    out << '{';
    for (std::size_t index = 0; index < fields.size(); ++index) {
        if (pretty) {
            out << '\n' << "  ";
        } else if (index != 0U) {
            out << ' ';
        }
        out << fields[index];
        if (index + 1U != fields.size()) {
            out << ',';
        }
    }
    if (pretty) {
        out << '\n';
    }
    out << '}';
    return out.str();
}

bool saveVfxEffectAssetFile(const std::string& path, const VfxEffectDesc& effect,
                            const VfxEffectAssetMetadata& metadata, const bool pretty,
                            std::string* error) {
    std::string validationError;
    if (!validateEffectDesc(effect, &validationError)) {
        if (error != nullptr) {
            *error = path + ": " + validationError;
        }
        return false;
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        if (error != nullptr) {
            *error = "failed to open " + path;
        }
        return false;
    }
    const std::string text = serializeVfxEffectAsset(effect, metadata, pretty);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!file) {
        if (error != nullptr) {
            *error = "failed to write " + path;
        }
        return false;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

struct VfxSystem::Impl {
    struct Runtime {
        VfxSimulation simulation;
        VfxEffectDesc appliedEffect;
        VfxEffectDesc effectiveEffect;
        bool hasAppliedEffect = false;
        bool initialized = false;
        bool started = false;
        std::uint64_t gpuHandle = 0;
        std::string gpuSourcePath;
        std::string gpuAssetPath;
        std::string gpuResolvedPath;
        std::uint32_t gpuSeed = 0;
        bool gpuFallback = false;
        bool gpuWarningLogged = false;
        bool effectAssetWarningLogged = false;
    };
    struct EffectAssetCache {
        std::filesystem::file_time_type writeTime{};
        VfxEffectDesc effect;
        VfxEffectAssetMetadata metadata;
        bool loaded = false;
    };

    std::unordered_map<entt::entity, Runtime> runtimes;
    std::unordered_map<std::string, EffectAssetCache> effectAssets;
    std::filesystem::path assetRoot;
    std::uint64_t nextAsset = 1;
    VfxCameraBasis cameraOverride;
    bool hasCameraOverride = false;
    std::unique_ptr<VfxGpuBackend> gpuBackend;
    render::RenderDevice* gpuDevice = nullptr;

    const VfxEffectDesc* loadEffectAsset(const std::string& path, std::string* error,
                                         VfxEffectAssetMetadata* metadata = nullptr) {
        std::error_code fsError;
        const std::filesystem::file_time_type writeTime =
            std::filesystem::last_write_time(path, fsError);
        if (fsError) {
            if (error != nullptr) {
                *error = "failed to stat " + path;
            }
            return nullptr;
        }

        EffectAssetCache& cache = effectAssets[path];
        if (cache.writeTime == writeTime) {
            if (cache.loaded) {
                if (metadata != nullptr) {
                    *metadata = cache.metadata;
                }
                return &cache.effect;
            }
            if (error != nullptr) {
                *error = "vfx effect asset is invalid";
            }
            return nullptr;
        }
        cache.writeTime = writeTime;
        std::string text;
        std::string parseError;
        if (!readTextFile(path, text, &parseError) ||
            !parseVfxEffectAsset(text, cache.effect, cache.metadata, &parseError)) {
            cache.loaded = false;
            if (error != nullptr) {
                *error = std::move(parseError);
            }
            return nullptr;
        }
        cache.loaded = true;
        if (metadata != nullptr) {
            *metadata = cache.metadata;
        }
        return &cache.effect;
    }
};

VfxSystem::VfxSystem() : impl_(std::make_unique<Impl>()) {}
VfxSystem::~VfxSystem() = default;

VfxCaps VfxSystem::caps() noexcept {
    VfxCaps caps;
    caps.cpuSimulation = true;
    caps.unlit = true;
#if defined(HBN_HAS_HDRP) && !defined(HBN_HAS_HBG)
    caps.gpuSimulation = true;
    caps.gpuInstancing = true;
    caps.lighting = true;
    caps.shadows = true;
#elif defined(HBN_HAS_ECS_VFX)
    caps.gpuSimulation = true;
    caps.gpuInstancing = true;
    caps.lighting = false;
    caps.shadows = false;
#else
    caps.gpuSimulation = false;
    caps.gpuInstancing = false;
    caps.lighting = false;
    caps.shadows = false;
#endif
    return caps;
}

void VfxSystem::setAssetRoot(std::string assetRoot) {
    impl_->assetRoot = std::filesystem::path(std::move(assetRoot)).lexically_normal();
}

void VfxSystem::clearAssetRoot() noexcept { impl_->assetRoot.clear(); }

std::string VfxSystem::resolveAssetPath(const std::string& assetPath) const {
    if (assetPath.empty()) {
        return {};
    }
    std::filesystem::path direct(assetPath);
    if (direct.is_absolute()) {
        return direct.lexically_normal().string();
    }
    std::error_code error;
    if (std::filesystem::is_regular_file(direct, error) && !error) {
        return direct.lexically_normal().string();
    }
    if (!impl_->assetRoot.empty()) {
        std::filesystem::path candidate = impl_->assetRoot / direct;
        if (std::filesystem::is_regular_file(candidate, error) && !error) {
            return candidate.lexically_normal().string();
        }
    }
    return assetPath;
}

void VfxSystem::reset() noexcept {
    if (impl_->gpuBackend != nullptr) {
        for (auto& [entity, runtime] : impl_->runtimes) {
            (void)entity;
            if (runtime.gpuHandle != 0) {
                std::string ignored;
                impl_->gpuBackend->destroy(runtime.gpuHandle, &ignored);
            }
        }
    }
    impl_->runtimes.clear();
    impl_->nextAsset = 1;
    impl_->gpuBackend.reset();
    impl_->gpuDevice = nullptr;
}

void VfxSystem::setCameraBasis(const VfxCameraBasis& basis) noexcept {
    impl_->cameraOverride = basis;
    impl_->hasCameraOverride = true;
}

void VfxSystem::clearCameraBasis() noexcept {
    impl_->cameraOverride = {};
    impl_->hasCameraOverride = false;
}

std::uint32_t VfxSystem::activeParticles() const noexcept {
    std::uint32_t count = 0;
    for (const auto& [entity, runtime] : impl_->runtimes) {
        (void)entity;
        count += static_cast<std::uint32_t>(runtime.simulation.particles().size());
    }
    return count;
}

std::uint32_t VfxSystem::activeEmitters() const noexcept {
    return static_cast<std::uint32_t>(impl_->runtimes.size());
}

std::uint32_t VfxSystem::activeGpuInstances() const noexcept {
    std::uint32_t count = 0;
    for (const auto& [entity, runtime] : impl_->runtimes) {
        (void)entity;
        if (runtime.gpuHandle != 0) {
            ++count;
        }
    }
    return count;
}

bool VfxSystem::update(World& world, asset::RenderAssetRegistry& assets, const float deltaSeconds,
                       std::string* error) {
    return update(world, assets, nullptr, deltaSeconds, error);
}

bool VfxSystem::update(World& world, asset::RenderAssetRegistry& assets,
                       render::RenderDevice* device, const float deltaSeconds, std::string* error) {
    (void)assets;
    if (error != nullptr) {
        error->clear();
    }
    if (deltaSeconds < 0.0f) {
        if (error != nullptr) {
            *error = "vfx delta time must be non-negative";
        }
        return false;
    }

    if (device != impl_->gpuDevice) {
        if (impl_->gpuBackend != nullptr) {
            for (auto& [entity, runtime] : impl_->runtimes) {
                (void)entity;
                if (runtime.gpuHandle != 0) {
                    std::string ignored;
                    impl_->gpuBackend->destroy(runtime.gpuHandle, &ignored);
                }
            }
        }
        impl_->gpuDevice = device;
        impl_->gpuBackend = makeVfxGpuBackend(device);
        for (auto& [entity, runtime] : impl_->runtimes) {
            (void)entity;
            runtime.gpuHandle = 0;
            runtime.gpuFallback = false;
            runtime.gpuWarningLogged = false;
        }
    }

    auto& registry = world.registry();
    const auto releaseGpu = [this](Impl::Runtime& runtime) {
        if (runtime.gpuHandle != 0 && impl_->gpuBackend != nullptr) {
            std::string ignored;
            impl_->gpuBackend->destroy(runtime.gpuHandle, &ignored);
        }
        runtime.gpuHandle = 0;
    };

    for (auto it = impl_->runtimes.begin(); it != impl_->runtimes.end();) {
        if (registry.valid(it->first) && registry.try_get<VfxEmitter>(it->first) != nullptr) {
            ++it;
            continue;
        }
        releaseGpu(it->second);
        it = impl_->runtimes.erase(it);
    }

    const auto emitters = registry.view<VfxEmitter>();
    impl_->runtimes.reserve(impl_->runtimes.size() + emitters.size());
    for (const entt::entity entity : emitters) {
        VfxEmitter& emitter = registry.get<VfxEmitter>(entity);
        Impl::Runtime& runtime = impl_->runtimes[entity];

        if (!runtime.initialized) {
            runtime.initialized = true;
            runtime.started = emitter.playOnAwake;
            if (!runtime.started) {
                emitter.playing = false;
            }
        }
        if (!runtime.started) {
            if (emitter.playing || emitter.restartRequested || emitter.stepRequested) {
                runtime.started = true;
            } else {
                continue;
            }
        }

        const bool effectAsset = isVfxEffectAssetPath(emitter.assetPath);
        VfxEffectDesc effect = emitter.effect;
        VfxEffectAssetMetadata effectMetadata;
        std::string resolvedEffectPath;
        if (effectAsset) {
            std::string assetError;
            resolvedEffectPath = resolveAssetPath(emitter.assetPath);
            if (const VfxEffectDesc* loaded =
                    impl_->loadEffectAsset(resolvedEffectPath, &assetError, &effectMetadata)) {
                effect = *loaded;
            } else if (!assetError.empty() && !runtime.effectAssetWarningLogged) {
                runtime.effectAssetWarningLogged = true;
                HBN_LOG_WARN("vfx")
                    << "VFX effect asset for '" << emitter.effect.name << "' is unavailable ("
                    << assetError << "); using the inline effect";
            }
        }
        runtime.effectiveEffect = effect;

        std::string resolvedGpuPath;
        if (!effectMetadata.gpuAssetPath.empty()) {
            const std::filesystem::path companion(effectMetadata.gpuAssetPath);
            const std::filesystem::path sibling =
                std::filesystem::path(resolvedEffectPath).parent_path() / companion;
            if (gpuAssetExists(sibling.string())) {
                resolvedGpuPath = sibling.string();
            } else {
                resolvedGpuPath = resolveAssetPath(effectMetadata.gpuAssetPath);
            }
        } else if (!effectAsset) {
            resolvedGpuPath = resolveAssetPath(emitter.assetPath);
        }
        if (runtime.gpuAssetPath != resolvedGpuPath || runtime.gpuResolvedPath != resolvedGpuPath) {
            releaseGpu(runtime);
            runtime.gpuAssetPath = resolvedGpuPath;
            runtime.gpuResolvedPath = resolvedGpuPath;
            runtime.gpuFallback = false;
            runtime.gpuWarningLogged = false;
            runtime.effectAssetWarningLogged = false;
        }
        runtime.gpuSourcePath = emitter.assetPath;

        const auto warnFallback = [&runtime, &emitter](const char* reason) {
            if (!runtime.gpuWarningLogged) {
                HBN_LOG_WARN("vfx")
                    << "GPU VFX for '" << emitter.effect.name << "' is unavailable (" << reason
                    << "); using the portable backend";
                runtime.gpuWarningLogged = true;
            }
        };

        if (!resolvedGpuPath.empty()) {
            if (runtime.gpuHandle != 0 && runtime.gpuSeed != effect.seed) {
                releaseGpu(runtime);
                runtime.gpuFallback = false;
                runtime.gpuWarningLogged = false;
            }
            bool gpuActive = false;
            if (impl_->gpuBackend == nullptr) {
                warnFallback("no GPU VFX backend");
            } else if (runtime.gpuHandle == 0 && !runtime.gpuFallback) {
                if (!gpuAssetExists(resolvedGpuPath)) {
                    warnFallback("asset file is missing");
                    runtime.gpuFallback = true;
                } else {
                    VfxGpuInstance instance =
                        toGpuInstance(world, entity, emitter, effect, resolvedGpuPath);
                    std::string gpuError;
                    if (impl_->gpuBackend->create(instance, runtime.gpuHandle, &gpuError)) {
                        runtime.gpuSeed = effect.seed;
                        gpuActive = true;
                    } else {
                        warnFallback(gpuError.c_str());
                        runtime.gpuFallback = true;
                    }
                }
            }
            if (runtime.gpuHandle != 0 && !gpuActive) {
                VfxGpuInstance instance =
                    toGpuInstance(world, entity, emitter, effect, resolvedGpuPath);
                std::string gpuError;
                if (impl_->gpuBackend->update(runtime.gpuHandle, instance, &gpuError)) {
                    gpuActive = true;
                } else {
                    warnFallback(gpuError.c_str());
                    releaseGpu(runtime);
                    runtime.gpuFallback = true;
                }
            }
            if (gpuActive) {
                std::string gpuError;
                if (emitter.restartRequested) {
                    impl_->gpuBackend->restart(runtime.gpuHandle, &gpuError);
                    emitter.restartRequested = false;
                }
                if (emitter.stepRequested) {
                    impl_->gpuBackend->step(runtime.gpuHandle, &gpuError);
                    emitter.stepRequested = false;
                }
                if (!gpuError.empty()) {
                    HBN_LOG_WARN("vfx") << "GPU VFX playback for '" << emitter.effect.name
                                        << "' failed: " << gpuError;
                }
                runtime.simulation.clearParticles();
                continue;
            }
        } else if (runtime.gpuHandle != 0) {
            releaseGpu(runtime);
            runtime.gpuFallback = false;
        }

        if (!runtime.hasAppliedEffect || !(runtime.appliedEffect == effect)) {
            runtime.simulation.configure(effect);
            runtime.appliedEffect = effect;
            runtime.hasAppliedEffect = true;
        }

        if (emitter.restartRequested) {
            runtime.simulation.reset(effect.seed);
            emitter.restartRequested = false;
        }
        const bool stepOnly = emitter.stepRequested;
        if (stepOnly) {
            emitter.stepRequested = false;
        }
        const float playRate = std::clamp(emitter.playRate, 0.0f, 100.0f);
        if (stepOnly) {
            runtime.simulation.step(1.0f / 60.0f, false, 1.0f);
        } else if (emitter.playing && deltaSeconds > 0.0f && playRate > 0.0f) {
            runtime.simulation.step(deltaSeconds * playRate, true, 1.0f);
        }
    }

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    hbg::render::RenderScene* scene = assets.scene();
    if (scene == nullptr) {
        return true;
    }

    const asset::AssetGuid softImage = makeGuid(0x56465853, 1);
    const asset::AssetGuid solidImage = makeGuid(0x56465853, 2);
    const auto ensureImage = [&](const asset::AssetGuid guid, const bool soft) {
        if (const auto existing = assets.imageIndex(guid); existing.has_value()) {
            return existing;
        }
        asset::ProceduralImageDesc desc;
        desc.name = "vfx.portable.image";
        std::vector<std::uint8_t> pixels;
        if (soft) {
            desc.width = kSoftImageSize;
            desc.height = kSoftImageSize;
            pixels.resize(static_cast<std::size_t>(kSoftImageSize) * kSoftImageSize * 4u, 255u);
            const float center = (static_cast<float>(kSoftImageSize) - 1.0f) * 0.5f;
            const float radius = static_cast<float>(kSoftImageSize) * 0.5f;
            for (std::uint32_t y = 0; y < kSoftImageSize; ++y) {
                for (std::uint32_t x = 0; x < kSoftImageSize; ++x) {
                    const float dx = static_cast<float>(x) - center;
                    const float dy = static_cast<float>(y) - center;
                    const float distance = std::sqrt(dx * dx + dy * dy) / radius;
                    float alpha = std::clamp((1.0f - distance) / 0.35f, 0.0f, 1.0f);
                    alpha = alpha * alpha * (3.0f - 2.0f * alpha);
                    pixels[(static_cast<std::size_t>(y) * kSoftImageSize + x) * 4u + 3u] =
                        static_cast<std::uint8_t>(alpha * 255.0f + 0.5f);
                }
            }
        } else {
            desc.width = 1;
            desc.height = 1;
            pixels = {255u, 255u, 255u, 255u};
        }
        desc.pixels = std::span<const std::uint8_t>(pixels.data(), pixels.size());
        std::string imageError;
        if (!assets.addProceduralImage(guid, desc, &imageError)) {
            if (error != nullptr) {
                *error = std::move(imageError);
            }
            return std::optional<std::uint32_t>{};
        }
        return assets.imageIndex(guid);
    };

    const auto softIndex = ensureImage(softImage, true);
    const auto solidIndex = ensureImage(solidImage, false);
    if (!softIndex.has_value() || !solidIndex.has_value()) {
        return false;
    }

    const CameraBasis camera = impl_->hasCameraOverride ? CameraBasis{impl_->cameraOverride.right,
                                                                      impl_->cameraOverride.up,
                                                                      impl_->cameraOverride.forward}
                                                        : cameraBasis(world);
    for (const entt::entity entity : emitters) {
        const VfxEmitter& emitter = registry.get<VfxEmitter>(entity);
        const auto runtimeIt = impl_->runtimes.find(entity);
        if (runtimeIt == impl_->runtimes.end() || runtimeIt->second.gpuHandle != 0) {
            continue;
        }
        const Impl::Runtime& runtime = runtimeIt->second;
        const VfxEffectDesc& effect = runtime.effectiveEffect;
        const Mat4 emitterWorld = entityWorldMatrix(world, entity);
        const std::uint32_t imageIndex = effect.softParticles ? *softIndex : *solidIndex;
        for (const VfxParticle& particle : runtime.simulation.particles()) {
            if (particle.size <= 0.0f || particle.color.w <= 0.0f) {
                continue;
            }
            const Vec3 position = transformPosition(emitterWorld, particle.position);
            hbg::render::Sprite sprite;
            sprite.imageIndex = static_cast<int>(imageIndex);
            sprite.uvRect = hbg::Vec4{0.0f, 0.0f, 1.0f, 1.0f};
            sprite.size = hbg::Vec2{particle.size, particle.size};
            sprite.pivot = hbg::Vec2{0.5f, 0.5f};
            sprite.color =
                hbg::Vec4{particle.color.x, particle.color.y, particle.color.z, particle.color.w};
            sprite.world = billboardMatrix(position, camera);
            sprite.worldBounds = spriteBounds(position, particle.size);
            sprite.sortingLayer = emitter.sortingLayer;
            sprite.sortingOrder = emitter.sortingOrder;
            sprite.rendererPriority = emitter.rendererPriority;
            sprite.alphaClip = false;
            sprite.lit = false;
            sprite.softDistance = effect.softParticles ? std::max(0.0f, effect.softDistance) : 0.0f;
            scene->sprites.push_back(sprite);
        }
    }
    scene->recomputeBounds();
#endif
    return true;
}

bool VfxSystem::setPlaying(World& world, const entt::entity emitter, const bool playing) {
    VfxEmitter* component = world.registry().try_get<VfxEmitter>(emitter);
    if (component == nullptr) {
        return false;
    }
    component->playing = playing;
    if (playing) {
        const auto runtime = impl_->runtimes.find(emitter);
        if (runtime == impl_->runtimes.end() || !runtime->second.started ||
            !runtime->second.simulation.active()) {
            component->restartRequested = true;
        }
    }
    return true;
}

bool VfxSystem::restart(World& world, const entt::entity emitter) {
    VfxEmitter* component = world.registry().try_get<VfxEmitter>(emitter);
    if (component == nullptr) {
        return false;
    }
    component->restartRequested = true;
    component->playing = true;
    return true;
}

bool VfxSystem::step(World& world, const entt::entity emitter) {
    VfxEmitter* component = world.registry().try_get<VfxEmitter>(emitter);
    if (component == nullptr) {
        return false;
    }
    component->stepRequested = true;
    return true;
}

bool VfxSystem::setPlayRate(World& world, const entt::entity emitter, const float playRate) {
    if (!std::isfinite(playRate)) {
        return false;
    }
    VfxEmitter* component = world.registry().try_get<VfxEmitter>(emitter);
    if (component == nullptr) {
        return false;
    }
    component->playRate = std::clamp(playRate, 0.0f, 100.0f);
    return true;
}

bool VfxSystem::reloadGpuAsset(render::RenderDevice& device, const std::string& assetPath,
                               std::string* error) {
    std::unique_ptr<VfxGpuBackend> temporary;
    VfxGpuBackend* backend = nullptr;
    if (impl_->gpuBackend != nullptr) {
        if (impl_->gpuDevice != &device) {
            if (error != nullptr) {
                *error = "reloadGpuAsset device does not own the active VFX backend";
            }
            return false;
        }
        backend = impl_->gpuBackend.get();
    } else {
        temporary = makeVfxGpuBackend(&device);
        backend = temporary.get();
    }
    if (backend == nullptr) {
        if (error != nullptr) {
            *error = "render device has no GPU VFX backend";
        }
        return false;
    }
    const std::string resolvedAssetPath = resolveAssetPath(assetPath);
    std::string reloadPath = resolvedAssetPath;
    for (auto& [entity, runtime] : impl_->runtimes) {
        (void)entity;
        const std::string sourceResolvedPath =
            runtime.gpuSourcePath.empty() ? std::string{} : resolveAssetPath(runtime.gpuSourcePath);
        const bool matches =
            runtime.gpuAssetPath == assetPath ||
            (!resolvedAssetPath.empty() && runtime.gpuResolvedPath == resolvedAssetPath) ||
            (!resolvedAssetPath.empty() && sourceResolvedPath == resolvedAssetPath);
        if (!matches) {
            continue;
        }
        if (!runtime.gpuResolvedPath.empty()) {
            reloadPath = runtime.gpuResolvedPath;
        }
        runtime.gpuFallback = false;
        runtime.gpuWarningLogged = false;
    }
    std::string localError;
    const bool reloaded = backend->reloadAsset(reloadPath, &localError);
    if (!reloaded && error != nullptr) {
        *error = std::move(localError);
    }
    return reloaded;
}

} // namespace hbn::vfx