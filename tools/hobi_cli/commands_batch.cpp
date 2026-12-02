#include "commands.hpp"

#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>

namespace hobi::cli {
namespace {

std::string trim(std::string_view text) {
    std::size_t begin = 0;
    while (begin < text.size() && std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
        ++begin;
    }
    std::size_t end = text.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

JsonValue batchError(const std::size_t line, std::string code, std::string message) {
    JsonValue result = makeObject();
    addMember(result, "line", makeNumber(static_cast<double>(line)));
    addMember(result, "code", makeString(std::move(code)));
    addMember(result, "message", makeString(std::move(message)));
    return result;
}

void addCreated(JsonValue& created, const std::size_t line, const std::string_view command,
                const std::string_view resultJson) {
    if (command != "entity.create" && command != "entity.duplicate") {
        return;
    }
    const auto parsed = parseJson(resultJson);
    if (!parsed) {
        return;
    }
    const JsonValue* result = parsed->Find("result");
    const JsonValue* id = result == nullptr ? parsed->Find("id") : result->Find("id");
    if (id == nullptr || !id->IsNumber()) {
        return;
    }
    JsonValue item = makeObject();
    addMember(item, "line", makeNumber(static_cast<double>(line)));
    addMember(item, "command", makeString(std::string(command)));
    addMember(item, "id", makeNumber(id->number_value));
    addElement(created, std::move(item));
}

} // namespace

Response runBatch(const Options& options) {
    std::string file = options.value("file");
    if (file.empty() && options.positionals.size() > 1U) {
        file = options.positionals[1];
    }
    if (file.empty()) {
        return failure("batch", "invalid_argument", "batch requires a JSONL file",
                       static_cast<int>(ExitCode::Usage));
    }

    const std::filesystem::path path(file);
    std::error_code code;
    if (!std::filesystem::exists(path, code)) {
        return failure("batch", "file_not_found", "batch file not found: " + path.string(),
                       static_cast<int>(ExitCode::NotFound));
    }
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return failure("batch", "io_error", "cannot read batch file: " + path.string(),
                       static_cast<int>(ExitCode::Runtime));
    }

    SceneSession session;
    Response error;
    if (!openScene(options, session, error)) {
        if (JsonValue* value = mutableMember(error.json, "command"); value != nullptr) {
            *value = makeString("batch");
        }
        return error;
    }

    hbn::editor::CommandContext context;
    context.world = &session.document.world();
    context.assets = session.assetsReady ? session.assets.get() : nullptr;
    context.settings = &session.document.settings();
    hbn::editor::EditorCommandService service;

    std::size_t lineNumber = 0;
    std::size_t applied = 0;
    std::size_t firstFailedLine = 0;
    JsonValue errors = makeArray();
    JsonValue created = makeArray();
    const bool continueOnError = options.flag("continue-on-error");

    std::string line;
    while (std::getline(stream, line)) {
        ++lineNumber;
        const std::string text = trim(line);
        if (text.empty()) {
            continue;
        }

        const auto parsed = parseJson(text);
        if (!parsed || !parsed->IsObject()) {
            addElement(errors,
                       batchError(lineNumber, "invalid_json", "batch line must be a JSON object"));
            if (firstFailedLine == 0U) {
                firstFailedLine = lineNumber;
            }
            if (!continueOnError) {
                break;
            }
            continue;
        }

        const JsonValue* commandValue = parsed->Find("cmd");
        if (commandValue == nullptr || !commandValue->IsString() ||
            commandValue->string_value.empty()) {
            addElement(errors, batchError(lineNumber, "invalid_argument",
                                          "batch line requires a non-empty cmd string"));
            if (firstFailedLine == 0U) {
                firstFailedLine = lineNumber;
            }
            if (!continueOnError) {
                break;
            }
            continue;
        }

        const std::string command = commandValue->string_value;
        JsonValue args = makeObject();
        if (const JsonValue* argsValue = parsed->Find("args"); argsValue != nullptr) {
            if (!argsValue->IsObject()) {
                addElement(errors, batchError(lineNumber, "invalid_argument",
                                              "batch args must be an object"));
                if (firstFailedLine == 0U) {
                    firstFailedLine = lineNumber;
                }
                if (!continueOnError) {
                    break;
                }
                continue;
            }
            args = *argsValue;
        }

        const hbn::editor::CommandResult result =
            service.execute(command, serialize(args), context);
        if (!result.ok) {
            std::string errorCode = "command_failed";
            std::string message = "command failed";
            const auto resultJson = parseJson(result.json);
            if (resultJson) {
                const JsonValue* errorValue = resultJson->Find("error");
                if (errorValue != nullptr) {
                    if (const JsonValue* codeValue = errorValue->Find("code");
                        codeValue != nullptr && codeValue->IsString()) {
                        errorCode = codeValue->string_value;
                    }
                    if (const JsonValue* messageValue = errorValue->Find("message");
                        messageValue != nullptr && messageValue->IsString()) {
                        message = messageValue->string_value;
                    }
                }
            }
            addElement(errors, batchError(lineNumber, std::move(errorCode), std::move(message)));
            if (firstFailedLine == 0U) {
                firstFailedLine = lineNumber;
            }
            if (!continueOnError) {
                break;
            }
            continue;
        }

        ++applied;
        addCreated(created, lineNumber, command, result.json);
    }

    const bool hasErrors = !errors.array_value.empty();
    const bool save = !options.dryRun() && !hasErrors && applied > 0U;
    const bool saveOnError = options.flag("save-on-error");
    const bool saveAfterErrors = !options.dryRun() && hasErrors && saveOnError && applied > 0U;
    if (save || saveAfterErrors) {
        if (!saveScene(session, error)) {
            return error;
        }
    }

    JsonValue result = makeObject();
    addMember(result, "applied", makeNumber(static_cast<double>(applied)));
    addMember(result, "failedLine", makeNumber(static_cast<double>(firstFailedLine)));
    addMember(result, "errors", std::move(errors));
    addMember(result, "created", std::move(created));
    addMember(result, "saved", makeBool(save || saveAfterErrors));
    addMember(result, "dryRun", makeBool(options.dryRun()));
    Response response =
        success("batch", std::move(result), "applied " + std::to_string(applied) + " command(s)");
    if (hasErrors) {
        markFailure(response, "batch_failed",
                    "batch failed at line " + std::to_string(firstFailedLine),
                    static_cast<int>(ExitCode::Invalid));
    }
    return response;
}

} // namespace hobi::cli
