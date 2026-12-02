#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::video {

struct VideoSubtitleCue {
    double startSeconds = 0.0;
    double endSeconds = 0.0;
    std::string text;
};

class VideoSubtitleTrack {
  public:
    bool parse(std::string_view data, std::string* error = nullptr);
    bool loadFile(std::string_view path, std::string* error = nullptr);
    void clear() noexcept;

    bool empty() const noexcept;
    std::size_t cueCount() const noexcept;
    const std::vector<VideoSubtitleCue>& cues() const noexcept;

    std::string activeText(double seconds) const;

  private:
    std::vector<VideoSubtitleCue> cues_;
};

} // namespace hbn::video
