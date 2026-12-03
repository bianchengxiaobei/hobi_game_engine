#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>

#include <hbn/asset/asset.hpp>
#include <hbn/core/audio.hpp>
#include <hbn/core/ids.hpp>
#include <hbn/core/math.hpp>

namespace hbn {

class World;

namespace timeline {
struct TimelineAudioEvent;
}

namespace audio {

using AudioClipId = std::uint32_t;
using AudioVoiceId = std::uint32_t;
using hbn::AudioBus;
using hbn::AudioReverbPreset;

enum class AudioStreamKind : std::uint8_t {
    Clip = 0,
    File,
    Memory,
    Asset,
    Pcm,
};

struct AudioClipInfo {
    std::uint32_t sampleRate = 0;
    std::uint16_t channels = 0;
    double duration = 0.0;
};

struct AudioDeviceConfig {
    bool requestHrtf = false;
    bool requestEfx = true;
    bool openDevice = true;
};

struct AudioReverbSettings {
    bool enabled = false;
    float density = 1.0f;
    float diffusion = 1.0f;
    float gain = 0.32f;
    float gainHighFrequency = 0.5f;
    float decayTime = 1.5f;
};

AudioReverbSettings makeReverbPreset(AudioReverbPreset preset) noexcept;

struct AudioLowPassSettings {
    bool enabled = false;
    float gain = 1.0f;
    float gainHighFrequency = 1.0f;
};

struct AudioOcclusionSettings {
    float amount = 0.0f;
    float gain = 1.0f;
    float lowPassGain = 1.0f;
    float lowPassGainHighFrequency = 1.0f;
};

struct AudioEnvironmentZone {
    Vec3 center{};
    Vec3 halfExtents{1.0f, 1.0f, 1.0f};
    AudioReverbPreset preset = AudioReverbPreset::Generic;
    std::int32_t priority = 0;
    float transitionSeconds = 0.5f;
    bool enabled = true;
};

struct AudioDeviceInfo {
    bool deviceAvailable = false;
    bool efxRequested = false;
    bool efxAvailable = false;
    std::uint32_t auxiliarySends = 0;
    bool hrtfRequested = false;
    bool hrtfAvailable = false;
    bool hrtfEnabled = false;
    std::string hrtfSpecifier;
};

struct AudioPlayRequest {
    AudioClipId clip{};
    AudioBus bus = AudioBus::Sfx;
    Vec3 position{};
    float volume = 1.0f;
    float pitch = 1.0f;
    bool loop = false;
    bool spatial = true;
    float minDistance = 1.0f;
    float maxDistance = 500.0f;
};

struct AudioPcmStreamDesc {
    std::uint32_t sampleRate = 48000;
    std::uint16_t channels = 2;
    AudioBus bus = AudioBus::Music;
    Vec3 position{};
    bool spatial = false;
    float volume = 1.0f;
    // VideoSystem restarts the voice at loop boundaries; pushPcm() callers
    // own generic rewind/seek policy.
    bool loop = false;
};

struct AudioVoiceInfo {
    AudioClipId clip{};
    AudioBus bus = AudioBus::Sfx;
    Vec3 position{};
    float gain = 0.0f;
    float occlusion = 0.0f;
    bool active = false;
    bool paused = false;
    bool streaming = false;
};

struct AudioStreamInfo {
    AudioStreamKind kind = AudioStreamKind::Clip;
    AudioClipId clip{};
    std::string source;
    std::uint32_t sampleRate = 0;
    std::uint16_t channels = 0;
    std::uint32_t chunkFrames = 0;
    std::uint32_t queuedBuffers = 0;
    std::uint64_t decodedFrames = 0;
    double duration = 0.0;
    bool active = false;
    bool loop = false;
    bool finished = false;
};

struct AudioStats {
    bool deviceAvailable = false;
    std::size_t clips = 0;
    std::size_t voices = 0;
    std::size_t playing = 0;
    std::size_t streams = 0;
};

// OpenAL-backed audio service. When no device can be opened the service keeps
// logical voices so callers/tests can still exercise scheduling.
class AudioService {
  public:
    AudioService();
    ~AudioService();

    AudioService(const AudioService&) = delete;
    AudioService& operator=(const AudioService&) = delete;

    bool initialize(std::string* error = nullptr);
    bool initialize(const AudioDeviceConfig& config, std::string* error = nullptr);
    void shutdown();
    bool initialized() const noexcept;
    bool deviceAvailable() const noexcept;
    AudioDeviceInfo deviceInfo() const;

    AudioClipId loadWav(std::string_view name, std::span<const std::byte> bytes,
                        std::string* error = nullptr);
    AudioClipId loadWav(asset::AssetService& assets, std::string_view location,
                        std::string* error = nullptr);
    void unloadClip(AudioClipId clip);
    AudioClipId findClip(std::string_view name) const noexcept;
    AudioClipInfo clipInfo(AudioClipId clip) const noexcept;

    AudioVoiceId play(const AudioPlayRequest& request, std::string* error = nullptr);
    // Queues clip samples through OpenAL stream buffers instead of one buffer.
    AudioVoiceId playStream(const AudioPlayRequest& request, std::uint32_t chunkFrames = 4096,
                            std::string* error = nullptr);
    // Opens a UTF-8 WAV/OGG path; a background decoder fills chunks and update()
    // queues them into OpenAL.
    AudioVoiceId playFileStream(std::string_view path, const AudioPlayRequest& request,
                                std::uint32_t chunkFrames = 4096, std::string* error = nullptr);
    // Copies WAV/OGG bytes into a stream source and decodes ahead on the
    // background stream decoder.
    AudioVoiceId playMemoryStream(std::string_view name, std::span<const std::byte> bytes,
                                  const AudioPlayRequest& request, std::uint32_t chunkFrames = 4096,
                                  std::string* error = nullptr);
    // Opens an AssetService raw range reader and decodes ahead on the background
    // stream decoder. WAV reads package ranges on demand; OGG falls back to one
    // materialized copy because stb_vorbis needs the full stream. The reader keeps
    // the package bundle alive for the voice lifetime.
    AudioVoiceId playAssetStream(asset::AssetService& assets, std::string_view location,
                                 const AudioPlayRequest& request, std::uint32_t chunkFrames = 4096,
                                 std::string* error = nullptr);
    // Creates a logical PCM voice that stays available without an audio device.
    // Samples are float32 interleaved; call pushPcm() on the main thread.
    AudioVoiceId playPcmStream(const AudioPcmStreamDesc& desc, std::string* error = nullptr);
    bool pushPcm(AudioVoiceId voice, std::span<const float> interleaved,
                 std::string* error = nullptr);
    bool setPcmStreamPaused(AudioVoiceId voice, bool paused);
    bool setPcmStreamTime(AudioVoiceId voice, double seconds);
    double pcmStreamTime(AudioVoiceId voice) const noexcept;
    void stop(AudioVoiceId voice, float fadeSeconds = 0.0f);
    void stopAll();
    void setVoiceTime(AudioVoiceId voice, double seconds);
    void setVoiceVolume(AudioVoiceId voice, float volume);
    void setVoicePitch(AudioVoiceId voice, float pitch);
    void setVoicePan(AudioVoiceId voice, float pan);
    void setVoicePosition(AudioVoiceId voice, Vec3 position);
    void setVoiceSpatial(AudioVoiceId voice, bool spatial);
    void setVoiceOcclusion(AudioVoiceId voice, const AudioOcclusionSettings& settings);
    AudioOcclusionSettings voiceOcclusion(AudioVoiceId voice) const;
    AudioVoiceInfo voiceInfo(AudioVoiceId voice) const noexcept;
    AudioStreamInfo streamInfo(AudioVoiceId voice) const;

    void setBusGain(AudioBus bus, float gain);
    float busGain(AudioBus bus) const noexcept;
    void setBusReverb(AudioBus bus, const AudioReverbSettings& settings);
    void setBusReverbPreset(AudioBus bus, AudioReverbPreset preset, double transitionSeconds = 0.0);
    AudioReverbSettings busReverb(AudioBus bus) const noexcept;
    bool busReverbTransitioning(AudioBus bus) const noexcept;
    void setBusLowPass(AudioBus bus, const AudioLowPassSettings& settings);
    AudioLowPassSettings busLowPass(AudioBus bus) const noexcept;
    void setEnvironmentZones(std::span<const AudioEnvironmentZone> zones);
    void clearEnvironmentZones();
    std::size_t environmentZoneCount() const noexcept;
    std::int32_t activeEnvironmentZone() const noexcept;
    AudioReverbSettings environmentReverb() const noexcept;
    bool environmentReverbTransitioning() const noexcept;

    void setListener(Vec3 position, Quat rotation) noexcept;
    void update(double deltaSeconds = 0.0);

    // Applies one Timeline audio event. The clip is resolved by the path used
    // when loadWav() registered it.
    void consumeTimelineEvent(const timeline::TimelineAudioEvent& event, World& world);

    AudioStats stats() const noexcept;

  private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

struct AudioSystemStats {
    std::size_t sources = 0;
    std::size_t voices = 0;
    std::size_t started = 0;
    std::size_t missingClips = 0;
    std::size_t capped = 0;
    std::size_t virtualized = 0;
    std::size_t preempted = 0;
    std::size_t listenerUpdates = 0;
    std::size_t environmentZones = 0;
    std::size_t occludedSources = 0;
};

// Drives OpenAL voices from AudioSource/AudioListener components. The resolver
// maps an AudioSource clip GUID to a clip loaded in AudioService; when absent,
// setAssetService() resolves GUIDs through AssetService::findByGuid. Resolvers
// may return 0 until the clip is available. Call reset() before destroying the
// referenced AudioService or AssetService.
class AudioSystem {
  public:
    using ClipResolver = std::function<AudioClipId(const asset::AssetGuid&)>;
    using OcclusionResolver = std::function<float(World&, PersistentId, Vec3, Vec3)>;

    explicit AudioSystem(AudioService& service);
    ~AudioSystem();

    AudioSystem(const AudioSystem&) = delete;
    AudioSystem& operator=(const AudioSystem&) = delete;
    AudioSystem(AudioSystem&&) = delete;
    AudioSystem& operator=(AudioSystem&&) = delete;

    void setClipResolver(ClipResolver resolver);
    void setOcclusionResolver(OcclusionResolver resolver);
    // The asset service must outlive this system; pass nullptr before teardown.
    void setAssetService(asset::AssetService* assets) noexcept;
    void setMaxVoices(std::size_t maxVoices) noexcept;
    // Unloads clips resolved by this system so a later update reloads them from
    // the current AssetService pack. Does not stop already-playing voices.
    void clearClipCache() noexcept;
    // Stops all AudioService voices, unloads the system clip cache, and keeps
    // existing AudioSource slots from auto-restarting on playOnAwake. Call after
    // switching the AssetService active language pack.
    void handleLocaleChanged() noexcept;

    bool update(World& world, std::string* error = nullptr);
    bool update(World& world, float deltaSeconds, std::string* error = nullptr);
    void reset() noexcept;

    const AudioSystemStats& stats() const noexcept;

  private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace audio
} // namespace hbn
