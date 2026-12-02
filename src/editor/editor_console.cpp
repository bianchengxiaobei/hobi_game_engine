#include <hbn/editor/editor_console.hpp>

#include <algorithm>
#include <cctype>

namespace hbn::editor {

EditorConsole::EditorConsole(std::size_t capacity) : capacity_(capacity) {}

void EditorConsole::append(const EditorLogSeverity severity, const std::string_view text) {
    if (capacity_ == 0) {
        return;
    }
    if (entries_.size() >= capacity_) {
        entries_.erase(entries_.begin());
    }
    entries_.push_back(EditorLogEntry{severity, std::string(text)});
}

void EditorConsole::appendOutput(const std::string_view output) {
    std::size_t begin = 0;
    while (begin < output.size()) {
        const std::size_t end = output.find('\n', begin);
        const std::size_t length =
            end == std::string_view::npos ? output.size() - begin : end - begin;
        std::string_view line = output.substr(begin, length);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        if (!line.empty()) {
            std::string normalized(line);
            std::transform(normalized.begin(), normalized.end(), normalized.begin(),
                           [](const unsigned char character) {
                               return static_cast<char>(std::tolower(character));
                           });
            EditorLogSeverity severity = EditorLogSeverity::Info;
            if (normalized.find("error") != std::string::npos) {
                severity = EditorLogSeverity::Error;
            } else if (normalized.find("warning") != std::string::npos) {
                severity = EditorLogSeverity::Warning;
            }
            append(severity, line);
        }
        if (end == std::string_view::npos) {
            break;
        }
        begin = end + 1;
    }
}

void EditorConsole::clear() { entries_.clear(); }

void EditorConsole::setFilter(const EditorLogLevel level) { filter_ = level; }

EditorLogLevel EditorConsole::filter() const noexcept { return filter_; }

std::vector<EditorLogEntry> EditorConsole::entries() const {
    std::vector<EditorLogEntry> result;
    result.reserve(entries_.size());
    for (const EditorLogEntry& entry : entries_) {
        if (static_cast<std::uint8_t>(entry.severity) >= static_cast<std::uint8_t>(filter_)) {
            result.push_back(entry);
        }
    }
    return result;
}

std::size_t EditorConsole::size() const noexcept { return entries_.size(); }

std::size_t EditorConsole::capacity() const noexcept { return capacity_; }

} // namespace hbn::editor
