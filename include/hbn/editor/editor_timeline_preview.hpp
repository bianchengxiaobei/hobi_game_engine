#pragma once

#include <hbn/core/ids.hpp>
#include <hbn/timeline/timeline.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace hbn {

class World;

namespace asset {
class AssetService;
struct AssetGuid;
} // namespace asset

namespace timeline {
struct TimelinePreviewConfig;
}

namespace editor {

class TimelineDocument;

// Editor-side owner of a Timeline preview session. It clones the editing World,
// keeps the preview Timeline in sync with the JSON document and exposes the
// cloned World for the viewport and audio events for the editor audio bridge.
class EditorTimelinePreview {
  public:
    EditorTimelinePreview();
    ~EditorTimelinePreview();

    EditorTimelinePreview(const EditorTimelinePreview&) = delete;
    EditorTimelinePreview& operator=(const EditorTimelinePreview&) = delete;
    EditorTimelinePreview(EditorTimelinePreview&&) = delete;
    EditorTimelinePreview& operator=(EditorTimelinePreview&&) = delete;

    void setAssetService(asset::AssetService* assets) noexcept;

    bool start(const World& source, const asset::AssetGuid& asset, std::string sourceRoot,
               std::vector<PersistentId> bindings, std::span<const std::byte> timelineJson,
               double startTime = 0.0, std::string* error = nullptr);
    // Reloads only when the serialized document differs from the loaded JSON.
    bool sync(const TimelineDocument& document, std::string* error = nullptr);

    bool play(std::string* error = nullptr);
    bool pause(std::string* error = nullptr);
    bool setTime(double time, std::string* error = nullptr);
    bool step(float deltaSeconds, std::string* error = nullptr);
    void stop() noexcept;

    [[nodiscard]] bool initialized() const noexcept;
    // Valid only while initialized().
    [[nodiscard]] World& world() noexcept;
    [[nodiscard]] const World& world() const noexcept;
    [[nodiscard]] double time() const noexcept;
    [[nodiscard]] timeline::TimelinePlaybackState state() const noexcept;
    // Empty until initialized(); events are replaced by the next step/seek.
    [[nodiscard]] const std::vector<timeline::TimelineAudioEvent>& audioEvents() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace editor
} // namespace hbn
