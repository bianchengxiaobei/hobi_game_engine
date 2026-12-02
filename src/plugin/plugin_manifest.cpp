#include "plugin_manifest.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hbn::plugin::detail {
namespace {

class ManifestParser {
  public:
    explicit ManifestParser(std::string_view text) : text_(text) {}

    Result<std::vector<ManifestPlugin>> parse() {
        skipWhitespace();
        if (done()) {
            return Result<std::vector<ManifestPlugin>>::success({});
        }
        if (peek() == '\xEF' && remaining().starts_with("\xEF\xBB\xBF")) {
            position_ += 3;
            skipWhitespace();
        }
        if (!consume('{')) {
            return fail("manifest must be a JSON object");
        }

        std::vector<ManifestPlugin> plugins;
        skipWhitespace();
        if (consume('}')) {
            return Result<std::vector<ManifestPlugin>>::success(std::move(plugins));
        }

        while (true) {
            std::string key;
            if (!parseString(&key)) {
                return fail("expected manifest key");
            }
            skipWhitespace();
            if (!consume(':')) {
                return fail("expected ':' after manifest key");
            }
            skipWhitespace();
            if (key == "plugins") {
                if (!parsePlugins(&plugins)) {
                    return fail("invalid plugins array");
                }
            } else if (!skipValue(0)) {
                return fail("invalid manifest value");
            }

            skipWhitespace();
            if (consume('}')) {
                break;
            }
            if (!consume(',')) {
                return fail("expected ',' or '}' in manifest");
            }
            skipWhitespace();
        }

        skipWhitespace();
        if (!done()) {
            return fail("trailing content after manifest object");
        }
        return Result<std::vector<ManifestPlugin>>::success(std::move(plugins));
    }

  private:
    Result<std::vector<ManifestPlugin>> fail(std::string message) {
        return Result<std::vector<ManifestPlugin>>::failure(std::move(message) + " at offset " +
                                                            std::to_string(position_));
    }

    bool done() const noexcept { return position_ >= text_.size(); }

    char peek() const noexcept { return done() ? '\0' : text_[position_]; }

    std::string_view remaining() const noexcept { return text_.substr(position_); }

    void skipWhitespace() {
        while (!done()) {
            const char value = text_[position_];
            if (value != ' ' && value != '\t' && value != '\r' && value != '\n') {
                break;
            }
            ++position_;
        }
    }

    bool consume(char expected) {
        if (peek() != expected) {
            return false;
        }
        ++position_;
        return true;
    }

    bool consumeLiteral(std::string_view literal) {
        if (!remaining().starts_with(literal)) {
            return false;
        }
        position_ += literal.size();
        return true;
    }

    static void appendUtf8(std::string& output, std::uint32_t codepoint) {
        if (codepoint <= 0x7Fu) {
            output.push_back(static_cast<char>(codepoint));
        } else if (codepoint <= 0x7FFu) {
            output.push_back(static_cast<char>(0xC0u | (codepoint >> 6u)));
            output.push_back(static_cast<char>(0x80u | (codepoint & 0x3Fu)));
        } else if (codepoint <= 0xFFFFu) {
            output.push_back(static_cast<char>(0xE0u | (codepoint >> 12u)));
            output.push_back(static_cast<char>(0x80u | ((codepoint >> 6u) & 0x3Fu)));
            output.push_back(static_cast<char>(0x80u | (codepoint & 0x3Fu)));
        } else {
            output.push_back(static_cast<char>(0xF0u | (codepoint >> 18u)));
            output.push_back(static_cast<char>(0x80u | ((codepoint >> 12u) & 0x3Fu)));
            output.push_back(static_cast<char>(0x80u | ((codepoint >> 6u) & 0x3Fu)));
            output.push_back(static_cast<char>(0x80u | (codepoint & 0x3Fu)));
        }
    }

    bool parseHex4(std::uint32_t& value) {
        value = 0;
        for (int index = 0; index < 4; ++index) {
            if (done()) {
                return false;
            }
            const char digit = text_[position_++];
            value <<= 4u;
            if (digit >= '0' && digit <= '9') {
                value |= static_cast<std::uint32_t>(digit - '0');
            } else if (digit >= 'a' && digit <= 'f') {
                value |= static_cast<std::uint32_t>(digit - 'a' + 10);
            } else if (digit >= 'A' && digit <= 'F') {
                value |= static_cast<std::uint32_t>(digit - 'A' + 10);
            } else {
                return false;
            }
        }
        return true;
    }

    bool parseString(std::string* output) {
        if (output == nullptr || !consume('"')) {
            return false;
        }
        output->clear();
        while (!done()) {
            const char value = text_[position_++];
            if (value == '"') {
                return true;
            }
            if (value != '\\') {
                output->push_back(value);
                continue;
            }
            if (done()) {
                return false;
            }
            const char escape = text_[position_++];
            switch (escape) {
            case '"':
            case '\\':
            case '/':
                output->push_back(escape);
                break;
            case 'b':
                output->push_back('\b');
                break;
            case 'f':
                output->push_back('\f');
                break;
            case 'n':
                output->push_back('\n');
                break;
            case 'r':
                output->push_back('\r');
                break;
            case 't':
                output->push_back('\t');
                break;
            case 'u': {
                std::uint32_t codepoint = 0;
                if (!parseHex4(codepoint)) {
                    return false;
                }
                appendUtf8(*output, codepoint);
                break;
            }
            default:
                return false;
            }
        }
        return false;
    }

    bool parsePlugins(std::vector<ManifestPlugin>* plugins) {
        if (plugins == nullptr || !consume('[')) {
            return false;
        }
        skipWhitespace();
        if (consume(']')) {
            return true;
        }

        while (true) {
            ManifestPlugin plugin;
            if (!consume('{')) {
                return false;
            }
            skipWhitespace();
            if (!consume('}')) {
                while (true) {
                    std::string key;
                    if (!parseString(&key)) {
                        return false;
                    }
                    skipWhitespace();
                    if (!consume(':')) {
                        return false;
                    }
                    skipWhitespace();
                    if (key == "path") {
                        if (!parseString(&plugin.path)) {
                            return false;
                        }
                    } else if (key == "enabled") {
                        if (consumeLiteral("true")) {
                            plugin.enabled = true;
                        } else if (consumeLiteral("false")) {
                            plugin.enabled = false;
                        } else {
                            return false;
                        }
                    } else if (!skipValue(0)) {
                        return false;
                    }

                    skipWhitespace();
                    if (consume('}')) {
                        break;
                    }
                    if (!consume(',')) {
                        return false;
                    }
                    skipWhitespace();
                }
            }

            if (plugin.path.empty()) {
                return false;
            }
            plugins->push_back(std::move(plugin));

            skipWhitespace();
            if (consume(']')) {
                return true;
            }
            if (!consume(',')) {
                return false;
            }
            skipWhitespace();
        }
    }

    bool skipValue(int depth) {
        if (depth > 64) {
            return false;
        }
        skipWhitespace();
        if (done()) {
            return false;
        }

        const char value = peek();
        if (value == '"') {
            std::string ignored;
            return parseString(&ignored);
        }
        if (value == '{') {
            ++position_;
            skipWhitespace();
            if (consume('}')) {
                return true;
            }
            while (true) {
                std::string key;
                if (!parseString(&key)) {
                    return false;
                }
                skipWhitespace();
                if (!consume(':')) {
                    return false;
                }
                if (!skipValue(depth + 1)) {
                    return false;
                }
                skipWhitespace();
                if (consume('}')) {
                    return true;
                }
                if (!consume(',')) {
                    return false;
                }
                skipWhitespace();
            }
        }
        if (value == '[') {
            ++position_;
            skipWhitespace();
            if (consume(']')) {
                return true;
            }
            while (true) {
                if (!skipValue(depth + 1)) {
                    return false;
                }
                skipWhitespace();
                if (consume(']')) {
                    return true;
                }
                if (!consume(',')) {
                    return false;
                }
                skipWhitespace();
            }
        }
        if (consumeLiteral("true") || consumeLiteral("false") || consumeLiteral("null")) {
            return true;
        }
        const std::size_t start = position_;
        if (peek() == '-') {
            ++position_;
        }
        bool digits = false;
        while (!done() && peek() >= '0' && peek() <= '9') {
            digits = true;
            ++position_;
        }
        if (!digits) {
            position_ = start;
            return false;
        }
        if (peek() == '.') {
            ++position_;
            while (!done() && peek() >= '0' && peek() <= '9') {
                ++position_;
            }
        }
        if (peek() == 'e' || peek() == 'E') {
            ++position_;
            if (peek() == '+' || peek() == '-') {
                ++position_;
            }
            while (!done() && peek() >= '0' && peek() <= '9') {
                ++position_;
            }
        }
        return true;
    }

    std::string_view text_;
    std::size_t position_ = 0;
};

} // namespace

Result<std::vector<ManifestPlugin>> parsePluginManifest(std::string_view text) {
    ManifestParser parser(text);
    return parser.parse();
}

} // namespace hbn::plugin::detail
