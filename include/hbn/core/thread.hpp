#pragma once

#include <cstdint>
#include <string_view>

namespace hbn {

enum class ThreadPriority : std::uint8_t { Lowest = 0, BelowNormal, Normal, AboveNormal, Highest };

void setCurrentThreadName(std::string_view name) noexcept;
std::string_view currentThreadName() noexcept;

void setCurrentThreadPriority(ThreadPriority priority) noexcept;
ThreadPriority currentThreadPriority() noexcept;

} // namespace hbn
