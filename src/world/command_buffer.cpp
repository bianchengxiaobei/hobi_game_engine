#include "hbn/world/command_buffer.hpp"

#include <utility>

#include <entt/entity/registry.hpp>
#include <entt/signal/dispatcher.hpp>

#include <hbn/world/components.hpp>
#include <hbn/world/events.hpp>
#include <hbn/world/persistent_id_index.hpp>

namespace hbn {
namespace {

PersistentIdIndex& ensureIndex(entt::registry& registry) {
    if (auto* index = registry.ctx().find<PersistentIdIndex>()) {
        return *index;
    }
    return registry.ctx().emplace<PersistentIdIndex>();
}

template <typename Event> void enqueueEvent(entt::registry& registry, Event event) {
    if (auto** dispatcher = registry.ctx().find<entt::dispatcher*>()) {
        if (*dispatcher != nullptr) {
            (*dispatcher)->enqueue(std::move(event));
        }
    }
}

void destroyEntity(entt::registry& registry, entt::entity entity) {
    if (!registry.valid(entity)) {
        return;
    }

    PersistentIdIndex& index = ensureIndex(registry);
    const auto* persistent = registry.try_get<PersistentId>(entity);
    const PersistentId id = persistent != nullptr ? *persistent : PersistentId::invalid();
    if (id.valid()) {
        index.unbind(id);
    }

    enqueueEvent(registry, EntityDestroyed{entity, id});
    registry.destroy(entity);
}

} // namespace

CommandBuffer::CommandBuffer() = default;
CommandBuffer::~CommandBuffer() = default;

PersistentId CommandBuffer::allocateId() noexcept { return allocator_.allocate(); }

void CommandBuffer::reserveIdsThrough(PersistentId::Value last) noexcept {
    allocator_.reserveThrough(last);
}

PersistentId CommandBuffer::create(PersistentId parent, std::function<void(entt::entity)> init) {
    const PersistentId id = allocator_.allocate();
    commands_.emplace_back([id, parent, init = std::move(init)](entt::registry& registry) mutable {
        PersistentIdIndex& index = ensureIndex(registry);
        const entt::entity entity = registry.create();
        registry.emplace<PersistentId>(entity, id);
        index.bind(id, entity);

        if (parent.valid()) {
            const entt::entity parentEntity = index.lookup(parent);
            if (parentEntity != entt::null) {
                registry.emplace<Parent>(entity, Parent{parentEntity});
            }
        }

        if (init) {
            init(entity);
        }

        enqueueEvent(registry, EntityCreated{entity, id});
    });
    return id;
}

PersistentId CommandBuffer::createWithId(PersistentId id, PersistentId parent,
                                         std::function<void(entt::entity)> init) {
    if (!id.valid()) {
        return PersistentId::invalid();
    }
    commands_.emplace_back([id, parent, init = std::move(init)](entt::registry& registry) mutable {
        PersistentIdIndex& index = ensureIndex(registry);
        if (index.contains(id)) {
            return;
        }

        const entt::entity entity = registry.create();
        registry.emplace<PersistentId>(entity, id);
        if (!index.bind(id, entity)) {
            registry.destroy(entity);
            return;
        }

        if (parent.valid()) {
            const entt::entity parentEntity = index.lookup(parent);
            if (parentEntity != entt::null) {
                registry.emplace<Parent>(entity, Parent{parentEntity});
            }
        }

        if (init) {
            init(entity);
        }

        enqueueEvent(registry, EntityCreated{entity, id});
    });
    return id;
}

void CommandBuffer::destroy(entt::entity entity) {
    commands_.emplace_back([entity](entt::registry& registry) { destroyEntity(registry, entity); });
}

void CommandBuffer::destroy(PersistentId id) {
    commands_.emplace_back([id](entt::registry& registry) {
        if (!id.valid()) {
            return;
        }
        PersistentIdIndex& index = ensureIndex(registry);
        const entt::entity entity = index.lookup(id);
        if (entity != entt::null) {
            destroyEntity(registry, entity);
        }
    });
}

void CommandBuffer::withComponent(entt::entity entity, std::function<void(entt::entity)> fn) {
    if (!fn) {
        return;
    }
    commands_.emplace_back([entity, fn = std::move(fn)](entt::registry& registry) {
        if (registry.valid(entity)) {
            fn(entity);
        }
    });
}

void CommandBuffer::withComponent(PersistentId id, std::function<void(entt::entity)> fn) {
    if (!fn || !id.valid()) {
        return;
    }
    commands_.emplace_back([id, fn = std::move(fn)](entt::registry& registry) {
        PersistentIdIndex& index = ensureIndex(registry);
        const entt::entity entity = index.lookup(id);
        if (entity != entt::null) {
            fn(entity);
        }
    });
}

void CommandBuffer::withComponent(PersistentId id,
                                  std::function<void(entt::registry&, entt::entity)> fn) {
    if (!fn || !id.valid()) {
        return;
    }
    commands_.emplace_back([id, fn = std::move(fn)](entt::registry& registry) {
        PersistentIdIndex& index = ensureIndex(registry);
        const entt::entity entity = index.lookup(id);
        if (entity != entt::null) {
            fn(registry, entity);
        }
    });
}

void CommandBuffer::flush(entt::registry& registry) {
    std::vector<Command> pending = std::move(commands_);
    commands_.clear();
    for (Command& command : pending) {
        command(registry);
    }
    ++flushCount_;
}

std::size_t CommandBuffer::pending() const noexcept { return commands_.size(); }

void CommandBuffer::clear() noexcept { commands_.clear(); }

} // namespace hbn
