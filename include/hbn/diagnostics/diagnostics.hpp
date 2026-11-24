#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include <hbn/core/log.hpp>
#include <hbn/core/result.hpp>

namespace hbn::platform {
struct PlatformServices;
}

namespace hbn::diagnostics {

struct DiagnosticsConfig {
    std::string appName = "hobi_new";
    std::string logDirectory;
    std::string crashDirectory;
    LogLevel logLevel = LogLevel::Info;
    std::size_t logMaxBytes = 5 * 1024 * 1024;
    std::size_t logMaxFiles = 5;
    bool enableFileLogging = true;
    bool enableCrashHandler = true;
    bool enableTracy = true;
};

class Diagnostics {
  public:
    Diagnostics() = default;
    ~Diagnostics();

    Diagnostics(const Diagnostics&) = delete;
    Diagnostics& operator=(const Diagnostics&) = delete;

    Result<void> initialize(const DiagnosticsConfig& config, platform::PlatformServices& services);
    void shutdown();

    bool initialized() const noexcept;
    const std::string& logDirectory() const noexcept;
    const std::string& logFile() const noexcept;
    const std::string& crashDirectory() const noexcept;
    bool tracyEnabled() const noexcept;
    bool crashHandlerActive() const noexcept;

    Result<std::string> writeCrashDump(std::string_view reason);

  private:
    bool initialized_ = false;
    bool tracyEnabled_ = false;
    bool crashHandlerActive_ = false;
    std::string appName_;
    std::string logDirectory_;
    std::string logFile_;
    std::string crashDirectory_;
    platform::PlatformServices* services_ = nullptr;
};

using DiagnosticsService = Diagnostics;

} // namespace hbn::diagnostics
