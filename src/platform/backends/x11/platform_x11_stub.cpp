#include <hbn/platform/platform.hpp>

#include <memory>

namespace hbn::platform {

std::unique_ptr<IWindow> createWindow() { return nullptr; }

std::unique_ptr<IDynamicLibrary> createDynamicLibrary() { return nullptr; }

std::unique_ptr<IClipboard> createClipboard() { return nullptr; }

std::unique_ptr<IProcess> createProcess() { return nullptr; }

std::unique_ptr<IChildProcess> createChildProcess() { return nullptr; }

std::unique_ptr<ISharedMemory> createSharedMemory() { return nullptr; }

} // namespace hbn::platform
