#include <hbn/editor/editor_localization.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(HBN_EDITOR_HAS_L10N)
#include <hbn/l10n/localization.hpp>
#endif

namespace hbn::editor {
namespace {

std::string gLanguage;
std::unordered_map<std::string, std::string> gEntries;
std::vector<std::pair<std::string, std::string>> gPrefixes;
std::unordered_map<std::string, std::string> gDynamicCache;

std::string loadTextFile(const std::filesystem::path& path, std::string* error) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        if (error != nullptr) {
            *error = "could not read editor translation file: " + path.string();
        }
        return {};
    }
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

std::string resolvePath(std::string_view locale, std::string_view requestedPath) {
    std::error_code error;
    if (!requestedPath.empty()) {
        return std::string(requestedPath);
    }

    const std::string fileName = std::string(locale) + ".json";
    const std::string builtIn = defaultEditorTranslationPath(locale);
    if (!builtIn.empty() && std::filesystem::exists(builtIn, error) && !error) {
        return builtIn;
    }

    error.clear();
    const std::filesystem::path working =
        std::filesystem::current_path(error) / "editor" / "l10n" / fileName;
    if (!error && std::filesystem::exists(working, error) && !error) {
        return working.string();
    }
    return builtIn;
}

void rebuildPrefixes() {
    gPrefixes.clear();
    gDynamicCache.clear();
    for (const auto& [key, value] : gEntries) {
        if (key.size() > 2 && key.ends_with(": ")) {
            gPrefixes.emplace_back(key, value);
        }
    }
    std::sort(gPrefixes.begin(), gPrefixes.end(), [](const auto& left, const auto& right) {
        return left.first.size() > right.first.size();
    });
}

void resetLanguage() noexcept {
    gLanguage = std::string(kEditorEnglishLanguage);
    gEntries.clear();
    gPrefixes.clear();
    gDynamicCache.clear();
}

} // namespace

std::string defaultEditorTranslationPath(std::string_view locale) {
#if defined(HBN_EDITOR_L10N_DIR)
    return (std::filesystem::path(HBN_EDITOR_L10N_DIR) / (std::string(locale) + ".json")).string();
#else
    (void)locale;
    return {};
#endif
}

bool setEditorLanguage(std::string_view locale, std::string_view translationPath,
                       std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (locale.empty() || locale == kEditorEnglishLanguage || locale.starts_with("en-")) {
        resetLanguage();
        return true;
    }

    const std::string resolvedLocale =
        locale.starts_with("zh") ? std::string(kEditorChineseLanguage) : std::string(locale);

#if !defined(HBN_EDITOR_HAS_L10N)
    resetLanguage();
    if (error != nullptr) {
        *error = "editor localization support is disabled";
    }
    return false;
#else
    const std::string path = resolvePath(resolvedLocale, translationPath);
    const std::string json = loadTextFile(path, error);
    if (json.empty() && error != nullptr && !error->empty()) {
        resetLanguage();
        return false;
    }

    l10n::TranslationTable table;
    if (!l10n::parseTranslationTable(resolvedLocale, json, table, error)) {
        resetLanguage();
        if (error != nullptr && error->empty()) {
            *error = "editor translation table is invalid";
        }
        return false;
    }

    gLanguage = resolvedLocale;
    gEntries = std::move(table.entries);
    rebuildPrefixes();
    return true;
#endif
}

std::string_view editorLanguage() noexcept { return gLanguage; }

const char* tr(const char* text) {
    if (text == nullptr || gEntries.empty()) {
        return text;
    }
    const auto found = gEntries.find(text);
    if (found != gEntries.end()) {
        return found->second.c_str();
    }

    const std::string_view source(text);
    for (const auto& [prefix, value] : gPrefixes) {
        if (source.size() > prefix.size() && source.starts_with(prefix)) {
            std::string formatted = value;
            formatted.append(source.substr(prefix.size()));
            const auto inserted =
                gDynamicCache.insert_or_assign(std::string(source), std::move(formatted));
            return inserted.first->second.c_str();
        }
    }
    return text;
}

std::string trId(std::string_view label, std::string_view id) {
    const std::string labelText(label);
    std::string result = tr(labelText.c_str());
    result += "###";
    result += id;
    return result;
}

bool hasEditorTranslation(std::string_view key) {
    return gEntries.find(std::string(key)) != gEntries.end();
}

} // namespace hbn::editor