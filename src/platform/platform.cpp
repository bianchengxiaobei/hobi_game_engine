#include <hbn/platform/platform.hpp>

#include <utility>

namespace hbn::platform {

Platform::~Platform() { shutdown(); }

Result<void> Platform::initialize(const PlatformConfig& config) {
    shutdown();

    files_ = createFileSystem();
    if (!files_) {
        shutdown();
        return Result<void>::failure("file system backend unavailable");
    }

    libraries_ = createDynamicLibrary();
    clipboard_ = createClipboard();
    process_ = createProcess();
    crash_ = createCrashHandler();

    if (!config.headless) {
        window_ = createWindow();
        std::string error;
        if (!window_ || !window_->initialize(config.window, &error)) {
            shutdown();
            return Result<void>::failure(error.empty() ? "window backend unavailable" : error);
        }
    }

    services_.window = window_.get();
    services_.files = files_.get();
    services_.libraries = libraries_.get();
    services_.clipboard = clipboard_.get();
    services_.process = process_.get();
    services_.crash = crash_.get();
    initialized_ = true;
    return Result<void>::success();
}

void Platform::shutdown() {
    if (window_) {
        window_->shutdown();
    }
    window_.reset();
    files_.reset();
    libraries_.reset();
    clipboard_.reset();
    process_.reset();
    crash_.reset();
    services_ = {};
    initialized_ = false;
}

bool Platform::initialized() const noexcept { return initialized_; }

PlatformServices& Platform::services() noexcept { return services_; }

const PlatformServices& Platform::services() const noexcept { return services_; }

} // namespace hbn::platform
