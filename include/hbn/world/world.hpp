#pragma once

#include <entt/entt.hpp>

#include <hbn/core/ids.hpp>
#include <hbn/world/command_buffer.hpp>
#include <hbn/world/module_registry.hpp>
#include <hbn/world/system_scheduler.hpp>

namespace hbn {

class World {
  public:
    World();
    ~World();

    World(const World&) = delete;
    World& operator=(const World&) = delete;
    World(World&&) = delete;
    World& operator=(World&&) = delete;

    entt::registry& registry() noexcept;
    const entt::registry& registry() const noexcept;

    entt::dispatcher& events() noexcept;

    SystemScheduler& scheduler() noexcept;
    CommandBuffer& commands() noexcept;
    ModuleRegistry& modules() noexcept;
    const ModuleRegistry& modules() const noexcept;

    PersistentId allocateId() noexcept;

    entt::entity lookup(PersistentId id) const noexcept;
    PersistentId persistentId(entt::entity entity) const noexcept;

    void runPhase(FramePhase phase, float dt);
    void runFrame(float dt);
    void flushStructural();
    void endFrame(float dt = 0.0f);

  private:
    entt::registry registry_;
    entt::dispatcher events_;
    SystemScheduler scheduler_;
    CommandBuffer commands_;
    ModuleRegistry modules_;
};

} // namespace hbn
