#include "hbn/core/module_manifest.hpp"

#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hbn {
namespace {

class ManifestParser {
  public:
    explicit ManifestParser(std::string_view text) : text_(text) {}

    Result<std::vector<ModuleManifestEntry>> parse() {
        if (!consume('{', "object")) {
            return failure();
        }

        bool seenSchema = false;
        bool seenModules = false;
        std::vector<ModuleManifestEntry> modules;

        while (ok_) {
            skipSpace();
            if (peek() == '}') {
                ++pos_;
                break;
            }

            std::string key;
            if (!parseString(key) || !consume(':', "':'")) {
                break;
            }

            if (key == "schema") {
                std::uint64_t schema = 0;
                if (!parseUnsigned(schema)) {
                    break;
                }
                if (schema != 1) {
                    fail("unsupported manifest schema");
                    break;
                }
                seenSchema = true;
            } else if (key == "modules") {
                if (!parseModules(modules)) {
                    break;
                }
                seenModules = true;
            } else if (!skipValue()) {
                break;
            }

            skipSpace();
            if (peek() == ',') {
                ++pos_;
                continue;
            }
            if (peek() == '}') {
                ++pos_;
                break;
            }
            fail("expected ',' or '}'");
        }

        if (!ok_) {
            return failure();
        }
        if (!seenSchema) {
            error_ = "manifest is missing 'schema'";
            return failure();
        }
        if (!seenModules) {
            error_ = "manifest is missing 'modules'";
            return failure();
        }

        skipSpace();
        if (pos_ != text_.size()) {
            error_ = "unexpected trailing data";
            return failure();
        }

        return Result<std::vector<ModuleManifestEntry>>::success(std::move(modules));
    }

  private:
    Result<std::vector<ModuleManifestEntry>> failure() const {
        return Result<std::vector<ModuleManifestEntry>>::failure(error_);
    }

    void fail(std::string message) {
        if (ok_) {
            error_ = std::move(message) + " at offset " + std::to_string(pos_);
            ok_ = false;
        }
    }

    char peek() const noexcept { return pos_ < text_.size() ? text_[pos_] : '\0'; }

    void skipSpace() noexcept {
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c != ' ' && c != '\t' && c != '\n' && c != '\r') {
                break;
            }
            ++pos_;
        }
    }

    bool consume(char expected, const char* what) {
        skipSpace();
        if (peek() != expected) {
            fail(std::string("expected ") + what);
            return false;
        }
        ++pos_;
        return true;
    }

    bool parseString(std::string& out) {
        if (!consume('"', "string")) {
            return false;
        }

        out.clear();
        while (pos_ < text_.size()) {
            const char c = text_[pos_++];
            if (c == '"') {
                return true;
            }
            if (c == '\\') {
                if (pos_ >= text_.size()) {
                    fail("unterminated escape");
                    return false;
                }
                const char escaped = text_[pos_++];
                switch (escaped) {
                case '"':
                case '\\':
                case '/':
                    out.push_back(escaped);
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
                case 'u':
                    fail("unicode escapes are not supported");
                    return false;
                default:
                    fail("invalid escape sequence");
                    return false;
                }
            } else {
                if (static_cast<unsigned char>(c) < 0x20) {
                    fail("control character in string");
                    return false;
                }
                out.push_back(c);
            }
        }

        fail("unterminated string");
        return false;
    }

    bool parseBool(bool& out) {
        skipSpace();
        if (text_.substr(pos_, 4) == "true") {
            pos_ += 4;
            out = true;
            return true;
        }
        if (text_.substr(pos_, 5) == "false") {
            pos_ += 5;
            out = false;
            return true;
        }
        fail("expected boolean");
        return false;
    }

    bool parseUnsigned(std::uint64_t& out) {
        skipSpace();
        if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') {
            fail("expected unsigned integer");
            return false;
        }

        std::uint64_t value = 0;
        while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
            const std::uint64_t digit = static_cast<std::uint64_t>(text_[pos_] - '0');
            if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10) {
                fail("integer overflow");
                return false;
            }
            value = value * 10 + digit;
            ++pos_;
        }
        out = value;
        return true;
    }

    bool skipNumber() {
        skipSpace();
        if (peek() == '-') {
            ++pos_;
        }
        if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') {
            fail("expected number");
            return false;
        }
        while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
            ++pos_;
        }
        if (peek() == '.') {
            ++pos_;
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
                ++pos_;
            }
        }
        if (peek() == 'e' || peek() == 'E') {
            ++pos_;
            if (peek() == '+' || peek() == '-') {
                ++pos_;
            }
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
                ++pos_;
            }
        }
        return true;
    }

    bool parseStringArray(std::vector<std::string>& out) {
        if (!consume('[', "array")) {
            return false;
        }

        skipSpace();
        if (peek() == ']') {
            ++pos_;
            return true;
        }

        while (ok_) {
            std::string value;
            if (!parseString(value)) {
                break;
            }
            out.push_back(std::move(value));

            skipSpace();
            if (peek() == ',') {
                ++pos_;
                continue;
            }
            if (peek() == ']') {
                ++pos_;
                break;
            }
            fail("expected ',' or ']'");
        }
        return ok_;
    }

    bool parseModule(ModuleManifestEntry& entry) {
        if (!consume('{', "module object")) {
            return false;
        }

        bool hasName = false;
        while (ok_) {
            skipSpace();
            if (peek() == '}') {
                ++pos_;
                break;
            }

            std::string key;
            if (!parseString(key) || !consume(':', "':'")) {
                break;
            }

            if (key == "name") {
                if (!parseString(entry.name)) {
                    break;
                }
                hasName = true;
            } else if (key == "target") {
                if (!parseString(entry.target)) {
                    break;
                }
            } else if (key == "optional") {
                if (!parseBool(entry.optional)) {
                    break;
                }
            } else if (key == "requires") {
                if (!parseStringArray(entry.dependencies)) {
                    break;
                }
            } else if (!skipValue()) {
                break;
            }

            skipSpace();
            if (peek() == ',') {
                ++pos_;
                continue;
            }
            if (peek() == '}') {
                ++pos_;
                break;
            }
            fail("expected ',' or '}'");
        }

        if (!ok_) {
            return false;
        }
        if (!hasName || entry.name.empty()) {
            fail("module entry is missing 'name'");
            return false;
        }
        return true;
    }

    bool parseModules(std::vector<ModuleManifestEntry>& out) {
        if (!consume('[', "array")) {
            return false;
        }

        skipSpace();
        if (peek() == ']') {
            ++pos_;
            return true;
        }

        while (ok_) {
            ModuleManifestEntry entry;
            if (!parseModule(entry)) {
                break;
            }
            out.push_back(std::move(entry));

            skipSpace();
            if (peek() == ',') {
                ++pos_;
                continue;
            }
            if (peek() == ']') {
                ++pos_;
                break;
            }
            fail("expected ',' or ']'");
        }
        return ok_;
    }

    bool skipValue() {
        skipSpace();
        switch (peek()) {
        case '"': {
            std::string ignored;
            return parseString(ignored);
        }
        case '{': {
            ++pos_;
            skipSpace();
            if (peek() == '}') {
                ++pos_;
                return true;
            }
            while (ok_) {
                std::string key;
                if (!parseString(key) || !consume(':', "':'") || !skipValue()) {
                    return false;
                }
                skipSpace();
                if (peek() == ',') {
                    ++pos_;
                    continue;
                }
                if (peek() == '}') {
                    ++pos_;
                    return true;
                }
                fail("expected ',' or '}'");
            }
            return false;
        }
        case '[': {
            ++pos_;
            skipSpace();
            if (peek() == ']') {
                ++pos_;
                return true;
            }
            while (ok_) {
                if (!skipValue()) {
                    return false;
                }
                skipSpace();
                if (peek() == ',') {
                    ++pos_;
                    continue;
                }
                if (peek() == ']') {
                    ++pos_;
                    return true;
                }
                fail("expected ',' or ']'");
            }
            return false;
        }
        case 't':
            return parseLiteral("true");
        case 'f':
            return parseLiteral("false");
        case 'n':
            return parseLiteral("null");
        default:
            if (peek() == '-' || (peek() >= '0' && peek() <= '9')) {
                return skipNumber();
            }
            fail("unexpected value");
            return false;
        }
    }

    bool parseLiteral(std::string_view literal) {
        if (text_.substr(pos_, literal.size()) != literal) {
            fail("unexpected value");
            return false;
        }
        pos_ += literal.size();
        return true;
    }

    std::string_view text_;
    std::size_t pos_ = 0;
    std::string error_;
    bool ok_ = true;
};

} // namespace

Result<std::vector<ModuleManifestEntry>> parseModuleManifest(std::string_view json) {
    return ManifestParser(json).parse();
}

} // namespace hbn
