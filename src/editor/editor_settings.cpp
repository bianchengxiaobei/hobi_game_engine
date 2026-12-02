#include <hbn/editor/editor_settings.hpp>

#include <cctype>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>

namespace hbn::editor {
namespace {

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

std::string unquote(std::string value) {
    if (value.size() >= 2) {
        const char first = value.front();
        const char last = value.back();
        if ((first == '"' && last == '"') || (first == '\'' && last == '\'')) {
            value = value.substr(1, value.size() - 2);
        }
    }
    return value;
}

void setError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

} // namespace

bool loadEditorSettings(std::string_view path, EditorSettings& settings, bool* found,
                        std::string* error) {
    settings = {};
    if (found != nullptr) {
        *found = false;
    }
    if (error != nullptr) {
        error->clear();
    }
    if (path.empty()) {
        setError(error, "editor settings path is empty");
        return false;
    }

    const std::filesystem::path filePath(path);
    std::error_code fileError;
    const bool exists = std::filesystem::exists(filePath, fileError);
    if (fileError) {
        setError(error, "could not inspect editor settings: " + filePath.string());
        return false;
    }
    if (!exists) {
        return true;
    }

    std::ifstream input(filePath, std::ios::binary);
    if (!input) {
        setError(error, "could not read editor settings: " + filePath.string());
        return false;
    }
    if (found != nullptr) {
        *found = true;
    }

    std::string line;
    while (std::getline(input, line)) {
        if (line.starts_with("\xEF\xBB\xBF")) {
            line.erase(0, 3);
        }
        const std::string trimmed = trim(line);
        if (trimmed.empty() || trimmed.front() == '#' || trimmed.front() == ';') {
            continue;
        }
        const std::size_t separator = trimmed.find('=');
        if (separator == std::string::npos) {
            continue;
        }
        const std::string key = trim(std::string_view(trimmed).substr(0, separator));
        const std::string value = unquote(trim(std::string_view(trimmed).substr(separator + 1)));
        if (key == "editor-language") {
            settings.language = value;
        }
    }
    if (!input.eof() && input.fail()) {
        setError(error, "could not finish reading editor settings: " + filePath.string());
        return false;
    }
    return true;
}

bool saveEditorSettings(std::string_view path, const EditorSettings& settings, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (path.empty()) {
        setError(error, "editor settings path is empty");
        return false;
    }

    const std::filesystem::path filePath(path);
    if (filePath.has_parent_path()) {
        std::error_code directoryError;
        std::filesystem::create_directories(filePath.parent_path(), directoryError);
        if (directoryError) {
            setError(error, "could not create editor settings directory: " +
                                filePath.parent_path().string());
            return false;
        }
    }

    std::ofstream output(filePath, std::ios::binary | std::ios::trunc);
    if (!output) {
        setError(error, "could not write editor settings: " + filePath.string());
        return false;
    }
    output << "# hobi_new editor settings\n";
    if (!settings.language.empty()) {
        output << "editor-language=" << settings.language << '\n';
    }
    output.flush();
    if (!output) {
        setError(error, "could not finish writing editor settings: " + filePath.string());
        return false;
    }
    return true;
}

EditorLanguageResolution resolveEditorLanguage(std::string_view requested,
                                               const EditorSettings& settings, bool settingsFound,
                                               std::string_view systemLanguage) {
    if (!requested.empty()) {
        return {std::string(requested), false};
    }
    if (settingsFound && !settings.language.empty()) {
        return {settings.language, false};
    }
    return {systemLanguage.empty() ? std::string("en") : std::string(systemLanguage), true};
}

} // namespace hbn::editor