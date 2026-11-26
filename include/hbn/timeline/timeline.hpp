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

namespace hbn {

class World;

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
    std::size_t activationEvents = 0;
    std::size_t controlEvents = 0;
    std::size_t warnings = 0;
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
    void unloadAsset(asset::AssetGuid guid);

    bool loadAnimationClip(std::string_view path, std::span<const std::byte> bytes,
                           std::string* error = nullptr);

    // Control 轨的 prefab 使用预实例化对象池：调用方注册 root，Timeline 只负责
    // 激活/停用并在图销毁时归还，不会在运行时直接创建实体。
    bool registerPrefabInstance(std::string_view path, PersistentId instance,
                                std::string* error = nullptr);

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
