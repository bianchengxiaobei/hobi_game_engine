#include "commands.hpp"

namespace hobi::cli {
namespace {

JsonValue arg(std::string type, const bool required) {
    JsonValue value = makeObject();
    addMember(value, "type", makeString(std::move(type)));
    addMember(value, "required", makeBool(required));
    return value;
}

JsonValue command(std::string name, const bool writes,
                  std::vector<std::pair<std::string, JsonValue>> arguments) {
    JsonValue value = makeObject();
    addMember(value, "name", makeString(std::move(name)));
    addMember(value, "writes", makeBool(writes));
    JsonValue args = makeObject();
    for (auto& [key, argument] : arguments) {
        addMember(args, std::move(key), std::move(argument));
    }
    addMember(value, "args", std::move(args));
    return value;
}

void appendCliCommands(JsonValue& commands) {
    addElement(commands, command("project.new", true,
                                 {{"name", arg("string", false)},
                                  {"dir", arg("string", false)},
                                  {"template", arg("string", false)}}));
    addElement(commands, command("project.info", false, {}));
    addElement(commands, command("project.validate", false, {}));
    addElement(commands, command("project.doctor", false, {}));
    addElement(commands,
               command("scene.new", true,
                       {{"path", arg("string", false)}, {"template", arg("string", false)}}));
    addElement(commands, command("scene.info", false, {}));
    addElement(commands, command("scene.describe", false,
                                 {{"depth", arg("integer", false)},
                                  {"filter", arg("string", false)},
                                  {"components", arg("string", false)},
                                  {"max-entities", arg("integer", false)}}));
    addElement(commands, command("scene.validate", false, {}));
    addElement(commands, command("scene.save", true, {{"path", arg("string", false)}}));
    addElement(commands, command("batch", true,
                                 {{"file", arg("string", true)},
                                  {"continue-on-error", arg("bool", false)},
                                  {"save-on-error", arg("bool", false)}}));
    addElement(commands, command("script.build", true,
                                 {{"config", arg("string", false)},
                                  {"output", arg("string", false)},
                                  {"assembly-name", arg("string", false)}}));
    addElement(commands, command("run", false,
                                 {{"scene", arg("string", false)},
                                  {"assets-root", arg("string", false)},
                                  {"frames", arg("integer", false)},
                                  {"dt", arg("number", false)},
                                  {"headless", arg("bool", false)},
                                  {"window", arg("bool", false)},
                                  {"width", arg("integer", false)},
                                  {"height", arg("integer", false)},
                                  {"screenshot", arg("string", false)},
                                  {"report-json", arg("string", false)}}));
}

} // namespace

Response runSchema(const Options& options) {
    (void)options;
    hbn::editor::EditorCommandService service;
    const hbn::editor::CommandResult result = service.execute("schema", "{}", {});
    Response response = fromCommandResult("schema", result.ok, result.json,
                                          result.text.empty() ? "schema" : result.text);
    if (!response.ok) {
        return response;
    }

    JsonValue* commands = mutableMember(response.json, "commands");
    if (commands == nullptr || !commands->IsArray()) {
        return failure("schema", "invalid_response",
                       "schema response does not contain a commands array",
                       static_cast<int>(ExitCode::Runtime));
    }
    appendCliCommands(*commands);
    response.text = "schema";
    return response;
}

} // namespace hobi::cli
