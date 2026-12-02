#pragma once

#include <cstdint>

namespace hbn {

// Fixed-layout bridge used by the C# scripting API. Version 2 appends
// softDistance; the host callback table remains ABI v3. Strings are UTF-8 and
// null-terminated when they fit; curve fields expose start/end endpoints.
struct HbnVfxEmitterV1 {
    std::uint32_t structSize = sizeof(HbnVfxEmitterV1);
    std::uint32_t version = 2;
    char effectName[64]{};
    char assetPath[260]{};
    float emissionRate = 32.0f;
    float lifetime = 1.0f;
    float startSpeed = 1.0f;
    float gravity[3]{0.0f, -9.81f, 0.0f};
    float size = 0.1f;
    float duration = 1.0f;
    float colorStart[4]{1.0f, 1.0f, 1.0f, 1.0f};
    float colorEnd[4]{1.0f, 1.0f, 1.0f, 1.0f};
    float sizeStart = 1.0f;
    float sizeEnd = 1.0f;
    float alphaStart = 1.0f;
    float alphaEnd = 1.0f;
    float emissionStart = 1.0f;
    float emissionEnd = 1.0f;
    std::uint32_t maxParticles = 256;
    std::uint32_t seed = 0;
    std::int32_t sortingLayer = 0;
    std::int32_t sortingOrder = 0;
    std::int32_t rendererPriority = 0;
    float playRate = 1.0f;
    std::uint8_t looping = 1;
    std::uint8_t playing = 1;
    std::uint8_t playOnAwake = 1;
    std::uint8_t softParticles = 1;
    std::uint8_t unlit = 1;
    std::uint8_t gpuUseEffectDesc = 0;
    float softDistance = 0.1f;
};

static_assert(sizeof(HbnVfxEmitterV1) == 456, "HbnVfxEmitterV1 ABI layout changed");

enum class HbnVfxOp : std::uint32_t {
    Play = 0,
    Pause = 1,
    Restart = 2,
    Step = 3,
    SetPlayRate = 4,
};

} // namespace hbn
