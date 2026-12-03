#include "hbn/world/system_scheduler.hpp"
#include <hbn/core/frame_profiler.hpp>
#include <hbn/core/profile.hpp>

#include <tracy/Tracy.hpp>

#include <algorithm>
#include <utility>

namespace hbn {

struct SystemScheduler::Entry {
    std::uint64_t id = 0;
    FramePhase phase = FramePhase::Update;
    int priority = 0;
    std::string name;
    SystemAccess access;
    SystemFn fn;
    bool active = true;
};

namespace {

std::size_t indexOf(FramePhase phase) noexcept { return static_cast<std::size_t>(phase); }

bool hasComponent(const std::vector<ComponentTypeId>& components, ComponentTypeId component) {
    return std::find(components.begin(), components.end(), component) != components.end();
}

void addComponent(std::vector<ComponentTypeId>& components, ComponentTypeId component) {
    if (!hasComponent(components, component)) {
        components.push_back(component);
    }
}

} // namespace

const char* framePhaseName(FramePhase phase) noexcept {
    switch (phase) {
    case FramePhase::BeginFrame:
        return "BeginFrame";
    case FramePhase::FixedUpdate:
        return "FixedUpdate";
    case FramePhase::Update:
        return "Update";
    case FramePhase::PreTransform:
        return "PreTransform";
    case FramePhase::PostTransform:
        return "PostTransform";
    case FramePhase::LateUpdate:
        return "LateUpdate";
    case FramePhase::Extraction:
        return "Extraction";
    case FramePhase::Render:
        return "Render";
    case FramePhase::EndFrame:
        return "EndFrame";
    case FramePhase::Count:
        break;
    }
    return "Unknown";
}

void SystemAccess::read(ComponentTypeId component) { addComponent(reads, component); }

void SystemAccess::write(ComponentTypeId component) { addComponent(writes, component); }

void SystemAccess::readWrite(ComponentTypeId component) {
    addComponent(reads, component);
    addComponent(writes, component);
}

bool SystemAccess::hasRead(ComponentTypeId component) const noexcept {
    return hasComponent(reads, component);
}

bool SystemAccess::hasWrite(ComponentTypeId component) const noexcept {
    return hasComponent(writes, component);
}

SystemScheduler::SystemScheduler() = default;
SystemScheduler::~SystemScheduler() = default;

std::size_t SystemScheduler::phaseIndex(FramePhase phase) noexcept { return indexOf(phase); }

std::uint64_t SystemScheduler::add(FramePhase phase, std::string name, SystemAccess access,
                                   int priority, SystemFn fn) {
    const std::size_t index = phaseIndex(phase);
    if (index >= kFramePhaseCount || !fn) {
        return kInvalidSystemId;
    }

    auto entry = std::make_unique<Entry>();
    entry->id = nextId_++;
    entry->phase = phase;
    entry->priority = priority;
    entry->name = std::move(name);
    entry->access = std::move(access);
    entry->fn = std::move(fn);

    const std::uint64_t id = entry->id;
    auto& entries = phases_[index];
    entries.push_back(std::move(entry));
    std::stable_sort(entries.begin(), entries.end(), [](const auto& lhs, const auto& rhs) {
        if (lhs->priority != rhs->priority) {
            return lhs->priority < rhs->priority;
        }
        return lhs->id < rhs->id;
    });
    return id;
}

bool SystemScheduler::remove(std::uint64_t id) noexcept {
    for (auto& entries : phases_) {
        for (auto& entry : entries) {
            if (entry->id == id && entry->active) {
                entry->active = false;
                return true;
            }
        }
    }
    return false;
}

bool SystemScheduler::contains(std::uint64_t id) const noexcept {
    for (const auto& entries : phases_) {
        for (const auto& entry : entries) {
            if (entry->id == id && entry->active) {
                return true;
            }
        }
    }
    return false;
}

std::size_t SystemScheduler::size() const noexcept {
    std::size_t count = 0;
    for (const auto& entries : phases_) {
        for (const auto& entry : entries) {
            if (entry->active) {
                ++count;
            }
        }
    }
    return count;
}

std::size_t SystemScheduler::size(FramePhase phase) const noexcept {
    const std::size_t index = phaseIndex(phase);
    if (index >= kFramePhaseCount) {
        return 0;
    }

    std::size_t count = 0;
    for (const auto& entry : phases_[index]) {
        if (entry->active) {
            ++count;
        }
    }
    return count;
}

void SystemScheduler::run(FramePhase phase, World& world, float dt) {
    ZoneNamedN(hbnSchedulerZone, "SystemScheduler::run", hbn::profile::tracyEnabled());
    const std::size_t index = phaseIndex(phase);
    if (index >= kFramePhaseCount) {
        return;
    }

    auto& snapshot = runSnapshot_[index];
    snapshot.clear();
    snapshot.reserve(phases_[index].size());
    for (const auto& entry : phases_[index]) {
        if (entry->active) {
            snapshot.push_back(RunEntry{entry->id, &entry->name, entry->fn});
        }
    }

    for (const auto& entry : snapshot) {
        if (contains(entry.id)) {
            HBN_PROFILE_SCOPE(entry.name->c_str(), hbn::profile::ProfileCategory::World);
            entry.fn(world, dt);
        }
    }
}

void SystemScheduler::clear() noexcept {
    for (auto& entries : phases_) {
        entries.clear();
    }
    for (auto& snapshot : runSnapshot_) {
        snapshot.clear();
    }
}

std::vector<SystemInfo> SystemScheduler::systems(FramePhase phase) const {
    std::vector<SystemInfo> result;
    const std::size_t index = phaseIndex(phase);
    if (index >= kFramePhaseCount) {
        return result;
    }

    result.reserve(phases_[index].size());
    for (const auto& entry : phases_[index]) {
        if (entry->active) {
            result.push_back(
                SystemInfo{entry->id, entry->phase, entry->priority, entry->name, entry->access});
        }
    }
    return result;
}

std::vector<AccessConflict> SystemScheduler::conflicts(FramePhase phase) const {
    std::vector<AccessConflict> result;
    const std::size_t index = phaseIndex(phase);
    if (index >= kFramePhaseCount) {
        return result;
    }

    std::vector<const Entry*> entries;
    entries.reserve(phases_[index].size());
    for (const auto& entry : phases_[index]) {
        if (entry->active) {
            entries.push_back(entry.get());
        }
    }

    const auto addConflict = [&result](const Entry& first, const Entry& second,
                                       ComponentTypeId component, AccessConflictKind kind) {
        const bool duplicate =
            std::any_of(result.begin(), result.end(), [&](const AccessConflict& conflict) {
                return conflict.first == first.id && conflict.second == second.id &&
                       conflict.component == component;
            });
        if (!duplicate) {
            result.push_back(AccessConflict{first.id, second.id, component, kind});
        }
    };

    for (std::size_t i = 0; i < entries.size(); ++i) {
        for (std::size_t j = i + 1; j < entries.size(); ++j) {
            const Entry& first = *entries[i];
            const Entry& second = *entries[j];

            for (const ComponentTypeId component : first.access.writes) {
                if (second.access.hasWrite(component)) {
                    addConflict(first, second, component, AccessConflictKind::WriteWrite);
                } else if (second.access.hasRead(component)) {
                    addConflict(first, second, component, AccessConflictKind::ReadWrite);
                }
            }

            for (const ComponentTypeId component : second.access.writes) {
                if (first.access.hasRead(component) && !first.access.hasWrite(component)) {
                    addConflict(first, second, component, AccessConflictKind::ReadWrite);
                }
            }
        }
    }

    return result;
}

} // namespace hbn
