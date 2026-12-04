#include "commands.hpp"

#include <hbn/input/input.hpp>
#include <hbn/input/input_actions.hpp>

#include <parcel/core/hash.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace hobi::cli {
namespace {

constexpr std::array<std::string_view, 9> kInputCommands = {
    "actions", "bindings", "validate", "bake", "overrides", "rebind", "reset", "doctor", "schema",
};

#if defined(HBN_CLI_HAS_INSYS) && HBN_CLI_HAS_INSYS
constexpr bool kInsysAvailable = true;
#if defined(_WIN32)
constexpr bool kRawInputAvailable = true;
constexpr bool kXInputAvailable = true;
#else
constexpr bool kRawInputAvailable = false;
constexpr bool kXInputAvailable = false;
#endif
constexpr bool kHidAvailable = true;
#else
constexpr bool kInsysAvailable = false;
constexpr bool kRawInputAvailable = false;
constexpr bool kXInputAvailable = false;
constexpr bool kHidAvailable = false;
#endif

struct ResolvedAsset {
    hbn::InputActionAsset asset;
    std::string path;
    std::string source;
    std::string defaultMap = "Player";
    std::string projectRoot;
    std::string overridesPath;
    std::string cookedPath;
    bool projectFound = false;
};

std::filesystem::path absolutePath(const std::filesystem::path& path) {
    std::error_code error;
    const std::filesystem::path result = std::filesystem::absolute(path, error);
    return (error ? path : result).lexically_normal();
}

bool isInputCommand(const std::string_view command) {
    for (const std::string_view candidate : kInputCommands) {
        if (candidate == command) {
            return true;
        }
    }
    return false;
}

bool endsWith(const std::string_view text, const std::string_view suffix) {
    return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

std::string actionTypeName(const hbn::InputActionType type) {
    switch (type) {
    case hbn::InputActionType::Button:
        return "button";
    case hbn::InputActionType::PassThrough:
        return "pass_through";
    case hbn::InputActionType::Value:
        return "value";
    }
    return "button";
}

Response relabel(Response response, const std::string& command) {
    if (JsonValue* value = mutableMember(response.json, "command"); value != nullptr) {
        *value = makeString(command);
    }
    return response;
}

bool loadOptionalProject(const Options& options, hbn::editor::ProjectConfig& project, bool& found,
                         Response& error) {
    found = false;
    std::filesystem::path projectFile;
    Response findError;
    if (!findProjectFile(options, projectFile, findError)) {
        if (!options.has("project") && findError.exitCode == static_cast<int>(ExitCode::NotFound)) {
            return true;
        }
        error = std::move(findError);
        return false;
    }

    std::error_code code;
    if (!std::filesystem::exists(projectFile, code)) {
        error =
            failure("input", "project_not_found", "project file not found: " + projectFile.string(),
                    static_cast<int>(ExitCode::NotFound));
        return false;
    }

    std::string message;
    if (!project.load(projectFile.string(), &message)) {
        error = failure("input", "invalid_project",
                        "failed to load " + projectFile.string() + ": " + message,
                        static_cast<int>(ExitCode::Invalid));
        return false;
    }
    found = true;
    return true;
}

bool loadAssetFile(const std::filesystem::path& path, const std::string& source,
                   ResolvedAsset& resolved, Response& error) {
    std::string message;
    if (!hbn::InputActionAsset::loadFromFile(path.string(), resolved.asset, &message)) {
        error = failure("input", "invalid_asset",
                        "failed to load input asset " + path.string() + ": " + message,
                        static_cast<int>(ExitCode::Invalid));
        return false;
    }
    resolved.path = path.string();
    resolved.source = source;
    return true;
}

bool loadResolvedAsset(const Options& options, const bool preferSource, ResolvedAsset& resolved,
                       Response& error) {
    hbn::editor::ProjectConfig project;
    bool projectFound = false;
    if (!loadOptionalProject(options, project, projectFound, error)) {
        return false;
    }
    resolved.projectFound = projectFound;
    if (projectFound) {
        resolved.projectRoot = project.projectRoot;
        if (!project.input.overrides.empty()) {
            resolved.overridesPath = project.resolve(project.input.overrides);
        }
        if (!project.input.cooked.empty()) {
            resolved.cookedPath = project.resolve(project.input.cooked);
        }
        if (!project.input.defaultMap.empty()) {
            resolved.defaultMap = project.input.defaultMap;
        }
    }

    const std::string explicitAsset = options.value("asset");
    if (!explicitAsset.empty()) {
        const std::filesystem::path path =
            projectFound ? std::filesystem::path(project.resolve(explicitAsset))
                         : absolutePath(explicitAsset);
        std::error_code code;
        if (!std::filesystem::is_regular_file(path, code)) {
            error = failure("input", "asset_not_found", "input asset not found: " + path.string(),
                            static_cast<int>(ExitCode::NotFound));
            return false;
        }
        return loadAssetFile(path, "explicit", resolved, error);
    }

    if (projectFound) {
        const std::array<const std::string*, 2> candidates = {
            preferSource ? &project.input.asset : &project.input.cooked,
            preferSource ? &project.input.cooked : &project.input.asset,
        };
        for (const std::string* value : candidates) {
            if (value->empty()) {
                continue;
            }
            const std::filesystem::path path = project.resolve(*value);
            std::error_code code;
            if (std::filesystem::is_regular_file(path, code)) {
                return loadAssetFile(path, "project", resolved, error);
            }
        }
    }

    std::string message;
    if (!hbn::InputActionAsset::loadFromDefault(resolved.asset, &message)) {
        error = failure("input", "builtin_unavailable",
                        "failed to load built-in input asset: " + message,
                        static_cast<int>(ExitCode::Environment));
        return false;
    }
    resolved.path = "builtin";
    resolved.source = "builtin";
    return true;
}

JsonValue actionJson(const hbn::InputActionInfo& action) {
    JsonValue value = makeObject();
    addMember(value, "name", makeString(action.name));
    addMember(value, "type", makeString(actionTypeName(action.type)));
    addMember(value, "controlType", makeString(action.controlType));
    return value;
}

JsonValue bindingJson(const hbn::InputBindingInfo& binding) {
    JsonValue value = makeObject();
    addMember(value, "map", makeString(binding.map));
    addMember(value, "action", makeString(binding.action));
    addMember(value, "id", makeString(binding.id));
    addMember(value, "index", makeNumber(binding.index));
    addMember(value, "path", makeString(binding.path));
    addMember(value, "defaultPath", makeString(binding.defaultPath));
    addMember(value, "groups", makeString(binding.groups));
    addMember(value, "processors", makeString(binding.processors));
    addMember(value, "interactions", makeString(binding.interactions));
    addMember(value, "composite", makeBool(binding.composite));
    addMember(value, "partOfComposite", makeBool(binding.partOfComposite));
    addMember(value, "overridden", makeBool(binding.path != binding.defaultPath));
    return value;
}

bool sameStructure(const hbn::InputActionAsset& left, const hbn::InputActionAsset& right) {
    const std::vector<hbn::InputActionInfo> leftActions = left.actions();
    const std::vector<hbn::InputActionInfo> rightActions = right.actions();
    if (leftActions.size() != rightActions.size()) {
        return false;
    }
    for (std::size_t index = 0; index < leftActions.size(); ++index) {
        if (leftActions[index].map != rightActions[index].map ||
            leftActions[index].name != rightActions[index].name ||
            leftActions[index].type != rightActions[index].type ||
            leftActions[index].controlType != rightActions[index].controlType) {
            return false;
        }
    }

    const std::vector<hbn::InputBindingInfo> leftBindings = left.bindings();
    const std::vector<hbn::InputBindingInfo> rightBindings = right.bindings();
    if (leftBindings.size() != rightBindings.size()) {
        return false;
    }
    for (std::size_t index = 0; index < leftBindings.size(); ++index) {
        if (leftBindings[index].map != rightBindings[index].map ||
            leftBindings[index].action != rightBindings[index].action ||
            leftBindings[index].path != rightBindings[index].path) {
            return false;
        }
    }

    const std::vector<hbn::InputControlSchemeInfo> leftSchemes = left.schemes();
    const std::vector<hbn::InputControlSchemeInfo> rightSchemes = right.schemes();
    if (leftSchemes.size() != rightSchemes.size()) {
        return false;
    }
    for (std::size_t index = 0; index < leftSchemes.size(); ++index) {
        if (leftSchemes[index].name != rightSchemes[index].name) {
            return false;
        }
    }
    return true;
}

bool replaceWithTemp(const std::filesystem::path& temp, const std::filesystem::path& target,
                     std::string* error) {
    std::error_code code;
    const std::filesystem::path parent = target.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, code);
        if (code) {
            *error = "cannot create output directory " + parent.string() + ": " + code.message();
            return false;
        }
    }

    const std::filesystem::path backup = target.string() + ".bak";
    std::filesystem::remove(backup, code);
    const bool targetExists = std::filesystem::exists(target, code);
    bool movedPrevious = false;
    if (targetExists) {
        std::filesystem::rename(target, backup, code);
        if (code) {
            *error = "cannot replace " + target.string() + ": " + code.message();
            return false;
        }
        movedPrevious = true;
    }
    std::filesystem::rename(temp, target, code);
    if (code) {
        if (movedPrevious) {
            std::error_code restoreError;
            std::filesystem::rename(backup, target, restoreError);
        }
        *error = "cannot activate " + target.string() + ": " + code.message();
        return false;
    }
    if (movedPrevious) {
        std::filesystem::remove(backup, code);
    }
    return true;
}

std::size_t overriddenBindingCount(const hbn::InputActionAsset& asset) {
    std::size_t count = 0;
    for (const hbn::InputBindingInfo& binding : asset.bindings()) {
        if (binding.path != binding.defaultPath) {
            ++count;
        }
    }
    return count;
}

bool writeOverrides(const std::filesystem::path& path, const hbn::InputActionAsset& asset,
                    std::string* error) {
    std::string json;
    if (!asset.saveOverrides(json, error)) {
        return false;
    }
    const std::filesystem::path temp = path.string() + ".tmp";
    {
        std::ofstream stream(temp, std::ios::binary | std::ios::trunc);
        if (!stream) {
            *error = "cannot write overrides temporary file: " + temp.string();
            return false;
        }
        stream << json;
        if (!stream) {
            *error = "cannot write overrides temporary file: " + temp.string();
            std::error_code code;
            std::filesystem::remove(temp, code);
            return false;
        }
    }
    if (!replaceWithTemp(temp, path, error)) {
        std::error_code code;
        std::filesystem::remove(temp, code);
        return false;
    }
    return true;
}

JsonValue issueJson(const hbn::InputValidationIssue& issue) {
    JsonValue value = makeObject();
    addMember(value, "severity",
              makeString(issue.severity == hbn::InputValidationIssue::Severity::Error ? "error"
                                                                                      : "warning"));
    addMember(value, "code", makeString(issue.code));
    addMember(value, "path", makeString(issue.path));
    addMember(value, "message", makeString(issue.message));
    return value;
}

JsonValue schemeJson(const hbn::InputControlSchemeInfo& scheme) {
    JsonValue value = makeObject();
    addMember(value, "name", makeString(scheme.name));
    addMember(value, "bindingGroup", makeString(scheme.bindingGroup));
    JsonValue devices = makeArray();
    for (const std::string& device : scheme.devices) {
        addElement(devices, makeString(device));
    }
    addMember(value, "devices", std::move(devices));
    addMember(value, "optional", makeBool(scheme.optional));
    return value;
}

Response inputActions(const Options& options) {
    ResolvedAsset resolved;
    Response error;
    if (!loadResolvedAsset(options, false, resolved, error)) {
        return relabel(std::move(error), "input.actions");
    }

    const std::vector<hbn::InputActionInfo> actions = resolved.asset.actions();
    std::vector<std::string> maps;
    for (const hbn::InputActionInfo& action : actions) {
        if (std::find(maps.begin(), maps.end(), action.map) == maps.end()) {
            maps.push_back(action.map);
        }
    }

    JsonValue mapArray = makeArray();
    for (const std::string& map : maps) {
        JsonValue mapValue = makeObject();
        addMember(mapValue, "name", makeString(map));
        addMember(mapValue, "default", makeBool(map == resolved.defaultMap));
        JsonValue actionArray = makeArray();
        for (const hbn::InputActionInfo& action : actions) {
            if (action.map == map) {
                addElement(actionArray, actionJson(action));
            }
        }
        addMember(mapValue, "actions", std::move(actionArray));
        addElement(mapArray, std::move(mapValue));
    }

    JsonValue schemes = makeArray();
    for (const hbn::InputControlSchemeInfo& scheme : resolved.asset.schemes()) {
        addElement(schemes, schemeJson(scheme));
    }

    JsonValue result = makeObject();
    addMember(result, "asset", makeString(resolved.path));
    addMember(result, "source", makeString(resolved.source));
    addMember(result, "schema", makeNumber(1));
    addMember(result, "name", makeString(resolved.asset.name()));
    addMember(result, "maps", std::move(mapArray));
    addMember(result, "schemes", std::move(schemes));
    return success("input.actions", std::move(result), "input actions: " + resolved.asset.name());
}

Response inputBindings(const Options& options) {
    ResolvedAsset resolved;
    Response error;
    if (!loadResolvedAsset(options, false, resolved, error)) {
        return relabel(std::move(error), "input.bindings");
    }

    const std::string actionFilter = options.value("action");
    if (!actionFilter.empty()) {
        const std::vector<hbn::InputActionInfo> actions = resolved.asset.actions();
        const bool found = std::any_of(actions.begin(), actions.end(),
                                       [&actionFilter](const hbn::InputActionInfo& action) {
                                           return action.name == actionFilter;
                                       });
        if (!found) {
            return failure("input.bindings", "action_not_found",
                           "input action not found: " + actionFilter,
                           static_cast<int>(ExitCode::Invalid));
        }
    }

    JsonValue bindings = makeArray();
    for (const hbn::InputBindingInfo& binding : resolved.asset.bindings(actionFilter)) {
        addElement(bindings, bindingJson(binding));
    }

    JsonValue result = makeObject();
    addMember(result, "asset", makeString(resolved.path));
    addMember(result, "source", makeString(resolved.source));
    addMember(result, "bindings", std::move(bindings));
    return success("input.bindings", std::move(result),
                   actionFilter.empty() ? "input bindings" : "input bindings: " + actionFilter);
}

Response inputBake(const Options& options) {
    ResolvedAsset resolved;
    Response error;
    if (!loadResolvedAsset(options, true, resolved, error)) {
        return relabel(std::move(error), "input.bake");
    }

    std::string outputValue = options.value("output");
    if (outputValue.empty()) {
        outputValue = resolved.cookedPath;
    }
    if (outputValue.empty()) {
        return failure("input.bake", "output_required",
                       "input bake requires --output when no project cooked path is configured",
                       static_cast<int>(ExitCode::Usage));
    }
    const std::filesystem::path output =
        resolved.projectRoot.empty()
            ? absolutePath(outputValue)
            : (std::filesystem::path(resolved.projectRoot) / outputValue).lexically_normal();

    std::string preserveValue = options.value("preserve-ids");
    std::error_code code;
    if (preserveValue.empty() && std::filesystem::is_regular_file(output, code)) {
        preserveValue = output.string();
    }
    if (!preserveValue.empty()) {
        const std::filesystem::path preservePath =
            resolved.projectRoot.empty()
                ? absolutePath(preserveValue)
                : (std::filesystem::path(resolved.projectRoot) / preserveValue).lexically_normal();
        if (!std::filesystem::is_regular_file(preservePath, code)) {
            return failure("input.bake", "preserve_not_found",
                           "preserve-ids asset not found: " + preservePath.string(),
                           static_cast<int>(ExitCode::NotFound));
        }
        hbn::InputActionAsset oldAsset;
        std::string message;
        if (!hbn::InputActionAsset::loadFromFile(preservePath.string(), oldAsset, &message)) {
            return failure("input.bake", "preserve_invalid",
                           "failed to load preserve-ids asset: " + message,
                           static_cast<int>(ExitCode::Invalid));
        }
        if (!resolved.asset.applyIdsFrom(oldAsset, &message)) {
            return failure("input.bake", "preserve_failed",
                           "failed to apply preserved ids: " + message,
                           static_cast<int>(ExitCode::Invalid));
        }
    }

    const bool dryRun = options.dryRun();
    if (options.flag("canonicalize-ids") && !dryRun) {
        if (resolved.source == "builtin" || resolved.path.ends_with(".insysb")) {
            return failure("input.bake", "canonicalize_requires_json",
                           "--canonicalize-ids requires a source .json asset",
                           static_cast<int>(ExitCode::Invalid));
        }
        const std::filesystem::path source = resolved.path;
        const std::filesystem::path sourceTemp = source.string() + ".tmp";
        std::string message;
        if (!resolved.asset.saveJson(sourceTemp.string(), &message)) {
            std::filesystem::remove(sourceTemp, code);
            return failure("input.bake", "write_failed",
                           "failed to write canonical source: " + message,
                           static_cast<int>(ExitCode::Runtime));
        }
        if (!replaceWithTemp(sourceTemp, source, &message)) {
            std::filesystem::remove(sourceTemp, code);
            return failure("input.bake", "write_failed", message,
                           static_cast<int>(ExitCode::Runtime));
        }
    }

    JsonValue result = makeObject();
    addMember(result, "source", makeString(resolved.path));
    addMember(result, "output", makeString(output.string()));
    addMember(result, "actions", makeNumber(static_cast<double>(resolved.asset.actions().size())));
    addMember(result, "bindings",
              makeNumber(static_cast<double>(resolved.asset.bindings().size())));
    addMember(result, "schemes", makeNumber(static_cast<double>(resolved.asset.schemes().size())));
    addMember(result, "writes", makeBool(!dryRun));

    if (dryRun) {
        addMember(result, "bytes", makeNumber(0));
        addMember(result, "sha256", makeString(""));
        addMember(result, "verified", makeBool(false));
        return success("input.bake", std::move(result), "would bake input asset");
    }

    const std::filesystem::path temp = output.string() + ".tmp.insysb";
    std::filesystem::remove(temp, code);
    std::string message;
    if (!resolved.asset.saveBinary(temp.string(), &message)) {
        std::filesystem::remove(temp, code);
        return failure("input.bake", "write_failed", "failed to write input asset: " + message,
                       static_cast<int>(ExitCode::Runtime));
    }

    bool verified = false;
    if (options.flag("verify")) {
        hbn::InputActionAsset reloaded;
        if (!hbn::InputActionAsset::loadFromFile(temp.string(), reloaded, &message)) {
            std::filesystem::remove(temp, code);
            return failure("input.bake", "verify_failed",
                           "failed to reload baked asset: " + message,
                           static_cast<int>(ExitCode::Invalid));
        }
        if (!sameStructure(resolved.asset, reloaded)) {
            std::filesystem::remove(temp, code);
            return failure("input.bake", "verify_failed",
                           "baked asset structure does not match the source",
                           static_cast<int>(ExitCode::Invalid));
        }
        verified = true;
    }

    const auto hashResult = parcel::core::Sha256File(temp.string());
    const std::string hash = hashResult ? hashResult.Value().ToHex() : std::string{};
    if (!replaceWithTemp(temp, output, &message)) {
        std::filesystem::remove(temp, code);
        return failure("input.bake", "write_failed", message, static_cast<int>(ExitCode::Runtime));
    }

    std::error_code sizeError;
    const std::uintmax_t bytes = std::filesystem::file_size(output, sizeError);
    addMember(result, "bytes", makeNumber(static_cast<double>(sizeError ? 0 : bytes)));
    addMember(result, "sha256", makeString(hash));
    addMember(result, "verified", makeBool(verified));
    return success("input.bake", std::move(result), "input asset baked");
}

std::filesystem::path cliPath(const ResolvedAsset& resolved, const std::string& value) {
    return resolved.projectRoot.empty()
               ? absolutePath(value)
               : (std::filesystem::path(resolved.projectRoot) / value).lexically_normal();
}

Response inputOverrides(const Options& options) {
    ResolvedAsset resolved;
    Response error;
    if (!loadResolvedAsset(options, false, resolved, error)) {
        return relabel(std::move(error), "input.overrides");
    }

    std::vector<std::string> warnings;
    const std::string explicitOverrides = options.value("overrides");
    const std::string overridesValue =
        explicitOverrides.empty() ? resolved.overridesPath : explicitOverrides;
    std::filesystem::path overridesPath;
    if (!overridesValue.empty()) {
        overridesPath = cliPath(resolved, overridesValue);
        std::error_code code;
        if (!std::filesystem::is_regular_file(overridesPath, code)) {
            if (!explicitOverrides.empty()) {
                return failure("input.overrides", "overrides_not_found",
                               "input overrides not found: " + overridesPath.string(),
                               static_cast<int>(ExitCode::NotFound));
            }
            warnings.push_back("project overrides not found; defaults used");
        } else {
            std::string message;
            if (!resolved.asset.loadOverrides(readTextFile(overridesPath), &warnings, &message)) {
                return failure("input.overrides", "invalid_overrides",
                               "failed to load input overrides " + overridesPath.string() + ": " +
                                   message,
                               static_cast<int>(ExitCode::Invalid));
            }
        }
    } else {
        warnings.push_back("overrides path is not configured; defaults used");
    }

    JsonValue entries = makeArray();
    for (const hbn::InputBindingInfo& binding : resolved.asset.bindings()) {
        JsonValue entry = makeObject();
        const std::string actionPath =
            binding.map.empty() ? binding.action : binding.map + "/" + binding.action;
        addMember(entry, "action", makeString(actionPath));
        addMember(entry, "id", makeString(binding.id));
        addMember(entry, "path", makeString(binding.path));
        addMember(entry, "defaultPath", makeString(binding.defaultPath));
        addMember(entry, "overridden", makeBool(binding.path != binding.defaultPath));
        addElement(entries, std::move(entry));
    }

    JsonValue warningArray = makeArray();
    for (const std::string& warning : warnings) {
        addElement(warningArray, makeString(warning));
    }

    JsonValue result = makeObject();
    addMember(result, "asset", makeString(resolved.path));
    addMember(result, "source", makeString(resolved.source));
    addMember(result, "overrides", makeString(overridesPath.string()));
    addMember(result, "entries", std::move(entries));
    addMember(result, "warnings", std::move(warningArray));
    return success("input.overrides", std::move(result), "input overrides");
}

Response inputRebind(const Options& options) {
    ResolvedAsset resolved;
    Response error;
    if (!loadResolvedAsset(options, false, resolved, error)) {
        return relabel(std::move(error), "input.rebind");
    }

    const std::string action = options.value("action");
    const std::string pathValue = options.value("path");
    if (action.empty() || pathValue.empty()) {
        return failure("input.rebind", "missing_argument",
                       "--action and --path are required for input rebind",
                       static_cast<int>(ExitCode::Usage));
    }

    const std::string explicitOverrides = options.value("overrides");
    const std::string overridesValue =
        explicitOverrides.empty() ? resolved.overridesPath : explicitOverrides;
    if (overridesValue.empty()) {
        return failure("input.rebind", "overrides_required",
                       "input rebind requires --overrides or project input.overrides",
                       static_cast<int>(ExitCode::Invalid));
    }
    const std::filesystem::path overridesPath = cliPath(resolved, overridesValue);

    std::error_code code;
    if (std::filesystem::is_regular_file(overridesPath, code)) {
        std::string message;
        if (!resolved.asset.loadOverrides(readTextFile(overridesPath), nullptr, &message)) {
            return failure("input.rebind", "invalid_overrides",
                           "failed to load input overrides: " + message,
                           static_cast<int>(ExitCode::Invalid));
        }
    }

    std::string bindingId = options.value("binding");
    if (bindingId.empty()) {
        const std::optional<int> bindingIndex = parseInt(options.value("binding-index", "-1"));
        if (!bindingIndex.has_value() || *bindingIndex < 0) {
            return failure("input.rebind", "missing_argument",
                           "--binding or --binding-index is required for input rebind",
                           static_cast<int>(ExitCode::Usage));
        }
        for (const hbn::InputBindingInfo& binding : resolved.asset.bindings(action)) {
            if (binding.index == *bindingIndex) {
                bindingId = binding.id;
                break;
            }
        }
        if (bindingId.empty()) {
            return failure("input.rebind", "binding_not_found",
                           "input binding index not found: " + std::to_string(*bindingIndex),
                           static_cast<int>(ExitCode::Invalid));
        }
    }

    const std::string processors = options.value("processors");
    const std::string interactions = options.value("interactions");
    std::string message;
    if (!resolved.asset.setBindingOverride(action, bindingId, pathValue, processors, interactions,
                                           &message)) {
        return failure("input.rebind", "invalid_binding",
                       "failed to set binding override: " + message,
                       static_cast<int>(ExitCode::Invalid));
    }

    JsonValue result = makeObject();
    addMember(result, "asset", makeString(resolved.path));
    addMember(result, "overrides", makeString(overridesPath.string()));
    addMember(result, "action", makeString(action));
    addMember(result, "binding", makeString(bindingId));
    addMember(result, "path", makeString(pathValue));
    addMember(result, "processors", makeString(processors));
    addMember(result, "interactions", makeString(interactions));
    addMember(result, "writes", makeBool(!options.dryRun()));

    if (!options.dryRun() && !writeOverrides(overridesPath, resolved.asset, &message)) {
        return failure("input.rebind", "write_failed", message,
                       static_cast<int>(ExitCode::Runtime));
    }
    return success("input.rebind", std::move(result), "input binding overridden");
}

Response inputReset(const Options& options) {
    ResolvedAsset resolved;
    Response error;
    if (!loadResolvedAsset(options, false, resolved, error)) {
        return relabel(std::move(error), "input.reset");
    }

    const std::string explicitOverrides = options.value("overrides");
    const std::string overridesValue =
        explicitOverrides.empty() ? resolved.overridesPath : explicitOverrides;
    if (overridesValue.empty()) {
        return failure("input.reset", "overrides_required",
                       "input reset requires --overrides or project input.overrides",
                       static_cast<int>(ExitCode::Invalid));
    }
    const std::filesystem::path overridesPath = cliPath(resolved, overridesValue);

    std::error_code code;
    if (std::filesystem::is_regular_file(overridesPath, code)) {
        std::string message;
        if (!resolved.asset.loadOverrides(readTextFile(overridesPath), nullptr, &message)) {
            return failure("input.reset", "invalid_overrides",
                           "failed to load input overrides: " + message,
                           static_cast<int>(ExitCode::Invalid));
        }
    }

    const bool all = options.flag("all");
    const std::size_t before = overriddenBindingCount(resolved.asset);
    std::size_t remaining = 0;
    if (all) {
        if (!options.dryRun()) {
            std::filesystem::remove(overridesPath, code);
            if (code) {
                return failure("input.reset", "write_failed",
                               "failed to remove overrides " + overridesPath.string() + ": " +
                                   code.message(),
                               static_cast<int>(ExitCode::Runtime));
            }
        }
    } else {
        const std::string action = options.value("action");
        const std::string bindingId = options.value("binding");
        if (action.empty() || bindingId.empty()) {
            return failure("input.reset", "missing_argument",
                           "--action and --binding (or --all) are required for input reset",
                           static_cast<int>(ExitCode::Usage));
        }
        std::string message;
        if (!resolved.asset.resetBindingOverride(action, bindingId, &message)) {
            return failure("input.reset", "binding_not_found",
                           "failed to reset binding override: " + message,
                           static_cast<int>(ExitCode::Invalid));
        }
        remaining = overriddenBindingCount(resolved.asset);
        if (!options.dryRun() && !writeOverrides(overridesPath, resolved.asset, &message)) {
            return failure("input.reset", "write_failed", message,
                           static_cast<int>(ExitCode::Runtime));
        }
    }

    JsonValue result = makeObject();
    addMember(result, "asset", makeString(resolved.path));
    addMember(result, "overrides", makeString(overridesPath.string()));
    addMember(result, "removed",
              makeNumber(static_cast<double>(all                  ? before
                                             : before > remaining ? before - remaining
                                                                  : 0)));
    addMember(result, "remaining", makeNumber(static_cast<double>(all ? 0 : remaining)));
    addMember(result, "writes", makeBool(!options.dryRun()));
    return success("input.reset", std::move(result), "input overrides reset");
}

Response inputValidate(const Options& options) {
    const std::string requestedAsset = options.value("asset");
    const bool overridesAsset = endsWith(requestedAsset, ".bindings.json");
    Options baseOptions = options;
    if (overridesAsset) {
        baseOptions.values.erase("asset");
    }

    ResolvedAsset resolved;
    Response error;
    if (!loadResolvedAsset(baseOptions, true, resolved, error)) {
        return relabel(std::move(error), "input.validate");
    }

    std::vector<std::string> overrideWarnings;
    const std::string explicitOverrides =
        overridesAsset ? requestedAsset : options.value("overrides");
    std::string overridesPath;
    if (!explicitOverrides.empty()) {
        const std::filesystem::path path =
            resolved.projectRoot.empty()
                ? absolutePath(explicitOverrides)
                : (std::filesystem::path(resolved.projectRoot) / explicitOverrides)
                      .lexically_normal();
        overridesPath = path.string();
    } else {
        overridesPath = resolved.overridesPath;
    }

    if (!overridesPath.empty()) {
        std::error_code code;
        if (!std::filesystem::is_regular_file(overridesPath, code)) {
            if (!explicitOverrides.empty()) {
                return failure("input.validate", "overrides_not_found",
                               "input overrides not found: " + overridesPath,
                               static_cast<int>(ExitCode::NotFound));
            }
            overrideWarnings.push_back("project overrides not found; defaults used");
        } else {
            const std::string text = readTextFile(overridesPath);
            std::string overrideError;
            if (!resolved.asset.loadOverrides(text, &overrideWarnings, &overrideError)) {
                return failure("input.validate", "invalid_overrides",
                               "failed to load input overrides " + overridesPath + ": " +
                                   overrideError,
                               static_cast<int>(ExitCode::Invalid));
            }
        }
    }

    const hbn::InputValidationReport report = resolved.asset.validate();
    JsonValue warnings = makeArray();
    JsonValue errors = makeArray();
    std::size_t warningCount = overrideWarnings.size();
    for (const std::string& warning : overrideWarnings) {
        hbn::InputValidationIssue issue;
        issue.severity = hbn::InputValidationIssue::Severity::Warning;
        issue.code = "override.warning";
        issue.path = overridesPath;
        issue.message = warning;
        addElement(warnings, issueJson(issue));
    }
    for (const hbn::InputValidationIssue& issue : report.issues) {
        if (issue.severity == hbn::InputValidationIssue::Severity::Error) {
            addElement(errors, issueJson(issue));
        } else {
            ++warningCount;
            addElement(warnings, issueJson(issue));
        }
    }

    JsonValue result = makeObject();
    const std::string reportedAsset = overridesAsset ? overridesPath : resolved.path;
    addMember(result, "asset", makeString(reportedAsset));
    addMember(result, "source", makeString(overridesAsset ? "overrides" : resolved.source));
    if (overridesAsset) {
        addMember(result, "baseAsset", makeString(resolved.path));
    }
    addMember(result, "schema", makeNumber(report.schema));
    addMember(result, "actions", makeNumber(static_cast<double>(resolved.asset.actions().size())));
    addMember(result, "bindings",
              makeNumber(static_cast<double>(resolved.asset.bindings().size())));
    addMember(result, "schemes", makeNumber(static_cast<double>(resolved.asset.schemes().size())));
    addMember(result, "warnings", std::move(warnings));
    addMember(result, "errors", std::move(errors));
    addMember(result, "writes", makeBool(false));

    Response response = success("input.validate", std::move(result), "input validated");
    const bool strictFailure = options.flag("strict") && warningCount > 0;
    if (!report.ok() || strictFailure) {
        const std::string message = !report.ok()
                                        ? "input asset validation failed"
                                        : "input asset validation has warnings under --strict";
        markFailure(response, "validation_failed", message, static_cast<int>(ExitCode::Invalid));
    }
    return response;
}

Response inputDoctor(const Options& options) {
    hbn::editor::ProjectConfig project;
    bool projectFound = false;
    Response projectError;
    if (!loadOptionalProject(options, project, projectFound, projectError)) {
        return relabel(std::move(projectError), "input.doctor");
    }

    std::string overridesPath = options.value("overrides");
    if (!overridesPath.empty() && projectFound) {
        overridesPath = project.resolve(overridesPath);
    } else if (overridesPath.empty() && projectFound && !project.input.overrides.empty()) {
        overridesPath = project.resolve(project.input.overrides);
    }

    JsonValue checks = makeArray();
    const auto addCheck = [&checks](const char* name, const bool ok, const char* severity,
                                    const std::string& message) {
        JsonValue check = makeObject();
        addMember(check, "name", makeString(name));
        addMember(check, "ok", makeBool(ok));
        addMember(check, "severity", makeString(severity));
        addMember(check, "message", makeString(message));
        addElement(checks, std::move(check));
    };

    addCheck("backend", kInsysAvailable, kInsysAvailable ? "info" : "error",
             kInsysAvailable ? std::string{} : std::string{"insys backend is not compiled in"});

    ResolvedAsset resolved;
    Response assetError;
    const bool assetOk = loadResolvedAsset(options, false, resolved, assetError);
    const std::string requestedAsset = options.value("asset");
    const std::string assetPath =
        assetOk ? resolved.path : (requestedAsset.empty() ? "builtin" : requestedAsset);
    const std::string assetSource = assetOk ? resolved.source : "unavailable";
    addCheck("asset", assetOk, assetOk ? "info" : "error",
             assetOk ? std::string{} : "input asset is unavailable: " + assetPath);

    std::error_code code;
    const bool overridesExist =
        !overridesPath.empty() && std::filesystem::is_regular_file(overridesPath, code);
    addCheck("overrides", true, overridesExist ? "info" : "warning",
             overridesExist ? std::string{}
                            : std::string{"user overrides not found; defaults used"});

    const bool inputConfigured =
        projectFound && (!project.input.asset.empty() || !project.input.cooked.empty() ||
                         !project.input.overrides.empty() || project.input.players != 1 ||
                         !project.input.backends.rawInput || !project.input.backends.xinput ||
                         !project.input.backends.hid || project.input.defaultMap != "Player");
    addCheck("project", true, projectFound ? "info" : "warning",
             projectFound ? (inputConfigured ? std::string{"project input is configured"}
                                             : std::string{"project has no input configuration"})
                          : std::string{"no project; explicit or builtin asset is used"});

    JsonValue asset = makeObject();
    addMember(asset, "path", makeString(assetPath));
    addMember(asset, "exists", makeBool(assetOk));
    addMember(asset, "source", makeString(assetSource));

    JsonValue projectValue = makeObject();
    addMember(projectValue, "inputConfigured", makeBool(inputConfigured));

    bool focusAvailable = false;
    bool focused = false;
    bool uiCapturesPointer = false;
    bool uiCapturesKeyboard = false;
    bool uiCapturesText = false;
#if defined(HBN_CLI_HAS_INSYS) && HBN_CLI_HAS_INSYS
    hbn::InputService focusProbe;
    hbn::InputConfig focusConfig;
    focusConfig.enableInHeadless = true;
    focusConfig.requireActionAsset = false;
    focusConfig.actionAssetPath = assetOk ? resolved.path : std::string{};
    focusConfig.bindingOverridesPath = overridesPath;
    std::string focusError;
    focusAvailable = focusProbe.initialize(focusConfig, nullptr, &focusError);
    if (focusAvailable) {
        focused = focusProbe.focused();
        uiCapturesPointer = focusProbe.uiCapturesPointer();
        uiCapturesKeyboard = focusProbe.uiCapturesKeyboard();
        uiCapturesText = focusProbe.uiCapturesText();
    }
#endif

    JsonValue focus = makeObject();
    addMember(focus, "available", makeBool(focusAvailable));
    addMember(focus, "focused", makeBool(focused));
    addMember(focus, "uiCapturesPointer", makeBool(uiCapturesPointer));
    addMember(focus, "uiCapturesKeyboard", makeBool(uiCapturesKeyboard));
    addMember(focus, "uiCapturesText", makeBool(uiCapturesText));
    JsonValue result = makeObject();
    addMember(result, "insys", makeBool(kInsysAvailable));
    addMember(result, "rawInput", makeBool(kRawInputAvailable));
    addMember(result, "xinput", makeBool(kXInputAvailable));
    addMember(result, "hid", makeBool(kHidAvailable));
    addMember(result, "asset", std::move(asset));
    addMember(result, "project", std::move(projectValue));
    addMember(result, "focus", std::move(focus));
    addMember(result, "checks", std::move(checks));
    addMember(result, "writes", makeBool(false));

    Response response = success("input.doctor", std::move(result), "input doctor");
    if (!kInsysAvailable) {
        markFailure(response, "environment_unavailable", "insys input backend is unavailable",
                    static_cast<int>(ExitCode::Environment));
    } else if (!assetOk) {
        markFailure(response, "asset_unavailable", "input asset is unavailable",
                    static_cast<int>(ExitCode::Environment));
    }
    return response;
}

} // namespace

Response runInput(const Options& options) {
    if (options.positionals.size() < 2U || options.positionals[1].empty()) {
        return failure("input", "usage",
                       "usage: hobi_cli input "
                       "actions|bindings|validate|bake|overrides|rebind|reset|doctor|schema",
                       static_cast<int>(ExitCode::Usage));
    }

    const std::string& subcommand = options.positionals[1];
    const std::string command = "input." + subcommand;
    if (!isInputCommand(subcommand)) {
        return failure(command, "unknown_command", "unknown input command: " + subcommand,
                       static_cast<int>(ExitCode::Usage));
    }

    if (subcommand == "actions") {
        return inputActions(options);
    }
    if (subcommand == "bindings") {
        return inputBindings(options);
    }
    if (subcommand == "validate") {
        return inputValidate(options);
    }
    if (subcommand == "bake") {
        return inputBake(options);
    }
    if (subcommand == "overrides") {
        return inputOverrides(options);
    }
    if (subcommand == "rebind") {
        return inputRebind(options);
    }
    if (subcommand == "reset") {
        return inputReset(options);
    }
    if (subcommand == "doctor") {
        return inputDoctor(options);
    }

    return failure(command, "not_implemented",
                   "input command is not implemented yet: " + subcommand,
                   static_cast<int>(ExitCode::Runtime));
}

} // namespace hobi::cli
