#include <hbn/editor/sprite_sheet.hpp>

#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace hbn::editor {
namespace {

struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string string;
    std::vector<JsonValue> array;
    std::vector<std::pair<std::string, JsonValue>> object;

    [[nodiscard]] const JsonValue* find(std::string_view key) const noexcept {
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

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

class JsonParser {
  public:
    explicit JsonParser(std::string_view text) : text_(text) {}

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
    bool parseValue(JsonValue& value, int depth) {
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
        case '"': {
            value.type = JsonValue::Type::String;
            return parseString(value.string);
        }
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

    bool parseObject(JsonValue& value, int depth) {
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

    bool parseArray(JsonValue& value, int depth) {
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
                if (codePoint >= 0xDC00U && codePoint <= 0xDFFFU) {
                    return fail("invalid UTF-16 low surrogate");
                }
                if (codePoint >= 0xD800U && codePoint <= 0xDBFFU && position_ + 1 < text_.size() &&
                    text_[position_] == '\\' && text_[position_ + 1] == 'u') {
                    position_ += 2;
                    std::uint32_t low = 0;
                    if (!parseHex4(low)) {
                        return false;
                    }
                    if (low >= 0xDC00U && low <= 0xDFFFU) {
                        codePoint = 0x10000U + ((codePoint - 0xD800U) << 10U) + (low - 0xDC00U);
                    } else {
                        return fail("invalid UTF-16 surrogate pair");
                    }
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

    static void appendUtf8(std::string& out, std::uint32_t codePoint) {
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

    [[nodiscard]] std::string errorText(std::string_view message = {}) const {
        std::string result;
        if (!message.empty()) {
            result = std::string(message);
        } else if (!error_.empty()) {
            result = error_;
        } else {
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

void appendIndent(std::string& out, bool pretty, int depth) {
    if (!pretty) {
        return;
    }
    out.append(static_cast<std::size_t>(depth) * 2U, ' ');
}

void appendQuoted(std::string& out, std::string_view text) {
    out.push_back('"');
    for (const unsigned char value : text) {
        switch (value) {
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
            if (value < 0x20U) {
                constexpr char hex[] = "0123456789abcdef";
                out += "\\u00";
                out.push_back(hex[(value >> 4U) & 0xFU]);
                out.push_back(hex[value & 0xFU]);
            } else {
                out.push_back(static_cast<char>(value));
            }
            break;
        }
    }
    out.push_back('"');
}

void appendNumber(std::string& out, float value) {
    char buffer[64];
    const auto result =
        std::to_chars(buffer, buffer + sizeof(buffer), static_cast<double>(value),
                      std::chars_format::general, std::numeric_limits<float>::max_digits10);
    if (result.ec == std::errc{}) {
        out.append(buffer, result.ptr);
    } else {
        out += "0";
    }
}

void appendVec4(std::string& out, const Vec4& value) {
    out.push_back('[');
    appendNumber(out, value.x);
    out += ", ";
    appendNumber(out, value.y);
    out += ", ";
    appendNumber(out, value.z);
    out += ", ";
    appendNumber(out, value.w);
    out.push_back(']');
}

void appendVec2(std::string& out, const Vec2& value) {
    out.push_back('[');
    appendNumber(out, value.x);
    out += ", ";
    appendNumber(out, value.y);
    out.push_back(']');
}

void appendPoints(std::string& out, const std::vector<Vec2>& points) {
    out.push_back('[');
    for (std::size_t index = 0; index < points.size(); ++index) {
        if (index != 0U) {
            out += ", ";
        }
        appendVec2(out, points[index]);
    }
    out.push_back(']');
}

void appendBones(std::string& out, const std::vector<SpriteBone>& bones) {
    out.push_back('[');
    for (std::size_t index = 0; index < bones.size(); ++index) {
        const SpriteBone& bone = bones[index];
        if (index != 0U) {
            out += ", ";
        }
        out += "{\"id\": ";
        appendQuoted(out, bone.id);
        out += ", \"name\": ";
        appendQuoted(out, bone.name);
        if (!bone.parentId.empty()) {
            out += ", \"parent\": ";
            appendQuoted(out, bone.parentId);
        }
        out += ", \"position\": ";
        appendVec2(out, bone.position);
        out += ", \"rotation\": ";
        appendNumber(out, bone.rotation);
        out += ", \"length\": ";
        appendNumber(out, bone.length);
        out.push_back('}');
    }
    out.push_back(']');
}

void appendSkin(std::string& out, const SpriteSkin& skin) {
    out += "{\"columns\": ";
    out += std::to_string(skin.columns);
    out += ", \"rows\": ";
    out += std::to_string(skin.rows);
    out += ", \"weights\": [";
    for (std::size_t index = 0; index < skin.vertices.size(); ++index) {
        if (index != 0U) {
            out += ", ";
        }
        out.push_back('[');
        const SpriteSkinVertex& vertex = skin.vertices[index];
        for (std::size_t influence = 0; influence < vertex.influences.size(); ++influence) {
            if (influence != 0U) {
                out += ", ";
            }
            out += "{\"bone\": ";
            appendQuoted(out, vertex.influences[influence].boneId);
            out += ", \"weight\": ";
            appendNumber(out, vertex.influences[influence].weight);
            out.push_back('}');
        }
        out.push_back(']');
    }
    out += "]}";
}

bool readNumberArray(const JsonValue* value, std::size_t count, float* out,
                     std::string_view context, std::string* error) {
    if (value == nullptr || value->type != JsonValue::Type::Array || value->array.size() != count) {
        return fail(error, std::string(context) + " must be an array of " + std::to_string(count) +
                               " numbers");
    }
    for (std::size_t index = 0; index < count; ++index) {
        if (value->array[index].type != JsonValue::Type::Number ||
            !std::isfinite(value->array[index].number)) {
            return fail(error, std::string(context) + " must contain finite numbers");
        }
        out[index] = static_cast<float>(value->array[index].number);
    }
    return true;
}

bool readPoints(const JsonValue* value, std::vector<Vec2>& points, std::string_view context,
                std::string* error) {
    if (value == nullptr) {
        points.clear();
        return true;
    }
    if (value->type != JsonValue::Type::Array) {
        return fail(error, std::string(context) + " must be an array of [x, y] points");
    }
    if (value->array.size() > kMaxSpriteShapePoints) {
        return fail(error, std::string(context) + " has too many points");
    }
    points.clear();
    points.reserve(value->array.size());
    for (std::size_t index = 0; index < value->array.size(); ++index) {
        const JsonValue& item = value->array[index];
        const std::string pointContext = std::string(context) + "[" + std::to_string(index) + "]";
        if (item.type != JsonValue::Type::Array || item.array.size() != 2U) {
            return fail(error, pointContext + " must be an [x, y] pair");
        }
        float coordinates[2]{};
        if (!readNumberArray(&item, 2, coordinates, pointContext, error)) {
            return false;
        }
        points.push_back(Vec2{coordinates[0], coordinates[1]});
    }
    return true;
}

bool readPointArrays(const JsonValue* value, std::vector<std::vector<Vec2>>& shapes,
                     std::string_view context, std::string* error) {
    if (value == nullptr) {
        shapes.clear();
        return true;
    }
    if (value->type != JsonValue::Type::Array) {
        return fail(error, std::string(context) + " must be an array of point arrays");
    }
    if (value->array.size() > 64U) {
        return fail(error, std::string(context) + " has too many shapes");
    }
    shapes.clear();
    shapes.reserve(value->array.size());
    for (std::size_t index = 0; index < value->array.size(); ++index) {
        std::vector<Vec2> points;
        if (!readPoints(&value->array[index], points,
                        std::string(context) + "[" + std::to_string(index) + "]", error)) {
            return false;
        }
        shapes.push_back(std::move(points));
    }
    return true;
}

bool readSecondaryTextures(const JsonValue* value, std::vector<SpriteSecondaryTexture>& textures,
                           std::string* error) {
    textures.clear();
    if (value == nullptr) {
        return true;
    }
    if (value->type != JsonValue::Type::Array) {
        return fail(error, "spritesheet 'secondaryTextures' must be an array");
    }
    if (value->array.size() > kMaxSpriteSecondaryTextures) {
        return fail(error, "spritesheet supports at most " +
                               std::to_string(kMaxSpriteSecondaryTextures) + " secondary textures");
    }
    textures.reserve(value->array.size());
    for (std::size_t index = 0; index < value->array.size(); ++index) {
        const JsonValue& item = value->array[index];
        const std::string context = "secondaryTextures[" + std::to_string(index) + "]";
        if (item.type != JsonValue::Type::Object) {
            return fail(error, context + " must be an object");
        }
        const JsonValue* name = item.find("name");
        if (name == nullptr || name->type != JsonValue::Type::String || name->string.empty()) {
            return fail(error, context + ".name must be a non-empty string");
        }
        const JsonValue* texture = item.find("texture");
        if (texture == nullptr || texture->type != JsonValue::Type::String ||
            texture->string.empty()) {
            return fail(error, context + ".texture must be a non-empty string");
        }
        textures.push_back(SpriteSecondaryTexture{name->string, texture->string});
    }
    return true;
}

bool readAtlasSettings(const JsonValue* value, SpriteAtlasSettings& settings, std::string* error) {
    settings = {};
    if (value == nullptr) {
        return true;
    }
    if (value->type != JsonValue::Type::Object) {
        return fail(error, "spritesheet 'atlas' must be an object");
    }
    const JsonValue* mode = value->find("mode");
    if (mode != nullptr) {
        if (mode->type != JsonValue::Type::String) {
            return fail(error, "spritesheet atlas.mode must be 'none', 'single' or 'multi'");
        }
        const std::optional<SpriteAtlasMode> parsed = parseSpriteAtlasMode(mode->string);
        if (!parsed.has_value()) {
            return fail(error, "spritesheet atlas.mode must be 'none', 'single' or 'multi'");
        }
        settings.mode = *parsed;
    }
    const JsonValue* maxSize = value->find("maxSize");
    if (maxSize != nullptr) {
        if (maxSize->type != JsonValue::Type::Number || !std::isfinite(maxSize->number) ||
            std::floor(maxSize->number) != maxSize->number || maxSize->number < 16.0 ||
            maxSize->number > 16384.0) {
            return fail(error, "spritesheet atlas.maxSize must be an integer between 16 and 16384");
        }
        settings.maxSize = static_cast<std::uint32_t>(maxSize->number);
    }
    const JsonValue* padding = value->find("padding");
    if (padding != nullptr) {
        if (padding->type != JsonValue::Type::Number || !std::isfinite(padding->number) ||
            std::floor(padding->number) != padding->number || padding->number < 0.0 ||
            padding->number > 64.0) {
            return fail(error, "spritesheet atlas.padding must be an integer between 0 and 64");
        }
        settings.padding = static_cast<std::uint32_t>(padding->number);
    }
    return true;
}

bool readBones(const JsonValue* value, std::vector<SpriteBone>& bones, std::string_view context,
               std::string* error) {
    bones.clear();
    if (value == nullptr) {
        return true;
    }
    if (value->type != JsonValue::Type::Array) {
        return fail(error, std::string(context) + " must be an array");
    }
    if (value->array.size() > kMaxSpriteBones) {
        return fail(error, std::string(context) + " supports at most " +
                               std::to_string(kMaxSpriteBones) + " bones");
    }
    bones.reserve(value->array.size());
    for (std::size_t index = 0; index < value->array.size(); ++index) {
        const JsonValue& item = value->array[index];
        const std::string boneContext = std::string(context) + "[" + std::to_string(index) + "]";
        if (item.type != JsonValue::Type::Object) {
            return fail(error, boneContext + " must be an object");
        }
        const JsonValue* id = item.find("id");
        if (id == nullptr || id->type != JsonValue::Type::String || !isValidSpriteId(id->string)) {
            return fail(error, boneContext + ".id must be a valid bone id");
        }
        SpriteBone bone;
        bone.id = id->string;
        const JsonValue* name = item.find("name");
        if (name != nullptr) {
            if (name->type != JsonValue::Type::String) {
                return fail(error, boneContext + ".name must be a string");
            }
            bone.name = name->string;
        } else {
            bone.name = bone.id;
        }
        const JsonValue* parent = item.find("parent");
        if (parent != nullptr) {
            if (parent->type != JsonValue::Type::String) {
                return fail(error, boneContext + ".parent must be a string");
            }
            bone.parentId = parent->string;
        }
        float position[2]{};
        const JsonValue* positionValue = item.find("position");
        if (positionValue != nullptr &&
            !readNumberArray(positionValue, 2, position, boneContext + ".position", error)) {
            return false;
        }
        bone.position = Vec2{position[0], position[1]};
        const JsonValue* rotation = item.find("rotation");
        if (rotation != nullptr) {
            if (rotation->type != JsonValue::Type::Number || !std::isfinite(rotation->number)) {
                return fail(error, boneContext + ".rotation must be a finite number");
            }
            bone.rotation = static_cast<float>(rotation->number);
        }
        const JsonValue* length = item.find("length");
        if (length != nullptr) {
            if (length->type != JsonValue::Type::Number || !std::isfinite(length->number)) {
                return fail(error, boneContext + ".length must be a finite number");
            }
            bone.length = static_cast<float>(length->number);
        }
        bones.push_back(std::move(bone));
    }
    return true;
}

bool readSkin(const JsonValue* value, const std::vector<SpriteBone>& bones, SpriteSkin& skin,
              std::string_view context, std::string* error) {
    skin = {};
    if (value == nullptr) {
        return true;
    }
    if (value->type != JsonValue::Type::Object) {
        return fail(error, std::string(context) + " must be an object");
    }
    const JsonValue* columns = value->find("columns");
    const JsonValue* rows = value->find("rows");
    if (columns == nullptr || rows == nullptr || columns->type != JsonValue::Type::Number ||
        rows->type != JsonValue::Type::Number || !std::isfinite(columns->number) ||
        !std::isfinite(rows->number) || std::floor(columns->number) != columns->number ||
        std::floor(rows->number) != rows->number || columns->number < 1.0 ||
        columns->number > static_cast<double>(kMaxSpriteSkinColumns) || rows->number < 1.0 ||
        rows->number > static_cast<double>(kMaxSpriteSkinRows)) {
        return fail(error,
                    std::string(context) + " requires integer columns/rows between 1 and 16");
    }
    skin.columns = static_cast<std::uint32_t>(columns->number);
    skin.rows = static_cast<std::uint32_t>(rows->number);
    const std::size_t pointCount = static_cast<std::size_t>(skin.columns + 1U) * (skin.rows + 1U);
    const JsonValue* weights = value->find("weights");
    if (weights == nullptr || weights->type != JsonValue::Type::Array ||
        weights->array.size() != pointCount) {
        return fail(error, std::string(context) + ".weights must contain exactly " +
                               std::to_string(pointCount) + " points");
    }
    if (bones.empty()) {
        return fail(error, std::string(context) + " requires at least one bone");
    }
    skin.vertices.reserve(pointCount);
    for (std::size_t point = 0; point < pointCount; ++point) {
        const JsonValue& pointValue = weights->array[point];
        const std::string pointContext =
            std::string(context) + ".weights[" + std::to_string(point) + "]";
        if (pointValue.type != JsonValue::Type::Array || pointValue.array.empty() ||
            pointValue.array.size() > kMaxSpriteSkinInfluences) {
            return fail(error, pointContext + " must contain 1-4 influences");
        }
        SpriteSkinVertex vertex;
        float total = 0.0F;
        for (const JsonValue& influence : pointValue.array) {
            if (influence.type != JsonValue::Type::Object) {
                return fail(error, pointContext + " influence must be an object");
            }
            const JsonValue* bone = influence.find("bone");
            const JsonValue* weight = influence.find("weight");
            if (bone == nullptr || bone->type != JsonValue::Type::String || weight == nullptr ||
                weight->type != JsonValue::Type::Number || !std::isfinite(weight->number) ||
                weight->number <= 0.0) {
                return fail(error,
                            pointContext + " requires a bone id and a positive finite weight");
            }
            const auto found =
                std::find_if(bones.begin(), bones.end(), [&](const SpriteBone& candidate) {
                    return candidate.id == bone->string;
                });
            if (found == bones.end()) {
                return fail(error,
                            pointContext + " references unknown bone '" + bone->string + "'");
            }
            vertex.influences.push_back(
                SpriteSkinWeight{bone->string, static_cast<float>(weight->number)});
            total += static_cast<float>(weight->number);
        }
        if (std::abs(total - 1.0F) > 1.0e-4F) {
            return fail(error, pointContext + " weights must sum to 1");
        }
        skin.vertices.push_back(std::move(vertex));
    }
    return true;
}

bool readAlignment(const JsonValue* value, SpriteAlignment& alignment, std::string* error) {
    if (value == nullptr) {
        alignment = SpriteAlignment::Custom;
        return true;
    }
    if (value->type == JsonValue::Type::String) {
        const std::optional<SpriteAlignment> parsed = parseSpriteAlignment(value->string);
        if (!parsed.has_value()) {
            return fail(error, "sprite alignment is invalid");
        }
        alignment = *parsed;
        return true;
    }
    if (value->type == JsonValue::Type::Number && std::isfinite(value->number) &&
        value->number >= 0.0 && value->number <= 9.0 &&
        std::floor(value->number) == value->number) {
        alignment = static_cast<SpriteAlignment>(static_cast<std::uint8_t>(value->number));
        return true;
    }
    return fail(error, "sprite alignment must be a string or integer");
}

bool parseDocument(std::string_view json, SpriteSheetDocument& document, std::string* error) {
    std::string_view text = json;
    if (text.size() >= 3U && static_cast<unsigned char>(text[0]) == 0xEFU &&
        static_cast<unsigned char>(text[1]) == 0xBBU &&
        static_cast<unsigned char>(text[2]) == 0xBFU) {
        text.remove_prefix(3);
    }
    JsonValue root;
    JsonParser parser(text);
    if (!parser.parse(root, error)) {
        return false;
    }
    if (root.type != JsonValue::Type::Object) {
        return fail(error, "spritesheet root must be an object");
    }
    const JsonValue* versionValue = root.find("version");
    if (versionValue != nullptr) {
        if (versionValue->type != JsonValue::Type::Number || !std::isfinite(versionValue->number) ||
            versionValue->number < 1.0 || versionValue->number > 8.0 ||
            std::floor(versionValue->number) != versionValue->number) {
            return fail(error, "spritesheet version must be between 1 and 8");
        }
    }
    const JsonValue* texture = root.find("texture");
    if (texture == nullptr || texture->type != JsonValue::Type::String || texture->string.empty()) {
        return fail(error, "spritesheet 'texture' must be a non-empty string");
    }
    const JsonValue* ppu = root.find("pixelsPerUnit");
    float pixelsPerUnit = 100.0F;
    if (ppu != nullptr) {
        if (ppu->type != JsonValue::Type::Number || !std::isfinite(ppu->number) ||
            ppu->number <= 0.0) {
            return fail(error, "spritesheet 'pixelsPerUnit' must be greater than zero");
        }
        pixelsPerUnit = static_cast<float>(ppu->number);
    }
    const JsonValue* sprites = root.find("sprites");
    if (sprites == nullptr || sprites->type != JsonValue::Type::Array) {
        return fail(error, "spritesheet 'sprites' must be an array");
    }

    SpriteSheetDocument parsed;
    parsed.texture = texture->string;
    parsed.pixelsPerUnit = pixelsPerUnit;
    if (!readAtlasSettings(root.find("atlas"), parsed.atlasSettings, error) ||
        !readSecondaryTextures(root.find("secondaryTextures"), parsed.secondaryTextures, error)) {
        return false;
    }
    parsed.sprites.reserve(sprites->array.size());
    for (std::size_t index = 0; index < sprites->array.size(); ++index) {
        const JsonValue& value = sprites->array[index];
        const std::string context = "sprites[" + std::to_string(index) + "]";
        if (value.type != JsonValue::Type::Object) {
            return fail(error, context + " must be an object");
        }
        const JsonValue* idValue = value.find("id");
        if (idValue == nullptr || idValue->type != JsonValue::Type::String ||
            !isValidSpriteId(idValue->string)) {
            return fail(error, context + ".id must be a valid sprite id");
        }
        SpriteSheetEntry entry;
        entry.id = idValue->string;
        const JsonValue* nameValue = value.find("name");
        if (nameValue != nullptr) {
            if (nameValue->type != JsonValue::Type::String) {
                return fail(error, context + ".name must be a string");
            }
            entry.name = nameValue->string;
        } else {
            entry.name = entry.id;
        }
        float rect[4]{};
        if (!readNumberArray(value.find("rect"), 4, rect, context + ".rect", error)) {
            return false;
        }
        entry.rect = Vec4{rect[0], rect[1], rect[2], rect[3]};
        SpriteAlignment alignment = SpriteAlignment::Custom;
        if (!readAlignment(value.find("alignment"), alignment, error)) {
            return false;
        }
        entry.alignment = alignment;
        if (alignment == SpriteAlignment::Custom) {
            const JsonValue* pivotValue = value.find("pivot");
            float pivot[2]{0.5F, 0.5F};
            if (pivotValue != nullptr &&
                !readNumberArray(pivotValue, 2, pivot, context + ".pivot", error)) {
                return false;
            }
            entry.pivot = Vec2{pivot[0], pivot[1]};
        } else {
            entry.pivot = spritePivotForAlignment(alignment);
        }
        const JsonValue* borderValue = value.find("border");
        float border[4]{};
        if (borderValue != nullptr &&
            !readNumberArray(borderValue, 4, border, context + ".border", error)) {
            return false;
        }
        entry.border = Vec4{border[0], border[1], border[2], border[3]};
        if (!readPoints(value.find("outline"), entry.outline, context + ".outline", error) ||
            !readPoints(value.find("physicsShape"), entry.physicsShape, context + ".physicsShape",
                        error) ||
            !readPointArrays(value.find("physicsShapes"), entry.physicsShapes,
                             context + ".physicsShapes", error) ||
            !readBones(value.find("bones"), entry.bones, context + ".bones", error) ||
            !readSkin(value.find("skin"), entry.bones, entry.skin, context + ".skin", error)) {
            return false;
        }
        if (!entry.physicsShapes.empty()) {
            entry.physicsShape = entry.physicsShapes.front();
        }
        parsed.sprites.push_back(std::move(entry));
    }
    if (!parsed.validate(error)) {
        return false;
    }
    document = std::move(parsed);
    return true;
}

} // namespace

bool loadSpriteSheetJson(std::string_view json, SpriteSheetDocument& document, std::string* error) {
    return parseDocument(json, document, error);
}

bool saveSpriteSheetJson(const SpriteSheetDocument& document, std::string& out, bool pretty,
                         std::string* error) {
    if (!document.validate(error)) {
        return false;
    }
    std::string result;
    result.reserve(256U + document.sprites.size() * 192U);
    result.push_back('{');
    if (pretty) {
        result.push_back('\n');
    }
    appendIndent(result, pretty, 1);
    result += "\"version\": ";
    result += std::to_string(kSpriteSheetFormatVersion);
    result.push_back(',');
    if (pretty) {
        result.push_back('\n');
    }
    appendIndent(result, pretty, 1);
    result += "\"texture\": ";
    appendQuoted(result, document.texture);
    result.push_back(',');
    if (pretty) {
        result.push_back('\n');
    }
    appendIndent(result, pretty, 1);
    result += "\"pixelsPerUnit\": ";
    appendNumber(result, document.pixelsPerUnit);
    result.push_back(',');
    if (pretty) {
        result.push_back('\n');
    }
    if (!(document.atlasSettings == SpriteAtlasSettings{})) {
        appendIndent(result, pretty, 1);
        result += "\"atlas\": {\"mode\": ";
        appendQuoted(result, spriteAtlasModeName(document.atlasSettings.mode));
        result += ", \"maxSize\": ";
        result += std::to_string(document.atlasSettings.maxSize);
        result += ", \"padding\": ";
        result += std::to_string(document.atlasSettings.padding);
        result += "},";
        if (pretty) {
            result.push_back('\n');
        }
    }
    if (!document.secondaryTextures.empty()) {
        appendIndent(result, pretty, 1);
        result += "\"secondaryTextures\": [";
        if (pretty) {
            result.push_back('\n');
        }
        for (std::size_t index = 0; index < document.secondaryTextures.size(); ++index) {
            const SpriteSecondaryTexture& texture = document.secondaryTextures[index];
            appendIndent(result, pretty, 2);
            result += "{\"name\": ";
            appendQuoted(result, texture.name);
            result += ", \"texture\": ";
            appendQuoted(result, texture.texture);
            result.push_back('}');
            if (index + 1U != document.secondaryTextures.size()) {
                result.push_back(',');
            }
            if (pretty) {
                result.push_back('\n');
            }
        }
        appendIndent(result, pretty, 1);
        result += "],";
        if (pretty) {
            result.push_back('\n');
        }
    }
    appendIndent(result, pretty, 1);
    result += "\"sprites\": [";
    if (!document.sprites.empty()) {
        if (pretty) {
            result.push_back('\n');
        }
        for (std::size_t index = 0; index < document.sprites.size(); ++index) {
            const SpriteSheetEntry& entry = document.sprites[index];
            appendIndent(result, pretty, 2);
            result += "{\"id\": ";
            appendQuoted(result, entry.id);
            result += ", \"name\": ";
            appendQuoted(result, entry.name);
            result += ", \"rect\": ";
            appendVec4(result, entry.rect);
            result += ", \"pivot\": ";
            appendVec2(result, spriteSheetPivot(entry));
            result += ", \"alignment\": ";
            appendQuoted(result, spriteAlignmentName(entry.alignment));
            result += ", \"border\": ";
            appendVec4(result, entry.border);
            if (!entry.outline.empty()) {
                result += ", \"outline\": ";
                appendPoints(result, entry.outline);
            }
            if (!entry.physicsShapes.empty()) {
                result += ", \"physicsShapes\": [";
                for (std::size_t shapeIndex = 0; shapeIndex < entry.physicsShapes.size();
                     ++shapeIndex) {
                    if (shapeIndex != 0U) {
                        result += ", ";
                    }
                    appendPoints(result, entry.physicsShapes[shapeIndex]);
                }
                result.push_back(']');
            } else if (!entry.physicsShape.empty()) {
                result += ", \"physicsShape\": ";
                appendPoints(result, entry.physicsShape);
            }
            if (!entry.bones.empty()) {
                result += ", \"bones\": ";
                appendBones(result, entry.bones);
            }
            if (!entry.skin.empty()) {
                result += ", \"skin\": ";
                appendSkin(result, entry.skin);
            }
            result.push_back('}');
            if (index + 1U != document.sprites.size()) {
                result.push_back(',');
            }
            if (pretty) {
                result.push_back('\n');
            }
        }
        appendIndent(result, pretty, 1);
    }
    result += "]";
    if (pretty) {
        result.push_back('\n');
    }
    result.push_back('}');
    if (pretty) {
        result.push_back('\n');
    }
    out = std::move(result);
    return true;
}

bool loadSpriteSheetFile(std::string_view path, SpriteSheetDocument& document, std::string* error) {
    if (path.empty()) {
        return fail(error, "spritesheet path is empty");
    }
    std::ifstream input(std::filesystem::path(std::string(path)), std::ios::binary);
    if (!input) {
        return fail(error, "could not open spritesheet: " + std::string(path));
    }
    const std::string text{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    if (!input.good() && !input.eof()) {
        return fail(error, "could not read spritesheet: " + std::string(path));
    }
    return parseDocument(text, document, error);
}

bool saveSpriteSheetFile(const SpriteSheetDocument& document, std::string_view path, bool pretty,
                         std::string* error) {
    if (path.empty()) {
        return fail(error, "spritesheet path is empty");
    }
    std::string text;
    if (!saveSpriteSheetJson(document, text, pretty, error)) {
        return false;
    }
    const std::filesystem::path target{std::string(path)};
    std::error_code fsError;
    if (!target.parent_path().empty()) {
        std::filesystem::create_directories(target.parent_path(), fsError);
        if (fsError) {
            return fail(error, "could not create spritesheet directory: " + target.string());
        }
    }
    std::ofstream output(target, std::ios::binary | std::ios::trunc);
    if (!output) {
        return fail(error, "could not open spritesheet for writing: " + target.string());
    }
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!output) {
        return fail(error, "could not write spritesheet: " + target.string());
    }
    return true;
}

} // namespace hbn::editor
