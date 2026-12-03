#include <hbn/video/video.hpp>

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <hbn/asset/asset.hpp>
#include <hbn/audio/audio.hpp>
#include <hbn/render/render_device.hpp>
#include <hbn/render/world_transform.hpp>
#include <hbn/video/subtitle.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_HAS_HBG)
#include <hbn/components/render.hpp>
#endif

namespace hbn::video {
namespace {

constexpr std::size_t kFrameQueueCapacity = 4;
constexpr std::size_t kAudioQueueCapacity = 128;
constexpr std::size_t kMaxActivePlayers = 4;

Mat4 entityWorldMatrix(World& world, const entt::entity entity) {
#if defined(HBN_HAS_HBG)
    if (const auto* localToWorld = world.registry().try_get<components::LocalToWorld>(entity)) {
        return localToWorld->value;
    }
#endif
    if (const auto* worldTransform = world.registry().try_get<WorldTransform>(entity)) {
        return worldTransform->value;
    }
    return Mat4::identity();
}

std::string subtitlePathForPlayer(const VideoPlayer& player, asset::AssetService* assets) {
    if (!player.subtitlePath.empty()) {
        return player.subtitlePath;
    }
    if (player.assetPath.empty()) {
        return {};
    }
    std::filesystem::path path(player.assetPath);
    path.replace_extension(".vtt");
    const std::string derived = path.string();
    if (assets != nullptr && assets->find(derived).has_value()) {
        return derived;
    }
    std::error_code error;
    if (!std::filesystem::exists(path, error)) {
        return {};
    }
    return path.string();
}

bool readAssetText(asset::AssetService& assets, std::string_view location, std::string& output,
                   std::string* error) {
    constexpr std::uint64_t kMaxSubtitleBytes = 4U * 1024U * 1024U;
    auto reader = assets.openRaw(location, error);
    if (!reader) {
        return false;
    }
    if (!reader->valid()) {
        if (error != nullptr) {
            *error = "raw asset reader is invalid: " + std::string(location);
        }
        return false;
    }
    if (reader->size() > kMaxSubtitleBytes) {
        if (error != nullptr) {
            *error = "subtitle asset is too large: " + std::string(location);
        }
        return false;
    }
    output.resize(static_cast<std::size_t>(reader->size()));
    if (!output.empty() &&
        !reader->read(
            0, std::span<std::byte>(reinterpret_cast<std::byte*>(output.data()), output.size()),
            error)) {
        output.clear();
        return false;
    }
    return true;
}

struct QueuedFrame {
    std::uint64_t generation = 0;
    VideoFramePtr frame;
};

struct PlayerRuntime {
    PersistentId id{};
    std::string path;
    std::unique_ptr<VideoDecoder> decoder;
    VideoClipProbe probe;
    std::thread worker;

    mutable std::mutex mutex;
    std::condition_variable wake;
    std::deque<QueuedFrame> queue;
    std::deque<VideoAudioFrame> audioQueue;
    std::uint64_t generation = 0;
    bool stop = false;
    bool seekPending = false;
    double seekSeconds = 0.0;
    bool inputEnded = false;
    bool failed = false;
    std::string error;
    std::uint32_t audioVoice = 0;

    bool playing = false;
    bool paused = false;
    bool finished = false;
    bool ready = false;
    bool loop = false;
    bool audioAvailable = false;
    double audioTime = 0.0;
    double time = 0.0;
    double duration = 0.0;
    VideoSubtitleTrack subtitles;
    std::string subtitleSourcePath;
    std::string subtitlePath;
    std::string subtitleError;
    std::string subtitleText;
    bool subtitlesEnabled = true;
    VideoFramePtr current;
    std::uint64_t frameSerial = 0;
    std::uint32_t droppedFrames = 0;
    std::uint64_t uploadedFrameSerial = 0;
};

void requestSeekLocked(PlayerRuntime& runtime, double seconds) {
    runtime.droppedFrames += static_cast<std::uint32_t>(runtime.queue.size());
    runtime.queue.clear();
    runtime.audioQueue.clear();
    runtime.seekPending = true;
    runtime.seekSeconds = seconds;
    runtime.inputEnded = false;
    runtime.failed = false;
    runtime.error.clear();
    runtime.finished = false;
    runtime.ready = false;
    runtime.current.reset();
    runtime.time = seconds;
    ++runtime.generation;
    runtime.wake.notify_all();
}

void workerLoop(PlayerRuntime& runtime) {
    std::uint64_t generation = runtime.generation;
    std::vector<VideoAudioFrame> audio;
    for (;;) {
        double seekTime = 0.0;
        bool performSeek = false;
        {
            std::unique_lock lock(runtime.mutex);
            runtime.wake.wait(lock, [&runtime] {
                return runtime.stop || runtime.seekPending ||
                       (!runtime.inputEnded && !runtime.failed &&
                        runtime.queue.size() < kFrameQueueCapacity &&
                        runtime.audioQueue.size() < kAudioQueueCapacity);
            });
            if (runtime.stop) {
                return;
            }
            if (runtime.seekPending) {
                performSeek = true;
                seekTime = runtime.seekSeconds;
                runtime.seekPending = false;
                runtime.queue.clear();
                runtime.audioQueue.clear();
                runtime.inputEnded = false;
                runtime.failed = false;
                runtime.error.clear();
                generation = runtime.generation;
            }
        }

        if (performSeek) {
            std::string seekError;
            if (!runtime.decoder->seek(seekTime, &seekError)) {
                std::lock_guard lock(runtime.mutex);
                runtime.failed = true;
                runtime.error = std::move(seekError);
                runtime.wake.notify_all();
            }
            continue;
        }

        VideoFramePtr frame;
        audio.clear();
        std::string decodeError;
        const VideoDecodeStatus status = runtime.decoder->decodeNext(frame, audio, &decodeError);

        std::lock_guard lock(runtime.mutex);
        if (runtime.stop) {
            return;
        }
        if (generation != runtime.generation) {
            continue;
        }
        if (!audio.empty()) {
            for (VideoAudioFrame& chunk : audio) {
                runtime.audioQueue.push_back(std::move(chunk));
            }
            runtime.wake.notify_all();
        }
        if (status == VideoDecodeStatus::Frame) {
            if (runtime.queue.size() < kFrameQueueCapacity) {
                runtime.queue.push_back(QueuedFrame{generation, std::move(frame)});
            }
            runtime.wake.notify_all();
        } else if (status == VideoDecodeStatus::EndOfStream) {
            runtime.inputEnded = true;
            runtime.wake.notify_all();
        } else {
            runtime.failed = true;
            runtime.error = std::move(decodeError);
            runtime.wake.notify_all();
        }
    }
}

void stopRuntime(PlayerRuntime& runtime, audio::AudioService* audio) {
    std::uint32_t audioVoice = 0;
    {
        std::lock_guard lock(runtime.mutex);
        runtime.stop = true;
        audioVoice = runtime.audioVoice;
        runtime.audioVoice = 0;
    }
    runtime.wake.notify_all();
    if (runtime.worker.joinable()) {
        runtime.worker.join();
    }
    if (audio != nullptr && audioVoice != 0) {
        audio->stop(audioVoice);
    }
}

} // namespace

struct VideoSystem::Impl {
    std::unordered_map<PersistentId, std::unique_ptr<PlayerRuntime>, PersistentIdHash> players;
    audio::AudioService* audio = nullptr;
    asset::AssetService* assets = nullptr;
    render::RenderDevice* renderDevice = nullptr;

    ~Impl() { stopAll(); }

    void stopAll() noexcept {
        for (auto& entry : players) {
            if (entry.second != nullptr) {
                stopRuntime(*entry.second, audio);
            }
        }
        players.clear();
    }

    void releaseAudioVoices() noexcept {
        if (audio == nullptr) {
            return;
        }
        for (auto& entry : players) {
            PlayerRuntime& runtime = *entry.second;
            std::uint32_t voice = 0;
            {
                std::lock_guard lock(runtime.mutex);
                voice = runtime.audioVoice;
                runtime.audioVoice = 0;
                runtime.audioTime = 0.0;
                runtime.audioQueue.clear();
            }
            if (voice != 0) {
                audio->stop(voice);
            }
        }
    }

    void stopAudioVoice(PlayerRuntime& runtime) noexcept {
        std::uint32_t voice = 0;
        {
            std::lock_guard lock(runtime.mutex);
            voice = runtime.audioVoice;
            runtime.audioVoice = 0;
            runtime.audioTime = 0.0;
            runtime.audioQueue.clear();
        }
        if (audio != nullptr && voice != 0) {
            audio->stop(voice);
        }
    }

    std::uint32_t ensureAudioVoice(PlayerRuntime& runtime, const VideoPlayer& player,
                                   const double speed, const Vec3 position) {
        if (audio == nullptr || !runtime.probe.hasAudio || player.muted ||
            player.muteEmbeddedAudio) {
            stopAudioVoice(runtime);
            return 0;
        }
        double time = 0.0;
        bool paused = false;
        std::uint32_t voice = 0;
        {
            std::lock_guard lock(runtime.mutex);
            voice = runtime.audioVoice;
            time = runtime.time;
            paused = runtime.paused || !runtime.playing;
        }
        if (voice == 0) {
            audio::AudioPcmStreamDesc desc;
            desc.sampleRate = 48000;
            desc.channels = 2;
            desc.bus =
                player.renderMode == VideoRenderMode::Fullscreen ? AudioBus::Music : AudioBus::Sfx;
            desc.spatial = player.renderMode == VideoRenderMode::Surface;
            desc.position = position;
            desc.volume = player.volume;
            voice = audio->playPcmStream(desc, nullptr);
            if (voice == 0) {
                return 0;
            }
            audio->setPcmStreamTime(voice, time);
            std::lock_guard lock(runtime.mutex);
            runtime.audioVoice = voice;
        }
        audio->setVoiceVolume(voice, player.volume);
        audio->setVoicePitch(voice, speed > 0.0 ? static_cast<float>(speed) : 1.0f);
        audio->setVoicePosition(voice, position);
        audio->setPcmStreamPaused(voice, paused || speed <= 0.0);
        return voice;
    }

    void drainAudio(PlayerRuntime& runtime, const bool muted) {
        std::vector<VideoAudioFrame> chunks;
        {
            std::lock_guard lock(runtime.mutex);
            while (!runtime.audioQueue.empty()) {
                chunks.push_back(std::move(runtime.audioQueue.front()));
                runtime.audioQueue.pop_front();
            }
            runtime.wake.notify_all();
        }
        if (audio == nullptr || muted || runtime.audioVoice == 0) {
            return;
        }
        for (const VideoAudioFrame& chunk : chunks) {
            audio->pushPcm(runtime.audioVoice, chunk.samples, nullptr);
        }
    }

    void loadSubtitles(PlayerRuntime& runtime, const VideoPlayer& player) {
        runtime.subtitleSourcePath = player.subtitlePath;
        runtime.subtitlePath = subtitlePathForPlayer(player, assets);
        runtime.subtitles.clear();
        runtime.subtitleError.clear();
        runtime.subtitleText.clear();
        if (runtime.subtitlePath.empty()) {
            return;
        }
        std::string subtitleError;
        bool loaded = false;
        if (assets != nullptr && assets->find(runtime.subtitlePath).has_value()) {
            std::string text;
            loaded = readAssetText(*assets, runtime.subtitlePath, text, &subtitleError) &&
                     runtime.subtitles.parse(text, &subtitleError);
        } else {
            loaded = runtime.subtitles.loadFile(runtime.subtitlePath, &subtitleError);
        }
        if (!loaded) {
            runtime.subtitleError = std::move(subtitleError);
        }
    }

    std::unique_ptr<PlayerRuntime> createRuntime(PersistentId id, const VideoPlayer& player,
                                                 std::string& error) {
        auto runtime = std::make_unique<PlayerRuntime>();
        runtime->id = id;
        runtime->path = player.assetPath;
        runtime->loop = player.loop;
        runtime->playing = player.playOnAwake;
        runtime->paused = player.paused;
        runtime->subtitlesEnabled = player.subtitlesEnabled;
        loadSubtitles(*runtime, player);
        runtime->decoder = std::make_unique<VideoDecoder>();

        std::string openError;
        const bool packaged = assets != nullptr && assets->find(player.assetPath).has_value();
        const bool opened = packaged
                                ? runtime->decoder->openAsset(*assets, player.assetPath, &openError)
                                : runtime->decoder->openFile(player.assetPath, &openError);
        if (!opened) {
            runtime->failed = true;
            runtime->error = std::move(openError);
            error = runtime->error;
            return runtime;
        }
        runtime->probe = runtime->decoder->probe();
        runtime->audioAvailable = runtime->probe.hasAudio;
        runtime->duration = runtime->probe.durationSeconds;
        runtime->worker = std::thread(workerLoop, std::ref(*runtime));
        return runtime;
    }
};

VideoSystem::VideoSystem() : impl_(std::make_unique<Impl>()) {}

VideoSystem::~VideoSystem() {
    if (impl_ != nullptr && impl_->renderDevice != nullptr) {
        impl_->renderDevice->clearVideoOverlay();
    }
}

VideoCaps VideoSystem::caps() noexcept {
    VideoCaps result;
    result.available = true;
    result.decode = true;
    result.audio = true;
    result.subtitles = true;
    result.timeline = true;
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    result.gpuYuv = true;
    result.fullscreen = true;
    result.surface = true;
#endif
    return result;
}

void VideoSystem::setAudioService(audio::AudioService* service) noexcept {
    if (impl_->audio == service) {
        return;
    }
    impl_->releaseAudioVoices();
    impl_->audio = service;
}

void VideoSystem::setAssetService(asset::AssetService* service) noexcept {
    impl_->assets = service;
}

void VideoSystem::setRenderDevice(render::RenderDevice* device) noexcept {
    if (impl_->renderDevice == device) {
        return;
    }
    if (impl_->renderDevice != nullptr) {
        impl_->renderDevice->clearVideoOverlay();
    }
    impl_->renderDevice = device;
    for (auto& entry : impl_->players) {
        if (entry.second != nullptr) {
            std::lock_guard lock(entry.second->mutex);
            entry.second->uploadedFrameSerial = 0;
        }
    }
}

bool VideoSystem::update(World& world, float deltaSeconds, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (!std::isfinite(static_cast<double>(deltaSeconds)) || deltaSeconds < 0.0f) {
        if (error != nullptr) {
            *error = "video delta time must be finite and non-negative";
        }
        return false;
    }

    bool result = true;
    if (impl_->renderDevice != nullptr) {
        impl_->renderDevice->clearVideoOverlay();
    }
    std::unordered_set<PersistentId, PersistentIdHash> alive;
    std::vector<render::VideoRenderInstance> renderInstances;
    if (impl_->renderDevice != nullptr) {
        renderInstances.reserve(impl_->players.size());
    }

    auto view = world.registry().view<VideoPlayer>();
    for (const entt::entity entity : view) {
        VideoPlayer& player = view.get<VideoPlayer>(entity);
        const PersistentId id = world.persistentId(entity);
        if (!id.valid()) {
            continue;
        }
        alive.insert(id);

        auto found = impl_->players.find(id);
        if (found != impl_->players.end() && found->second->path != player.assetPath) {
            stopRuntime(*found->second, impl_->audio);
            impl_->players.erase(found);
            found = impl_->players.end();
        }
        if (found == impl_->players.end()) {
            if (impl_->players.size() >= kMaxActivePlayers) {
                result = false;
                if (error != nullptr && error->empty()) {
                    *error = "video player limit reached (4)";
                }
                continue;
            }
            std::string openError;
            auto runtime = impl_->createRuntime(id, player, openError);
            found = impl_->players.emplace(id, std::move(runtime)).first;
            if (!openError.empty()) {
                result = false;
                if (error != nullptr && error->empty()) {
                    *error = "video player " + std::to_string(id.value) + ": " + openError;
                }
            }
        }

        PlayerRuntime& runtime = *found->second;
        if (player.subtitlePath != runtime.subtitleSourcePath) {
            impl_->loadSubtitles(runtime, player);
        }
        const double speed = std::isfinite(player.playbackSpeed)
                                 ? std::max(0.0, static_cast<double>(player.playbackSpeed))
                                 : 0.0;
        const bool restart = player.restartRequested;
        const bool seekRequested = player.seekRequested;
        const double requestedSeek = player.seekTime;
        const bool audioMuted = player.muted || player.muteEmbeddedAudio;
        player.restartRequested = false;
        player.seekRequested = false;

        if (runtime.decoder == nullptr) {
            continue;
        }
        if (restart || seekRequested || audioMuted) {
            impl_->stopAudioVoice(runtime);
        }

        bool stopAudio = false;
        bool finishedNow = false;
        bool failedNow = false;
        {
            std::lock_guard lock(runtime.mutex);
            runtime.loop = player.loop;
            runtime.paused = player.paused;
            if (!runtime.worker.joinable()) {
                result = false;
                if (error != nullptr && error->empty()) {
                    *error = "video player " + std::to_string(id.value) + ": " +
                             (runtime.error.empty() ? "decoder is not running" : runtime.error);
                }
                continue;
            }
            if (restart || seekRequested) {
                const double target = restart ? 0.0 : requestedSeek;
                if (!std::isfinite(target) || target < 0.0) {
                    runtime.failed = true;
                    runtime.error = "video seek time must be finite and non-negative";
                } else {
                    requestSeekLocked(runtime, target);
                    if (restart) {
                        runtime.playing = true;
                    }
                }
            }
            if (runtime.failed) {
                result = false;
                failedNow = true;
                stopAudio = true;
                if (error != nullptr && error->empty()) {
                    *error = "video player " + std::to_string(id.value) + ": " + runtime.error;
                }
            } else {
                if (runtime.playing && !runtime.finished && !runtime.paused) {
                    if (runtime.audioVoice != 0 && impl_->audio != nullptr) {
                        const double audioTime = impl_->audio->pcmStreamTime(runtime.audioVoice);
                        if (std::isfinite(audioTime) && audioTime >= 0.0) {
                            runtime.time =
                                std::max(runtime.time + static_cast<double>(deltaSeconds) * speed,
                                         audioTime);
                        } else {
                            runtime.time += static_cast<double>(deltaSeconds) * speed;
                        }
                    } else {
                        runtime.time += static_cast<double>(deltaSeconds) * speed;
                    }
                }

                while (!runtime.queue.empty()) {
                    QueuedFrame& queued = runtime.queue.front();
                    if (runtime.current == nullptr ||
                        queued.frame->ptsSeconds <= runtime.time + 1e-6) {
                        if (runtime.current != nullptr) {
                            ++runtime.droppedFrames;
                        }
                        runtime.current = std::move(queued.frame);
                        ++runtime.frameSerial;
                        runtime.queue.pop_front();
                    } else {
                        break;
                    }
                }
                runtime.ready = runtime.current != nullptr;
                runtime.wake.notify_all();

                const bool atEnd = runtime.duration > 0.0
                                       ? runtime.time >= runtime.duration
                                       : (runtime.inputEnded && runtime.queue.empty());
                if (runtime.loop && atEnd) {
                    requestSeekLocked(runtime, 0.0);
                    stopAudio = true;
                } else if (!runtime.loop && runtime.inputEnded && runtime.queue.empty() &&
                           (runtime.duration <= 0.0 || runtime.time + 1e-6 >= runtime.duration)) {
                    runtime.finished = true;
                    runtime.playing = false;
                    stopAudio = true;
                    finishedNow = true;
                }
            }
        }
        if (stopAudio) {
            impl_->stopAudioVoice(runtime);
        }
        if (!finishedNow && !failedNow) {
            Vec3 audioPosition{};
            if (const LocalTransform* transform =
                    world.registry().try_get<LocalTransform>(entity)) {
                audioPosition = transform->position;
            }
            impl_->ensureAudioVoice(runtime, player, speed, audioPosition);
            impl_->drainAudio(runtime, audioMuted);
        }
        if (impl_->audio != nullptr) {
            std::lock_guard lock(runtime.mutex);
            runtime.audioAvailable = runtime.probe.hasAudio;
            runtime.audioTime =
                runtime.audioVoice != 0 ? impl_->audio->pcmStreamTime(runtime.audioVoice) : 0.0;
        }
        {
            std::lock_guard lock(runtime.mutex);
            runtime.subtitlesEnabled = player.subtitlesEnabled;
            runtime.subtitleText = runtime.subtitlesEnabled
                                       ? runtime.subtitles.activeText(runtime.time)
                                       : std::string{};
        }
        if (impl_->renderDevice != nullptr) {
            VideoFramePtr frame;
            std::uint64_t serial = 0;
            bool finished = false;
            {
                std::lock_guard lock(runtime.mutex);
                frame = runtime.current;
                serial = runtime.frameSerial;
                finished = runtime.finished;
            }
            if (frame != nullptr && !finished &&
                (frame->format == VideoPixelFormat::I420 ||
                 frame->format == VideoPixelFormat::NV12)) {
                if (serial != runtime.uploadedFrameSerial) {
                    render::VideoOverlayFrame overlay;
                    overlay.sourceId = id.value;
                    overlay.width = frame->width;
                    overlay.height = frame->height;
                    overlay.format = frame->format == VideoPixelFormat::NV12
                                         ? render::VideoOverlayFormat::NV12
                                         : render::VideoOverlayFormat::I420;
                    overlay.planes = {frame->planes[0].data(), frame->planes[1].data(),
                                      frame->planes[2].data()};
                    overlay.strides = frame->strides;
                    overlay.aspect = player.aspectMode == VideoAspectMode::Cover
                                         ? render::VideoOverlayAspect::Cover
                                         : (player.aspectMode == VideoAspectMode::Stretch
                                                ? render::VideoOverlayAspect::Stretch
                                                : render::VideoOverlayAspect::Fit);
                    overlay.colorSpace = runtime.probe.colorSpace == VideoColorSpace::BT709
                                             ? render::VideoOverlayColorSpace::BT709
                                             : render::VideoOverlayColorSpace::BT601;
                    overlay.colorRange = runtime.probe.colorRange == VideoColorRange::Full
                                             ? render::VideoOverlayColorRange::Full
                                             : render::VideoOverlayColorRange::Limited;
                    overlay.contentAspect =
                        frame->height == 0
                            ? 1.0f
                            : static_cast<float>(frame->width) / static_cast<float>(frame->height);
                    if (impl_->renderDevice->updateVideoSource(overlay)) {
                        runtime.uploadedFrameSerial = serial;
                    }
                }
                if (serial == runtime.uploadedFrameSerial) {
                    render::VideoRenderInstance instance;
                    instance.sourceId = id.value;
                    instance.stage = player.renderMode == VideoRenderMode::Fullscreen
                                         ? render::VideoRenderStage::Fullscreen
                                         : render::VideoRenderStage::Surface;
                    instance.aspect = player.aspectMode == VideoAspectMode::Cover
                                          ? render::VideoOverlayAspect::Cover
                                          : (player.aspectMode == VideoAspectMode::Stretch
                                                 ? render::VideoOverlayAspect::Stretch
                                                 : render::VideoOverlayAspect::Fit);
                    instance.sortingLayer = player.sortingLayer;
                    instance.sortingOrder = player.sortingOrder;
                    instance.rendererPriority = player.rendererPriority;
                    instance.doubleSided = player.doubleSided;
                    if (instance.stage == render::VideoRenderStage::Surface) {
                        instance.world = entityWorldMatrix(world, entity);
                        instance.surfaceSize = player.surfaceSize;
                    }
                    renderInstances.push_back(instance);
                }
            }
        }
    }

    for (auto it = impl_->players.begin(); it != impl_->players.end();) {
        if (!alive.contains(it->first)) {
            stopRuntime(*it->second, impl_->audio);
            it = impl_->players.erase(it);
        } else {
            ++it;
        }
    }

    if (impl_->renderDevice != nullptr) {
        impl_->renderDevice->setVideoRenderInstances(renderInstances);
    }

    return result;
}

VideoPlayerStatus VideoSystem::playerStatus(PersistentId id) const noexcept {
    VideoPlayerStatus status;
    const auto found = impl_->players.find(id);
    if (found == impl_->players.end() || found->second == nullptr) {
        return status;
    }
    const PlayerRuntime& runtime = *found->second;
    std::lock_guard lock(runtime.mutex);
    status.ready = runtime.ready;
    status.playing = runtime.playing;
    status.paused = runtime.paused;
    status.finished = runtime.finished;
    status.time = runtime.time;
    status.duration = runtime.duration;
    status.frameSerial = runtime.frameSerial;
    status.droppedFrames = runtime.droppedFrames;
    status.audioAvailable = runtime.audioAvailable;
    status.audioActive = runtime.audioVoice != 0;
    status.audioTime = runtime.audioTime;
    status.subtitleActive = !runtime.subtitleText.empty();
    status.subtitleText = runtime.subtitleText;
    status.subtitleError = runtime.subtitleError;
    return status;
}

VideoFramePtr VideoSystem::playerFrame(PersistentId id) const noexcept {
    const auto found = impl_->players.find(id);
    if (found == impl_->players.end() || found->second == nullptr) {
        return {};
    }
    const PlayerRuntime& runtime = *found->second;
    std::lock_guard lock(runtime.mutex);
    return runtime.current;
}

void VideoSystem::reset() noexcept {
    if (impl_->renderDevice != nullptr) {
        impl_->renderDevice->clearVideoOverlay();
    }
    impl_->stopAll();
}

} // namespace hbn::video
