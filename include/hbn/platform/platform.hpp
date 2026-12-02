#pragma once

#include <memory>

#include <hbn/core/result.hpp>
#include <hbn/platform/clipboard.hpp>
#include <hbn/platform/crash_handler.hpp>
#include <hbn/platform/dynamic_library.hpp>
#include <hbn/platform/file_system.hpp>
#include <hbn/platform/process.hpp>
#include <hbn/platform/shared_memory.hpp>
#include <hbn/platform/window.hpp>

namespace hbn::platform {

struct PlatformServices {
    IWindow* window = nullptr;
    IFileSystem* files = nullptr;
    IDynamicLibrary* libraries = nullptr;
    IClipboard* clipboard = nullptr;
    IProcess* process = nullptr;
    ICrashHandler* crash = nullptr;
};

struct PlatformConfig {
    bool headless = false;
    WindowDesc window;
};

class Platform {
  public:
    Platform() = default;
    ~Platform();

    Platform(const Platform&) = delete;
    Platform& operator=(const Platform&) = delete;

    Result<void> initialize(const PlatformConfig& config);
    void shutdown();

    bool initialized() const noexcept;
    PlatformServices& services() noexcept;
    const PlatformServices& services() const noexcept;

  private:
    std::unique_ptr<IWindow> window_;
    std::unique_ptr<IFileSystem> files_;
    std::unique_ptr<IDynamicLibrary> libraries_;
    std::unique_ptr<IClipboard> clipboard_;
    std::unique_ptr<IProcess> process_;
    std::unique_ptr<ICrashHandler> crash_;
    PlatformServices services_;
    bool initialized_ = false;
};

std::unique_ptr<IWindow> createWindow();
std::unique_ptr<IFileSystem> createFileSystem();
std::unique_ptr<IClipboard> createClipboard();
std::unique_ptr<IProcess> createProcess();
std::unique_ptr<IChildProcess> createChildProcess();
std::unique_ptr<ISharedMemory> createSharedMemory();
std::unique_ptr<ICrashHandler> createCrashHandler();

} // namespace hbn::platform
