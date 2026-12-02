#pragma once

#include <cstdint>
#include <string>

#include <hbn/asset/asset.hpp>
#include <hbn/core/math.hpp>

namespace hbn {

enum class VideoRenderMode : std::uint8_t { Fullscreen = 0, Surface = 1 };
enum class VideoAspectMode : std::uint8_t { Fit = 0, Cover = 1, Stretch = 2 };

struct VideoPlayer {
    asset::AssetGuid clip{};
    std::string assetPath;
    bool playOnAwake = true;
    bool paused = false;
    bool loop = false;
    bool muted = false;
    bool muteEmbeddedAudio = false;
    float volume = 1.0f;
    float playbackSpeed = 1.0f;

    VideoRenderMode renderMode = VideoRenderMode::Surface;
    VideoAspectMode aspectMode = VideoAspectMode::Fit;
    Vec2 surfaceSize{1.0f, 0.5625f};
    bool doubleSided = false;
    bool receiveScenePostProcess = true;

    std::string subtitlePath;
    bool subtitlesEnabled = true;

    std::int32_t sortingLayer = 0;
    std::int32_t sortingOrder = 0;
    std::int32_t rendererPriority = 0;

    bool restartRequested = false;
    bool seekRequested = false;
    double seekTime = 0.0;

    friend bool operator==(const VideoPlayer&, const VideoPlayer&) = default;
};

} // namespace hbn
