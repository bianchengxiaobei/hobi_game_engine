#pragma once

#include <cstddef>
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

    void flush(entt::registry& registry);

    std::size_t pending() const noexcept;
    void clear() noexcept;

  private:
    using Command = std::function<void(entt::registry&)>;

    std::vector<Command> commands_;
    PersistentIdAllocator allocator_;
};

} // namespace hbn
