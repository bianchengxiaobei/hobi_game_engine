#pragma once

#include <cstdint>

namespace hbn {

struct HbnVideoPlayerV1 {
    std::uint32_t structSize = sizeof(HbnVideoPlayerV1);
    std::uint32_t version = 1;
    char assetPath[260] = {};
    char subtitlePath[260] = {};
    std::uint32_t renderMode = 1;
    std::uint32_t aspectMode = 0;
    float surfaceWidth = 1.0f;
    float surfaceHeight = 0.5625f;
    float volume = 1.0f;
    float playbackSpeed = 1.0f;
    std::int32_t sortingLayer = 0;
    std::int32_t sortingOrder = 0;
    std::int32_t rendererPriority = 0;
    std::uint8_t playOnAwake = 1;
    std::uint8_t paused = 0;
    std::uint8_t loop = 0;
    std::uint8_t muted = 0;
    std::uint8_t muteEmbeddedAudio = 0;
    std::uint8_t doubleSided = 0;
    std::uint8_t receiveScenePostProcess = 1;
    std::uint8_t subtitlesEnabled = 1;
};

static_assert(sizeof(HbnVideoPlayerV1) == 572, "HbnVideoPlayerV1 ABI layout changed");

enum class HbnVideoOp : std::uint32_t {
    Play = 0,
    Pause = 1,
    Stop = 2,
    Restart = 3,
    Seek = 4,
};

} // namespace hbn
