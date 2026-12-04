#pragma once

#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <hbn/asset/asset.hpp>
#include <hbn/core/ids.hpp>
#include <hbn/timeline/timeline.hpp>

namespace hbn {

class World;

namespace timeline {

struct TimelinePreviewConfig {
    std::string sourceRoot;
    asset::AssetGuid asset{};
    bool loop = false;
    // startTime and speed must be finite.
    float speed = 1.0F;
    double startTime = 0.0;
    // Lets a preview start inside an audio clip without muting it.
    bool audioScrubbing = true;
    std::vector<PersistentId> bindings;
};

// Runs a Timeline against an isolated clone of an editing World. The session
// owns the clone, the TimelineService and an AnimatablePropertyRegistry; callers
// can add prefab/particle targets through service() before playing.
class TimelinePreviewSession {
  public:
    TimelinePreviewSession();
    ~TimelinePreviewSession();

    TimelinePreviewSession(const TimelinePreviewSession&) = delete;
    TimelinePreviewSession& operator=(const TimelinePreviewSession&) = delete;
    TimelinePreviewSession(TimelinePreviewSession&&) = delete;
    TimelinePreviewSession& operator=(TimelinePreviewSession&&) = delete;

    // The optional AssetService is used for source-root prefab and asset fallback.
    // Call it before initialize() so referenced prefabs can auto-load. It must
    // outlive the session.
    void setAssetService(asset::AssetService* assets) noexcept;

    // Clones `source` through SceneWriter/SceneLoader, clears cloned
    // TimelinePlayer components, loads the supplied Timeline JSON and creates a
    // dedicated preview player. The runtime graph is built on the first
    // play/pause/setTime/step call, after callers register prefab/particle
    // targets through service().
    bool initialize(const World& source, const TimelinePreviewConfig& config,
                    std::span<const std::byte> timelineJson, std::string* error = nullptr);

    // Replaces the loaded Timeline JSON while keeping the cloned World and
    // player time/state. If the runtime graph was not built yet, it stays
    // deferred, so callers can still register prefab/particle targets before
    // the first play/pause/setTime/step.
    bool reload(std::span<const std::byte> timelineJson, std::string* error = nullptr);

    bool play(std::string* error = nullptr);
    bool pause(std::string* error = nullptr);
    // Sets the playhead, pauses playback and evaluates tracks at that time.
    bool setTime(double time, std::string* error = nullptr);
    bool step(float deltaSeconds, std::string* error = nullptr);

    // Valid until shutdown() or a failed initialize(); the returned references
    // must not outlive the session.
    World& world() noexcept;
    const World& world() const noexcept;
    TimelineService& service() noexcept;
    const TimelineService& service() const noexcept;

    PersistentId player() const noexcept;
    double time() const noexcept;
    TimelinePlaybackState state() const noexcept;
    bool initialized() const noexcept;

    void shutdown() noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace timeline
} // namespace hbn
