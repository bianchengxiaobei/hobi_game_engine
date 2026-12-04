#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

#include <entt/entity/registry.hpp>

#include <hbn/core/ids.hpp>
#include <hbn/core/result.hpp>
#include <hbn/plugin/sandbox_command_queue.hpp>
#include <hbn/plugin/sandbox_component_snapshot.hpp>
#include <hbn/world/world.hpp>

namespace hbn::plugin::sandbox {

struct SandboxComponentBinding {
    std::uint64_t typeId = 0;
    std::uint32_t size = 0;
    std::function<void(entt::registry&, entt::entity, std::span<const std::byte>)> write;
    std::function<void(entt::registry&, entt::entity)> remove;
    std::function<bool(const entt::registry&, entt::entity, std::span<std::byte>)> read;
};

struct SandboxCreatedEntity {
    std::uint64_t handle = 0;
    PersistentId id{};
};

struct SandboxApplyResult {
    std::vector<SandboxCreatedEntity> created;
};

class SandboxWorldApplier {
  public:
    explicit SandboxWorldApplier(World& world, SandboxCommandLimits limits = {})
        : world_(world), queue_(
                             limits, [this](std::uint64_t handle) { return owns(handle); },
                             [this](std::uint64_t typeId, std::uint32_t payloadBytes) {
                                 return validComponent(typeId, payloadBytes);
                             }) {}

    SandboxWorldApplier(const SandboxWorldApplier&) = delete;
    SandboxWorldApplier& operator=(const SandboxWorldApplier&) = delete;
    SandboxWorldApplier(SandboxWorldApplier&&) = delete;
    SandboxWorldApplier& operator=(SandboxWorldApplier&&) = delete;

    bool addComponentBinding(SandboxComponentBinding binding) {
        if (binding.typeId == 0 || binding.size == 0 || !binding.write || !binding.remove) {
            return false;
        }
        return bindings_.emplace(binding.typeId, std::move(binding)).second;
    }

    Result<void> enqueue(SandboxCommand command) { return queue_.push(std::move(command)); }

    SandboxApplyResult applyPending() {
        SandboxApplyResult result;
        std::vector<SandboxCommand> commands = queue_.drain();
        entt::registry* registry = &world_.registry();
        for (const SandboxCommand& command : commands) {
            switch (command.kind) {
            case SandboxCommandKind::CreateEntity: {
                const PersistentId id = world_.commands().create();
                const std::uint64_t handle = nextHandle_++;
                entities_.emplace(handle, id);
                result.created.push_back({handle, id});
                break;
            }
            case SandboxCommandKind::DestroyEntity: {
                const auto it = entities_.find(command.entity);
                if (it != entities_.end()) {
                    world_.commands().destroy(it->second);
                    entities_.erase(it);
                }
                break;
            }
            case SandboxCommandKind::AddComponent:
            case SandboxCommandKind::SetComponent: {
                const auto entityIt = entities_.find(command.entity);
                const auto bindingIt = bindings_.find(command.typeId);
                if (entityIt == entities_.end() || bindingIt == bindings_.end()) {
                    break;
                }
                std::vector<std::byte> payload = command.payload;
                SandboxComponentBinding binding = bindingIt->second;
                world_.commands().withComponent(
                    entityIt->second,
                    [registry, binding = std::move(binding), payload = std::move(payload)](
                        entt::entity entity) { binding.write(*registry, entity, payload); });
                break;
            }
            case SandboxCommandKind::RemoveComponent: {
                const auto entityIt = entities_.find(command.entity);
                const auto bindingIt = bindings_.find(command.typeId);
                if (entityIt == entities_.end() || bindingIt == bindings_.end()) {
                    break;
                }
                SandboxComponentBinding binding = bindingIt->second;
                world_.commands().withComponent(
                    entityIt->second,
                    [registry, binding = std::move(binding)](entt::entity entity) {
                        binding.remove(*registry, entity);
                    });
                break;
            }
            }
        }
        return result;
    }

    bool owns(std::uint64_t handle) const noexcept { return entities_.contains(handle); }

    std::size_t pending() const noexcept { return queue_.size(); }

    void clearPending() noexcept { queue_.clear(); }

    void releaseOwnedEntities() {
        for (const auto& [handle, id] : entities_) {
            (void)handle;
            if (world_.lookup(id) != entt::null) {
                world_.commands().destroy(id);
            }
        }
        entities_.clear();
    }

    std::vector<SandboxComponentState> captureSnapshot() const {
        std::vector<SandboxComponentState> states;
        const entt::registry& registry = world_.registry();
        for (const auto& [handle, id] : entities_) {
            const entt::entity entity = world_.lookup(id);
            if (entity == entt::null) {
                continue;
            }
            for (const auto& [typeId, binding] : bindings_) {
                if (!binding.read) {
                    continue;
                }
                SandboxComponentState state;
                state.entity = handle;
                state.typeId = typeId;
                state.data.resize(binding.size);
                if (binding.read(registry, entity,
                                 std::span<std::byte>(state.data.data(), state.data.size()))) {
                    states.push_back(std::move(state));
                }
            }
        }
        return states;
    }

    Result<void> applySnapshot(std::span<const SandboxComponentState> states) {
        for (const SandboxComponentState& state : states) {
            const auto entityIt = entities_.find(state.entity);
            const auto bindingIt = bindings_.find(state.typeId);
            if (entityIt == entities_.end() || bindingIt == bindings_.end() ||
                state.data.size() != bindingIt->second.size ||
                world_.lookup(entityIt->second) == entt::null) {
                return Result<void>::failure("sandbox component snapshot entry is not authorized");
            }
        }

        entt::registry* registry = &world_.registry();
        for (const SandboxComponentState& state : states) {
            const entt::entity entity = world_.lookup(entities_.at(state.entity));
            SandboxComponentBinding binding = bindings_.at(state.typeId);
            std::vector<std::byte> payload = state.data;
            world_.commands().withComponent(
                entity, [registry, binding = std::move(binding), payload = std::move(payload)](
                            entt::entity target) { binding.write(*registry, target, payload); });
        }
        return Result<void>::success();
    }

  private:
    bool validComponent(std::uint64_t typeId, std::uint32_t payloadBytes) const noexcept {
        const auto it = bindings_.find(typeId);
        if (it == bindings_.end()) {
            return false;
        }
        return payloadBytes == 0 || payloadBytes == it->second.size;
    }

    World& world_;
    std::unordered_map<std::uint64_t, SandboxComponentBinding> bindings_;
    std::unordered_map<std::uint64_t, PersistentId> entities_;
    SandboxCommandQueue queue_;
    std::uint64_t nextHandle_ = 1;
};

} // namespace hbn::plugin::sandbox
