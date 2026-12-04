#include <hbn/editor/editor_project.hpp>

#include <hbn/platform/platform.hpp>

#include <cmath>
#include <filesystem>
#include <system_error>
#include <utility>
#include <vector>

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)
#include <parcel/assets/json.hpp>
#endif

namespace hbn::editor {
namespace {

void setError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)
void clearError(std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
}
#endif

std::string absolutePath(const std::string_view path) {
    const std::filesystem::path input{std::string(path)};
    std::error_code error;
    const std::filesystem::path result = std::filesystem::absolute(input, error);
    return (error ? input : result).lexically_normal().string();
}

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)

bool isAbsolutePath(const std::string_view path) {
    const std::filesystem::path value{std::string(path)};
    return value.is_absolute() || value.has_root_name() || value.has_root_directory();
}

bool validateRelativePath(const std::string& value, const std::string_view field,
                          std::string* error) {
    if (value.empty() || !isAbsolutePath(value)) {
        return true;
    }
    setError(error, std::string(field) + " must be project-relative: " + value);
    return false;
}

std::string readText(const std::vector<std::byte>& bytes) {
    if (bytes.empty()) {
        return {};
    }
    return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

std::vector<std::byte> toBytes(const std::string_view text) {
    std::vector<std::byte> bytes;
    bytes.reserve(text.size());
    for (const char value : text) {
        bytes.push_back(static_cast<std::byte>(value));
    }
    return bytes;
}

bool createParentDirectories(platform::IFileSystem& files, const std::string_view path,
                             std::string* error) {
    const std::filesystem::path parent = std::filesystem::path{std::string(path)}.parent_path();
    if (parent.empty()) {
        return true;
    }
    const auto created = files.createDirectories(parent.string());
    if (!created) {
        setError(error, created.error());
        return false;
    }
    return true;
}

using JsonValue = parcel::assets::JsonValue;

JsonValue makeString(std::string value) {
    JsonValue result;
    result.type = parcel::assets::JsonType::String;
    result.string_value = std::move(value);
    return result;
}

JsonValue makeNumber(const double value) {
    JsonValue result;
    result.type = parcel::assets::JsonType::Number;
    result.number_value = value;
    return result;
}

JsonValue makeBool(const bool value) {
    JsonValue result;
    result.type = parcel::assets::JsonType::Bool;
    result.bool_value = value;
    return result;
}

JsonValue makeObject() {
    JsonValue result;
    result.type = parcel::assets::JsonType::Object;
    return result;
}

JsonValue makeArray() {
    JsonValue result;
    result.type = parcel::assets::JsonType::Array;
    return result;
}

void addMember(JsonValue& object, std::string key, JsonValue value) {
    object.object_value.emplace_back(std::move(key), std::move(value));
}

bool readString(const JsonValue& object, const std::string_view key, std::string& out,
                const bool required, const std::string_view field, std::string* error) {
    const JsonValue* value = object.Find(key);
    if (value == nullptr) {
        if (required) {
            setError(error, "missing required field: " + std::string(field));
            return false;
        }
        return true;
    }
    if (!value->IsString()) {
        setError(error, std::string(field) + " must be a string");
        return false;
    }
    if (required && value->string_value.empty()) {
        setError(error, std::string(field) + " must not be empty");
        return false;
    }
    out = value->string_value;
    return true;
}

bool readInt(const JsonValue& object, const std::string_view key, int& out, const bool required,
             const int minimum, const int maximum, const std::string_view field,
             std::string* error) {
    const JsonValue* value = object.Find(key);
    if (value == nullptr) {
        if (required) {
            setError(error, "missing required field: " + std::string(field));
            return false;
        }
        return true;
    }
    if (!value->IsNumber() || !std::isfinite(value->number_value) ||
        std::floor(value->number_value) != value->number_value ||
        value->number_value < static_cast<double>(minimum) ||
        value->number_value > static_cast<double>(maximum)) {
        setError(error, std::string(field) + " must be an integer in [" + std::to_string(minimum) +
                            ", " + std::to_string(maximum) + "]");
        return false;
    }
    out = static_cast<int>(value->number_value);
    return true;
}

bool readBool(const JsonValue& object, const std::string_view key, bool& out, const bool required,
              const std::string_view field, std::string* error) {
    const JsonValue* value = object.Find(key);
    if (value == nullptr) {
        if (required) {
            setError(error, "missing required field: " + std::string(field));
            return false;
        }
        return true;
    }
    if (!value->IsBool()) {
        setError(error, std::string(field) + " must be a boolean");
        return false;
    }
    out = value->bool_value;
    return true;
}

bool readNumber(const JsonValue& object, const std::string_view key, double& out,
                const bool required, const double minimum, const double maximum,
                const std::string_view field, std::string* error) {
    const JsonValue* value = object.Find(key);
    if (value == nullptr) {
        if (required) {
            setError(error, "missing required field: " + std::string(field));
            return false;
        }
        return true;
    }
    if (!value->IsNumber() || !std::isfinite(value->number_value) ||
        value->number_value < minimum || value->number_value > maximum) {
        setError(error, std::string(field) + " must be a finite number in [" +
                            std::to_string(minimum) + ", " + std::to_string(maximum) + "]");
        return false;
    }
    out = value->number_value;
    return true;
}

bool readObject(const JsonValue& object, const std::string_view key, const JsonValue*& out,
                const bool required, const std::string_view field, std::string* error) {
    const JsonValue* value = object.Find(key);
    if (value == nullptr) {
        out = nullptr;
        if (required) {
            setError(error, "missing required field: " + std::string(field));
            return false;
        }
        return true;
    }
    if (!value->IsObject()) {
        setError(error, std::string(field) + " must be an object");
        return false;
    }
    out = value;
    return true;
}

bool readStringArray(const JsonValue& object, const std::string_view key,
                     const std::string_view field, std::vector<std::string>& out,
                     std::string* error) {
    const JsonValue* value = object.Find(key);
    if (value == nullptr) {
        return true;
    }
    if (!value->IsArray()) {
        setError(error, std::string(field) + " must be an array");
        return false;
    }
    out.clear();
    out.reserve(value->array_value.size());
    for (std::size_t index = 0; index < value->array_value.size(); ++index) {
        const JsonValue& item = value->array_value[index];
        const std::string itemField = std::string(field) + "[" + std::to_string(index) + "]";
        if (!item.IsString() || item.string_value.empty()) {
            setError(error, itemField + " must be a non-empty string");
            return false;
        }
        out.push_back(item.string_value);
    }
    return true;
}

bool readVariantGroups(const JsonValue& object,
                       std::map<std::string, std::vector<std::string>>& out, std::string* error) {
    const JsonValue* groups = object.Find("variantGroups");
    if (groups == nullptr) {
        return true;
    }
    if (!groups->IsObject()) {
        setError(error, "assets.variantGroups must be an object");
        return false;
    }
    for (const auto& [name, value] : groups->object_value) {
        if (name.empty()) {
            setError(error, "assets.variantGroups group name must not be empty");
            return false;
        }
        if (out.contains(name)) {
            setError(error, "duplicate assets.variantGroups entry: " + name);
            return false;
        }
        if (!value.IsArray()) {
            setError(error, "assets.variantGroups." + name + " must be an array");
            return false;
        }
        std::vector<std::string> members;
        members.reserve(value.array_value.size());
        for (std::size_t index = 0; index < value.array_value.size(); ++index) {
            const JsonValue& item = value.array_value[index];
            const std::string itemField =
                "assets.variantGroups." + name + "[" + std::to_string(index) + "]";
            if (!item.IsString() || item.string_value.empty()) {
                setError(error, itemField + " must be a non-empty string");
                return false;
            }
            members.push_back(item.string_value);
        }
        out.emplace(name, std::move(members));
    }
    return true;
}

bool isValidVariantName(const std::string_view name) {
    if (name.empty() || name.size() > 64) {
        return false;
    }
    for (const char value : name) {
        const bool alpha = (value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z');
        const bool digit = value >= '0' && value <= '9';
        if (!alpha && !digit && value != '_' && value != '.' && value != '-') {
            return false;
        }
    }
    return true;
}

bool validateVariants(const ProjectAssetsConfig& assets, std::string* error) {
    for (std::size_t index = 0; index < assets.variants.size(); ++index) {
        const std::string& name = assets.variants[index];
        const std::string field = "assets.variants[" + std::to_string(index) + "]";
        if (!isValidVariantName(name)) {
            setError(error, field + " must match [A-Za-z0-9_.-]{1,64}");
            return false;
        }
        for (std::size_t previous = 0; previous < index; ++previous) {
            if (assets.variants[previous] == name) {
                setError(error, "duplicate variant name: " + name);
                return false;
            }
        }
    }
    return true;
}

bool validateVariantGroups(const ProjectAssetsConfig& assets, std::string* error) {
    for (const auto& [name, members] : assets.variantGroups) {
        if (name.empty()) {
            setError(error, "assets.variantGroups group name must not be empty");
            return false;
        }
        if (members.empty()) {
            setError(error, "assets.variantGroups." + name + " must not be empty");
            return false;
        }
        for (std::size_t index = 0; index < members.size(); ++index) {
            const std::string field =
                "assets.variantGroups." + name + "[" + std::to_string(index) + "]";
            if (members[index].empty()) {
                setError(error, field + " must not be empty");
                return false;
            }
            if (!validateRelativePath(members[index], field, error)) {
                return false;
            }
            for (std::size_t previous = 0; previous < index; ++previous) {
                if (members[previous] == members[index]) {
                    setError(error,
                             "duplicate asset in variant group " + name + ": " + members[index]);
                    return false;
                }
            }
        }
    }
    return true;
}

bool validateProjectInput(const ProjectConfig& config, std::string* error) {
    if (config.input.players < 1 || config.input.players > 64) {
        setError(error, "input.players must be an integer in [1, 64]");
        return false;
    }
    if (config.input.defaultMap.empty()) {
        setError(error, "input.defaultMap must not be empty");
        return false;
    }
    return true;
}

bool validateProjectPaths(const ProjectConfig& config, std::string* error) {
    return validateRelativePath(config.scene, "scene", error) &&
           validateRelativePath(config.assets.source, "assets.source", error) &&
           validateRelativePath(config.assets.cooked, "assets.cooked", error) &&
           validateRelativePath(config.assets.database, "assets.database", error) &&
           validateRelativePath(config.assets.root, "assets.root", error) &&
           validateRelativePath(config.assets.packConfig, "assets.packConfig", error) &&
           validateRelativePath(config.assets.importRules, "assets.importRules", error) &&
           validateVariants(config.assets, error) && validateVariantGroups(config.assets, error) &&
           validateRelativePath(config.scripts.project, "scripts.project", error) &&
           validateRelativePath(config.scripts.output, "scripts.output", error) &&
           validateRelativePath(config.scripts.assembly, "scripts.assembly", error) &&
           validateRelativePath(config.scripts.runtimeConfig, "scripts.runtimeConfig", error) &&
           validateRelativePath(config.scripts.bootstrap, "scripts.bootstrap", error) &&
           validateRelativePath(config.input.asset, "input.asset", error) &&
           validateRelativePath(config.input.cooked, "input.cooked", error) &&
           validateRelativePath(config.input.overrides, "input.overrides", error) &&
           validateRelativePath(config.package.output, "package.output", error) &&
           validateRelativePath(config.parcel.importConfig.shaderManifest,
                                "parcel.import.shaderManifest", error) &&
           validateRelativePath(config.parcel.packConfig.config, "parcel.pack.config", error) &&
           validateRelativePath(config.engine.toolchain, "engine.toolchain", error);
}

bool parseProject(const JsonValue& root, ProjectConfig& config, std::string* error) {
    if (!root.IsObject()) {
        setError(error, "project config root must be an object");
        return false;
    }

    if (!readInt(root, "schema", config.schema, true, 0, 1000000, "schema", error)) {
        return false;
    }
    if (config.schema != 1) {
        setError(error,
                 "unsupported project schema " + std::to_string(config.schema) + "; expected 1");
        return false;
    }
    if (!readString(root, "name", config.name, true, "name", error) ||
        !readString(root, "version", config.version, false, "version", error) ||
        !readString(root, "scene", config.scene, true, "scene", error)) {
        return false;
    }

    const JsonValue* assets = nullptr;
    if (!readObject(root, "assets", assets, false, "assets", error)) {
        return false;
    }
    if (assets != nullptr) {
        if (!readString(*assets, "source", config.assets.source, true, "assets.source", error) ||
            !readString(*assets, "cooked", config.assets.cooked, false, "assets.cooked", error) ||
            !readString(*assets, "database", config.assets.database, false, "assets.database",
                        error) ||
            !readString(*assets, "root", config.assets.root, false, "assets.root", error) ||
            !readString(*assets, "package", config.assets.package, false, "assets.package",
                        error) ||
            !readString(*assets, "version", config.assets.version, false, "assets.version",
                        error) ||
            !readString(*assets, "packConfig", config.assets.packConfig, false, "assets.packConfig",
                        error) ||
            !readString(*assets, "importRules", config.assets.importRules, false,
                        "assets.importRules", error) ||
            !readStringArray(*assets, "variants", "assets.variants", config.assets.variants,
                             error) ||
            !readVariantGroups(*assets, config.assets.variantGroups, error)) {
            return false;
        }
    }

    const JsonValue* scripts = nullptr;
    if (!readObject(root, "scripts", scripts, false, "scripts", error)) {
        return false;
    }
    if (scripts != nullptr) {
        if (!readString(*scripts, "project", config.scripts.project, false, "scripts.project",
                        error) ||
            !readString(*scripts, "output", config.scripts.output, false, "scripts.output",
                        error) ||
            !readString(*scripts, "assembly", config.scripts.assembly, false, "scripts.assembly",
                        error) ||
            !readString(*scripts, "runtimeConfig", config.scripts.runtimeConfig, false,
                        "scripts.runtimeConfig", error) ||
            !readString(*scripts, "bootstrap", config.scripts.bootstrap, false, "scripts.bootstrap",
                        error)) {
            return false;
        }
    }

    const JsonValue* input = nullptr;
    if (!readObject(root, "input", input, false, "input", error)) {
        return false;
    }
    if (input != nullptr) {
        if (!readString(*input, "asset", config.input.asset, false, "input.asset", error) ||
            !readString(*input, "cooked", config.input.cooked, false, "input.cooked", error) ||
            !readString(*input, "overrides", config.input.overrides, false, "input.overrides",
                        error) ||
            !readInt(*input, "players", config.input.players, false, 1, 64, "input.players",
                     error) ||
            !readString(*input, "defaultMap", config.input.defaultMap, false, "input.defaultMap",
                        error)) {
            return false;
        }

        const JsonValue* backends = nullptr;
        if (!readObject(*input, "backends", backends, false, "input.backends", error)) {
            return false;
        }
        if (backends != nullptr && (!readBool(*backends, "rawInput", config.input.backends.rawInput,
                                              false, "input.backends.rawInput", error) ||
                                    !readBool(*backends, "xinput", config.input.backends.xinput,
                                              false, "input.backends.xinput", error) ||
                                    !readBool(*backends, "hid", config.input.backends.hid, false,
                                              "input.backends.hid", error))) {
            return false;
        }
    }

    const JsonValue* run = nullptr;
    if (!readObject(root, "run", run, false, "run", error)) {
        return false;
    }
    if (run != nullptr) {
        if (!readInt(*run, "frames", config.run.frames, false, 1, 10000000, "run.frames", error) ||
            !readInt(*run, "width", config.run.width, false, 1, 32768, "run.width", error) ||
            !readInt(*run, "height", config.run.height, false, 1, 32768, "run.height", error) ||
            !readNumber(*run, "fixedDelta", config.run.fixedDelta, false, 0.000001, 10.0,
                        "run.fixedDelta", error)) {
            return false;
        }
    }

    const JsonValue* package = nullptr;
    if (!readObject(root, "package", package, false, "package", error)) {
        return false;
    }
    if (package != nullptr &&
        !readString(*package, "output", config.package.output, false, "package.output", error)) {
        return false;
    }

    const JsonValue* parcel = nullptr;
    if (!readObject(root, "parcel", parcel, false, "parcel", error)) {
        return false;
    }
    if (parcel != nullptr) {
        const JsonValue* importConfig = nullptr;
        if (!readObject(*parcel, "import", importConfig, false, "parcel.import", error)) {
            return false;
        }
        if (importConfig != nullptr) {
            if (!readString(*importConfig, "target", config.parcel.importConfig.target, false,
                            "parcel.import.target", error) ||
                !readInt(*importConfig, "jobs", config.parcel.importConfig.jobs, false, 0, 1024,
                         "parcel.import.jobs", error) ||
                !readString(*importConfig, "shaderManifest",
                            config.parcel.importConfig.shaderManifest, false,
                            "parcel.import.shaderManifest", error)) {
                return false;
            }
        }
        const JsonValue* pack = nullptr;
        if (!readObject(*parcel, "pack", pack, false, "parcel.pack", error)) {
            return false;
        }
        if (pack != nullptr && !readString(*pack, "config", config.parcel.packConfig.config, false,
                                           "parcel.pack.config", error)) {
            return false;
        }
    }

    const JsonValue* engine = nullptr;
    if (!readObject(root, "engine", engine, false, "engine", error)) {
        return false;
    }
    if (engine != nullptr && !readString(*engine, "toolchain", config.engine.toolchain, false,
                                         "engine.toolchain", error)) {
        return false;
    }

    if (!validateProjectInput(config, error) || !validateProjectPaths(config, error)) {
        return false;
    }

    if (config.assets.package.empty()) {
        config.assets.package = "game";
    }
    if (config.assets.version.empty()) {
        config.assets.version = config.version;
    }
    return true;
}

bool parseToolchain(const JsonValue& root, ToolchainConfig& config, std::string* error) {
    if (!root.IsObject()) {
        setError(error, "toolchain config root must be an object");
        return false;
    }
    if (!readInt(root, "schema", config.schema, true, 0, 1000000, "schema", error)) {
        return false;
    }
    if (config.schema != 1) {
        setError(error,
                 "unsupported toolchain schema " + std::to_string(config.schema) + "; expected 1");
        return false;
    }
    if (!readString(root, "engineVersion", config.engineVersion, true, "engineVersion", error) ||
        !readString(root, "buildDir", config.buildDir, true, "buildDir", error) ||
        !readString(root, "game", config.game, true, "game", error) ||
        !readString(root, "packager", config.packager, false, "packager", error) ||
        !readString(root, "editor", config.editor, false, "editor", error) ||
        !readString(root, "renderer", config.renderer, false, "renderer", error)) {
        return false;
    }
    if (config.renderer.empty()) {
        config.renderer = "ecs";
    }
    if (config.renderer != "ecs" && config.renderer != "hdrp" && config.renderer != "stub") {
        setError(error, "unsupported toolchain renderer '" + config.renderer +
                            "'; expected ecs, hdrp, or stub");
        return false;
    }

    const JsonValue* scripting = nullptr;
    if (!readObject(root, "scripting", scripting, false, "scripting", error)) {
        return false;
    }
    if (scripting != nullptr &&
        (!readString(*scripting, "bootstrap", config.scripting.bootstrap, false,
                     "scripting.bootstrap", error) ||
         !readString(*scripting, "runtimeConfig", config.scripting.runtimeConfig, false,
                     "scripting.runtimeConfig", error))) {
        return false;
    }
    if (config.scripting.bootstrap.empty() != config.scripting.runtimeConfig.empty()) {
        setError(error, "scripting.bootstrap and scripting.runtimeConfig must be configured "
                        "together");
        return false;
    }
    return true;
}

bool hasInputConfig(const ProjectConfig& config) {
    return !config.input.asset.empty() || !config.input.cooked.empty() ||
           !config.input.overrides.empty() || config.input.players != 1 ||
           !config.input.backends.rawInput || !config.input.backends.xinput ||
           !config.input.backends.hid || config.input.defaultMap != "Player";
}

JsonValue projectJson(const ProjectConfig& config) {
    JsonValue root = makeObject();
    addMember(root, "schema", makeNumber(config.schema));
    addMember(root, "name", makeString(config.name));
    addMember(root, "version", makeString(config.version));
    addMember(root, "scene", makeString(config.scene));

    ProjectAssetsConfig assets = config.assets;
    if (assets.package.empty()) {
        assets.package = "game";
    }
    if (assets.version.empty()) {
        assets.version = config.version;
    }
    JsonValue assetsValue = makeObject();
    addMember(assetsValue, "source", makeString(assets.source));
    addMember(assetsValue, "cooked", makeString(assets.cooked));
    addMember(assetsValue, "database", makeString(assets.database));
    if (!assets.root.empty()) {
        addMember(assetsValue, "root", makeString(assets.root));
    }
    addMember(assetsValue, "package", makeString(assets.package));
    addMember(assetsValue, "version", makeString(assets.version));
    addMember(assetsValue, "packConfig", makeString(assets.packConfig));
    if (!assets.importRules.empty()) {
        addMember(assetsValue, "importRules", makeString(assets.importRules));
    }
    if (!assets.variants.empty()) {
        JsonValue variantsValue = makeArray();
        variantsValue.array_value.reserve(assets.variants.size());
        for (const std::string& name : assets.variants) {
            variantsValue.array_value.push_back(makeString(name));
        }
        addMember(assetsValue, "variants", std::move(variantsValue));
    }
    if (!assets.variantGroups.empty()) {
        JsonValue groupsValue = makeObject();
        for (const auto& [name, members] : assets.variantGroups) {
            JsonValue membersValue = makeArray();
            membersValue.array_value.reserve(members.size());
            for (const std::string& member : members) {
                membersValue.array_value.push_back(makeString(member));
            }
            addMember(groupsValue, name, std::move(membersValue));
        }
        addMember(assetsValue, "variantGroups", std::move(groupsValue));
    }
    addMember(root, "assets", std::move(assetsValue));

    if (!config.scripts.project.empty() || !config.scripts.output.empty() ||
        !config.scripts.assembly.empty() || !config.scripts.runtimeConfig.empty() ||
        !config.scripts.bootstrap.empty()) {
        JsonValue scriptsValue = makeObject();
        addMember(scriptsValue, "project", makeString(config.scripts.project));
        addMember(scriptsValue, "output", makeString(config.scripts.output));
        addMember(scriptsValue, "assembly", makeString(config.scripts.assembly));
        addMember(scriptsValue, "runtimeConfig", makeString(config.scripts.runtimeConfig));
        addMember(scriptsValue, "bootstrap", makeString(config.scripts.bootstrap));
        addMember(root, "scripts", std::move(scriptsValue));
    }

    if (hasInputConfig(config)) {
        JsonValue inputValue = makeObject();
        if (!config.input.asset.empty()) {
            addMember(inputValue, "asset", makeString(config.input.asset));
        }
        if (!config.input.cooked.empty()) {
            addMember(inputValue, "cooked", makeString(config.input.cooked));
        }
        if (!config.input.overrides.empty()) {
            addMember(inputValue, "overrides", makeString(config.input.overrides));
        }
        addMember(inputValue, "players", makeNumber(config.input.players));
        JsonValue backendsValue = makeObject();
        addMember(backendsValue, "rawInput", makeBool(config.input.backends.rawInput));
        addMember(backendsValue, "xinput", makeBool(config.input.backends.xinput));
        addMember(backendsValue, "hid", makeBool(config.input.backends.hid));
        addMember(inputValue, "backends", std::move(backendsValue));
        addMember(inputValue, "defaultMap", makeString(config.input.defaultMap));
        addMember(root, "input", std::move(inputValue));
    }

    JsonValue runValue = makeObject();
    addMember(runValue, "frames", makeNumber(config.run.frames));
    addMember(runValue, "width", makeNumber(config.run.width));
    addMember(runValue, "height", makeNumber(config.run.height));
    addMember(runValue, "fixedDelta", makeNumber(config.run.fixedDelta));
    addMember(root, "run", std::move(runValue));

    JsonValue packageValue = makeObject();
    addMember(packageValue, "output", makeString(config.package.output));
    addMember(root, "package", std::move(packageValue));

    JsonValue parcelValue = makeObject();
    JsonValue importValue = makeObject();
    addMember(importValue, "target", makeString(config.parcel.importConfig.target));
    addMember(importValue, "jobs", makeNumber(config.parcel.importConfig.jobs));
    addMember(importValue, "shaderManifest", makeString(config.parcel.importConfig.shaderManifest));
    addMember(parcelValue, "import", std::move(importValue));
    JsonValue packValue = makeObject();
    addMember(packValue, "config", makeString(config.parcel.packConfig.config));
    addMember(parcelValue, "pack", std::move(packValue));
    addMember(root, "parcel", std::move(parcelValue));

    if (!config.engine.toolchain.empty()) {
        JsonValue engineValue = makeObject();
        addMember(engineValue, "toolchain", makeString(config.engine.toolchain));
        addMember(root, "engine", std::move(engineValue));
    }

    return root;
}

#endif

} // namespace

bool ProjectDoctorReport::ok() const noexcept { return errors.empty(); }

bool ProjectConfig::load(const std::string_view path, std::string* error) {
    const auto files = platform::createFileSystem();
    if (files == nullptr) {
        setError(error, "failed to create file system");
        return false;
    }
    return load(path, *files, error);
}

bool ProjectConfig::load(const std::string_view path, platform::IFileSystem& files,
                         std::string* error) {
#if defined(HBN_EDITOR_HAS_PARCEL_JSON)
    if (path.empty()) {
        setError(error, "project file path is empty");
        return false;
    }
    std::filesystem::path projectPath{std::string(path)};
    std::error_code fsError;
    if (std::filesystem::is_directory(projectPath, fsError)) {
        projectPath /= "hobi.project.json";
    }
    auto bytes = files.readFile(projectPath.string());
    if (!bytes) {
        setError(error, bytes.error());
        return false;
    }
    auto parsed = parcel::assets::ParseJson(readText(bytes.value()));
    if (!parsed) {
        setError(error, parsed.GetError().ToString());
        return false;
    }

    ProjectConfig candidate;
    if (!parseProject(parsed.Value(), candidate, error)) {
        return false;
    }
    candidate.projectFile = absolutePath(projectPath.string());
    candidate.projectRoot =
        std::filesystem::path(candidate.projectFile).parent_path().lexically_normal().string();
    *this = std::move(candidate);
    clearError(error);
    return true;
#else
    (void)path;
    (void)files;
    setError(error, "Parcel JSON support is unavailable");
    return false;
#endif
}

bool ProjectConfig::save(const std::string_view path, std::string* error) {
    const auto files = platform::createFileSystem();
    if (files == nullptr) {
        setError(error, "failed to create file system");
        return false;
    }
    return save(path, *files, error);
}

bool ProjectConfig::save(const std::string_view path, platform::IFileSystem& files,
                         std::string* error) {
#if defined(HBN_EDITOR_HAS_PARCEL_JSON)
    if (path.empty()) {
        setError(error, "project file path is empty");
        return false;
    }
    if (schema != 1) {
        setError(error, "unsupported project schema " + std::to_string(schema) + "; expected 1");
        return false;
    }
    if (name.empty() || scene.empty() || assets.source.empty()) {
        setError(error, "project requires non-empty name, scene, and assets.source");
        return false;
    }
    if (!validateProjectInput(*this, error) || !validateProjectPaths(*this, error)) {
        return false;
    }
    if (!createParentDirectories(files, path, error)) {
        return false;
    }

    const std::string text = parcel::assets::SerializeJson(projectJson(*this), true) + "\n";
    const std::vector<std::byte> bytes = toBytes(text);
    const auto written = files.writeFile(path, bytes);
    if (!written) {
        setError(error, written.error());
        return false;
    }

    if (assets.package.empty()) {
        assets.package = "game";
    }
    if (assets.version.empty()) {
        assets.version = version;
    }
    projectFile = absolutePath(path);
    projectRoot = std::filesystem::path(projectFile).parent_path().lexically_normal().string();
    clearError(error);
    return true;
#else
    (void)path;
    (void)files;
    setError(error, "Parcel JSON support is unavailable");
    return false;
#endif
}

std::string ProjectConfig::resolve(const std::string_view path) const {
    if (path.empty()) {
        return {};
    }
    const std::filesystem::path value{std::string(path)};
    if (value.is_absolute() || value.has_root_name() || value.has_root_directory()) {
        return value.lexically_normal().string();
    }
    if (projectRoot.empty()) {
        return value.lexically_normal().string();
    }
    return (std::filesystem::path(projectRoot) / value).lexically_normal().string();
}

ProjectDoctorReport ProjectConfig::doctor(const ToolchainConfig* toolchain) const {
    ProjectDoctorReport report;

    const auto addCheck = [&](std::string field, const std::string_view value, const bool required,
                              const bool directory) {
        const std::string resolved = resolve(value);
        bool exists = false;
        if (!resolved.empty()) {
            std::error_code error;
            exists = directory ? std::filesystem::is_directory(resolved, error)
                               : std::filesystem::exists(resolved, error);
            if (error) {
                exists = false;
            }
        }
        report.checks.push_back(ProjectDoctorCheck{std::move(field), resolved, exists, required});
        if (required && !exists) {
            report.errors.push_back("missing " + report.checks.back().field + ": " +
                                    report.checks.back().path);
        }
    };

    addCheck("project", projectFile, true, false);
    addCheck("scene", scene, true, false);
    addCheck("assets.source", assets.source, true, true);
    addCheck("assets.packConfig", assets.packConfig, true, false);
    if (!assets.importRules.empty()) {
        addCheck("assets.importRules", assets.importRules, true, false);
    }
    for (const auto& [groupName, members] : assets.variantGroups) {
        for (std::size_t index = 0; index < members.size(); ++index) {
            addCheck("assets.variantGroups." + groupName + "[" + std::to_string(index) + "]",
                     members[index], true, false);
        }
    }
    addCheck("parcel.pack.config", parcel.packConfig.config, true, false);
    if (!scripts.project.empty()) {
        addCheck("scripts.project", scripts.project, true, false);
    }
    if (!scripts.runtimeConfig.empty()) {
        addCheck("scripts.runtimeConfig", scripts.runtimeConfig, true, false);
    }
    if (!scripts.bootstrap.empty()) {
        addCheck("scripts.bootstrap", scripts.bootstrap, true, false);
    }
    if (!engine.toolchain.empty()) {
        addCheck("engine.toolchain", engine.toolchain, true, false);
    }
    if (!parcel.importConfig.shaderManifest.empty()) {
        addCheck("parcel.import.shaderManifest", parcel.importConfig.shaderManifest, true, false);
    }

    if (!assets.cooked.empty()) {
        addCheck("assets.cooked", assets.cooked, false, true);
    }
    if (!assets.database.empty()) {
        addCheck("assets.database", assets.database, false, false);
    }
    if (!assets.root.empty()) {
        addCheck("assets.root", assets.root, false, true);
    }
    if (!input.asset.empty()) {
        addCheck("input.asset", input.asset, input.cooked.empty(), false);
    }
    if (!input.cooked.empty()) {
        addCheck("input.cooked", input.cooked, false, false);
    }
    if (!input.overrides.empty()) {
        addCheck("input.overrides", input.overrides, false, false);
    }
    if (!scripts.output.empty()) {
        addCheck("scripts.output", scripts.output, false, true);
    }
    if (!scripts.assembly.empty()) {
        addCheck("scripts.assembly", scripts.assembly, false, false);
    }
    if (!package.output.empty()) {
        addCheck("package.output", package.output, false, true);
    }

    if (toolchain != nullptr) {
        if (!toolchain->buildDir.empty()) {
            addCheck("toolchain.buildDir", toolchain->buildDir, true, true);
        } else {
            report.errors.emplace_back("toolchain.buildDir is empty");
        }
        if (!toolchain->game.empty()) {
            addCheck("toolchain.game", toolchain->game, true, false);
        } else {
            report.errors.emplace_back("toolchain.game is empty");
        }
        if (!toolchain->packager.empty()) {
            addCheck("toolchain.packager", toolchain->packager, true, false);
        } else {
            report.errors.emplace_back("toolchain.packager is empty");
        }
        if (!toolchain->editor.empty()) {
            addCheck("toolchain.editor", toolchain->editor, false, false);
        }
        if (!toolchain->scripting.bootstrap.empty()) {
            addCheck("toolchain.scripting.bootstrap", toolchain->scripting.bootstrap, false, false);
        }
        if (!toolchain->scripting.runtimeConfig.empty()) {
            addCheck("toolchain.scripting.runtimeConfig", toolchain->scripting.runtimeConfig, false,
                     false);
        }
    }

    return report;
}

bool ToolchainConfig::load(const std::string_view path, std::string* error) {
    const auto files = platform::createFileSystem();
    if (files == nullptr) {
        setError(error, "failed to create file system");
        return false;
    }
    return load(path, *files, error);
}

bool ToolchainConfig::load(const std::string_view path, platform::IFileSystem& files,
                           std::string* error) {
#if defined(HBN_EDITOR_HAS_PARCEL_JSON)
    if (path.empty()) {
        setError(error, "toolchain file path is empty");
        return false;
    }
    auto bytes = files.readFile(path);
    if (!bytes) {
        setError(error, bytes.error());
        return false;
    }
    auto parsed = parcel::assets::ParseJson(readText(bytes.value()));
    if (!parsed) {
        setError(error, parsed.GetError().ToString());
        return false;
    }

    ToolchainConfig candidate;
    if (!parseToolchain(parsed.Value(), candidate, error)) {
        return false;
    }
    candidate.toolchainFile = absolutePath(path);
    *this = std::move(candidate);
    clearError(error);
    return true;
#else
    (void)path;
    (void)files;
    setError(error, "Parcel JSON support is unavailable");
    return false;
#endif
}

bool ToolchainConfig::discover(const std::string_view executablePath, ToolchainConfig& out,
                               std::string* error) {
    if (executablePath.empty()) {
        setError(error, "executable path is empty");
        return false;
    }
    const std::filesystem::path executable{absolutePath(executablePath)};
    const std::filesystem::path candidate = executable.parent_path() / "hobi_toolchain.json";
    return out.load(candidate.string(), error);
}

} // namespace hbn::editor
