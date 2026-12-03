#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>

#if defined(HBN_PACKAGER_HAS_STREAMING)
#include <hbn/streaming/world_package.hpp>
#endif

namespace {

namespace fs = std::filesystem;

struct Options {
    fs::path game;
    fs::path runtimeDirectory;
    fs::path assets;
    fs::path output;
    std::string package;
    std::string version = "1.0.0";
    fs::path scriptAssembly;
    fs::path scriptRuntimeConfig;
    fs::path scriptBootstrap;
    fs::path world;
    std::string worldPackagePath;
    std::string scriptClass;
    bool force = false;
};

void printUsage() {
    std::fprintf(stdout,
                 "usage: hbn_packager --game=<exe> --assets=<dir> --output=<dir> "
                 "--package=<name> [options]\n"
                 "options:\n"
                 "  --runtime-dir=<dir>          runtime DLL directory (default: game dir)\n"
                 "  --package-version=<version>  package version (default: 1.0.0)\n"
                 "  --script-assembly=<dll>      managed script assembly\n"
                 "  --script-runtime-config=<json> managed runtime config\n"
                 "  --script-bootstrap=<dll>     managed bootstrap assembly\n"
                 "  --script-class=<type>        script class enabled by run.bat\n"
                 "  --world=<dir|manifest>       validate and stage a baked world\n"
                 "  --force                      replace a non-empty output directory\n");
}

fs::path absolutePath(const fs::path& path) {
    std::error_code error;
    const fs::path absolute = fs::absolute(path, error);
    return (error ? path : absolute).lexically_normal();
}

std::wstring lowerText(std::wstring text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](const wchar_t value) { return static_cast<wchar_t>(std::towlower(value)); });
    return text;
}

bool pathWithin(const fs::path& child, const fs::path& parent) {
    const fs::path normalizedChild = absolutePath(child);
    const fs::path normalizedParent = absolutePath(parent);
    auto childPart = normalizedChild.begin();
    for (auto parentPart = normalizedParent.begin(); parentPart != normalizedParent.end();
         ++parentPart, ++childPart) {
        if (childPart == normalizedChild.end() ||
            lowerText(childPart->wstring()) != lowerText(parentPart->wstring())) {
            return false;
        }
    }
    return true;
}

bool validPackageName(const std::string& value) {
    if (value.empty()) {
        return false;
    }
    return std::all_of(value.begin(), value.end(), [](const char character) {
        const auto byte = static_cast<unsigned char>(character);
        return std::isalnum(byte) != 0 || character == '_' || character == '-' || character == '.';
    });
}

bool validScriptClass(const std::string& value) {
    if (value.empty()) {
        return true;
    }
    return std::all_of(value.begin(), value.end(), [](const char character) {
        const auto byte = static_cast<unsigned char>(character);
        return std::isalnum(byte) != 0 || character == '_' || character == '.' ||
               character == '+' || character == '-';
    });
}

bool readLittleEndianU32(std::ifstream& file, const std::uint64_t offset, std::uint32_t& value) {
    std::array<unsigned char, 4> bytes{};
    file.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!file) {
        return false;
    }
    value = static_cast<std::uint32_t>(bytes[0]) | (static_cast<std::uint32_t>(bytes[1]) << 8U) |
            (static_cast<std::uint32_t>(bytes[2]) << 16U) |
            (static_cast<std::uint32_t>(bytes[3]) << 24U);
    return true;
}

std::string lowerExtension(const fs::path& path) {
    std::string extension = path.extension().string();
    std::transform(
        extension.begin(), extension.end(), extension.begin(),
        [](const unsigned char value) { return static_cast<char>(std::tolower(value)); });
    return extension;
}

bool validateNavMeshAsset(const fs::path& path, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot open navmesh asset: " + path.string();
        return false;
    }
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    constexpr std::uint64_t trailerSize = 8;
    if (size < 0 || static_cast<std::uint64_t>(size) < 64 + trailerSize) {
        error = "navmesh asset is too small: " + path.string();
        return false;
    }
    std::array<char, 8> magic{};
    file.seekg(0, std::ios::beg);
    file.read(magic.data(), static_cast<std::streamsize>(magic.size()));
    constexpr std::array<char, 8> expected = {'H', 'B', 'N', 'N', 'A', 'V', '1', '\0'};
    if (!file || magic != expected) {
        error = "navmesh asset has an invalid magic: " + path.string();
        return false;
    }
    std::uint32_t version = 0;
    std::uint32_t tileCount = 0;
    std::uint32_t tileSize = 0;
    if (!readLittleEndianU32(file, 8, version) || (version != 1 && version != 2) ||
        (version == 1 && !readLittleEndianU32(file, 44, tileCount)) ||
        (version == 2 && !readLittleEndianU32(file, 60, tileCount)) || tileCount != 1 ||
        (version == 1 && !readLittleEndianU32(file, 60, tileSize)) ||
        (version == 2 && !readLittleEndianU32(file, 76, tileSize)) || tileSize == 0 ||
        tileSize > 64U * 1024U * 1024U) {
        error = "navmesh asset header is invalid: " + path.string();
        return false;
    }
    const std::uint64_t headerSize = version == 2 ? 80 : 64;
    if (static_cast<std::uint64_t>(size) != headerSize + tileSize + trailerSize) {
        error = "navmesh asset size does not match its tile payload: " + path.string();
        return false;
    }
    return true;
}

bool validateBehaviorTreeAsset(const fs::path& path, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot open behavior tree asset: " + path.string();
        return false;
    }
    std::array<unsigned char, 4096> buffer{};
    file.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(buffer.size()));
    const std::streamsize count = file.gcount();
    std::size_t offset = 0;
    if (count >= 3 && buffer[0] == 0xef && buffer[1] == 0xbb && buffer[2] == 0xbf) {
        offset = 3;
    }
    while (offset < static_cast<std::size_t>(count) && std::isspace(buffer[offset]) != 0) {
        ++offset;
    }
    if (offset >= static_cast<std::size_t>(count) ||
        (buffer[offset] != '<' && buffer[offset] != '{')) {
        error = "behavior tree asset is not XML or JSON: " + path.string();
        return false;
    }
    return true;
}

bool validateAiAssets(const fs::path& assets, std::string& error) {
    std::size_t navMeshCount = 0;
    std::size_t behaviorTreeCount = 0;
    std::error_code fsError;
    fs::recursive_directory_iterator iterator(assets, fsError);
    const fs::recursive_directory_iterator end;
    if (fsError) {
        error = "failed to scan assets: " + fsError.message();
        return false;
    }
    for (; iterator != end; iterator.increment(fsError)) {
        if (fsError) {
            error = "failed to scan assets: " + fsError.message();
            return false;
        }
        if (!iterator->is_regular_file()) {
            continue;
        }
        const std::string extension = lowerExtension(iterator->path());
        if (extension == ".hbnnav") {
            if (!validateNavMeshAsset(iterator->path(), error)) {
                return false;
            }
            ++navMeshCount;
        } else if (extension == ".hbnbt") {
            if (!validateBehaviorTreeAsset(iterator->path(), error)) {
                return false;
            }
            ++behaviorTreeCount;
        }
    }
    std::fprintf(stdout, "assets: %zu navmesh, %zu behavior trees validated\n", navMeshCount,
                 behaviorTreeCount);
    return true;
}
std::string jsonString(const std::string& value) {
    std::ostringstream output;
    output << '"';
    for (const char character : value) {
        const auto byte = static_cast<unsigned char>(character);
        switch (character) {
        case '"':
            output << "\\\"";
            break;
        case '\\':
            output << "\\\\";
            break;
        case '\n':
            output << "\\n";
            break;
        case '\r':
            output << "\\r";
            break;
        case '\t':
            output << "\\t";
            break;
        default:
            if (byte < 0x20) {
                static constexpr char kHex[] = "0123456789abcdef";
                output << "\\u00" << kHex[byte >> 4] << kHex[byte & 0x0f];
            } else {
                output << character;
            }
            break;
        }
    }
    output << '"';
    return output.str();
}

std::string batchEscape(const std::string& value) {
    std::string escaped;
    escaped.reserve(value.size());
    for (const char character : value) {
        if (character == '%') {
            escaped += "%%";
        } else {
            escaped.push_back(character);
        }
    }
    return escaped;
}

bool writeText(const fs::path& path, const std::string& text, bool crlf) {
    std::ofstream file(path, std::ios::binary);
    if (!file) {
        return false;
    }
    if (crlf) {
        for (const char character : text) {
            if (character == '\n') {
                file << '\r';
            }
            file << character;
        }
    } else {
        file << text;
    }
    return static_cast<bool>(file);
}

bool copyFile(const fs::path& source, const fs::path& destination, std::string& error) {
    std::error_code copyError;
    fs::copy_file(source, destination, fs::copy_options::overwrite_existing, copyError);
    if (copyError) {
        error = "failed to copy " + source.string() + ": " + copyError.message();
        return false;
    }
    return true;
}

bool copyDirectory(const fs::path& source, const fs::path& destination, std::string& error) {
    std::error_code fsError;
    fs::create_directories(destination, fsError);
    if (fsError) {
        error = "failed to create " + destination.string() + ": " + fsError.message();
        return false;
    }
    fs::recursive_directory_iterator iterator(source, fs::directory_options::skip_permission_denied,
                                              fsError);
    const fs::recursive_directory_iterator end;
    if (fsError) {
        error = "failed to read " + source.string() + ": " + fsError.message();
        return false;
    }
    for (; iterator != end; iterator.increment(fsError)) {
        if (fsError) {
            error = "failed to enumerate " + source.string() + ": " + fsError.message();
            return false;
        }
        const fs::path relative = iterator->path().lexically_relative(source);
        const fs::path target = destination / relative;
        const fs::file_status status = iterator->symlink_status(fsError);
        if (fsError) {
            error = "failed to inspect " + iterator->path().string() + ": " + fsError.message();
            return false;
        }
        if (fs::is_directory(status)) {
            fs::create_directories(target, fsError);
        } else if (fs::is_regular_file(status)) {
            fs::copy_file(iterator->path(), target, fs::copy_options::overwrite_existing, fsError);
        } else if (fs::is_symlink(status)) {
            fs::copy_symlink(iterator->path(), target, fsError);
        }
        if (fsError) {
            error = "failed to copy " + iterator->path().string() + ": " + fsError.message();
            return false;
        }
    }
    return true;
}

bool copyRuntime(const Options& options, const fs::path& runtimeDirectory,
                 const fs::path& destination, std::string& error) {
    if (!copyFile(options.game, destination / options.game.filename(), error)) {
        return false;
    }
    std::error_code fsError;
    for (fs::directory_iterator iterator(runtimeDirectory, fsError), end; iterator != end;
         iterator.increment(fsError)) {
        if (fsError) {
            error = "failed to enumerate " + runtimeDirectory.string() + ": " + fsError.message();
            return false;
        }
        std::string extension = iterator->path().extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(), [](const char value) {
            return static_cast<char>(std::tolower(static_cast<unsigned char>(value)));
        });
        if (extension != ".dll" || !iterator->is_regular_file()) {
            continue;
        }
        if (!copyFile(iterator->path(), destination / iterator->path().filename(), error)) {
            return false;
        }
    }
    return true;
}

bool copyScripts(const Options& options, const fs::path& destination, std::string& error) {
    if (options.scriptAssembly.empty()) {
        return true;
    }
    std::error_code fsError;
    fs::create_directories(destination, fsError);
    if (fsError) {
        error = "failed to create " + destination.string() + ": " + fsError.message();
        return false;
    }
    for (const fs::path& source :
         {options.scriptAssembly, options.scriptRuntimeConfig, options.scriptBootstrap}) {
        if (!copyFile(source, destination / source.filename(), error)) {
            return false;
        }
        fs::path dependencies = source;
        dependencies.replace_extension(".deps.json");
        if (fs::is_regular_file(dependencies)) {
            if (!copyFile(dependencies, destination / dependencies.filename(), error)) {
                return false;
            }
        }
    }
    return true;
}

bool writeManifest(const Options& options, const fs::path& destination, std::string& error) {
    std::ostringstream json;
    json << "{\n";
    json << "  \"schema\": 1,\n";
    json << "  \"package\": " << jsonString(options.package) << ",\n";
    json << "  \"version\": " << jsonString(options.version) << ",\n";
    json << "  \"runtime\": " << jsonString(options.game.filename().string()) << ",\n";
    json << "  \"assets\": \"assets\",\n";
    json << "  \"launch\": \"run.bat\"";
    if (!options.worldPackagePath.empty()) {
        json << ",\n  \"world\": " << jsonString(options.worldPackagePath);
    }
    if (!options.scriptAssembly.empty()) {
        json << ",\n  \"scripts\": {\n";
        json << "    \"assembly\": "
             << jsonString("scripts/" + options.scriptAssembly.filename().string()) << ",\n";
        json << "    \"runtimeConfig\": "
             << jsonString("scripts/" + options.scriptRuntimeConfig.filename().string()) << ",\n";
        json << "    \"bootstrap\": "
             << jsonString("scripts/" + options.scriptBootstrap.filename().string()) << ",\n";
        json << "    \"class\": " << jsonString(options.scriptClass) << "\n";
        json << "  }";
    }
    json << "\n}\n";
    if (!writeText(destination / "package.json", json.str(), false)) {
        error = "failed to write package.json";
        return false;
    }
    return true;
}

bool writeLauncher(const Options& options, const fs::path& destination, std::string& error) {
    std::ostringstream script;
    script << "@echo off\n";
    script << "setlocal\n";
    script << '"' << "%~dp0" << batchEscape(options.game.filename().string()) << '"';
    if (fs::is_regular_file(destination / "assets" / "manifest.bytes")) {
        script << " \"--assets-root=%~dp0assets\"";
        script << " \"--package=" << batchEscape(options.package) << '"';
    }
    if (!options.scriptAssembly.empty()) {
        script << " \"--script-assembly=%~dp0scripts\\"
               << batchEscape(options.scriptAssembly.filename().string()) << '"';
        script << " \"--script-runtime-config=%~dp0scripts\\"
               << batchEscape(options.scriptRuntimeConfig.filename().string()) << '"';
        script << " \"--script-bootstrap=%~dp0scripts\\"
               << batchEscape(options.scriptBootstrap.filename().string()) << '"';
        if (!options.scriptClass.empty()) {
            script << " \"--script-class=" << batchEscape(options.scriptClass) << '"';
        }
    }
    if (!options.worldPackagePath.empty()) {
        script << " \"--world-file=%~dp0"
               << batchEscape(fs::path(options.worldPackagePath).make_preferred().string()) << '"';
    }
    script << " %*\n";
    script << "exit /b %ERRORLEVEL%\n";
    if (!writeText(destination / "run.bat", script.str(), true)) {
        error = "failed to write run.bat";
        return false;
    }
    return true;
}

bool stageWorld(const Options& options, const fs::path& assets, const fs::path& stage,
                Options& resolved, std::string& error) {
    if (options.world.empty()) {
        return true;
    }
#if defined(HBN_PACKAGER_HAS_STREAMING)
    hbn::streaming::WorldPackageInfo worldInfo;
    if (!hbn::streaming::validateWorldPackage(options.world, &worldInfo, &error)) {
        return false;
    }

    const fs::path worldRoot = absolutePath(worldInfo.root);
    const fs::path manifest = absolutePath(worldInfo.manifest);
    const bool worldIsAssets = lowerText(worldRoot.wstring()) == lowerText(assets.wstring());
    if (!worldIsAssets && pathWithin(assets, worldRoot)) {
        error = "world input must not contain the asset directory";
        return false;
    }

    fs::path manifestRelative;
    if (pathWithin(worldRoot, assets)) {
        manifestRelative = manifest.lexically_relative(assets);
        resolved.worldPackagePath = "assets/" + manifestRelative.generic_string();
    } else {
        if (!copyDirectory(worldRoot, stage / "assets" / "world", error)) {
            return false;
        }
        manifestRelative = manifest.lexically_relative(worldRoot);
        resolved.worldPackagePath = "assets/world/" + manifestRelative.generic_string();
    }
    resolved.world = worldRoot;
    return true;
#else
    (void)assets;
    (void)stage;
    (void)resolved;
    error = "--world requires HBN_ENABLE_STREAMING";
    return false;
#endif
}

bool validate(const Options& options, const fs::path& runtimeDirectory, const fs::path& output,
              std::string& error) {
    if (options.game.empty() || options.assets.empty() || options.output.empty() ||
        options.package.empty()) {
        error = "--game, --assets, --output, and --package are required";
        return false;
    }
    if (!validPackageName(options.package)) {
        error = "--package may only contain letters, digits, '.', '-', and '_'";
        return false;
    }
    if (!validScriptClass(options.scriptClass)) {
        error = "--script-class contains unsupported characters";
        return false;
    }
    std::error_code fsError;
    if (!fs::is_regular_file(options.game, fsError)) {
        error = "game executable does not exist: " + options.game.string();
        return false;
    }
    if (!fs::is_directory(runtimeDirectory, fsError)) {
        error = "runtime directory does not exist: " + runtimeDirectory.string();
        return false;
    }
    if (!fs::is_directory(options.assets, fsError)) {
        error = "asset directory does not exist: " + options.assets.string();
        return false;
    }
    if (!validateAiAssets(options.assets, error)) {
        return false;
    }
    const int scriptInputs = static_cast<int>(!options.scriptAssembly.empty()) +
                             static_cast<int>(!options.scriptRuntimeConfig.empty()) +
                             static_cast<int>(!options.scriptBootstrap.empty());
    if (scriptInputs != 0 && scriptInputs != 3) {
        error = "--script-assembly, --script-runtime-config, and --script-bootstrap are required "
                "together";
        return false;
    }
    if (!options.scriptClass.empty() && scriptInputs == 0) {
        error = "--script-class requires the three script assembly inputs";
        return false;
    }
    for (const fs::path& script :
         {options.scriptAssembly, options.scriptRuntimeConfig, options.scriptBootstrap}) {
        if (!script.empty() && !fs::is_regular_file(script, fsError)) {
            error = "script input does not exist: " + script.string();
            return false;
        }
    }
    if (!options.world.empty()) {
#if !defined(HBN_PACKAGER_HAS_STREAMING)
        error = "--world requires HBN_ENABLE_STREAMING";
        return false;
#else
        if (!fs::exists(options.world, fsError)) {
            error = "world input does not exist: " + options.world.string();
            return false;
        }
#endif
    }
    const fs::path current = absolutePath(fs::current_path());
    if (output == output.root_path() ||
        lowerText(output.wstring()) == lowerText(current.wstring())) {
        error = "refusing to package into the filesystem root or current directory";
        return false;
    }
    if (pathWithin(output, options.assets) || pathWithin(options.assets, output)) {
        error = "output and asset directory must not contain each other";
        return false;
    }
    if (pathWithin(runtimeDirectory, output) || pathWithin(options.game, output)) {
        error = "output must not contain the runtime directory";
        return false;
    }
    for (const fs::path& script :
         {options.scriptAssembly, options.scriptRuntimeConfig, options.scriptBootstrap}) {
        if (!script.empty() && pathWithin(script, output)) {
            error = "output must not contain script inputs";
            return false;
        }
    }
    if (!options.world.empty() && pathWithin(options.world, output)) {
        error = "output must not contain the world input";
        return false;
    }
    if (fs::exists(output, fsError)) {
        if (!fs::is_directory(output, fsError)) {
            error = "output exists and is not a directory: " + output.string();
            return false;
        }
        if (!fs::is_empty(output, fsError) && !options.force) {
            error = "output directory is not empty; use --force to replace it";
            return false;
        }
    }
    if (fsError) {
        error = "failed to inspect output: " + fsError.message();
        return false;
    }
    return true;
}

bool pack(const Options& options, std::string& error) {
    const fs::path output = absolutePath(options.output);
    const fs::path assets = absolutePath(options.assets);
    const fs::path game = absolutePath(options.game);
    const fs::path runtimeDirectory = options.runtimeDirectory.empty()
                                          ? game.parent_path()
                                          : absolutePath(options.runtimeDirectory);
    Options resolved = options;
    resolved.game = game;
    resolved.assets = assets;
    resolved.output = output;
    resolved.runtimeDirectory = runtimeDirectory;
    if (!options.scriptAssembly.empty()) {
        resolved.scriptAssembly = absolutePath(options.scriptAssembly);
        resolved.scriptRuntimeConfig = absolutePath(options.scriptRuntimeConfig);
        resolved.scriptBootstrap = absolutePath(options.scriptBootstrap);
    }
    if (!validate(resolved, runtimeDirectory, output, error)) {
        return false;
    }

    const fs::path stage = output.parent_path() / (output.filename().string() + ".packaging");
    std::error_code fsError;
    fs::create_directories(output.parent_path(), fsError);
    if (fsError) {
        error = "failed to create output parent: " + fsError.message();
        return false;
    }
    fs::remove_all(stage, fsError);
    if (fsError) {
        error = "failed to clear staging directory: " + fsError.message();
        return false;
    }
    fs::create_directories(stage, fsError);
    if (fsError || !copyRuntime(resolved, runtimeDirectory, stage, error) ||
        !copyDirectory(assets, stage / "assets", error) ||
        !copyScripts(resolved, stage / "scripts", error) ||
        !stageWorld(resolved, assets, stage, resolved, error) ||
        !writeManifest(resolved, stage, error) || !writeLauncher(resolved, stage, error)) {
        fs::remove_all(stage, fsError);
        if (error.empty()) {
            error = "failed to stage package: " + fsError.message();
        }
        return false;
    }
    if (fs::exists(output, fsError)) {
        fs::remove_all(output, fsError);
        if (fsError) {
            fs::remove_all(stage, fsError);
            error = "failed to replace output: " + fsError.message();
            return false;
        }
    }
    fs::rename(stage, output, fsError);
    if (fsError) {
        fs::remove_all(stage, fsError);
        error = "failed to finalize output: " + fsError.message();
        return false;
    }
    std::printf("packaged %s -> %s\n", resolved.package.c_str(), output.string().c_str());
    return true;
}

} // namespace

int main(int argc, char** argv) {
    Options options;
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument(argv[index]);
        if (argument == "--help" || argument == "-h") {
            printUsage();
            return 0;
        }
        if (argument == "--force") {
            options.force = true;
        } else if (argument.starts_with("--game=")) {
            options.game = std::string(argument.substr(7));
        } else if (argument.starts_with("--runtime-dir=")) {
            options.runtimeDirectory = std::string(argument.substr(14));
        } else if (argument.starts_with("--assets=")) {
            options.assets = std::string(argument.substr(9));
        } else if (argument.starts_with("--output=")) {
            options.output = std::string(argument.substr(9));
        } else if (argument.starts_with("--package=")) {
            options.package = std::string(argument.substr(10));
        } else if (argument.starts_with("--package-version=")) {
            options.version = std::string(argument.substr(18));
        } else if (argument.starts_with("--script-assembly=")) {
            options.scriptAssembly = std::string(argument.substr(18));
        } else if (argument.starts_with("--script-runtime-config=")) {
            options.scriptRuntimeConfig = std::string(argument.substr(24));
        } else if (argument.starts_with("--script-bootstrap=")) {
            options.scriptBootstrap = std::string(argument.substr(19));
        } else if (argument.starts_with("--script-class=")) {
            options.scriptClass = std::string(argument.substr(15));
        } else if (argument.starts_with("--world=")) {
            options.world = std::string(argument.substr(8));
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[index]);
            return 2;
        }
    }
    std::string error;
    if (!pack(options, error)) {
        std::fprintf(stderr, "hbn_packager: %s\n", error.c_str());
        return 1;
    }
    return 0;
}
