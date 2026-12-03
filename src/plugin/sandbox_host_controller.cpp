#include <hbn/plugin/sandbox_host_controller.hpp>

#include <chrono>
#include <thread>
#include <utility>

namespace hbn::plugin::sandbox {

SandboxHostController::SandboxHostController(SandboxChildProcessFactory factory)
    : factory_(std::move(factory)) {}

SandboxHostController::~SandboxHostController() {
    if (session_ != nullptr) {
        session_->terminate();
    }
}

Result<void> SandboxHostController::start(const SandboxHostControllerConfig& config) {
    if (state_ == SandboxHostState::Starting || state_ == SandboxHostState::Running ||
        state_ == SandboxHostState::Stopping) {
        return Result<void>::failure("sandbox plugin host is already active");
    }
    if (!factory_) {
        return Result<void>::failure("sandbox plugin host has no child process factory");
    }
    if (config.shutdownTimeoutMs == 0 || config.pollSliceMs == 0 || config.terminateWaitMs == 0) {
        return Result<void>::failure("sandbox plugin host lifecycle timeout is zero");
    }

    if (session_ != nullptr) {
        session_->terminate();
        (void)session_->waitForExit(config.terminateWaitMs);
        session_.reset();
    }
    exitCode_.reset();
    lastError_.clear();
    state_ = SandboxHostState::Starting;

    std::unique_ptr<platform::IChildProcess> child = factory_();
    if (child == nullptr) {
        fail("sandbox plugin host child process is unavailable");
        return Result<void>::failure(lastError_);
    }
    session_ = std::make_unique<SandboxHostSession>(std::move(child));
    const Result<void> started = session_->start(config.session);
    if (!started.hasValue()) {
        session_->terminate();
        (void)session_->waitForExit(config.terminateWaitMs);
        session_.reset();
        fail(started.error());
        return Result<void>::failure(lastError_);
    }

    config_ = config;
    state_ = SandboxHostState::Running;
    return Result<void>::success();
}

Result<void> SandboxHostController::stop(const SandboxCommandHandler& handler,
                                         std::uint32_t timeoutMs) {
    if (state_ == SandboxHostState::Stopped) {
        return Result<void>::success();
    }
    if (session_ == nullptr) {
        state_ = SandboxHostState::Stopped;
        return Result<void>::success();
    }
    if (state_ != SandboxHostState::Running && state_ != SandboxHostState::Stopping) {
        if (session_->running()) {
            session_->terminate();
            (void)collectExit(config_ ? config_->terminateWaitMs : 2000);
        } else {
            (void)collectExit(0);
        }
        if (lastError_.empty()) {
            lastError_ = "sandbox plugin host is not running";
        }
        return Result<void>::failure(lastError_);
    }
    if (!session_->running()) {
        (void)collectExit(0);
        fail("sandbox plugin host exited before shutdown");
        return Result<void>::failure(lastError_);
    }

    const Result<void> requested = session_->sendFrame(IpcMessageType::Stop, {});
    if (!requested.hasValue()) {
        session_->terminate();
        (void)collectExit(config_ ? config_->terminateWaitMs : 2000);
        fail("sandbox plugin host stop request failed: " + requested.error());
        return Result<void>::failure(lastError_);
    }
    state_ = SandboxHostState::Stopping;

    const std::uint32_t timeout =
        timeoutMs != 0 ? timeoutMs : (config_ ? config_->shutdownTimeoutMs : 5000);
    const std::uint32_t slice = config_ ? config_->pollSliceMs : 25;
    const std::uint32_t terminateWait = config_ ? config_->terminateWaitMs : 2000;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout);

    for (;;) {
        if (std::chrono::steady_clock::now() >= deadline) {
            session_->terminate();
            (void)collectExit(terminateWait);
            fail("sandbox plugin host did not stop within the timeout");
            return Result<void>::failure(lastError_);
        }

        const Result<SandboxIncoming> incoming = session_->readIncoming(slice);
        if (!incoming.hasValue()) {
            if (!session_->running()) {
                (void)collectExit(0);
                fail("sandbox plugin host exited unexpectedly during shutdown");
                return Result<void>::failure(lastError_);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }

        if (const auto* command = std::get_if<SandboxReceivedCommand>(&incoming.value())) {
            if (!handler) {
                (void)session_->sendAck(command->sequence, SandboxCommandStatus::Rejected);
                session_->terminate();
                (void)collectExit(terminateWait);
                fail("sandbox plugin host command handler is missing");
                return Result<void>::failure(lastError_);
            }
            const Result<SandboxCommandOutcome> outcome = handler(*command);
            if (!outcome.hasValue()) {
                (void)session_->sendAck(command->sequence, SandboxCommandStatus::Rejected);
                session_->terminate();
                (void)collectExit(terminateWait);
                fail("sandbox plugin host command failed: " + outcome.error());
                return Result<void>::failure(lastError_);
            }
            const Result<void> acknowledged = session_->sendAck(
                command->sequence, outcome.value().status, outcome.value().entity);
            if (!acknowledged.hasValue()) {
                session_->terminate();
                (void)collectExit(terminateWait);
                fail("sandbox plugin host ack failed: " + acknowledged.error());
                return Result<void>::failure(lastError_);
            }
            continue;
        }

        const auto& event = std::get<SandboxEvent>(incoming.value());
        if (const auto* error = std::get_if<SandboxErrorEvent>(&event)) {
            lastError_ = error->message;
            continue;
        }
        if (std::holds_alternative<SandboxStopEvent>(event)) {
            const Result<void> exited = collectExit(terminateWait);
            if (!exited.hasValue()) {
                session_->terminate();
                (void)collectExit(terminateWait);
                fail("sandbox plugin host did not exit after stop: " + exited.error());
                return Result<void>::failure(lastError_);
            }
            if (!exitCode_.has_value() || *exitCode_ != 0) {
                fail("sandbox plugin host exited with code " +
                     std::to_string(exitCode_.value_or(-1)));
                return Result<void>::failure(lastError_);
            }
            state_ = SandboxHostState::Stopped;
            return Result<void>::success();
        }
    }
}

Result<void> SandboxHostController::restart(const SandboxCommandHandler& handler) {
    if (!config_.has_value()) {
        return Result<void>::failure("sandbox plugin host is not configured");
    }
    const Result<void> stopped = stop(handler);
    if (!stopped.hasValue() && session_ != nullptr && session_->running()) {
        return stopped;
    }
    return start(*config_);
}

Result<void> SandboxHostController::beginFrame(float dt) {
    if (session_ == nullptr) {
        return Result<void>::failure("sandbox plugin host is not started");
    }
    const auto* bytes = reinterpret_cast<const std::byte*>(&dt);
    const Result<void> sent = session_->sendFrame(IpcMessageType::BeginFrame,
                                                  std::span<const std::byte>(bytes, sizeof(dt)));
    if (!sent.hasValue() && !session_->running()) {
        (void)collectExit(0);
        fail("sandbox plugin host exited during begin frame");
        return Result<void>::failure(lastError_);
    }
    return sent;
}

Result<SandboxIncoming> SandboxHostController::readIncoming(std::uint32_t timeoutMs) {
    if (session_ == nullptr) {
        return Result<SandboxIncoming>::failure("sandbox plugin host is not started");
    }
    const Result<SandboxIncoming> incoming = session_->readIncoming(timeoutMs);
    if (!incoming.hasValue() && !session_->running()) {
        (void)collectExit(0);
        fail("sandbox plugin host exited while reading incoming data");
        return Result<SandboxIncoming>::failure(lastError_);
    }
    return incoming;
}

Result<std::optional<SandboxReceivedCommand>>
SandboxHostController::readCommand(std::uint32_t timeoutMs) {
    if (session_ == nullptr) {
        return Result<std::optional<SandboxReceivedCommand>>::failure(
            "sandbox plugin host is not started");
    }
    const Result<std::optional<SandboxReceivedCommand>> command = session_->readCommand(timeoutMs);
    if (!command.hasValue() && !session_->running()) {
        (void)collectExit(0);
        fail("sandbox plugin host exited while reading a command");
        return Result<std::optional<SandboxReceivedCommand>>::failure(lastError_);
    }
    return command;
}

Result<std::optional<SandboxEvent>> SandboxHostController::readEvent(std::uint32_t timeoutMs) {
    if (session_ == nullptr) {
        return Result<std::optional<SandboxEvent>>::failure("sandbox plugin host is not started");
    }
    const Result<std::optional<SandboxEvent>> event = session_->readEvent(timeoutMs);
    if (!event.hasValue() && !session_->running()) {
        (void)collectExit(0);
        fail("sandbox plugin host exited while reading an event");
        return Result<std::optional<SandboxEvent>>::failure(lastError_);
    }
    return event;
}

Result<void> SandboxHostController::sendAck(std::uint64_t commandSequence,
                                            SandboxCommandStatus status, std::uint64_t entity,
                                            std::uint32_t flags) {
    if (session_ == nullptr) {
        return Result<void>::failure("sandbox plugin host is not started");
    }
    const Result<void> sent = session_->sendAck(commandSequence, status, entity, flags);
    if (!sent.hasValue() && !session_->running()) {
        (void)collectExit(0);
        fail("sandbox plugin host exited while sending an ack");
        return Result<void>::failure(lastError_);
    }
    return sent;
}

Result<int> SandboxHostController::waitForExit(std::uint32_t timeoutMs) {
    if (session_ == nullptr) {
        return Result<int>::failure("sandbox plugin host is not started");
    }
    const Result<void> exited = collectExit(timeoutMs);
    if (!exited.hasValue()) {
        return Result<int>::failure(exited.error());
    }
    if (state_ == SandboxHostState::Running || state_ == SandboxHostState::Starting) {
        fail("sandbox plugin host exited unexpectedly with code " +
             std::to_string(exitCode_.value_or(-1)));
        return Result<int>::failure(lastError_);
    }
    return Result<int>::success(exitCode_.value_or(-1));
}

void SandboxHostController::terminate() noexcept {
    if (session_ != nullptr) {
        session_->terminate();
        (void)session_->waitForExit(config_ ? config_->terminateWaitMs : 2000);
    }
    state_ = SandboxHostState::Stopped;
}

bool SandboxHostController::running() const noexcept {
    return session_ != nullptr && session_->running();
}

std::uint32_t SandboxHostController::processId() const noexcept {
    return session_ == nullptr ? 0 : session_->processId();
}

Result<void> SandboxHostController::collectExit(std::uint32_t timeoutMs) {
    if (session_ == nullptr) {
        return Result<void>::failure("sandbox plugin host is not started");
    }
    const Result<int> exit = session_->waitForExit(timeoutMs);
    if (!exit.hasValue()) {
        return Result<void>::failure(exit.error());
    }
    exitCode_ = exit.value();
    return Result<void>::success();
}

void SandboxHostController::fail(std::string message) {
    state_ = SandboxHostState::Failed;
    lastError_ = std::move(message);
}

} // namespace hbn::plugin::sandbox
