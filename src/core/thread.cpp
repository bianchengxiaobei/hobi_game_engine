#include <hbn/core/thread.hpp>

#include <string>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(__APPLE__)
#include <pthread.h>
#include <sys/resource.h>
#elif defined(__linux__)
#include <pthread.h>
#include <sys/resource.h>
#endif

namespace hbn {

namespace {

thread_local std::string g_threadName;
thread_local ThreadPriority g_threadPriority = ThreadPriority::Normal;

} // namespace

void setCurrentThreadName(std::string_view name) noexcept {
    g_threadName.assign(name);

#if defined(_WIN32)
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
#elif defined(__APPLE__)
    const std::string copy(name.substr(0, 63));
    pthread_setname_np(copy.c_str());
#elif defined(__linux__)
    const std::string copy(name.substr(0, 15));
    pthread_setname_np(pthread_self(), copy.c_str());
#else
    static_cast<void>(name);
#endif
}

std::string_view currentThreadName() noexcept { return g_threadName; }

void setCurrentThreadPriority(ThreadPriority priority) noexcept {
    g_threadPriority = priority;

#if defined(_WIN32)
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
#elif defined(__APPLE__) || defined(__linux__)
    int niceValue = 0;
    switch (priority) {
    case ThreadPriority::Lowest:
        niceValue = 10;
        break;
    case ThreadPriority::BelowNormal:
        niceValue = 5;
        break;
    case ThreadPriority::Normal:
        niceValue = 0;
        break;
    case ThreadPriority::AboveNormal:
        niceValue = -5;
        break;
    case ThreadPriority::Highest:
        niceValue = -10;
        break;
    }
    setpriority(PRIO_PROCESS, 0, niceValue);
#else
    static_cast<void>(priority);
#endif
}

ThreadPriority currentThreadPriority() noexcept { return g_threadPriority; }

} // namespace hbn
