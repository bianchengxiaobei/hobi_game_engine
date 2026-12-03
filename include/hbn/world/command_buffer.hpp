#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

#include <entt/entity/registry.hpp>

#include <hbn/core/ids.hpp>

namespace hbn {

class CommandBuffer {
  public:
    CommandBuffer();
    ~CommandBuffer();

    CommandBuffer(const CommandBuffer&) = delete;
    CommandBuffer& operator=(const CommandBuffer&) = delete;
    CommandBuffer(CommandBuffer&&) = delete;
    CommandBuffer& operator=(CommandBuffer&&) = delete;

    PersistentId allocateId() noexcept;
    void reserveIdsThrough(PersistentId::Value last) noexcept;

    PersistentId create(PersistentId parent = PersistentId::invalid(),
                        std::function<void(entt::entity)> init = {});
    // Queues an entity with a caller-provided id. The id must be unique at
    // flush time; a duplicate is skipped. Intended for cell-scoped streaming
    // ids that must survive scene reloads.
    PersistentId createWithId(PersistentId id, PersistentId parent = PersistentId::invalid(),
                              std::function<void(entt::entity)> init = {});

    void destroy(entt::entity entity);
    void destroy(PersistentId id);

    template <typename T, typename... Args> void addComponent(entt::entity entity, Args&&... args) {
        commands_.emplace_back(
            [entity, ... args = std::forward<Args>(args)](entt::registry& registry) mutable {
                if (registry.valid(entity)) {
                    registry.emplace_or_replace<T>(entity, std::move(args)...);
                }
            });
    }

    template <typename T> void removeComponent(entt::entity entity) {
        commands_.emplace_back([entity](entt::registry& registry) {
            if (registry.valid(entity)) {
                registry.remove<T>(entity);
            }
        });
    }

    void withComponent(entt::entity entity, std::function<void(entt::entity)> fn);
    void withComponent(PersistentId id, std::function<void(entt::entity)> fn);
    void withComponent(PersistentId id, std::function<void(entt::registry&, entt::entity)> fn);

    void flush(entt::registry& registry);

    std::size_t pending() const noexcept;
    // Number of completed flushes. Systems that queue deferred structural
    // changes can use this to observe when those changes became visible.
    std::uint64_t flushCount() const noexcept { return flushCount_; }
    void clear() noexcept;

  private:
    using Command = std::function<void(entt::registry&)>;

    std::vector<Command> commands_;
    PersistentIdAllocator allocator_;
    std::uint64_t flushCount_ = 0;
};

} // namespace hbn
