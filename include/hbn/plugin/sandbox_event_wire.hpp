#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <hbn/core/result.hpp>
#include <hbn/plugin/sandbox_ipc.hpp>

namespace hbn::plugin::sandbox {

inline constexpr std::uint32_t kSandboxEventMagic = 0x544e5645u;
inline constexpr std::uint16_t kSandboxEventVersion = 1;
inline constexpr std::size_t kSandboxEventHeaderBytes = 12;
inline constexpr std::size_t kSandboxLogMaxCategoryBytes = 128;
inline constexpr std::size_t kSandboxLogMaxMessageBytes = 4096;
inline constexpr std::size_t kSandboxReasonMaxBytes = 1024;

enum class SandboxEventKind : std::uint16_t {
    Log = 1,
    Heartbeat = 2,
    Stop = 3,
    Error = 4,
};

enum class SandboxLogLevel : std::uint32_t {
    Trace = 0,
    Debug = 1,
    Info = 2,
    Warn = 3,
    Error = 4,
    Fatal = 5,
};

struct SandboxLogEvent {
    SandboxLogLevel level = SandboxLogLevel::Info;
    std::string category;
    std::string message;
};

struct SandboxHeartbeatEvent {
    std::uint64_t tick = 0;
    std::uint64_t frame = 0;
};

struct SandboxStopEvent {
    std::uint32_t code = 0;
    std::string reason;
};

struct SandboxErrorEvent {
    std::uint32_t code = 0;
    std::string message;
};

using SandboxEvent =
    std::variant<SandboxLogEvent, SandboxHeartbeatEvent, SandboxStopEvent, SandboxErrorEvent>;

inline bool isKnownSandboxEventKind(SandboxEventKind kind) noexcept {
    switch (kind) {
    case SandboxEventKind::Log:
    case SandboxEventKind::Heartbeat:
    case SandboxEventKind::Stop:
    case SandboxEventKind::Error:
        return true;
    }
    return false;
}

inline IpcMessageType sandboxEventMessageType(SandboxEventKind kind) noexcept {
    switch (kind) {
    case SandboxEventKind::Log:
        return IpcMessageType::Log;
    case SandboxEventKind::Heartbeat:
        return IpcMessageType::Heartbeat;
    case SandboxEventKind::Stop:
        return IpcMessageType::Stop;
    case SandboxEventKind::Error:
        return IpcMessageType::Error;
    }
    return IpcMessageType::Log;
}

inline bool isSandboxEventMessageType(IpcMessageType type) noexcept {
    switch (type) {
    case IpcMessageType::Log:
    case IpcMessageType::Heartbeat:
    case IpcMessageType::Stop:
    case IpcMessageType::Error:
        return true;
    default:
        return false;
    }
}

inline Result<void> encodeSandboxEventBody(const SandboxLogEvent& event,
                                           std::vector<std::byte>& body) {
    if (event.category.size() > kSandboxLogMaxCategoryBytes ||
        event.message.size() > kSandboxLogMaxMessageBytes) {
        return Result<void>::failure("sandbox log event is too large");
    }
    if (event.level > SandboxLogLevel::Fatal) {
        return Result<void>::failure("sandbox log level is invalid");
    }
    body.resize(kSandboxEventHeaderBytes + 12 + event.category.size() + event.message.size());
    detail::writeU16(body.data() + 6, static_cast<std::uint16_t>(SandboxEventKind::Log));
    detail::writeU32(body.data() + 8,
                     static_cast<std::uint32_t>(12 + event.category.size() + event.message.size()));
    detail::writeU32(body.data() + kSandboxEventHeaderBytes,
                     static_cast<std::uint32_t>(event.level));
    detail::writeU16(body.data() + kSandboxEventHeaderBytes + 4,
                     static_cast<std::uint16_t>(event.category.size()));
    detail::writeU16(body.data() + kSandboxEventHeaderBytes + 6, 0);
    detail::writeU32(body.data() + kSandboxEventHeaderBytes + 8,
                     static_cast<std::uint32_t>(event.message.size()));
    std::copy_n(reinterpret_cast<const std::byte*>(event.category.data()), event.category.size(),
                body.begin() + static_cast<std::ptrdiff_t>(kSandboxEventHeaderBytes + 12));
    std::copy_n(reinterpret_cast<const std::byte*>(event.message.data()), event.message.size(),
                body.begin() + static_cast<std::ptrdiff_t>(kSandboxEventHeaderBytes + 12 +
                                                           event.category.size()));
    return Result<void>::success();
}

inline Result<void> encodeSandboxEventBody(const SandboxHeartbeatEvent& event,
                                           std::vector<std::byte>& body) {
    body.resize(kSandboxEventHeaderBytes + 16);
    detail::writeU16(body.data() + 6, static_cast<std::uint16_t>(SandboxEventKind::Heartbeat));
    detail::writeU32(body.data() + 8, 16);
    detail::writeU64(body.data() + kSandboxEventHeaderBytes, event.tick);
    detail::writeU64(body.data() + kSandboxEventHeaderBytes + 8, event.frame);
    return Result<void>::success();
}

inline Result<void> encodeSandboxEventBody(const SandboxStopEvent& event,
                                           std::vector<std::byte>& body) {
    if (event.reason.size() > kSandboxReasonMaxBytes) {
        return Result<void>::failure("sandbox stop reason is too large");
    }
    body.resize(kSandboxEventHeaderBytes + 8 + event.reason.size());
    detail::writeU16(body.data() + 6, static_cast<std::uint16_t>(SandboxEventKind::Stop));
    detail::writeU32(body.data() + 8, static_cast<std::uint32_t>(8 + event.reason.size()));
    detail::writeU32(body.data() + kSandboxEventHeaderBytes, event.code);
    detail::writeU16(body.data() + kSandboxEventHeaderBytes + 4,
                     static_cast<std::uint16_t>(event.reason.size()));
    detail::writeU16(body.data() + kSandboxEventHeaderBytes + 6, 0);
    std::copy_n(reinterpret_cast<const std::byte*>(event.reason.data()), event.reason.size(),
                body.begin() + static_cast<std::ptrdiff_t>(kSandboxEventHeaderBytes + 8));
    return Result<void>::success();
}

inline Result<void> encodeSandboxEventBody(const SandboxErrorEvent& event,
                                           std::vector<std::byte>& body) {
    if (event.message.size() > kSandboxReasonMaxBytes) {
        return Result<void>::failure("sandbox error message is too large");
    }
    body.resize(kSandboxEventHeaderBytes + 8 + event.message.size());
    detail::writeU16(body.data() + 6, static_cast<std::uint16_t>(SandboxEventKind::Error));
    detail::writeU32(body.data() + 8, static_cast<std::uint32_t>(8 + event.message.size()));
    detail::writeU32(body.data() + kSandboxEventHeaderBytes, event.code);
    detail::writeU16(body.data() + kSandboxEventHeaderBytes + 4,
                     static_cast<std::uint16_t>(event.message.size()));
    detail::writeU16(body.data() + kSandboxEventHeaderBytes + 6, 0);
    std::copy_n(reinterpret_cast<const std::byte*>(event.message.data()), event.message.size(),
                body.begin() + static_cast<std::ptrdiff_t>(kSandboxEventHeaderBytes + 8));
    return Result<void>::success();
}

inline Result<std::vector<std::byte>> encodeSandboxEvent(const SandboxEvent& event) {
    std::vector<std::byte> body;
    const Result<void> encoded = std::visit(
        [&body](const auto& value) { return encodeSandboxEventBody(value, body); }, event);
    if (!encoded.hasValue()) {
        return Result<std::vector<std::byte>>::failure(encoded.error());
    }
    detail::writeU32(body.data(), kSandboxEventMagic);
    detail::writeU16(body.data() + 4, kSandboxEventVersion);
    if (body.size() - kSandboxEventHeaderBytes > kIpcMaxPayloadBytes) {
        return Result<std::vector<std::byte>>::failure("sandbox event payload is too large");
    }
    return Result<std::vector<std::byte>>::success(std::move(body));
}

inline Result<std::vector<std::byte>>
encodeSandboxEventFrame(const SandboxEvent& event, std::uint64_t sequence, std::uint32_t flags) {
    const auto kind = std::visit(
        [](const auto& value) -> SandboxEventKind {
            using T = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<T, SandboxLogEvent>) {
                return SandboxEventKind::Log;
            } else if constexpr (std::is_same_v<T, SandboxHeartbeatEvent>) {
                return SandboxEventKind::Heartbeat;
            } else if constexpr (std::is_same_v<T, SandboxStopEvent>) {
                return SandboxEventKind::Stop;
            } else {
                return SandboxEventKind::Error;
            }
        },
        event);
    const Result<std::vector<std::byte>> payload = encodeSandboxEvent(event);
    if (!payload.hasValue()) {
        return Result<std::vector<std::byte>>::failure(payload.error());
    }
    return encodeFrame(sandboxEventMessageType(kind), sequence, flags,
                       std::span<const std::byte>(payload.value()));
}

inline Result<SandboxEvent> decodeSandboxEvent(std::span<const std::byte> payload) {
    if (payload.size() < kSandboxEventHeaderBytes) {
        return Result<SandboxEvent>::failure("sandbox event is truncated");
    }
    if (detail::readU32(payload.data()) != kSandboxEventMagic) {
        return Result<SandboxEvent>::failure("sandbox event has bad magic");
    }
    if (detail::readU16(payload.data() + 4) != kSandboxEventVersion) {
        return Result<SandboxEvent>::failure("sandbox event has unsupported version");
    }
    const auto kind = static_cast<SandboxEventKind>(detail::readU16(payload.data() + 6));
    if (!isKnownSandboxEventKind(kind)) {
        return Result<SandboxEvent>::failure("sandbox event has unknown kind");
    }
    const std::uint32_t bodyBytes = detail::readU32(payload.data() + 8);
    if (payload.size() != kSandboxEventHeaderBytes + bodyBytes) {
        return Result<SandboxEvent>::failure("sandbox event has invalid payload size");
    }
    const std::span<const std::byte> body = payload.subspan(kSandboxEventHeaderBytes);

    switch (kind) {
    case SandboxEventKind::Log: {
        if (body.size() < 12) {
            return Result<SandboxEvent>::failure("sandbox log event is truncated");
        }
        const auto level = static_cast<SandboxLogLevel>(detail::readU32(body.data()));
        if (level > SandboxLogLevel::Fatal) {
            return Result<SandboxEvent>::failure("sandbox log level is invalid");
        }
        const std::size_t categoryBytes = detail::readU16(body.data() + 4);
        const std::size_t messageBytes = detail::readU32(body.data() + 8);
        if (categoryBytes > kSandboxLogMaxCategoryBytes ||
            messageBytes > kSandboxLogMaxMessageBytes ||
            body.size() != 12 + categoryBytes + messageBytes) {
            return Result<SandboxEvent>::failure("sandbox log event has invalid string sizes");
        }
        SandboxLogEvent event;
        event.level = level;
        event.category.assign(reinterpret_cast<const char*>(body.data() + 12), categoryBytes);
        event.message.assign(reinterpret_cast<const char*>(body.data() + 12 + categoryBytes),
                             messageBytes);
        return Result<SandboxEvent>::success(SandboxEvent(std::move(event)));
    }
    case SandboxEventKind::Heartbeat: {
        if (body.size() != 16) {
            return Result<SandboxEvent>::failure("sandbox heartbeat has invalid size");
        }
        SandboxHeartbeatEvent event;
        event.tick = detail::readU64(body.data());
        event.frame = detail::readU64(body.data() + 8);
        return Result<SandboxEvent>::success(SandboxEvent(event));
    }
    case SandboxEventKind::Stop:
    case SandboxEventKind::Error: {
        if (body.size() < 8) {
            return Result<SandboxEvent>::failure("sandbox event reason is truncated");
        }
        const std::size_t reasonBytes = detail::readU16(body.data() + 4);
        if (reasonBytes > kSandboxReasonMaxBytes || body.size() != 8 + reasonBytes) {
            return Result<SandboxEvent>::failure("sandbox event has invalid string size");
        }
        const std::uint32_t code = detail::readU32(body.data());
        std::string text(reinterpret_cast<const char*>(body.data() + 8), reasonBytes);
        if (kind == SandboxEventKind::Stop) {
            return Result<SandboxEvent>::success(
                SandboxEvent(SandboxStopEvent{code, std::move(text)}));
        }
        return Result<SandboxEvent>::success(
            SandboxEvent(SandboxErrorEvent{code, std::move(text)}));
    }
    }
    return Result<SandboxEvent>::failure("sandbox event has unknown kind");
}

inline Result<SandboxEvent> decodeSandboxEventFrame(const IpcFrame& frame) {
    if (!isSandboxEventMessageType(frame.header.type)) {
        return Result<SandboxEvent>::failure("sandbox frame is not an event");
    }
    const Result<SandboxEvent> decoded = decodeSandboxEvent(frame.payload);
    if (!decoded.hasValue()) {
        return decoded;
    }
    const SandboxEventKind kind = std::visit(
        [](const auto& value) -> SandboxEventKind {
            using T = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<T, SandboxLogEvent>) {
                return SandboxEventKind::Log;
            } else if constexpr (std::is_same_v<T, SandboxHeartbeatEvent>) {
                return SandboxEventKind::Heartbeat;
            } else if constexpr (std::is_same_v<T, SandboxStopEvent>) {
                return SandboxEventKind::Stop;
            } else {
                return SandboxEventKind::Error;
            }
        },
        decoded.value());
    if (sandboxEventMessageType(kind) != frame.header.type) {
        return Result<SandboxEvent>::failure("sandbox event kind does not match frame type");
    }
    return decoded;
}

class SandboxEventStreamDecoder {
  public:
    Result<void> append(std::span<const std::byte> bytes) { return frames_.append(bytes); }

    Result<std::optional<SandboxEvent>> next() {
        auto nextFrame = frames_.next();
        if (!nextFrame.hasValue()) {
            return Result<std::optional<SandboxEvent>>::failure(nextFrame.error());
        }
        if (!nextFrame.value().has_value()) {
            return Result<std::optional<SandboxEvent>>::success(std::nullopt);
        }
        const IpcDecodedFrame& decoded = nextFrame.value().value();
        if (!isSandboxEventMessageType(decoded.frame.header.type)) {
            return Result<std::optional<SandboxEvent>>::failure(
                "sandbox stream contains a non-event frame");
        }
        if (lastSequence_.has_value() && decoded.frame.header.sequence <= *lastSequence_) {
            return Result<std::optional<SandboxEvent>>::failure(
                "sandbox event sequence is not increasing");
        }
        auto event = decodeSandboxEventFrame(decoded.frame);
        if (!event.hasValue()) {
            return Result<std::optional<SandboxEvent>>::failure(event.error());
        }
        lastSequence_ = decoded.frame.header.sequence;
        return Result<std::optional<SandboxEvent>>::success(std::move(event.value()));
    }

    void clear() noexcept {
        frames_.clear();
        lastSequence_.reset();
    }

    std::size_t bufferedBytes() const noexcept { return frames_.bufferedBytes(); }

  private:
    IpcFrameStreamDecoder frames_;
    std::optional<std::uint64_t> lastSequence_;
};

} // namespace hbn::plugin::sandbox
