#pragma once

#include <string_view>

namespace hbn {

struct AssertInfo {
    const char* expression;
    const char* file;
    int line;
    const char* function;
    std::string_view message;
};

using AssertHandler = void (*)(const AssertInfo&) noexcept;

void setAssertHandler(AssertHandler handler) noexcept;

namespace detail {

void assertionFailed(const char* expression, const char* file, int line, const char* function,
                     std::string_view message) noexcept;

}

} // namespace hbn

#define HBN_ASSERT(expression)                                                                     \
    ((expression) ? static_cast<void>(0)                                                           \
                  : ::hbn::detail::assertionFailed(#expression, __FILE__, __LINE__, __func__,      \
                                                   std::string_view{}))

#define HBN_ASSERT_MSG(expression, message)                                                        \
    ((expression)                                                                                  \
         ? static_cast<void>(0)                                                                    \
         : ::hbn::detail::assertionFailed(#expression, __FILE__, __LINE__, __func__, (message)))
