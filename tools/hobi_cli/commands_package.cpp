#include "commands.hpp"

#if defined(HBN_CLI_HAS_ASSET_IMPORT)
#include <hbn/asset_import/asset_import.hpp>
#endif

#include <hbn/input/input_actions.hpp>
#include <hbn/platform/platform.hpp>
#include <hbn/script_csharp/script_compiler.hpp>

#include <parcel/core/hash.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace hobi::cli {
namespace {

namespace fs = std::filesystem;

Response relabel(Response response, const std::string& command) {
    if (JsonValue* value = mutableMember(response.json, "command"); value != nullptr) {
        *value = makeString(command);
    }
    return response;
}

fs::path absolutePath(const fs::path& path) {
    std::error_code error;
    const fs::path result = fs::absolute(path, error);
    return (error ? path : result).lexically_normal();
}

std::string quoteArgument(const std::string& value) {
    std::string result;
    result.reserve(value.size() + 2);
    result.push_back('"');
    for (const char character : value) {
        if (character == '"') {
            result.push_back('\\');
        }
        result.push_back(character);
    }
    result.push_back('"');
    return result;
}

bool runProcess(const std::string& commandLine, const fs::path& workingDirectory, int& exitCode,
                std::string& output, std::string& error) {
    std::unique_ptr<hbn::platform::IProcess> process = hbn::platform::createProcess();
    if (!process) {
        error = "process service is unavailable";
        return false;
    }
    const auto result = process->runCapture({commandLine, workingDirectory.string()});
    if (!result) {
        error = result.error();
        return false;
    }
    exitCode = result.value().exitCode;
    output = result.value().output;
    return true;
}

JsonValue stringArray(const std::vector<std::string>& values) {
    JsonValue result = makeArray();
    for (const std::string& value : values) {
        addElement(result, makeString(value));
    }
    return result;
}

bool collectFiles(const fs::path& root, std::vector<std::string>& files, std::string& error) {
    files.clear();
    std::error_code fsError;
    if (!fs::is_directory(root, fsError)) {
        error = "package directory does not exist: " + root.string();
        return false;
    }
    fs::recursive_directory_iterator iterator(root, fs::directory_options::skip_permission_denied,
                                              fsError);
    const fs::recursive_directory_iterator end;
    if (fsError) {
        error = "failed to read package directory: " + fsError.message();
        return false;
    }
    for (; iterator != end; iterator.increment(fsError)) {
        if (fsError) {
            error = "failed to enumerate package directory: " + fsError.message();
            return false;
        }
        if (!iterator->is_regular_file(fsError)) {
            if (fsError) {
                error = "failed to inspect package file: " + fsError.message();
                return false;
            }
            continue;
        }
        files.push_back(iterator->path().lexically_relative(root).generic_string());
    }
    std::sort(files.begin(), files.end());
    return true;
}

std::string trimText(std::string value) {
    const auto isSpace = [](const unsigned char c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    };
    while (!value.empty() && isSpace(static_cast<unsigned char>(value.front()))) {
        value.erase(value.begin());
    }
    while (!value.empty() && isSpace(static_cast<unsigned char>(value.back()))) {
        value.pop_back();
    }
    return value;
}

bool writeTextFile(const fs::path& path, const std::string& text, std::string& error) {
    std::error_code fsError;
    if (!path.parent_path().empty()) {
        fs::create_directories(path.parent_path(), fsError);
        if (fsError) {
            error = "failed to create directory " + path.parent_path().string() + ": " +
                    fsError.message();
            return false;
        }
    }
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        error = "failed to open " + path.string() + " for writing";
        return false;
    }
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!stream) {
        error = "failed to write " + path.string();
        return false;
    }
    return true;
}

std::uint32_t crc32(const std::vector<std::uint8_t>& bytes) {
    static const std::array<std::uint32_t, 256> table = [] {
        std::array<std::uint32_t, 256> values{};
        for (std::size_t index = 0; index < values.size(); ++index) {
            std::uint32_t value = static_cast<std::uint32_t>(index);
            for (int bit = 0; bit < 8; ++bit) {
                value = (value & 1U) != 0U ? (value >> 1U) ^ 0xEDB88320U : value >> 1U;
            }
            values[index] = value;
        }
        return values;
    }();
    std::uint32_t value = 0xFFFFFFFFU;
    for (const std::uint8_t byte : bytes) {
        value = table[(value ^ byte) & 0xFFU] ^ (value >> 8U);
    }
    return value ^ 0xFFFFFFFFU;
}

void writeU16(std::ofstream& stream, const std::uint16_t value) {
    stream.put(static_cast<char>(value & 0xFFU));
    stream.put(static_cast<char>((value >> 8U) & 0xFFU));
}

void writeU32(std::ofstream& stream, const std::uint32_t value) {
    stream.put(static_cast<char>(value & 0xFFU));
    stream.put(static_cast<char>((value >> 8U) & 0xFFU));
    stream.put(static_cast<char>((value >> 16U) & 0xFFU));
    stream.put(static_cast<char>((value >> 24U) & 0xFFU));
}

bool readBinaryFile(const fs::path& path, std::vector<std::uint8_t>& bytes, std::string& error) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        error = "failed to open " + path.string();
        return false;
    }
    bytes.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    if (stream.bad()) {
        error = "failed to read " + path.string();
        return false;
    }
    return true;
}

struct ZipRecord {
    std::string name;
    std::uint32_t crc = 0;
    std::uint32_t size = 0;
    std::uint32_t offset = 0;
};

bool createZip(const fs::path& root, const std::vector<std::string>& files, const fs::path& output,
               std::string& error) {
    std::error_code fsError;
    if (!output.parent_path().empty()) {
        fs::create_directories(output.parent_path(), fsError);
        if (fsError) {
            error = "failed to create zip directory: " + fsError.message();
            return false;
        }
    }
    std::ofstream stream(output, std::ios::binary | std::ios::trunc);
    if (!stream) {
        error = "failed to open zip for writing: " + output.string();
        return false;
    }

    std::vector<ZipRecord> records;
    records.reserve(files.size());
    for (const std::string& file : files) {
        std::vector<std::uint8_t> bytes;
        std::string readError;
        if (!readBinaryFile(root / fs::path(file), bytes, readError)) {
            error = readError;
            return false;
        }
        if (bytes.size() > std::numeric_limits<std::uint32_t>::max()) {
            error = "file is too large for zip: " + file;
            return false;
        }
        ZipRecord record;
        record.name = file;
        record.crc = crc32(bytes);
        record.size = static_cast<std::uint32_t>(bytes.size());
        record.offset = static_cast<std::uint32_t>(stream.tellp());
        writeU32(stream, 0x04034B50U);
        writeU16(stream, 20);
        writeU16(stream, 0x0800U);
        writeU16(stream, 0);
        writeU16(stream, 0);
        writeU16(stream, 0);
        writeU32(stream, record.crc);
        writeU32(stream, record.size);
        writeU32(stream, record.size);
        writeU16(stream, static_cast<std::uint16_t>(record.name.size()));
        writeU16(stream, 0);
        stream.write(record.name.data(), static_cast<std::streamsize>(record.name.size()));
        stream.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
        if (!stream) {
            error = "failed to write zip entry: " + file;
            return false;
        }
        records.push_back(std::move(record));
    }

    const std::uint32_t centralOffset = static_cast<std::uint32_t>(stream.tellp());
    for (const ZipRecord& record : records) {
        writeU32(stream, 0x02014B50U);
        writeU16(stream, 20);
        writeU16(stream, 20);
        writeU16(stream, 0x0800U);
        writeU16(stream, 0);
        writeU16(stream, 0);
        writeU16(stream, 0);
        writeU32(stream, record.crc);
        writeU32(stream, record.size);
        writeU32(stream, record.size);
        writeU16(stream, static_cast<std::uint16_t>(record.name.size()));
        writeU16(stream, 0);
        writeU16(stream, 0);
        writeU16(stream, 0);
        writeU16(stream, 0);
        writeU32(stream, 0);
        writeU32(stream, record.offset);
        stream.write(record.name.data(), static_cast<std::streamsize>(record.name.size()));
    }
    const std::uint32_t centralSize = static_cast<std::uint32_t>(stream.tellp()) - centralOffset;
    writeU32(stream, 0x06054B50U);
    writeU16(stream, 0);
    writeU16(stream, 0);
    writeU16(stream, static_cast<std::uint16_t>(records.size()));
    writeU16(stream, static_cast<std::uint16_t>(records.size()));
    writeU32(stream, centralSize);
    writeU32(stream, centralOffset);
    writeU16(stream, 0);
    if (!stream) {
        error = "failed to finalize zip: " + output.string();
        return false;
    }
    return true;
}

std::optional<std::int32_t> parseFrames(const std::string_view text) {
    const std::optional<int> value = parseInt(text);
    if (!value.has_value() || *value < 0) {
        return std::nullopt;
    }
    return static_cast<std::int32_t>(*value);
}

std::optional<std::uint32_t> parseJobs(const std::string_view text) {
    const std::optional<int> value = parseInt(text);
    if (!value.has_value() || *value <= 0) {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(*value);
}

bool findString(const JsonValue& object, const std::string_view key, std::string& value) {
    const JsonValue* field = object.Find(key);
    if (field == nullptr || !field->IsString()) {
        return false;
    }
    value = field->string_value;
    return true;
}

fs::path packagePath(const fs::path& root, const std::string& value) {
    if (value.empty()) {
        return {};
    }
    const fs::path path(value);
    return (path.is_absolute() ? path : root / path).lexically_normal();
}

bool isLocaleTag(std::string_view value) {
    if (value.empty()) {
        return false;
    }
    for (const char character : value) {
        const unsigned char byte = static_cast<unsigned char>(character);
        if (!std::isalnum(byte) && character != '-' && character != '_') {
            return false;
        }
    }
    return true;
}

bool isSafeRelativeFile(const fs::path& path) {
    if (path.empty() || path.is_absolute()) {
        return false;
    }
    for (const fs::path& part : path) {
        const std::string text = part.string();
        if (text.empty() || text == ".." || text == "." || text.find(':') != std::string::npos) {
            return false;
        }
    }
    return true;
}

bool isSha256Text(std::string_view value) {
    if (value.size() != 64) {
        return false;
    }
    for (const char character : value) {
        if (!std::isxdigit(static_cast<unsigned char>(character))) {
            return false;
        }
    }
    return true;
}

struct PackageValidation {
    bool ok = false;
    JsonValue result = makeObject();
    std::vector<std::string> errors;
};

bool validatePackage(const fs::path& root, PackageValidation& validation) {
    validation = PackageValidation{};
    std::error_code fsError;
    const fs::path packageJsonPath = root / "package.json";
    if (!fs::is_directory(root, fsError)) {
        validation.errors.push_back("package directory does not exist: " + root.string());
    }
    if (!fs::is_regular_file(packageJsonPath, fsError)) {
        validation.errors.push_back("package.json is missing: " + packageJsonPath.string());
    }

    std::string packageName;
    std::string version;
    std::string runtime;
    std::string assets;
    std::string scene;
    std::string input;
    std::string world;
    std::string defaultLocale;
    std::size_t languagePacks = 0;
    std::size_t languageFiles = 0;
    bool localizationValid = true;
    JsonValue packageJson = makeObject();
    if (validation.errors.empty()) {
        const std::string text = readTextFile(packageJsonPath);
        const std::optional<JsonValue> parsed = parseJsonObject(text);
        if (!parsed.has_value()) {
            validation.errors.push_back("package.json is invalid JSON");
        } else {
            packageJson = *parsed;
            if (!findString(packageJson, "package", packageName) || packageName.empty()) {
                validation.errors.push_back("package.json is missing package");
            }
            if (!findString(packageJson, "version", version) || version.empty()) {
                validation.errors.push_back("package.json is missing version");
            }
            if (!findString(packageJson, "runtime", runtime) || runtime.empty()) {
                validation.errors.push_back("package.json is missing runtime");
            }
            if (!findString(packageJson, "assets", assets) || assets.empty()) {
                validation.errors.push_back("package.json is missing assets");
            }
            if (!findString(packageJson, "scene", scene) || scene.empty()) {
                validation.errors.push_back("package.json is missing scene");
            }
            (void)findString(packageJson, "input", input);
            (void)findString(packageJson, "world", world);
        }
    }

    const auto localizationError = [&](std::string message) {
        validation.errors.push_back("package localization: " + std::move(message));
        localizationValid = false;
    };
    if (const JsonValue* locale = packageJson.Find("locale"); locale != nullptr) {
        if (!locale->IsObject()) {
            localizationError("package.json locale must be an object");
        } else {
            const JsonValue* defaultValue = locale->Find("default");
            if (defaultValue == nullptr || !defaultValue->IsString() ||
                !isLocaleTag(defaultValue->string_value)) {
                localizationError("package.json locale.default is missing or invalid");
            } else {
                defaultLocale = defaultValue->string_value;
            }
            if (const JsonValue* available = locale->Find("available"); available != nullptr) {
                if (!available->IsArray()) {
                    localizationError("package.json locale.available must be an array");
                } else {
                    bool foundDefault = defaultLocale.empty();
                    for (const JsonValue& item : available->array_value) {
                        if (!item.IsString() || !isLocaleTag(item.string_value)) {
                            localizationError(
                                "package.json locale.available contains an invalid tag");
                            break;
                        }
                        foundDefault = foundDefault || item.string_value == defaultLocale;
                    }
                    if (!foundDefault) {
                        localizationError(
                            "package.json locale.available is missing the default locale");
                    }
                }
            }
            if (const JsonValue* remote = locale->Find("remoteManifest");
                remote != nullptr && !remote->IsString()) {
                localizationError("package.json locale.remoteManifest must be a string");
            }
        }
    }

    const fs::path tablePath = root / "l10n.json";
    if (fs::is_regular_file(tablePath, fsError)) {
        const std::optional<JsonValue> table = parseJsonObject(readTextFile(tablePath));
        if (!table.has_value() || !table->IsObject()) {
            localizationError("l10n.json is invalid JSON");
        } else {
            for (const auto& [key, value] : table->object_value) {
                if (key.empty() || !value.IsString()) {
                    localizationError("l10n.json must map non-empty keys to strings");
                    break;
                }
            }
        }
    }

    const fs::path languagesManifestPath = root / "languages.json";
    if (fs::is_regular_file(languagesManifestPath, fsError)) {
        const std::optional<JsonValue> manifest =
            parseJsonObject(readTextFile(languagesManifestPath));
        if (!manifest.has_value() || !manifest->IsObject()) {
            localizationError("languages.json is invalid JSON");
        } else {
            std::string manifestDefault;
            if (!findString(*manifest, "default", manifestDefault) ||
                !isLocaleTag(manifestDefault)) {
                localizationError("languages.json default locale is missing or invalid");
            } else if (!defaultLocale.empty() && manifestDefault != defaultLocale) {
                localizationError("languages.json default does not match package.json");
            }
            const JsonValue* packs = manifest->Find("packs");
            if (packs == nullptr || !packs->IsArray()) {
                localizationError("languages.json packs must be an array");
            } else {
                languagePacks = packs->array_value.size();
                for (const JsonValue& pack : packs->array_value) {
                    const JsonValue* tag = pack.Find("tag");
                    if (!pack.IsObject() || tag == nullptr || !tag->IsString() ||
                        !isLocaleTag(tag->string_value)) {
                        localizationError("languages.json contains an invalid pack entry");
                        continue;
                    }
                    const std::string packTag = tag->string_value;
                    const fs::path packRoot = root / "languages" / packTag;
                    if (!fs::is_regular_file(packRoot / "locale.json", fsError) ||
                        !fs::is_regular_file(packRoot / "l10n.json", fsError) ||
                        !fs::is_regular_file(packRoot / "assets" / "manifest.bytes", fsError)) {
                        localizationError("language pack is incomplete: " + packTag);
                    }

                    const fs::path filesPath = packRoot / "files.json";
                    if (!fs::is_regular_file(filesPath, fsError)) {
                        continue;
                    }
                    const std::optional<JsonValue> files = parseJsonObject(readTextFile(filesPath));
                    const JsonValue* entries = files.has_value() ? files->Find("files") : nullptr;
                    if (!files.has_value() || !files->IsObject() || entries == nullptr ||
                        !entries->IsArray()) {
                        localizationError("language pack files.json is invalid: " + packTag);
                        continue;
                    }
                    for (const JsonValue& entry : entries->array_value) {
                        const JsonValue* pathValue = entry.Find("path");
                        const JsonValue* sizeValue = entry.Find("size");
                        const JsonValue* shaValue = entry.Find("sha256");
                        if (!entry.IsObject() || pathValue == nullptr || !pathValue->IsString() ||
                            !isSafeRelativeFile(fs::path(pathValue->string_value)) ||
                            sizeValue == nullptr || !sizeValue->IsNumber() ||
                            sizeValue->number_value < 0.0 || shaValue == nullptr ||
                            !shaValue->IsString() || !isSha256Text(shaValue->string_value)) {
                            localizationError("language pack file entry is invalid: " + packTag);
                            continue;
                        }
                        const fs::path relative(pathValue->string_value);
                        const fs::path file = packRoot / relative;
                        std::error_code fileError;
                        if (!fs::is_regular_file(file, fileError)) {
                            localizationError("language pack file is missing: " + packTag + "/" +
                                              relative.string());
                            continue;
                        }
                        const std::uintmax_t actualSize = fs::file_size(file, fileError);
                        if (fileError ||
                            actualSize != static_cast<std::uintmax_t>(sizeValue->number_value)) {
                            localizationError("language pack file size does not match: " + packTag +
                                              "/" + relative.string());
                            continue;
                        }
                        const auto hash = parcel::core::Sha256File(file.string());
                        if (!hash || hash.Value().ToHex() != shaValue->string_value) {
                            localizationError("language pack file hash does not match: " + packTag +
                                              "/" + relative.string());
                            continue;
                        }
                        ++languageFiles;
                    }
                }
            }
        }
    }

    if (!runtime.empty()) {
        const fs::path runtimePath = packagePath(root, runtime);
        if (!fs::is_regular_file(runtimePath, fsError)) {
            validation.errors.push_back("package runtime is missing: " + runtimePath.string());
        }
    }
    if (!assets.empty()) {
        const fs::path assetsPath = packagePath(root, assets);
        if (!fs::is_directory(assetsPath, fsError)) {
            validation.errors.push_back("package assets directory is missing: " +
                                        assetsPath.string());
        } else if (!fs::is_regular_file(assetsPath / "manifest.bytes", fsError)) {
            validation.errors.push_back("package assets manifest is missing: " +
                                        (assetsPath / "manifest.bytes").string());
        }
    }
    if (!scene.empty()) {
        const fs::path scenePath = packagePath(root, scene);
        if (!fs::is_regular_file(scenePath, fsError)) {
            validation.errors.push_back("package scene is missing: " + scenePath.string());
        }
    }
    bool inputValid = false;
    std::size_t inputActions = 0;
    std::size_t inputBindings = 0;
    if (!input.empty()) {
        const fs::path inputPath = packagePath(root, input);
        if (!fs::is_regular_file(inputPath, fsError)) {
            validation.errors.push_back("package input is missing: " + inputPath.string());
        } else {
            hbn::InputActionAsset inputAsset;
            std::string inputError;
            if (!hbn::InputActionAsset::loadFromFile(inputPath.string(), inputAsset, &inputError)) {
                validation.errors.push_back("package input is invalid: " + inputError);
            } else {
                const hbn::InputValidationReport report = inputAsset.validate();
                inputActions = inputAsset.actions().size();
                inputBindings = inputAsset.bindings().size();
                for (const hbn::InputValidationIssue& issue : report.issues) {
                    if (issue.severity == hbn::InputValidationIssue::Severity::Error) {
                        validation.errors.push_back("package input: " + issue.code + ": " +
                                                    issue.message);
                    }
                }
                inputValid = report.ok();
            }
        }
    }
    if (!world.empty()) {
        const fs::path worldPath = packagePath(root, world);
        if (!fs::exists(worldPath, fsError)) {
            validation.errors.push_back("package world is missing: " + worldPath.string());
        }
    }
    if (!fs::is_regular_file(root / "run.bat", fsError)) {
        validation.errors.push_back("run.bat is missing");
    }

    const JsonValue* scripts = packageJson.Find("scripts");
    if (scripts != nullptr && scripts->IsObject()) {
        for (const std::string_view key : {"assembly", "runtimeConfig", "bootstrap", "class"}) {
            std::string value;
            if (!findString(*scripts, key, value) || (key != "class" && value.empty())) {
                validation.errors.push_back("package script field is missing: " + std::string(key));
                continue;
            }
            if (key == "class") {
                continue;
            }
            const fs::path path = packagePath(root, value);
            if (!fs::is_regular_file(path, fsError)) {
                validation.errors.push_back("package script is missing: " + path.string());
            }
        }
    }

    std::vector<std::string> files;
    std::string filesError;
    const bool filesOk = collectFiles(root, files, filesError);
    if (!filesOk) {
        validation.errors.push_back(filesError);
    }
    validation.ok = validation.errors.empty();

    addMember(validation.result, "schema", makeNumber(1));
    addMember(validation.result, "directory", makeString(root.string()));
    addMember(validation.result, "package", makeString(packageName));
    addMember(validation.result, "version", makeString(version));
    addMember(validation.result, "runtime", makeString(runtime));
    addMember(validation.result, "assets", makeString(assets));
    addMember(validation.result, "scene", makeString(scene));
    addMember(validation.result, "input", makeString(input));
    addMember(validation.result, "inputValid", makeBool(inputValid));
    addMember(validation.result, "inputActions", makeNumber(static_cast<double>(inputActions)));
    addMember(validation.result, "inputBindings", makeNumber(static_cast<double>(inputBindings)));
    addMember(validation.result, "defaultLocale", makeString(defaultLocale));
    addMember(validation.result, "languagePacks", makeNumber(static_cast<double>(languagePacks)));
    addMember(validation.result, "languageFiles", makeNumber(static_cast<double>(languageFiles)));
    addMember(validation.result, "localizationValid", makeBool(localizationValid));
    addMember(validation.result, "ok", makeBool(validation.ok));
    JsonValue errors = makeArray();
    for (const std::string& error : validation.errors) {
        addElement(errors, makeString(error));
    }
    addMember(validation.result, "errors", std::move(errors));
    addMember(validation.result, "files", filesOk ? stringArray(files) : makeArray());
    return validation.ok;
}

bool loadProjectAndToolchain(const Options& options, hbn::editor::ProjectConfig& project,
                             hbn::editor::ToolchainConfig& toolchain, bool& toolchainLoaded,
                             Response& error) {
    if (!loadProject(options, project, error)) {
        return false;
    }
    return loadToolchain(options, project, toolchain, toolchainLoaded, error);
}

fs::path resolveTool(const hbn::editor::ProjectConfig& project, const std::string& optionValue,
                     const std::string& toolchainValue, const std::string& field, Response& error) {
    std::string value = optionValue;
    if (value.empty()) {
        value = toolchainValue;
    }
    if (value.empty()) {
        error = failure("package.build", "toolchain_not_found",
                        field + " is not configured; pass --" + field,
                        static_cast<int>(ExitCode::Environment));
        return {};
    }
    const fs::path path =
        fs::path(value).is_absolute() ? fs::path(value) : fs::path(project.resolve(value));
    std::error_code fsError;
    if (!fs::is_regular_file(path, fsError)) {
        error = failure("package.build", "not_found",
                        field + " not found: " + path.string() + " (run project doctor)",
                        static_cast<int>(ExitCode::NotFound));
        return {};
    }
    return absolutePath(path);
}

struct ScriptPaths {
    fs::path assembly;
    fs::path runtimeConfig;
    fs::path bootstrap;
};

bool resolveScriptPath(const hbn::editor::ProjectConfig& project, const std::string& configured,
                       const std::string& fallback, const std::string& field, fs::path& path,
                       Response& error) {
    const std::string value = configured.empty() ? fallback : configured;
    if (value.empty()) {
        error = failure("package.build", "invalid_project", field + " is not configured",
                        static_cast<int>(ExitCode::Invalid));
        return false;
    }
    path = absolutePath(fs::path(project.resolve(value)));
    std::error_code fsError;
    if (!fs::is_regular_file(path, fsError)) {
        error = failure("package.build", "not_found", field + " not found: " + path.string(),
                        static_cast<int>(ExitCode::NotFound));
        return false;
    }
    return true;
}

bool buildScripts(const hbn::editor::ProjectConfig& project,
                  const hbn::editor::ToolchainConfig& toolchain, bool toolchainLoaded,
                  const Options& options, ScriptPaths& paths, JsonValue& report, Response& error) {
    report = makeObject();
    if (project.scripts.project.empty()) {
        addMember(report, "skipped", makeBool(true));
        return true;
    }

    const fs::path projectPath = project.resolve(project.scripts.project);
    std::error_code fsError;
    if (!fs::is_regular_file(projectPath, fsError)) {
        error = failure("package.build", "not_found",
                        "script project not found: " + projectPath.string(),
                        static_cast<int>(ExitCode::NotFound));
        return false;
    }

    std::string outputValue = options.value("script-output");
    if (outputValue.empty()) {
        outputValue = project.scripts.output;
    }
    if (outputValue.empty() && !project.scripts.assembly.empty()) {
        outputValue = fs::path(project.scripts.assembly).parent_path().string();
    }
    if (outputValue.empty()) {
        error =
            failure("package.build", "invalid_project", "project does not configure scripts.output",
                    static_cast<int>(ExitCode::Invalid));
        return false;
    }
    const fs::path outputDirectory = project.resolve(outputValue);

    std::string assemblyName = project.scripts.assembly.empty()
                                   ? projectPath.stem().string()
                                   : fs::path(project.scripts.assembly).stem().string();
    fs::path plannedAssembly = fs::path(outputDirectory) / (assemblyName + ".dll");

    const std::string bootstrapValue =
        !project.scripts.bootstrap.empty()
            ? project.scripts.bootstrap
            : (toolchainLoaded ? toolchain.scripting.bootstrap : std::string{});
    if (!resolveScriptPath(project, bootstrapValue, std::string{}, "scripts.bootstrap",
                           paths.bootstrap, error)) {
        return false;
    }

    hbn::script::ScriptCompileConfig config;
    config.projectPath = projectPath.string();
    config.outputDirectory = outputDirectory.string();
    config.configuration = options.value("config", "Release");
    config.assemblyName = assemblyName;
    config.scriptingAssemblyPath = paths.bootstrap.string();

    addMember(report, "project", makeString(projectPath.string()));
    addMember(report, "configuration", makeString(config.configuration));
    addMember(report, "output", makeString(outputDirectory.string()));
    addMember(report, "assembly", makeString(plannedAssembly.string()));

    hbn::script::ScriptCompiler compiler;
    hbn::script::ScriptCompileResult compiled;
    std::string message;
    const bool built = compiler.build(config, compiled, &message);
    if (!compiled.assemblyPath.empty()) {
        plannedAssembly = compiled.assemblyPath;
    }
    addMember(report, "built", makeBool(built));
    addMember(report, "success", makeBool(compiled.success));
    addMember(report, "exitCode", makeNumber(compiled.exitCode));
    if (!compiled.output.empty()) {
        addMember(report, "compilerOutput", makeString(compiled.output));
    }
    if (!built || !compiled.success) {
        error = failure("package.build", "script_build_failed",
                        message.empty() ? "script build failed" : message,
                        static_cast<int>(ExitCode::Runtime));
        return false;
    }
    if (!fs::is_regular_file(plannedAssembly, fsError)) {
        error = failure("package.build", "not_found",
                        "script assembly was not produced: " + plannedAssembly.string(),
                        static_cast<int>(ExitCode::Runtime));
        return false;
    }
    paths.assembly = absolutePath(plannedAssembly);
    if (!resolveScriptPath(project, project.scripts.runtimeConfig,
                           toolchainLoaded ? toolchain.scripting.runtimeConfig : std::string{},
                           "scripts.runtimeConfig", paths.runtimeConfig, error)) {
        return false;
    }
    return true;
}

#if defined(HBN_CLI_HAS_ASSET_IMPORT)
bool syncAssets(const hbn::editor::ProjectConfig& project, const Options& options,
                fs::path& assetsRoot, JsonValue& report, Response& error) {
    hbn::asset_import::SyncOptions sync;
    sync.import.projectRoot = project.projectRoot;
    sync.import.sourceRoot = project.resolve(project.assets.source);
    sync.import.outputRoot = project.resolve(project.assets.cooked);
    sync.import.database = project.resolve(project.assets.database);
    sync.import.target = options.value("target", project.parcel.importConfig.target);
    if (sync.import.target.empty()) {
        sync.import.target = "windows";
    }
    sync.import.jobs = static_cast<std::uint32_t>(std::max(project.parcel.importConfig.jobs, 1));
    if (options.has("jobs")) {
        const std::optional<std::uint32_t> jobs = parseJobs(options.value("jobs"));
        if (!jobs.has_value()) {
            error = failure("package.build", "invalid_argument",
                            "--jobs must be a positive integer", static_cast<int>(ExitCode::Usage));
            return false;
        }
        sync.import.jobs = *jobs;
    }
    if (!project.parcel.importConfig.shaderManifest.empty()) {
        sync.import.shaderManifest = project.resolve(project.parcel.importConfig.shaderManifest);
    }
    sync.pack.projectRoot = project.projectRoot;
    std::string packConfig = options.value("pack-config");
    if (packConfig.empty()) {
        packConfig = project.assets.packConfig;
    }
    if (packConfig.empty()) {
        packConfig = project.parcel.packConfig.config;
    }
    if (packConfig.empty()) {
        packConfig = "pack.json";
    }
    sync.pack.configPath = project.resolve(packConfig);
    sync.pack.packageName = options.value("package", project.assets.package);
    sync.pack.packageVersion = options.value("version", project.assets.version);
    sync.pack.target = options.value("target", sync.import.target);
    sync.pack.compression = options.value("compression");
    sync.pack.clean = options.flag("clean");
    sync.pack.verifyOutput = true;
    if (options.has("block-size")) {
        const std::optional<int> blockSize = parseInt(options.value("block-size"));
        if (!blockSize.has_value() || *blockSize <= 0) {
            error = failure("package.build", "invalid_argument",
                            "--block-size must be a positive integer",
                            static_cast<int>(ExitCode::Usage));
            return false;
        }
        sync.pack.blockSize = static_cast<std::uint32_t>(*blockSize);
    }

    const hbn::asset_import::SyncSummary summary = hbn::asset_import::runSync(sync);
    report = makeObject();
    addMember(report, "schema", makeNumber(1));
    JsonValue import = makeObject();
    addMember(import, "imported", makeNumber(summary.import.imported));
    addMember(import, "skipped", makeNumber(summary.import.skipped));
    addMember(import, "failed", makeNumber(summary.import.failed));
    addMember(import, "warnings", makeNumber(summary.import.warnings));
    addMember(report, "import", std::move(import));
    JsonValue pack = makeObject();
    addMember(pack, "output", makeString(summary.pack.outputDirectory));
    addMember(pack, "assetCount", makeNumber(summary.pack.assetCount));
    addMember(pack, "bundleCount", makeNumber(summary.pack.bundleCount));
    addMember(pack, "manifestBytes", makeNumber(static_cast<double>(summary.pack.manifestBytes)));
    addMember(pack, "outputVerified", makeBool(summary.pack.outputVerified));
    addMember(report, "pack", std::move(pack));
    addMember(report, "verifyExecuted", makeBool(summary.verifyExecuted));
    addMember(report, "elapsedMs", makeNumber(static_cast<double>(summary.elapsedMs)));

    if (!summary.ok()) {
        std::string message = summary.error;
        if (message.empty() && !summary.import.ok()) {
            message = summary.import.error.empty() ? "asset import failed" : summary.import.error;
        }
        if (message.empty() && !summary.pack.ok()) {
            message = summary.pack.error.empty() ? "asset pack failed" : summary.pack.error;
        }
        if (message.empty() && summary.verifyExecuted && !summary.verify.ok()) {
            message = summary.verify.error.empty() ? "asset verify failed" : summary.verify.error;
        }
        error = failure("package.build", "asset_sync_failed",
                        message.empty() ? "asset sync failed" : message,
                        static_cast<int>(ExitCode::Invalid));
        return false;
    }
    if (summary.pack.outputDirectory.empty()) {
        error = failure("package.build", "asset_sync_failed",
                        "asset pack did not report an output directory",
                        static_cast<int>(ExitCode::Runtime));
        return false;
    }
    assetsRoot = absolutePath(summary.pack.outputDirectory);
    return true;
}
#endif

bool bakeInputForPackage(const hbn::editor::ProjectConfig& project, const Options& options,
                         JsonValue& report, Response& error) {
    report = makeObject();
    if (project.input.asset.empty()) {
        return true;
    }
    if (project.input.cooked.empty()) {
        report = makeObject();
        addMember(report, "baked", makeBool(false));
        addMember(report, "reason", makeString("input.cooked is not configured"));
        return true;
    }
    const fs::path source = absolutePath(fs::path(project.resolve(project.input.asset)));
    const fs::path output = absolutePath(fs::path(project.resolve(project.input.cooked)));
    std::error_code fsError;
    if (!fs::is_regular_file(source, fsError)) {
        error = failure("package.build", "not_found",
                        "input source asset not found: " + source.string(),
                        static_cast<int>(ExitCode::NotFound));
        return false;
    }
    fs::create_directories(output.parent_path(), fsError);
    if (fsError) {
        error = failure("package.build", "io_error",
                        "failed to create input cook directory: " + fsError.message(),
                        static_cast<int>(ExitCode::Runtime));
        return false;
    }
    Options bake;
    bake.positionals = {"input", "bake"};
    bake.values["asset"] = source.string();
    bake.values["output"] = output.string();
    bake.flags.insert("verify");
    if (!options.value("project").empty()) {
        bake.values["project"] = options.value("project");
    }
    const Response response = runInput(bake);
    if (!response.ok) {
        error = relabel(response, "package.build");
        return false;
    }
    if (const JsonValue* result = response.json.Find("result"); result != nullptr) {
        report = *result;
    }
    addMember(report, "baked", makeBool(true));
    return true;
}

bool runPackager(const fs::path& packager, const fs::path& packageDir, const fs::path& game,
                 const fs::path& assetsRoot, const fs::path& scene, const ScriptPaths& scripts,
                 const hbn::editor::ProjectConfig& project, const Options& options,
                 const std::string& packageName, const std::string& version, JsonValue& report,
                 Response& error) {
    const fs::path packagerReport = fs::path(packageDir.string() + ".packager.json");
    std::error_code fsError;
    fs::create_directories(packageDir.parent_path(), fsError);
    if (fsError) {
        error = failure("package.build", "io_error",
                        "failed to create package output parent: " + fsError.message(),
                        static_cast<int>(ExitCode::Runtime));
        return false;
    }
    fs::remove(packagerReport, fsError);

    std::vector<std::string> arguments;
    arguments.push_back("--game=" + game.string());
    arguments.push_back("--assets=" + assetsRoot.string());
    arguments.push_back("--output=" + packageDir.string());
    arguments.push_back("--package=" + packageName);
    arguments.push_back("--package-version=" + version);
    arguments.push_back("--scene=" + scene.string());
    arguments.push_back("--report-json=" + packagerReport.string());
    if (!scripts.assembly.empty()) {
        arguments.push_back("--script-assembly=" + scripts.assembly.string());
        arguments.push_back("--script-runtime-config=" + scripts.runtimeConfig.string());
        arguments.push_back("--script-bootstrap=" + scripts.bootstrap.string());
        if (options.has("script-class")) {
            arguments.push_back("--script-class=" + options.value("script-class"));
        }
    }
    std::string inputValue = project.input.cooked;
    if (!inputValue.empty()) {
        const fs::path inputPath = absolutePath(fs::path(project.resolve(inputValue)));
        if (!fs::is_regular_file(inputPath, fsError)) {
            error = failure("package.build", "not_found",
                            "input asset not found: " + inputPath.string(),
                            static_cast<int>(ExitCode::NotFound));
            return false;
        }
        arguments.push_back("--input-asset=" + inputPath.string());
    }
    for (const std::string& key : {"languages", "languages-json", "base-l10n"}) {
        if (options.has(key) && !options.value(key).empty()) {
            arguments.push_back("--" + key + "=" + project.resolve(options.value(key)));
        }
    }
    for (const std::string& key : {"default-locale", "remote-manifest", "base-url"}) {
        if (options.has(key)) {
            arguments.push_back("--" + key + "=" + options.value(key));
        }
    }
    if (options.has("world") && !options.value("world").empty()) {
        arguments.push_back("--world=" + project.resolve(options.value("world")));
    }
    if (options.flag("force")) {
        arguments.push_back("--force");
    }

    std::string command = quoteArgument(packager.string());
    for (const std::string& argument : arguments) {
        command += " ";
        command += quoteArgument(argument);
    }
    int exitCode = -1;
    std::string output;
    std::string processError;
    if (!runProcess(command, packageDir.parent_path(), exitCode, output, processError)) {
        error = failure("package.build", "packager_failed",
                        "failed to start hbn_packager: " + processError,
                        static_cast<int>(ExitCode::Runtime));
        return false;
    }
    report = makeObject();
    addMember(report, "exitCode", makeNumber(exitCode));
    addMember(report, "output", makeString(output));
    if (exitCode != 0) {
        error = failure("package.build", "packager_failed",
                        "hbn_packager failed with exit code " + std::to_string(exitCode) +
                            (output.empty() ? std::string{} : ": " + output),
                        static_cast<int>(ExitCode::Invalid));
        return false;
    }
    const std::string reportText = readTextFile(packagerReport);
    if (const std::optional<JsonValue> parsed = parseJsonObject(reportText); parsed.has_value()) {
        addMember(report, "report", *parsed);
    }
    fs::remove(packagerReport, fsError);
    return true;
}

bool validatePackageAndReport(const fs::path& packageDir, JsonValue& result, Response& error) {
    PackageValidation validation;
    if (!validatePackage(packageDir, validation)) {
        error = failure("package.verify", "invalid_package",
                        validation.errors.empty() ? "package validation failed"
                                                  : validation.errors.front(),
                        static_cast<int>(ExitCode::Invalid));
        return false;
    }
    result = validation.result;
    return true;
}

std::string packageOutputValue(const hbn::editor::ProjectConfig& project) {
    std::string value = project.package.output;
    return value.empty() ? "build/package" : value;
}

bool resolvePackageLocation(const Options& options, hbn::editor::ProjectConfig& project,
                            bool& hasProject, fs::path& packageDir, Response& error) {
    const std::string dir = options.value("dir");
    if (!dir.empty()) {
        packageDir = absolutePath(dir);
        return true;
    }
    if (!loadProject(options, project, error)) {
        return false;
    }
    hasProject = true;
    packageDir = absolutePath(fs::path(project.resolve(packageOutputValue(project))));
    return true;
}

Response runPackageDirectory(const fs::path& packageDir, const Options& options,
                             const hbn::editor::ProjectConfig* project) {
    JsonValue validationResult;
    Response validationError;
    if (!validatePackageAndReport(packageDir, validationResult, validationError)) {
        return relabel(std::move(validationError), "package.run");
    }

    std::int32_t frames = 3;
    if (options.has("frames")) {
        const std::optional<std::int32_t> parsed = parseFrames(options.value("frames"));
        if (!parsed.has_value()) {
            return failure("package.run", "invalid_argument",
                           "--frames must be a non-negative integer",
                           static_cast<int>(ExitCode::Usage));
        }
        frames = *parsed;
    } else if (project != nullptr) {
        frames = project->run.frames;
    }

    fs::path screenshot;
    if (options.has("screenshot") && !options.value("screenshot").empty()) {
        screenshot =
            fs::path(project != nullptr ? project->resolve(options.value("screenshot"))
                                        : absolutePath(options.value("screenshot")).string());
        screenshot = absolutePath(screenshot);
    }
    std::string reportValue = options.value("report-json");
    fs::path reportPath;
    if (reportValue.empty()) {
        reportPath = packageDir / "run.json";
    } else {
        reportPath = absolutePath(project != nullptr ? project->resolve(reportValue)
                                                     : fs::path(reportValue).string());
    }
    const fs::path runBat = packageDir / "run.bat";
    std::error_code fsError;
    if (!fs::is_regular_file(runBat, fsError)) {
        return failure("package.run", "not_found", "run.bat not found: " + runBat.string(),
                       static_cast<int>(ExitCode::NotFound));
    }

    const bool inputPlanRequested = options.has("input-plan");
    fs::path inputPlanPath;
    fs::path inputReportPath;
    fs::path inputTracePath;
    if (inputPlanRequested) {
        const std::string value = options.value("input-plan");
        if (value.empty()) {
            return failure("package.run", "invalid_argument", "--input-plan requires a path",
                           static_cast<int>(ExitCode::Usage));
        }
        inputPlanPath =
            absolutePath(project != nullptr ? project->resolve(value) : fs::path(value).string());
        if (!fs::is_regular_file(inputPlanPath, fsError)) {
            return failure("package.run", "not_found",
                           "input plan not found: " + inputPlanPath.string(),
                           static_cast<int>(ExitCode::NotFound));
        }
        const std::string inputReportValue = options.value("input-report");
        inputReportPath =
            inputReportValue.empty()
                ? packageDir / "input-report.json"
                : absolutePath(project != nullptr ? project->resolve(inputReportValue)
                                                  : fs::path(inputReportValue).string());
        if (options.has("input-trace")) {
            const std::string traceValue = options.value("input-trace");
            if (traceValue.empty()) {
                return failure("package.run", "invalid_argument", "--input-trace requires a path",
                               static_cast<int>(ExitCode::Usage));
            }
            inputTracePath = absolutePath(project != nullptr ? project->resolve(traceValue)
                                                             : fs::path(traceValue).string());
        }
        if (!inputReportPath.parent_path().empty()) {
            fs::create_directories(inputReportPath.parent_path(), fsError);
            if (fsError) {
                return failure("package.run", "io_error",
                               "cannot create input report directory: " + fsError.message(),
                               static_cast<int>(ExitCode::Runtime));
            }
        }
        if (!inputTracePath.empty() && !inputTracePath.parent_path().empty()) {
            fs::create_directories(inputTracePath.parent_path(), fsError);
            if (fsError) {
                return failure("package.run", "io_error",
                               "cannot create input trace directory: " + fsError.message(),
                               static_cast<int>(ExitCode::Runtime));
            }
        }
    } else if (options.has("input-trace")) {
        return failure("package.run", "invalid_argument", "--input-trace requires --input-plan",
                       static_cast<int>(ExitCode::Usage));
    }

    JsonValue result = makeObject();
    addMember(result, "validation", validationResult);
    addMember(result, "directory", makeString(packageDir.string()));
    addMember(result, "frames", makeNumber(frames));
    addMember(result, "headless", makeBool(!options.flag("window")));
    if (!screenshot.empty()) {
        addMember(result, "screenshot", makeString(screenshot.string()));
    }
    addMember(result, "report", makeString(reportPath.string()));
    if (inputPlanRequested) {
        addMember(result, "inputPlan", makeString(inputPlanPath.string()));
        addMember(result, "inputReportPath", makeString(inputReportPath.string()));
        if (!inputTracePath.empty()) {
            addMember(result, "inputTrace", makeString(inputTracePath.string()));
        }
    }

    if (options.dryRun()) {
        addMember(result, "ran", makeBool(false));
        return success("package.run", std::move(result), "would run packaged game");
    }

    std::string command = "cmd.exe /d /c call run.bat";
    if (!options.flag("window")) {
        command += " --headless";
    } else {
        command += " --window";
    }
    if (options.flag("no-audio")) {
        command += " --no-audio";
    }
    command += " " + quoteArgument("--frames=" + std::to_string(frames));
    command += " " + quoteArgument("--report-json=" + reportPath.string());
    if (!screenshot.empty()) {
        command += " " + quoteArgument("--screenshot=" + screenshot.string());
    }
    if (inputPlanRequested) {
        command += " " + quoteArgument("--input-plan=" + inputPlanPath.string());
        command += " " + quoteArgument("--input-report=" + inputReportPath.string());
        if (!inputTracePath.empty()) {
            command += " " + quoteArgument("--input-trace=" + inputTracePath.string());
        }
        if (options.flag("strict-plan")) {
            command += " --strict-plan";
        }
    }
    for (const std::string& key : {"language", "default-locale"}) {
        if (options.has(key) && !options.value(key).empty()) {
            command += " " + quoteArgument("--" + key + "=" + options.value(key));
        }
    }
    for (const std::string& key : {"language-settings", "languages-root"}) {
        if (!options.has(key) || options.value(key).empty()) {
            continue;
        }
        const fs::path path = project != nullptr ? fs::path(project->resolve(options.value(key)))
                                                 : absolutePath(options.value(key));
        command += " " + quoteArgument("--" + key + "=" + path.string());
    }

    int exitCode = -1;
    std::string output;
    std::string processError;
    if (!runProcess(command, packageDir, exitCode, output, processError)) {
        return failure("package.run", "run_failed",
                       "failed to start packaged game: " + processError,
                       static_cast<int>(ExitCode::Runtime));
    }
    addMember(result, "exitCode", makeNumber(exitCode));
    addMember(result, "output", makeString(output));
    if (exitCode != 0) {
        return failure("package.run", "run_failed",
                       "packaged game exited with code " + std::to_string(exitCode) +
                           (output.empty() ? std::string{} : ": " + output),
                       static_cast<int>(ExitCode::Runtime));
    }
    if (!screenshot.empty()) {
        const std::uintmax_t size = fs::file_size(screenshot, fsError);
        if (fsError || size == 0) {
            return failure("package.run", "screenshot_failed",
                           "screenshot was not written: " + screenshot.string(),
                           static_cast<int>(ExitCode::ScreenshotUnavailable));
        }
        addMember(result, "screenshotBytes", makeNumber(static_cast<double>(size)));
    }
    if (!fs::is_regular_file(reportPath, fsError)) {
        return failure("package.run", "run_failed",
                       "run report was not written: " + reportPath.string(),
                       static_cast<int>(ExitCode::Runtime));
    }
    const std::string reportText = readTextFile(reportPath);
    if (const std::optional<JsonValue> parsed = parseJsonObject(reportText); parsed.has_value()) {
        const JsonValue* errors = parsed->Find("errors");
        if (errors != nullptr && errors->IsArray() && !errors->array_value.empty()) {
            return failure("package.run", "run_failed",
                           "run report contains errors: " + reportPath.string(),
                           static_cast<int>(ExitCode::Invalid));
        }
        addMember(result, "runReport", *parsed);
    } else {
        return failure("package.run", "run_failed",
                       "run report is invalid JSON: " + reportPath.string(),
                       static_cast<int>(ExitCode::Invalid));
    }
    if (inputPlanRequested) {
        if (!fs::is_regular_file(inputReportPath, fsError)) {
            return failure("package.run", "run_failed",
                           "input report was not written: " + inputReportPath.string(),
                           static_cast<int>(ExitCode::Runtime));
        }
        const std::optional<JsonValue> inputReport = parseJsonObject(readTextFile(inputReportPath));
        if (!inputReport.has_value()) {
            return failure("package.run", "run_failed",
                           "input report is invalid JSON: " + inputReportPath.string(),
                           static_cast<int>(ExitCode::Invalid));
        }
        addMember(result, "inputReport", *inputReport);
        if (!inputTracePath.empty() && !fs::is_regular_file(inputTracePath, fsError)) {
            return failure("package.run", "run_failed",
                           "input trace was not written: " + inputTracePath.string(),
                           static_cast<int>(ExitCode::Runtime));
        }
    }
    return success("package.run", std::move(result), "packaged game ran successfully");
}

JsonValue responseResult(const Response& response) {
    if (const JsonValue* result = response.json.Find("result");
        result != nullptr && result->IsObject()) {
        return *result;
    }
    return makeObject();
}

std::string responseErrorText(const Response& response) {
    if (const JsonValue* error = response.json.Find("error"); error != nullptr) {
        if (const JsonValue* message = error->Find("message");
            message != nullptr && message->IsString() && !message->string_value.empty()) {
            return message->string_value;
        }
    }
    return response.text.empty() ? std::string("stage failed") : response.text;
}

void addReleaseStage(JsonValue& stages, std::string name, const bool ok,
                     JsonValue report = makeObject(), std::string error = {}) {
    JsonValue stage = makeObject();
    addMember(stage, "name", makeString(std::move(name)));
    addMember(stage, "ok", makeBool(ok));
    if (report.IsObject() && !report.object_value.empty()) {
        addMember(stage, "report", std::move(report));
    }
    if (!error.empty()) {
        addMember(stage, "error", makeString(std::move(error)));
    }
    addElement(stages, std::move(stage));
}

bool writeReleaseManifest(const fs::path& path, const JsonValue& manifest, std::string& error) {
    return writeTextFile(path, serialize(manifest, true) + "\n", error);
}

Response releaseFailure(JsonValue& manifest, JsonValue& stages, const fs::path& releaseRoot,
                        const std::string& stage, const Response& stageError) {
    const std::string message = stage + ": " + responseErrorText(stageError);
    addReleaseStage(stages, stage, false, makeObject(), message);
    addMember(manifest, "stages", stages);
    addMember(manifest, "ok", makeBool(false));
    addMember(manifest, "stage", makeString(stage));
    JsonValue errors = makeArray();
    addElement(errors, makeString(message));
    addMember(manifest, "errors", std::move(errors));
    std::string manifestError;
    const bool written =
        writeReleaseManifest(releaseRoot / "release.json", manifest, manifestError);
    Response response = failure("release", "stage_failed", message,
                                stageError.exitCode == 0 ? static_cast<int>(ExitCode::Runtime)
                                                         : stageError.exitCode);
    addMember(response.json, "stage", makeString(stage));
    if (written) {
        addMember(response.json, "result", manifest);
    } else {
        addMember(response.json, "manifestError", makeString(manifestError));
    }
    return response;
}

bool hashPackageFiles(const fs::path& root, const std::vector<std::string>& files,
                      JsonValue& result, std::string& error) {
    result = makeArray();
    for (const std::string& file : files) {
        const fs::path path = root / fs::path(file);
        std::error_code fsError;
        const std::uintmax_t size = fs::file_size(path, fsError);
        if (fsError) {
            error = "failed to read file size: " + path.string() + ": " + fsError.message();
            return false;
        }
        const auto hash = parcel::core::Sha256File(path.string());
        if (!hash) {
            error = "failed to hash " + path.string();
            return false;
        }
        JsonValue item = makeObject();
        addMember(item, "path", makeString(file));
        addMember(item, "bytes", makeNumber(static_cast<double>(size)));
        addMember(item, "sha256", makeString(hash.Value().ToHex()));
        addElement(result, std::move(item));
    }
    return true;
}

std::string gitCommit(const fs::path& root) {
    int exitCode = -1;
    std::string output;
    std::string error;
    if (!runProcess("git rev-parse HEAD", root, exitCode, output, error) || exitCode != 0) {
        return {};
    }
    return trimText(std::move(output));
}

#if defined(HBN_CLI_HAS_ASSET_IMPORT)
Response buildPackage(const Options& options) {
    hbn::editor::ProjectConfig project;
    hbn::editor::ToolchainConfig toolchain;
    bool toolchainLoaded = false;
    Response error;
    if (!loadProjectAndToolchain(options, project, toolchain, toolchainLoaded, error)) {
        return relabel(std::move(error), "package.build");
    }

    const std::string outputValue =
        options.value("output").empty() ? packageOutputValue(project) : options.value("output");
    const fs::path packageDir = absolutePath(fs::path(project.resolve(outputValue)));
    const std::string packageName = options.value(
        "package", project.assets.package.empty() ? project.name : project.assets.package);
    const std::string version = options.value(
        "version", project.assets.version.empty() ? project.version : project.assets.version);
    const std::string sceneValue =
        options.value("scene").empty() ? project.scene : options.value("scene");
    if (sceneValue.empty()) {
        return failure("package.build", "invalid_project", "project does not configure scene",
                       static_cast<int>(ExitCode::Invalid));
    }
    const fs::path scene = absolutePath(fs::path(project.resolve(sceneValue)));
    std::error_code fsError;
    if (!fs::is_regular_file(scene, fsError)) {
        return failure("package.build", "not_found", "scene not found: " + scene.string(),
                       static_cast<int>(ExitCode::NotFound));
    }

    const fs::path game =
        resolveTool(project, options.value("game"), toolchain.game, "game", error);
    if (game.empty()) {
        return relabel(std::move(error), "package.build");
    }
    const fs::path packager =
        resolveTool(project, options.value("packager"), toolchain.packager, "packager", error);
    if (packager.empty()) {
        return relabel(std::move(error), "package.build");
    }

    if (options.dryRun()) {
        JsonValue result = makeObject();
        addMember(result, "dryRun", makeBool(true));
        addMember(result, "output", makeString(packageDir.string()));
        addMember(result, "package", makeString(packageName));
        addMember(result, "version", makeString(version));
        addMember(result, "scene", makeString(scene.string()));
        return success("package.build", std::move(result), "would package " + packageName);
    }

    ScriptPaths scripts;
    JsonValue scriptReport;
    if (!buildScripts(project, toolchain, toolchainLoaded, options, scripts, scriptReport, error)) {
        return relabel(std::move(error), "package.build");
    }
    JsonValue assetReport;
    fs::path assetsRoot;
    if (!syncAssets(project, options, assetsRoot, assetReport, error)) {
        return relabel(std::move(error), "package.build");
    }

    JsonValue inputReport;
    if (!bakeInputForPackage(project, options, inputReport, error)) {
        return relabel(std::move(error), "package.build");
    }

    JsonValue packagerReport;
    if (!runPackager(packager, packageDir, game, assetsRoot, scene, scripts, project, options,
                     packageName, version, packagerReport, error)) {
        return relabel(std::move(error), "package.build");
    }

    JsonValue validation;
    if (!validatePackageAndReport(packageDir, validation, error)) {
        return relabel(std::move(error), "package.build");
    }

    JsonValue result = makeObject();
    addMember(result, "output", makeString(packageDir.string()));
    addMember(result, "package", makeString(packageName));
    addMember(result, "version", makeString(version));
    addMember(result, "scene", makeString(scene.string()));
    addMember(result, "assets", makeString(assetsRoot.string()));
    addMember(result, "scripts", std::move(scriptReport));
    addMember(result, "assetSync", std::move(assetReport));
    addMember(result, "packager", std::move(packagerReport));
    addMember(result, "input", std::move(inputReport));
    addMember(result, "validation", std::move(validation));
    const auto hash = parcel::core::Sha256File((packageDir / "assets" / "manifest.bytes").string());
    addMember(result, "manifestHash", makeString(hash ? hash.Value().ToHex() : std::string{}));
    std::vector<std::string> files;
    std::string filesError;
    if (collectFiles(packageDir, files, filesError)) {
        addMember(result, "files", stringArray(files));
    } else {
        addMember(result, "files", makeArray());
        addMember(result, "filesError", makeString(filesError));
    }

    Response runResponse;
    if (options.flag("run")) {
        runResponse = runPackageDirectory(packageDir, options, &project);
        addMember(result, "run", runResponse.json);
    }
    Response response = success("package.build", std::move(result),
                                "packaged " + packageName + " -> " + packageDir.string());
    if (!runResponse.ok && options.flag("run")) {
        markFailure(response, "package_run_failed", "package built but smoke run failed",
                    static_cast<int>(ExitCode::Invalid));
    }
    return response;
}
#else
Response buildPackage(const Options&) {
    return failure("package.build", "unavailable",
                   "hbn_asset_import is not enabled in this build "
                   "(HBN_ENABLE_ASSET_IMPORT=OFF)",
                   static_cast<int>(ExitCode::Environment));
}
#endif

#if defined(HBN_CLI_HAS_ASSET_IMPORT)
Response releaseCommand(const Options& options) {
    hbn::editor::ProjectConfig project;
    hbn::editor::ToolchainConfig toolchain;
    bool toolchainLoaded = false;
    Response error;
    if (!loadProjectAndToolchain(options, project, toolchain, toolchainLoaded, error)) {
        return relabel(std::move(error), "release");
    }

    const std::string packageName =
        project.assets.package.empty() ? project.name : project.assets.package;
    if (packageName.empty()) {
        return failure("release", "invalid_project", "project does not configure a package name",
                       static_cast<int>(ExitCode::Invalid));
    }
    const std::string projectVersion =
        project.version.empty() ? project.assets.version : project.version;
    const std::string version = options.value("version", projectVersion);
    if (version.empty()) {
        return failure("release", "invalid_project", "project does not configure a version",
                       static_cast<int>(ExitCode::Invalid));
    }

    const fs::path releaseRoot =
        absolutePath(options.value("output").empty()
                         ? fs::path(project.resolve("build/release/" + packageName + "-" + version))
                         : fs::path(project.resolve(options.value("output"))));
    const fs::path packageDir = releaseRoot / "package";
    const fs::path releaseManifestPath = releaseRoot / "release.json";
    const fs::path runReportPath = releaseRoot / "run.json";
    const std::string screenshotValue = options.value("screenshot");
    const fs::path screenshot =
        absolutePath(screenshotValue.empty() ? releaseRoot / "screenshot.png"
                                             : fs::path(project.resolve(screenshotValue)));
    std::string zipStem = packageName + "-" + version + "-win64.zip";
    std::replace_if(
        zipStem.begin(), zipStem.end(),
        [](const char character) {
            return character == '/' || character == '\\' || character == ':';
        },
        '-');
    const fs::path zipPath = releaseRoot / zipStem;

    const std::string sceneValue =
        options.value("scene").empty() ? project.scene : options.value("scene");
    if (sceneValue.empty()) {
        return failure("release", "invalid_project", "project does not configure scene",
                       static_cast<int>(ExitCode::Invalid));
    }
    const fs::path scene = absolutePath(fs::path(project.resolve(sceneValue)));
    std::error_code fsError;
    if (!fs::is_regular_file(scene, fsError)) {
        return failure("release", "not_found", "scene not found: " + scene.string(),
                       static_cast<int>(ExitCode::NotFound));
    }
    const fs::path game =
        resolveTool(project, options.value("game"), toolchain.game, "game", error);
    if (game.empty()) {
        return relabel(std::move(error), "release");
    }
    const fs::path packager =
        resolveTool(project, options.value("packager"), toolchain.packager, "packager", error);
    if (packager.empty()) {
        return relabel(std::move(error), "release");
    }

    std::int32_t frames = 60;
    if (options.has("frames")) {
        const std::optional<std::int32_t> parsed = parseFrames(options.value("frames"));
        if (!parsed.has_value()) {
            return failure("release", "invalid_argument", "--frames must be a non-negative integer",
                           static_cast<int>(ExitCode::Usage));
        }
        frames = *parsed;
    }
    const std::string configuration = options.value("config", "Release");

    if (options.dryRun()) {
        JsonValue result = makeObject();
        addMember(result, "dryRun", makeBool(true));
        addMember(result, "output", makeString(releaseRoot.string()));
        addMember(result, "package", makeString(packageName));
        addMember(result, "version", makeString(version));
        addMember(result, "configuration", makeString(configuration));
        addMember(result, "scene", makeString(scene.string()));
        addMember(result, "game", makeString(game.string()));
        addMember(result, "packager", makeString(packager.string()));
        addMember(result, "frames", makeNumber(frames));
        addMember(result, "screenshot", makeString(screenshot.string()));
        addMember(result, "zip", makeBool(options.flag("zip")));
        return success("release", std::move(result), "would release " + packageName);
    }

    fs::create_directories(releaseRoot, fsError);
    if (fsError) {
        return failure("release", "io_error",
                       "failed to create release directory: " + fsError.message(),
                       static_cast<int>(ExitCode::Runtime));
    }
    fs::remove(releaseManifestPath, fsError);
    fs::remove(runReportPath, fsError);
    fs::remove(screenshot, fsError);
    fs::remove(zipPath, fsError);

    JsonValue manifest = makeObject();
    addMember(manifest, "schema", makeNumber(1));
    addMember(manifest, "name", makeString(project.name));
    addMember(manifest, "projectVersion", makeString(projectVersion));
    addMember(manifest, "version", makeString(version));
    addMember(manifest, "engineVersion",
              makeString(toolchain.engineVersion.empty() ? "unknown" : toolchain.engineVersion));
    addMember(manifest, "configuration", makeString(configuration));
    addMember(manifest, "project", makeString(project.projectFile));
    addMember(manifest, "output", makeString(releaseRoot.string()));
    addMember(manifest, "package", makeString(packageName));
    addMember(manifest, "scene", makeString(scene.string()));
    addMember(manifest, "screenshot", makeString(screenshot.string()));
    addMember(manifest, "runReport", makeString(runReportPath.string()));
    JsonValue stages = makeArray();
    Options validateOptions = options;
    validateOptions.positionals = {"project", "validate"};
    const Response validateResponse = runProject(validateOptions);
    if (!validateResponse.ok) {
        return releaseFailure(manifest, stages, releaseRoot, "project_validate", validateResponse);
    }
    addReleaseStage(stages, "project_validate", true);
    ScriptPaths scripts;
    JsonValue scriptReport;
    if (!buildScripts(project, toolchain, toolchainLoaded, options, scripts, scriptReport, error)) {
        return releaseFailure(manifest, stages, releaseRoot, "script_build", error);
    }
    addReleaseStage(stages, "script_build", true, std::move(scriptReport));
    JsonValue assetReport;
    fs::path assetsRoot;
    if (!syncAssets(project, options, assetsRoot, assetReport, error)) {
        return releaseFailure(manifest, stages, releaseRoot, "asset_sync", error);
    }
    addReleaseStage(stages, "asset_sync", true, std::move(assetReport));
    addMember(manifest, "assets", makeString(assetsRoot.string()));

    JsonValue inputReport;
    if (!bakeInputForPackage(project, options, inputReport, error)) {
        return releaseFailure(manifest, stages, releaseRoot, "input_bake", error);
    }
    if (!project.input.asset.empty()) {
        addReleaseStage(stages, "input_bake", true, std::move(inputReport));
    }
    Options packagerOptions = options;
    packagerOptions.flags.insert("force");
    JsonValue packagerReport;
    if (!runPackager(packager, packageDir, game, assetsRoot, scene, scripts, project,
                     packagerOptions, packageName, version, packagerReport, error)) {
        return releaseFailure(manifest, stages, releaseRoot, "package_build", error);
    }
    JsonValue packageStage = makeObject();
    addMember(packageStage, "output", makeString(packageDir.string()));
    addMember(packageStage, "package", makeString(packageName));
    addMember(packageStage, "version", makeString(version));
    addMember(packageStage, "report", std::move(packagerReport));
    addReleaseStage(stages, "package_build", true, std::move(packageStage));

    PackageValidation validation;
    if (!validatePackage(packageDir, validation)) {
        Response validationError = failure("release", "invalid_package",
                                           validation.errors.empty() ? "package validation failed"
                                                                     : validation.errors.front(),
                                           static_cast<int>(ExitCode::Invalid));
        return releaseFailure(manifest, stages, releaseRoot, "package_validate", validationError);
    }
    JsonValue validationStage = makeObject();
    addMember(validationStage, "ok", makeBool(true));
    addReleaseStage(stages, "package_validate", true, std::move(validationStage));
    JsonValue localization = makeObject();
    std::string validationLocale;
    (void)findString(validation.result, "defaultLocale", validationLocale);
    addMember(localization, "defaultLocale", makeString(validationLocale));
    const auto validationCount = [&](std::string_view key) {
        const JsonValue* value = validation.result.Find(key);
        return value != nullptr && value->IsNumber() ? value->number_value : 0.0;
    };
    addMember(localization, "languagePacks", makeNumber(validationCount("languagePacks")));
    addMember(localization, "languageFiles", makeNumber(validationCount("languageFiles")));
    addMember(localization, "valid", makeBool(true));
    addMember(manifest, "localization", std::move(localization));

    Options runOptions = options;
    runOptions.positionals = {"package", "run"};
    runOptions.values["dir"] = packageDir.string();
    runOptions.values["frames"] = std::to_string(frames);
    runOptions.values["screenshot"] = screenshot.string();
    runOptions.values["report-json"] = runReportPath.string();
    const Response runResponse = runPackageDirectory(packageDir, runOptions, &project);
    if (!runResponse.ok) {
        return releaseFailure(manifest, stages, releaseRoot, "package_run", runResponse);
    }
    JsonValue runResult = responseResult(runResponse);
    addMember(manifest, "packageRun", runResult);
    addReleaseStage(stages, "package_run", true);

    std::vector<std::string> files;
    std::string filesError;
    if (!collectFiles(packageDir, files, filesError)) {
        Response filesFailure =
            failure("release", "io_error", filesError, static_cast<int>(ExitCode::Runtime));
        return releaseFailure(manifest, stages, releaseRoot, "package_files", filesFailure);
    }
    JsonValue hashedFiles;
    if (!hashPackageFiles(packageDir, files, hashedFiles, filesError)) {
        Response hashFailure =
            failure("release", "io_error", filesError, static_cast<int>(ExitCode::Runtime));
        return releaseFailure(manifest, stages, releaseRoot, "package_files", hashFailure);
    }
    addMember(manifest, "files", std::move(hashedFiles));
    addMember(manifest, "fileCount", makeNumber(static_cast<double>(files.size())));
    const auto manifestHash =
        parcel::core::Sha256File((packageDir / "assets" / "manifest.bytes").string());
    addMember(manifest, "manifestHash",
              makeString(manifestHash ? manifestHash.Value().ToHex() : std::string{}));
    const std::string commit = gitCommit(fs::path(project.projectRoot));
    if (!commit.empty()) {
        addMember(manifest, "commit", makeString(commit));
    }

    if (fs::is_regular_file(screenshot, fsError)) {
        const std::uintmax_t size = fs::file_size(screenshot, fsError);
        const auto hash = parcel::core::Sha256File(screenshot.string());
        JsonValue screenshotArtifact = makeObject();
        addMember(screenshotArtifact, "path", makeString(screenshot.string()));
        addMember(screenshotArtifact, "bytes", makeNumber(static_cast<double>(size)));
        addMember(screenshotArtifact, "sha256",
                  makeString(hash ? hash.Value().ToHex() : std::string{}));
        addMember(manifest, "screenshotArtifact", std::move(screenshotArtifact));
    }
    if (options.flag("zip")) {
        std::string zipError;
        if (!createZip(packageDir, files, zipPath, zipError)) {
            Response zipFailure =
                failure("release", "io_error", zipError, static_cast<int>(ExitCode::Runtime));
            return releaseFailure(manifest, stages, releaseRoot, "zip", zipFailure);
        }
        const std::uintmax_t zipBytes = fs::file_size(zipPath, fsError);
        const auto zipHash = parcel::core::Sha256File(zipPath.string());
        JsonValue zip = makeObject();
        addMember(zip, "path", makeString(zipPath.string()));
        addMember(zip, "bytes", makeNumber(static_cast<double>(zipBytes)));
        addMember(zip, "sha256", makeString(zipHash ? zipHash.Value().ToHex() : std::string{}));
        addMember(manifest, "zip", zip);
        addReleaseStage(stages, "zip", true);
    }
    addMember(manifest, "stages", stages);
    addMember(manifest, "ok", makeBool(true));
    addMember(manifest, "errors", makeArray());
    std::string manifestError;
    if (!writeReleaseManifest(releaseManifestPath, manifest, manifestError)) {
        return failure("release", "io_error", "failed to write release manifest: " + manifestError,
                       static_cast<int>(ExitCode::Runtime));
    }

    JsonValue result = makeObject();
    addMember(result, "output", makeString(releaseRoot.string()));
    addMember(result, "package", makeString(packageName));
    addMember(result, "version", makeString(version));
    addMember(result, "manifest", makeString(releaseManifestPath.string()));
    addMember(result, "manifestHash",
              makeString(manifestHash ? manifestHash.Value().ToHex() : std::string{}));
    addMember(result, "screenshot", makeString(screenshot.string()));
    addMember(result, "files", makeNumber(static_cast<double>(files.size())));
    if (const JsonValue* zip = manifest.Find("zip"); zip != nullptr) {
        addMember(result, "zip", *zip);
    }
    return success("release", std::move(result),
                   "released " + packageName + " " + version + " -> " + releaseRoot.string());
}
#else
Response releaseCommand(const Options&) {
    return failure("release", "unavailable",
                   "hbn_asset_import is not enabled in this build "
                   "(HBN_ENABLE_ASSET_IMPORT=OFF)",
                   static_cast<int>(ExitCode::Environment));
}
#endif

Response verifyPackage(const Options& options) {
    hbn::editor::ProjectConfig project;
    bool hasProject = false;
    fs::path packageDir;
    Response error;
    if (!resolvePackageLocation(options, project, hasProject, packageDir, error)) {
        return relabel(std::move(error), "package.verify");
    }
    JsonValue result;
    if (!validatePackageAndReport(packageDir, result, error)) {
        return relabel(std::move(error), "package.verify");
    }
    return success("package.verify", std::move(result), "package verified: " + packageDir.string());
}

Response runPackageCommand(const Options& options) {
    hbn::editor::ProjectConfig project;
    bool hasProject = false;
    fs::path packageDir;
    Response error;
    if (!resolvePackageLocation(options, project, hasProject, packageDir, error)) {
        return relabel(std::move(error), "package.run");
    }
    return runPackageDirectory(packageDir, options, hasProject ? &project : nullptr);
}

} // namespace

Response runRelease(const Options& options) { return releaseCommand(options); }

Response runPackage(const Options& options) {
    if (options.positionals.size() < 2U) {
        return failure("package", "invalid_argument",
                       "package requires a subcommand (build, run, verify)",
                       static_cast<int>(ExitCode::Usage));
    }
    const std::string& command = options.positionals[1];
    if (command == "build") {
        return buildPackage(options);
    }
    if (command == "run") {
        return runPackageCommand(options);
    }
    if (command == "verify") {
        return verifyPackage(options);
    }
    return failure("package", "unknown_command", "unknown package command: " + command,
                   static_cast<int>(ExitCode::Usage));
}

} // namespace hobi::cli
