#include <hbn/platform/crash_handler.hpp>

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <string>
#include <system_error>
#include <utility>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <dbghelp.h>

#include "win32_util.hpp"

namespace hbn::platform {

namespace {

std::wstring dumpPath(const std::string& directory, const std::string& reason) {
    std::string safe;
    for (const char c : reason) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '_' || c == '-') {
            safe.push_back(c);
        }
        if (safe.size() >= 32) {
            break;
        }
    }
    if (safe.empty()) {
        safe = "crash";
    }

    SYSTEMTIME time{};
    GetLocalTime(&time);
    char name[192]{};
    std::snprintf(name, sizeof(name), "hbn_%s_%04u%02u%02u_%02u%02u%02u_%lu.dmp", safe.c_str(),
                  time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond,
                  static_cast<unsigned long>(GetCurrentProcessId()));

    std::wstring path = win32::toWide(directory);
    if (!path.empty() && path.back() != L'\\' && path.back() != L'/') {
        path.push_back(L'\\');
    }
    path += win32::toWide(name);
    return path;
}

} // namespace

class Win32CrashHandler final : public ICrashHandler {
  public:
    ~Win32CrashHandler() override { uninstall(); }

    bool install(std::string_view dumpDirectory, std::string* error) override {
        if (dumpDirectory.empty()) {
            if (error != nullptr) {
                *error = "empty crash dump directory";
            }
            return false;
        }

        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(win32::toWide(dumpDirectory)),
                                            ec);
        if (ec) {
            if (error != nullptr) {
                *error = "failed to create crash dump directory: " + ec.message();
            }
            return false;
        }

        std::lock_guard lock(mutex_);
        if (installed_) {
            uninstallLocked();
        }
        directory_ = dumpDirectory;
        installed_ = true;
        active_.store(this, std::memory_order_release);
        previousFilter_ = SetUnhandledExceptionFilter(&Win32CrashHandler::filter);
        return true;
    }

    void uninstall() override {
        std::lock_guard lock(mutex_);
        uninstallLocked();
    }

    bool installed() const noexcept override { return installed_.load(std::memory_order_acquire); }

    Result<std::string> writeDump(std::string_view reason) override {
        std::lock_guard lock(mutex_);
        return writeDumpLocked(reason, nullptr);
    }

  private:
    static LONG WINAPI filter(EXCEPTION_POINTERS* info) {
        auto* self = active_.load(std::memory_order_acquire);
        if (self != nullptr) {
            return self->handleException(info);
        }
        return EXCEPTION_EXECUTE_HANDLER;
    }

    LONG handleException(EXCEPTION_POINTERS* info) noexcept {
        try {
            std::lock_guard lock(mutex_);
            writeDumpLocked("unhandled", info);
            if (previousFilter_ != nullptr) {
                return previousFilter_(info);
            }
        } catch (...) {
        }
        return EXCEPTION_EXECUTE_HANDLER;
    }

    void uninstallLocked() {
        if (!installed_) {
            return;
        }
        SetUnhandledExceptionFilter(previousFilter_);
        previousFilter_ = nullptr;
        active_.store(nullptr, std::memory_order_release);
        installed_.store(false, std::memory_order_release);
        directory_.clear();
    }

    Result<std::string> writeDumpLocked(std::string_view reason,
                                        EXCEPTION_POINTERS* exceptionInfo) {
        if (directory_.empty()) {
            return Result<std::string>::failure("crash handler is not installed");
        }

        const std::wstring path = dumpPath(directory_, std::string(reason));
        HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            return Result<std::string>::failure("CreateFile failed: " +
                                                std::to_string(GetLastError()));
        }

        MINIDUMP_EXCEPTION_INFORMATION exception{};
        MINIDUMP_EXCEPTION_INFORMATION* exceptionPtr = nullptr;
        if (exceptionInfo != nullptr) {
            exception.ThreadId = GetCurrentThreadId();
            exception.ExceptionPointers = exceptionInfo;
            exception.ClientPointers = FALSE;
            exceptionPtr = &exception;
        }

        const BOOL ok = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file,
                                          MiniDumpWithDataSegs, exceptionPtr, nullptr, nullptr);
        CloseHandle(file);
        if (!ok) {
            return Result<std::string>::failure("MiniDumpWriteDump failed: " +
                                                std::to_string(GetLastError()));
        }
        return Result<std::string>::success(win32::toUtf8(path));
    }

    static inline std::atomic<Win32CrashHandler*> active_{nullptr};

    std::mutex mutex_;
    std::string directory_;
    LPTOP_LEVEL_EXCEPTION_FILTER previousFilter_ = nullptr;
    std::atomic<bool> installed_{false};
};

std::unique_ptr<ICrashHandler> createCrashHandler() {
    return std::make_unique<Win32CrashHandler>();
}

} // namespace hbn::platform
