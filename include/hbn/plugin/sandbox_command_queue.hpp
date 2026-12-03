#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <hbn/core/result.hpp>

namespace hbn::plugin::sandbox {

enum class SandboxCommandKind : std::uint16_t {
    CreateEntity = 1,
    DestroyEntity = 2,
    AddComponent = 3,
    RemoveComponent = 4,
    SetComponent = 5,
    LoadAsset = 6,
    ReleaseAsset = 7,
    RegisterAssetType = 8,
};

struct SandboxCommand {
    SandboxCommandKind kind = SandboxCommandKind::CreateEntity;
    std::uint64_t entity = 0;
    std::uint64_t typeId = 0;
    std::uint32_t flags = 0;
    std::vector<std::byte> payload;
};

struct SandboxCommandLimits {
    std::size_t maxCommands = 4096;
    std::size_t maxTotalBytes = 1024u * 1024u;
    std::size_t maxCommandBytes = 64u * 1024u;
};

class SandboxCommandQueue {
  public:
    using EntityValidator = std::function<bool(std::uint64_t)>;
    using ComponentValidator = std::function<bool(std::uint64_t, std::uint32_t)>;

    SandboxCommandQueue(SandboxCommandLimits limits = {}, EntityValidator entityValidator = {},
                        ComponentValidator componentValidator = {})
        : limits_(limits), entityValidator_(std::move(entityValidator)),
          componentValidator_(std::move(componentValidator)) {}

    void setValidators(EntityValidator entityValidator, ComponentValidator componentValidator) {
        entityValidator_ = std::move(entityValidator);
        componentValidator_ = std::move(componentValidator);
    }

    Result<void> push(SandboxCommand command) {
        if (!isKnownKind(command.kind)) {
            return Result<void>::failure("sandbox command has unknown kind");
        }
        if (commands_.size() >= limits_.maxCommands) {
            return Result<void>::failure("sandbox command queue is full");
        }
        if (command.payload.size() > limits_.maxCommandBytes) {
            return Result<void>::failure("sandbox command payload is too large");
        }
        if (bytes_ > limits_.maxTotalBytes ||
            command.payload.size() > limits_.maxTotalBytes - bytes_) {
            return Result<void>::failure("sandbox command byte budget exceeded");
        }

        switch (command.kind) {
        case SandboxCommandKind::CreateEntity:
            if (command.entity != 0 || command.typeId != 0 || !command.payload.empty()) {
                return Result<void>::failure("sandbox create entity command is malformed");
            }
            break;
        case SandboxCommandKind::DestroyEntity:
            if (command.entity == 0 || command.typeId != 0 || !command.payload.empty()) {
                return Result<void>::failure("sandbox destroy entity command is malformed");
            }
            if (!validEntity(command.entity)) {
                return Result<void>::failure("sandbox command entity is not authorized");
            }
            break;
        case SandboxCommandKind::AddComponent:
        case SandboxCommandKind::SetComponent:
            if (command.entity == 0 || command.typeId == 0 || command.payload.empty()) {
                return Result<void>::failure("sandbox component command is malformed");
            }
            if (!validEntity(command.entity)) {
                return Result<void>::failure("sandbox command entity is not authorized");
            }
            if (!validComponent(command.typeId, command.payload.size())) {
                return Result<void>::failure("sandbox command component is not authorized");
            }
            break;
        case SandboxCommandKind::RemoveComponent:
            if (command.entity == 0 || command.typeId == 0 || !command.payload.empty()) {
                return Result<void>::failure("sandbox remove component command is malformed");
            }
            if (!validEntity(command.entity)) {
                return Result<void>::failure("sandbox command entity is not authorized");
            }
            if (!validComponent(command.typeId, 0)) {
                return Result<void>::failure("sandbox command component is not authorized");
            }
            break;
        case SandboxCommandKind::LoadAsset:
            if (command.entity != 0 || command.typeId != 0 || command.payload.empty()) {
                return Result<void>::failure("sandbox load asset command is malformed");
            }
            break;
        case SandboxCommandKind::ReleaseAsset:
            if (command.entity == 0 || command.typeId != 0 || !command.payload.empty()) {
                return Result<void>::failure("sandbox release asset command is malformed");
            }
            break;
        case SandboxCommandKind::RegisterAssetType:
            if (command.entity != 0 || command.typeId != 0 || command.payload.empty()) {
                return Result<void>::failure("sandbox register asset type command is malformed");
            }
            break;
        }

        bytes_ += command.payload.size();
        commands_.push_back(std::move(command));
        return Result<void>::success();
    }

    std::vector<SandboxCommand> drain() {
        std::vector<SandboxCommand> result = std::move(commands_);
        commands_.clear();
        bytes_ = 0;
        return result;
    }

    void clear() noexcept {
        commands_.clear();
        bytes_ = 0;
    }

    std::size_t size() const noexcept { return commands_.size(); }
    std::size_t bytes() const noexcept { return bytes_; }
    const SandboxCommandLimits& limits() const noexcept { return limits_; }

  private:
    static bool isKnownKind(SandboxCommandKind kind) noexcept {
        switch (kind) {
        case SandboxCommandKind::CreateEntity:
        case SandboxCommandKind::DestroyEntity:
        case SandboxCommandKind::AddComponent:
        case SandboxCommandKind::RemoveComponent:
        case SandboxCommandKind::SetComponent:
        case SandboxCommandKind::LoadAsset:
        case SandboxCommandKind::ReleaseAsset:
        case SandboxCommandKind::RegisterAssetType:
            return true;
        }
        return false;
    }

    bool validEntity(std::uint64_t entity) const {
        return entityValidator_ && entityValidator_(entity);
    }

    bool validComponent(std::uint64_t typeId, std::size_t payloadBytes) const {
        if (!componentValidator_) {
            return false;
        }
        if (payloadBytes > static_cast<std::size_t>(UINT32_MAX)) {
            return false;
        }
        return componentValidator_(typeId, static_cast<std::uint32_t>(payloadBytes));
    }

    SandboxCommandLimits limits_;
    EntityValidator entityValidator_;
    ComponentValidator componentValidator_;
    std::vector<SandboxCommand> commands_;
    std::size_t bytes_ = 0;
};

} // namespace hbn::plugin::sandbox
