#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <hbn/asset/asset.hpp>
#include <hbn/core/ids.hpp>
#include <hbn/core/math.hpp>

namespace hbn {

class World;
class AnimatablePropertyRegistry;

namespace timeline {

enum class TimelinePlaybackState : std::uint8_t {
    Stopped,
    Playing,
    Paused,
};

struct TimelinePlayer {
    asset::AssetGuid asset{};
    TimelinePlaybackState state = TimelinePlaybackState::Stopped;
    double time = 0.0;
    float speed = 1.0f;
    bool loop = false;
    std::vector<PersistentId> bindings;
};

struct TimelineSignalEvent {
    PersistentId player{};
    PersistentId target{};
    std::uint64_t signalHash = 0;
    std::uint64_t markerHash = 0;
    double time = 0.0;
};

struct TimelineAudioEvent {
    enum class Action : std::uint8_t {
        Schedule,
        SetTime,
        Pause,
        Resume,
        Stop,
        Speed,
        Volume,
        Pan,
        SpatialBlend,
    };

    Action action = Action::Stop;
    PersistentId player{};
    PersistentId target{};
    std::string clip;
    double time = 0.0;
    double duration = 0.0;
    float value = 0.0f;
    bool loop = false;
    bool missing = false;
};

inline constexpr std::string_view kTimelineVideoTrackType = "HBN.VideoTrack";

struct TimelineVideoEvent {
    enum class Action : std::uint8_t {
        Start,
        SetTime,
        Pause,
        Resume,
        Stop,
        Speed,
        Volume,
        Loop,
        Mute,
    };

    Action action = Action::Stop;
    PersistentId player{};
    PersistentId target{};
    std::string clip;
    double time = 0.0;
    double duration = 0.0;
    float value = 0.0f;
    bool loop = false;
    bool missing = false;
};

inline constexpr std::string_view kTimelineCameraTrackType = "HBN.CameraTrack";

struct TimelineCameraEvent {
    PersistentId player{};
    PersistentId target{};
    bool active = false;
    Vec3 position{};
    Quat rotation{};
    float fieldOfView = 1.0471975512f;
    float nearClip = 0.1f;
    float farClip = 1000.0f;
    bool orthographic = false;
    float orthographicSize = 5.0f;
    float dutchDegrees = 0.0f;
    std::int32_t priority = 0;
    std::uint32_t cullingMask = 0xffffffffU;
    Vec4 clearColor{0.0f, 0.0f, 0.0f, 1.0f};
};

struct TimelineActivationEvent {
    PersistentId player{};
    PersistentId target{};
    bool active = false;
};

struct TimelineControlEvent {
    enum class Action : std::uint8_t { Start, SetTime, Stop };

    Action action = Action::Stop;
    PersistentId player{};
    PersistentId target{};
    double time = 0.0;
};

struct TimelineServiceStats {
    std::size_t assets = 0;
    std::size_t players = 0;
    std::size_t playing = 0;
    std::size_t signals = 0;
    std::size_t audioEvents = 0;
    std::size_t videoEvents = 0;
    std::size_t cameraEvents = 0;
    std::size_t activationEvents = 0;
    std::size_t controlEvents = 0;
    std::size_t warnings = 0;
};

struct TimelineLocalizationOptions {
    bool strict = false;
};

// Result of comparing the active localized Timeline with the reference Timeline
// loaded for the same base GUID. Structural mismatches are warnings unless
// strict options are used; audio duration changes are always warnings.
struct TimelineLocalizationReport {
    std::size_t assets = 0;
    std::size_t tracks = 0;
    std::size_t clips = 0;
    std::size_t markers = 0;
    std::size_t audioClips = 0;
    std::size_t audioDurationChanges = 0;
    std::vector<std::string> warnings;
    std::vector<std::string> errors;

    bool valid() const noexcept { return errors.empty(); }
};

// Control 轨的粒子适配器；服务持有 shared_ptr，主线程调用。
class TimelineParticleTarget {
  public:
    virtual ~TimelineParticleTarget() = default;

    virtual void simulate(double seconds, bool restart, bool fixedTimeStep) = 0;
    virtual void stop(bool clear) = 0;
    virtual void setRandomSeed(std::uint32_t seed) = 0;
    virtual double duration() const = 0;
    virtual bool looping() const = 0;
    virtual double time() const = 0;

    virtual double maximumDeltaTime() const { return 1.0 / 3.0; }
    virtual bool isActiveInHierarchy() const { return true; }
};

// Control 轨的运行时 Prefab 来源；对象池为空时由调用方创建实例。
class TimelinePrefabSource {
  public:
    virtual ~TimelinePrefabSource() = default;

    virtual PersistentId instantiate(World& world, PersistentId parent,
                                     std::string* error = nullptr) = 0;
    virtual void destroy(World& world, PersistentId root) noexcept = 0;
};

namespace detail {
class TimelineRuntime;
} // namespace detail

class TimelineService {
  public:
    TimelineService();
    ~TimelineService();

    TimelineService(const TimelineService&) = delete;
    TimelineService& operator=(const TimelineService&) = delete;
    TimelineService(TimelineService&&) = delete;
    TimelineService& operator=(TimelineService&&) = delete;

    bool loadAsset(asset::AssetGuid guid, std::span<const std::byte> json,
                   std::string* error = nullptr);
    // Resolves the active language-pack override for `guid`; the base GUID stays
    // the runtime asset key. A missing localized Timeline falls back to the base
    // Timeline bytes.
    bool loadAsset(asset::AssetService& assets, asset::AssetGuid guid,
                   std::string* error = nullptr);
    void unloadAsset(asset::AssetGuid guid);

    // Enables automatic Timeline asset loading for TimelinePlayerConfig
    // components. The service does not own the AssetService.
    void setAssetService(asset::AssetService* assets) noexcept;
    // Source-preview root used before falling back to AssetService lookups.
    void setSourceRoot(std::string root);
    // Enables Host::propertyTarget for track/clip property curves. The registry
    // must outlive the service.
    void setPropertyRegistry(AnimatablePropertyRegistry* registry) noexcept;
    // When false, seeking reschedules audio clips at the new playhead instead of
    // muting them. Needed by editor preview when playback starts inside a clip.
    void setMuteAudioScrubbing(bool mute) noexcept;
    bool muteAudioScrubbing() const noexcept;

    // Reloads every loaded Timeline asset through the active language pack and
    // restores each TimelinePlayer's time/state. Candidate assets are validated
    // before replacing the current set; strict mode rejects structural changes.
    bool reloadLocalizedAssets(World& world, asset::AssetService& assets,
                               const TimelineLocalizationOptions& options = {},
                               std::string* error = nullptr);
    bool handleLocaleChanged(World& world, asset::AssetService& assets,
                             const TimelineLocalizationOptions& options = {},
                             std::string* error = nullptr);
    const TimelineLocalizationReport& localizationReport() const noexcept;

    bool loadAnimationClip(std::string_view path, std::span<const std::byte> bytes,
                           std::string* error = nullptr);
    // Loads a Track Curves sidecar (`*.curves.json`) into an `anim::Clip`
    // properties cache. The cache is keyed by the same path hash used by
    // `track.curves`.
    bool loadTrackCurves(std::string_view path, std::span<const std::byte> json,
                         std::string* error = nullptr);
    // Loads an .hbnmask document. The mask is cached by the asset path hash and
    // consumed by Host::avatarMask.
    bool loadAvatarMask(std::string_view path, std::span<const std::byte> json,
                        std::string* error = nullptr);
    // Caches a nested Timeline asset under `path`; Host::nestedTimeline resolves
    // it by the same path hash.
    bool loadNestedTimeline(std::string_view path, std::span<const std::byte> json,
                            std::string* error = nullptr);
    // Registers the duration of an audio clip referenced by Timeline tracks.
    void registerAudioClip(std::string_view path, double duration);
    bool hasAnimationClip(std::string_view path) const noexcept;
    bool hasAvatarMask(std::string_view path) const noexcept;
    bool hasNestedTimeline(std::string_view path) const noexcept;

    // Control 轨的 prefab 优先使用预实例化对象池：调用方注册 root，Timeline 负责
    // 激活/停用并在图销毁时归还；池为空时回退到 registerPrefabSource。
    bool registerPrefabInstance(std::string_view path, PersistentId instance,
                                std::string* error = nullptr);

    // Control 轨的对象池为空时，用该来源在运行时创建 Prefab 实例。
    bool registerPrefabSource(std::string_view path, std::shared_ptr<TimelinePrefabSource> source,
                              std::string* error = nullptr);
    void unregisterPrefabSource(std::string_view path) noexcept;

    // Control 轨的 Particle target 适配器。真实粒子运行时由调用方实现；
    // Timeline 只负责按 clip 时间调用 simulate/stop/seed。
    bool registerParticleTarget(PersistentId target,
                                std::shared_ptr<TimelineParticleTarget> particle,
                                std::string* error = nullptr);
    void unregisterParticleTarget(PersistentId target) noexcept;

    bool update(World& world, float dt, std::string* error = nullptr);

    bool play(World& world, PersistentId player);
    bool pause(World& world, PersistentId player);
    bool stop(World& world, PersistentId player);
    bool setTime(World& world, PersistentId player, double time);

    const std::vector<TimelineSignalEvent>& signals() const noexcept;
    const std::vector<TimelineAudioEvent>& audioEvents() const noexcept;
    const std::vector<TimelineVideoEvent>& videoEvents() const noexcept;
    const std::vector<TimelineCameraEvent>& cameraEvents() const noexcept;
    const std::vector<TimelineActivationEvent>& activationEvents() const noexcept;
    const std::vector<TimelineControlEvent>& controlEvents() const noexcept;
    const TimelineServiceStats& stats() const noexcept;

    void reset() noexcept;

  private:
    std::unique_ptr<detail::TimelineRuntime> impl_;
};

bool timelineRuntimeAvailable() noexcept;

class TimelineSystem {
  public:
    explicit TimelineSystem(TimelineService& service) noexcept;

    bool update(World& world, float dt, std::string* error = nullptr);
    const TimelineServiceStats& stats() const noexcept;

  private:
    TimelineService* service_ = nullptr;
};

} // namespace timeline
} // namespace hbn
