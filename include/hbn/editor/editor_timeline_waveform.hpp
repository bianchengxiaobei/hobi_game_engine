#pragma once

#include <hbn/editor/editor_timeline_document.hpp>

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::platform {
class IFileSystem;
}

namespace hbn::editor {

struct TimelineWaveformPeak {
    float minimum = 0.0F;
    float maximum = 0.0F;
};

// Read-only audio waveform cache used by the Timeline audio lane:
//   { "version": 1, "duration": 1.0, "peaks": [[min, max], ...] }
// Peaks are normalized samples in [-1, 1]; the sidecar is capped at 4 MiB and
// 65536 peaks. Loads are transactional, so a failed load keeps the previous
// cache. Editor main-thread only.
class TimelineWaveformDocument {
  public:
    TimelineWaveformDocument();
    ~TimelineWaveformDocument();

    TimelineWaveformDocument(const TimelineWaveformDocument&) = delete;
    TimelineWaveformDocument& operator=(const TimelineWaveformDocument&) = delete;
    TimelineWaveformDocument(TimelineWaveformDocument&&) noexcept;
    TimelineWaveformDocument& operator=(TimelineWaveformDocument&&) noexcept;

    bool loadFromText(std::string_view text, std::string* error = nullptr);
    bool loadFromFile(std::string_view path, platform::IFileSystem& files,
                      std::string* error = nullptr);

    [[nodiscard]] bool isOpen() const noexcept;
    [[nodiscard]] const std::string& path() const noexcept;
    [[nodiscard]] double duration() const noexcept;
    [[nodiscard]] const std::vector<TimelineWaveformPeak>& peaks() const noexcept;

    bool validate(TimelineValidationReport& report) const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::editor
