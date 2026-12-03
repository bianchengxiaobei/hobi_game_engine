#include "hbn/world/world.hpp"
#include <hbn/core/frame_profiler.hpp>
#include <hbn/core/profile.hpp>

#include <tracy/Tracy.hpp>

#include <hbn/world/persistent_id_index.hpp>

namespace hbn {

World::World() {
    registry_.ctx().emplace<PersistentIdIndex>();
    registry_.ctx().emplace<entt::dispatcher*>(&events_);
}

World::~World() = default;

entt::registry& World::registry() noexcept { return registry_; }

const entt::registry& World::registry() const noexcept { return registry_; }

entt::dispatcher& World::events() noexcept { return events_; }

SystemScheduler& World::scheduler() noexcept { return scheduler_; }

CommandBuffer& World::commands() noexcept { return commands_; }

ModuleRegistry& World::modules() noexcept { return modules_; }

const ModuleRegistry& World::modules() const noexcept { return modules_; }

PersistentId World::allocateId() noexcept { return commands_.allocateId(); }

entt::entity World::lookup(PersistentId id) const noexcept {
    return registry_.ctx().get<PersistentIdIndex>().lookup(id);
}

PersistentId World::persistentId(entt::entity entity) const noexcept {
    const auto* id = registry_.try_get<PersistentId>(entity);
    return id != nullptr ? *id : PersistentId::invalid();
}

void World::runPhase(FramePhase phase, float dt) {
    HBN_PROFILE_SCOPE(framePhaseName(phase), hbn::profile::ProfileCategory::World);
    scheduler_.run(phase, *this, dt);
}

void World::runFrame(float dt) {
    ZoneNamedN(hbnRunFrameZone, "World::runFrame", hbn::profile::tracyEnabled());
    for (std::size_t i = 0; i < static_cast<std::size_t>(FramePhase::EndFrame); ++i) {
        runPhase(static_cast<FramePhase>(i), dt);
    }
    endFrame(dt);
}

void World::endFrame(float dt) {
    ZoneNamedN(hbnEndFrameZone, "World::endFrame", hbn::profile::tracyEnabled());
    HBN_PROFILE_SCOPE(framePhaseName(FramePhase::EndFrame), hbn::profile::ProfileCategory::World);
    scheduler_.run(FramePhase::EndFrame, *this, dt);
    flushStructural();
}

void World::flushStructural() {
    commands_.flush(registry_);
    events_.update();
}

} // namespace hbn
