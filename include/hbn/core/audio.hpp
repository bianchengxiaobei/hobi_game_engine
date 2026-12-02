#pragma once

#include <cstdint>

namespace hbn {

enum class AudioBus : std::uint8_t { Master = 0, Music, Sfx, Voice };

enum class AudioReverbPreset : std::uint8_t {
    Off = 0,
    Generic,
    Room,
    Hall,
    Cave,
    Outdoor,
};

} // namespace hbn
