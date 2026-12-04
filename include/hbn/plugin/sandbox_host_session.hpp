#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <variant>
#include <vector>

#include <hbn/core/result.hpp>
#include <hbn/platform/process.hpp>
#include <hbn/plugin/sandbox_command_wire.hpp>
#include <hbn/plugin/sandbox_event_wire.hpp>
#include <hbn/plugin/sandbox_ipc.hpp>

namespace hbn::plugin::sandbox {

struct SandboxReceivedCommand {
    SandboxCommand command;
    std::uint64_t sequence = 0;
};
using SandboxIncoming = std::variant<SandboxReceivedCommand, SandboxEvent>;
struct SandboxHostSessionConfig {
    platform::ChildProcessDesc child;
    bool handshake = true;
    SandboxHandshakeExpectation expected;
    std::uint32_t readChunkBytes = 4096;
};

class SandboxHostSession {
  public:
    explicit SandboxHostSession(std::unique_ptr<platform::IChildProcess> child)
        : child_(std::move(child)) {}

    SandboxHostSession(const SandboxHostSession&) = delete;
    SandboxHostSession& operator=(const SandboxHostSession&) = delete;
    SandboxHostSession(SandboxHostSession&&) = delete;
    SandboxHostSession& operator=(SandboxHostSession&&) = delete;

    Result<void> start(const SandboxHostSessionConfig& config) {
        if (child_ == nullptr) {
            return Result<void>::failure("sandbox host session has no child process");
        }
        if (started_) {
            return Result<void>::failure("sandbox host session is already started");
        }
        if (config.readChunkBytes == 0) {
            return Result<void>::failure("sandbox host session read chunk is zero");
        }
        readChunkBytes_ = config.readChunkBytes;
        const Result<std::uint32_t> started = child_->start(config.child);
        if (!started.hasValue()) {
            return Result<void>::failure(started.error());
        }
        started_ = true;
        if (!config.handshake) {
            return Result<void>::success();
        }

        SandboxHello hello;
        hello.abiVersion = config.expected.abiVersion;
        hello.sessionId = config.expected.sessionId;
        hello.pluginHash = config.expected.pluginHash;
        hello.processId = 0;
        hello.status = SandboxHelloStatus::Ok;
        const Result<std::vector<std::byte>> payload = encodeSandboxHello(hello);
        if (!payload.hasValue()) {
            return Result<void>::failure(payload.error());
        }
        const Result<std::vector<std::byte>> frame =
            encodeFrame(IpcMessageType::Hello, nextSequence_++, 0, payload.value());
        if (!frame.hasValue()) {
            return Result<void>::failure(frame.error());
        }
        const Result<void> sent = sendBytes(frame.value());
        if (!sent.hasValue()) {
            return sent;
        }

        const Result<IpcFrame> response = readFrame(5000);
        if (!response.hasValue()) {
            return Result<void>::failure(response.error());
        }
        if (response.value().header.type != IpcMessageType::Hello) {
            return Result<void>::failure("sandbox host session expected a hello response");
        }
        const Result<SandboxHello> decoded = decodeSandboxHello(response.value().payload);
        if (!decoded.hasValue()) {
            return Result<void>::failure(decoded.error());
        }
        return validateSandboxHello(decoded.value(), config.expected);
    }

    Result<void> sendCommand(const SandboxCommand& command) {
        if (!started_) {
            return Result<void>::failure("sandbox host session is not started");
        }
        const Result<std::vector<std::byte>> payload = encodeSandboxCommand(command);
        if (!payload.hasValue()) {
            return Result<void>::failure(payload.error());
        }
        lastCommandSequence_ = nextSequence_;
        const Result<std::vector<std::byte>> frame =
            encodeFrame(IpcMessageType::Command, nextSequence_++, 0, payload.value());
        if (!frame.hasValue()) {
            return Result<void>::failure(frame.error());
        }
        return sendBytes(frame.value());
    }

    Result<void> sendFrame(IpcMessageType type, std::span<const std::byte> payload,
                           std::uint32_t flags = 0) {
        if (!started_) {
            return Result<void>::failure("sandbox host session is not started");
        }
        const Result<std::vector<std::byte>> frame =
            encodeFrame(type, nextSequence_++, flags, payload);
        if (!frame.hasValue()) {
            return Result<void>::failure(frame.error());
        }
        return sendBytes(frame.value());
    }

    Result<void> sendAck(std::uint64_t commandSequence, SandboxCommandStatus status,
                         std::uint64_t entity = 0, std::uint32_t flags = 0) {
        const SandboxCommandAck ack{commandSequence, status, flags, entity};
        const Result<std::vector<std::byte>> payload = encodeSandboxCommandAck(ack);
        if (!payload.hasValue()) {
            return Result<void>::failure(payload.error());
        }
        return sendFrame(IpcMessageType::Ack, payload.value());
    }

    Result<std::optional<SandboxReceivedCommand>> readCommand(std::uint32_t timeoutMs) {
        for (;;) {
            const Result<SandboxIncoming> incoming = readFrameIncoming(timeoutMs);
            if (!incoming.hasValue()) {
                return Result<std::optional<SandboxReceivedCommand>>::failure(incoming.error());
            }
            if (const auto* command = std::get_if<SandboxReceivedCommand>(&incoming.value())) {
                return Result<std::optional<SandboxReceivedCommand>>::success(
                    std::optional<SandboxReceivedCommand>(std::move(*command)));
            }
            events_.push_back(std::move(std::get<SandboxEvent>(incoming.value())));
        }
    }

    Result<SandboxCommandAck> waitForAck(std::uint32_t timeoutMs) {
        for (;;) {
            const Result<IpcFrame> frame = readFrame(timeoutMs);
            if (!frame.hasValue()) {
                return Result<SandboxCommandAck>::failure(frame.error());
            }
            if (frame.value().header.type == IpcMessageType::Ack) {
                return decodeSandboxCommandAck(frame.value().payload);
            }
            const Result<void> routed = routeEvent(frame.value());
            if (!routed.hasValue()) {
                return Result<SandboxCommandAck>::failure(routed.error());
            }
        }
    }

    Result<SandboxIncoming> readIncoming(std::uint32_t timeoutMs) {
        if (!events_.empty()) {
            SandboxEvent event = std::move(events_.front());
            events_.pop_front();
            return Result<SandboxIncoming>::success(SandboxIncoming(std::move(event)));
        }
        return readFrameIncoming(timeoutMs);
    }

    Result<std::optional<SandboxEvent>> readEvent(std::uint32_t timeoutMs) {
        if (!events_.empty()) {
            SandboxEvent event = std::move(events_.front());
            events_.pop_front();
            return Result<std::optional<SandboxEvent>>::success(std::move(event));
        }
        const Result<SandboxIncoming> incoming = readFrameIncoming(timeoutMs);
        if (!incoming.hasValue()) {
            return Result<std::optional<SandboxEvent>>::failure(incoming.error());
        }
        if (const auto* event = std::get_if<SandboxEvent>(&incoming.value())) {
            return Result<std::optional<SandboxEvent>>::success(std::move(*event));
        }
        return Result<std::optional<SandboxEvent>>::failure(
            "sandbox host session received a command while waiting for an event");
    }

    Result<void> closeInput() {
        if (child_ == nullptr) {
            return Result<void>::failure("sandbox host session has no child process");
        }
        if (!started_) {
            return Result<void>::failure("sandbox host session is not started");
        }
        child_->closeInput();
        return Result<void>::success();
    }

    Result<int> waitForExit(std::uint32_t timeoutMs) {
        if (child_ == nullptr) {
            return Result<int>::failure("sandbox host session has no child process");
        }
        return child_->waitForExit(timeoutMs);
    }

    void terminate() noexcept {
        if (child_ != nullptr) {
            child_->terminate();
        }
    }

    bool running() const noexcept { return child_ != nullptr && child_->running(); }
    std::uint32_t processId() const noexcept { return child_ == nullptr ? 0 : child_->processId(); }
    std::uint64_t lastCommandSequence() const noexcept { return lastCommandSequence_; }

  private:
    Result<void> sendBytes(std::span<const std::byte> bytes) {
        const Result<std::size_t> written = child_->write(bytes);
        if (!written.hasValue()) {
            return Result<void>::failure(written.error());
        }
        if (written.value() != bytes.size()) {
            return Result<void>::failure("sandbox host session short write");
        }
        return Result<void>::success();
    }

    Result<IpcFrame> readFrame(std::uint32_t timeoutMs) {
        for (;;) {
            const Result<std::optional<IpcDecodedFrame>> next = frames_.next();
            if (!next.hasValue()) {
                return Result<IpcFrame>::failure(next.error());
            }
            if (next.value().has_value()) {
                return Result<IpcFrame>::success(std::move(next.value()->frame));
            }
            const Result<std::vector<std::byte>> chunk = child_->read(readChunkBytes_, timeoutMs);
            if (!chunk.hasValue()) {
                return Result<IpcFrame>::failure(chunk.error());
            }
            if (chunk.value().empty()) {
                return Result<IpcFrame>::failure("sandbox child output closed");
            }
            const Result<void> appended = frames_.append(std::span<const std::byte>(chunk.value()));
            if (!appended.hasValue()) {
                return Result<IpcFrame>::failure(appended.error());
            }
        }
    }

    Result<SandboxIncoming> readFrameIncoming(std::uint32_t timeoutMs) {
        const Result<IpcFrame> frame = readFrame(timeoutMs);
        if (!frame.hasValue()) {
            return Result<SandboxIncoming>::failure(frame.error());
        }
        if (frame.value().header.type == IpcMessageType::Command) {
            const Result<SandboxCommand> command = decodeSandboxCommand(frame.value().payload);
            if (!command.hasValue()) {
                return Result<SandboxIncoming>::failure(command.error());
            }
            return Result<SandboxIncoming>::success(SandboxIncoming(
                SandboxReceivedCommand{std::move(command.value()), frame.value().header.sequence}));
        }
        if (frame.value().header.type == IpcMessageType::Ack) {
            return Result<SandboxIncoming>::failure(
                "sandbox host session received an unexpected ack");
        }
        const Result<SandboxEvent> event = decodeEvent(frame.value());
        if (!event.hasValue()) {
            return Result<SandboxIncoming>::failure(event.error());
        }
        return Result<SandboxIncoming>::success(SandboxIncoming(std::move(event.value())));
    }

    Result<SandboxEvent> decodeEvent(const IpcFrame& frame) {
        const Result<SandboxEvent> event = decodeSandboxEventFrame(frame);
        if (!event.hasValue()) {
            return Result<SandboxEvent>::failure(event.error());
        }
        if (lastEventSequence_.has_value() && frame.header.sequence <= *lastEventSequence_) {
            return Result<SandboxEvent>::failure("sandbox event sequence is not increasing");
        }
        lastEventSequence_ = frame.header.sequence;
        return event;
    }

    Result<void> routeEvent(const IpcFrame& frame) {
        const Result<SandboxEvent> event = decodeEvent(frame);
        if (!event.hasValue()) {
            return Result<void>::failure(event.error());
        }
        events_.push_back(std::move(event.value()));
        return Result<void>::success();
    }

    std::unique_ptr<platform::IChildProcess> child_;
    IpcFrameStreamDecoder frames_;
    std::deque<SandboxEvent> events_;
    std::optional<std::uint64_t> lastEventSequence_;
    std::uint64_t nextSequence_ = 1;
    std::uint64_t lastCommandSequence_ = 0;
    std::uint32_t readChunkBytes_ = 4096;
    bool started_ = false;
};

} // namespace hbn::plugin::sandbox
