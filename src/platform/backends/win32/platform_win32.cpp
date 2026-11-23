#include <hbn/platform/platform.hpp>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "glfw_window.hpp"
#include "win32_util.hpp"

namespace hbn::platform {

namespace {

class Win32DynamicLibrary final : public IDynamicLibrary {
  public:
    ~Win32DynamicLibrary() override { unload(); }

    bool load(std::string_view path, std::string* error) override {
        unload();
        const std::wstring wide = win32::toWide(path);
        module_ = LoadLibraryW(wide.c_str());
        if (module_ == nullptr) {
            if (error != nullptr) {
                *error = "LoadLibrary failed: " + std::string(path);
            }
            return false;
        }
        path_.assign(path);
        return true;
    }

    void unload() override {
        if (module_ != nullptr) {
            FreeLibrary(module_);
            module_ = nullptr;
        }
        path_.clear();
    }

    bool loaded() const override { return module_ != nullptr; }

    void* symbol(std::string_view name) const override {
        if (module_ == nullptr) {
            return nullptr;
        }
        const std::string narrow(name);
        return reinterpret_cast<void*>(GetProcAddress(module_, narrow.c_str()));
    }

    std::string_view path() const override { return path_; }

  private:
    HMODULE module_ = nullptr;
    std::string path_;
};

class Win32Process final : public IProcess {
  public:
    Result<int> run(const ProcessDesc& desc) const override {
        if (desc.commandLine.empty()) {
            return Result<int>::failure("empty command line");
        }

        std::wstring commandLine = win32::toWide(desc.commandLine);
        const std::wstring workingDirectory = win32::toWide(desc.workingDirectory);

        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                            nullptr, workingDirectory.empty() ? nullptr : workingDirectory.c_str(),
                            &startup, &process)) {
            return Result<int>::failure("CreateProcess failed: " + std::to_string(GetLastError()));
        }

        WaitForSingleObject(process.hProcess, INFINITE);
        DWORD exitCode = 0;
        GetExitCodeProcess(process.hProcess, &exitCode);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        return Result<int>::success(static_cast<int>(exitCode));
    }
};

class Win32Clipboard final : public IClipboard {
  public:
    bool setText(std::string_view text) override {
        if (!OpenClipboard(nullptr)) {
            return false;
        }
        EmptyClipboard();

        const std::wstring wide = win32::toWide(text);
        const SIZE_T bytes = (wide.size() + 1) * sizeof(wchar_t);
        HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (memory == nullptr) {
            CloseClipboard();
            return false;
        }

        auto* destination = static_cast<wchar_t*>(GlobalLock(memory));
        if (destination == nullptr) {
            GlobalFree(memory);
            CloseClipboard();
            return false;
        }
        std::copy(wide.begin(), wide.end(), destination);
        destination[wide.size()] = L'\0';
        GlobalUnlock(memory);

        if (SetClipboardData(CF_UNICODETEXT, memory) == nullptr) {
            GlobalFree(memory);
            CloseClipboard();
            return false;
        }
        CloseClipboard();
        return true;
    }

    Result<std::string> getText() const override {
        if (!OpenClipboard(nullptr)) {
            return Result<std::string>::failure("OpenClipboard failed");
        }
        HANDLE handle = GetClipboardData(CF_UNICODETEXT);
        if (handle == nullptr) {
            CloseClipboard();
            return Result<std::string>::failure("clipboard has no text");
        }

        const auto* source = static_cast<const wchar_t*>(GlobalLock(handle));
        if (source == nullptr) {
            CloseClipboard();
            return Result<std::string>::failure("GlobalLock failed");
        }
        const std::string text = win32::toUtf8(source);
        GlobalUnlock(handle);
        CloseClipboard();
        return Result<std::string>::success(text);
    }
};

} // namespace

std::unique_ptr<IWindow> createWindow() { return std::make_unique<GlfwWindow>(); }

std::unique_ptr<IDynamicLibrary> createDynamicLibrary() {
    return std::make_unique<Win32DynamicLibrary>();
}

std::unique_ptr<IClipboard> createClipboard() { return std::make_unique<Win32Clipboard>(); }

std::unique_ptr<IProcess> createProcess() { return std::make_unique<Win32Process>(); }

} // namespace hbn::platform
