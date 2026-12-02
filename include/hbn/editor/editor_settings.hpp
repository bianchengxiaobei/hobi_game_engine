#pragma once

#include <string>
#include <string_view>

namespace hbn::editor {

struct EditorSettings {
    std::string language;
};

/// Reads `editor-settings.ini`. A missing file is not an error; `found` is false.
bool loadEditorSettings(std::string_view path, EditorSettings& settings, bool* found = nullptr,
                        std::string* error = nullptr);

/// Replaces `editor-settings.ini` with the current editor settings.
bool saveEditorSettings(std::string_view path, const EditorSettings& settings,
                        std::string* error = nullptr);

/// Resolves the startup language: CLI, then persisted settings, then the system locale.
struct EditorLanguageResolution {
    std::string language;
    bool persist = false;
};
[[nodiscard]] EditorLanguageResolution resolveEditorLanguage(std::string_view requested,
                                                             const EditorSettings& settings,
                                                             bool settingsFound,
                                                             std::string_view systemLanguage);

} // namespace hbn::editor