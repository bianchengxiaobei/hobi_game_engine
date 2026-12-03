#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <entt/core/fwd.hpp>
#include <entt/core/type_info.hpp>

namespace hbn {

class World;

enum class FramePhase : std::uint8_t {
    BeginFrame = 0,
    FixedUpdate,
    Update,
    PreTransform,
    PostTransform,
    LateUpdate,
    Extraction,
    Render,
    EndFrame,
    Count,
};

inline constexpr std::size_t kFramePhaseCount = static_cast<std::size_t>(FramePhase::Count);

const char* framePhaseName(FramePhase phase) noexcept;

using ComponentTypeId = entt::id_type;

struct SystemAccess {
    std::vector<ComponentTypeId> reads;
    std::vector<ComponentTypeId> writes;

    void read(ComponentTypeId component);
    void write(ComponentTypeId component);
    void readWrite(ComponentTypeId component);

    template <typename T> void read() { read(entt::type_hash<T>::value()); }

    template <typename T> void write() { write(entt::type_hash<T>::value()); }

    template <typename T> void readWrite() { readWrite(entt::type_hash<T>::value()); }

    bool hasRead(ComponentTypeId component) const noexcept;
    bool hasWrite(ComponentTypeId component) const noexcept;
};

struct SystemInfo {
    std::uint64_t id = 0;
    FramePhase phase = FramePhase::Update;
    int priority = 0;
    std::string name;
    SystemAccess access;
};

enum class AccessConflictKind : std::uint8_t {
    ReadWrite,
    WriteWrite,
};

struct AccessConflict {
    std::uint64_t first = 0;
    std::uint64_t second = 0;
    ComponentTypeId component = 0;
    AccessConflictKind kind = AccessConflictKind::ReadWrite;
};

class SystemScheduler {
  public:
    using SystemFn = std::function<void(World&, float)>;

    static constexpr std::uint64_t kInvalidSystemId = 0;

    SystemScheduler();
    ~SystemScheduler();

    SystemScheduler(const SystemScheduler&) = delete;
    SystemScheduler& operator=(const SystemScheduler&) = delete;
    SystemScheduler(SystemScheduler&&) = delete;
    SystemScheduler& operator=(SystemScheduler&&) = delete;

    std::uint64_t add(FramePhase phase, std::string name, SystemAccess access, int priority,
                      SystemFn fn);
    bool remove(std::uint64_t id) noexcept;
    bool contains(std::uint64_t id) const noexcept;

    std::size_t size() const noexcept;
    std::size_t size(FramePhase phase) const noexcept;

    void run(FramePhase phase, World& world, float dt);
    void clear() noexcept;

    std::vector<SystemInfo> systems(FramePhase phase) const;
    std::vector<AccessConflict> conflicts(FramePhase phase) const;

  private:
    struct Entry;
    struct RunEntry {
        std::uint64_t id = 0;
        const std::string* name = nullptr;
        SystemFn fn;
    };

    static std::size_t phaseIndex(FramePhase phase) noexcept;

    std::array<std::vector<std::unique_ptr<Entry>>, kFramePhaseCount> phases_;
    std::array<std::vector<RunEntry>, kFramePhaseCount> runSnapshot_;
    std::uint64_t nextId_ = 1;
};

} // namespace hbn
