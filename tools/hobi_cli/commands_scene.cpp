#include "commands.hpp"

#include <algorithm>
#include <filesystem>
#include <system_error>
#include <utility>

namespace hobi::cli {
namespace {

JsonValue idsJson(const std::vector<hbn::PersistentId>& ids) {
    JsonValue result = makeArray();
    for (const hbn::PersistentId id : ids) {
        addElement(result, makeNumber(static_cast<double>(id.value)));
    }
    return result;
}

JsonValue componentsArray(const std::vector<std::string>& components) {
    JsonValue result = makeArray();
    for (const std::string& component : components) {
        addElement(result, makeString(component));
    }
    return result;
}

JsonValue sceneDescriptionJson(const hbn::editor::SceneDescription& description,
                               const std::string_view componentsMode,
                               hbn::editor::EditorCommandService* service,
                               const hbn::editor::CommandContext* context) {
    JsonValue result = makeObject();
    addMember(result, "path", makeString(description.path));
    addMember(result, "totalEntities", makeNumber(static_cast<double>(description.totalEntities)));
    addMember(result, "offset", makeNumber(static_cast<double>(description.offset)));
    addMember(result, "limit", makeNumber(static_cast<double>(description.limit)));
    addMember(result, "settings", settingsJson(description.settings));

    JsonValue entities = makeArray();
    for (const hbn::editor::SceneEntityDescription& entity : description.entities) {
        JsonValue item = makeObject();
        addMember(item, "id", makeNumber(static_cast<double>(entity.id.value)));
        addMember(item, "parent", makeNumber(static_cast<double>(entity.parent.value)));
        addMember(item, "name", makeString(entity.name));
        addMember(item, "depth", makeNumber(static_cast<double>(entity.depth)));
        addMember(item, "disabled", makeBool(entity.disabled));
        addMember(item, "children", idsJson(entity.children));

        if (componentsMode == "types") {
            addMember(item, "components", componentsArray(entity.components));
        } else if (componentsMode == "full" && service != nullptr && context != nullptr) {
            JsonValue args = makeObject();
            addMember(args, "id", makeString(std::to_string(entity.id.value)));
            addMember(args, "components", makeString("full"));
            const hbn::editor::CommandResult componentResult =
                service->execute("entity.get", serialize(args), *context);
            if (!componentResult.ok) {
                return {};
            }
            const auto parsed = parseJson(componentResult.json);
            if (!parsed) {
                return {};
            }
            const JsonValue* payload = parsed->Find("result");
            if (payload == nullptr) {
                payload = &*parsed;
            }
            const JsonValue* components = payload->Find("components");
            addMember(item, "components", components == nullptr ? makeObject() : *components);
        }
        addElement(entities, std::move(item));
    }
    addMember(result, "entities", std::move(entities));
    return result;
}

Response sceneNew(const Options& options) {
    hbn::editor::ProjectConfig project;
    bool haveProject = false;
    Response error;

    const bool projectRequested = options.optionalValue("project").has_value();
    std::string path = options.value("path");
    if (path.empty() || projectRequested) {
        if (!loadProject(options, project, error)) {
            if (projectRequested || path.empty()) {
                return error;
            }
        } else {
            haveProject = true;
        }
    }
    if (path.empty()) {
        path = project.scene;
    }

    std::filesystem::path scenePath{path};
    if (!scenePath.is_absolute() && haveProject) {
        scenePath = project.resolve(path);
    } else if (!scenePath.is_absolute()) {
        std::error_code code;
        scenePath = std::filesystem::absolute(scenePath, code).lexically_normal();
    }

    hbn::editor::SceneDocument document;
    document.createNew();
    if (!options.dryRun()) {
        std::string message;
        if (!document.save(scenePath.string(), &message)) {
            return failure("scene.new", "save_failed",
                           "failed to write " + scenePath.string() + ": " + message,
                           static_cast<int>(ExitCode::Runtime));
        }
    }

    JsonValue result = makeObject();
    addMember(result, "path", makeString(scenePath.string()));
    addMember(result, "entities",
              makeNumber(static_cast<double>(document.describe().totalEntities)));
    addMember(result, "dryRun", makeBool(options.dryRun()));
    return success("scene.new", std::move(result),
                   options.dryRun() ? "would create scene " + scenePath.string()
                                    : "created scene " + scenePath.string());
}

Response sceneInfo(const Options& options) {
    SceneSession session;
    Response error;
    if (!openScene(options, session, error)) {
        return error;
    }

    const hbn::editor::SceneDescription description = session.document.describe();
    std::size_t componentCount = 0;
    for (const hbn::editor::SceneEntityDescription& entity : description.entities) {
        componentCount += entity.components.size();
    }

    JsonValue result = makeObject();
    addMember(result, "path", makeString(description.path));
    addMember(result, "entities", makeNumber(static_cast<double>(description.totalEntities)));
    addMember(result, "components", makeNumber(static_cast<double>(componentCount)));
    addMember(result, "settings", settingsJson(description.settings));
    if (!session.assetWarning.empty()) {
        addMember(result, "assetWarning", makeString(session.assetWarning));
    }
    return success("scene.info", std::move(result), description.path);
}

Response sceneDescribe(const Options& options) {
    SceneSession session;
    Response error;
    if (!openScene(options, session, error)) {
        return error;
    }

    hbn::editor::SceneDescribeOptions describeOptions;
    describeOptions.filter = options.value("filter");
    if (const auto value = options.optionalValue("max-entities"); value.has_value()) {
        const auto parsed = parseInt(*value);
        if (!parsed || *parsed < 0) {
            return failure("scene.describe", "invalid_argument",
                           "--max-entities must be a non-negative integer",
                           static_cast<int>(ExitCode::Usage));
        }
        describeOptions.limit = static_cast<std::size_t>(*parsed);
    }
    if (const auto value = options.optionalValue("offset"); value.has_value()) {
        const auto parsed = parseInt(*value);
        if (!parsed || *parsed < 0) {
            return failure("scene.describe", "invalid_argument",
                           "--offset must be a non-negative integer",
                           static_cast<int>(ExitCode::Usage));
        }
        describeOptions.offset = static_cast<std::size_t>(*parsed);
    }

    std::string componentsMode = options.value("components", "types");
    if (componentsMode != "none" && componentsMode != "types" && componentsMode != "full") {
        return failure("scene.describe", "invalid_argument",
                       "--components must be none, types, or full",
                       static_cast<int>(ExitCode::Usage));
    }
    describeOptions.includeComponents = componentsMode != "none";

    hbn::editor::CommandContext context;
    context.world = &session.document.world();
    context.assets = session.assetsReady ? session.assets.get() : nullptr;
    hbn::editor::EditorCommandService service;

    hbn::editor::SceneDescription description = session.document.describe(describeOptions);
    if (const auto depthValue = options.optionalValue("depth"); depthValue.has_value()) {
        const auto depth = parseInt(*depthValue);
        if (!depth || *depth < 0) {
            return failure("scene.describe", "invalid_argument",
                           "--depth must be a non-negative integer",
                           static_cast<int>(ExitCode::Usage));
        }
        description.entities.erase(
            std::remove_if(description.entities.begin(), description.entities.end(),
                           [depth](const hbn::editor::SceneEntityDescription& entity) {
                               return entity.depth > *depth;
                           }),
            description.entities.end());
        description.totalEntities = description.entities.size();
    }

    JsonValue result = sceneDescriptionJson(description, componentsMode, &service, &context);
    if (!result.IsObject()) {
        return failure("scene.describe", "invalid_response", "failed to serialize component data",
                       static_cast<int>(ExitCode::Runtime));
    }
    if (!session.assetWarning.empty()) {
        addMember(result, "assetWarning", makeString(session.assetWarning));
    }
    return success("scene.describe", std::move(result), "scene " + description.path);
}

Response sceneValidate(const Options& options) {
    SceneSession session;
    Response error;
    if (!openScene(options, session, error)) {
        return error;
    }

    hbn::editor::SceneValidationReport report;
    const bool ok = session.assetsReady ? session.document.validate(*session.assets, report)
                                        : session.document.validate(report);

    JsonValue result = makeObject();
    addMember(result, "path", makeString(session.scenePath));
    addMember(result, "ok", makeBool(ok));
    JsonValue issues = makeArray();
    for (const hbn::editor::SceneValidationIssue& issue : report.issues) {
        JsonValue item = makeObject();
        addMember(item, "severity",
                  makeString(issue.severity == hbn::editor::SceneIssueSeverity::Error ? "error"
                                                                                      : "warning"));
        addMember(item, "code", makeString(issue.code));
        addMember(item, "message", makeString(issue.message));
        addMember(item, "entity", makeNumber(static_cast<double>(issue.entity.value)));
        addElement(issues, std::move(item));
    }
    addMember(result, "issues", std::move(issues));
    Response response = success("scene.validate", std::move(result),
                                ok ? "scene is valid" : "scene validation failed");
    if (!ok) {
        markFailure(response, "validation_failed", "scene validation failed",
                    static_cast<int>(ExitCode::Invalid));
    }
    return response;
}

Response sceneSave(const Options& options) {
    SceneSession session;
    Response error;
    if (!openScene(options, session, error)) {
        return error;
    }

    std::string path = options.value("path");
    if (!path.empty()) {
        session.scenePath = session.project.resolve(path);
    }
    if (!options.dryRun() && !saveScene(session, error)) {
        return error;
    }

    JsonValue result = makeObject();
    addMember(result, "path", makeString(session.scenePath));
    addMember(result, "dryRun", makeBool(options.dryRun()));
    return success("scene.save", std::move(result),
                   options.dryRun() ? "would save scene " + session.scenePath
                                    : "saved scene " + session.scenePath);
}

} // namespace

Response runScene(const Options& options) {
    const std::string subcommand =
        options.positionals.size() > 1U ? options.positionals[1] : std::string{};
    if (subcommand == "new") {
        return sceneNew(options);
    }
    if (subcommand == "info") {
        return sceneInfo(options);
    }
    if (subcommand == "describe") {
        return sceneDescribe(options);
    }
    if (subcommand == "validate") {
        return sceneValidate(options);
    }
    if (subcommand == "save") {
        return sceneSave(options);
    }
    return failure("scene", "unknown_command",
                   "unknown scene command: " + subcommand +
                       " (expected new, info, describe, validate, save)",
                   static_cast<int>(ExitCode::Usage));
}

} // namespace hobi::cli
