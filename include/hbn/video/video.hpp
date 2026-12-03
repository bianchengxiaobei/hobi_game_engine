#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <hbn/core/ids.hpp>
#include <hbn/scene/video_components.hpp>

namespace hbn {
class World;
namespace audio {
class AudioService;
}
namespace render {
class RenderDevice;
}
} // namespace hbn

namespace hbn::video {

enum class VideoPixelFormat : std::uint8_t { Unknown, I420, NV12, YV12, Other };
enum class VideoColorSpace : std::uint8_t { Unknown, BT601, BT709, BT2020 };
enum class VideoColorRange : std::uint8_t { Unknown, Limited, Full };
enum class VideoDecodeStatus : std::uint8_t { Frame, EndOfStream, Error };

struct VideoClipProbe {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    VideoPixelFormat pixelFormat = VideoPixelFormat::Unknown;
    double frameRate = 0.0;
    double durationSeconds = 0.0;
    bool hasAlpha = false;
    VideoColorSpace colorSpace = VideoColorSpace::Unknown;
    VideoColorRange colorRange = VideoColorRange::Unknown;
    bool hasAudio = false;
    std::uint32_t audioSampleRate = 0;
    std::uint16_t audioChannels = 0;
    std::string container;
    std::string videoCodec;
    std::string audioCodec;
};

struct VideoFrame {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    VideoPixelFormat format = VideoPixelFormat::Unknown;
    double ptsSeconds = 0.0;
    std::array<std::uint32_t, 3> strides{};
    std::array<std::vector<std::uint8_t>, 3> planes;
};

using VideoFramePtr = std::shared_ptr<const VideoFrame>;

struct VideoAudioFrame {
    double ptsSeconds = 0.0;
    std::uint32_t sampleRate = 0;
    std::uint16_t channels = 0;
    std::vector<float> samples;
};

struct VideoPlayerStatus {
    bool ready = false;
    bool playing = false;
    bool paused = false;
    bool finished = false;
    double time = 0.0;
    double duration = 0.0;
    std::uint64_t frameSerial = 0;
    std::uint32_t droppedFrames = 0;
    bool audioAvailable = false;
    bool audioActive = false;
    double audioTime = 0.0;
    bool subtitleActive = false;
    std::string subtitleText;
    std::string subtitleError;
};

struct VideoCaps {
    bool available = false;
    bool decode = false;
    bool gpuYuv = false;
    bool audio = false;
    bool subtitles = false;
    bool timeline = false;
    bool fullscreen = false;
    bool surface = false;
};

class VideoDecoder {
  public:
    VideoDecoder();
    ~VideoDecoder();

    VideoDecoder(const VideoDecoder&) = delete;
    VideoDecoder& operator=(const VideoDecoder&) = delete;
    VideoDecoder(VideoDecoder&&) = delete;
    VideoDecoder& operator=(VideoDecoder&&) = delete;

    bool openFile(std::string_view path, std::string* error = nullptr);
    bool openAsset(asset::AssetService& assets, std::string_view location,
                   std::string* error = nullptr);
    void close() noexcept;

    bool isOpen() const noexcept;
    const VideoClipProbe& probe() const noexcept;
    VideoDecodeStatus decodeNext(VideoFramePtr& frame, std::string* error = nullptr);
    VideoDecodeStatus decodeNext(VideoFramePtr& frame, std::vector<VideoAudioFrame>& audio,
                                 std::string* error = nullptr);
    bool seek(double seconds, std::string* error = nullptr);
    double time() const noexcept;
    bool finished() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

bool probeVideoClip(std::string_view path, VideoClipProbe& probe, std::string* error = nullptr);
bool probeVideoClip(asset::AssetService& assets, std::string_view location, VideoClipProbe& probe,
                    std::string* error = nullptr);

class VideoSystem {
  public:
    VideoSystem();
    ~VideoSystem();

    VideoSystem(const VideoSystem&) = delete;
    VideoSystem& operator=(const VideoSystem&) = delete;
    VideoSystem(VideoSystem&&) = delete;
    VideoSystem& operator=(VideoSystem&&) = delete;

    static VideoCaps caps() noexcept;

    // The service must outlive this system; pass nullptr before either is destroyed.
    void setAudioService(audio::AudioService* service) noexcept;
    // The service must outlive this system and is used to open raw video/subtitle
    // addresses; pass nullptr before either is destroyed.
    void setAssetService(asset::AssetService* service) noexcept;
    // The device must outlive this system. GPU YUV uploads run on the render
    // device; surface rendering remains unavailable until the external video
    // pass is registered.
    void setRenderDevice(render::RenderDevice* device) noexcept;

    bool update(World& world, float deltaSeconds, std::string* error = nullptr);

    VideoPlayerStatus playerStatus(PersistentId id) const noexcept;
    VideoFramePtr playerFrame(PersistentId id) const noexcept;

    void reset() noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::video
