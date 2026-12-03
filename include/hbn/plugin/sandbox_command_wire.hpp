#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include <hbn/core/result.hpp>
#include <hbn/plugin/sandbox_command_queue.hpp>
#include <hbn/plugin/sandbox_ipc.hpp>

namespace hbn::plugin::sandbox {

inline constexpr std::uint32_t kSandboxCommandMagic = 0x4d4d4f43u;
inline constexpr std::uint16_t kSandboxCommandVersion = 1;
inline constexpr std::size_t kSandboxCommandHeaderBytes = 32;
inline constexpr std::size_t kSandboxCommandAckBytes = 24;

enum class SandboxCommandStatus : std::uint32_t {
    Ok = 0,
    Malformed = 1,
    Rejected = 2,
    InternalError = 3,
};

struct SandboxCommandAck {
    std::uint64_t commandSequence = 0;
    SandboxCommandStatus status = SandboxCommandStatus::Ok;
    std::uint32_t flags = 0;
    std::uint64_t entity = 0;
};

inline bool isKnownSandboxCommandKind(SandboxCommandKind kind) noexcept {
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

inline Result<std::vector<std::byte>> encodeSandboxCommand(const SandboxCommand& command) {
    if (command.payload.size() > kIpcMaxPayloadBytes) {
        return Result<std::vector<std::byte>>::failure("sandbox command payload too large");
    }
    std::vector<std::byte> output(kSandboxCommandHeaderBytes + command.payload.size());
    detail::writeU32(output.data(), kSandboxCommandMagic);
    detail::writeU16(output.data() + 4, kSandboxCommandVersion);
    detail::writeU16(output.data() + 6, static_cast<std::uint16_t>(command.kind));
    detail::writeU32(output.data() + 8, command.flags);
    detail::writeU64(output.data() + 12, command.entity);
    detail::writeU64(output.data() + 20, command.typeId);
    detail::writeU32(output.data() + 28, static_cast<std::uint32_t>(command.payload.size()));
    std::copy(command.payload.begin(), command.payload.end(),
              output.begin() + static_cast<std::ptrdiff_t>(kSandboxCommandHeaderBytes));
    return Result<std::vector<std::byte>>::success(std::move(output));
}

inline Result<SandboxCommand> decodeSandboxCommand(std::span<const std::byte> payload) {
    if (payload.size() < kSandboxCommandHeaderBytes) {
        return Result<SandboxCommand>::failure("sandbox command is truncated");
    }
    if (detail::readU32(payload.data()) != kSandboxCommandMagic) {
        return Result<SandboxCommand>::failure("sandbox command has bad magic");
    }
    if (detail::readU16(payload.data() + 4) != kSandboxCommandVersion) {
        return Result<SandboxCommand>::failure("sandbox command has unsupported version");
    }
    const std::uint32_t payloadBytes = detail::readU32(payload.data() + 28);
    if (payloadBytes > kIpcMaxPayloadBytes ||
        payload.size() != kSandboxCommandHeaderBytes + payloadBytes) {
        return Result<SandboxCommand>::failure("sandbox command has invalid payload size");
    }

    SandboxCommand command;
    command.kind = static_cast<SandboxCommandKind>(detail::readU16(payload.data() + 6));
    if (!isKnownSandboxCommandKind(command.kind)) {
        return Result<SandboxCommand>::failure("sandbox command has unknown kind");
    }
    command.flags = detail::readU32(payload.data() + 8);
    command.entity = detail::readU64(payload.data() + 12);
    command.typeId = detail::readU64(payload.data() + 20);
    command.payload.assign(
        payload.begin() + static_cast<std::ptrdiff_t>(kSandboxCommandHeaderBytes), payload.end());
    return Result<SandboxCommand>::success(std::move(command));
}

inline Result<std::vector<std::byte>> encodeSandboxCommandAck(const SandboxCommandAck& ack) {
    std::vector<std::byte> output(kSandboxCommandAckBytes);
    detail::writeU64(output.data(), ack.commandSequence);
    detail::writeU32(output.data() + 8, static_cast<std::uint32_t>(ack.status));
    detail::writeU32(output.data() + 12, ack.flags);
    detail::writeU64(output.data() + 16, ack.entity);
    return Result<std::vector<std::byte>>::success(std::move(output));
}

inline Result<SandboxCommandAck> decodeSandboxCommandAck(std::span<const std::byte> payload) {
    if (payload.size() != kSandboxCommandAckBytes) {
        return Result<SandboxCommandAck>::failure("sandbox command ack has invalid size");
    }
    SandboxCommandAck ack;
    ack.commandSequence = detail::readU64(payload.data());
    ack.status = static_cast<SandboxCommandStatus>(detail::readU32(payload.data() + 8));
    ack.flags = detail::readU32(payload.data() + 12);
    ack.entity = detail::readU64(payload.data() + 16);
    return Result<SandboxCommandAck>::success(ack);
}

} // namespace hbn::plugin::sandbox
