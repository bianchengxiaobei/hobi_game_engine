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
    addElement(commands,
               command("input.actions", false,
                       {{"asset", arg("string", false)}, {"strict", arg("bool", false)}}));
    addElement(commands, command("input.bindings", false,
                                 {{"asset", arg("string", false)},
                                  {"action", arg("string", false)},
                                  {"strict", arg("bool", false)}}));
    addElement(commands, command("input.validate", false,
                                 {{"asset", arg("string", false)},
                                  {"overrides", arg("string", false)},
                                  {"strict", arg("bool", false)}}));
    addElement(commands, command("input.bake", true,
                                 {{"asset", arg("string", false)},
                                  {"output", arg("string", false)},
                                  {"verify", arg("bool", false)},
                                  {"preserve-ids", arg("string", false)},
                                  {"canonicalize-ids", arg("bool", false)},
                                  {"dry-run", arg("bool", false)}}));
    addElement(commands,
               command("input.overrides", false,
                       {{"asset", arg("string", false)}, {"overrides", arg("string", false)}}));
    addElement(commands, command("input.rebind", true,
                                 {{"asset", arg("string", false)},
                                  {"overrides", arg("string", false)},
                                  {"action", arg("string", true)},
                                  {"binding", arg("string", false)},
                                  {"binding-index", arg("integer", false)},
                                  {"path", arg("string", true)},
                                  {"processors", arg("string", false)},
                                  {"interactions", arg("string", false)},
                                  {"dry-run", arg("bool", false)}}));
    addElement(commands, command("input.reset", true,
                                 {{"asset", arg("string", false)},
                                  {"overrides", arg("string", false)},
                                  {"action", arg("string", false)},
                                  {"binding", arg("string", false)},
                                  {"all", arg("bool", false)},
                                  {"dry-run", arg("bool", false)}}));
    addElement(commands, command("input.doctor", false, {}));
    addElement(commands, command("input.schema", false, {}));
    addElement(commands, command("asset.import", true,
                                 {{"source", arg("string", false)},
                                  {"source-file", arg("string", false)},
                                  {"output", arg("string", false)},
                                  {"db", arg("string", false)},
                                  {"database", arg("string", false)},
                                  {"target", arg("string", false)},
                                  {"jobs", arg("integer", false)},
                                  {"shader-manifest", arg("string", false)},
                                  {"shader-build-python", arg("string", false)},
                                  {"shader-build-script", arg("string", false)},
                                  {"shader-build-shaderc", arg("string", false)},
                                  {"shader-build-bgfx-src", arg("string", false)},
                                  {"shader-build-root", arg("string", false)},
                                  {"shader-build-jobs", arg("integer", false)},
                                  {"shader-build-timeout", arg("integer", false)},
                                  {"shader-build-force", arg("bool", false)},
                                  {"force", arg("bool", false)},
                                  {"dry-run", arg("bool", false)}}));
    addElement(commands, command("asset.pack", true,
                                 {{"config", arg("string", false)},
                                  {"cooked", arg("string", false)},
                                  {"output", arg("string", false)},
                                  {"package", arg("string", false)},
                                  {"version", arg("string", false)},
                                  {"target", arg("string", false)},
                                  {"compression", arg("string", false)},
                                  {"block-size", arg("integer", false)},
                                  {"jobs", arg("integer", false)},
                                  {"clean", arg("bool", false)},
                                  {"verify-output", arg("bool", false)}}));
    addElement(commands, command("asset.verify", false, {{"root", arg("string", true)}}));
    addElement(commands, command("asset.sync", true,
                                 {{"config", arg("string", false)},
                                  {"source", arg("string", false)},
                                  {"source-file", arg("string", false)},
                                  {"output", arg("string", false)},
                                  {"db", arg("string", false)},
                                  {"database", arg("string", false)},
                                  {"target", arg("string", false)},
                                  {"jobs", arg("integer", false)},
                                  {"force", arg("bool", false)},
                                  {"cooked", arg("string", false)},
                                  {"package", arg("string", false)},
                                  {"version", arg("string", false)},
                                  {"compression", arg("string", false)},
                                  {"block-size", arg("integer", false)},
                                  {"clean", arg("bool", false)},
                                  {"verify-output", arg("bool", false)}}));
    addElement(commands, command("package.build", true,
                                 {{"output", arg("string", false)},
                                  {"game", arg("string", false)},
                                  {"packager", arg("string", false)},
                                  {"config", arg("string", false)},
                                  {"pack-config", arg("string", false)},
                                  {"package", arg("string", false)},
                                  {"version", arg("string", false)},
                                  {"scene", arg("string", false)},
                                  {"target", arg("string", false)},
                                  {"jobs", arg("integer", false)},
                                  {"compression", arg("string", false)},
                                  {"block-size", arg("integer", false)},
                                  {"clean", arg("bool", false)},
                                  {"force", arg("bool", false)},
                                  {"script-output", arg("string", false)},
                                  {"script-class", arg("string", false)},
                                  {"run", arg("bool", false)},
                                  {"languages", arg("string", false)},
                                  {"languages-json", arg("string", false)},
                                  {"base-l10n", arg("string", false)},
                                  {"default-locale", arg("string", false)},
                                  {"language", arg("string", false)},
                                  {"language-settings", arg("string", false)},
                                  {"languages-root", arg("string", false)},
                                  {"remote-manifest", arg("string", false)},
                                  {"base-url", arg("string", false)},
                                  {"world", arg("string", false)}}));
    addElement(commands, command("package.run", false,
                                 {{"dir", arg("string", false)},
                                  {"frames", arg("integer", false)},
                                  {"screenshot", arg("string", false)},
                                  {"report-json", arg("string", false)},
                                  {"headless", arg("bool", false)},
                                  {"window", arg("bool", false)},
                                  {"no-audio", arg("bool", false)},
                                  {"input-plan", arg("string", false)},
                                  {"input-report", arg("string", false)},
                                  {"input-trace", arg("string", false)},
                                  {"strict-plan", arg("bool", false)},
                                  {"language", arg("string", false)},
                                  {"language-settings", arg("string", false)},
                                  {"languages-root", arg("string", false)},
                                  {"default-locale", arg("string", false)}}));
    addElement(commands, command("package.verify", false, {{"dir", arg("string", false)}}));
    addElement(commands, command("release", true,
                                 {{"project", arg("string", false)},
                                  {"version", arg("string", false)},
                                  {"config", arg("string", false)},
                                  {"output", arg("string", false)},
                                  {"zip", arg("bool", false)},
                                  {"frames", arg("integer", false)},
                                  {"screenshot", arg("string", false)},
                                  {"headless", arg("bool", false)},
                                  {"window", arg("bool", false)},
                                  {"no-audio", arg("bool", false)},
                                  {"game", arg("string", false)},
                                  {"packager", arg("string", false)},
                                  {"scene", arg("string", false)},
                                  {"languages", arg("string", false)},
                                  {"languages-json", arg("string", false)},
                                  {"base-l10n", arg("string", false)},
                                  {"default-locale", arg("string", false)},
                                  {"language", arg("string", false)},
                                  {"language-settings", arg("string", false)},
                                  {"languages-root", arg("string", false)},
                                  {"remote-manifest", arg("string", false)},
                                  {"base-url", arg("string", false)},
                                  {"force", arg("bool", false)},
                                  {"clean", arg("bool", false)},
                                  {"dry-run", arg("bool", false)}}));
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
                                  {"report-json", arg("string", false)},
                                  {"input-asset", arg("string", false)},
                                  {"input-overrides", arg("string", false)},
                                  {"input-plan", arg("string", false)},
                                  {"input-report", arg("string", false)},
                                  {"input-trace", arg("string", false)},
                                  {"strict-plan", arg("bool", false)}}));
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
