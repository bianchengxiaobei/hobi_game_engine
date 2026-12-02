#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include <hbn/core/result.hpp>

namespace hbn::platform {

struct ProcessDesc {
    std::string commandLine;
    std::string workingDirectory;
};

struct ProcessOutput {
    int exitCode = -1;
    std::string output;
};

class IProcess {
  public:
    virtual ~IProcess() = default;

    virtual Result<int> run(const ProcessDesc& desc) const = 0;
    virtual Result<ProcessOutput> runCapture(const ProcessDesc& desc) const = 0;
};

enum class ChildProcessSecurity : std::uint8_t {
    None,
    RestrictedToken,
    AppContainer,
};

enum class ChildProcessTransport : std::uint8_t {
    InheritedPipes,
    NamedPipe,
};

struct ChildProcessDesc {
    std::string executable;
    std::string arguments;
    std::string workingDirectory;
    std::uint64_t memoryLimitBytes = 0;
    std::uint32_t activeProcessLimit = 1;
    ChildProcessSecurity security = ChildProcessSecurity::None;
    ChildProcessTransport transport = ChildProcessTransport::InheritedPipes;
    std::string sharedMemoryName;
    std::size_t sharedMemoryBytes = 0;
    std::string childSharedMemoryName;
    std::size_t childSharedMemoryBytes = 0;
    std::string appContainerName;
};

class IChildProcess {
  public:
    virtual ~IChildProcess() = default;

    virtual Result<std::uint32_t> start(const ChildProcessDesc& desc) = 0;
    virtual bool running() const noexcept = 0;
    virtual Result<std::size_t> write(std::span<const std::byte> bytes) = 0;
    virtual Result<std::vector<std::byte>> read(std::size_t maxBytes, std::uint32_t timeoutMs) = 0;
    virtual void closeInput() noexcept = 0;
    virtual Result<int> waitForExit(std::uint32_t timeoutMs) = 0;
    virtual void terminate() noexcept = 0;
    virtual std::uint32_t processId() const noexcept = 0;
};

} // namespace hbn::platform
