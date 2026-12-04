#include <hbn/editor/editor_console_batch.hpp>

#include <hbn/diagnostics/console.hpp>

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)
#include <parcel/assets/json.hpp>
#endif

#include <cctype>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

namespace hbn::editor {
namespace {

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)

std::string_view trim(const std::string_view text) noexcept {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
        ++begin;
    }
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return text.substr(begin, end - begin);
}

using JsonValue = parcel::assets::JsonValue;

bool writesWorld(const hbn::diagnostics::ConsoleService& console, const std::string_view command) {
    const std::vector<hbn::diagnostics::ConsoleCommandDesc> commands = console.commands();
    for (const hbn::diagnostics::ConsoleCommandDesc& desc : commands) {
        if (desc.name == command) {
            return desc.writes;
        }
    }
    return false;
}

void recordFailure(EditorConsoleBatchResult& result, EditorConsoleBatchLineResult line,
                   std::string error) {
    line.ok = false;
    line.error = std::move(error);
    if (result.failedLine == 0) {
        result.failedLine = line.line;
        result.error = line.error;
    }
    result.lines.push_back(std::move(line));
}

#endif

} // namespace

EditorConsoleBatchResult runEditorConsoleBatch(const std::string_view jsonl,
                                               hbn::diagnostics::ConsoleService& console,
                                               const EditorConsoleBatchOptions& options) {
    EditorConsoleBatchResult result;
#if !defined(HBN_EDITOR_HAS_PARCEL_JSON)
    (void)jsonl;
    (void)console;
    (void)options;
    result.ok = false;
    result.error = "Parcel JSON support is unavailable";
    return result;
#else
    std::istringstream stream{std::string(jsonl)};
    std::string rawLine;
    std::size_t lineNumber = 0;
    while (std::getline(stream, rawLine)) {
        ++lineNumber;
        const std::string_view text = trim(rawLine);
        if (text.empty()) {
            continue;
        }

        EditorConsoleBatchLineResult line;
        line.line = lineNumber;

        auto parsed = parcel::assets::ParseJson(text);
        if (!parsed) {
            recordFailure(result, std::move(line), "invalid JSON: " + parsed.GetError().ToString());
            if (!options.continueOnError) {
                break;
            }
            continue;
        }

        const JsonValue& value = parsed.Value();
        if (!value.IsObject()) {
            recordFailure(result, std::move(line), "batch line must be a JSON object");
            if (!options.continueOnError) {
                break;
            }
            continue;
        }

        const JsonValue* commandValue = value.Find("cmd");
        if (commandValue == nullptr || !commandValue->IsString() ||
            commandValue->string_value.empty()) {
            recordFailure(result, std::move(line), "batch line requires a non-empty cmd string");
            if (!options.continueOnError) {
                break;
            }
            continue;
        }

        line.command = commandValue->string_value;
        if (line.command.find_first_of(" \t\r\n") != std::string::npos) {
            recordFailure(result, std::move(line), "batch cmd must not contain whitespace");
            if (!options.continueOnError) {
                break;
            }
            continue;
        }

        line.argsJson = "{}";
        if (const JsonValue* argsValue = value.Find("args"); argsValue != nullptr) {
            if (!argsValue->IsObject()) {
                recordFailure(result, std::move(line), "batch args must be an object");
                if (!options.continueOnError) {
                    break;
                }
                continue;
            }
            line.argsJson = parcel::assets::SerializeJson(*argsValue);
        }

        const bool writes = writesWorld(console, line.command);
        if (options.dryRun && writes) {
            line.ok = true;
            line.skipped = true;
            line.text = "write command skipped";
            ++result.skipped;
            result.lines.push_back(std::move(line));
            continue;
        }

        const hbn::diagnostics::ConsoleResult executed =
            console.execute(line.command + " " + line.argsJson);
        line.ok = executed.ok;
        line.text = executed.text;
        line.error = executed.error;
        if (!executed.ok) {
            if (line.error.empty()) {
                line.error = "command failed";
            }
            std::string error = line.error;
            recordFailure(result, std::move(line), std::move(error));
            if (!options.continueOnError) {
                break;
            }
            continue;
        }

        ++result.applied;
        result.mutated = result.mutated || writes;
        result.lines.push_back(std::move(line));
    }

    result.ok = result.failedLine == 0;
    return result;
#endif
}

} // namespace hbn::editor
