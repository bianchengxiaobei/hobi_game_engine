#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <pthread.h>
#include <sys/resource.h>
#include <sys/types.h>

#include <hbn/core/thread.hpp>

#include <string>

namespace hbn {

namespace {

thread_local std::string g_threadName;
thread_local ThreadPriority g_threadPriority = ThreadPriority::Normal;

} // namespace

void setCurrentThreadName(std::string_view name) noexcept {
    g_threadName.assign(name);

    const std::string copy(name.substr(0, 15));
    pthread_setname_np(pthread_self(), copy.c_str());
}

std::string_view currentThreadName() noexcept { return g_threadName; }

void setCurrentThreadPriority(ThreadPriority priority) noexcept {
    g_threadPriority = priority;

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
}

ThreadPriority currentThreadPriority() noexcept { return g_threadPriority; }

} // namespace hbn
