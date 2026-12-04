#include "lang_pack.hpp"

#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/json.hpp>
#include <parcel/assets/raw_file_asset.hpp>
#include <parcel/assets/serializers.hpp>
#include <parcel/assets/texture_asset.hpp>
#include <parcel/core/guid.hpp>
#include <parcel/core/hash.hpp>
#include <parcel/import/importers.hpp>
#include <parcel/import/meta.hpp>
#include <parcel/import/pipeline.hpp>
#include <parcel/pack/pack.hpp>
#include <parcel/serialize/manifest.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <fstream>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hbn::lang_pack {
namespace {

namespace fs = std::filesystem;

using parcel::assets::JsonType;
using parcel::assets::JsonValue;

struct LocalizedResource {
    std::string address;
    std::string type;
    fs::path source;
    parcel::core::AssetGuid baseGuid;
    std::string baseType;
};

struct TranslationEntry {
    std::string key;
    std::string value;
};

struct FileDigest {
    std::string path;
    std::uintmax_t size = 0;
    std::string sha256;
};

struct PublishedPack {
    std::string tag;
    std::string name;
    std::string version;
    std::string baseUrl;
    std::uintmax_t size = 0;
};

std::string toUtf8(const fs::path& path) {
    const std::u8string value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

std::string toGenericUtf8(const fs::path& path) {
    const std::u8string value = path.generic_u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

fs::path pathFromUtf8(std::string_view value) {
    std::u8string text;
    text.assign(reinterpret_cast<const char8_t*>(value.data()), value.size());
    return fs::path(text);
}

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

bool readBytes(const fs::path& path, std::vector<std::byte>& output, std::string* error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return fail(error, "cannot open source file: " + toUtf8(path));
    }
    file.seekg(0, std::ios::end);
    const std::streampos end = file.tellg();
    if (end < 0) {
        return fail(error, "cannot measure source file: " + toUtf8(path));
    }
    file.seekg(0, std::ios::beg);
    output.resize(static_cast<std::size_t>(end));
    if (!output.empty()) {
        file.read(reinterpret_cast<char*>(output.data()),
                  static_cast<std::streamsize>(output.size()));
        if (!file) {
            return fail(error, "cannot read source file: " + toUtf8(path));
        }
    }
    return true;
}

bool writeBytes(const fs::path& path, std::span<const std::byte> bytes, std::string* error) {
    std::error_code fsError;
    const fs::path parent = path.parent_path();
    if (!parent.empty()) {
        fs::create_directories(parent, fsError);
        if (fsError) {
            return fail(error,
                        "cannot create directory " + toUtf8(parent) + ": " + fsError.message());
        }
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        return fail(error, "cannot write file: " + toUtf8(path));
    }
    if (!bytes.empty()) {
        file.write(reinterpret_cast<const char*>(bytes.data()),
                   static_cast<std::streamsize>(bytes.size()));
    }
    if (!file) {
        return fail(error, "failed to write file: " + toUtf8(path));
    }
    return true;
}

bool writeText(const fs::path& path, std::string_view text, std::string* error) {
    return writeBytes(
        path,
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(text.data()), text.size()),
        error);
}

std::string quoteJsonString(std::string_view value) {
    std::string out;
    out.reserve(value.size() + 2U);
    out.push_back('"');
    for (const char character : value) {
        const auto byte = static_cast<unsigned char>(character);
        switch (character) {
        case '"':
            out.append("\\\"");
            break;
        case '\\':
            out.append("\\\\");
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
            if (byte < 0x20) {
                static constexpr char kHex[] = "0123456789abcdef";
                out.append("\\u00");
                out.push_back(kHex[byte >> 4U]);
                out.push_back(kHex[byte & 0x0fU]);
            } else {
                out.push_back(character);
            }
            break;
        }
    }
    out.push_back('"');
    return out;
}

bool safeRelativeValue(std::string_view value) {
    const fs::path path = pathFromUtf8(value);
    if (path.empty() || path.is_absolute() || path.has_root_name() || path.has_root_directory()) {
        return false;
    }
    for (const fs::path& component : path) {
        if (component == "..") {
            return false;
        }
    }
    return true;
}

bool validPackageName(std::string_view value) {
    if (value.empty()) {
        return false;
    }
    return std::all_of(value.begin(), value.end(), [](const char character) {
        const auto byte = static_cast<unsigned char>(character);
        return std::isalnum(byte) != 0 || character == '_' || character == '-' || character == '.';
    });
}

bool validLocale(std::string_view value) {
    if (value.empty() || value == "." || value == "..") {
        return false;
    }
    return std::all_of(value.begin(), value.end(), [](const char character) {
        const auto byte = static_cast<unsigned char>(character);
        return std::isalnum(byte) != 0 || character == '_' || character == '-' || character == '.';
    });
}

bool readResources(const BuildOptions& options, std::vector<LocalizedResource>& resources,
                   std::vector<std::string>& skipped, std::string* error) {
    std::vector<std::byte> bytes;
    if (!readBytes(options.resourcesFile, bytes, error)) {
        return false;
    }
    const std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    auto parsed = parcel::assets::ParseJson(text);
    if (!parsed) {
        return fail(error, "invalid resources.json: " + parsed.GetError().ToString());
    }
    const JsonValue& root = parsed.Value();
    if (!root.IsObject()) {
        return fail(error, "resources.json root must be an object");
    }
    if (const JsonValue* schema = root.Find("schema");
        schema != nullptr && (!schema->IsNumber() || schema->number_value != 1.0)) {
        return fail(error, "resources.json schema must be 1");
    }
    const JsonValue* list = root.Find("resources");
    if (list == nullptr || !list->IsArray()) {
        return fail(error, "resources.json field 'resources' must be an array");
    }

    fs::path sourceRoot = options.sourceRoot;
    if (sourceRoot.empty()) {
        sourceRoot = options.resourcesFile.parent_path();
    }
    for (std::size_t index = 0; index < list->array_value.size(); ++index) {
        const JsonValue& item = list->array_value[index];
        if (!item.IsObject()) {
            return fail(error, "resources[" + std::to_string(index) + "] must be an object");
        }
        const JsonValue* address = item.Find("address");
        const JsonValue* type = item.Find("type");
        const JsonValue* sources = item.Find("sources");
        if (address == nullptr || !address->IsString() || address->string_value.empty()) {
            return fail(error, "resources[" + std::to_string(index) + "].address is invalid");
        }
        if (type == nullptr || !type->IsString() || type->string_value.empty()) {
            return fail(error, "resources[" + std::to_string(index) + "].type is invalid");
        }
        if (sources == nullptr || !sources->IsObject()) {
            return fail(error, "resources[" + std::to_string(index) + "].sources is invalid");
        }
        const JsonValue* source = sources->Find(options.locale);
        if (source == nullptr) {
            skipped.push_back(address->string_value);
            continue;
        }
        if (!source->IsString() || source->string_value.empty()) {
            return fail(error, "resources[" + std::to_string(index) + "] source " + options.locale +
                                   " is invalid");
        }
        fs::path sourcePath = pathFromUtf8(source->string_value);
        if (!sourcePath.is_absolute()) {
            sourcePath = sourceRoot / sourcePath;
        }
        std::error_code fsError;
        if (!fs::is_regular_file(sourcePath, fsError)) {
            return fail(error, "localized source is missing: " + toUtf8(sourcePath));
        }
        if (std::any_of(resources.begin(), resources.end(), [&](const LocalizedResource& entry) {
                return entry.address == address->string_value;
            })) {
            return fail(error, "duplicate resource address: " + address->string_value);
        }
        resources.push_back(LocalizedResource{
            address->string_value, type->string_value, std::move(sourcePath), {}, {}});
    }
    return true;
}

bool readCatalogMetadata(const BuildOptions& options, std::string& name, std::string& fallback,
                         std::vector<std::string>& fonts, std::string* error) {
    const fs::path path = options.catalogFile.empty()
                              ? options.resourcesFile.parent_path() / "catalog.json"
                              : options.catalogFile;
    std::error_code fsError;
    const bool exists = fs::exists(path, fsError);
    if (fsError) {
        return fail(error, "cannot inspect catalog " + toUtf8(path) + ": " + fsError.message());
    }
    if (!exists) {
        if (options.catalogFile.empty()) {
            return true;
        }
        return fail(error, "catalog is missing: " + toUtf8(path));
    }
    if (!fs::is_regular_file(path, fsError)) {
        return fail(error, fsError
                               ? "cannot inspect catalog " + toUtf8(path) + ": " + fsError.message()
                               : "catalog is not a regular file: " + toUtf8(path));
    }

    std::vector<std::byte> bytes;
    if (!readBytes(path, bytes, error)) {
        return false;
    }
    const std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    auto parsed = parcel::assets::ParseJson(text);
    if (!parsed) {
        return fail(error, "invalid catalog: " + parsed.GetError().ToString());
    }
    const JsonValue& root = parsed.Value();
    if (!root.IsObject()) {
        return fail(error, "catalog root must be an object");
    }
    if (const JsonValue* schema = root.Find("schema");
        schema != nullptr && (!schema->IsNumber() || schema->number_value != 1.0)) {
        return fail(error, "catalog schema must be 1");
    }
    const JsonValue* locales = root.Find("locales");
    if (locales == nullptr || !locales->IsArray()) {
        return fail(error, "catalog field 'locales' must be an array");
    }

    const JsonValue* locale = nullptr;
    for (const JsonValue& item : locales->array_value) {
        if (!item.IsObject()) {
            return fail(error, "catalog locales must be objects");
        }
        const JsonValue* tag = item.Find("tag");
        if (tag == nullptr || !tag->IsString()) {
            return fail(error, "catalog locale tag is invalid");
        }
        if (tag->string_value == options.locale) {
            locale = &item;
            break;
        }
    }
    if (locale == nullptr) {
        return fail(error, "catalog does not contain locale " + options.locale);
    }

    if (const JsonValue* localeName = locale->Find("name");
        localeName != nullptr && (!localeName->IsString() || localeName->string_value.empty())) {
        return fail(error, "catalog locale name is invalid");
    } else if (name.empty() && localeName != nullptr) {
        name = localeName->string_value;
    }

    if (const JsonValue* fallbacks = locale->Find("fallback"); fallbacks != nullptr) {
        if (!fallbacks->IsArray()) {
            return fail(error, "catalog locale fallback must be an array");
        }
        if (fallback.empty()) {
            for (const JsonValue& item : fallbacks->array_value) {
                if (!item.IsString() || item.string_value.empty()) {
                    return fail(error, "catalog locale fallback must contain strings");
                }
                if (fallback.empty()) {
                    fallback = item.string_value;
                }
            }
        }
    }

    if (const JsonValue* localeFonts = locale->Find("fonts"); localeFonts != nullptr) {
        if (!localeFonts->IsArray()) {
            return fail(error, "catalog locale fonts must be an array");
        }
        if (fonts.empty()) {
            for (const JsonValue& item : localeFonts->array_value) {
                if (!item.IsString() || item.string_value.empty()) {
                    return fail(error, "catalog locale fonts must contain strings");
                }
                fonts.push_back(item.string_value);
            }
        }
    }
    return true;
}

fs::path translationSourcePath(const BuildOptions& options) {
    if (!options.l10nFile.empty()) {
        return options.l10nFile;
    }
    return options.resourcesFile.parent_path() / (options.locale + ".json");
}

bool readTranslationTable(const BuildOptions& options, std::vector<TranslationEntry>& entries,
                          std::string* error) {
    const fs::path path = translationSourcePath(options);
    std::error_code fsError;
    const bool exists = fs::exists(path, fsError);
    if (fsError) {
        return fail(error,
                    "cannot inspect translation table " + toUtf8(path) + ": " + fsError.message());
    }
    if (!exists) {
        if (options.l10nFile.empty()) {
            return true;
        }
        return fail(error, "translation table is missing: " + toUtf8(path));
    }
    if (!fs::is_regular_file(path, fsError)) {
        return fail(error, fsError ? "cannot inspect translation table " + toUtf8(path) + ": " +
                                         fsError.message()
                                   : "translation table is not a regular file: " + toUtf8(path));
    }

    std::vector<std::byte> bytes;
    if (!readBytes(path, bytes, error)) {
        return false;
    }
    const std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    auto parsed = parcel::assets::ParseJson(text);
    if (!parsed) {
        return fail(error, "invalid translation table: " + parsed.GetError().ToString());
    }
    const JsonValue& root = parsed.Value();
    if (!root.IsObject()) {
        return fail(error, "translation table root must be an object");
    }

    std::unordered_set<std::string> keys;
    keys.reserve(root.object_value.size());
    entries.reserve(root.object_value.size());
    for (const auto& [key, value] : root.object_value) {
        if (key.empty()) {
            return fail(error, "translation table contains an empty key");
        }
        if (!value.IsString()) {
            return fail(error, "translation for '" + key + "' must be a string");
        }
        if (!keys.insert(key).second) {
            return fail(error, "duplicate translation key: " + key);
        }
        entries.push_back(TranslationEntry{key, value.string_value});
    }
    std::sort(entries.begin(), entries.end(),
              [](const TranslationEntry& left, const TranslationEntry& right) {
                  return left.key < right.key;
              });
    return true;
}

bool writeTranslationTable(const fs::path& path, const std::vector<TranslationEntry>& entries,
                           std::string* error) {
    if (entries.empty()) {
        return writeText(path, "{}\n", error);
    }
    std::string out = "{\n";
    for (std::size_t index = 0; index < entries.size(); ++index) {
        out.append("  ");
        out.append(quoteJsonString(entries[index].key));
        out.append(": ");
        out.append(quoteJsonString(entries[index].value));
        if (index + 1U != entries.size()) {
            out.push_back(',');
        }
        out.push_back('\n');
    }
    out.append("}\n");
    return writeText(path, out, error);
}

bool writeLocaleManifest(const fs::path& path, const BuildOptions& options,
                         std::string_view packageName, std::string_view name,
                         std::string_view fallback, const std::vector<std::string>& fonts,
                         std::string* error) {
    std::string out = "{\n  \"schema\": 1,\n  \"tag\": ";
    out.append(quoteJsonString(options.locale));
    out.append(",\n  \"name\": ");
    out.append(quoteJsonString(name));
    out.append(",\n  \"version\": ");
    out.append(quoteJsonString(options.version));
    out.append(",\n  \"engine\": ");
    out.append(quoteJsonString(options.engine));
    out.append(",\n  \"fallback\": ");
    out.append(quoteJsonString(fallback));
    out.append(",\n  \"package\": ");
    out.append(quoteJsonString(packageName));
    out.append(",\n  \"root\": \"assets\",\n  \"fonts\": [");
    for (std::size_t index = 0; index < fonts.size(); ++index) {
        if (index != 0) {
            out.append(", ");
        }
        out.append(quoteJsonString(fonts[index]));
    }
    out.append("]\n}\n");
    return writeText(path, out, error);
}

bool writeFilesManifest(const fs::path& languageRoot, std::uintmax_t& totalSize,
                        std::string* error) {
    std::vector<FileDigest> files;
    std::error_code fsError;
    fs::recursive_directory_iterator iterator(languageRoot, fsError);
    const fs::recursive_directory_iterator end;
    if (fsError) {
        return fail(error, "cannot scan language package: " + fsError.message());
    }
    for (; iterator != end; iterator.increment(fsError)) {
        if (fsError) {
            return fail(error, "cannot scan language package: " + fsError.message());
        }
        std::error_code entryError;
        if (!iterator->is_regular_file(entryError)) {
            if (entryError) {
                return fail(error,
                            "cannot inspect language package entry: " + entryError.message());
            }
            continue;
        }
        const std::string relative =
            toGenericUtf8(iterator->path().lexically_relative(languageRoot));
        if (relative == "files.json" || relative.empty()) {
            continue;
        }
        const std::uintmax_t size = fs::file_size(iterator->path(), entryError);
        if (entryError) {
            return fail(error,
                        "cannot read file size for " + relative + ": " + entryError.message());
        }
        const auto digest = parcel::core::Sha256File(toUtf8(iterator->path()));
        if (!digest) {
            return fail(error, "cannot hash " + relative + ": " + digest.GetError().ToString());
        }
        files.push_back(FileDigest{relative, size, digest.Value().ToHex()});
    }
    std::sort(files.begin(), files.end(), [](const FileDigest& left, const FileDigest& right) {
        return left.path < right.path;
    });

    totalSize = 0;
    std::string out = "{\n  \"files\": [";
    if (!files.empty()) {
        out.push_back('\n');
    }
    for (std::size_t index = 0; index < files.size(); ++index) {
        totalSize += files[index].size;
        out.append("    {\"path\": ");
        out.append(quoteJsonString(files[index].path));
        out.append(", \"size\": ");
        out.append(std::to_string(files[index].size));
        out.append(", \"sha256\": ");
        out.append(quoteJsonString(files[index].sha256));
        out.push_back('}');
        if (index + 1U != files.size()) {
            out.push_back(',');
        }
        out.push_back('\n');
    }
    out.append("  ]\n}\n");
    return writeText(languageRoot / "files.json", out, error);
}

std::string expandBaseUrl(std::string_view pattern, std::string_view locale) {
    constexpr std::string_view kLocaleToken = "{locale}";
    std::string out;
    std::size_t cursor = 0;
    while (cursor < pattern.size()) {
        const std::size_t token = pattern.find(kLocaleToken, cursor);
        if (token == std::string_view::npos) {
            out.append(pattern.substr(cursor));
            break;
        }
        out.append(pattern.substr(cursor, token - cursor));
        out.append(locale);
        cursor = token + kLocaleToken.size();
    }
    return out;
}

bool readPublishedPack(const fs::path& directory, std::string_view baseUrlTemplate,
                       PublishedPack& pack, std::string* error) {
    std::vector<std::byte> localeBytes;
    if (!readBytes(directory / "locale.json", localeBytes, error)) {
        return false;
    }
    const std::string localeText(reinterpret_cast<const char*>(localeBytes.data()),
                                 localeBytes.size());
    auto localeJson = parcel::assets::ParseJson(localeText);
    if (!localeJson) {
        return fail(error, "invalid locale.json: " + localeJson.GetError().ToString());
    }
    const JsonValue& locale = localeJson.Value();
    if (!locale.IsObject()) {
        return fail(error, "locale.json root must be an object");
    }
    const JsonValue* tag = locale.Find("tag");
    const JsonValue* name = locale.Find("name");
    const JsonValue* version = locale.Find("version");
    if (tag == nullptr || !tag->IsString() || tag->string_value.empty()) {
        return fail(error, "locale.json tag is invalid");
    }
    if (!validLocale(tag->string_value) || tag->string_value != toUtf8(directory.filename())) {
        return fail(error, "locale.json tag does not match its directory");
    }
    if (name == nullptr || !name->IsString() || name->string_value.empty()) {
        return fail(error, "locale.json name is invalid");
    }
    if (version != nullptr && !version->IsString()) {
        return fail(error, "locale.json version is invalid");
    }

    std::vector<std::byte> filesBytes;
    if (!readBytes(directory / "files.json", filesBytes, error)) {
        return false;
    }
    const std::string filesText(reinterpret_cast<const char*>(filesBytes.data()),
                                filesBytes.size());
    auto filesJson = parcel::assets::ParseJson(filesText);
    if (!filesJson) {
        return fail(error, "invalid files.json: " + filesJson.GetError().ToString());
    }
    const JsonValue& files = filesJson.Value();
    const JsonValue* list = files.IsObject() ? files.Find("files") : nullptr;
    if (list == nullptr || !list->IsArray()) {
        return fail(error, "files.json field 'files' must be an array");
    }
    std::uintmax_t total = 0;
    for (const JsonValue& item : list->array_value) {
        if (!item.IsObject()) {
            return fail(error, "files.json entries must be objects");
        }
        const JsonValue* size = item.Find("size");
        if (size == nullptr || !size->IsNumber() || size->number_value < 0.0) {
            return fail(error, "files.json entry size is invalid");
        }
        const double value = size->number_value;
        if (value > static_cast<double>(std::numeric_limits<std::uintmax_t>::max())) {
            return fail(error, "files.json entry size is too large");
        }
        const auto fileSize = static_cast<std::uintmax_t>(value);
        if (fileSize > std::numeric_limits<std::uintmax_t>::max() - total) {
            return fail(error, "files.json total size is too large");
        }
        total += fileSize;
    }

    pack.tag = tag->string_value;
    pack.name = name->string_value;
    pack.version = version == nullptr ? std::string{} : version->string_value;
    pack.baseUrl = expandBaseUrl(baseUrlTemplate, pack.tag);
    pack.size = total;
    return true;
}

bool writeLanguagesManifest(const BuildOptions& options, std::string* error) {
    const fs::path parent = options.outputRoot.parent_path();
    const fs::path manifestPath =
        options.languagesManifest.empty() ? parent / "languages.json" : options.languagesManifest;

    std::vector<PublishedPack> packs;
    std::error_code fsError;
    fs::directory_iterator iterator(options.outputRoot, fsError);
    const fs::directory_iterator end;
    if (fsError) {
        return fail(error, "cannot scan language output: " + fsError.message());
    }
    for (; iterator != end; iterator.increment(fsError)) {
        if (fsError) {
            return fail(error, "cannot scan language output: " + fsError.message());
        }
        std::error_code entryError;
        if (!iterator->is_directory(entryError)) {
            if (entryError) {
                return fail(error, "cannot inspect language output entry: " + entryError.message());
            }
            continue;
        }
        const std::string directoryName = toUtf8(iterator->path().filename());
        if (directoryName.empty() || directoryName.front() == '.') {
            continue;
        }
        std::error_code localeError;
        std::error_code filesError;
        if (!fs::is_regular_file(iterator->path() / "locale.json", localeError) ||
            !fs::is_regular_file(iterator->path() / "files.json", filesError)) {
            continue;
        }
        PublishedPack pack;
        std::string packError;
        if (!readPublishedPack(iterator->path(), options.baseUrl, pack, &packError)) {
            if (directoryName == options.locale) {
                return fail(error, "current language metadata is invalid: " + packError);
            }
            continue;
        }
        packs.push_back(std::move(pack));
    }
    std::sort(
        packs.begin(), packs.end(),
        [](const PublishedPack& left, const PublishedPack& right) { return left.tag < right.tag; });

    std::string out = "{\n  \"schema\": 1,\n  \"default\": ";
    out.append(quoteJsonString(options.defaultLocale));
    out.append(",\n  \"packs\": [");
    if (!packs.empty()) {
        out.push_back('\n');
    }
    for (std::size_t index = 0; index < packs.size(); ++index) {
        out.append("    {\n      \"tag\": ");
        out.append(quoteJsonString(packs[index].tag));
        out.append(",\n      \"name\": ");
        out.append(quoteJsonString(packs[index].name));
        out.append(",\n      \"version\": ");
        out.append(quoteJsonString(packs[index].version));
        out.append(",\n      \"baseUrl\": ");
        out.append(quoteJsonString(packs[index].baseUrl));
        out.append(",\n      \"size\": ");
        out.append(std::to_string(packs[index].size));
        out.append("\n    }");
        if (index + 1U != packs.size()) {
            out.push_back(',');
        }
        out.push_back('\n');
    }
    out.append("  ]\n}\n");

    fs::path temporary = manifestPath;
    temporary += ".tmp";
    if (!writeText(temporary, out, error)) {
        return false;
    }
    fs::remove(manifestPath, fsError);
    fsError.clear();
    fs::rename(temporary, manifestPath, fsError);
    if (fsError) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        return fail(error, "failed to finalize languages.json: " + fsError.message());
    }
    return true;
}

bool encodeDirectAsset(const LocalizedResource& resource, const fs::path& cookedRoot,
                       const parcel::assets::TypeRegistry& registry, std::string* error) {
    std::vector<std::byte> bytes;
    if (!readBytes(resource.source, bytes, error)) {
        return false;
    }
    const fs::path output = cookedRoot / (resource.baseGuid.ToHex() + ".prca");
    if (resource.baseType == "TextAsset") {
        parcel::assets::TextAsset asset;
        asset.name = toUtf8(resource.source.filename());
        asset.text.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        const auto encoded = parcel::assets::EncodeAssetBytes(asset, registry);
        if (!encoded) {
            return fail(error, "failed to encode " + resource.address + ": " +
                                   encoded.GetError().ToString());
        }
        return writeBytes(output, encoded.Value(), error);
    }
    if (resource.baseType == "RawFileAsset") {
        parcel::assets::RawFileAsset asset;
        asset.name = toUtf8(resource.source.filename());
        asset.data = std::move(bytes);
        const auto encoded = parcel::assets::EncodeAssetBytes(asset, registry);
        if (!encoded) {
            return fail(error, "failed to encode " + resource.address + ": " +
                                   encoded.GetError().ToString());
        }
        return writeBytes(output, encoded.Value(), error);
    }
    return fail(error, "unsupported base asset type: " + resource.baseType);
}

bool makeTextureMeta(const LocalizedResource& resource, const fs::path& sourcePath,
                     const std::vector<std::byte>& bytes, std::string_view target,
                     std::string* error) {
    parcel::import::AssetMeta meta;
    meta.version = parcel::import::kAssetMetaVersion;
    meta.source_guid = resource.baseGuid;
    meta.importer = "texture";
    meta.importer_version = 3;
    meta.source_hash = parcel::core::Sha256(std::span<const std::byte>(bytes));
    meta.settings = parcel::import::MakeDefaultImportSettings("texture", target);
    meta.settings_hash = parcel::import::HashSettings(meta.settings);
    parcel::import::MetaAsset asset;
    asset.guid = resource.baseGuid;
    asset.type = resource.baseType;
    asset.role = "texture";
    asset.local_id = "texture";
    meta.assets.push_back(std::move(asset));
    fs::path metaPath = sourcePath;
    metaPath += ".parcelmeta";
    const auto written = parcel::import::WriteAssetMetaFile(toUtf8(metaPath), meta);
    if (!written) {
        return fail(error, "failed to write texture .parcelmeta: " + written.GetError().ToString());
    }
    return true;
}

bool build(const BuildOptions& options, BuildReport& report, std::string* error) {
    if (!validLocale(options.locale)) {
        return fail(error, "invalid locale tag: " + options.locale);
    }
    if (options.outputRoot.empty()) {
        return fail(error, "output root is empty");
    }
    if (options.basePackage.empty() || options.resourcesFile.empty()) {
        return fail(error, "base package and resources file are required");
    }
    if (options.jobs == 0) {
        return fail(error, "jobs must be greater than zero");
    }

    fs::path manifestPath = options.basePackage;
    std::error_code fsError;
    if (fs::is_directory(manifestPath, fsError)) {
        manifestPath /= "manifest.bytes";
    }
    auto baseManifest = parcel::serialize::LoadManifestFile(toUtf8(manifestPath), true);
    if (!baseManifest) {
        return fail(error, "failed to load base manifest: " + baseManifest.GetError().ToString());
    }

    std::vector<LocalizedResource> resources;
    std::vector<std::string> skipped;
    if (!readResources(options, resources, skipped, error)) {
        return false;
    }
    for (LocalizedResource& resource : resources) {
        const auto* base = baseManifest.Value().FindAssetByAddress(resource.address);
        if (base == nullptr) {
            return fail(error, "base package is missing resource address: " + resource.address);
        }
        if (base->local_object_id != 0) {
            return fail(error, "localized sub-assets are not supported: " + resource.address);
        }
        resource.baseGuid = base->asset_guid;
        resource.baseType = std::string(base->type_name);
        if (resource.baseType != "RawFileAsset" && resource.baseType != "TextAsset" &&
            resource.baseType != "TextureAsset") {
            return fail(error, "unsupported base asset type '" + resource.baseType + "' for " +
                                   resource.address);
        }
    }
    if (resources.empty()) {
        return fail(error, "no localized resources for locale " + options.locale);
    }

    std::string packageName = options.packageName;
    if (packageName.empty()) {
        packageName = defaultPackageName(options.locale);
    }
    if (!validPackageName(packageName)) {
        return fail(error, "invalid package name: " + packageName);
    }
    if (options.version.empty()) {
        return fail(error, "package version is empty");
    }
    if (!validLocale(options.defaultLocale)) {
        return fail(error, "invalid default locale: " + options.defaultLocale);
    }
    std::string displayName = options.name;
    std::string fallback = options.fallback;
    std::vector<std::string> fonts = options.fonts;
    if (!readCatalogMetadata(options, displayName, fallback, fonts, error)) {
        return false;
    }
    if (displayName.empty()) {
        displayName = options.locale;
    }
    if (fallback.empty() && options.locale != options.defaultLocale) {
        fallback = options.defaultLocale;
    }
    if (!fallback.empty() && (!validLocale(fallback) || fallback == options.locale)) {
        return fail(error, "invalid fallback locale: " + fallback);
    }
    for (const std::string& font : fonts) {
        if (!safeRelativeValue(font)) {
            return fail(error, "invalid font address: " + font);
        }
    }
    std::vector<TranslationEntry> translationEntries;
    if (!readTranslationTable(options, translationEntries, error)) {
        return false;
    }

    const fs::path languageRoot = options.outputRoot / options.locale;
    if (fs::exists(languageRoot, fsError)) {
        if (!options.force) {
            return fail(error, "output already exists: " + toUtf8(languageRoot));
        }
        fs::remove_all(languageRoot, fsError);
        if (fsError) {
            return fail(error, "failed to remove existing output: " + fsError.message());
        }
    }
    const fs::path stage = options.outputRoot / (options.locale + ".building");
    fs::remove_all(stage, fsError);
    if (fsError) {
        return fail(error, "failed to clear staging directory: " + fsError.message());
    }
    const fs::path projectRoot = stage / "project";
    const fs::path cookedRoot = stage / "cooked";
    const fs::path packRoot = stage / "pack";
    fs::create_directories(projectRoot, fsError);
    fs::create_directories(cookedRoot, fsError);
    if (fsError) {
        return fail(error, "failed to create staging directory: " + fsError.message());
    }

    parcel::assets::TypeRegistry registry;
    const auto serializers = parcel::assets::RegisterStandardAssetSerializers(registry);
    if (!serializers) {
        return fail(error,
                    "failed to register Parcel serializers: " + serializers.GetError().ToString());
    }

    std::vector<std::pair<std::string, std::size_t>> textureSources;
    for (std::size_t index = 0; index < resources.size(); ++index) {
        const LocalizedResource& resource = resources[index];
        if (resource.baseType != "TextureAsset") {
            if (!encodeDirectAsset(resource, cookedRoot, registry, error)) {
                return false;
            }
            continue;
        }
        std::vector<std::byte> bytes;
        if (!readBytes(resource.source, bytes, error)) {
            return false;
        }
        std::string extension = resource.source.extension().string();
        if (extension.empty()) {
            return fail(error, "texture source has no extension: " + toUtf8(resource.source));
        }
        const fs::path stagedSource = projectRoot / "sources" / (std::to_string(index) + extension);
        if (!writeBytes(stagedSource, bytes, error)) {
            return false;
        }
        if (!makeTextureMeta(resource, stagedSource, bytes, options.target, error)) {
            return false;
        }
        textureSources.emplace_back(toUtf8(stagedSource), index);
    }

    if (!textureSources.empty()) {
        auto importers = parcel::import::CreateStandardImporterRegistry();
        if (!importers) {
            return fail(error,
                        "failed to create importer registry: " + importers.GetError().ToString());
        }
        parcel::import::ImportOptions importOptions;
        importOptions.project_root = toUtf8(projectRoot);
        importOptions.source_root = toUtf8(projectRoot);
        importOptions.output_root = toUtf8(cookedRoot);
        importOptions.db_path = toUtf8(stage / "import.db");
        importOptions.target = options.target;
        importOptions.jobs = options.jobs;
        importOptions.force = true;
        for (const auto& [source, resourceIndex] : textureSources) {
            const std::array<std::string, 1> explicitSources{source};
            auto summary =
                parcel::import::RunImport(importOptions, explicitSources, importers.Value());
            if (!summary) {
                return fail(error, "texture import failed: " + summary.GetError().ToString());
            }
            if (summary.Value().failed != 0 || summary.Value().entries.empty() ||
                summary.Value().entries.front().assets.empty()) {
                const std::string detail = summary.Value().entries.empty()
                                               ? std::string{}
                                               : summary.Value().entries.front().error;
                return fail(error, "texture import failed for " + source + ": " + detail);
            }
            const std::string& cookedGuid = summary.Value().entries.front().assets.front();
            const auto guid = parcel::core::Guid128::FromHex(cookedGuid);
            if (!guid) {
                return fail(error, "texture importer returned an invalid GUID: " + cookedGuid);
            }
            const fs::path cooked = cookedRoot / (cookedGuid + ".prca");
            const fs::path targetPath =
                cookedRoot / (resources[resourceIndex].baseGuid.ToHex() + ".prca");
            if (cooked != targetPath) {
                fs::rename(cooked, targetPath, fsError);
                if (fsError) {
                    return fail(error, "failed to remap texture GUID: " + fsError.message());
                }
            }
            fs::path metaPath = source;
            metaPath += ".parcelmeta";
            fs::remove(metaPath, fsError);
        }
    }

    parcel::pack::PackConfig pack;
    pack.project_root = toUtf8(projectRoot);
    pack.cooked_root = toUtf8(cookedRoot);
    pack.output_root = toUtf8(packRoot);
    pack.package_name = packageName;
    pack.package_version = options.version;
    pack.target = options.target;
    pack.jobs = options.jobs;
    pack.use_source_path = false;
    pack.auto_collect_shaders = false;
    pack.clean_output = true;
    pack.verify_output_hashes = true;
    for (std::size_t index = 0; index < resources.size(); ++index) {
        const LocalizedResource& resource = resources[index];
        const fs::path cooked = cookedRoot / (resource.baseGuid.ToHex() + ".prca");
        if (!fs::is_regular_file(cooked, fsError)) {
            return fail(error, "localized asset was not cooked: " + resource.address);
        }
        parcel::pack::CollectorConfig collector;
        collector.name = "localized_" + std::to_string(index);
        collector.type = parcel::pack::CollectorType::Main;
        collector.files = {resource.baseGuid.ToHex() + ".prca"};
        collector.address_rule = parcel::pack::AddressRule::Address;
        collector.address = resource.address;
        collector.bundle = "localized_" + std::to_string(index);
        collector.share = false;
        pack.collectors.push_back(std::move(collector));
    }

    auto packed = parcel::pack::RunPack(pack);
    if (!packed) {
        return fail(error, "language package pack failed: " + packed.GetError().ToString());
    }
    const fs::path stagedAssets = stage / "assets";
    fs::remove_all(stagedAssets, fsError);
    fs::rename(fs::path(packed.Value().output_directory), stagedAssets, fsError);
    if (fsError) {
        return fail(error, "failed to stage language assets: " + fsError.message());
    }

    auto languageManifest =
        parcel::serialize::LoadManifestFile(toUtf8(stagedAssets / "manifest.bytes"), true);
    if (!languageManifest) {
        return fail(error,
                    "failed to load language manifest: " + languageManifest.GetError().ToString());
    }
    for (const LocalizedResource& resource : resources) {
        const auto* asset = languageManifest.Value().FindAssetByAddress(resource.address);
        if (asset == nullptr) {
            return fail(error, "language package is missing address: " + resource.address);
        }
        if (asset->asset_guid != resource.baseGuid) {
            return fail(error, "GUID mismatch for " + resource.address);
        }
        if (std::string(asset->type_name) != resource.baseType) {
            return fail(error, "type mismatch for " + resource.address + ": " +
                                   std::string(asset->type_name) + " != " + resource.baseType);
        }
        report.assets.push_back(
            BuiltAsset{resource.address, resource.baseGuid.ToHex(), resource.baseType});
    }
    auto verified = parcel::pack::VerifyPackOutput(toUtf8(stagedAssets));
    if (!verified) {
        return fail(error,
                    "language package verification failed: " + verified.GetError().ToString());
    }
    if (!writeLocaleManifest(stage / "locale.json", options, packageName, displayName, fallback,
                             fonts, error) ||
        !writeTranslationTable(stage / "l10n.json", translationEntries, error)) {
        return false;
    }

    fs::remove_all(projectRoot, fsError);
    fs::remove_all(cookedRoot, fsError);
    fs::remove_all(packRoot, fsError);
    fs::remove(stage / "import.db", fsError);
    if (fsError) {
        return fail(error, "failed to clean staging directory: " + fsError.message());
    }
    if (!writeFilesManifest(stage, report.packSize, error)) {
        return false;
    }

    fs::create_directories(options.outputRoot, fsError);
    if (fsError) {
        return fail(error, "failed to create output root: " + fsError.message());
    }
    fs::rename(stage, languageRoot, fsError);
    if (fsError) {
        return fail(error, "failed to finalize language package: " + fsError.message());
    }
    report.languageRoot = languageRoot;
    report.assetsRoot = languageRoot / "assets";
    report.localeManifest = languageRoot / "locale.json";
    report.translationTable = languageRoot / "l10n.json";
    report.filesManifest = languageRoot / "files.json";
    report.languagesManifest = options.languagesManifest.empty()
                                   ? options.outputRoot.parent_path() / "languages.json"
                                   : options.languagesManifest;
    report.packageName = packageName;
    report.skipped = std::move(skipped);
    if (!writeLanguagesManifest(options, error)) {
        return false;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace

std::string defaultPackageName(std::string_view locale) {
    std::string name = "hbn_lang_";
    for (const char character : locale) {
        const auto byte = static_cast<unsigned char>(character);
        name.push_back(std::isalnum(byte) != 0 ? character : '_');
    }
    return name;
}

bool buildLanguagePack(const BuildOptions& options, BuildReport& report, std::string* error) {
    report = {};
    return build(options, report, error);
}

} // namespace hbn::lang_pack