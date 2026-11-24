#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace hbn::scene::detail {

inline constexpr std::size_t kSceneEnvelopeHeaderSize = 24;

std::vector<std::byte> wrapScenePayload(std::span<const std::byte> payload);
bool unwrapScenePayload(std::span<const std::byte> bytes, std::vector<std::byte>& payload,
                        std::string* error);

} // namespace hbn::scene::detail
