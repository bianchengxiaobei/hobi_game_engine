#pragma once

#include <string>
#include <string_view>

namespace hbn::editor {

inline constexpr std::string_view kEditorEnglishLanguage = "en";
inline constexpr std::string_view kEditorChineseLanguage = "zh-Hans";

/// Resolves the built-in editor translation file for a locale.
[[nodiscard]] std::string defaultEditorTranslationPath(std::string_view locale);

/// Loads the editor UI translation table and switches `tr()` to that locale.
/// `en` and `en-*` disable translation. On failure the editor falls back to English.
/// Main-thread only; call before drawing UI.
bool setEditorLanguage(std::string_view locale, std::string_view translationPath = {},
                       std::string* error = nullptr);

/// Returns the active editor language. Empty until setEditorLanguage succeeds.
[[nodiscard]] std::string_view editorLanguage() noexcept;

/// Translates an English source string. Ignored keys return `text` unchanged.
/// The returned pointer stays valid until the next setEditorLanguage call.
/// When no entry exists the returned pointer aliases `text`.
[[nodiscard]] const char* tr(const char* text);

/// Returns `translated label###id` so ImGui widgets keep a stable ID across locales.
[[nodiscard]] std::string trId(std::string_view label, std::string_view id);

/// Used by coverage tests to verify that a source string is present in the active table.
[[nodiscard]] bool hasEditorTranslation(std::string_view key);

} // namespace hbn::editor