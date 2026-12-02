#include <hbn/core/profile.hpp>

#include <atomic>
#include <cstdlib>
#include <cstring>

namespace hbn::profile {
namespace {

bool environmentEnabled() noexcept {
    char* value = nullptr;
#if defined(_MSC_VER)
    std::size_t length = 0;
    if (_dupenv_s(&value, &length, "HBN_TRACY") != 0) {
        return false;
    }
#else
    value = std::getenv("HBN_TRACY");
#endif
    if (value == nullptr || value[0] == '\0') {
#if defined(_MSC_VER)
        std::free(value);
#endif
        return false;
    }
    const bool enabled = std::strcmp(value, "0") != 0 && std::strcmp(value, "false") != 0 &&
                         std::strcmp(value, "off") != 0 && std::strcmp(value, "no") != 0;
#if defined(_MSC_VER)
    std::free(value);
#endif
    return enabled;
}

std::atomic<bool> g_tracyEnabled{environmentEnabled()};

} // namespace

bool tracyEnabled() noexcept { return g_tracyEnabled.load(std::memory_order_relaxed); }

void setTracyEnabled(bool enabled) noexcept {
    g_tracyEnabled.store(enabled, std::memory_order_relaxed);
}

} // namespace hbn::profile
