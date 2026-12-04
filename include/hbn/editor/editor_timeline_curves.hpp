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

struct TimelineCurveChannelInfo {
    int index = 0;
    std::string path;
    std::string pathName;
    std::string attribute;
    std::string attributeName;
    std::size_t keys = 0;
};

// Batch import used by recording. Channels with the same path/attribute replace
// their keys; new channels append. The whole batch is one undo step.
struct TimelineCurveImportChannel {
    std::string path;
    std::string attribute;
    std::string pathName;
    std::string attributeName;
    std::vector<TimelineCurveKey> keys;
};

// Owns one editor `.curves.json` sidecar. The sidecar format is the runtime
// TimelineCpp track-curve cache:
//   { "version": 1, "duration": 1.0, "curves": [
//       { "path": "LocalTransform", "attribute": "position.x",
//         "keys": [[t, v]] or [[t, v, inTangent, outTangent]] } ] }
// pathName/attributeName are editor-only display hints and are preserved.
// Key times are seconds, finite and sorted ascending. Loads are transactional;
// saves are atomic. Editor main-thread only.
class TimelineCurveDocument {
  public:
    explicit TimelineCurveDocument(std::size_t undoLimit = 64);
    ~TimelineCurveDocument();

    TimelineCurveDocument(const TimelineCurveDocument&) = delete;
    TimelineCurveDocument& operator=(const TimelineCurveDocument&) = delete;
    TimelineCurveDocument(TimelineCurveDocument&&) noexcept;
    TimelineCurveDocument& operator=(TimelineCurveDocument&&) noexcept;

    bool createNew(std::string name = {}, std::string* error = nullptr);
    bool loadFromText(std::string_view text, std::string* error = nullptr);
    bool loadFromFile(std::string_view path, platform::IFileSystem& files,
                      std::string* error = nullptr);

    [[nodiscard]] std::string toText(bool pretty = true) const;
    bool saveToFile(std::string_view path, platform::IFileSystem& files, bool pretty = true,
                    std::string* error = nullptr) const;

    [[nodiscard]] bool isOpen() const noexcept;
    [[nodiscard]] bool isDirty() const noexcept;
    [[nodiscard]] const std::string& path() const noexcept;
    [[nodiscard]] double duration() const noexcept;
    bool setDuration(double duration, std::string* error = nullptr);
    [[nodiscard]] const std::vector<TimelineCurveChannelInfo>& channels() const noexcept;
    bool channelKeys(int index, std::vector<TimelineCurveKey>& keys) const;

    [[nodiscard]] bool canUndo() const noexcept;
    [[nodiscard]] bool canRedo() const noexcept;
    bool undo();
    bool redo();

    int addChannel(std::string path, std::string attribute, std::string pathName = {},
                   std::string attributeName = {}, std::string* error = nullptr);
    bool removeChannel(int index, std::string* error = nullptr);
    bool updateChannel(int index, std::string path, std::string attribute, std::string pathName,
                       std::string attributeName, std::string* error = nullptr);
    bool setChannelKeys(int index, std::vector<TimelineCurveKey> keys,
                        std::string* error = nullptr);
    bool importChannels(std::vector<TimelineCurveImportChannel> channels,
                        std::string* error = nullptr);

    // Structural checks: version, channel table, duplicate indices, required
    // path/attribute strings and key ordering. Unknown fields are preserved.
    bool validate(TimelineValidationReport& report) const;

  private:
    bool beginEdit(std::string& snapshot, std::string* error);
    void commitEdit(std::string snapshot);
    void refreshCaches();

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// `hero.timeline.json` -> `hero.curves.json`; other extensions are replaced.
// Empty input yields an empty path.
std::string timelineCurveSidecarPath(std::string_view timelinePath);
// Stores sidecars relative to the timeline directory when the sidecar is absolute.
std::string timelineSidecarRelativePath(std::string_view timelinePath,
                                        std::string_view sidecarPath);

} // namespace hbn::editor
