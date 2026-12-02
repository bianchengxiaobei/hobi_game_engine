#include <hbn/core/profile.hpp>
#include <hbn/diagnostics/diagnostics.hpp>

#include <filesystem>
#include <string>
#include <utility>

#include <hbn/platform/paths.hpp>
#include <hbn/platform/platform.hpp>

#if defined(TRACY_ENABLE)
#include <tracy/Tracy.hpp>
#endif

namespace hbn::diagnostics {

namespace {

std::filesystem::path fromUtf8(std::string_view text) {
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
}

std::string toUtf8(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

std::string childPath(std::string_view parent, std::string_view child) {
    return toUtf8(fromUtf8(parent) / fromUtf8(child));
}

} // namespace

Diagnostics::~Diagnostics() { shutdown(); }

Result<void> Diagnostics::initialize(const DiagnosticsConfig& config,
                                     platform::PlatformServices& services) {
    shutdown();

    if (config.appName.empty()) {
        return Result<void>::failure("diagnostics app name is empty");
    }
    if ((config.enableFileLogging || config.enableCrashHandler) && services.files == nullptr) {
        return Result<void>::failure("diagnostics requires a file system service");
    }

    appName_ = config.appName;
    std::string dataDirectory;
    if (config.logDirectory.empty() || config.crashDirectory.empty()) {
        Result<std::string> data = platform::userDataDirectory(appName_);
        if (!data.hasValue()) {
            return Result<void>::failure("failed to resolve user data directory: " + data.error());
        }
        dataDirectory = std::move(data.value());
    }

    logDirectory_ =
        config.logDirectory.empty() ? childPath(dataDirectory, "logs") : config.logDirectory;
    crashDirectory_ =
        config.crashDirectory.empty() ? childPath(dataDirectory, "crashes") : config.crashDirectory;
    logFile_ = childPath(logDirectory_, appName_ + ".log");
    services_ = &services;

    log::setLevel(config.logLevel);

    if (config.enableFileLogging) {
        const Result<void> created = services.files->createDirectories(logDirectory_);
        if (!created.hasValue()) {
            services_ = nullptr;
            return Result<void>::failure("failed to create log directory: " + created.error());
        }

        LogFileOptions fileOptions;
        fileOptions.path = logFile_;
        fileOptions.maxBytes = config.logMaxBytes;
        fileOptions.maxFiles = config.logMaxFiles;
        const Result<void> opened = log::addFileSink(fileOptions);
        if (!opened.hasValue()) {
            services_ = nullptr;
            return Result<void>::failure("failed to initialize file logging: " + opened.error());
        }
    }

    if (config.enableCrashHandler) {
        if (services.crash == nullptr) {
            HBN_LOG_WARN("diagnostics") << "crash handler is unavailable on this platform";
        } else {
            const Result<void> created = services.files->createDirectories(crashDirectory_);
            if (!created.hasValue()) {
                HBN_LOG_WARN("diagnostics")
                    << "failed to create crash directory: " << created.error();
            } else {
                std::string error;
                crashHandlerActive_ = services.crash->install(crashDirectory_, &error);
                if (!crashHandlerActive_) {
                    HBN_LOG_WARN("diagnostics") << "failed to install crash handler: "
                                                << (error.empty() ? "unknown error" : error);
                }
            }
        }
    }

#if defined(TRACY_ENABLE)
    if (config.enableTracy) {
        hbn::profile::setTracyEnabled(true);
        TracySetProgramName(appName_.c_str());
        tracyEnabled_ = true;
    }
#endif

    initialized_ = true;
    HBN_LOG_INFO("diagnostics") << "initialized app=" << appName_ << " logs=" << logDirectory_
                                << " crashes=" << crashDirectory_
                                << " tracy=" << (tracyEnabled_ ? "on" : "off");
    return Result<void>::success();
}

void Diagnostics::shutdown() {
    if (!initialized_) {
        return;
    }

    HBN_LOG_INFO("diagnostics") << "shutting down";
    log::flush();

    if (crashHandlerActive_ && services_ != nullptr && services_->crash != nullptr) {
        services_->crash->uninstall();
    }
    crashHandlerActive_ = false;

    log::removeFileSink();
    log::flush();

    initialized_ = false;
    tracyEnabled_ = false;
    services_ = nullptr;
}

bool Diagnostics::initialized() const noexcept { return initialized_; }

const std::string& Diagnostics::logDirectory() const noexcept { return logDirectory_; }

const std::string& Diagnostics::logFile() const noexcept { return logFile_; }

const std::string& Diagnostics::crashDirectory() const noexcept { return crashDirectory_; }

bool Diagnostics::tracyEnabled() const noexcept { return tracyEnabled_; }

bool Diagnostics::crashHandlerActive() const noexcept { return crashHandlerActive_; }

Result<std::string> Diagnostics::writeCrashDump(std::string_view reason) {
    if (!crashHandlerActive_ || services_ == nullptr || services_->crash == nullptr) {
        return Result<std::string>::failure("crash handler is not active");
    }
    return services_->crash->writeDump(reason);
}

} // namespace hbn::diagnostics
