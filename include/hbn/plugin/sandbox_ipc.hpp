#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <hbn/core/result.hpp>

namespace hbn::plugin::sandbox {

inline constexpr std::uint32_t kIpcMagic = 0x31435049u;
inline constexpr std::uint16_t kIpcVersion = 1;
inline constexpr std::size_t kIpcHeaderBytes = 32;
inline constexpr std::uint32_t kIpcMaxPayloadBytes = 16u * 1024u * 1024u;

enum class IpcMessageType : std::uint16_t {
    Hello = 1,
    Attach = 2,
    BeginFrame = 3,
    EndFrame = 4,
    Command = 5,
    Log = 6,
    AssetRequest = 7,
    Stop = 8,
    Heartbeat = 9,
    Ack = 10,
    Error = 11,
};

struct IpcFrameHeader {
    std::uint32_t magic = kIpcMagic;
    std::uint16_t version = kIpcVersion;
    IpcMessageType type = IpcMessageType::Hello;
    std::uint32_t flags = 0;
    std::uint64_t sequence = 0;
    std::uint32_t payloadBytes = 0;
    std::uint32_t checksum = 0;
};

struct IpcFrame {
    IpcFrameHeader header;
    std::vector<std::byte> payload;
};

struct IpcDecodedFrame {
    IpcFrame frame;
    std::size_t consumedBytes = 0;
};

inline constexpr std::size_t kSandboxHelloBytes = 32;
inline constexpr std::uint32_t kSandboxProtocolVersion = 1;

enum class SandboxHelloStatus : std::uint32_t {
    Ok = 0,
    ProtocolMismatch = 1,
    AbiMismatch = 2,
    HashMismatch = 3,
    InternalError = 4,
};

struct SandboxHello {
    std::uint32_t protocolVersion = kSandboxProtocolVersion;
    std::uint32_t abiVersion = 0;
    std::uint64_t sessionId = 0;
    std::uint64_t pluginHash = 0;
    std::uint32_t processId = 0;
    SandboxHelloStatus status = SandboxHelloStatus::Ok;
};

struct SandboxHandshakeExpectation {
    std::uint32_t protocolVersion = kSandboxProtocolVersion;
    std::uint32_t abiVersion = 0;
    std::uint64_t sessionId = 0;
    std::uint64_t pluginHash = 0;
    std::uint32_t processId = 0;
};

namespace detail {

inline std::uint32_t checksum(std::span<const std::byte> payload) noexcept {
    std::uint32_t hash = 2166136261u;
    for (const std::byte value : payload) {
        hash ^= std::to_integer<std::uint8_t>(value);
        hash *= 16777619u;
    }
    return hash;
}

inline void writeU16(std::byte* output, std::uint16_t value) noexcept {
    output[0] = static_cast<std::byte>(value & 0xffu);
    output[1] = static_cast<std::byte>((value >> 8u) & 0xffu);
}

inline void writeU32(std::byte* output, std::uint32_t value) noexcept {
    output[0] = static_cast<std::byte>(value & 0xffu);
    output[1] = static_cast<std::byte>((value >> 8u) & 0xffu);
    output[2] = static_cast<std::byte>((value >> 16u) & 0xffu);
    output[3] = static_cast<std::byte>((value >> 24u) & 0xffu);
}

inline void writeU64(std::byte* output, std::uint64_t value) noexcept {
    for (std::size_t index = 0; index < 8; ++index) {
        output[index] = static_cast<std::byte>((value >> (index * 8u)) & 0xffu);
    }
}

inline std::uint16_t readU16(const std::byte* input) noexcept {
    return static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(input[0])) |
           static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(input[1]) << 8u);
}

inline std::uint32_t readU32(const std::byte* input) noexcept {
    return static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(input[0])) |
           static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(input[1]) << 8u) |
           static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(input[2]) << 16u) |
           static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(input[3]) << 24u);
}

inline std::uint64_t readU64(const std::byte* input) noexcept {
    std::uint64_t value = 0;
    for (std::size_t index = 0; index < 8; ++index) {
        value |= static_cast<std::uint64_t>(std::to_integer<std::uint8_t>(input[index]))
                 << (index * 8u);
    }
    return value;
}

} // namespace detail

inline Result<std::vector<std::byte>> encodeFrame(IpcMessageType type, std::uint64_t sequence,
                                                  std::uint32_t flags,
                                                  std::span<const std::byte> payload) {
    if (payload.size() > kIpcMaxPayloadBytes) {
        return Result<std::vector<std::byte>>::failure("sandbox ipc payload too large");
    }
    std::vector<std::byte> output(kIpcHeaderBytes + payload.size());
    detail::writeU32(output.data(), kIpcMagic);
    detail::writeU16(output.data() + 4, kIpcVersion);
    detail::writeU16(output.data() + 6, static_cast<std::uint16_t>(type));
    detail::writeU32(output.data() + 8, flags);
    detail::writeU64(output.data() + 12, sequence);
    detail::writeU32(output.data() + 20, static_cast<std::uint32_t>(payload.size()));
    detail::writeU32(output.data() + 24, detail::checksum(payload));
    detail::writeU32(output.data() + 28, 0);
    std::copy(payload.begin(), payload.end(),
              output.begin() + static_cast<std::ptrdiff_t>(kIpcHeaderBytes));
    return Result<std::vector<std::byte>>::success(std::move(output));
}

inline Result<IpcDecodedFrame> decodeFrame(std::span<const std::byte> bytes) {
    if (bytes.size() < kIpcHeaderBytes) {
        return Result<IpcDecodedFrame>::failure("sandbox ipc truncated header");
    }
    IpcFrameHeader header;
    header.magic = detail::readU32(bytes.data());
    header.version = detail::readU16(bytes.data() + 4);
    header.type = static_cast<IpcMessageType>(detail::readU16(bytes.data() + 6));
    header.flags = detail::readU32(bytes.data() + 8);
    header.sequence = detail::readU64(bytes.data() + 12);
    header.payloadBytes = detail::readU32(bytes.data() + 20);
    header.checksum = detail::readU32(bytes.data() + 24);

    if (header.magic != kIpcMagic) {
        return Result<IpcDecodedFrame>::failure("sandbox ipc bad magic");
    }
    if (header.version != kIpcVersion) {
        return Result<IpcDecodedFrame>::failure("sandbox ipc unsupported version");
    }
    if (header.payloadBytes > kIpcMaxPayloadBytes) {
        return Result<IpcDecodedFrame>::failure("sandbox ipc payload too large");
    }

    const std::size_t totalBytes = kIpcHeaderBytes + static_cast<std::size_t>(header.payloadBytes);
    if (bytes.size() < totalBytes) {
        return Result<IpcDecodedFrame>::failure("sandbox ipc truncated payload");
    }
    const std::span<const std::byte> payload = bytes.subspan(kIpcHeaderBytes, header.payloadBytes);
    if (detail::checksum(payload) != header.checksum) {
        return Result<IpcDecodedFrame>::failure("sandbox ipc checksum mismatch");
    }

    IpcDecodedFrame decoded;
    decoded.frame.header = header;
    decoded.frame.payload.assign(payload.begin(), payload.end());
    decoded.consumedBytes = totalBytes;
    return Result<IpcDecodedFrame>::success(std::move(decoded));
}

class IpcFrameStreamDecoder {
  public:
    Result<void> append(std::span<const std::byte> bytes) {
        if (buffer_.size() > kIpcHeaderBytes + kIpcMaxPayloadBytes ||
            bytes.size() > kIpcHeaderBytes + kIpcMaxPayloadBytes - buffer_.size()) {
            return Result<void>::failure("sandbox ipc stream buffer is full");
        }
        buffer_.insert(buffer_.end(), bytes.begin(), bytes.end());
        return Result<void>::success();
    }

    Result<std::optional<IpcDecodedFrame>> next() {
        if (buffer_.size() < kIpcHeaderBytes) {
            return Result<std::optional<IpcDecodedFrame>>::success(std::nullopt);
        }
        if (detail::readU32(buffer_.data()) != kIpcMagic) {
            return Result<std::optional<IpcDecodedFrame>>::failure("sandbox ipc bad magic");
        }
        if (detail::readU16(buffer_.data() + 4) != kIpcVersion) {
            return Result<std::optional<IpcDecodedFrame>>::failure(
                "sandbox ipc unsupported version");
        }
        const std::uint32_t payloadBytes = detail::readU32(buffer_.data() + 20);
        if (payloadBytes > kIpcMaxPayloadBytes) {
            return Result<std::optional<IpcDecodedFrame>>::failure("sandbox ipc payload too large");
        }
        const std::size_t totalBytes = kIpcHeaderBytes + static_cast<std::size_t>(payloadBytes);
        if (buffer_.size() < totalBytes) {
            return Result<std::optional<IpcDecodedFrame>>::success(std::nullopt);
        }
        Result<IpcDecodedFrame> decoded =
            decodeFrame(std::span<const std::byte>(buffer_.data(), totalBytes));
        if (!decoded.hasValue()) {
            return Result<std::optional<IpcDecodedFrame>>::failure(decoded.error());
        }
        std::optional<IpcDecodedFrame> frame(std::move(decoded.value()));
        buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(totalBytes));
        return Result<std::optional<IpcDecodedFrame>>::success(std::move(frame));
    }

    void clear() noexcept { buffer_.clear(); }
    std::size_t bufferedBytes() const noexcept { return buffer_.size(); }

  private:
    std::vector<std::byte> buffer_;
};

inline Result<std::vector<std::byte>> encodeSandboxHello(const SandboxHello& hello) {
    std::vector<std::byte> output(kSandboxHelloBytes);
    detail::writeU32(output.data(), hello.protocolVersion);
    detail::writeU32(output.data() + 4, hello.abiVersion);
    detail::writeU64(output.data() + 8, hello.sessionId);
    detail::writeU64(output.data() + 16, hello.pluginHash);
    detail::writeU32(output.data() + 24, hello.processId);
    detail::writeU32(output.data() + 28, static_cast<std::uint32_t>(hello.status));
    return Result<std::vector<std::byte>>::success(std::move(output));
}

inline Result<SandboxHello> decodeSandboxHello(std::span<const std::byte> payload) {
    if (payload.size() != kSandboxHelloBytes) {
        return Result<SandboxHello>::failure("sandbox hello has invalid size");
    }
    SandboxHello hello;
    hello.protocolVersion = detail::readU32(payload.data());
    hello.abiVersion = detail::readU32(payload.data() + 4);
    hello.sessionId = detail::readU64(payload.data() + 8);
    hello.pluginHash = detail::readU64(payload.data() + 16);
    hello.processId = detail::readU32(payload.data() + 24);
    hello.status = static_cast<SandboxHelloStatus>(detail::readU32(payload.data() + 28));
    return Result<SandboxHello>::success(hello);
}

inline Result<void> validateSandboxHello(const SandboxHello& hello,
                                         const SandboxHandshakeExpectation& expected) {
    if (hello.protocolVersion != expected.protocolVersion) {
        return Result<void>::failure("sandbox hello protocol mismatch");
    }
    if (hello.abiVersion != expected.abiVersion) {
        return Result<void>::failure("sandbox hello abi mismatch");
    }
    if (hello.sessionId != expected.sessionId) {
        return Result<void>::failure("sandbox hello session mismatch");
    }
    if (hello.pluginHash != expected.pluginHash) {
        return Result<void>::failure("sandbox hello hash mismatch");
    }
    if (expected.processId != 0 && hello.processId != expected.processId) {
        return Result<void>::failure("sandbox hello process mismatch");
    }
    if (hello.status != SandboxHelloStatus::Ok) {
        return Result<void>::failure("sandbox hello status is not ok");
    }
    return Result<void>::success();
}

} // namespace hbn::plugin::sandbox
