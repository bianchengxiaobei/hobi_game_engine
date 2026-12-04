#include <hbn/asset_import/asset_import.hpp>

#include <string>
#include <string_view>
#include <utility>

#if defined(HBN_ASSET_IMPORT_HAS_PARCEL)
#include "parcel/assets/json.hpp"
#include "parcel/core/platform_file.hpp"

#include <algorithm>
#include <cstddef>
#endif

namespace hbn::asset_import {
namespace {

void SetError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

} // namespace

#if defined(HBN_ASSET_IMPORT_HAS_PARCEL)
namespace {

using parcel::assets::JsonValue;

std::string NormalizePath(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const char character : value) {
        result.push_back(character == '\\' ? '/' : character);
    }
    while (result.starts_with("./")) {
        result.erase(0, 2);
    }
    return result;
}

bool GlobMatchImpl(std::string_view pattern, std::size_t pattern_index, std::string_view path,
                   std::size_t path_index) {
    while (pattern_index < pattern.size()) {
        const char character = pattern[pattern_index];
        if (character == '*') {
            const bool double_star =
                pattern_index + 1 < pattern.size() && pattern[pattern_index + 1] == '*';
            if (double_star) {
                if (pattern_index + 2 < pattern.size() && pattern[pattern_index + 2] == '/') {
                    if (GlobMatchImpl(pattern, pattern_index + 3, path, path_index)) {
                        return true;
                    }
                    return path_index < path.size() &&
                           GlobMatchImpl(pattern, pattern_index, path, path_index + 1);
                }
                if (GlobMatchImpl(pattern, pattern_index + 2, path, path_index)) {
                    return true;
                }
                return path_index < path.size() &&
                       GlobMatchImpl(pattern, pattern_index, path, path_index + 1);
            }
            if (GlobMatchImpl(pattern, pattern_index + 1, path, path_index)) {
                return true;
            }
            return path_index < path.size() && path[path_index] != '/' &&
                   GlobMatchImpl(pattern, pattern_index, path, path_index + 1);
        }
        if (path_index >= path.size()) {
            return false;
        }
        if (character == '?') {
            if (path[path_index] == '/') {
                return false;
            }
            ++pattern_index;
            ++path_index;
            continue;
        }
        if (character != path[path_index]) {
            return false;
        }
        ++pattern_index;
        ++path_index;
    }
    return path_index == path.size();
}

bool GlobMatch(std::string_view pattern, std::string_view path) {
    return GlobMatchImpl(pattern, 0, path, 0);
}

struct Specificity {
    std::size_t literal = 0;
    std::size_t segments = 1;
    std::size_t wildcards = 0;
    std::size_t double_stars = 0;
};

Specificity ScorePattern(std::string_view pattern) {
    Specificity score;
    for (std::size_t index = 0; index < pattern.size(); ++index) {
        const char character = pattern[index];
        if (character == '*') {
            if (index + 1 < pattern.size() && pattern[index + 1] == '*') {
                score.double_stars++;
                score.wildcards += 2;
                ++index;
            } else {
                score.wildcards++;
            }
        } else if (character == '?') {
            score.wildcards++;
        } else if (character == '/') {
            score.segments++;
        } else {
            score.literal++;
        }
    }
    return score;
}

int CompareSpecificity(const Specificity& lhs, const Specificity& rhs) {
    if (lhs.literal != rhs.literal) {
        return lhs.literal > rhs.literal ? 1 : -1;
    }
    if (lhs.wildcards != rhs.wildcards) {
        return lhs.wildcards < rhs.wildcards ? 1 : -1;
    }
    if (lhs.double_stars != rhs.double_stars) {
        return lhs.double_stars < rhs.double_stars ? 1 : -1;
    }
    if (lhs.segments != rhs.segments) {
        return lhs.segments > rhs.segments ? 1 : -1;
    }
    return 0;
}

bool ParseSettings(const std::string_view text, const std::string_view context, JsonValue& out,
                   std::string* error) {
    auto parsed = parcel::assets::ParseJson(text);
    if (!parsed) {
        SetError(error, std::string(context) + ": " + parsed.GetError().message);
        return false;
    }
    if (!parsed.Value().IsObject()) {
        SetError(error, std::string(context) + ": expected an object");
        return false;
    }
    out = std::move(parsed).Value();
    return true;
}

JsonValue MakeObject() {
    JsonValue value;
    value.type = parcel::assets::JsonType::Object;
    return value;
}

std::string SerializeCompact(const JsonValue& value) {
    return parcel::assets::SerializeJson(value, false);
}

void MergeSettings(const JsonValue& source, const ImportSettingOrigin origin, JsonValue& merged,
                   std::vector<ImportSetting>& fields) {
    for (const auto& [name, value] : source.object_value) {
        const auto found =
            std::find_if(fields.begin(), fields.end(),
                         [&](const ImportSetting& field) { return field.name == name; });
        if (found == fields.end()) {
            fields.push_back({name, SerializeCompact(value), origin});
            merged.object_value.emplace_back(name, value);
        } else {
            found->valueJson = SerializeCompact(value);
            found->origin = origin;
            const auto index = static_cast<std::size_t>(found - fields.begin());
            merged.object_value[index].second = value;
        }
    }
}

bool ReadMetaObject(std::string_view metaPath, JsonValue& root, std::string* error) {
    const MetaDocument document = readMetaFile(metaPath);
    if (!document.summary.exists) {
        SetError(error, "meta does not exist: " + std::string(metaPath));
        return false;
    }
    if (!document.summary.valid) {
        SetError(error, document.summary.error);
        return false;
    }
    auto parsed = parcel::assets::ParseJson(document.text);
    if (!parsed) {
        SetError(error, "meta: " + parsed.GetError().message);
        return false;
    }
    root = std::move(parsed).Value();
    if (!root.IsObject()) {
        SetError(error, "meta: expected an object");
        return false;
    }
    return true;
}

bool FindSettingsObject(JsonValue& root, JsonValue*& settings, bool create, std::string* error) {
    for (auto& [name, value] : root.object_value) {
        if (name != "settings") {
            continue;
        }
        if (!value.IsObject()) {
            SetError(error, "meta.settings: expected an object");
            return false;
        }
        settings = &value;
        return true;
    }
    if (!create) {
        settings = nullptr;
        return true;
    }
    JsonValue object;
    object.type = parcel::assets::JsonType::Object;
    root.object_value.emplace_back("settings", std::move(object));
    settings = &root.object_value.back().second;
    return true;
}

bool WriteMetaObject(std::string_view metaPath, const JsonValue& root, std::string* error) {
    const std::string text = parcel::assets::SerializeJson(root, true);
    return writeMetaFile(metaPath, text, error);
}

} // namespace

ImportRules parseImportRules(std::string_view text) {
    ImportRules rules;
    auto parsed = parcel::assets::ParseJson(text);
    if (!parsed) {
        rules.error = "rules: " + parsed.GetError().message;
        return rules;
    }
    const JsonValue& root = parsed.Value();
    if (!root.IsObject()) {
        rules.error = "rules: expected an object";
        return rules;
    }

    if (const JsonValue* schema = root.Find("schema"); schema != nullptr) {
        if (!schema->IsNumber() || schema->number_value != 1.0) {
            rules.error = "rules.schema: expected 1";
            return rules;
        }
        rules.schema = 1;
    }

    if (const JsonValue* defaults = root.Find("defaults"); defaults != nullptr) {
        if (!defaults->IsObject()) {
            rules.error = "rules.defaults: expected an object";
            return rules;
        }
        for (const auto& [importer, settings] : defaults->object_value) {
            if (importer.empty()) {
                rules.error = "rules.defaults: importer name must not be empty";
                return rules;
            }
            if (!settings.IsObject()) {
                rules.error = "rules.defaults." + importer + ": expected an object";
                return rules;
            }
            if (!rules.defaults.emplace(importer, SerializeCompact(settings)).second) {
                rules.error = "rules.defaults: duplicate importer: " + importer;
                return rules;
            }
        }
    }

    if (const JsonValue* entries = root.Find("rules"); entries != nullptr) {
        if (!entries->IsArray()) {
            rules.error = "rules.rules: expected an array";
            return rules;
        }
        for (std::size_t index = 0; index < entries->array_value.size(); ++index) {
            const JsonValue& entry = entries->array_value[index];
            const std::string context = "rules.rules[" + std::to_string(index) + "]";
            if (!entry.IsObject()) {
                rules.error = context + ": expected an object";
                return rules;
            }
            const JsonValue* match = entry.Find("match");
            if (match == nullptr || !match->IsString() || match->string_value.empty()) {
                rules.error = context + ".match: expected a non-empty string";
                return rules;
            }
            ImportRule rule;
            rule.match = NormalizePath(match->string_value);
            if (const JsonValue* importer = entry.Find("importer"); importer != nullptr) {
                if (!importer->IsString()) {
                    rules.error = context + ".importer: expected a string";
                    return rules;
                }
                rule.importer = importer->string_value;
            }
            if (const JsonValue* settings = entry.Find("settings"); settings != nullptr) {
                if (!settings->IsObject()) {
                    rules.error = context + ".settings: expected an object";
                    return rules;
                }
                rule.settingsJson = SerializeCompact(*settings);
            } else {
                rule.settingsJson = "{}";
            }
            rules.rules.push_back(std::move(rule));
        }
    }
    return rules;
}

ImportRules loadImportRules(std::string_view path) {
    ImportRules rules;
    if (path.empty()) {
        rules.error = "rules path is empty";
        return rules;
    }
    parcel::core::PlatformFile platform;
    auto file = platform.OpenRead(path);
    if (!file) {
        rules.error = file.GetError().message;
        return rules;
    }
    auto bytes = parcel::core::ReadAll(*file.Value());
    if (!bytes) {
        rules.error = bytes.GetError().message;
        return rules;
    }
    const std::string_view text(reinterpret_cast<const char*>(bytes.Value().data()),
                                bytes.Value().size());
    return parseImportRules(text);
}

ImportSettingsResult resolveImportSettings(const ImportRules& rules, std::string_view sourcePath,
                                           std::string_view importer, std::string_view metaText) {
    ImportSettingsResult result;
    result.importer = std::string(importer);
    if (!rules.ok()) {
        result.error = rules.error;
        return result;
    }

    JsonValue merged = MakeObject();
    std::vector<ImportSetting> fields;
    const std::string source = NormalizePath(sourcePath);

    const auto defaults = rules.defaults.find(std::string(importer));
    if (defaults != rules.defaults.end()) {
        JsonValue settings;
        if (!ParseSettings(defaults->second, "rules.defaults." + std::string(importer), settings,
                           &result.error)) {
            return result;
        }
        MergeSettings(settings, ImportSettingOrigin::Default, merged, fields);
    }

    struct RuleMatch {
        std::size_t index = 0;
        Specificity score;
    };
    std::vector<RuleMatch> matches;
    for (std::size_t index = 0; index < rules.rules.size(); ++index) {
        const ImportRule& rule = rules.rules[index];
        if (!rule.importer.empty() && rule.importer != importer) {
            continue;
        }
        if (GlobMatch(rule.match, source)) {
            matches.push_back({index, ScorePattern(rule.match)});
        }
    }
    std::sort(matches.begin(), matches.end(), [](const RuleMatch& lhs, const RuleMatch& rhs) {
        const int compared = CompareSpecificity(lhs.score, rhs.score);
        if (compared != 0) {
            return compared < 0;
        }
        return lhs.index < rhs.index;
    });
    for (const RuleMatch& match : matches) {
        const ImportRule& rule = rules.rules[match.index];
        JsonValue settings;
        if (!ParseSettings(rule.settingsJson, "rules.rules[" + std::to_string(match.index) + "]",
                           settings, &result.error)) {
            return result;
        }
        MergeSettings(settings, ImportSettingOrigin::Rule, merged, fields);
        result.matchedRuleIndex = match.index;
        result.matchedRule = rule.match;
    }

    if (!metaText.empty()) {
        auto parsed = parcel::assets::ParseJson(metaText);
        if (!parsed) {
            result.error = "meta: " + parsed.GetError().message;
            return result;
        }
        if (!parsed.Value().IsObject()) {
            result.error = "meta: expected an object";
            return result;
        }
        if (const JsonValue* settings = parsed.Value().Find("settings"); settings != nullptr) {
            if (!settings->IsObject()) {
                result.error = "meta.settings: expected an object";
                return result;
            }
            MergeSettings(*settings, ImportSettingOrigin::Meta, merged, fields);
        }
    }

    result.settings = std::move(fields);
    result.settingsJson = SerializeCompact(merged);
    return result;
}

ApplyImportRulesResult applyImportRulesToMetaFile(const ImportRules& rules,
                                                  std::string_view metaPath,
                                                  std::string_view sourcePath,
                                                  std::string_view importer) {
    ApplyImportRulesResult result;
    const MetaDocument document = readMetaFile(metaPath);
    if (!document.summary.exists) {
        result.error = "meta does not exist: " + std::string(metaPath);
        return result;
    }
    if (!document.summary.valid) {
        result.error = document.summary.error;
        return result;
    }

    result.settings = resolveImportSettings(rules, sourcePath, importer, document.text);
    if (!result.settings.ok()) {
        result.error = result.settings.error;
        return result;
    }

    auto parsed = parcel::assets::ParseJson(document.text);
    if (!parsed) {
        result.error = "meta: " + parsed.GetError().message;
        return result;
    }
    JsonValue root = std::move(parsed).Value();
    if (!root.IsObject()) {
        result.error = "meta: expected an object";
        return result;
    }
    auto settings = parcel::assets::ParseJson(result.settings.settingsJson);
    if (!settings) {
        result.error = "settings: " + settings.GetError().message;
        return result;
    }
    bool replaced = false;
    for (auto& [name, value] : root.object_value) {
        if (name == "settings") {
            value = std::move(settings).Value();
            replaced = true;
            break;
        }
    }
    if (!replaced) {
        root.object_value.emplace_back("settings", std::move(settings).Value());
    }

    const std::string text = parcel::assets::SerializeJson(root, true);
    std::string error;
    if (!writeMetaFile(metaPath, text, &error)) {
        result.error = error;
        return result;
    }
    result.applied = true;
    return result;
}

bool writeMetaSetting(std::string_view metaPath, std::string_view name, std::string_view valueJson,
                      std::string* error) {
    if (name.empty()) {
        SetError(error, "setting name is empty");
        return false;
    }
    JsonValue root;
    if (!ReadMetaObject(metaPath, root, error)) {
        return false;
    }
    JsonValue* settings = nullptr;
    if (!FindSettingsObject(root, settings, true, error)) {
        return false;
    }
    auto value = parcel::assets::ParseJson(valueJson);
    if (!value) {
        SetError(error, "setting value: " + value.GetError().message);
        return false;
    }
    for (auto& [key, existing] : settings->object_value) {
        if (key == name) {
            existing = std::move(value).Value();
            return WriteMetaObject(metaPath, root, error);
        }
    }
    settings->object_value.emplace_back(std::string(name), std::move(value).Value());
    return WriteMetaObject(metaPath, root, error);
}

bool eraseMetaSetting(std::string_view metaPath, std::string_view name, std::string* error) {
    if (name.empty()) {
        SetError(error, "setting name is empty");
        return false;
    }
    JsonValue root;
    if (!ReadMetaObject(metaPath, root, error)) {
        return false;
    }
    JsonValue* settings = nullptr;
    if (!FindSettingsObject(root, settings, false, error)) {
        return false;
    }
    if (settings == nullptr) {
        return true;
    }
    for (auto iterator = settings->object_value.begin(); iterator != settings->object_value.end();
         ++iterator) {
        if (iterator->first == name) {
            settings->object_value.erase(iterator);
            return WriteMetaObject(metaPath, root, error);
        }
    }
    return true;
}

#else

ImportRules parseImportRules(std::string_view) {
    ImportRules rules;
    rules.error = "asset import rules require the Parcel backend";
    return rules;
}

ImportRules loadImportRules(std::string_view) {
    ImportRules rules;
    rules.error = "asset import rules require the Parcel backend";
    return rules;
}

ImportSettingsResult resolveImportSettings(const ImportRules&, std::string_view, std::string_view,
                                           std::string_view) {
    ImportSettingsResult result;
    result.error = "asset import rules require the Parcel backend";
    return result;
}

ApplyImportRulesResult applyImportRulesToMetaFile(const ImportRules&, std::string_view,
                                                  std::string_view, std::string_view) {
    ApplyImportRulesResult result;
    result.error = "asset import rules require the Parcel backend";
    return result;
}

bool writeMetaSetting(std::string_view, std::string_view, std::string_view, std::string* error) {
    SetError(error, "asset import rules require the Parcel backend");
    return false;
}

bool eraseMetaSetting(std::string_view, std::string_view, std::string* error) {
    SetError(error, "asset import rules require the Parcel backend");
    return false;
}

#endif

} // namespace hbn::asset_import
