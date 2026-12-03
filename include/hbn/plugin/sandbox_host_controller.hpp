#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include <hbn/core/result.hpp>
#include <hbn/platform/process.hpp>
#include <hbn/plugin/sandbox_command_wire.hpp>
#include <hbn/plugin/sandbox_event_wire.hpp>
#include <hbn/plugin/sandbox_host_session.hpp>

namespace hbn::plugin::sandbox {

enum class SandboxHostState : std::uint8_t {
    Stopped,
    Starting,
    Running,
    Stopping,
    Failed,
};

struct SandboxHostControllerConfig {
    SandboxHostSessionConfig session;
    std::uint32_t shutdownTimeoutMs = 5000;
    std::uint32_t pollSliceMs = 25;
    std::uint32_t terminateWaitMs = 2000;
};

struct SandboxCommandOutcome {
    SandboxCommandStatus status = SandboxCommandStatus::Ok;
    std::uint64_t entity = 0;
};

using SandboxChildProcessFactory = std::function<std::unique_ptr<platform::IChildProcess>()>;
using SandboxCommandHandler =
    std::function<Result<SandboxCommandOutcome>(const SandboxReceivedCommand& command)>;

class SandboxHostController {
  public:
    explicit SandboxHostController(SandboxChildProcessFactory factory);
    ~SandboxHostController();

    SandboxHostController(const SandboxHostController&) = delete;
    SandboxHostController& operator=(const SandboxHostController&) = delete;
    SandboxHostController(SandboxHostController&&) = delete;
    SandboxHostController& operator=(SandboxHostController&&) = delete;

    Result<void> start(const SandboxHostControllerConfig& config);
    Result<void> stop(const SandboxCommandHandler& handler, std::uint32_t timeoutMs = 0);
    Result<void> restart(const SandboxCommandHandler& handler);

    Result<void> beginFrame(float dt);
    Result<SandboxIncoming> readIncoming(std::uint32_t timeoutMs);
    Result<std::optional<SandboxReceivedCommand>> readCommand(std::uint32_t timeoutMs);
    Result<std::optional<SandboxEvent>> readEvent(std::uint32_t timeoutMs);
    Result<void> sendAck(std::uint64_t commandSequence, SandboxCommandStatus status,
                         std::uint64_t entity = 0, std::uint32_t flags = 0);
    Result<int> waitForExit(std::uint32_t timeoutMs);
    void terminate() noexcept;

    SandboxHostState state() const noexcept { return state_; }
    bool running() const noexcept;
    std::uint32_t processId() const noexcept;
    std::optional<int> exitCode() const noexcept { return exitCode_; }
    const std::string& lastError() const noexcept { return lastError_; }
    SandboxHostSession* session() noexcept { return session_.get(); }
    const SandboxHostSession* session() const noexcept { return session_.get(); }

  private:
    Result<void> collectExit(std::uint32_t timeoutMs);
    void fail(std::string message);

    SandboxChildProcessFactory factory_;
    std::unique_ptr<SandboxHostSession> session_;
    std::optional<SandboxHostControllerConfig> config_;
    SandboxHostState state_ = SandboxHostState::Stopped;
    std::optional<int> exitCode_;
    std::string lastError_;
};

} // namespace hbn::plugin::sandbox
