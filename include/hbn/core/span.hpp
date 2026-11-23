#pragma once

#include <cstddef>
#include <span>

namespace hbn {

template <typename T, std::size_t Extent = std::dynamic_extent> using Span = std::span<T, Extent>;

using ByteSpan = std::span<const std::byte>;
using MutableByteSpan = std::span<std::byte>;

} // namespace hbn
