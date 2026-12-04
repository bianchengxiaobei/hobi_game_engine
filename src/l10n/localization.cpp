#include <hbn/l10n/localization.hpp>

#include "json.hpp"

#include <algorithm>
#include <cstddef>
#include <functional>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <hbn/core/log.hpp>

namespace hbn::l10n {

namespace {

bool setError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

bool isAsciiAlphaNumeric(char value) noexcept {
    return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') ||
           (value >= '0' && value <= '9');
}

bool isValidLocaleTag(std::string_view tag) noexcept {
    if (tag.empty()) {
        return false;
    }
    for (const char value : tag) {
        if (!isAsciiAlphaNumeric(value) && value != '-' && value != '_') {
            return false;
        }
    }
    return true;
}

bool isAsciiDigit(char value) noexcept { return value >= '0' && value <= '9'; }

bool isPlaceholderChar(char value) noexcept {
    return isAsciiAlphaNumeric(value) || value == '_' || value == '.' || value == '-';
}

bool parsePlaceholderIndex(std::string_view token, std::size_t& out) noexcept {
    std::size_t value = 0;
    for (const char digit : token) {
        if (!isAsciiDigit(digit)) {
            return false;
        }
        const std::size_t number = static_cast<std::size_t>(digit - '0');
        if (value > (std::numeric_limits<std::size_t>::max() - number) / 10U) {
            return false;
        }
        value = value * 10U + number;
    }
    out = value;
    return true;
}

struct PlaceholderMatch {
    std::size_t begin = 0;
    std::size_t end = 0;
    bool positional = false;
    std::size_t index = 0;
    std::string_view name;
};

bool matchPlaceholder(std::string_view text, std::size_t open, PlaceholderMatch& out) {
    if (open >= text.size() || text[open] != '{') {
        return false;
    }
    if (open + 1U >= text.size() || text[open + 1U] == '{') {
        return false;
    }
    const std::size_t close = text.find('}', open + 1U);
    if (close == std::string_view::npos) {
        return false;
    }
    const std::size_t nested = text.find('{', open + 1U);
    if (nested != std::string_view::npos && nested < close) {
        return false;
    }

    const std::string_view token = text.substr(open + 1U, close - open - 1U);
    if (token.empty()) {
        return false;
    }

    bool digits = true;
    for (const char value : token) {
        if (!isPlaceholderChar(value)) {
            return false;
        }
        if (!isAsciiDigit(value)) {
            digits = false;
        }
    }

    PlaceholderMatch match;
    match.begin = open;
    match.end = close + 1U;
    if (digits) {
        match.positional = true;
        if (!parsePlaceholderIndex(token, match.index)) {
            return false;
        }
    } else {
        match.name = token;
    }
    out = match;
    return true;
}

std::string normalizePlaceholder(const PlaceholderMatch& match) {
    std::string normalized;
    normalized.reserve(match.positional ? 4U : match.name.size() + 2U);
    normalized.push_back('{');
    if (match.positional) {
        normalized.append(std::to_string(match.index));
    } else {
        normalized.append(match.name);
    }
    normalized.push_back('}');
    return normalized;
}

std::unordered_set<std::string> collectPlaceholders(std::string_view text) {
    std::unordered_set<std::string> placeholders;
    for (std::size_t position = 0; position < text.size();) {
        if (text[position] == '{' && position + 1U < text.size() && text[position + 1U] == '{') {
            position += 2U;
            continue;
        }
        if (text[position] == '{') {
            PlaceholderMatch match;
            if (matchPlaceholder(text, position, match)) {
                placeholders.insert(normalizePlaceholder(match));
                position = match.end;
                continue;
            }
        }
        if (text[position] == '}' && position + 1U < text.size() && text[position + 1U] == '}') {
            position += 2U;
            continue;
        }
        ++position;
    }
    return placeholders;
}

bool findArgument(const PlaceholderMatch& match, std::span<const LocaleArgument> arguments,
                  std::string_view& out) {
    if (match.positional) {
        if (match.index >= arguments.size()) {
            return false;
        }
        out = arguments[match.index].value;
        return true;
    }
    for (const LocaleArgument& argument : arguments) {
        if (argument.name == match.name) {
            out = argument.value;
            return true;
        }
    }
    return false;
}

bool readStringArray(const detail::JsonValue& value, std::string_view field,
                     std::vector<std::string>& out, std::string* error) {
    if (value.type != detail::JsonValue::Type::Array) {
        return setError(error, "catalog field '" + std::string(field) + "' must be an array");
    }
    out.clear();
    out.reserve(value.array.size());
    for (const detail::JsonValue& item : value.array) {
        if (item.type != detail::JsonValue::Type::String) {
            return setError(error,
                            "catalog field '" + std::string(field) + "' must contain only strings");
        }
        out.push_back(item.string);
    }
    return true;
}

bool readLocales(const detail::JsonValue& root, std::vector<LocaleInfo>& out, std::string* error) {
    const detail::JsonValue* locales = root.find("locales");
    if (locales == nullptr || locales->type != detail::JsonValue::Type::Array) {
        return setError(error, "catalog field 'locales' must be an array");
    }
    if (locales->array.empty()) {
        return setError(error, "catalog must contain at least one locale");
    }

    std::vector<LocaleInfo> parsed;
    parsed.reserve(locales->array.size());
    std::unordered_set<std::string> tags;
    for (const detail::JsonValue& item : locales->array) {
        if (item.type != detail::JsonValue::Type::Object) {
            return setError(error, "catalog locale entries must be objects");
        }

        const detail::JsonValue* tag = item.find("tag");
        if (tag == nullptr || tag->type != detail::JsonValue::Type::String ||
            !isValidLocaleTag(tag->string)) {
            return setError(error, "catalog locale tag is missing or invalid");
        }
        if (!tags.insert(tag->string).second) {
            return setError(error, "duplicate locale tag '" + tag->string + "'");
        }

        LocaleInfo info;
        info.tag = tag->string;

        const detail::JsonValue* name = item.find("name");
        if (name == nullptr || name->type != detail::JsonValue::Type::String ||
            name->string.empty()) {
            return setError(error, "catalog locale '" + info.tag + "' needs a non-empty name");
        }
        info.name = name->string;

        if (const detail::JsonValue* fallback = item.find("fallback"); fallback != nullptr) {
            if (!readStringArray(*fallback, "fallback", info.fallbacks, error)) {
                return false;
            }
            for (const std::string& value : info.fallbacks) {
                if (!isValidLocaleTag(value)) {
                    return setError(error, "catalog locale '" + info.tag +
                                               "' has an invalid fallback tag");
                }
            }
        }

        if (const detail::JsonValue* fonts = item.find("fonts"); fonts != nullptr) {
            if (!readStringArray(*fonts, "fonts", info.fonts, error)) {
                return false;
            }
            for (const std::string& value : info.fonts) {
                if (value.empty()) {
                    return setError(error,
                                    "catalog locale '" + info.tag + "' has an empty font path");
                }
            }
        }

        parsed.push_back(std::move(info));
    }

    out = std::move(parsed);
    return true;
}

std::string quoteJsonString(std::string_view value) {
    std::string out;
    out.reserve(value.size() + 2U);
    out.push_back('"');
    for (const char character : value) {
        switch (character) {
        case '"':
            out.append("\\\"");
            break;
        case '\\':
            out.append("\\\\");
            break;
        case '\b':
            out.append("\\b");
            break;
        case '\f':
            out.append("\\f");
            break;
        case '\n':
            out.append("\\n");
            break;
        case '\r':
            out.append("\\r");
            break;
        case '\t':
            out.append("\\t");
            break;
        default:
            if (static_cast<unsigned char>(character) < 0x20U) {
                constexpr char digits[] = "0123456789abcdef";
                const unsigned char byte = static_cast<unsigned char>(character);
                out.append("\\u00");
                out.push_back(digits[(byte >> 4U) & 0x0FU]);
                out.push_back(digits[byte & 0x0FU]);
            } else {
                out.push_back(character);
            }
            break;
        }
    }
    out.push_back('"');
    return out;
}

void appendStringArray(std::string& out, std::span<const std::string> values) {
    out.push_back('[');
    for (std::size_t index = 0; index < values.size(); ++index) {
        if (index != 0U) {
            out.append(", ");
        }
        out.append(quoteJsonString(values[index]));
    }
    out.push_back(']');
}

bool hasFallbackCycle(const std::vector<LocaleInfo>& locales) {
    std::unordered_map<std::string, int> state;
    for (const LocaleInfo& locale : locales) {
        state.emplace(locale.tag, 0);
    }

    for (const LocaleInfo& locale : locales) {
        if (state[locale.tag] != 0) {
            continue;
        }

        std::vector<const LocaleInfo*> stack{&locale};
        state[locale.tag] = 1;
        while (!stack.empty()) {
            const LocaleInfo* current = stack.back();
            bool descended = false;
            for (const std::string& fallback : current->fallbacks) {
                int& fallbackState = state[fallback];
                if (fallbackState == 1) {
                    return true;
                }
                if (fallbackState == 0) {
                    fallbackState = 1;
                    const auto found = std::find_if(
                        locales.begin(), locales.end(),
                        [&fallback](const LocaleInfo& value) { return value.tag == fallback; });
                    if (found != locales.end()) {
                        stack.push_back(&*found);
                        descended = true;
                        break;
                    }
                }
            }
            if (!descended) {
                state[current->tag] = 2;
                stack.pop_back();
            }
        }
    }
    return false;
}

} // namespace

const LocaleInfo* Catalog::find(std::string_view tag) const noexcept {
    for (const LocaleInfo& locale : locales) {
        if (locale.tag == tag) {
            return &locale;
        }
    }
    return nullptr;
}

const std::string* TranslationTable::find(std::string_view key) const noexcept {
    const auto found = entries.find(std::string(key));
    return found == entries.end() ? nullptr : &found->second;
}

std::size_t MissingKeyHash::operator()(const MissingKey& value) const noexcept {
    const std::size_t localeHash = std::hash<std::string>{}(value.locale);
    const std::size_t keyHash = std::hash<std::string>{}(value.key);
    return localeHash ^ (keyHash + static_cast<std::size_t>(0x9e3779b9U) + (localeHash << 6U) +
                         (localeHash >> 2U));
}

bool parseCatalog(std::string_view json, Catalog& out, std::string* error) {
    detail::JsonValue root;
    if (!detail::parseJson(json, root, error)) {
        return false;
    }
    if (root.type != detail::JsonValue::Type::Object) {
        return setError(error, "catalog root must be an object");
    }

    if (const detail::JsonValue* schema = root.find("schema"); schema != nullptr) {
        if (schema->type != detail::JsonValue::Type::Number || schema->number != 1.0) {
            return setError(error, "unsupported catalog schema");
        }
    }

    Catalog parsed;
    const detail::JsonValue* defaultLocale = root.find("default");
    if (defaultLocale == nullptr || defaultLocale->type != detail::JsonValue::Type::String ||
        !isValidLocaleTag(defaultLocale->string)) {
        return setError(error, "catalog field 'default' is missing or invalid");
    }
    parsed.defaultLocale = defaultLocale->string;

    if (!readLocales(root, parsed.locales, error)) {
        return false;
    }

    if (parsed.find(parsed.defaultLocale) == nullptr) {
        return setError(error, "catalog default locale '" + parsed.defaultLocale +
                                   "' is not listed in locales");
    }

    for (const LocaleInfo& locale : parsed.locales) {
        for (const std::string& fallback : locale.fallbacks) {
            if (fallback == locale.tag) {
                return setError(error, "locale '" + locale.tag + "' cannot fall back to itself");
            }
            if (parsed.find(fallback) == nullptr) {
                return setError(error, "locale '" + locale.tag + "' has unknown fallback '" +
                                           fallback + "'");
            }
        }
    }

    if (hasFallbackCycle(parsed.locales)) {
        return setError(error, "catalog fallback chain contains a cycle");
    }

    out = std::move(parsed);
    return true;
}

bool parsePackageDefaultLocale(std::string_view json, std::string& out, std::string* error) {
    detail::JsonValue root;
    if (!detail::parseJson(json, root, error)) {
        return false;
    }
    if (root.type != detail::JsonValue::Type::Object) {
        return setError(error, "package manifest root must be an object");
    }

    const detail::JsonValue* locale = root.find("locale");
    if (locale == nullptr || locale->type != detail::JsonValue::Type::Object) {
        return setError(error, "package manifest field 'locale' must be an object");
    }
    const detail::JsonValue* defaultLocale = locale->find("default");
    if (defaultLocale == nullptr || defaultLocale->type != detail::JsonValue::Type::String ||
        !isValidLocaleTag(defaultLocale->string)) {
        return setError(error, "package manifest field 'locale.default' is missing or invalid");
    }

    out = defaultLocale->string;
    return true;
}

bool parseLocaleManifest(std::string_view json, LocaleManifest& out, std::string* error) {
    detail::JsonValue root;
    if (!detail::parseJson(json, root, error)) {
        return false;
    }
    if (root.type != detail::JsonValue::Type::Object) {
        return setError(error, "locale manifest root must be an object");
    }

    LocaleManifest parsed;
    if (const detail::JsonValue* schema = root.find("schema"); schema != nullptr) {
        if (schema->type != detail::JsonValue::Type::Number || schema->number != 1.0) {
            return setError(error, "locale manifest schema must be 1");
        }
    }

    const detail::JsonValue* tag = root.find("tag");
    if (tag == nullptr || tag->type != detail::JsonValue::Type::String ||
        !isValidLocaleTag(tag->string)) {
        return setError(error, "locale manifest tag is missing or invalid");
    }
    parsed.tag = tag->string;

    const detail::JsonValue* name = root.find("name");
    if (name == nullptr || name->type != detail::JsonValue::Type::String || name->string.empty()) {
        return setError(error, "locale manifest needs a non-empty name");
    }
    parsed.name = name->string;

    if (const detail::JsonValue* version = root.find("version"); version != nullptr) {
        if (version->type != detail::JsonValue::Type::String) {
            return setError(error, "locale manifest field 'version' must be a string");
        }
        parsed.version = version->string;
    }
    if (const detail::JsonValue* engine = root.find("engine"); engine != nullptr) {
        if (engine->type != detail::JsonValue::Type::String) {
            return setError(error, "locale manifest field 'engine' must be a string");
        }
        parsed.engine = engine->string;
    }
    if (const detail::JsonValue* fallback = root.find("fallback"); fallback != nullptr) {
        if (fallback->type != detail::JsonValue::Type::String) {
            return setError(error, "locale manifest field 'fallback' must be a string");
        }
        if (!fallback->string.empty()) {
            if (!isValidLocaleTag(fallback->string)) {
                return setError(error, "locale manifest fallback is invalid");
            }
            parsed.fallback = fallback->string;
        }
    }

    const detail::JsonValue* package = root.find("package");
    if (package == nullptr || package->type != detail::JsonValue::Type::String ||
        package->string.empty()) {
        return setError(error, "locale manifest needs a non-empty package");
    }
    parsed.package = package->string;

    if (const detail::JsonValue* packRoot = root.find("root"); packRoot != nullptr) {
        if (packRoot->type != detail::JsonValue::Type::String || packRoot->string.empty()) {
            return setError(error, "locale manifest field 'root' must be a non-empty string");
        }
        parsed.root = packRoot->string;
    }

    if (const detail::JsonValue* fonts = root.find("fonts"); fonts != nullptr) {
        if (fonts->type != detail::JsonValue::Type::Array) {
            return setError(error, "locale manifest field 'fonts' must be an array");
        }
        parsed.fonts.reserve(fonts->array.size());
        for (const detail::JsonValue& item : fonts->array) {
            if (item.type != detail::JsonValue::Type::String || item.string.empty()) {
                return setError(error, "locale manifest fonts must contain non-empty strings");
            }
            parsed.fonts.push_back(item.string);
        }
    }

    out = std::move(parsed);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool parseTranslationTable(std::string_view locale, std::string_view json, TranslationTable& out,
                           std::string* error) {
    if (!isValidLocaleTag(locale)) {
        return setError(error, "translation table locale is invalid");
    }

    detail::JsonValue root;
    if (!detail::parseJson(json, root, error)) {
        return false;
    }
    if (root.type != detail::JsonValue::Type::Object) {
        return setError(error, "translation table root must be an object");
    }

    TranslationTable parsed;
    parsed.locale = std::string(locale);
    parsed.entries.reserve(root.object.size());
    for (const auto& member : root.object) {
        if (member.first.empty()) {
            return setError(error, "translation table contains an empty key");
        }
        if (member.second.type != detail::JsonValue::Type::String) {
            return setError(error, "translation for '" + member.first + "' must be a string");
        }
        parsed.entries.emplace(member.first, member.second.string);
    }

    out = std::move(parsed);
    return true;
}

std::string serializeTranslationTable(const TranslationTable& table) {
    if (table.entries.empty()) {
        return "{}\n";
    }

    std::vector<std::pair<std::string_view, std::string_view>> entries;
    entries.reserve(table.entries.size());
    for (const auto& [key, value] : table.entries) {
        entries.emplace_back(key, value);
    }
    std::sort(entries.begin(), entries.end(),
              [](const auto& left, const auto& right) { return left.first < right.first; });

    std::string out = "{\n";
    for (std::size_t index = 0; index < entries.size(); ++index) {
        out.append("  ");
        out.append(quoteJsonString(entries[index].first));
        out.append(": ");
        out.append(quoteJsonString(entries[index].second));
        if (index + 1U != entries.size()) {
            out.push_back(',');
        }
        out.push_back('\n');
    }
    out.append("}\n");
    return out;
}

std::string serializeCatalog(const Catalog& catalog) {
    std::string out = "{\n  \"schema\": 1,\n  \"default\": ";
    out.append(quoteJsonString(catalog.defaultLocale));
    out.append(",\n  \"locales\": [");
    if (!catalog.locales.empty()) {
        out.push_back('\n');
    }
    for (std::size_t index = 0; index < catalog.locales.size(); ++index) {
        const LocaleInfo& locale = catalog.locales[index];
        out.append("    {\n      \"tag\": ");
        out.append(quoteJsonString(locale.tag));
        out.append(",\n      \"name\": ");
        out.append(quoteJsonString(locale.name));
        if (!locale.fallbacks.empty()) {
            out.append(",\n      \"fallback\": ");
            appendStringArray(out, locale.fallbacks);
        }
        if (!locale.fonts.empty()) {
            out.append(",\n      \"fonts\": ");
            appendStringArray(out, locale.fonts);
        }
        out.append("\n    }");
        if (index + 1U != catalog.locales.size()) {
            out.push_back(',');
        }
        out.push_back('\n');
    }
    out.append("  ]\n}\n");
    return out;
}

bool validatePlaceholders(const TranslationTable& reference, const TranslationTable& target,
                          std::vector<PlaceholderMismatch>& mismatches) {
    mismatches.clear();
    for (const auto& [key, referenceText] : reference.entries) {
        const auto targetEntry = target.entries.find(key);
        if (targetEntry == target.entries.end()) {
            continue;
        }

        const std::unordered_set<std::string> referencePlaceholders =
            collectPlaceholders(referenceText);
        const std::unordered_set<std::string> targetPlaceholders =
            collectPlaceholders(targetEntry->second);

        for (const std::string& placeholder : referencePlaceholders) {
            if (!targetPlaceholders.contains(placeholder)) {
                mismatches.push_back(
                    PlaceholderMismatch{key, placeholder, PlaceholderIssue::MissingInTarget});
            }
        }
        for (const std::string& placeholder : targetPlaceholders) {
            if (!referencePlaceholders.contains(placeholder)) {
                mismatches.push_back(
                    PlaceholderMismatch{key, placeholder, PlaceholderIssue::ExtraInTarget});
            }
        }
    }

    std::sort(mismatches.begin(), mismatches.end(),
              [](const PlaceholderMismatch& lhs, const PlaceholderMismatch& rhs) {
                  if (lhs.key != rhs.key) {
                      return lhs.key < rhs.key;
                  }
                  if (lhs.issue != rhs.issue) {
                      return static_cast<int>(lhs.issue) < static_cast<int>(rhs.issue);
                  }
                  return lhs.placeholder < rhs.placeholder;
              });
    return mismatches.empty();
}

LocalizationService::LocalizationService() { rebuildFallbackChain(); }

LocalizationService::~LocalizationService() = default;

bool LocalizationService::loadCatalog(std::string_view json, std::string* error) {
    Catalog parsed;
    if (!parseCatalog(json, parsed, error)) {
        return false;
    }

    catalog_ = std::move(parsed);
    if (catalog_.find(locale_) == nullptr) {
        locale_ = catalog_.defaultLocale;
    }
    rebuildFallbackChain();
    missingKeys_.clear();
    missingArguments_.clear();
    return true;
}

bool LocalizationService::loadTable(std::string_view locale, std::string_view json,
                                    std::string* error) {
    TranslationTable parsed;
    if (!parseTranslationTable(locale, json, parsed, error)) {
        return false;
    }

    tables_.insert_or_assign(std::string(locale), std::move(parsed));
    missingKeys_.clear();
    missingArguments_.clear();
    return true;
}

bool LocalizationService::setLocale(std::string_view locale, std::string* error) {
    if (!isValidLocaleTag(locale)) {
        return setError(error, "locale tag is invalid");
    }
    if (!catalog_.locales.empty() && catalog_.find(locale) == nullptr) {
        return setError(error, "locale '" + std::string(locale) + "' is not in the catalog");
    }

    locale_ = std::string(locale);
    rebuildFallbackChain();
    missingKeys_.clear();
    missingArguments_.clear();
    return true;
}

std::string_view LocalizationService::locale() const noexcept { return locale_; }

const Catalog& LocalizationService::catalog() const noexcept { return catalog_; }

std::span<const std::string> LocalizationService::fallbackChain() const noexcept {
    return fallbackChain_;
}

bool LocalizationService::has(std::string_view locale, std::string_view key) const {
    const auto found = tables_.find(std::string(locale));
    return found != tables_.end() && found->second.find(key) != nullptr;
}

const TranslationTable* LocalizationService::table(std::string_view locale) const noexcept {
    const auto found = tables_.find(std::string(locale));
    return found == tables_.end() ? nullptr : &found->second;
}

std::string LocalizationService::translate(std::string_view key) const {
    return translate(key, {});
}

std::string LocalizationService::translate(std::string_view key,
                                           std::span<const LocaleArgument> arguments) const {
    if (key.empty()) {
        return {};
    }

    for (const std::string& locale : fallbackChain_) {
        const auto found = tables_.find(locale);
        if (found == tables_.end()) {
            continue;
        }
        if (const std::string* value = found->second.find(key); value != nullptr) {
            return formatTranslation(*value, key, arguments);
        }
    }

    const bool firstMissing = missingKeys_.insert(MissingKey{locale_, std::string(key)}).second;
    if (firstMissing) {
        HBN_LOG_WARN("l10n") << "missing translation '" << key << "' for locale '" << locale_
                             << "'";
    }
    return std::string(key);
}

std::string
LocalizationService::formatTranslation(std::string_view text, std::string_view key,
                                       std::span<const LocaleArgument> arguments) const {
    std::string result;
    result.reserve(text.size());

    for (std::size_t position = 0; position < text.size();) {
        const char value = text[position];
        if (value == '{') {
            if (position + 1U < text.size() && text[position + 1U] == '{') {
                result.push_back('{');
                position += 2U;
                continue;
            }

            PlaceholderMatch match;
            if (matchPlaceholder(text, position, match)) {
                std::string_view argument;
                if (findArgument(match, arguments, argument)) {
                    result.append(argument);
                } else {
                    result.append(text.substr(position, match.end - position));
                    const std::string placeholder = normalizePlaceholder(match);
                    std::string warningKey;
                    warningKey.reserve(locale_.size() + key.size() + placeholder.size() + 2U);
                    warningKey.append(locale_);
                    warningKey.push_back('\x1f');
                    warningKey.append(key);
                    warningKey.push_back('\x1f');
                    warningKey.append(placeholder);
                    if (missingArguments_.insert(std::move(warningKey)).second) {
                        HBN_LOG_WARN("l10n") << "missing argument '" << placeholder << "' for key '"
                                             << key << "' in locale '" << locale_ << "'";
                    }
                }
                position = match.end;
                continue;
            }
            result.push_back('{');
            ++position;
            continue;
        }

        if (value == '}') {
            if (position + 1U < text.size() && text[position + 1U] == '}') {
                result.push_back('}');
                position += 2U;
            } else {
                result.push_back('}');
                ++position;
            }
            continue;
        }

        result.push_back(value);
        ++position;
    }
    return result;
}

const MissingKeySet& LocalizationService::missingKeys() const noexcept { return missingKeys_; }

void LocalizationService::rebuildFallbackChain() {
    fallbackChain_.clear();
    std::unordered_set<std::string> visited;

    const auto visit = [this, &visited](const auto& self, std::string_view tag) -> void {
        if (tag.empty() || !visited.insert(std::string(tag)).second) {
            return;
        }
        fallbackChain_.emplace_back(tag);
        const LocaleInfo* info = catalog_.find(tag);
        if (info == nullptr) {
            return;
        }
        for (const std::string& fallback : info->fallbacks) {
            self(self, fallback);
        }
    };

    visit(visit, locale_);
    if (!visited.contains(catalog_.defaultLocale)) {
        fallbackChain_.push_back(catalog_.defaultLocale);
    }
}

} // namespace hbn::l10n