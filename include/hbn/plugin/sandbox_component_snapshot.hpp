#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <set>
#include <span>
#include <utility>
#include <vector>

#include <hbn/core/result.hpp>
#include <hbn/plugin/sandbox_ipc.hpp>

namespace hbn::plugin::sandbox {

inline constexpr std::uint32_t kSandboxComponentSnapshotMagic = 0x534d4f43u;
inline constexpr std::uint16_t kSandboxComponentSnapshotVersion = 1;
inline constexpr std::size_t kSandboxComponentSnapshotHeaderBytes = 16;
inline constexpr std::size_t kSandboxComponentSnapshotEntryBytes = 24;
inline constexpr std::uint32_t kSandboxComponentSnapshotMaxEntries = 4096;
inline constexpr std::uint32_t kSandboxComponentSnapshotMaxBytes = 16u * 1024u * 1024u;

struct SandboxComponentState {
    std::uint64_t entity = 0;
    std::uint64_t typeId = 0;
    std::vector<std::byte> data;
};

inline Result<std::vector<std::byte>>
encodeSandboxComponentSnapshot(std::span<const SandboxComponentState> states) {
    if (states.size() > kSandboxComponentSnapshotMaxEntries) {
        return Result<std::vector<std::byte>>::failure(
            "sandbox component snapshot has too many entries");
    }

    std::size_t totalBytes =
        kSandboxComponentSnapshotHeaderBytes + states.size() * kSandboxComponentSnapshotEntryBytes;
    for (const SandboxComponentState& state : states) {
        if (state.entity == 0 || state.typeId == 0 || state.data.empty() ||
            state.data.size() > UINT32_MAX) {
            return Result<std::vector<std::byte>>::failure(
                "sandbox component snapshot entry is invalid");
        }
        if (state.data.size() > kSandboxComponentSnapshotMaxBytes - totalBytes) {
            return Result<std::vector<std::byte>>::failure(
                "sandbox component snapshot is too large");
        }
        totalBytes += state.data.size();
    }

    std::vector<std::byte> output(totalBytes);
    detail::writeU32(output.data(), kSandboxComponentSnapshotMagic);
    detail::writeU16(output.data() + 4, kSandboxComponentSnapshotVersion);
    detail::writeU16(output.data() + 6, 0);
    detail::writeU32(output.data() + 8, static_cast<std::uint32_t>(states.size()));
    detail::writeU32(output.data() + 12, static_cast<std::uint32_t>(totalBytes));

    std::size_t entryOffset = kSandboxComponentSnapshotHeaderBytes;
    std::size_t dataOffset =
        kSandboxComponentSnapshotHeaderBytes + states.size() * kSandboxComponentSnapshotEntryBytes;
    for (const SandboxComponentState& state : states) {
        detail::writeU64(output.data() + entryOffset, state.entity);
        detail::writeU64(output.data() + entryOffset + 8, state.typeId);
        detail::writeU32(output.data() + entryOffset + 16,
                         static_cast<std::uint32_t>(state.data.size()));
        detail::writeU32(output.data() + entryOffset + 20, 0);
        std::copy(state.data.begin(), state.data.end(),
                  output.begin() + static_cast<std::ptrdiff_t>(dataOffset));
        entryOffset += kSandboxComponentSnapshotEntryBytes;
        dataOffset += state.data.size();
    }
    return Result<std::vector<std::byte>>::success(std::move(output));
}

inline Result<std::vector<SandboxComponentState>>
decodeSandboxComponentSnapshot(std::span<const std::byte> bytes) {
    if (bytes.size() < kSandboxComponentSnapshotHeaderBytes) {
        return Result<std::vector<SandboxComponentState>>::failure(
            "sandbox component snapshot is truncated");
    }
    if (detail::readU32(bytes.data()) != kSandboxComponentSnapshotMagic) {
        return Result<std::vector<SandboxComponentState>>::failure(
            "sandbox component snapshot has bad magic");
    }
    if (detail::readU16(bytes.data() + 4) != kSandboxComponentSnapshotVersion ||
        detail::readU16(bytes.data() + 6) != 0) {
        return Result<std::vector<SandboxComponentState>>::failure(
            "sandbox component snapshot has unsupported version");
    }

    const std::uint32_t count = detail::readU32(bytes.data() + 8);
    const std::uint32_t totalBytes = detail::readU32(bytes.data() + 12);
    if (count > kSandboxComponentSnapshotMaxEntries || totalBytes != bytes.size() ||
        totalBytes <
            kSandboxComponentSnapshotHeaderBytes + count * kSandboxComponentSnapshotEntryBytes) {
        return Result<std::vector<SandboxComponentState>>::failure(
            "sandbox component snapshot header is invalid");
    }

    const std::size_t entryBytes =
        kSandboxComponentSnapshotHeaderBytes + count * kSandboxComponentSnapshotEntryBytes;
    std::size_t dataOffset = entryBytes;
    std::set<std::pair<std::uint64_t, std::uint64_t>> seen;
    std::vector<SandboxComponentState> states;
    states.reserve(count);
    for (std::uint32_t index = 0; index < count; ++index) {
        const std::size_t entryOffset =
            kSandboxComponentSnapshotHeaderBytes + index * kSandboxComponentSnapshotEntryBytes;
        const std::uint64_t entity = detail::readU64(bytes.data() + entryOffset);
        const std::uint64_t typeId = detail::readU64(bytes.data() + entryOffset + 8);
        const std::uint32_t dataBytes = detail::readU32(bytes.data() + entryOffset + 16);
        const std::uint32_t flags = detail::readU32(bytes.data() + entryOffset + 20);
        if (entity == 0 || typeId == 0 || dataBytes == 0 || flags != 0 ||
            dataBytes > totalBytes - dataOffset || !seen.emplace(entity, typeId).second) {
            return Result<std::vector<SandboxComponentState>>::failure(
                "sandbox component snapshot entry is invalid");
        }

        SandboxComponentState state;
        state.entity = entity;
        state.typeId = typeId;
        state.data.assign(bytes.begin() + static_cast<std::ptrdiff_t>(dataOffset),
                          bytes.begin() + static_cast<std::ptrdiff_t>(dataOffset + dataBytes));
        dataOffset += dataBytes;
        states.push_back(std::move(state));
    }
    if (dataOffset != bytes.size()) {
        return Result<std::vector<SandboxComponentState>>::failure(
            "sandbox component snapshot has trailing bytes");
    }
    return Result<std::vector<SandboxComponentState>>::success(std::move(states));
}

} // namespace hbn::plugin::sandbox
