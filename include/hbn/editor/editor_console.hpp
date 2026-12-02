#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::editor {

enum class EditorLogSeverity : std::uint8_t { Info, Warning, Error };
enum class EditorLogLevel : std::uint8_t { Info, Warning, Error };

struct EditorLogEntry {
    EditorLogSeverity severity = EditorLogSeverity::Info;
    std::string text;
};

class EditorConsole {
  public:
    explicit EditorConsole(std::size_t capacity = 1000);

    void append(EditorLogSeverity severity, std::string_view text);
    void appendOutput(std::string_view output);
    void clear();
    void setFilter(EditorLogLevel level);

    [[nodiscard]] EditorLogLevel filter() const noexcept;
    [[nodiscard]] std::vector<EditorLogEntry> entries() const;
    [[nodiscard]] std::size_t size() const noexcept;
    [[nodiscard]] std::size_t capacity() const noexcept;

  private:
    std::size_t capacity_ = 1000;
    EditorLogLevel filter_ = EditorLogLevel::Info;
    std::vector<EditorLogEntry> entries_;
};

} // namespace hbn::editor
