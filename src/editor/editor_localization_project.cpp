#include <hbn/editor/editor_localization_project.hpp>

#include <hbn/editor/editor_command_stack.hpp>
#include <hbn/l10n/localization.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)
#include <parcel/assets/json.hpp>
#endif

#if defined(HBN_EDITOR_HAS_L10N)

namespace hbn::editor {
namespace {

using Tables = std::unordered_map<std::string, l10n::TranslationTable>;

void setError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

std::string trim(std::string_view value) {
    std::size_t begin = 0;
    while (begin < value.size() && std::isspace(static_cast<unsigned char>(value[begin])) != 0) {
        ++begin;
    }
    std::size_t end = value.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1])) != 0) {
        --end;
    }
    return std::string(value.substr(begin, end - begin));
}

bool readTextFile(const std::filesystem::path& path, std::string& out, std::string* error) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        setError(error, "could not read localization file: " + path.string());
        return false;
    }
    out.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    return true;
}

bool fileExists(const std::filesystem::path& root, std::string_view relative) {
    if (relative.empty()) {
        return false;
    }
    const std::filesystem::path path(relative);
    const std::filesystem::path resolved = path.is_absolute() ? path : root / path;
    std::error_code error;
    return std::filesystem::is_regular_file(resolved, error) && !error;
}

std::string quoteCommandArgument(std::string_view value) {
    std::string quoted = "\"";
    for (const char character : value) {
        if (character == '"') {
            quoted += "\\\"";
        } else {
            quoted.push_back(character);
        }
    }
    quoted.push_back('"');
    return quoted;
}

bool resourceTypeFromName(std::string_view name, LocalizationResourceType& type) {
    if (name == "image" || name == "texture") {
        type = LocalizationResourceType::Image;
        return true;
    }
    if (name == "font") {
        type = LocalizationResourceType::Font;
        return true;
    }
    if (name == "audio") {
        type = LocalizationResourceType::Audio;
        return true;
    }
    if (name == "timeline") {
        type = LocalizationResourceType::Timeline;
        return true;
    }
    return false;
}

std::string_view resourceTypeName(LocalizationResourceType type) {
    switch (type) {
    case LocalizationResourceType::Image:
        return "image";
    case LocalizationResourceType::Font:
        return "font";
    case LocalizationResourceType::Audio:
        return "audio";
    case LocalizationResourceType::Timeline:
        return "timeline";
    }
    return "image";
}

std::string escapeJson(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const char character : value) {
        switch (character) {
        case '\\':
            result += "\\\\";
            break;
        case '"':
            result += "\\\"";
            break;
        case '\n':
            result += "\\n";
            break;
        case '\r':
            result += "\\r";
            break;
        case '\t':
            result += "\\t";
            break;
        default:
            result.push_back(character);
            break;
        }
    }
    return result;
}

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)
bool parseResources(std::string_view text, const std::vector<LocalizationLocale>& locales,
                    std::string_view defaultLocale, const std::filesystem::path& sourceRoot,
                    std::vector<LocalizationResourceRow>& resources, std::string* error) {
    const auto parsed = parcel::assets::ParseJson(text);
    if (!parsed) {
        setError(error, "invalid resources.json: " + parsed.GetError().ToString());
        return false;
    }
    const parcel::assets::JsonValue& root = parsed.Value();
    const parcel::assets::JsonValue* list = root.IsObject() ? root.Find("resources") : nullptr;
    if (list == nullptr || !list->IsArray()) {
        setError(error, "resources.json field 'resources' must be an array");
        return false;
    }

    std::unordered_set<std::string> addresses;
    resources.clear();
    for (const parcel::assets::JsonValue& item : list->array_value) {
        if (!item.IsObject()) {
            setError(error, "resources.json entries must be objects");
            return false;
        }
        const parcel::assets::JsonValue* address = item.Find("address");
        const parcel::assets::JsonValue* type = item.Find("type");
        if (address == nullptr || !address->IsString() || address->string_value.empty()) {
            setError(error, "resources.json entry address is invalid");
            return false;
        }
        if (!addresses.insert(address->string_value).second) {
            setError(error, "duplicate resource address: " + address->string_value);
            return false;
        }
        if (type == nullptr || !type->IsString() || type->string_value.empty()) {
            setError(error, "resources.json entry type is invalid: " + address->string_value);
            return false;
        }

        LocalizationResourceRow row;
        row.address = address->string_value;
        row.typeName = type->string_value;
        if (!resourceTypeFromName(row.typeName, row.type)) {
            row.type = LocalizationResourceType::Image;
        }
        row.sources.resize(locales.size());
        row.statuses.resize(locales.size(), LocalizationResourceStatus::Fallback);
        if (const parcel::assets::JsonValue* sources = item.Find("sources"); sources != nullptr) {
            if (!sources->IsObject()) {
                setError(error, "resources.json sources must be an object: " + row.address);
                return false;
            }
            for (const auto& [tag, value] : sources->object_value) {
                if (!value.IsString()) {
                    setError(error, "resources.json source must be a string: " + row.address);
                    return false;
                }
                for (std::size_t index = 0; index < locales.size(); ++index) {
                    if (locales[index].tag == tag) {
                        row.sources[index] = value.string_value;
                        break;
                    }
                }
            }
        }
        if (const parcel::assets::JsonValue* defaultSource = item.Find("default");
            defaultSource != nullptr) {
            if (!defaultSource->IsString()) {
                setError(error, "resources.json default must be a string: " + row.address);
                return false;
            }
            row.defaultSource = defaultSource->string_value;
        } else {
            for (std::size_t index = 0; index < locales.size(); ++index) {
                if (locales[index].tag == defaultLocale) {
                    row.defaultSource = row.sources[index];
                    break;
                }
            }
        }

        const bool knownType = resourceTypeFromName(row.typeName, row.type);
        for (std::size_t index = 0; index < locales.size(); ++index) {
            if (!knownType) {
                row.statuses[index] = LocalizationResourceStatus::UnknownType;
                continue;
            }
            if (!row.sources[index].empty()) {
                row.statuses[index] = fileExists(sourceRoot, row.sources[index])
                                          ? LocalizationResourceStatus::Ok
                                          : LocalizationResourceStatus::Missing;
                continue;
            }
            if (locales[index].tag == defaultLocale) {
                row.statuses[index] = LocalizationResourceStatus::MissingDefault;
            } else {
                row.statuses[index] = LocalizationResourceStatus::Fallback;
            }
        }
        if (!row.defaultSource.empty() && !fileExists(sourceRoot, row.defaultSource)) {
            if (const auto found = std::find_if(
                    locales.begin(), locales.end(),
                    [&](const LocalizationLocale& locale) { return locale.tag == defaultLocale; });
                found != locales.end()) {
                row.statuses[static_cast<std::size_t>(found - locales.begin())] =
                    LocalizationResourceStatus::MissingDefault;
            }
        }
        resources.push_back(std::move(row));
    }
    return true;
}
#endif

bool writeTextAtomically(const std::filesystem::path& target, std::string_view text,
                         std::string* error) {
    std::error_code directoryError;
    if (target.has_parent_path()) {
        std::filesystem::create_directories(target.parent_path(), directoryError);
        if (directoryError) {
            setError(error,
                     "could not create localization directory: " + target.parent_path().string());
            return false;
        }
    }

    const std::filesystem::path temporary = target.string() + ".tmp";
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) {
            setError(error, "could not write localization file: " + target.string());
            return false;
        }
        output.write(text.data(), static_cast<std::streamsize>(text.size()));
        output.flush();
        if (!output) {
            setError(error, "could not finish writing localization file: " + target.string());
            return false;
        }
    }

    std::error_code fileError;
    std::filesystem::remove(target, fileError);
    fileError.clear();
    std::filesystem::rename(temporary, target, fileError);
    if (fileError) {
        setError(error, "could not finalize localization file: " + fileError.message());
        return false;
    }
    return true;
}

void collectDataL10nKeys(std::string_view text, std::unordered_set<std::string>& keys) {
    constexpr std::string_view attribute = "data-l10n";
    for (std::size_t position = 0; position < text.size();) {
        const std::size_t found = text.find(attribute, position);
        if (found == std::string_view::npos) {
            break;
        }
        const std::size_t after = found + attribute.size();
        if (after < text.size()) {
            const char next = text[after];
            if (std::isalnum(static_cast<unsigned char>(next)) != 0 || next == '-' || next == '_' ||
                next == ':') {
                position = after;
                continue;
            }
        }
        std::size_t cursor = after;
        while (cursor < text.size() &&
               std::isspace(static_cast<unsigned char>(text[cursor])) != 0) {
            ++cursor;
        }
        if (cursor >= text.size() || text[cursor] != '=') {
            position = after;
            continue;
        }
        ++cursor;
        while (cursor < text.size() &&
               std::isspace(static_cast<unsigned char>(text[cursor])) != 0) {
            ++cursor;
        }
        if (cursor >= text.size()) {
            break;
        }
        const char quote = text[cursor];
        if (quote != '"' && quote != '\'') {
            position = cursor;
            continue;
        }
        const std::size_t end = text.find(quote, cursor + 1U);
        if (end == std::string_view::npos) {
            break;
        }
        std::string key = trim(text.substr(cursor + 1U, end - cursor - 1U));
        if (!key.empty()) {
            keys.insert(std::move(key));
        }
        position = end + 1U;
    }
}

} // namespace

struct LocalizationProject::Impl {
    std::string directory;
    std::vector<LocalizationLocale> locales;
    std::string defaultLocale;
    Tables tables;
    std::vector<LocalizationRow> rows;
    std::unordered_map<std::string, std::size_t> rowIndex;
    std::unordered_set<std::string> usedKeys;
    std::vector<LocalizationResourceRow> resources;
    bool resourcesLoaded = false;
    bool usageScanned = false;
    bool dirty = false;
    EditorCommandStack history{128};

    [[nodiscard]] std::size_t localeIndex(std::string_view tag) const noexcept {
        for (std::size_t index = 0; index < locales.size(); ++index) {
            if (locales[index].tag == tag) {
                return index;
            }
        }
        return locales.size();
    }

    void rebuildRows() {
        std::set<std::string> keys;
        for (const auto& [tag, table] : tables) {
            (void)tag;
            for (const auto& [key, value] : table.entries) {
                (void)value;
                keys.insert(key);
            }
        }

        std::unordered_map<std::string, std::unordered_set<std::string>> placeholderMismatches;
        const auto defaultTable = tables.find(defaultLocale);
        if (defaultTable != tables.end()) {
            for (const LocalizationLocale& locale : locales) {
                if (locale.isDefault) {
                    continue;
                }
                const auto table = tables.find(locale.tag);
                if (table == tables.end()) {
                    continue;
                }
                std::vector<l10n::PlaceholderMismatch> mismatches;
                l10n::validatePlaceholders(defaultTable->second, table->second, mismatches);
                for (const l10n::PlaceholderMismatch& mismatch : mismatches) {
                    placeholderMismatches[mismatch.key].insert(locale.tag);
                }
            }
        }

        rows.clear();
        rowIndex.clear();
        rows.reserve(keys.size());
        for (const std::string& key : keys) {
            LocalizationRow row;
            row.key = key;
            row.values.resize(locales.size());
            row.statuses.resize(locales.size());
            row.usedInRml = !usageScanned || usedKeys.contains(key);

            for (std::size_t index = 0; index < locales.size(); ++index) {
                const LocalizationLocale& locale = locales[index];
                const auto table = tables.find(locale.tag);
                const std::string* cell = table == tables.end() ? nullptr : table->second.find(key);
                if (cell != nullptr) {
                    row.values[index] = *cell;
                }

                if (locale.isDefault) {
                    row.statuses[index] = cell == nullptr || cell->empty()
                                              ? LocalizationStatus::Missing
                                              : LocalizationStatus::Translated;
                    continue;
                }
                const std::string* defaultCell = nullptr;
                if (defaultTable != tables.end()) {
                    defaultCell = defaultTable->second.find(key);
                }
                if (defaultCell == nullptr) {
                    row.statuses[index] = LocalizationStatus::Extra;
                } else if (cell == nullptr || cell->empty()) {
                    row.statuses[index] = LocalizationStatus::Missing;
                } else if (placeholderMismatches[key].contains(locale.tag)) {
                    row.statuses[index] = LocalizationStatus::PlaceholderMismatch;
                } else {
                    row.statuses[index] = LocalizationStatus::Translated;
                }
            }

            rowIndex.emplace(row.key, rows.size());
            rows.push_back(std::move(row));
        }
    }

    void restoreTables(const Tables& snapshot) {
        tables = snapshot;
        dirty = true;
        rebuildRows();
    }

    void pushHistory(const Tables& before, const Tables& after) {
        history.push(EditorCommand{[this, before]() { restoreTables(before); },
                                   [this, after]() { restoreTables(after); }});
    }

    bool load(std::string_view directoryPath, std::string* error) {
        const std::filesystem::path root(directoryPath);
        std::error_code typeError;
        if (!std::filesystem::is_directory(root, typeError) || typeError) {
            setError(error, "localization directory is unavailable: " + root.string());
            return false;
        }

        std::string catalogText;
        if (!readTextFile(root / "catalog.json", catalogText, error)) {
            return false;
        }
        l10n::Catalog catalog;
        if (!l10n::parseCatalog(catalogText, catalog, error)) {
            return false;
        }

        Tables loadedTables;
        for (const l10n::LocaleInfo& source : catalog.locales) {
            LocalizationLocale locale;
            locale.tag = source.tag;
            locale.name = source.name;
            locale.fallbacks = source.fallbacks;
            locale.fonts = source.fonts;
            locale.isDefault = source.tag == catalog.defaultLocale;
            locales.push_back(std::move(locale));

            l10n::TranslationTable table;
            table.locale = source.tag;
            const std::filesystem::path tablePath = root / (source.tag + ".json");
            std::error_code existsError;
            if (std::filesystem::exists(tablePath, existsError) && !existsError) {
                std::string tableText;
                if (!readTextFile(tablePath, tableText, error) ||
                    !l10n::parseTranslationTable(source.tag, tableText, table, error)) {
                    return false;
                }
            }
            loadedTables.emplace(source.tag, std::move(table));
        }

        directory = root.string();
        defaultLocale = catalog.defaultLocale;
        tables = std::move(loadedTables);
        rebuildRows();
        dirty = false;
        return true;
    }
};

LocalizationProject::LocalizationProject() : impl_(std::make_unique<Impl>()) {}
LocalizationProject::~LocalizationProject() = default;

bool LocalizationProject::load(std::string_view directory, std::string* error) {
    auto next = std::make_unique<Impl>();
    if (error != nullptr) {
        error->clear();
    }
    if (directory.empty()) {
        setError(error, "localization directory is empty");
        return false;
    }
    if (!next->load(directory, error)) {
        return false;
    }
    impl_ = std::move(next);
    return true;
}

void LocalizationProject::clear() { impl_ = std::make_unique<Impl>(); }

bool LocalizationProject::loaded() const noexcept {
    return impl_ != nullptr && !impl_->locales.empty() && !impl_->defaultLocale.empty();
}

std::string_view LocalizationProject::directory() const noexcept {
    return impl_ == nullptr ? std::string_view{} : std::string_view(impl_->directory);
}

std::string_view LocalizationProject::defaultLocale() const noexcept {
    return impl_ == nullptr ? std::string_view{} : std::string_view(impl_->defaultLocale);
}

std::span<const LocalizationLocale> LocalizationProject::locales() const noexcept {
    return impl_ == nullptr ? std::span<const LocalizationLocale>{}
                            : std::span<const LocalizationLocale>(impl_->locales);
}

std::span<const LocalizationRow> LocalizationProject::rows() const noexcept {
    return impl_ == nullptr ? std::span<const LocalizationRow>{}
                            : std::span<const LocalizationRow>(impl_->rows);
}

const LocalizationRow* LocalizationProject::findRow(std::string_view key) const noexcept {
    if (impl_ == nullptr) {
        return nullptr;
    }
    const auto found = impl_->rowIndex.find(std::string(key));
    return found == impl_->rowIndex.end() ? nullptr : &impl_->rows[found->second];
}

const std::string* LocalizationProject::value(std::string_view key,
                                              std::string_view locale) const noexcept {
    if (impl_ == nullptr) {
        return nullptr;
    }
    const auto table = impl_->tables.find(std::string(locale));
    return table == impl_->tables.end() ? nullptr : table->second.find(key);
}

bool LocalizationProject::setValue(std::string_view key, std::string_view locale,
                                   std::string_view value, std::string* error) {
    if (!loaded() || key.empty()) {
        setError(error, "localization project is not loaded or the key is empty");
        return false;
    }
    if (impl_->localeIndex(locale) == impl_->locales.size()) {
        setError(error, "unknown localization locale: " + std::string(locale));
        return false;
    }

    Tables before = impl_->tables;
    auto& entries = impl_->tables[std::string(locale)].entries;
    if (value.empty()) {
        entries.erase(std::string(key));
    } else {
        entries[std::string(key)] = std::string(value);
    }
    impl_->dirty = true;
    impl_->rebuildRows();
    impl_->pushHistory(before, impl_->tables);
    return true;
}

bool LocalizationProject::setRowValues(std::string_view key, std::span<const std::string> values,
                                       std::string* error) {
    if (!loaded() || findRow(key) == nullptr) {
        setError(error, "localization key does not exist");
        return false;
    }
    if (values.size() != impl_->locales.size()) {
        setError(error, "localization row has the wrong locale count");
        return false;
    }

    Tables before = impl_->tables;
    for (std::size_t index = 0; index < impl_->locales.size(); ++index) {
        auto& entries = impl_->tables[impl_->locales[index].tag].entries;
        if (values[index].empty()) {
            entries.erase(std::string(key));
        } else {
            entries[std::string(key)] = values[index];
        }
    }
    impl_->dirty = true;
    impl_->rebuildRows();
    impl_->pushHistory(before, impl_->tables);
    return true;
}

bool LocalizationProject::addKey(std::string_view key, std::string* error) {
    if (!loaded() || key.empty()) {
        setError(error, "localization project is not loaded or the key is empty");
        return false;
    }
    if (findRow(key) != nullptr) {
        setError(error, "localization key already exists: " + std::string(key));
        return false;
    }

    Tables before = impl_->tables;
    for (const LocalizationLocale& locale : impl_->locales) {
        impl_->tables[locale.tag].entries.emplace(std::string(key), std::string{});
    }
    impl_->dirty = true;
    impl_->rebuildRows();
    impl_->pushHistory(before, impl_->tables);
    return true;
}

bool LocalizationProject::removeKey(std::string_view key, std::string* error) {
    if (findRow(key) == nullptr) {
        setError(error, "localization key does not exist");
        return false;
    }

    Tables before = impl_->tables;
    for (auto& [tag, table] : impl_->tables) {
        (void)tag;
        table.entries.erase(std::string(key));
    }
    impl_->dirty = true;
    impl_->rebuildRows();
    impl_->pushHistory(before, impl_->tables);
    return true;
}

bool LocalizationProject::renameKey(std::string_view key, std::string_view newKey,
                                    std::string* error) {
    if (findRow(key) == nullptr) {
        setError(error, "localization key does not exist");
        return false;
    }
    if (newKey.empty()) {
        setError(error, "localization key is empty");
        return false;
    }
    if (key == newKey) {
        return true;
    }
    if (findRow(newKey) != nullptr) {
        setError(error, "localization key already exists: " + std::string(newKey));
        return false;
    }

    Tables before = impl_->tables;
    for (auto& [tag, table] : impl_->tables) {
        (void)tag;
        const auto found = table.entries.find(std::string(key));
        if (found == table.entries.end()) {
            continue;
        }
        std::string value = std::move(found->second);
        table.entries.erase(found);
        table.entries.emplace(std::string(newKey), std::move(value));
    }
    impl_->dirty = true;
    impl_->rebuildRows();
    impl_->pushHistory(before, impl_->tables);
    return true;
}

bool LocalizationProject::copyDefaultTo(std::string_view locale, std::string* error) {
    if (!loaded()) {
        setError(error, "localization project is not loaded");
        return false;
    }
    const std::size_t index = impl_->localeIndex(locale);
    if (index == impl_->locales.size()) {
        setError(error, "unknown localization locale: " + std::string(locale));
        return false;
    }
    if (impl_->locales[index].isDefault) {
        return true;
    }

    const auto defaultTable = impl_->tables.find(impl_->defaultLocale);
    if (defaultTable == impl_->tables.end()) {
        setError(error, "default localization table is missing");
        return false;
    }

    Tables before = impl_->tables;
    l10n::TranslationTable target;
    target.locale = std::string(locale);
    target.entries = defaultTable->second.entries;
    impl_->tables[std::string(locale)] = std::move(target);
    impl_->dirty = true;
    impl_->rebuildRows();
    impl_->pushHistory(before, impl_->tables);
    return true;
}

bool LocalizationProject::save(std::string* error) {
    if (!loaded()) {
        setError(error, "localization project is not loaded");
        return false;
    }
    if (error != nullptr) {
        error->clear();
    }

    l10n::Catalog catalog;
    catalog.defaultLocale = impl_->defaultLocale;
    for (const LocalizationLocale& locale : impl_->locales) {
        l10n::LocaleInfo info;
        info.tag = locale.tag;
        info.name = locale.name;
        info.fallbacks = locale.fallbacks;
        info.fonts = locale.fonts;
        catalog.locales.push_back(std::move(info));
    }

    const std::filesystem::path root(impl_->directory);
    if (!writeTextAtomically(root / "catalog.json", l10n::serializeCatalog(catalog), error)) {
        return false;
    }
    for (const LocalizationLocale& locale : impl_->locales) {
        const auto table = impl_->tables.find(locale.tag);
        if (table == impl_->tables.end()) {
            continue;
        }
        if (!writeTextAtomically(root / (locale.tag + ".json"),
                                 l10n::serializeTranslationTable(table->second), error)) {
            return false;
        }
    }
    impl_->dirty = false;
    return true;
}

bool LocalizationProject::scanRmlUsage(std::string_view root, std::string* error) {
    if (!loaded()) {
        setError(error, "localization project is not loaded");
        return false;
    }
    const std::filesystem::path directory(root);
    std::error_code typeError;
    if (!std::filesystem::is_directory(directory, typeError) || typeError) {
        setError(error, "RML usage directory is unavailable: " + directory.string());
        return false;
    }

    std::unordered_set<std::string> keys;
    std::error_code iteratorError;
    std::filesystem::recursive_directory_iterator iterator(
        directory, std::filesystem::directory_options::skip_permission_denied, iteratorError);
    if (iteratorError) {
        setError(error, "could not scan RML usage: " + iteratorError.message());
        return false;
    }
    const std::filesystem::recursive_directory_iterator end;
    while (iterator != end) {
        std::error_code entryError;
        if (iterator->is_regular_file(entryError) && !entryError) {
            std::string extension = iterator->path().extension().string();
            std::transform(
                extension.begin(), extension.end(), extension.begin(),
                [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
            if (extension == ".rml") {
                std::string text;
                if (!readTextFile(iterator->path(), text, error)) {
                    return false;
                }
                collectDataL10nKeys(text, keys);
            }
        }
        iterator.increment(iteratorError);
        if (iteratorError) {
            setError(error, "could not finish scanning RML usage: " + iteratorError.message());
            return false;
        }
    }

    impl_->usedKeys = std::move(keys);
    impl_->usageScanned = true;
    impl_->rebuildRows();
    return true;
}

bool LocalizationProject::validate(LocalizationValidation& validation) const {
    validation = {};
    if (impl_ == nullptr) {
        return false;
    }
    validation.usageScanned = impl_->usageScanned;
    for (const LocalizationRow& row : impl_->rows) {
        for (const LocalizationStatus status : row.statuses) {
            switch (status) {
            case LocalizationStatus::Translated:
                break;
            case LocalizationStatus::Missing:
                ++validation.missing;
                break;
            case LocalizationStatus::Extra:
                ++validation.extra;
                break;
            case LocalizationStatus::PlaceholderMismatch:
                ++validation.placeholderMismatches;
                break;
            }
        }
        if (impl_->usageScanned && !row.usedInRml) {
            ++validation.unusedKeys;
        }
    }
    return true;
}

bool LocalizationProject::loadResources(std::string_view sourceRoot, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (impl_ == nullptr || impl_->directory.empty()) {
        setError(error, "localization project is not loaded");
        return false;
    }
#if !defined(HBN_EDITOR_HAS_PARCEL_JSON)
    (void)sourceRoot;
    setError(error, "resource manifest support requires Parcel JSON");
    return false;
#else
    std::vector<LocalizationResourceRow> loaded;
    std::string parsedError;
    const std::filesystem::path root(impl_->directory);
    std::error_code existsError;
    const std::filesystem::path manifest = root / "resources.json";
    if (std::filesystem::exists(manifest, existsError) && !existsError) {
        std::string text;
        if (!readTextFile(manifest, text, &parsedError) ||
            !parseResources(text, impl_->locales, impl_->defaultLocale,
                            std::filesystem::path(sourceRoot), loaded, &parsedError)) {
            setError(error, std::move(parsedError));
            return false;
        }
    }
    impl_->resources = std::move(loaded);
    impl_->resourcesLoaded = true;
    return true;
#endif
}

bool LocalizationProject::saveResources(std::string* error) {
    if (impl_ == nullptr || impl_->directory.empty()) {
        setError(error, "localization project is not loaded");
        return false;
    }
    std::string json = "{\n  \"schema\": 1,\n  \"resources\": [";
    if (!impl_->resources.empty()) {
        json.push_back('\n');
    }
    for (std::size_t index = 0; index < impl_->resources.size(); ++index) {
        const LocalizationResourceRow& row = impl_->resources[index];
        json += "    {\"address\": \"" + escapeJson(row.address) + "\", \"type\": \"" +
                escapeJson(row.typeName.empty() ? std::string(resourceTypeName(row.type))
                                                : row.typeName) +
                "\"";
        if (!row.defaultSource.empty()) {
            json += ", \"default\": \"" + escapeJson(row.defaultSource) + "\"";
        }
        json += ", \"sources\": {";
        bool first = true;
        for (std::size_t localeIndex = 0; localeIndex < impl_->locales.size(); ++localeIndex) {
            if (row.sources[localeIndex].empty()) {
                continue;
            }
            if (!first) {
                json += ", ";
            }
            first = false;
            json += "\"" + escapeJson(impl_->locales[localeIndex].tag) + "\": \"" +
                    escapeJson(row.sources[localeIndex]) + "\"";
        }
        json += "}}";
        if (index + 1U != impl_->resources.size()) {
            json.push_back(',');
        }
        json.push_back('\n');
    }
    json += "  ]\n}\n";
    if (!writeTextAtomically(std::filesystem::path(impl_->directory) / "resources.json", json,
                             error)) {
        return false;
    }
    impl_->resourcesLoaded = true;
    return true;
}

std::span<const LocalizationResourceRow> LocalizationProject::resources() const noexcept {
    return impl_ == nullptr ? std::span<const LocalizationResourceRow>{}
                            : std::span<const LocalizationResourceRow>(impl_->resources);
}

bool LocalizationProject::resourcesLoaded() const noexcept {
    return impl_ != nullptr && impl_->resourcesLoaded;
}

bool LocalizationProject::validateResources(LocalizationResourceValidation& validation,
                                            const LocalizationAddressLookup& addressExists) const {
    validation = {};
    if (impl_ == nullptr) {
        return false;
    }
    for (const LocalizationResourceRow& row : impl_->resources) {
        if (addressExists && !addressExists(row.address)) {
            ++validation.missingAddresses;
        }
        LocalizationResourceType ignoredType = LocalizationResourceType::Image;
        if (!resourceTypeFromName(row.typeName, ignoredType)) {
            ++validation.unknownTypes;
        }
        for (const LocalizationResourceStatus status : row.statuses) {
            switch (status) {
            case LocalizationResourceStatus::Ok:
                break;
            case LocalizationResourceStatus::Missing:
                ++validation.missingSources;
                break;
            case LocalizationResourceStatus::Fallback:
                ++validation.fallbackSources;
                break;
            case LocalizationResourceStatus::UnknownType:
                break;
            case LocalizationResourceStatus::MissingDefault:
                ++validation.missingDefaults;
                break;
            }
        }
    }
    return true;
}

std::string LocalizationProject::buildCommand(std::string_view locale,
                                              const LocalizationBuildOptions& options,
                                              std::string* error) const {
    if (impl_ == nullptr || impl_->directory.empty()) {
        setError(error, "localization project is not loaded");
        return {};
    }
    if (locale.empty()) {
        setError(error, "language pack locale is empty");
        return {};
    }
    if (options.basePackage.empty() || options.outputRoot.empty()) {
        setError(error, "language pack base package and output root are required");
        return {};
    }
    if (options.toolPath.empty()) {
        setError(error, "language pack tool path is empty");
        return {};
    }

    const std::filesystem::path directory(impl_->directory);
    std::vector<std::string> arguments;
    arguments.push_back(quoteCommandArgument(options.toolPath));
    arguments.push_back(quoteCommandArgument("--base-package=" + options.basePackage));
    arguments.push_back(
        quoteCommandArgument("--resources=" + (directory / "resources.json").string()));
    if (!options.sourceRoot.empty()) {
        arguments.push_back(quoteCommandArgument("--source-root=" + options.sourceRoot));
    }
    arguments.push_back(quoteCommandArgument(
        "--catalog=" + (options.catalogFile.empty() ? (directory / "catalog.json").string()
                                                    : options.catalogFile)));
    arguments.push_back(
        quoteCommandArgument("--l10n=" + (directory / (std::string(locale) + ".json")).string()));
    arguments.push_back(quoteCommandArgument("--locale=" + std::string(locale)));
    arguments.push_back(quoteCommandArgument("--output=" + options.outputRoot));
    if (!options.target.empty()) {
        arguments.push_back(quoteCommandArgument("--target=" + options.target));
    }
    if (options.jobs > 0) {
        arguments.push_back(quoteCommandArgument("--jobs=" + std::to_string(options.jobs)));
    }
    if (!options.package.empty()) {
        arguments.push_back(quoteCommandArgument("--package=" + options.package));
    }
    if (!options.name.empty()) {
        arguments.push_back(quoteCommandArgument("--name=" + options.name));
    }
    if (!options.version.empty()) {
        arguments.push_back(quoteCommandArgument("--version=" + options.version));
    }
    if (!options.engine.empty()) {
        arguments.push_back(quoteCommandArgument("--engine=" + options.engine));
    }
    if (!options.fallback.empty()) {
        arguments.push_back(quoteCommandArgument("--fallback=" + options.fallback));
    }
    if (!options.baseUrl.empty()) {
        arguments.push_back(quoteCommandArgument("--base-url=" + options.baseUrl));
    }
    if (options.force) {
        arguments.emplace_back("--force");
    }
    std::string command;
    for (const std::string& argument : arguments) {
        if (!command.empty()) {
            command.push_back(' ');
        }
        command += argument;
    }
    if (error != nullptr) {
        error->clear();
    }
    return command;
}

bool LocalizationProject::dirty() const noexcept { return impl_ != nullptr && impl_->dirty; }

bool LocalizationProject::usageScanned() const noexcept {
    return impl_ != nullptr && impl_->usageScanned;
}

bool LocalizationProject::canUndo() const noexcept {
    return impl_ != nullptr && impl_->history.canUndo();
}

bool LocalizationProject::canRedo() const noexcept {
    return impl_ != nullptr && impl_->history.canRedo();
}

bool LocalizationProject::undo() { return impl_ != nullptr && impl_->history.undo(); }

bool LocalizationProject::redo() { return impl_ != nullptr && impl_->history.redo(); }

} // namespace hbn::editor

#else

namespace hbn::editor {

struct LocalizationProject::Impl {};

LocalizationProject::LocalizationProject() : impl_(std::make_unique<Impl>()) {}
LocalizationProject::~LocalizationProject() = default;

bool LocalizationProject::load(std::string_view, std::string* error) {
    if (error != nullptr) {
        *error = "localization support is disabled";
    }
    return false;
}
void LocalizationProject::clear() { impl_ = std::make_unique<Impl>(); }
bool LocalizationProject::loaded() const noexcept { return false; }
std::string_view LocalizationProject::directory() const noexcept { return {}; }
std::string_view LocalizationProject::defaultLocale() const noexcept { return {}; }
std::span<const LocalizationLocale> LocalizationProject::locales() const noexcept { return {}; }
std::span<const LocalizationRow> LocalizationProject::rows() const noexcept { return {}; }
const LocalizationRow* LocalizationProject::findRow(std::string_view) const noexcept {
    return nullptr;
}
const std::string* LocalizationProject::value(std::string_view, std::string_view) const noexcept {
    return nullptr;
}
bool LocalizationProject::setValue(std::string_view, std::string_view, std::string_view,
                                   std::string* error) {
    if (error != nullptr) {
        *error = "localization support is disabled";
    }
    return false;
}
bool LocalizationProject::setRowValues(std::string_view, std::span<const std::string>,
                                       std::string* error) {
    if (error != nullptr) {
        *error = "localization support is disabled";
    }
    return false;
}
bool LocalizationProject::addKey(std::string_view, std::string* error) {
    if (error != nullptr) {
        *error = "localization support is disabled";
    }
    return false;
}
bool LocalizationProject::removeKey(std::string_view, std::string* error) {
    if (error != nullptr) {
        *error = "localization support is disabled";
    }
    return false;
}
bool LocalizationProject::renameKey(std::string_view, std::string_view, std::string* error) {
    if (error != nullptr) {
        *error = "localization support is disabled";
    }
    return false;
}
bool LocalizationProject::copyDefaultTo(std::string_view, std::string* error) {
    if (error != nullptr) {
        *error = "localization support is disabled";
    }
    return false;
}
bool LocalizationProject::save(std::string* error) {
    if (error != nullptr) {
        *error = "localization support is disabled";
    }
    return false;
}
bool LocalizationProject::scanRmlUsage(std::string_view, std::string* error) {
    if (error != nullptr) {
        *error = "localization support is disabled";
    }
    return false;
}
bool LocalizationProject::validate(LocalizationValidation& validation) const {
    validation = {};
    return false;
}
bool LocalizationProject::loadResources(std::string_view, std::string* error) {
    if (error != nullptr) {
        *error = "localization support is disabled";
    }
    return false;
}
bool LocalizationProject::saveResources(std::string* error) {
    if (error != nullptr) {
        *error = "localization support is disabled";
    }
    return false;
}
std::span<const LocalizationResourceRow> LocalizationProject::resources() const noexcept {
    return {};
}
bool LocalizationProject::resourcesLoaded() const noexcept { return false; }
bool LocalizationProject::validateResources(LocalizationResourceValidation& validation,
                                            const LocalizationAddressLookup&) const {
    validation = {};
    return false;
}
std::string LocalizationProject::buildCommand(std::string_view, const LocalizationBuildOptions&,
                                              std::string* error) const {
    if (error != nullptr) {
        *error = "localization support is disabled";
    }
    return {};
}
bool LocalizationProject::dirty() const noexcept { return false; }
bool LocalizationProject::usageScanned() const noexcept { return false; }
bool LocalizationProject::canUndo() const noexcept { return false; }
bool LocalizationProject::canRedo() const noexcept { return false; }
bool LocalizationProject::undo() { return false; }
bool LocalizationProject::redo() { return false; }

} // namespace hbn::editor

#endif