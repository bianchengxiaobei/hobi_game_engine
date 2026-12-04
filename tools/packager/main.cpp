#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(HBN_PACKAGER_HAS_STREAMING)
#include <hbn/streaming/world_package.hpp>
#endif

namespace {

namespace fs = std::filesystem;

struct Options {
    fs::path game;
    fs::path runtimeDirectory;
    fs::path assets;
    fs::path output;
    std::string package;
    std::string version = "1.0.0";
    fs::path scriptAssembly;
    fs::path scriptRuntimeConfig;
    fs::path scriptBootstrap;
    fs::path scene;
    fs::path world;
    fs::path languages;
    fs::path languagesManifest;
    fs::path baseL10n;
    fs::path inputAsset;
    fs::path reportJson;
    std::string worldPackagePath;
    std::string scriptClass;
    std::string defaultLocale = "zh-Hans";
    std::string remoteManifest;
    std::string languageBaseUrl;
    bool defaultLocaleExplicit = false;
    bool force = false;
};

void printUsage() {
    std::fprintf(stdout,
                 "usage: hbn_packager --game=<exe> --assets=<dir> --output=<dir> "
                 "--package=<name> [options]\n"
                 "options:\n"
                 "  --runtime-dir=<dir>          runtime DLL directory (default: game dir)\n"
                 "  --package-version=<version>  package version (default: 1.0.0)\n"
                 "  --script-assembly=<dll>      managed script assembly\n"
                 "  --script-runtime-config=<json> managed runtime config\n"
                 "  --script-bootstrap=<dll>     managed bootstrap assembly\n"
                 "  --script-class=<type>        script class enabled by run.bat\n"
                 "  --scene=<file>               copy startup scene and wire run.bat\n"
                 "  --world=<dir|manifest>       validate and stage a baked world\n"
                 "  --input-asset=<file>         copy cooked input asset and wire run.bat\n"
                 "  --report-json=<file>         write a structured packaging report\n"
                 "  --languages=<dir>            copy validated language packs\n"
                 "  --languages-json=<file>      input languages.json metadata\n"
                 "  --base-l10n=<file>           copy default translation table to l10n.json\n"
                 "  --default-locale=<tag>       default locale (default: zh-Hans)\n"
                 "  --remote-manifest=<url>      package.json locale.remoteManifest\n"
                 "  --base-url=<url>             language pack URL; {locale} is replaced\n"
                 "  --force                      replace a non-empty output directory\n");
}

fs::path absolutePath(const fs::path& path) {
    std::error_code error;
    const fs::path absolute = fs::absolute(path, error);
    return (error ? path : absolute).lexically_normal();
}

std::wstring lowerText(std::wstring text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](const wchar_t value) { return static_cast<wchar_t>(std::towlower(value)); });
    return text;
}

bool pathWithin(const fs::path& child, const fs::path& parent) {
    const fs::path normalizedChild = absolutePath(child);
    const fs::path normalizedParent = absolutePath(parent);
    auto childPart = normalizedChild.begin();
    for (auto parentPart = normalizedParent.begin(); parentPart != normalizedParent.end();
         ++parentPart, ++childPart) {
        if (childPart == normalizedChild.end() ||
            lowerText(childPart->wstring()) != lowerText(parentPart->wstring())) {
            return false;
        }
    }
    return true;
}

bool validPackageName(const std::string& value) {
    if (value.empty()) {
        return false;
    }
    return std::all_of(value.begin(), value.end(), [](const char character) {
        const auto byte = static_cast<unsigned char>(character);
        return std::isalnum(byte) != 0 || character == '_' || character == '-' || character == '.';
    });
}

bool validScriptClass(const std::string& value) {
    if (value.empty()) {
        return true;
    }
    return std::all_of(value.begin(), value.end(), [](const char character) {
        const auto byte = static_cast<unsigned char>(character);
        return std::isalnum(byte) != 0 || character == '_' || character == '.' ||
               character == '+' || character == '-';
    });
}

bool readLittleEndianU32(std::ifstream& file, const std::uint64_t offset, std::uint32_t& value) {
    std::array<unsigned char, 4> bytes{};
    file.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!file) {
        return false;
    }
    value = static_cast<std::uint32_t>(bytes[0]) | (static_cast<std::uint32_t>(bytes[1]) << 8U) |
            (static_cast<std::uint32_t>(bytes[2]) << 16U) |
            (static_cast<std::uint32_t>(bytes[3]) << 24U);
    return true;
}

std::string lowerExtension(const fs::path& path) {
    std::string extension = path.extension().string();
    std::transform(
        extension.begin(), extension.end(), extension.begin(),
        [](const unsigned char value) { return static_cast<char>(std::tolower(value)); });
    return extension;
}

bool validateNavMeshAsset(const fs::path& path, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot open navmesh asset: " + path.string();
        return false;
    }
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    constexpr std::uint64_t trailerSize = 8;
    if (size < 0 || static_cast<std::uint64_t>(size) < 64 + trailerSize) {
        error = "navmesh asset is too small: " + path.string();
        return false;
    }
    std::array<char, 8> magic{};
    file.seekg(0, std::ios::beg);
    file.read(magic.data(), static_cast<std::streamsize>(magic.size()));
    constexpr std::array<char, 8> expected = {'H', 'B', 'N', 'N', 'A', 'V', '1', '\0'};
    if (!file || magic != expected) {
        error = "navmesh asset has an invalid magic: " + path.string();
        return false;
    }
    std::uint32_t version = 0;
    std::uint32_t tileCount = 0;
    std::uint32_t tileSize = 0;
    if (!readLittleEndianU32(file, 8, version) || (version != 1 && version != 2) ||
        (version == 1 && !readLittleEndianU32(file, 44, tileCount)) ||
        (version == 2 && !readLittleEndianU32(file, 60, tileCount)) || tileCount != 1 ||
        (version == 1 && !readLittleEndianU32(file, 60, tileSize)) ||
        (version == 2 && !readLittleEndianU32(file, 76, tileSize)) || tileSize == 0 ||
        tileSize > 64U * 1024U * 1024U) {
        error = "navmesh asset header is invalid: " + path.string();
        return false;
    }
    const std::uint64_t headerSize = version == 2 ? 80 : 64;
    if (static_cast<std::uint64_t>(size) != headerSize + tileSize + trailerSize) {
        error = "navmesh asset size does not match its tile payload: " + path.string();
        return false;
    }
    return true;
}

bool validateBehaviorTreeAsset(const fs::path& path, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot open behavior tree asset: " + path.string();
        return false;
    }
    std::array<unsigned char, 4096> buffer{};
    file.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(buffer.size()));
    const std::streamsize count = file.gcount();
    std::size_t offset = 0;
    if (count >= 3 && buffer[0] == 0xef && buffer[1] == 0xbb && buffer[2] == 0xbf) {
        offset = 3;
    }
    while (offset < static_cast<std::size_t>(count) && std::isspace(buffer[offset]) != 0) {
        ++offset;
    }
    if (offset >= static_cast<std::size_t>(count) ||
        (buffer[offset] != '<' && buffer[offset] != '{')) {
        error = "behavior tree asset is not XML or JSON: " + path.string();
        return false;
    }
    return true;
}

bool validateAiAssets(const fs::path& assets, std::string& error) {
    std::size_t navMeshCount = 0;
    std::size_t behaviorTreeCount = 0;
    std::error_code fsError;
    fs::recursive_directory_iterator iterator(assets, fsError);
    const fs::recursive_directory_iterator end;
    if (fsError) {
        error = "failed to scan assets: " + fsError.message();
        return false;
    }
    for (; iterator != end; iterator.increment(fsError)) {
        if (fsError) {
            error = "failed to scan assets: " + fsError.message();
            return false;
        }
        if (!iterator->is_regular_file()) {
            continue;
        }
        const std::string extension = lowerExtension(iterator->path());
        if (extension == ".hbnnav") {
            if (!validateNavMeshAsset(iterator->path(), error)) {
                return false;
            }
            ++navMeshCount;
        } else if (extension == ".hbnbt") {
            if (!validateBehaviorTreeAsset(iterator->path(), error)) {
                return false;
            }
            ++behaviorTreeCount;
        }
    }
    std::fprintf(stdout, "assets: %zu navmesh, %zu behavior trees validated\n", navMeshCount,
                 behaviorTreeCount);
    return true;
}
std::string jsonString(const std::string& value) {
    std::ostringstream output;
    output << '"';
    for (const char character : value) {
        const auto byte = static_cast<unsigned char>(character);
        switch (character) {
        case '"':
            output << "\\\"";
            break;
        case '\\':
            output << "\\\\";
            break;
        case '\n':
            output << "\\n";
            break;
        case '\r':
            output << "\\r";
            break;
        case '\t':
            output << "\\t";
            break;
        default:
            if (byte < 0x20) {
                static constexpr char kHex[] = "0123456789abcdef";
                output << "\\u00" << kHex[byte >> 4] << kHex[byte & 0x0f];
            } else {
                output << character;
            }
            break;
        }
    }
    output << '"';
    return output.str();
}

struct JsonValue {
    enum class Type : std::uint8_t { Null, Boolean, Number, String, Array, Object };

    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string text;
    std::vector<JsonValue> items;
    std::vector<std::pair<std::string, JsonValue>> members;

    const JsonValue* find(std::string_view key) const noexcept {
        for (const auto& member : members) {
            if (member.first == key) {
                return &member.second;
            }
        }
        return nullptr;
    }
};

class JsonParser {
  public:
    explicit JsonParser(std::string_view text) : text_(text) {}

    bool parse(JsonValue& value, std::string& error) {
        if (text_.starts_with("\xEF\xBB\xBF")) {
            position_ = 3;
        }
        skipWhitespace();
        if (!parseValue(value, 0)) {
            error = error_;
            return false;
        }
        skipWhitespace();
        if (position_ != text_.size()) {
            fail("unexpected trailing characters");
            error = error_;
            return false;
        }
        return true;
    }

  private:
    bool parseValue(JsonValue& value, int depth) {
        if (depth > 64) {
            return fail("JSON nesting is too deep");
        }
        skipWhitespace();
        if (position_ >= text_.size()) {
            return fail("unexpected end of JSON");
        }
        switch (text_[position_]) {
        case '{':
            return parseObject(value, depth);
        case '[':
            return parseArray(value, depth);
        case '"':
            value.type = JsonValue::Type::String;
            return parseString(value.text);
        case 't':
            return parseLiteral("true", JsonValue::Type::Boolean, value, true);
        case 'f':
            return parseLiteral("false", JsonValue::Type::Boolean, value, false);
        case 'n':
            return parseLiteral("null", JsonValue::Type::Null, value, false);
        default:
            return parseNumber(value);
        }
    }

    bool parseObject(JsonValue& value, int depth) {
        ++position_;
        value.type = JsonValue::Type::Object;
        skipWhitespace();
        if (consume('}')) {
            return true;
        }
        while (true) {
            skipWhitespace();
            std::string key;
            if (!parseString(key)) {
                return false;
            }
            if (value.find(key) != nullptr) {
                return fail("duplicate JSON object key");
            }
            skipWhitespace();
            if (!consume(':')) {
                return fail("expected ':' after JSON key");
            }
            JsonValue child;
            if (!parseValue(child, depth + 1)) {
                return false;
            }
            value.members.emplace_back(std::move(key), std::move(child));
            skipWhitespace();
            if (consume('}')) {
                return true;
            }
            if (!consume(',')) {
                return fail("expected ',' or '}' in JSON object");
            }
        }
    }

    bool parseArray(JsonValue& value, int depth) {
        ++position_;
        value.type = JsonValue::Type::Array;
        skipWhitespace();
        if (consume(']')) {
            return true;
        }
        while (true) {
            JsonValue child;
            if (!parseValue(child, depth + 1)) {
                return false;
            }
            value.items.push_back(std::move(child));
            skipWhitespace();
            if (consume(']')) {
                return true;
            }
            if (!consume(',')) {
                return fail("expected ',' or ']' in JSON array");
            }
        }
    }

    bool parseString(std::string& output) {
        if (!consume('"')) {
            return fail("expected JSON string");
        }
        output.clear();
        while (position_ < text_.size()) {
            const unsigned char character = static_cast<unsigned char>(text_[position_++]);
            if (character == '"') {
                return true;
            }
            if (character < 0x20) {
                return fail("unescaped control character in JSON string");
            }
            if (character != '\\') {
                output.push_back(static_cast<char>(character));
                continue;
            }
            if (position_ >= text_.size()) {
                return fail("unterminated JSON escape");
            }
            const char escape = text_[position_++];
            switch (escape) {
            case '"':
                output.push_back('"');
                break;
            case '\\':
                output.push_back('\\');
                break;
            case '/':
                output.push_back('/');
                break;
            case 'b':
                output.push_back('\b');
                break;
            case 'f':
                output.push_back('\f');
                break;
            case 'n':
                output.push_back('\n');
                break;
            case 'r':
                output.push_back('\r');
                break;
            case 't':
                output.push_back('\t');
                break;
            case 'u': {
                std::uint32_t codePoint = 0;
                if (!parseHex4(codePoint)) {
                    return false;
                }
                if (codePoint >= 0xD800 && codePoint <= 0xDBFF) {
                    if (position_ + 1 >= text_.size() || text_[position_] != '\\' ||
                        text_[position_ + 1] != 'u') {
                        return fail("missing low surrogate in JSON string");
                    }
                    position_ += 2;
                    std::uint32_t low = 0;
                    if (!parseHex4(low) || low < 0xDC00 || low > 0xDFFF) {
                        return fail("invalid low surrogate in JSON string");
                    }
                    codePoint = 0x10000U + ((codePoint - 0xD800U) << 10U) + (low - 0xDC00U);
                } else if (codePoint >= 0xDC00 && codePoint <= 0xDFFF) {
                    return fail("unexpected low surrogate in JSON string");
                }
                appendUtf8(output, codePoint);
                break;
            }
            default:
                return fail("invalid JSON escape");
            }
        }
        return fail("unterminated JSON string");
    }

    bool parseHex4(std::uint32_t& value) {
        if (position_ + 4 > text_.size()) {
            return fail("incomplete JSON unicode escape");
        }
        value = 0;
        for (int index = 0; index < 4; ++index) {
            const char character = text_[position_++];
            std::uint32_t digit = 0;
            if (character >= '0' && character <= '9') {
                digit = static_cast<std::uint32_t>(character - '0');
            } else if (character >= 'a' && character <= 'f') {
                digit = static_cast<std::uint32_t>(character - 'a') + 10U;
            } else if (character >= 'A' && character <= 'F') {
                digit = static_cast<std::uint32_t>(character - 'A') + 10U;
            } else {
                return fail("invalid JSON unicode escape");
            }
            value = (value << 4U) | digit;
        }
        return true;
    }

    static void appendUtf8(std::string& output, std::uint32_t codePoint) {
        if (codePoint <= 0x7FU) {
            output.push_back(static_cast<char>(codePoint));
        } else if (codePoint <= 0x7FFU) {
            output.push_back(static_cast<char>(0xC0U | (codePoint >> 6U)));
            output.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
        } else if (codePoint <= 0xFFFFU) {
            output.push_back(static_cast<char>(0xE0U | (codePoint >> 12U)));
            output.push_back(static_cast<char>(0x80U | ((codePoint >> 6U) & 0x3FU)));
            output.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
        } else {
            output.push_back(static_cast<char>(0xF0U | (codePoint >> 18U)));
            output.push_back(static_cast<char>(0x80U | ((codePoint >> 12U) & 0x3FU)));
            output.push_back(static_cast<char>(0x80U | ((codePoint >> 6U) & 0x3FU)));
            output.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
        }
    }

    bool parseNumber(JsonValue& value) {
        const std::size_t start = position_;
        if (position_ < text_.size() && text_[position_] == '-') {
            ++position_;
        }
        if (position_ >= text_.size() ||
            !std::isdigit(static_cast<unsigned char>(text_[position_]))) {
            return fail("invalid JSON number");
        }
        if (text_[position_] == '0') {
            ++position_;
        } else {
            while (position_ < text_.size() &&
                   std::isdigit(static_cast<unsigned char>(text_[position_]))) {
                ++position_;
            }
        }
        if (position_ < text_.size() && text_[position_] == '.') {
            ++position_;
            if (position_ >= text_.size() ||
                !std::isdigit(static_cast<unsigned char>(text_[position_]))) {
                return fail("invalid JSON number");
            }
            while (position_ < text_.size() &&
                   std::isdigit(static_cast<unsigned char>(text_[position_]))) {
                ++position_;
            }
        }
        if (position_ < text_.size() && (text_[position_] == 'e' || text_[position_] == 'E')) {
            ++position_;
            if (position_ < text_.size() && (text_[position_] == '+' || text_[position_] == '-')) {
                ++position_;
            }
            if (position_ >= text_.size() ||
                !std::isdigit(static_cast<unsigned char>(text_[position_]))) {
                return fail("invalid JSON number");
            }
            while (position_ < text_.size() &&
                   std::isdigit(static_cast<unsigned char>(text_[position_]))) {
                ++position_;
            }
        }
        double parsed = 0.0;
        const char* begin = text_.data() + start;
        const char* end = text_.data() + position_;
        const auto result = std::from_chars(begin, end, parsed);
        if (result.ec != std::errc{} || result.ptr != end) {
            return fail("invalid JSON number");
        }
        value.type = JsonValue::Type::Number;
        value.number = parsed;
        return true;
    }

    bool parseLiteral(std::string_view literal, JsonValue::Type type, JsonValue& value,
                      bool boolean) {
        if (text_.substr(position_, literal.size()) != literal) {
            return fail("invalid JSON literal");
        }
        position_ += literal.size();
        value.type = type;
        value.boolean = boolean;
        return true;
    }

    bool consume(char character) {
        if (position_ < text_.size() && text_[position_] == character) {
            ++position_;
            return true;
        }
        return false;
    }

    void skipWhitespace() {
        while (position_ < text_.size()) {
            const char character = text_[position_];
            if (character != ' ' && character != '\n' && character != '\r' && character != '\t') {
                break;
            }
            ++position_;
        }
    }

    bool fail(std::string message) {
        if (error_.empty()) {
            error_ = std::move(message) + " at byte " + std::to_string(position_);
        }
        return false;
    }

    std::string_view text_;
    std::size_t position_ = 0;
    std::string error_;
};

std::string batchEscape(const std::string& value) {
    std::string escaped;
    escaped.reserve(value.size());
    for (const char character : value) {
        if (character == '%') {
            escaped += "%%";
        } else {
            escaped.push_back(character);
        }
    }
    return escaped;
}

bool writeText(const fs::path& path, const std::string& text, bool crlf) {
    std::ofstream file(path, std::ios::binary);
    if (!file) {
        return false;
    }
    if (crlf) {
        for (const char character : text) {
            if (character == '\n') {
                file << '\r';
            }
            file << character;
        }
    } else {
        file << text;
    }
    return static_cast<bool>(file);
}

bool copyFile(const fs::path& source, const fs::path& destination, std::string& error) {
    std::error_code copyError;
    fs::copy_file(source, destination, fs::copy_options::overwrite_existing, copyError);
    if (copyError) {
        error = "failed to copy " + source.string() + ": " + copyError.message();
        return false;
    }
    return true;
}

bool copyDirectory(const fs::path& source, const fs::path& destination, std::string& error) {
    std::error_code fsError;
    fs::create_directories(destination, fsError);
    if (fsError) {
        error = "failed to create " + destination.string() + ": " + fsError.message();
        return false;
    }
    fs::recursive_directory_iterator iterator(source, fs::directory_options::skip_permission_denied,
                                              fsError);
    const fs::recursive_directory_iterator end;
    if (fsError) {
        error = "failed to read " + source.string() + ": " + fsError.message();
        return false;
    }
    for (; iterator != end; iterator.increment(fsError)) {
        if (fsError) {
            error = "failed to enumerate " + source.string() + ": " + fsError.message();
            return false;
        }
        const fs::path relative = iterator->path().lexically_relative(source);
        const fs::path target = destination / relative;
        const fs::file_status status = iterator->symlink_status(fsError);
        if (fsError) {
            error = "failed to inspect " + iterator->path().string() + ": " + fsError.message();
            return false;
        }
        if (fs::is_directory(status)) {
            fs::create_directories(target, fsError);
        } else if (fs::is_regular_file(status)) {
            fs::copy_file(iterator->path(), target, fs::copy_options::overwrite_existing, fsError);
        } else if (fs::is_symlink(status)) {
            fs::copy_symlink(iterator->path(), target, fsError);
        }
        if (fsError) {
            error = "failed to copy " + iterator->path().string() + ": " + fsError.message();
            return false;
        }
    }
    return true;
}

bool copyRuntime(const Options& options, const fs::path& runtimeDirectory,
                 const fs::path& destination, std::string& error) {
    if (!copyFile(options.game, destination / options.game.filename(), error)) {
        return false;
    }
    std::error_code fsError;
    for (fs::directory_iterator iterator(runtimeDirectory, fsError), end; iterator != end;
         iterator.increment(fsError)) {
        if (fsError) {
            error = "failed to enumerate " + runtimeDirectory.string() + ": " + fsError.message();
            return false;
        }
        std::string extension = iterator->path().extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(), [](const char value) {
            return static_cast<char>(std::tolower(static_cast<unsigned char>(value)));
        });
        if (extension != ".dll" || !iterator->is_regular_file()) {
            continue;
        }
        if (!copyFile(iterator->path(), destination / iterator->path().filename(), error)) {
            return false;
        }
    }
    return true;
}

bool copyScripts(const Options& options, const fs::path& destination, std::string& error) {
    if (options.scriptAssembly.empty()) {
        return true;
    }
    std::error_code fsError;
    fs::create_directories(destination, fsError);
    if (fsError) {
        error = "failed to create " + destination.string() + ": " + fsError.message();
        return false;
    }
    for (const fs::path& source :
         {options.scriptAssembly, options.scriptRuntimeConfig, options.scriptBootstrap}) {
        if (!copyFile(source, destination / source.filename(), error)) {
            return false;
        }
        fs::path dependencies = source;
        dependencies.replace_extension(".deps.json");
        if (fs::is_regular_file(dependencies)) {
            if (!copyFile(dependencies, destination / dependencies.filename(), error)) {
                return false;
            }
        }
    }
    return true;
}

bool validLocaleTag(std::string_view value) {
    if (value.empty()) {
        return false;
    }
    return std::all_of(value.begin(), value.end(), [](const char character) {
        const auto byte = static_cast<unsigned char>(character);
        return std::isalnum(byte) != 0 || character == '-' || character == '_';
    });
}

bool safeRelativePath(std::string_view value) {
    if (value.empty()) {
        return false;
    }
    const fs::path path = fs::path(std::string(value));
    if (path.empty() || path.is_absolute() || path.has_root_name() || path.has_root_directory()) {
        return false;
    }
    for (const fs::path& component : path) {
        if (component == "." || component == "..") {
            return false;
        }
        const std::string text = component.string();
        if (text.find(':') != std::string::npos) {
            return false;
        }
    }
    return true;
}

bool isSha256(std::string_view value) {
    return value.size() == 64U && std::all_of(value.begin(), value.end(), [](const char character) {
               return std::isxdigit(static_cast<unsigned char>(character)) != 0;
           });
}

bool readText(const fs::path& path, std::string& text, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot open " + path.string();
        return false;
    }
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    constexpr std::streamoff maxSize = 64 * 1024 * 1024;
    if (size < 0 || size > maxSize) {
        error = "cannot read " + path.string() + ": invalid size";
        return false;
    }
    file.seekg(0, std::ios::beg);
    text.resize(static_cast<std::size_t>(size));
    if (!text.empty()) {
        file.read(text.data(), static_cast<std::streamsize>(text.size()));
        if (!file) {
            error = "cannot read " + path.string();
            return false;
        }
    }
    return true;
}

bool readJson(const fs::path& path, JsonValue& value, std::string& error) {
    std::string text;
    if (!readText(path, text, error)) {
        return false;
    }
    std::string parseError;
    if (!JsonParser(text).parse(value, parseError)) {
        error = "invalid JSON in " + path.string() + ": " + parseError;
        return false;
    }
    return true;
}

constexpr std::size_t kMaxClothBytes = 4U * 1024U * 1024U;
constexpr std::size_t kMaxClothPinnedVertices = 65536U;
constexpr std::size_t kMaxClothSkinBindings = 262144U;
constexpr std::size_t kMaxClothBoneNameBytes = 256U;
constexpr std::size_t kMaxClothHashBytes = 256U;
constexpr std::size_t kMaxFractureBytes = 8U * 1024U * 1024U;
constexpr std::size_t kMaxFractureChunks = 64U;
constexpr std::size_t kMaxFractureVertices = 65536U;
constexpr std::size_t kMaxFractureIndices = 196608U;
constexpr std::size_t kMaxFractureHashBytes = 256U;

int hexValue(const char value) {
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

bool normalizeGuid(const std::string_view text, std::string& normalized) {
    std::string result;
    result.reserve(32);
    for (const char character : text) {
        if (character == '-' || character == '{' || character == '}') {
            continue;
        }
        const int digit = hexValue(character);
        if (digit < 0 || result.size() >= 32) {
            return false;
        }
        result.push_back(static_cast<char>(std::tolower(character)));
    }
    if (result.size() != 32 ||
        std::all_of(result.begin(), result.end(), [](const char value) { return value == '0'; })) {
        return false;
    }
    normalized = std::move(result);
    return true;
}

bool readClothU32(const JsonValue& value, std::uint32_t& out) {
    if (value.type != JsonValue::Type::Number || !std::isfinite(value.number) ||
        value.number < 0.0 || value.number > 4294967295.0 ||
        std::floor(value.number) != value.number) {
        return false;
    }
    out = static_cast<std::uint32_t>(value.number);
    return true;
}

bool readClothFloat(const JsonValue& value, double& out) {
    if (value.type != JsonValue::Type::Number || !std::isfinite(value.number) ||
        std::abs(value.number) > 1.0e30) {
        return false;
    }
    out = value.number;
    return true;
}

bool collectAssetCatalogGuids(const fs::path& assets, std::unordered_set<std::string>& guids,
                              bool& found, std::string& error) {
    found = false;
    const fs::path catalogPath = assets / "asset_catalog.json";
    std::error_code fsError;
    if (!fs::is_regular_file(catalogPath, fsError)) {
        return true;
    }
    found = true;
    JsonValue root;
    if (!readJson(catalogPath, root, error)) {
        return false;
    }
    if (root.type != JsonValue::Type::Object) {
        error = "asset_catalog.json root must be an object";
        return false;
    }
    const JsonValue* schema = root.find("schema");
    if (schema == nullptr || schema->type != JsonValue::Type::Number || schema->number != 1.0) {
        error = "asset_catalog.json schema must be 1";
        return false;
    }
    const JsonValue* catalogAssets = root.find("assets");
    if (catalogAssets == nullptr || catalogAssets->type != JsonValue::Type::Object) {
        error = "asset_catalog.json assets must be an object";
        return false;
    }
    const auto addGuid = [&guids](const std::string_view value) {
        std::string normalized;
        if (normalizeGuid(value, normalized)) {
            guids.insert(std::move(normalized));
        }
    };
    for (const auto& [logicalGuid, asset] : catalogAssets->members) {
        addGuid(logicalGuid);
        if (asset.type != JsonValue::Type::Object) {
            error = "asset_catalog.json asset entry must be an object: " + logicalGuid;
            return false;
        }
        const JsonValue* variants = asset.find("variants");
        if (variants == nullptr || variants->type != JsonValue::Type::Array) {
            error = "asset_catalog.json asset is missing variants: " + logicalGuid;
            return false;
        }
        for (const JsonValue& variant : variants->items) {
            if (variant.type != JsonValue::Type::Object) {
                error = "asset_catalog.json variant must be an object: " + logicalGuid;
                return false;
            }
            const JsonValue* guid = variant.find("guid");
            if (guid == nullptr || guid->type != JsonValue::Type::String) {
                error = "asset_catalog.json variant is missing guid: " + logicalGuid;
                return false;
            }
            addGuid(guid->text);
        }
    }
    if (const JsonValue* meshLods = root.find("meshLods"); meshLods != nullptr) {
        if (meshLods->type != JsonValue::Type::Object) {
            error = "asset_catalog.json meshLods must be an object";
            return false;
        }
        for (const auto& [guid, lods] : meshLods->members) {
            (void)lods;
            addGuid(guid);
        }
    }
    return true;
}

bool validateClothAsset(const fs::path& path, const std::unordered_set<std::string>& catalogGuids,
                        const bool hasCatalog, std::string& error) {
    std::string text;
    std::string readError;
    if (!readText(path, text, readError)) {
        error = readError;
        return false;
    }
    const std::string prefix = "invalid cloth asset " + path.string() + ": ";
    if (text.size() > kMaxClothBytes) {
        error = prefix + "file is too large";
        return false;
    }
    JsonValue root;
    std::string parseError;
    if (!JsonParser(text).parse(root, parseError)) {
        error = prefix + "JSON parse failed: " + parseError;
        return false;
    }
    if (root.type != JsonValue::Type::Object) {
        error = prefix + "root must be an object";
        return false;
    }
    const JsonValue* version = root.find("version");
    std::uint32_t versionValue = 0;
    if (version == nullptr || !readClothU32(*version, versionValue) || versionValue != 1) {
        error = prefix + "version must be 1";
        return false;
    }
    const JsonValue* sourceMesh = root.find("sourceMesh");
    std::string sourceGuid;
    if (sourceMesh == nullptr || sourceMesh->type != JsonValue::Type::String ||
        !normalizeGuid(sourceMesh->text, sourceGuid)) {
        error = prefix + "sourceMesh must be a non-zero GUID";
        return false;
    }
    const JsonValue* sourceHash = root.find("sourceHash");
    if (sourceHash == nullptr || sourceHash->type != JsonValue::Type::String ||
        sourceHash->text.empty() || sourceHash->text.size() > kMaxClothHashBytes) {
        error = prefix + "sourceHash must be a non-empty string";
        return false;
    }
    if (const JsonValue* pinned = root.find("pinnedVertices"); pinned != nullptr) {
        if (pinned->type != JsonValue::Type::Array ||
            pinned->items.size() > kMaxClothPinnedVertices) {
            error = prefix + "pinnedVertices must be an array";
            return false;
        }
        for (const JsonValue& item : pinned->items) {
            std::uint32_t index = 0;
            if (!readClothU32(item, index)) {
                error = prefix + "pinned vertex must be a valid uint32";
                return false;
            }
        }
    }
    if (const JsonValue* skin = root.find("skin"); skin != nullptr) {
        if (skin->type != JsonValue::Type::Array || skin->items.size() > kMaxClothSkinBindings) {
            error = prefix + "skin must be an array";
            return false;
        }
        for (const JsonValue& item : skin->items) {
            if (item.type != JsonValue::Type::Object) {
                error = prefix + "skin entry must be an object";
                return false;
            }
            const JsonValue* bone = item.find("bone");
            const JsonValue* vertex = item.find("vertex");
            const JsonValue* weight = item.find("weight");
            std::uint32_t vertexIndex = 0;
            double weightValue = 0.0;
            if (bone == nullptr || bone->type != JsonValue::Type::String || bone->text.empty() ||
                bone->text.size() > kMaxClothBoneNameBytes) {
                error = prefix + "skin bone must be a non-empty string";
                return false;
            }
            if (vertex == nullptr || !readClothU32(*vertex, vertexIndex)) {
                error = prefix + "skin vertex must be a valid uint32";
                return false;
            }
            if (weight == nullptr || !readClothFloat(*weight, weightValue) || weightValue < 0.0 ||
                weightValue > 1.0) {
                error = prefix + "skin weight must be in [0, 1]";
                return false;
            }
        }
    }
    if (const JsonValue* jolt = root.find("jolt"); jolt != nullptr) {
        if (jolt->type != JsonValue::Type::Object) {
            error = prefix + "jolt must be an object";
            return false;
        }
        const auto readOptionalNumber = [&](const char* name, double& value) {
            const JsonValue* field = jolt->find(name);
            if (field == nullptr) {
                return true;
            }
            return readClothFloat(*field, value);
        };
        double number = 0.0;
        if (!readOptionalNumber("pressure", number)) {
            error = prefix + "jolt.pressure must be a finite number";
            return false;
        }
        number = 0.0;
        if (!readOptionalNumber("friction", number) || number < 0.0) {
            error = prefix + "jolt.friction must be non-negative";
            return false;
        }
        number = 0.0;
        if (!readOptionalNumber("restitution", number) || number < 0.0 || number > 1.0) {
            error = prefix + "jolt.restitution must be in [0, 1]";
            return false;
        }
        number = 0.0;
        if (!readOptionalNumber("vertexRadius", number) || number < 0.0) {
            error = prefix + "jolt.vertexRadius must be non-negative";
            return false;
        }
        number = 0.0;
        if (!readOptionalNumber("gravityFactor", number)) {
            error = prefix + "jolt.gravityFactor must be a finite number";
            return false;
        }
        if (const JsonValue* iterations = jolt->find("iterations"); iterations != nullptr) {
            std::uint32_t value = 0;
            if (!readClothU32(*iterations, value) || value == 0) {
                error = prefix + "jolt.iterations must be a positive uint32";
                return false;
            }
        }
        if (const JsonValue* doubleSided = jolt->find("doubleSided");
            doubleSided != nullptr && doubleSided->type != JsonValue::Type::Boolean) {
            error = prefix + "jolt.doubleSided must be a boolean";
            return false;
        }
    }
    if (const JsonValue* collision = root.find("collision"); collision != nullptr) {
        if (collision->type != JsonValue::Type::Object) {
            error = prefix + "collision must be an object";
            return false;
        }
        for (const char* fieldName : {"layer", "mask"}) {
            if (const JsonValue* field = collision->find(fieldName); field != nullptr) {
                std::uint32_t value = 0;
                if (!readClothU32(*field, value)) {
                    error = prefix + "collision." + fieldName + " must be a valid uint32";
                    return false;
                }
            }
        }
    }
    if (const JsonValue* selfCollision = root.find("selfCollision");
        selfCollision != nullptr && selfCollision->type != JsonValue::Type::Boolean) {
        error = prefix + "selfCollision must be a boolean";
        return false;
    }
    if (hasCatalog && !catalogGuids.contains(sourceGuid)) {
        error = prefix + "sourceMesh is missing from asset_catalog.json";
        return false;
    }
    return true;
}

bool validateClothAssets(const fs::path& assets, std::string& error) {
    std::unordered_set<std::string> catalogGuids;
    bool hasCatalog = false;
    if (!collectAssetCatalogGuids(assets, catalogGuids, hasCatalog, error)) {
        return false;
    }
    std::vector<fs::path> paths;
    std::error_code fsError;
    fs::recursive_directory_iterator iterator(assets, fsError);
    const fs::recursive_directory_iterator end;
    if (fsError) {
        error = "failed to scan assets: " + fsError.message();
        return false;
    }
    for (; iterator != end; iterator.increment(fsError)) {
        if (fsError) {
            error = "failed to scan assets: " + fsError.message();
            return false;
        }
        if (iterator->is_regular_file() && lowerExtension(iterator->path()) == ".hbncloth") {
            paths.push_back(iterator->path());
        }
    }
    std::sort(paths.begin(), paths.end());
    for (const fs::path& path : paths) {
        if (!validateClothAsset(path, catalogGuids, hasCatalog, error)) {
            return false;
        }
    }
    std::fprintf(stdout, "assets: %zu cloth assets validated\n", paths.size());
    if (!hasCatalog && !paths.empty()) {
        std::fprintf(stdout,
                     "assets: asset_catalog.json not found; cloth sourceMesh existence is not "
                     "checked\n");
    }
    return true;
}

bool validateFractureNumberArray(const JsonValue& value, const std::size_t stride,
                                 const std::size_t maxCount, const char* name,
                                 std::size_t* count, std::string& error,
                                 const std::string& prefix) {
    if (value.type != JsonValue::Type::Array || value.items.empty() ||
        value.items.size() % stride != 0 || value.items.size() / stride > maxCount) {
        error = prefix + name + " must be a non-empty numeric array";
        return false;
    }
    for (const JsonValue& item : value.items) {
        double number = 0.0;
        if (!readClothFloat(item, number)) {
            error = prefix + name + " must contain finite numbers";
            return false;
        }
    }
    if (count != nullptr) {
        *count = value.items.size() / stride;
    }
    return true;
}

bool validateFractureChunk(const JsonValue& value,
                           const std::unordered_set<std::string>& catalogGuids,
                           const bool hasCatalog, std::string& error,
                           const std::string& prefix) {
    if (value.type != JsonValue::Type::Object) {
        error = prefix + "chunk must be an object";
        return false;
    }
    std::string meshGuid;
    if (const JsonValue* mesh = value.find("mesh"); mesh != nullptr) {
        if (mesh->type != JsonValue::Type::String || !normalizeGuid(mesh->text, meshGuid)) {
            error = prefix + "chunk.mesh must be a non-zero GUID";
            return false;
        }
        if (hasCatalog && !catalogGuids.contains(meshGuid)) {
            error = prefix + "chunk.mesh is missing from asset_catalog.json";
            return false;
        }
    }
    std::string materialGuid;
    if (const JsonValue* material = value.find("material"); material != nullptr) {
        if (material->type != JsonValue::Type::String ||
            !normalizeGuid(material->text, materialGuid)) {
            error = prefix + "chunk.material must be a non-zero GUID";
            return false;
        }
        if (hasCatalog && !catalogGuids.contains(materialGuid)) {
            error = prefix + "chunk.material is missing from asset_catalog.json";
            return false;
        }
    }
    if (const JsonValue* mass = value.find("mass"); mass != nullptr) {
        double valueNumber = 0.0;
        if (!readClothFloat(*mass, valueNumber) || valueNumber <= 0.0) {
            error = prefix + "chunk.mass must be positive";
            return false;
        }
    }
    if (const JsonValue* transform = value.find("localTransform"); transform != nullptr) {
        std::size_t ignored = 0;
        if (transform->type != JsonValue::Type::Array || transform->items.size() != 16 ||
            !validateFractureNumberArray(*transform, 1, 16, "chunk.localTransform", &ignored,
                                         error, prefix)) {
            error = prefix + "chunk.localTransform must contain 16 finite floats";
            return false;
        }
    }
    if (const JsonValue* hull = value.find("convexHull"); hull != nullptr) {
        std::size_t hullCount = 0;
        if (!validateFractureNumberArray(*hull, 3, 4096, "chunk.convexHull", &hullCount, error,
                                         prefix) || hullCount < 4) {
            error = prefix + "chunk.convexHull must contain at least four points";
            return false;
        }
    }

    std::size_t vertexCount = 0;
    const JsonValue* positions = value.find("positions");
    const JsonValue* indices = value.find("indices");
    const JsonValue* normals = value.find("normals");
    const JsonValue* uvs = value.find("uvs");
    if (positions != nullptr) {
        if (!validateFractureNumberArray(*positions, 3, kMaxFractureVertices, "chunk.positions",
                                         &vertexCount, error, prefix)) {
            return false;
        }
        if (indices == nullptr || indices->type != JsonValue::Type::Array ||
            indices->items.empty() || indices->items.size() % 3 != 0 ||
            indices->items.size() > kMaxFractureIndices) {
            error = prefix + "chunk.indices must contain complete triangles";
            return false;
        }
        for (const JsonValue& index : indices->items) {
            std::uint32_t parsed = 0;
            if (!readClothU32(index, parsed) || parsed >= vertexCount) {
                error = prefix + "chunk.indices contains an out-of-range index";
                return false;
            }
        }
        if (normals != nullptr) {
            std::size_t normalCount = 0;
            if (!validateFractureNumberArray(*normals, 3, kMaxFractureVertices, "chunk.normals",
                                             &normalCount, error, prefix) ||
                normalCount != vertexCount) {
                error = prefix + "chunk.normals must match positions";
                return false;
            }
        }
        if (uvs != nullptr) {
            std::size_t uvCount = 0;
            if (!validateFractureNumberArray(*uvs, 2, kMaxFractureVertices, "chunk.uvs", &uvCount,
                                             error, prefix) || uvCount != vertexCount) {
                error = prefix + "chunk.uvs must match positions";
                return false;
            }
        }
    } else if (indices != nullptr || normals != nullptr || uvs != nullptr) {
        error = prefix + "chunk CPU geometry requires positions";
        return false;
    }
    if (meshGuid.empty() && positions == nullptr) {
        error = prefix + "chunk requires a mesh or CPU positions";
        return false;
    }
    return true;
}

bool validateFractureAsset(const fs::path& path,
                           const std::unordered_set<std::string>& catalogGuids,
                           const bool hasCatalog, std::string& error) {
    std::string text;
    std::string readError;
    if (!readText(path, text, readError)) {
        error = readError;
        return false;
    }
    const std::string prefix = "invalid fracture asset " + path.string() + ": ";
    if (text.size() > kMaxFractureBytes) {
        error = prefix + "file is too large";
        return false;
    }
    JsonValue root;
    std::string parseError;
    if (!JsonParser(text).parse(root, parseError)) {
        error = prefix + "JSON parse failed: " + parseError;
        return false;
    }
    if (root.type != JsonValue::Type::Object) {
        error = prefix + "root must be an object";
        return false;
    }
    const JsonValue* version = root.find("version");
    std::uint32_t versionValue = 0;
    if (version == nullptr || !readClothU32(*version, versionValue) || versionValue != 1) {
        error = prefix + "version must be 1";
        return false;
    }
    const JsonValue* sourceMesh = root.find("sourceMesh");
    std::string sourceGuid;
    if (sourceMesh == nullptr || sourceMesh->type != JsonValue::Type::String ||
        !normalizeGuid(sourceMesh->text, sourceGuid)) {
        error = prefix + "sourceMesh must be a non-zero GUID";
        return false;
    }
    if (hasCatalog && !catalogGuids.contains(sourceGuid)) {
        error = prefix + "sourceMesh is missing from asset_catalog.json";
        return false;
    }
    const JsonValue* sourceHash = root.find("sourceHash");
    if (sourceHash == nullptr || sourceHash->type != JsonValue::Type::String ||
        sourceHash->text.empty() || sourceHash->text.size() > kMaxFractureHashBytes) {
        error = prefix + "sourceHash must be a non-empty string";
        return false;
    }
    if (const JsonValue* intactMesh = root.find("intactMesh"); intactMesh != nullptr) {
        std::string intactGuid;
        if (intactMesh->type != JsonValue::Type::String ||
            !normalizeGuid(intactMesh->text, intactGuid)) {
            error = prefix + "intactMesh must be a non-zero GUID";
            return false;
        }
        if (hasCatalog && !catalogGuids.contains(intactGuid)) {
            error = prefix + "intactMesh is missing from asset_catalog.json";
            return false;
        }
    }
    for (const char* fieldName : {"health", "impactThreshold", "debrisLifetime"}) {
        if (const JsonValue* field = root.find(fieldName); field != nullptr) {
            double number = 0.0;
            if (!readClothFloat(*field, number) || number < 0.0) {
                error = prefix + fieldName + " must be non-negative";
                return false;
            }
        }
    }
    if (const JsonValue* maxChunks = root.find("maxChunks"); maxChunks != nullptr) {
        std::uint32_t value = 0;
        if (!readClothU32(*maxChunks, value) || value == 0 || value > kMaxFractureChunks) {
            error = prefix + "maxChunks is outside the supported range";
            return false;
        }
    }
    const JsonValue* chunks = root.find("chunks");
    if (chunks == nullptr || chunks->type != JsonValue::Type::Array || chunks->items.empty() ||
        chunks->items.size() > kMaxFractureChunks) {
        error = prefix + "chunks must be a non-empty array within the hard limit";
        return false;
    }
    for (const JsonValue& chunk : chunks->items) {
        if (!validateFractureChunk(chunk, catalogGuids, hasCatalog, error, prefix)) {
            return false;
        }
    }
    return true;
}

bool validateFractureAssets(const fs::path& assets, std::string& error) {
    std::unordered_set<std::string> catalogGuids;
    bool hasCatalog = false;
    if (!collectAssetCatalogGuids(assets, catalogGuids, hasCatalog, error)) {
        return false;
    }
    std::vector<fs::path> paths;
    std::error_code fsError;
    fs::recursive_directory_iterator iterator(assets, fsError);
    const fs::recursive_directory_iterator end;
    if (fsError) {
        error = "failed to scan assets: " + fsError.message();
        return false;
    }
    for (; iterator != end; iterator.increment(fsError)) {
        if (fsError) {
            error = "failed to scan assets: " + fsError.message();
            return false;
        }
        if (iterator->is_regular_file() && lowerExtension(iterator->path()) == ".hbnfracture") {
            paths.push_back(iterator->path());
        }
    }
    std::sort(paths.begin(), paths.end());
    for (const fs::path& path : paths) {
        if (!validateFractureAsset(path, catalogGuids, hasCatalog, error)) {
            return false;
        }
    }
    std::fprintf(stdout, "assets: %zu fracture assets validated\n", paths.size());
    if (!hasCatalog && !paths.empty()) {
        std::fprintf(stdout,
                     "assets: asset_catalog.json not found; fracture sourceMesh existence is not "
                     "checked\n");
    }
    return true;
}
bool readStringField(const JsonValue& object, std::string_view key, bool required,
                     std::string& value, std::string& error) {
    const JsonValue* field = object.find(key);
    if (field == nullptr) {
        if (required) {
            error = "missing JSON field: " + std::string(key);
            return false;
        }
        return true;
    }
    if (field->type != JsonValue::Type::String) {
        error = "JSON field is not a string: " + std::string(key);
        return false;
    }
    value = field->text;
    return true;
}

struct PublishedPack {
    std::string tag;
    std::string name;
    std::string version;
    std::string baseUrl;
    std::uintmax_t size = 0;
    fs::path source;
};

struct LanguageManifestInput {
    std::string defaultLocale;
    std::unordered_map<std::string, std::string> baseUrls;
    bool loaded = false;
};

bool readLanguagesManifest(const fs::path& path, LanguageManifestInput& input, std::string& error) {
    JsonValue root;
    if (!readJson(path, root, error)) {
        return false;
    }
    if (root.type != JsonValue::Type::Object) {
        error = "languages.json root must be an object";
        return false;
    }
    const JsonValue* schema = root.find("schema");
    if (schema != nullptr && (schema->type != JsonValue::Type::Number || schema->number != 1.0)) {
        error = "languages.json schema must be 1";
        return false;
    }
    if (!readStringField(root, "default", true, input.defaultLocale, error)) {
        return false;
    }
    if (!validLocaleTag(input.defaultLocale)) {
        error = "languages.json default locale is invalid";
        return false;
    }
    const JsonValue* packs = root.find("packs");
    if (packs == nullptr || packs->type != JsonValue::Type::Array) {
        error = "languages.json packs must be an array";
        return false;
    }
    for (const JsonValue& item : packs->items) {
        if (item.type != JsonValue::Type::Object) {
            error = "languages.json pack entries must be objects";
            return false;
        }
        std::string tag;
        std::string baseUrl;
        if (!readStringField(item, "tag", true, tag, error) ||
            !readStringField(item, "baseUrl", false, baseUrl, error)) {
            return false;
        }
        if (!validLocaleTag(tag)) {
            error = "languages.json pack locale is invalid: " + tag;
            return false;
        }
        if (!input.baseUrls.emplace(tag, baseUrl).second) {
            error = "languages.json has duplicate pack locale: " + tag;
            return false;
        }
    }
    input.loaded = true;
    return true;
}

bool readLanguagePack(const fs::path& directory, PublishedPack& pack, std::string& error) {
    const std::string tag = directory.filename().string();
    if (!validLocaleTag(tag)) {
        error = "invalid language pack directory: " + tag;
        return false;
    }
    JsonValue locale;
    if (!readJson(directory / "locale.json", locale, error)) {
        return false;
    }
    if (locale.type != JsonValue::Type::Object) {
        error = "locale.json root must be an object";
        return false;
    }
    const JsonValue* schema = locale.find("schema");
    if (schema != nullptr && (schema->type != JsonValue::Type::Number || schema->number != 1.0)) {
        error = "locale.json schema must be 1: " + tag;
        return false;
    }
    std::string localeTag;
    std::string name;
    std::string version;
    std::string package;
    std::string root = "assets";
    if (!readStringField(locale, "tag", true, localeTag, error) ||
        !readStringField(locale, "name", true, name, error) ||
        !readStringField(locale, "version", false, version, error) ||
        !readStringField(locale, "package", true, package, error) ||
        !readStringField(locale, "root", false, root, error)) {
        return false;
    }
    if (!validLocaleTag(localeTag) || localeTag != tag) {
        error = "locale.json tag does not match its directory: " + tag;
        return false;
    }
    if (name.empty() || package.empty()) {
        error = "locale.json name/package must not be empty: " + tag;
        return false;
    }
    if (!safeRelativePath(root)) {
        error = "locale.json root is invalid: " + tag;
        return false;
    }

    JsonValue table;
    if (!readJson(directory / "l10n.json", table, error)) {
        return false;
    }
    if (table.type != JsonValue::Type::Object) {
        error = "l10n.json root must be an object: " + tag;
        return false;
    }

    JsonValue files;
    if (!readJson(directory / "files.json", files, error)) {
        return false;
    }
    if (files.type != JsonValue::Type::Object) {
        error = "files.json root must be an object: " + tag;
        return false;
    }
    const JsonValue* list = files.find("files");
    if (list == nullptr || list->type != JsonValue::Type::Array || list->items.empty()) {
        error = "files.json must contain a non-empty files array: " + tag;
        return false;
    }
    bool hasLocale = false;
    bool hasTable = false;
    bool hasManifest = false;
    std::vector<std::string> seenPaths;
    std::uintmax_t totalSize = 0;
    for (const JsonValue& item : list->items) {
        if (item.type != JsonValue::Type::Object) {
            error = "files.json entries must be objects: " + tag;
            return false;
        }
        std::string path;
        std::string sha256;
        if (!readStringField(item, "path", true, path, error) ||
            !readStringField(item, "sha256", true, sha256, error)) {
            return false;
        }
        if (!safeRelativePath(path)) {
            error = "files.json contains an unsafe path: " + path;
            return false;
        }
        if (!isSha256(sha256)) {
            error = "files.json entry has an invalid sha256: " + path;
            return false;
        }
        if (std::find(seenPaths.begin(), seenPaths.end(), path) != seenPaths.end()) {
            error = "files.json contains a duplicate path: " + path;
            return false;
        }
        seenPaths.push_back(path);
        const JsonValue* size = item.find("size");
        if (size == nullptr || size->type != JsonValue::Type::Number || size->number < 0.0 ||
            std::floor(size->number) != size->number ||
            size->number > static_cast<double>(std::numeric_limits<std::uintmax_t>::max())) {
            error = "files.json entry has an invalid size: " + path;
            return false;
        }
        const auto expectedSize = static_cast<std::uintmax_t>(size->number);
        if (expectedSize > std::numeric_limits<std::uintmax_t>::max() - totalSize) {
            error = "files.json total size is too large: " + tag;
            return false;
        }
        totalSize += expectedSize;
        const fs::path file = directory / fs::path(path);
        std::error_code fileError;
        if (!fs::is_regular_file(file, fileError)) {
            error = "files.json references a missing file: " + path;
            return false;
        }
        const std::uintmax_t actualSize = fs::file_size(file, fileError);
        if (fileError || actualSize != expectedSize) {
            error = "files.json size does not match: " + path;
            return false;
        }
        hasLocale = hasLocale || path == "locale.json";
        hasTable = hasTable || path == "l10n.json";
        hasManifest = hasManifest || path == "assets/manifest.bytes";
    }
    if (!hasLocale || !hasTable || !hasManifest) {
        error = "language pack is missing locale.json, l10n.json, or assets/manifest.bytes: " + tag;
        return false;
    }
    pack.tag = tag;
    pack.name = name;
    pack.version = version;
    pack.size = totalSize;
    pack.source = directory;
    return true;
}

std::string expandBaseUrl(std::string_view pattern, std::string_view locale) {
    constexpr std::string_view token = "{locale}";
    std::string output;
    std::size_t offset = 0;
    while (offset < pattern.size()) {
        const std::size_t next = pattern.find(token, offset);
        if (next == std::string_view::npos) {
            output.append(pattern.substr(offset));
            break;
        }
        output.append(pattern.substr(offset, next - offset));
        output.append(locale);
        offset = next + token.size();
    }
    return output;
}

bool scanLanguagePacks(const fs::path& languagesRoot, const LanguageManifestInput& manifest,
                       std::string_view baseUrlTemplate, std::vector<PublishedPack>& packs,
                       std::string& error) {
    std::error_code fsError;
    fs::directory_iterator iterator(languagesRoot, fsError);
    const fs::directory_iterator end;
    if (fsError) {
        error = "cannot scan language directory: " + fsError.message();
        return false;
    }
    std::vector<std::string> tags;
    for (; iterator != end; iterator.increment(fsError)) {
        if (fsError) {
            error = "cannot scan language directory: " + fsError.message();
            return false;
        }
        std::error_code entryError;
        if (!iterator->is_directory(entryError)) {
            if (entryError) {
                error = "cannot inspect language entry: " + entryError.message();
                return false;
            }
            continue;
        }
        const std::string directoryName = iterator->path().filename().string();
        if (directoryName.empty() || directoryName.front() == '.') {
            continue;
        }
        PublishedPack pack;
        if (!readLanguagePack(iterator->path(), pack, error)) {
            return false;
        }
        if (std::find(tags.begin(), tags.end(), pack.tag) != tags.end()) {
            error = "duplicate language pack: " + pack.tag;
            return false;
        }
        tags.push_back(pack.tag);
        if (!baseUrlTemplate.empty()) {
            pack.baseUrl = expandBaseUrl(baseUrlTemplate, pack.tag);
        } else if (const auto found = manifest.baseUrls.find(pack.tag);
                   found != manifest.baseUrls.end()) {
            pack.baseUrl = expandBaseUrl(found->second, pack.tag);
        }
        packs.push_back(std::move(pack));
    }
    std::sort(
        packs.begin(), packs.end(),
        [](const PublishedPack& left, const PublishedPack& right) { return left.tag < right.tag; });
    return true;
}

bool writeLanguagesManifest(const fs::path& path, std::string_view defaultLocale,
                            const std::vector<PublishedPack>& packs, std::string& error) {
    std::ostringstream json;
    json << "{\n  \"schema\": 1,\n  \"default\": " << jsonString(std::string(defaultLocale))
         << ",\n  \"packs\": [";
    if (packs.empty()) {
        json << "]\n}\n";
        if (!writeText(path, json.str(), false)) {
            error = "failed to write languages.json";
            return false;
        }
        return true;
    }
    json << '\n';
    for (std::size_t index = 0; index < packs.size(); ++index) {
        json << "    {\n      \"tag\": " << jsonString(packs[index].tag)
             << ",\n      \"name\": " << jsonString(packs[index].name)
             << ",\n      \"version\": " << jsonString(packs[index].version)
             << ",\n      \"baseUrl\": " << jsonString(packs[index].baseUrl)
             << ",\n      \"size\": " << packs[index].size << "\n    }";
        if (index + 1U != packs.size()) {
            json << ',';
        }
        json << '\n';
    }
    json << "  ]\n}\n";
    if (!writeText(path, json.str(), false)) {
        error = "failed to write languages.json";
        return false;
    }
    return true;
}

bool stageBaseLocaleTable(const Options& options, const fs::path& destination, std::string& error) {
    if (options.baseL10n.empty()) {
        return true;
    }
    JsonValue table;
    if (!readJson(options.baseL10n, table, error)) {
        error = "invalid base localization table: " + error;
        return false;
    }
    if (table.type != JsonValue::Type::Object) {
        error = "base localization table must be a JSON object";
        return false;
    }
    for (const auto& [key, value] : table.members) {
        if (key.empty() || value.type != JsonValue::Type::String) {
            error = "base localization table must map non-empty keys to strings";
            return false;
        }
    }
    return copyFile(options.baseL10n, destination / "l10n.json", error);
}

bool stageLanguages(const Options& options, const std::vector<PublishedPack>& packs,
                    const fs::path& destination, std::string& error) {
    if (options.languages.empty()) {
        return true;
    }
    std::error_code fsError;
    fs::create_directories(destination, fsError);
    if (fsError) {
        error = "failed to create language staging directory: " + fsError.message();
        return false;
    }
    for (const PublishedPack& pack : packs) {
        if (!copyDirectory(pack.source, destination / pack.tag, error)) {
            return false;
        }
    }
    return true;
}

bool writeManifest(const Options& options, const std::vector<PublishedPack>& packs,
                   std::string_view defaultLocale, const fs::path& destination,
                   std::string& error) {
    std::ostringstream json;
    json << "{\n";
    json << "  \"schema\": 1,\n";
    json << "  \"package\": " << jsonString(options.package) << ",\n";
    json << "  \"version\": " << jsonString(options.version) << ",\n";
    json << "  \"runtime\": " << jsonString(options.game.filename().string()) << ",\n";
    json << "  \"assets\": \"assets\",\n";
    if (!options.scene.empty()) {
        json << "  \"scene\": " << jsonString("scenes/" + options.scene.filename().string())
             << ",\n";
    }
    json << "  \"locale\": {\n";
    json << "    \"default\": " << jsonString(std::string(defaultLocale)) << ",\n";
    json << "    \"available\": [";
    std::vector<std::string> available{std::string(defaultLocale)};
    for (const PublishedPack& pack : packs) {
        if (std::find(available.begin(), available.end(), pack.tag) == available.end()) {
            available.push_back(pack.tag);
        }
    }
    for (std::size_t index = 0; index < available.size(); ++index) {
        if (index != 0) {
            json << ", ";
        }
        json << jsonString(available[index]);
    }
    json << "],\n";
    json << "    \"remoteManifest\": " << jsonString(options.remoteManifest) << "\n";
    json << "  },\n";
    json << "  \"launch\": \"run.bat\"";
    if (!options.inputAsset.empty()) {
        json << ",\n  \"input\": " << jsonString("input/" + options.inputAsset.filename().string());
    }
    if (!options.worldPackagePath.empty()) {
        json << ",\n  \"world\": " << jsonString(options.worldPackagePath);
    }
    if (!options.scriptAssembly.empty()) {
        json << ",\n  \"scripts\": {\n";
        json << "    \"assembly\": "
             << jsonString("scripts/" + options.scriptAssembly.filename().string()) << ",\n";
        json << "    \"runtimeConfig\": "
             << jsonString("scripts/" + options.scriptRuntimeConfig.filename().string()) << ",\n";
        json << "    \"bootstrap\": "
             << jsonString("scripts/" + options.scriptBootstrap.filename().string()) << ",\n";
        json << "    \"class\": " << jsonString(options.scriptClass) << "\n";
        json << "  }";
    }
    json << "\n}\n";
    if (!writeText(destination / "package.json", json.str(), false)) {
        error = "failed to write package.json";
        return false;
    }
    return true;
}

bool writeLauncher(const Options& options, const fs::path& destination, std::string& error) {
    std::ostringstream script;
    script << "@echo off\n";
    script << "setlocal\n";
    script << '"' << "%~dp0" << batchEscape(options.game.filename().string()) << '"';
    if (fs::is_regular_file(destination / "assets" / "manifest.bytes")) {
        script << " \"--assets-root=%~dp0assets\"";
        script << " \"--package=" << batchEscape(options.package) << '"';
    }
    script << " \"--default-locale=" << batchEscape(options.defaultLocale) << '"';
    std::error_code launcherError;
    const bool hasLanguages = fs::is_directory(destination / "languages", launcherError);
    const bool hasBaseTable = fs::is_regular_file(destination / "l10n.json", launcherError);
    if (hasLanguages) {
        script << " \"--languages-root=%~dp0languages\"";
    }
    if (hasLanguages || hasBaseTable) {
        script << " \"--language-settings=%~dp0language-settings.ini\"";
    }
    if (!options.inputAsset.empty()) {
        script << " \"--input-asset=%~dp0input\\"
               << batchEscape(options.inputAsset.filename().string()) << '"';
    }
    if (!options.scene.empty()) {
        script << " \"--scene=%~dp0scenes\\" << batchEscape(options.scene.filename().string())
               << '"';
    }
    if (!options.scriptAssembly.empty()) {
        script << " \"--script-assembly=%~dp0scripts\\"
               << batchEscape(options.scriptAssembly.filename().string()) << '"';
        script << " \"--script-runtime-config=%~dp0scripts\\"
               << batchEscape(options.scriptRuntimeConfig.filename().string()) << '"';
        script << " \"--script-bootstrap=%~dp0scripts\\"
               << batchEscape(options.scriptBootstrap.filename().string()) << '"';
        if (!options.scriptClass.empty()) {
            script << " \"--script-class=" << batchEscape(options.scriptClass) << '"';
        }
    }
    if (!options.worldPackagePath.empty()) {
        script << " \"--world-file=%~dp0"
               << batchEscape(fs::path(options.worldPackagePath).make_preferred().string()) << '"';
    }
    script << " %*\n";
    script << "exit /b %ERRORLEVEL%\n";
    if (!writeText(destination / "run.bat", script.str(), true)) {
        error = "failed to write run.bat";
        return false;
    }
    return true;
}

bool collectFiles(const fs::path& root, std::vector<std::string>& files, std::string& error) {
    files.clear();
    std::error_code fsError;
    if (!fs::is_directory(root, fsError)) {
        if (!fsError) {
            return true;
        }
        error = "failed to inspect package output: " + fsError.message();
        return false;
    }
    fs::recursive_directory_iterator iterator(root, fs::directory_options::skip_permission_denied,
                                              fsError);
    const fs::recursive_directory_iterator end;
    if (fsError) {
        error = "failed to read package output: " + fsError.message();
        return false;
    }
    for (; iterator != end; iterator.increment(fsError)) {
        if (fsError) {
            error = "failed to enumerate package output: " + fsError.message();
            return false;
        }
        if (!iterator->is_regular_file(fsError)) {
            if (fsError) {
                error = "failed to inspect package output: " + fsError.message();
                return false;
            }
            continue;
        }
        files.push_back(iterator->path().lexically_relative(root).generic_string());
    }
    std::sort(files.begin(), files.end());
    return true;
}

bool writeReport(const Options& options, const fs::path& output, bool success,
                 const std::string& message, std::string& error) {
    if (options.reportJson.empty()) {
        return true;
    }
    std::vector<std::string> files;
    if (success && !collectFiles(output, files, error)) {
        return false;
    }
    const fs::path report = absolutePath(options.reportJson);
    std::error_code fsError;
    if (!report.parent_path().empty()) {
        fs::create_directories(report.parent_path(), fsError);
        if (fsError) {
            error = "failed to create report directory: " + fsError.message();
            return false;
        }
    }
    std::ostringstream json;
    json << "{\n";
    json << "  \"schema\": 1,\n";
    json << "  \"package\": " << jsonString(options.package) << ",\n";
    json << "  \"version\": " << jsonString(options.version) << ",\n";
    json << "  \"output\": " << jsonString(absolutePath(output).generic_string()) << ",\n";
    json << "  \"game\": " << jsonString(options.game.filename().string()) << ",\n";
    json << "  \"scene\": "
         << jsonString(options.scene.empty() ? std::string()
                                             : "scenes/" + options.scene.filename().string())
         << ",\n";
    json << "  \"input\": "
         << jsonString(options.inputAsset.empty()
                           ? std::string()
                           : "input/" + options.inputAsset.filename().string())
         << ",\n";
    json << "  \"world\": " << jsonString(options.worldPackagePath) << ",\n";
    if (!options.scriptAssembly.empty()) {
        json << "  \"scripts\": {\n";
        json << "    \"assembly\": "
             << jsonString("scripts/" + options.scriptAssembly.filename().string()) << ",\n";
        json << "    \"runtimeConfig\": "
             << jsonString("scripts/" + options.scriptRuntimeConfig.filename().string()) << ",\n";
        json << "    \"bootstrap\": "
             << jsonString("scripts/" + options.scriptBootstrap.filename().string()) << ",\n";
        json << "    \"class\": " << jsonString(options.scriptClass) << "\n";
        json << "  },\n";
    }
    json << "  \"files\": [";
    for (std::size_t index = 0; index < files.size(); ++index) {
        if (index != 0) {
            json << ", ";
        }
        json << jsonString(files[index]);
    }
    json << "],\n";
    json << "  \"exitCode\": " << (success ? 0 : 1) << ",\n";
    json << "  \"error\": " << jsonString(message) << "\n";
    json << "}\n";
    if (!writeText(report, json.str(), false)) {
        error = "failed to write packaging report: " + report.string();
        return false;
    }
    return true;
}

bool stageWorld(const Options& options, const fs::path& assets, const fs::path& stage,
                Options& resolved, std::string& error) {
    if (options.world.empty()) {
        return true;
    }
#if defined(HBN_PACKAGER_HAS_STREAMING)
    hbn::streaming::WorldPackageInfo worldInfo;
    if (!hbn::streaming::validateWorldPackage(options.world, &worldInfo, &error)) {
        return false;
    }

    const fs::path worldRoot = absolutePath(worldInfo.root);
    const fs::path manifest = absolutePath(worldInfo.manifest);
    const bool worldIsAssets = lowerText(worldRoot.wstring()) == lowerText(assets.wstring());
    if (!worldIsAssets && pathWithin(assets, worldRoot)) {
        error = "world input must not contain the asset directory";
        return false;
    }

    fs::path manifestRelative;
    if (pathWithin(worldRoot, assets)) {
        manifestRelative = manifest.lexically_relative(assets);
        resolved.worldPackagePath = "assets/" + manifestRelative.generic_string();
    } else {
        if (!copyDirectory(worldRoot, stage / "assets" / "world", error)) {
            return false;
        }
        manifestRelative = manifest.lexically_relative(worldRoot);
        resolved.worldPackagePath = "assets/world/" + manifestRelative.generic_string();
    }
    resolved.world = worldRoot;
    return true;
#else
    (void)assets;
    (void)stage;
    (void)resolved;
    error = "--world requires HBN_ENABLE_STREAMING";
    return false;
#endif
}
bool stageInputAsset(const Options& options, const fs::path& stage, std::string& error) {
    if (options.inputAsset.empty()) {
        return true;
    }
    const fs::path destination = stage / "input" / options.inputAsset.filename();
    std::error_code fsError;
    fs::create_directories(destination.parent_path(), fsError);
    if (fsError) {
        error = "failed to create input asset directory: " + fsError.message();
        return false;
    }
    return copyFile(options.inputAsset, destination, error);
}

bool stageScene(const Options& options, const fs::path& stage, std::string& error) {
    if (options.scene.empty()) {
        return true;
    }
    const fs::path destination = stage / "scenes" / options.scene.filename();
    std::error_code fsError;
    fs::create_directories(destination.parent_path(), fsError);
    if (fsError) {
        error = "failed to create scene directory: " + fsError.message();
        return false;
    }
    return copyFile(options.scene, destination, error);
}

bool validate(const Options& options, const fs::path& runtimeDirectory, const fs::path& output,
              std::string& error) {
    if (options.game.empty() || options.assets.empty() || options.output.empty() ||
        options.package.empty()) {
        error = "--game, --assets, --output, and --package are required";
        return false;
    }
    if (!validPackageName(options.package)) {
        error = "--package may only contain letters, digits, '.', '-', and '_'";
        return false;
    }
    if (!validScriptClass(options.scriptClass)) {
        error = "--script-class contains unsupported characters";
        return false;
    }
    if (!validLocaleTag(options.defaultLocale)) {
        error = "--default-locale is invalid";
        return false;
    }
    std::error_code fsError;
    if (!fs::is_regular_file(options.game, fsError)) {
        error = "game executable does not exist: " + options.game.string();
        return false;
    }
    if (!fs::is_directory(runtimeDirectory, fsError)) {
        error = "runtime directory does not exist: " + runtimeDirectory.string();
        return false;
    }
    if (!fs::is_directory(options.assets, fsError)) {
        error = "asset directory does not exist: " + options.assets.string();
        return false;
    }
    if (!options.scene.empty() && !fs::is_regular_file(options.scene, fsError)) {
        error = "scene file does not exist: " + options.scene.string();
        return false;
    }
    if (!options.inputAsset.empty() && !fs::is_regular_file(options.inputAsset, fsError)) {
        error = "input asset does not exist: " + options.inputAsset.string();
        return false;
    }
    if (!options.baseL10n.empty() && !fs::is_regular_file(options.baseL10n, fsError)) {
        error = "base localization table does not exist: " + options.baseL10n.string();
        return false;
    }
    if (!validateAiAssets(options.assets, error)) {
        return false;
    }
    if (!validateClothAssets(options.assets, error)) {
        return false;
    }
    if (!validateFractureAssets(options.assets, error)) {
        return false;
    }
    if (!options.languages.empty()) {
        if (!fs::is_directory(options.languages, fsError)) {
            error = "language directory does not exist: " + options.languages.string();
            return false;
        }
        if (pathWithin(output, options.languages) || pathWithin(options.languages, output)) {
            error = "output and language directory must not contain each other";
            return false;
        }
        if (pathWithin(options.languages, options.assets) ||
            pathWithin(options.assets, options.languages)) {
            error = "language and asset directories must not contain each other";
            return false;
        }
    }
    if (!options.languagesManifest.empty()) {
        if (options.languages.empty()) {
            error = "--languages-json requires --languages";
            return false;
        }
        if (!fs::is_regular_file(options.languagesManifest, fsError)) {
            error = "languages manifest does not exist: " + options.languagesManifest.string();
            return false;
        }
        if (pathWithin(options.languagesManifest, output)) {
            error = "output must not contain the languages manifest";
            return false;
        }
    }
    const int scriptInputs = static_cast<int>(!options.scriptAssembly.empty()) +
                             static_cast<int>(!options.scriptRuntimeConfig.empty()) +
                             static_cast<int>(!options.scriptBootstrap.empty());
    if (scriptInputs != 0 && scriptInputs != 3) {
        error = "--script-assembly, --script-runtime-config, and --script-bootstrap are required "
                "together";
        return false;
    }
    if (!options.scriptClass.empty() && scriptInputs == 0) {
        error = "--script-class requires the three script assembly inputs";
        return false;
    }
    for (const fs::path& script :
         {options.scriptAssembly, options.scriptRuntimeConfig, options.scriptBootstrap}) {
        if (!script.empty() && !fs::is_regular_file(script, fsError)) {
            error = "script input does not exist: " + script.string();
            return false;
        }
    }
    if (!options.world.empty()) {
#if !defined(HBN_PACKAGER_HAS_STREAMING)
        error = "--world requires HBN_ENABLE_STREAMING";
        return false;
#else
        if (!fs::exists(options.world, fsError)) {
            error = "world input does not exist: " + options.world.string();
            return false;
        }
#endif
    }
    const fs::path current = absolutePath(fs::current_path());
    if (output == output.root_path() ||
        lowerText(output.wstring()) == lowerText(current.wstring())) {
        error = "refusing to package into the filesystem root or current directory";
        return false;
    }
    if (pathWithin(output, options.assets) || pathWithin(options.assets, output)) {
        error = "output and asset directory must not contain each other";
        return false;
    }
    if (pathWithin(runtimeDirectory, output) || pathWithin(options.game, output)) {
        error = "output must not contain the runtime directory";
        return false;
    }
    for (const fs::path& script :
         {options.scriptAssembly, options.scriptRuntimeConfig, options.scriptBootstrap}) {
        if (!script.empty() && pathWithin(script, output)) {
            error = "output must not contain script inputs";
            return false;
        }
    }
    if (!options.world.empty() && pathWithin(options.world, output)) {
        error = "output must not contain the world input";
        return false;
    }
    if (!options.scene.empty() && pathWithin(options.scene, output)) {
        error = "output must not contain the scene input";
        return false;
    }
    if (!options.inputAsset.empty() && pathWithin(options.inputAsset, output)) {
        error = "output must not contain the input asset";
        return false;
    }
    if (fs::exists(output, fsError)) {
        if (!fs::is_directory(output, fsError)) {
            error = "output exists and is not a directory: " + output.string();
            return false;
        }
        if (!fs::is_empty(output, fsError) && !options.force) {
            error = "output directory is not empty; use --force to replace it";
            return false;
        }
    }
    if (fsError) {
        error = "failed to inspect output: " + fsError.message();
        return false;
    }
    return true;
}

bool pack(const Options& options, std::string& error) {
    const fs::path output = absolutePath(options.output);
    const fs::path assets = absolutePath(options.assets);
    const fs::path game = absolutePath(options.game);
    const fs::path runtimeDirectory = options.runtimeDirectory.empty()
                                          ? game.parent_path()
                                          : absolutePath(options.runtimeDirectory);
    Options resolved = options;
    resolved.game = game;
    resolved.assets = assets;
    resolved.output = output;
    resolved.runtimeDirectory = runtimeDirectory;
    if (!options.scriptAssembly.empty()) {
        resolved.scriptAssembly = absolutePath(options.scriptAssembly);
        resolved.scriptRuntimeConfig = absolutePath(options.scriptRuntimeConfig);
        resolved.scriptBootstrap = absolutePath(options.scriptBootstrap);
    }
    if (!options.scene.empty()) {
        resolved.scene = absolutePath(options.scene);
    }
    if (!options.reportJson.empty()) {
        resolved.reportJson = absolutePath(options.reportJson);
    }
    if (!options.languages.empty()) {
        resolved.languages = absolutePath(options.languages);
    }
    if (!options.languagesManifest.empty()) {
        resolved.languagesManifest = absolutePath(options.languagesManifest);
    }
    if (!options.baseL10n.empty()) {
        resolved.baseL10n = absolutePath(options.baseL10n);
    }
    if (!validate(resolved, runtimeDirectory, output, error)) {
        return false;
    }

    LanguageManifestInput languageManifest;
    std::vector<PublishedPack> languagePacks;
    std::string defaultLocale = resolved.defaultLocale;
    if (!resolved.languages.empty()) {
        fs::path manifestPath = resolved.languagesManifest;
        if (manifestPath.empty()) {
            const fs::path sibling = resolved.languages.parent_path() / "languages.json";
            const fs::path inside = resolved.languages / "languages.json";
            std::error_code manifestError;
            if (fs::is_regular_file(sibling, manifestError)) {
                manifestPath = sibling;
            } else if (fs::is_regular_file(inside, manifestError)) {
                manifestPath = inside;
            }
        }
        if (!manifestPath.empty()) {
            if (!readLanguagesManifest(manifestPath, languageManifest, error)) {
                return false;
            }
            if (!resolved.defaultLocaleExplicit && !languageManifest.defaultLocale.empty()) {
                defaultLocale = languageManifest.defaultLocale;
            }
        }
        if (!scanLanguagePacks(resolved.languages, languageManifest, resolved.languageBaseUrl,
                               languagePacks, error)) {
            return false;
        }
    }
    if (!validLocaleTag(defaultLocale)) {
        error = "default locale is invalid: " + defaultLocale;
        return false;
    }

    const fs::path stage = output.parent_path() / (output.filename().string() + ".packaging");
    std::error_code fsError;
    fs::create_directories(output.parent_path(), fsError);
    if (fsError) {
        error = "failed to create output parent: " + fsError.message();
        return false;
    }
    fs::remove_all(stage, fsError);
    if (fsError) {
        error = "failed to clear staging directory: " + fsError.message();
        return false;
    }
    fs::create_directories(stage, fsError);
    if (fsError || !copyRuntime(resolved, runtimeDirectory, stage, error) ||
        !copyDirectory(assets, stage / "assets", error) ||
        !stageBaseLocaleTable(resolved, stage, error) || !stageInputAsset(resolved, stage, error) ||
        !stageScene(resolved, stage, error) || !copyScripts(resolved, stage / "scripts", error) ||
        !stageWorld(resolved, assets, stage, resolved, error) ||
        !stageLanguages(resolved, languagePacks, stage / "languages", error) ||
        !writeLanguagesManifest(stage / "languages.json", defaultLocale, languagePacks, error) ||
        !writeManifest(resolved, languagePacks, defaultLocale, stage, error) ||
        !writeLauncher(resolved, stage, error)) {
        fs::remove_all(stage, fsError);
        if (error.empty()) {
            error = "failed to stage package: " + fsError.message();
        }
        return false;
    }
    if (fs::exists(output, fsError)) {
        fs::remove_all(output, fsError);
        if (fsError) {
            fs::remove_all(stage, fsError);
            error = "failed to replace output: " + fsError.message();
            return false;
        }
    }
    fs::rename(stage, output, fsError);
    if (fsError) {
        fs::remove_all(stage, fsError);
        error = "failed to finalize output: " + fsError.message();
        return false;
    }
    if (!writeReport(resolved, output, true, std::string(), error)) {
        return false;
    }
    std::printf("packaged %s -> %s\n", resolved.package.c_str(), output.string().c_str());
    return true;
}

} // namespace

int main(int argc, char** argv) {
    Options options;
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument(argv[index]);
        if (argument == "--help" || argument == "-h") {
            printUsage();
            return 0;
        }
        if (argument == "--force") {
            options.force = true;
        } else if (argument.starts_with("--game=")) {
            options.game = std::string(argument.substr(7));
        } else if (argument.starts_with("--runtime-dir=")) {
            options.runtimeDirectory = std::string(argument.substr(14));
        } else if (argument.starts_with("--assets=")) {
            options.assets = std::string(argument.substr(9));
        } else if (argument.starts_with("--output=")) {
            options.output = std::string(argument.substr(9));
        } else if (argument.starts_with("--package=")) {
            options.package = std::string(argument.substr(10));
        } else if (argument.starts_with("--package-version=")) {
            options.version = std::string(argument.substr(18));
        } else if (argument.starts_with("--script-assembly=")) {
            options.scriptAssembly = std::string(argument.substr(18));
        } else if (argument.starts_with("--script-runtime-config=")) {
            options.scriptRuntimeConfig = std::string(argument.substr(24));
        } else if (argument.starts_with("--script-bootstrap=")) {
            options.scriptBootstrap = std::string(argument.substr(19));
        } else if (argument.starts_with("--script-class=")) {
            options.scriptClass = std::string(argument.substr(15));
        } else if (argument.starts_with("--scene=")) {
            options.scene = std::string(argument.substr(8));
        } else if (argument.starts_with("--world=")) {
            options.world = std::string(argument.substr(8));
        } else if (argument.starts_with("--input-asset=")) {
            options.inputAsset = std::string(argument.substr(14));
        } else if (argument.starts_with("--report-json=")) {
            options.reportJson = std::string(argument.substr(14));
        } else if (argument.starts_with("--languages=")) {
            options.languages = std::string(argument.substr(12));
        } else if (argument.starts_with("--languages-json=")) {
            options.languagesManifest = std::string(argument.substr(17));
        } else if (argument.starts_with("--languages-manifest=")) {
            options.languagesManifest = std::string(argument.substr(21));
        } else if (argument.starts_with("--base-l10n=")) {
            options.baseL10n = std::string(argument.substr(12));
        } else if (argument.starts_with("--default-locale=")) {
            options.defaultLocale = std::string(argument.substr(17));
            options.defaultLocaleExplicit = true;
        } else if (argument.starts_with("--remote-manifest=")) {
            options.remoteManifest = std::string(argument.substr(18));
        } else if (argument.starts_with("--base-url=")) {
            options.languageBaseUrl = std::string(argument.substr(11));
        } else if (argument.starts_with("--language-base-url=")) {
            options.languageBaseUrl = std::string(argument.substr(20));
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[index]);
            return 2;
        }
    }
    std::string error;
    if (!pack(options, error)) {
        if (!options.reportJson.empty()) {
            std::string reportError;
            if (!writeReport(options, absolutePath(options.output), false, error, reportError)) {
                error += "; " + reportError;
            }
        }
        std::fprintf(stderr, "hbn_packager: %s\n", error.c_str());
        return 1;
    }
    return 0;
}
