#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <hbn/core/thread.hpp>

#include <string>

namespace hbn {

namespace {

thread_local std::string g_threadName;
thread_local ThreadPriority g_threadPriority = ThreadPriority::Normal;

} // namespace

void setCurrentThreadName(std::string_view name) noexcept {
    g_threadName.assign(name);

    const int length =
        MultiByteToWideChar(CP_UTF8, 0, name.data(), static_cast<int>(name.size()), nullptr, 0);
    if (length > 0) {
        std::wstring wide(static_cast<std::size_t>(length), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, name.data(), static_cast<int>(name.size()), wide.data(),
                            length);
        SetThreadDescription(GetCurrentThread(), wide.c_str());
    } else {
        SetThreadDescription(GetCurrentThread(), L"");
    }
}

std::string_view currentThreadName() noexcept { return g_threadName; }

void setCurrentThreadPriority(ThreadPriority priority) noexcept {
    g_threadPriority = priority;

    int nativePriority = THREAD_PRIORITY_NORMAL;
    switch (priority) {
    case ThreadPriority::Lowest:
        nativePriority = THREAD_PRIORITY_LOWEST;
        break;
    case ThreadPriority::BelowNormal:
        nativePriority = THREAD_PRIORITY_BELOW_NORMAL;
        break;
    case ThreadPriority::Normal:
        nativePriority = THREAD_PRIORITY_NORMAL;
        break;
    case ThreadPriority::AboveNormal:
        nativePriority = THREAD_PRIORITY_ABOVE_NORMAL;
        break;
    case ThreadPriority::Highest:
        nativePriority = THREAD_PRIORITY_HIGHEST;
        break;
    }
    SetThreadPriority(GetCurrentThread(), nativePriority);
}

ThreadPriority currentThreadPriority() noexcept { return g_threadPriority; }

} // namespace hbn
