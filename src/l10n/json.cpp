#include "json.hpp"

#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <utility>

namespace hbn::l10n::detail {

namespace {

constexpr int kMaxDepth = 64;

bool isDigit(char value) noexcept { return value >= '0' && value <= '9'; }

int hexValue(char value) noexcept {
    if (value >= '0' && value <= '9') {
        return value - '0';
    }
    if (value >= 'a' && value <= 'f') {
        return 10 + value - 'a';
    }
    if (value >= 'A' && value <= 'F') {
        return 10 + value - 'A';
    }
    return -1;
}

bool appendUtf8(std::string& out, char32_t codepoint, std::string* error) {
    if (codepoint > 0x10ffffU || (codepoint >= 0xd800U && codepoint <= 0xdfffU)) {
        if (error != nullptr) {
            *error = "invalid unicode code point";
        }
        return false;
    }
    if (codepoint <= 0x7fU) {
        out.push_back(static_cast<char>(codepoint));
    } else if (codepoint <= 0x7ffU) {
        out.push_back(static_cast<char>(0xc0U | (codepoint >> 6U)));
        out.push_back(static_cast<char>(0x80U | (codepoint & 0x3fU)));
    } else if (codepoint <= 0xffffU) {
        out.push_back(static_cast<char>(0xe0U | (codepoint >> 12U)));
        out.push_back(static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3fU)));
        out.push_back(static_cast<char>(0x80U | (codepoint & 0x3fU)));
    } else {
        out.push_back(static_cast<char>(0xf0U | (codepoint >> 18U)));
        out.push_back(static_cast<char>(0x80U | ((codepoint >> 12U) & 0x3fU)));
        out.push_back(static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3fU)));
        out.push_back(static_cast<char>(0x80U | (codepoint & 0x3fU)));
    }
    return true;
}

class Parser {
  public:
    Parser(std::string_view text, std::string* error) : text_(text), error_(error) {}

    bool parse(JsonValue& out) {
        if (text_.size() >= 3 && static_cast<unsigned char>(text_[0]) == 0xefU &&
            static_cast<unsigned char>(text_[1]) == 0xbbU &&
            static_cast<unsigned char>(text_[2]) == 0xbfU) {
            position_ = 3;
        }
        skipWhitespace();
        JsonValue value;
        if (!parseValue(value)) {
            return false;
        }
        skipWhitespace();
        if (position_ != text_.size()) {
            return fail("trailing characters");
        }
        out = std::move(value);
        return true;
    }

  private:
    class DepthGuard {
      public:
        explicit DepthGuard(Parser& parser) : parser_(parser) { ++parser_.depth_; }
        ~DepthGuard() { --parser_.depth_; }

        DepthGuard(const DepthGuard&) = delete;
        DepthGuard& operator=(const DepthGuard&) = delete;

      private:
        Parser& parser_;
    };

    bool fail(std::string_view message) {
        if (error_ != nullptr) {
            *error_ = "JSON parse error at byte " + std::to_string(position_) + ": " +
                      std::string(message);
        }
        return false;
    }

    void skipWhitespace() noexcept {
        while (position_ < text_.size()) {
            const char value = text_[position_];
            if (value != ' ' && value != '\t' && value != '\r' && value != '\n') {
                break;
            }
            ++position_;
        }
    }

    bool consume(char expected) {
        if (position_ >= text_.size() || text_[position_] != expected) {
            return fail(std::string("expected '") + expected + "'");
        }
        ++position_;
        return true;
    }

    bool parseValue(JsonValue& out) {
        if (depth_ >= kMaxDepth) {
            return fail("nesting exceeds limit");
        }
        DepthGuard guard(*this);
        if (position_ >= text_.size()) {
            return fail("unexpected end of input");
        }

        const char value = text_[position_];
        switch (value) {
        case '{':
            return parseObject(out);
        case '[':
            return parseArray(out);
        case '"':
            out.type = JsonValue::Type::String;
            return parseString(out.string);
        case 't':
            out.type = JsonValue::Type::Bool;
            out.boolean = true;
            return parseLiteral("true");
        case 'f':
            out.type = JsonValue::Type::Bool;
            out.boolean = false;
            return parseLiteral("false");
        case 'n':
            out.type = JsonValue::Type::Null;
            return parseLiteral("null");
        default:
            if (value == '-' || isDigit(value)) {
                out.type = JsonValue::Type::Number;
                return parseNumber(out.number);
            }
            return fail("unexpected value");
        }
    }

    bool parseLiteral(std::string_view literal) {
        if (text_.substr(position_, literal.size()) != literal) {
            return fail("invalid literal");
        }
        position_ += literal.size();
        return true;
    }

    bool parseObject(JsonValue& out) {
        out.type = JsonValue::Type::Object;
        if (!consume('{')) {
            return false;
        }
        skipWhitespace();
        if (position_ < text_.size() && text_[position_] == '}') {
            ++position_;
            return true;
        }

        std::unordered_set<std::string> keys;
        while (true) {
            skipWhitespace();
            std::string key;
            if (!parseString(key)) {
                return false;
            }
            if (!keys.insert(key).second) {
                return fail("duplicate object key '" + key + "'");
            }
            skipWhitespace();
            if (!consume(':')) {
                return false;
            }
            skipWhitespace();
            JsonValue value;
            if (!parseValue(value)) {
                return false;
            }
            out.object.emplace_back(std::move(key), std::move(value));
            skipWhitespace();
            if (position_ >= text_.size()) {
                return fail("unterminated object");
            }
            if (text_[position_] == '}') {
                ++position_;
                return true;
            }
            if (!consume(',')) {
                return false;
            }
        }
    }

    bool parseArray(JsonValue& out) {
        out.type = JsonValue::Type::Array;
        if (!consume('[')) {
            return false;
        }
        skipWhitespace();
        if (position_ < text_.size() && text_[position_] == ']') {
            ++position_;
            return true;
        }

        while (true) {
            skipWhitespace();
            JsonValue value;
            if (!parseValue(value)) {
                return false;
            }
            out.array.push_back(std::move(value));
            skipWhitespace();
            if (position_ >= text_.size()) {
                return fail("unterminated array");
            }
            if (text_[position_] == ']') {
                ++position_;
                return true;
            }
            if (!consume(',')) {
                return false;
            }
        }
    }

    bool parseString(std::string& out) {
        if (!consume('"')) {
            return false;
        }

        out.clear();
        while (position_ < text_.size()) {
            const unsigned char value = static_cast<unsigned char>(text_[position_++]);
            if (value == '"') {
                return true;
            }
            if (value < 0x20U) {
                return fail("unescaped control character in string");
            }
            if (value != '\\') {
                out.push_back(static_cast<char>(value));
                continue;
            }

            if (position_ >= text_.size()) {
                return fail("unterminated escape sequence");
            }
            const char escaped = text_[position_++];
            switch (escaped) {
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
                char32_t codepoint = 0;
                if (!parseHex4(codepoint)) {
                    return false;
                }
                if (codepoint >= 0xd800U && codepoint <= 0xdbffU) {
                    if (position_ + 1 >= text_.size() || text_[position_] != '\\' ||
                        text_[position_ + 1] != 'u') {
                        return fail("missing low surrogate");
                    }
                    position_ += 2;
                    char32_t low = 0;
                    if (!parseHex4(low)) {
                        return false;
                    }
                    if (low < 0xdc00U || low > 0xdfffU) {
                        return fail("invalid low surrogate");
                    }
                    codepoint = 0x10000U + ((codepoint - 0xd800U) << 10U) + (low - 0xdc00U);
                } else if (codepoint >= 0xdc00U && codepoint <= 0xdfffU) {
                    return fail("unexpected low surrogate");
                }
                if (!appendUtf8(out, codepoint, error_)) {
                    return fail("invalid unicode code point");
                }
                break;
            }
            default:
                return fail("invalid escape sequence");
            }
        }
        return fail("unterminated string");
    }

    bool parseHex4(char32_t& out) {
        if (position_ + 4 > text_.size()) {
            return fail("truncated unicode escape");
        }
        char32_t value = 0;
        for (int index = 0; index < 4; ++index) {
            const int digit = hexValue(text_[position_ + static_cast<std::size_t>(index)]);
            if (digit < 0) {
                return fail("invalid unicode escape");
            }
            value = (value << 4U) | static_cast<char32_t>(digit);
        }
        position_ += 4;
        out = value;
        return true;
    }

    bool parseNumber(double& out) {
        const std::size_t start = position_;
        if (position_ < text_.size() && text_[position_] == '-') {
            ++position_;
        }
        if (position_ >= text_.size() || !isDigit(text_[position_])) {
            return fail("invalid number");
        }
        if (text_[position_] == '0') {
            ++position_;
            if (position_ < text_.size() && isDigit(text_[position_])) {
                return fail("leading zero in number");
            }
        } else {
            while (position_ < text_.size() && isDigit(text_[position_])) {
                ++position_;
            }
        }
        if (position_ < text_.size() && text_[position_] == '.') {
            ++position_;
            if (position_ >= text_.size() || !isDigit(text_[position_])) {
                return fail("invalid number fraction");
            }
            while (position_ < text_.size() && isDigit(text_[position_])) {
                ++position_;
            }
        }
        if (position_ < text_.size() && (text_[position_] == 'e' || text_[position_] == 'E')) {
            ++position_;
            if (position_ < text_.size() && (text_[position_] == '+' || text_[position_] == '-')) {
                ++position_;
            }
            if (position_ >= text_.size() || !isDigit(text_[position_])) {
                return fail("invalid number exponent");
            }
            while (position_ < text_.size() && isDigit(text_[position_])) {
                ++position_;
            }
        }

        const char* first = text_.data() + start;
        const char* last = text_.data() + position_;
        double value = 0.0;
        const std::from_chars_result result = std::from_chars(first, last, value);
        if (result.ec != std::errc{} || result.ptr != last || !std::isfinite(value)) {
            return fail("number out of range");
        }
        out = value;
        return true;
    }

    std::string_view text_;
    std::string* error_ = nullptr;
    std::size_t position_ = 0;
    int depth_ = 0;
};

} // namespace

bool parseJson(std::string_view text, JsonValue& out, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    Parser parser(text, error);
    return parser.parse(out);
}

} // namespace hbn::l10n::detail