#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace hbn {

inline constexpr std::size_t kUiKeyCount = 256;

/// Per-frame UI input state produced by InputService.
///
/// Key indices use virtual-key values so the platform-neutral UI module can
/// map them without including insys. Gamepad navigation is exposed as virtual
/// arrow/Enter/Escape key states.
struct InputUiFrame {
    bool available = false;
    bool pointerAvailable = false;
    float pointerX = 0.0f;
    float pointerY = 0.0f;
    std::uint8_t buttons = 0;
    float wheelX = 0.0f;
    float wheelY = 0.0f;
    std::array<bool, kUiKeyCount> keys{};
    std::vector<char32_t> text;
};

inline constexpr std::uint8_t kUiPointerLeft = 1u << 0;
inline constexpr std::uint8_t kUiPointerRight = 1u << 1;
inline constexpr std::uint8_t kUiPointerMiddle = 1u << 2;

} // namespace hbn
