#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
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

// AppContainer capability allowlist. Only these names are ever forwarded to
// Windows; unknown or free-form capability strings are not accepted.
enum class ChildProcessNetworkCapability : std::uint8_t {
    InternetClient,
    InternetClientServer,
    PrivateNetworkClientServer,
};

inline const char*
childProcessNetworkCapabilityName(ChildProcessNetworkCapability capability) noexcept {
    switch (capability) {
    case ChildProcessNetworkCapability::InternetClient:
        return "internetClient";
    case ChildProcessNetworkCapability::InternetClientServer:
        return "internetClientServer";
    case ChildProcessNetworkCapability::PrivateNetworkClientServer:
        return "privateNetworkClientServer";
    }
    return "";
}

inline std::optional<ChildProcessNetworkCapability>
parseChildProcessNetworkCapability(std::string_view name) noexcept {
    if (name == "internetClient") {
        return ChildProcessNetworkCapability::InternetClient;
    }
    if (name == "internetClientServer") {
        return ChildProcessNetworkCapability::InternetClientServer;
    }
    if (name == "privateNetworkClientServer") {
        return ChildProcessNetworkCapability::PrivateNetworkClientServer;
    }
    return std::nullopt;
}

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
    std::vector<ChildProcessNetworkCapability> networkCapabilities;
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
