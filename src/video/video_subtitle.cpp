#include <hbn/video/subtitle.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hbn::video {
namespace {

constexpr std::string_view kUtf8Bom = "\xEF\xBB\xBF";

bool isSpace(const char value) noexcept {
    return value == ' ' || value == '\t' || value == '\r' || value == '\n' || value == '\v' ||
           value == '\f';
}

std::string_view trim(std::string_view value) noexcept {
    while (!value.empty() && isSpace(value.front())) {
        value.remove_prefix(1);
    }
    while (!value.empty() && isSpace(value.back())) {
        value.remove_suffix(1);
    }
    return value;
}

bool startsWith(std::string_view value, std::string_view prefix) noexcept {
    return value.size() >= prefix.size() && value.substr(0, prefix.size()) == prefix;
}

bool parseUnsigned(std::string_view value, std::uint32_t& result) noexcept {
    if (value.empty()) {
        return false;
    }
    std::uint32_t parsed = 0;
    for (const char character : value) {
        if (character < '0' || character > '9') {
            return false;
        }
        parsed = parsed * 10u + static_cast<std::uint32_t>(character - '0');
    }
    result = parsed;
    return true;
}

bool parseTimestamp(std::string_view value, double& seconds) noexcept {
    value = trim(value);
    if (value.empty()) {
        return false;
    }

    std::uint32_t hours = 0;
    std::uint32_t minutes = 0;
    std::string_view secondsPart;
    const std::size_t secondColon = value.rfind(':');
    if (secondColon == std::string_view::npos) {
        return false;
    }
    secondsPart = value.substr(secondColon + 1);
    const std::string_view beforeSeconds = value.substr(0, secondColon);
    const std::size_t firstColon = beforeSeconds.find(':');
    if (firstColon == std::string_view::npos) {
        if (!parseUnsigned(beforeSeconds, minutes)) {
            return false;
        }
    } else {
        if (!parseUnsigned(beforeSeconds.substr(0, firstColon), hours) ||
            !parseUnsigned(beforeSeconds.substr(firstColon + 1), minutes)) {
            return false;
        }
        if (beforeSeconds.find(':', firstColon + 1) != std::string_view::npos) {
            return false;
        }
        if (minutes >= 60u) {
            return false;
        }
    }
    if (minutes > 999u) {
        return false;
    }

    const std::size_t decimal = secondsPart.find_first_of(".,");
    std::string_view wholeSeconds = secondsPart;
    std::uint32_t milliseconds = 0;
    if (decimal != std::string_view::npos) {
        wholeSeconds = secondsPart.substr(0, decimal);
        const std::string_view fraction = secondsPart.substr(decimal + 1);
        if (fraction.empty() || fraction.size() > 3) {
            return false;
        }
        std::uint32_t parsedMilliseconds = 0;
        if (!parseUnsigned(fraction, parsedMilliseconds)) {
            return false;
        }
        milliseconds = parsedMilliseconds;
        for (std::size_t index = fraction.size(); index < 3; ++index) {
            milliseconds *= 10u;
        }
    }

    std::uint32_t whole = 0;
    if (!parseUnsigned(wholeSeconds, whole) || whole >= 60u) {
        return false;
    }

    seconds = static_cast<double>(hours) * 3600.0 + static_cast<double>(minutes) * 60.0 +
              static_cast<double>(whole) + static_cast<double>(milliseconds) / 1000.0;
    return true;
}

std::string normalizeNewlines(std::string_view data) {
    if (startsWith(data, kUtf8Bom)) {
        data.remove_prefix(kUtf8Bom.size());
    }
    std::string normalized;
    normalized.reserve(data.size());
    for (std::size_t index = 0; index < data.size(); ++index) {
        const char character = data[index];
        if (character == '\r') {
            normalized.push_back('\n');
            if (index + 1 < data.size() && data[index + 1] == '\n') {
                ++index;
            }
        } else {
            normalized.push_back(character);
        }
    }
    return normalized;
}

std::string plainCueText(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    bool inTag = false;
    for (const char character : value) {
        if (character == '<') {
            inTag = true;
            continue;
        }
        if (character == '>') {
            inTag = false;
            continue;
        }
        if (!inTag) {
            result.push_back(character);
        }
    }

    std::string decoded;
    decoded.reserve(result.size());
    for (std::size_t index = 0; index < result.size();) {
        if (result.compare(index, 5, "&amp;") == 0) {
            decoded.push_back('&');
            index += 5;
        } else if (result.compare(index, 4, "&lt;") == 0) {
            decoded.push_back('<');
            index += 4;
        } else if (result.compare(index, 4, "&gt;") == 0) {
            decoded.push_back('>');
            index += 4;
        } else if (result.compare(index, 6, "&nbsp;") == 0) {
            decoded.push_back(' ');
            index += 6;
        } else {
            decoded.push_back(result[index]);
            ++index;
        }
    }
    return decoded;
}

bool parseTiming(std::string_view line, VideoSubtitleCue& cue, std::string& error) {
    const std::size_t arrow = line.find("-->");
    if (arrow == std::string_view::npos) {
        error = "subtitle cue is missing a timing line";
        return false;
    }

    const std::string_view startText = trim(line.substr(0, arrow));
    const std::string_view endWithSettings = trim(line.substr(arrow + 3));
    if (startText.empty() || endWithSettings.empty()) {
        error = "subtitle cue timing is empty";
        return false;
    }

    std::size_t settingsStart = 0;
    while (settingsStart < endWithSettings.size() && !isSpace(endWithSettings[settingsStart])) {
        ++settingsStart;
    }
    const std::string_view endText = endWithSettings.substr(0, settingsStart);

    double start = 0.0;
    double end = 0.0;
    if (!parseTimestamp(startText, start) || !parseTimestamp(endText, end)) {
        error = "subtitle timing must use HH:MM:SS.mmm or MM:SS.mmm";
        return false;
    }
    if (end <= start) {
        error = "subtitle cue end must be after its start";
        return false;
    }

    cue.startSeconds = start;
    cue.endSeconds = end;
    return true;
}

bool ignoredBlock(std::string_view firstLine) noexcept {
    return startsWith(firstLine, "NOTE") || startsWith(firstLine, "STYLE") ||
           startsWith(firstLine, "REGION") || startsWith(firstLine, "X-TIMESTAMP-MAP");
}

} // namespace

bool VideoSubtitleTrack::parse(std::string_view data, std::string* error) {
    cues_.clear();
    if (error != nullptr) {
        error->clear();
    }

    const std::string normalized = normalizeNewlines(data);
    std::vector<std::string_view> lines;
    std::size_t lineStart = 0;
    while (lineStart <= normalized.size()) {
        const std::size_t newline = normalized.find('\n', lineStart);
        if (newline == std::string::npos) {
            lines.push_back(std::string_view(normalized).substr(lineStart));
            break;
        }
        lines.push_back(std::string_view(normalized).substr(lineStart, newline - lineStart));
        lineStart = newline + 1;
    }

    std::size_t index = 0;
    while (index < lines.size() && trim(lines[index]).empty()) {
        ++index;
    }
    bool hasWebVttHeader = false;
    if (index < lines.size() && startsWith(trim(lines[index]), "WEBVTT")) {
        hasWebVttHeader = true;
        ++index;
    }

    std::vector<VideoSubtitleCue> parsed;
    while (index < lines.size()) {
        while (index < lines.size() && trim(lines[index]).empty()) {
            ++index;
        }
        if (index >= lines.size()) {
            break;
        }

        const std::size_t blockStart = index;
        while (index < lines.size() && !trim(lines[index]).empty()) {
            ++index;
        }
        const std::size_t blockEnd = index;

        std::size_t timingIndex = blockEnd;
        for (std::size_t line = blockStart; line < blockEnd; ++line) {
            if (trim(lines[line]).find("-->") != std::string_view::npos) {
                timingIndex = line;
                break;
            }
        }
        if (timingIndex == blockEnd) {
            if (ignoredBlock(trim(lines[blockStart]))) {
                continue;
            }
            if (error != nullptr) {
                *error = "subtitle cue is missing a timing line";
            }
            return false;
        }
        if (timingIndex > blockStart + 1) {
            if (error != nullptr) {
                *error = "subtitle cue has extra lines before its timing";
            }
            return false;
        }

        VideoSubtitleCue cue;
        std::string timingError;
        if (!parseTiming(trim(lines[timingIndex]), cue, timingError)) {
            if (error != nullptr) {
                *error = std::move(timingError);
            }
            return false;
        }

        std::string text;
        for (std::size_t line = timingIndex + 1; line < blockEnd; ++line) {
            const std::string lineText = plainCueText(trim(lines[line]));
            if (lineText.empty()) {
                continue;
            }
            if (!text.empty()) {
                text.push_back('\n');
            }
            text += lineText;
        }
        cue.text = std::move(text);
        parsed.push_back(std::move(cue));
    }

    if (parsed.empty() && !hasWebVttHeader) {
        if (error != nullptr) {
            *error = "subtitle file is empty or has no WebVTT header";
        }
        return false;
    }

    std::stable_sort(parsed.begin(), parsed.end(),
                     [](const VideoSubtitleCue& left, const VideoSubtitleCue& right) {
                         if (left.startSeconds != right.startSeconds) {
                             return left.startSeconds < right.startSeconds;
                         }
                         return left.endSeconds < right.endSeconds;
                     });
    cues_ = std::move(parsed);
    return true;
}

bool VideoSubtitleTrack::loadFile(std::string_view path, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (path.empty()) {
        if (error != nullptr) {
            *error = "subtitle path is empty";
        }
        return false;
    }

    std::ifstream file(std::string(path), std::ios::binary);
    if (!file) {
        if (error != nullptr) {
            *error = "cannot open subtitle file: " + std::string(path);
        }
        return false;
    }
    const std::string data((std::istreambuf_iterator<char>(file)),
                           std::istreambuf_iterator<char>());
    return parse(data, error);
}

void VideoSubtitleTrack::clear() noexcept { cues_.clear(); }

bool VideoSubtitleTrack::empty() const noexcept { return cues_.empty(); }

std::size_t VideoSubtitleTrack::cueCount() const noexcept { return cues_.size(); }

const std::vector<VideoSubtitleCue>& VideoSubtitleTrack::cues() const noexcept { return cues_; }

std::string VideoSubtitleTrack::activeText(const double seconds) const {
    if (!std::isfinite(seconds)) {
        return {};
    }
    std::string result;
    for (const VideoSubtitleCue& cue : cues_) {
        if (seconds < cue.startSeconds || seconds >= cue.endSeconds) {
            continue;
        }
        if (!result.empty()) {
            result.push_back('\n');
        }
        result += cue.text;
    }
    return result;
}

} // namespace hbn::video
