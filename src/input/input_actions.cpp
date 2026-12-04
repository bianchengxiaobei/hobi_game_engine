#include <hbn/input/input_actions.hpp>

#include <algorithm>
#include <cctype>
#include <exception>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(HBN_HAS_INSYS) && HBN_HAS_INSYS
#include <insys/actions/action_asset.h>
#include <insys/actions/binding_override.h>
#include <insys/asset/asset_loader.h>
#include <insys/control_path.h>
#include <insys/guid.h>
#endif

namespace hbn {

namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

std::string lowerAscii(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (const char character : text) {
        result.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(character))));
    }
    return result;
}

std::string stripUtf8Bom(std::string_view text) {
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF) {
        return std::string(text.substr(3));
    }
    return std::string(text);
}

bool readFile(std::string_view path, std::string& out, std::string* error) {
    std::ifstream stream(std::string(path), std::ios::binary);
    if (!stream) {
        return fail(error, "cannot open input action asset '" + std::string(path) + "'");
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    if (stream.bad()) {
        return fail(error, "cannot read input action asset '" + std::string(path) + "'");
    }
    out = buffer.str();
    return true;
}

bool writeFile(std::string_view path, std::string_view bytes, std::string* error) {
    std::ofstream stream(std::string(path), std::ios::binary | std::ios::trunc);
    if (!stream) {
        return fail(error, "cannot write input action asset '" + std::string(path) + "'");
    }
    if (!bytes.empty()) {
        stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    }
    if (!stream) {
        return fail(error, "cannot write input action asset '" + std::string(path) + "'");
    }
    return true;
}

std::string extensionLower(std::string_view path) {
    const std::size_t dot = path.find_last_of('.');
    if (dot == std::string_view::npos) {
        return {};
    }
    return lowerAscii(path.substr(dot));
}

std::vector<std::string> splitGroups(std::string_view groups) {
    std::vector<std::string> result;
    std::size_t start = 0;
    while (start <= groups.size()) {
        const std::size_t end = groups.find(';', start);
        std::string_view token = groups.substr(
            start, end == std::string_view::npos ? std::string_view::npos : end - start);
        while (!token.empty() && std::isspace(static_cast<unsigned char>(token.front()))) {
            token.remove_prefix(1);
        }
        while (!token.empty() && std::isspace(static_cast<unsigned char>(token.back()))) {
            token.remove_suffix(1);
        }
        if (!token.empty()) {
            result.emplace_back(token);
        }
        if (end == std::string_view::npos) {
            break;
        }
        start = end + 1;
    }
    return result;
}

bool actionMatches(std::string_view filter, const std::string& mapName,
                   const std::string& actionName) {
    if (filter.empty()) {
        return true;
    }
    const std::size_t slash = filter.find('/');
    if (slash == std::string_view::npos) {
        return lowerAscii(filter) == lowerAscii(actionName);
    }
    if (lowerAscii(filter.substr(0, slash)) != lowerAscii(mapName)) {
        return false;
    }
    return lowerAscii(filter.substr(slash + 1)) == lowerAscii(actionName);
}

std::string bindingActionName(std::string_view action) {
    const std::size_t slash = action.find_last_of('/');
    return slash == std::string_view::npos ? std::string(action)
                                           : std::string(action.substr(slash + 1));
}

} // namespace

#if defined(HBN_HAS_INSYS) && HBN_HAS_INSYS

namespace {

InputActionType toPublicType(insys::ActionType type) {
    switch (type) {
    case insys::ActionType::Value:
        return InputActionType::Value;
    case insys::ActionType::PassThrough:
        return InputActionType::PassThrough;
    case insys::ActionType::Button:
    default:
        return InputActionType::Button;
    }
}

void addIssue(InputValidationReport& report, InputValidationIssue::Severity severity,
              std::string code, std::string path, std::string message) {
    report.issues.push_back({severity, std::move(code), std::move(path), std::move(message)});
}

bool isCompositePathValid(std::string_view path) { return !path.empty(); }

bool isControlPathValid(std::string_view path) {
    if (path.empty()) {
        return false;
    }
    const std::vector<insys::PathComponent> components = insys::parse_path(path);
    if (components.empty() || components.front().layout.empty()) {
        return false;
    }
    return true;
}

bool findBinding(insys::ActionAsset& asset, std::string_view action, std::string_view bindingId,
                 insys::ActionMap*& map, insys::Binding*& binding, std::string* error) {
    const insys::Guid id = insys::Guid::parse(bindingId);
    if (!id.valid()) {
        return fail(error, "invalid binding id '" + std::string(bindingId) + "'");
    }

    const std::string wantedAction = bindingActionName(action);
    for (insys::ActionMap& candidateMap : asset.maps) {
        if (!actionMatches(action, candidateMap.name, wantedAction)) {
            continue;
        }
        if (candidateMap.find_action(wantedAction) == nullptr) {
            continue;
        }
        for (insys::Binding& candidate : candidateMap.bindings) {
            if (candidate.id == id && lowerAscii(candidate.action) == lowerAscii(wantedAction)) {
                map = &candidateMap;
                binding = &candidate;
                return true;
            }
        }
    }
    return fail(error, "binding '" + std::string(bindingId) + "' was not found for action '" +
                           std::string(action) + "'");
}

} // namespace

struct InputActionAsset::Impl {
    std::unique_ptr<insys::ActionAsset> asset;
};

InputActionAsset::InputActionAsset() : impl_(std::make_unique<Impl>()) {}
InputActionAsset::~InputActionAsset() = default;
InputActionAsset::InputActionAsset(InputActionAsset&&) noexcept = default;
InputActionAsset& InputActionAsset::operator=(InputActionAsset&&) noexcept = default;

bool InputActionAsset::loadFromFile(std::string_view path, InputActionAsset& out,
                                    std::string* error) {
    std::string content;
    if (!readFile(path, content, error)) {
        return false;
    }

    const std::string extension = extensionLower(path);
    if (extension == ".insysb") {
        const std::span<const std::uint8_t> bytes(
            reinterpret_cast<const std::uint8_t*>(content.data()), content.size());
        return loadFromBinary(bytes, out, error);
    }
    if (extension == ".json") {
        return loadFromJson(content, out, error);
    }
    return fail(error, "unsupported input action asset extension '" + extension + "'");
}

bool InputActionAsset::loadFromJson(std::string_view json, InputActionAsset& out,
                                    std::string* error) {
    try {
        insys::ActionAsset loaded = insys::asset::AssetLoader::load_from_json(stripUtf8Bom(json));
        out.impl_ = std::make_unique<Impl>();
        out.impl_->asset = std::make_unique<insys::ActionAsset>(std::move(loaded));
        return true;
    } catch (const std::exception& exception) {
        return fail(error, exception.what());
    }
}

bool InputActionAsset::loadFromBinary(std::span<const std::uint8_t> bytes, InputActionAsset& out,
                                      std::string* error) {
    if (bytes.empty()) {
        return fail(error, "input action binary is empty");
    }
    try {
        const std::string_view binary(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        insys::ActionAsset loaded = insys::asset::AssetLoader::load_from_binary(binary);
        out.impl_ = std::make_unique<Impl>();
        out.impl_->asset = std::make_unique<insys::ActionAsset>(std::move(loaded));
        return true;
    } catch (const std::exception& exception) {
        return fail(error, exception.what());
    }
}

bool InputActionAsset::saveJson(std::string_view path, std::string* error) const {
    std::string json;
    if (!toJson(json, error)) {
        return false;
    }
    return writeFile(path, json, error);
}

bool InputActionAsset::saveBinary(std::string_view path, std::string* error) const {
    std::vector<std::uint8_t> bytes;
    if (!toBinary(bytes, error)) {
        return false;
    }
    if (bytes.empty()) {
        return fail(error, "input action binary is empty");
    }
    const std::string_view view(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    return writeFile(path, view, error);
}

bool InputActionAsset::toJson(std::string& out, std::string* error) const {
    if (!impl_ || !impl_->asset) {
        return fail(error, "input action asset is empty");
    }
    try {
        out = insys::asset::AssetLoader::to_json(*impl_->asset);
        return true;
    } catch (const std::exception& exception) {
        return fail(error, exception.what());
    }
}

bool InputActionAsset::toBinary(std::vector<std::uint8_t>& out, std::string* error) const {
    if (!impl_ || !impl_->asset) {
        return fail(error, "input action asset is empty");
    }
    try {
        const std::string binary = insys::asset::AssetLoader::to_binary(*impl_->asset);
        out.resize(binary.size());
        for (std::size_t index = 0; index < binary.size(); ++index) {
            out[index] = static_cast<std::uint8_t>(static_cast<unsigned char>(binary[index]));
        }
        return true;
    } catch (const std::exception& exception) {
        return fail(error, exception.what());
    }
}

std::string InputActionAsset::name() const {
    return impl_ != nullptr && impl_->asset != nullptr ? impl_->asset->name : std::string{};
}

std::vector<InputActionInfo> InputActionAsset::actions() const {
    std::vector<InputActionInfo> result;
    if (!impl_ || !impl_->asset) {
        return result;
    }
    for (const insys::ActionMap& map : impl_->asset->maps) {
        result.reserve(result.size() + map.actions.size());
        for (const insys::ActionDef& action : map.actions) {
            result.push_back(
                {map.name, action.name, toPublicType(action.type), action.expectedControlType});
        }
    }
    return result;
}

std::vector<InputBindingInfo> InputActionAsset::bindings(std::string_view action) const {
    std::vector<InputBindingInfo> result;
    if (!impl_ || !impl_->asset) {
        return result;
    }

    int index = 0;
    for (const insys::ActionMap& map : impl_->asset->maps) {
        for (const insys::Binding& binding : map.bindings) {
            InputBindingInfo info;
            info.map = map.name;
            info.action = bindingActionName(binding.action);
            info.id = binding.id.to_string();
            info.index = index++;
            info.path = std::string(binding.effective_path());
            info.defaultPath = binding.path;
            info.groups = binding.groups;
            info.processors = std::string(binding.effective_processors());
            info.interactions = std::string(binding.effective_interactions());
            info.composite = binding.isComposite;
            info.partOfComposite = binding.isPartOfComposite;

            if (actionMatches(action, map.name, info.action)) {
                result.push_back(std::move(info));
            }
        }
    }
    return result;
}

std::vector<InputControlSchemeInfo> InputActionAsset::schemes() const {
    std::vector<InputControlSchemeInfo> result;
    if (!impl_ || !impl_->asset) {
        return result;
    }
    result.reserve(impl_->asset->controlSchemes.size());
    for (const insys::ControlScheme& scheme : impl_->asset->controlSchemes) {
        result.push_back({scheme.name, scheme.bindingGroup, scheme.devices, scheme.isOptional});
    }
    return result;
}

InputValidationReport InputActionAsset::validate() const {
    InputValidationReport report;
    if (!impl_ || !impl_->asset) {
        addIssue(report, InputValidationIssue::Severity::Error, "asset.unavailable", {},
                 "input action asset is empty");
        return report;
    }

    if (impl_->asset->maps.empty()) {
        addIssue(report, InputValidationIssue::Severity::Warning, "asset.empty", {},
                 "asset has no action maps");
    }

    std::unordered_set<std::string> mapNames;
    std::unordered_set<std::string> schemeGroups;
    std::unordered_set<std::string> groupedBindings;
    for (std::size_t mapIndex = 0; mapIndex < impl_->asset->maps.size(); ++mapIndex) {
        const insys::ActionMap& map = impl_->asset->maps[mapIndex];
        const std::string mapPath = "maps[" + std::to_string(mapIndex) + "]";
        if (map.name.empty()) {
            addIssue(report, InputValidationIssue::Severity::Error, "map.name.empty", mapPath,
                     "action map name must not be empty");
        } else if (!mapNames.insert(lowerAscii(map.name)).second) {
            addIssue(report, InputValidationIssue::Severity::Error, "map.duplicate", mapPath,
                     "duplicate action map '" + map.name + "'");
        }

        std::unordered_set<std::string> actionNames;
        std::unordered_set<std::string> boundActions;
        for (std::size_t actionIndex = 0; actionIndex < map.actions.size(); ++actionIndex) {
            const insys::ActionDef& action = map.actions[actionIndex];
            const std::string actionPath =
                mapPath + ".actions[" + std::to_string(actionIndex) + "]";
            if (action.name.empty()) {
                addIssue(report, InputValidationIssue::Severity::Error, "action.name.empty",
                         actionPath, "action name must not be empty");
            } else if (!actionNames.insert(lowerAscii(action.name)).second) {
                addIssue(report, InputValidationIssue::Severity::Error, "action.duplicate",
                         actionPath, "duplicate action '" + action.name + "'");
            }
            if (action.type == insys::ActionType::Value && action.expectedControlType.empty()) {
                addIssue(report, InputValidationIssue::Severity::Warning,
                         "action.control_type.missing", actionPath,
                         "value action '" + action.name + "' has no expected control type");
            }
        }

        for (std::size_t bindingIndex = 0; bindingIndex < map.bindings.size(); ++bindingIndex) {
            const insys::Binding& binding = map.bindings[bindingIndex];
            const std::string bindingPath =
                mapPath + ".bindings[" + std::to_string(bindingIndex) + "]";
            const std::string actionName = bindingActionName(binding.action);
            if (actionName.empty()) {
                addIssue(report, InputValidationIssue::Severity::Error, "binding.action.empty",
                         bindingPath, "binding action must not be empty");
            } else {
                if (map.find_action(actionName) == nullptr) {
                    addIssue(report, InputValidationIssue::Severity::Error,
                             "binding.action.unknown", bindingPath,
                             "binding references unknown action '" + actionName + "'");
                }
                boundActions.insert(lowerAscii(actionName));
            }

            if (binding.isComposite) {
                if (!isCompositePathValid(binding.path)) {
                    addIssue(report, InputValidationIssue::Severity::Error,
                             "binding.composite.empty", bindingPath,
                             "composite binding path must not be empty");
                }
            } else if (!isControlPathValid(binding.effective_path())) {
                addIssue(report, InputValidationIssue::Severity::Error, "binding.path.invalid",
                         bindingPath, "binding path must be a control path with a layout");
            }

            for (const std::string& group : splitGroups(binding.groups)) {
                groupedBindings.insert(lowerAscii(group));
            }
        }

        for (std::size_t actionIndex = 0; actionIndex < map.actions.size(); ++actionIndex) {
            const insys::ActionDef& action = map.actions[actionIndex];
            if (!action.name.empty() &&
                boundActions.find(lowerAscii(action.name)) == boundActions.end()) {
                addIssue(report, InputValidationIssue::Severity::Warning, "action.unbound",
                         mapPath + ".actions[" + std::to_string(actionIndex) + "]",
                         "action '" + action.name + "' has no bindings");
            }
        }
    }

    for (std::size_t schemeIndex = 0; schemeIndex < impl_->asset->controlSchemes.size();
         ++schemeIndex) {
        const insys::ControlScheme& scheme = impl_->asset->controlSchemes[schemeIndex];
        const std::string schemePath = "schemes[" + std::to_string(schemeIndex) + "]";
        if (scheme.name.empty()) {
            addIssue(report, InputValidationIssue::Severity::Error, "scheme.name.empty", schemePath,
                     "control scheme name must not be empty");
        }
        if (scheme.bindingGroup.empty()) {
            addIssue(report, InputValidationIssue::Severity::Warning,
                     "scheme.binding_group.missing", schemePath,
                     "control scheme '" + scheme.name + "' has no binding group");
        } else {
            schemeGroups.insert(lowerAscii(scheme.bindingGroup));
        }
        if (scheme.devices.empty()) {
            addIssue(report, InputValidationIssue::Severity::Error, "scheme.devices.empty",
                     schemePath, "control scheme '" + scheme.name + "' has no devices");
        }
        for (std::size_t deviceIndex = 0; deviceIndex < scheme.devices.size(); ++deviceIndex) {
            if (scheme.devices[deviceIndex].empty()) {
                addIssue(report, InputValidationIssue::Severity::Error, "scheme.device.empty",
                         schemePath + ".devices[" + std::to_string(deviceIndex) + "]",
                         "control scheme device layout must not be empty");
            }
        }
    }

    if (!schemeGroups.empty() && !groupedBindings.empty()) {
        for (const std::string& group : schemeGroups) {
            if (groupedBindings.find(group) == groupedBindings.end()) {
                addIssue(report, InputValidationIssue::Severity::Warning,
                         "scheme.binding_group.unbound", "schemes",
                         "control scheme binding group '" + group +
                             "' has no matching binding group");
            }
        }
    }

    return report;
}

bool InputActionAsset::setBindingOverride(std::string_view action, std::string_view bindingId,
                                          std::string_view path, std::string* error) {
    if (!impl_ || !impl_->asset) {
        return fail(error, "input action asset is empty");
    }
    if (!isControlPathValid(path)) {
        return fail(error, "invalid binding override path '" + std::string(path) + "'");
    }

    insys::ActionMap* map = nullptr;
    insys::Binding* binding = nullptr;
    if (!findBinding(*impl_->asset, action, bindingId, map, binding, error)) {
        return false;
    }
    (void)map;
    binding->overridePath = std::string(path);
    binding->overrideProcessors.clear();
    binding->overrideInteractions.clear();
    return true;
}

bool InputActionAsset::setBindingOverride(std::string_view action, std::string_view bindingId,
                                          std::string_view path, std::string_view processors,
                                          std::string_view interactions, std::string* error) {
    if (!impl_ || !impl_->asset) {
        return fail(error, "input action asset is empty");
    }
    if (!isControlPathValid(path)) {
        return fail(error, "invalid binding override path '" + std::string(path) + "'");
    }

    insys::ActionMap* map = nullptr;
    insys::Binding* binding = nullptr;
    if (!findBinding(*impl_->asset, action, bindingId, map, binding, error)) {
        return false;
    }
    (void)map;
    binding->overridePath = std::string(path);
    binding->overrideProcessors = std::string(processors);
    binding->overrideInteractions = std::string(interactions);
    return true;
}

bool InputActionAsset::resetBindingOverride(std::string_view action, std::string_view bindingId,
                                            std::string* error) {
    if (!impl_ || !impl_->asset) {
        return fail(error, "input action asset is empty");
    }
    insys::ActionMap* map = nullptr;
    insys::Binding* binding = nullptr;
    if (!findBinding(*impl_->asset, action, bindingId, map, binding, error)) {
        return false;
    }
    (void)map;
    binding->overridePath.clear();
    binding->overrideProcessors.clear();
    binding->overrideInteractions.clear();
    return true;
}

bool InputActionAsset::saveOverrides(std::string& out, std::string* error) const {
    if (!impl_ || !impl_->asset) {
        return fail(error, "input action asset is empty");
    }
    try {
        out = insys::save_binding_overrides(*impl_->asset);
        return true;
    } catch (const std::exception& exception) {
        return fail(error, exception.what());
    }
}

bool InputActionAsset::loadOverrides(std::string_view json, std::vector<std::string>* warnings,
                                     std::string* error) {
    if (!impl_ || !impl_->asset) {
        return fail(error, "input action asset is empty");
    }
    try {
        insys::load_binding_overrides(*impl_->asset, json, warnings);
        return true;
    } catch (const std::exception& exception) {
        return fail(error, exception.what());
    }
}

bool InputActionAsset::applyIdsFrom(const InputActionAsset& source, std::string* error) {
    if (!impl_ || !impl_->asset) {
        return fail(error, "input action asset is empty");
    }
    if (!source.impl_ || !source.impl_->asset) {
        return fail(error, "source input action asset is empty");
    }

    insys::ActionAsset& target = *impl_->asset;
    const insys::ActionAsset& old = *source.impl_->asset;
    for (const insys::ActionMap& oldMap : old.maps) {
        for (insys::ActionMap& targetMap : target.maps) {
            if (targetMap.name != oldMap.name) {
                continue;
            }
            targetMap.id = oldMap.id;
            for (const insys::ActionDef& oldAction : oldMap.actions) {
                for (insys::ActionDef& targetAction : targetMap.actions) {
                    if (targetAction.name == oldAction.name) {
                        targetAction.id = oldAction.id;
                        break;
                    }
                }
            }
            for (const insys::Binding& oldBinding : oldMap.bindings) {
                for (insys::Binding& targetBinding : targetMap.bindings) {
                    if (targetBinding.action == oldBinding.action &&
                        targetBinding.name == oldBinding.name &&
                        targetBinding.path == oldBinding.path &&
                        targetBinding.partIndex == oldBinding.partIndex) {
                        targetBinding.id = oldBinding.id;
                        break;
                    }
                }
            }
            break;
        }
    }

    for (const insys::ControlScheme& oldScheme : old.controlSchemes) {
        for (insys::ControlScheme& targetScheme : target.controlSchemes) {
            if (targetScheme.name == oldScheme.name) {
                targetScheme.id = oldScheme.id;
                break;
            }
        }
    }
    return true;
}

#else

struct InputActionAsset::Impl {};

InputActionAsset::InputActionAsset() : impl_(std::make_unique<Impl>()) {}
InputActionAsset::~InputActionAsset() = default;
InputActionAsset::InputActionAsset(InputActionAsset&&) noexcept = default;
InputActionAsset& InputActionAsset::operator=(InputActionAsset&&) noexcept = default;

namespace {
bool unavailable(std::string* error) { return fail(error, "insys input backend is unavailable"); }
} // namespace

bool InputActionAsset::loadFromFile(std::string_view path, InputActionAsset& out,
                                    std::string* error) {
    (void)path;
    (void)out;
    return unavailable(error);
}

bool InputActionAsset::loadFromJson(std::string_view json, InputActionAsset& out,
                                    std::string* error) {
    (void)json;
    (void)out;
    return unavailable(error);
}

bool InputActionAsset::loadFromBinary(std::span<const std::uint8_t> bytes, InputActionAsset& out,
                                      std::string* error) {
    (void)bytes;
    (void)out;
    return unavailable(error);
}

bool InputActionAsset::saveJson(std::string_view path, std::string* error) const {
    (void)path;
    return unavailable(error);
}

bool InputActionAsset::saveBinary(std::string_view path, std::string* error) const {
    (void)path;
    return unavailable(error);
}

bool InputActionAsset::toJson(std::string& out, std::string* error) const {
    (void)out;
    return unavailable(error);
}

bool InputActionAsset::toBinary(std::vector<std::uint8_t>& out, std::string* error) const {
    (void)out;
    return unavailable(error);
}

std::string InputActionAsset::name() const { return {}; }

std::vector<InputActionInfo> InputActionAsset::actions() const { return {}; }

std::vector<InputBindingInfo> InputActionAsset::bindings(std::string_view action) const {
    (void)action;
    return {};
}

std::vector<InputControlSchemeInfo> InputActionAsset::schemes() const { return {}; }

InputValidationReport InputActionAsset::validate() const {
    InputValidationReport report;
    report.issues.push_back({InputValidationIssue::Severity::Error,
                             "asset.unavailable",
                             {},
                             "insys input backend is unavailable"});
    return report;
}

bool InputActionAsset::setBindingOverride(std::string_view action, std::string_view bindingId,
                                          std::string_view path, std::string* error) {
    (void)action;
    (void)bindingId;
    (void)path;
    return unavailable(error);
}

bool InputActionAsset::setBindingOverride(std::string_view action, std::string_view bindingId,
                                          std::string_view path, std::string_view processors,
                                          std::string_view interactions, std::string* error) {
    (void)action;
    (void)bindingId;
    (void)path;
    (void)processors;
    (void)interactions;
    return unavailable(error);
}

bool InputActionAsset::resetBindingOverride(std::string_view action, std::string_view bindingId,
                                            std::string* error) {
    (void)action;
    (void)bindingId;
    return unavailable(error);
}

bool InputActionAsset::saveOverrides(std::string& out, std::string* error) const {
    (void)out;
    return unavailable(error);
}

bool InputActionAsset::loadOverrides(std::string_view json, std::vector<std::string>* warnings,
                                     std::string* error) {
    (void)json;
    (void)warnings;
    return unavailable(error);
}

bool InputActionAsset::applyIdsFrom(const InputActionAsset& source, std::string* error) {
    (void)source;
    return unavailable(error);
}

#endif

} // namespace hbn
