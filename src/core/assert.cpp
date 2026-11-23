#include <hbn/core/assert.hpp>

#include <atomic>
#include <cstdlib>

#include <hbn/core/log.hpp>

namespace hbn {

namespace {

std::atomic<AssertHandler> g_handler{nullptr};

void defaultAssertHandler(const AssertInfo& info) noexcept {
    HBN_LOG_ERROR("assert") << "assertion failed: " << info.expression << " at " << info.file << ':'
                            << info.line << " in " << info.function
                            << (info.message.empty() ? "" : " - ") << info.message;
#if !defined(NDEBUG)
    std::abort();
#endif
}

} // namespace

void setAssertHandler(AssertHandler handler) noexcept {
    g_handler.store(handler, std::memory_order_relaxed);
}

namespace detail {

void assertionFailed(const char* expression, const char* file, int line, const char* function,
                     std::string_view message) noexcept {
    const AssertInfo info{expression, file, line, function, message};
    AssertHandler handler = g_handler.load(std::memory_order_relaxed);
    if (handler == nullptr) {
        handler = defaultAssertHandler;
    }
    handler(info);
}

} // namespace detail

} // namespace hbn
