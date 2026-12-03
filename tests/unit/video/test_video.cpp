#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <entt/entity/entity.hpp>

#include <hbn/audio/audio.hpp>
#include <hbn/render/render_device.hpp>
#include <hbn/scene/video_components.hpp>
#include <hbn/video/subtitle.hpp>
#include <hbn/video/video.hpp>
#include <hbn/world/world.hpp>

namespace {

std::filesystem::path fixture(std::string_view name) {
    return std::filesystem::path(HBN_VIDEO_FIXTURE_DIR) / name;
}

void waitForVideoFrame(hbn::World& world, hbn::video::VideoSystem& system, hbn::PersistentId id) {
    for (int attempt = 0; attempt < 400; ++attempt) {
        system.update(world, 1.0f / 60.0f);
        if (system.playerStatus(id).ready) {
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

} // namespace

TEST_CASE("video player exposes the v2 component defaults") {
    const hbn::VideoPlayer player;

    CHECK_FALSE(player.clip.valid());
    CHECK(player.assetPath.empty());
    CHECK(player.playOnAwake);
    CHECK_FALSE(player.paused);
    CHECK_FALSE(player.loop);
    CHECK_FALSE(player.muted);
    CHECK_FALSE(player.muteEmbeddedAudio);
    CHECK(player.volume == 1.0f);
    CHECK(player.playbackSpeed == 1.0f);
    CHECK(player.renderMode == hbn::VideoRenderMode::Surface);
    CHECK(player.aspectMode == hbn::VideoAspectMode::Fit);
    CHECK(player.surfaceSize.x == 1.0f);
    CHECK(player.surfaceSize.y == 0.5625f);
    CHECK_FALSE(player.doubleSided);
    CHECK(player.receiveScenePostProcess);
    CHECK(player.subtitlePath.empty());
    CHECK(player.subtitlesEnabled);
    CHECK(player.sortingLayer == 0);
    CHECK(player.sortingOrder == 0);
    CHECK(player.rendererPriority == 0);
    CHECK_FALSE(player.restartRequested);
    CHECK_FALSE(player.seekRequested);
    CHECK(player.seekTime == 0.0);
    CHECK(player == hbn::VideoPlayer{});
}

TEST_CASE("video caps expose decode, audio, and surface/fullscreen GPU YUV") {
    const hbn::video::VideoCaps caps = hbn::video::VideoSystem::caps();

    CHECK(caps.available);
    CHECK(caps.decode);
    CHECK(caps.gpuYuv == caps.fullscreen);
    CHECK(caps.audio);
    CHECK(caps.subtitles);
    CHECK(caps.timeline);
    CHECK(caps.surface == caps.gpuYuv);
}

TEST_CASE("video subtitle parses WebVTT cues with BOM, CRLF, and markup") {
    hbn::video::VideoSubtitleTrack track;
    std::string error;
    const std::string data =
        "\xEF\xBB\xBFWEBVTT\r\n\r\nIntro\r\n00:00:01.000 --> 00:00:02.500 align:start\r\n"
        "Hello <b>world</b>\r\n\r\nNOTE ignored\r\n\r\n00:02.000 --> 00:03.000\r\nSecond\r\n"
        "line\r\n";

    REQUIRE(track.parse(data, &error));
    CHECK(error.empty());
    REQUIRE(track.cueCount() == 2);
    CHECK(track.cues()[0].startSeconds == doctest::Approx(1.0));
    CHECK(track.cues()[0].endSeconds == doctest::Approx(2.5));
    CHECK(track.activeText(0.5).empty());
    CHECK(track.activeText(1.0) == "Hello world");
    CHECK(track.activeText(2.0) == "Hello world\nSecond\nline");
    CHECK(track.activeText(2.5) == "Second\nline");
    CHECK(track.activeText(3.0).empty());
}

TEST_CASE("video subtitle parses SRT timing and index blocks") {
    hbn::video::VideoSubtitleTrack track;
    std::string error;
    const std::string data = "1\r\n00:00:00,500 --> 00:00:01,500\r\nLine one\r\nLine two\r\n\r\n"
                             "2\r\n00:00:02,000 --> 00:00:03,000\r\nNext\r\n";

    REQUIRE(track.parse(data, &error));
    CHECK(track.cueCount() == 2);
    CHECK(track.activeText(0.75) == "Line one\nLine two");
    CHECK(track.activeText(2.5) == "Next");
    CHECK(track.activeText(1.5).empty());
}

TEST_CASE("video subtitle rejects malformed timing and missing files") {
    hbn::video::VideoSubtitleTrack track;
    std::string error;

    CHECK_FALSE(track.parse("plain text", &error));
    CHECK_FALSE(error.empty());

    error.clear();
    CHECK_FALSE(track.parse("WEBVTT\n\n00:00:02.000 --> 00:00:01.000\nbad", &error));
    CHECK(error.find("after") != std::string::npos);

    error.clear();
    CHECK_FALSE(track.loadFile(fixture("missing.vtt").string(), &error));
    CHECK(error.find("cannot open") != std::string::npos);

    error.clear();
    REQUIRE(track.parse("WEBVTT\n", &error));
    CHECK(track.empty());
}

TEST_CASE("video system exposes active subtitle text and honors subtitlesEnabled") {
    hbn::World world;
    hbn::video::VideoSystem system;
    const std::filesystem::path subtitlePath =
        std::filesystem::temp_directory_path() / "hbn_video_subtitle_status.vtt";
    {
        std::ofstream file(subtitlePath, std::ios::binary);
        REQUIRE(file.good());
        file << "WEBVTT\n\n00:00:00.000 --> 00:00:10.000\nSubtitle\n";
    }

    const std::string path = fixture("vp9_opus.webm").string();
    const hbn::PersistentId id = world.commands().create(
        hbn::PersistentId::invalid(), [&world, path, subtitlePath](const entt::entity entity) {
            hbn::VideoPlayer player;
            player.assetPath = path;
            player.subtitlePath = subtitlePath.string();
            player.playOnAwake = true;
            world.registry().emplace<hbn::VideoPlayer>(entity, std::move(player));
        });
    world.commands().flush(world.registry());

    std::string error;
    REQUIRE(system.update(world, 0.0f, &error));
    CHECK(error.empty());
    hbn::video::VideoPlayerStatus status = system.playerStatus(id);
    CHECK(status.subtitleActive);
    CHECK(status.subtitleText == "Subtitle");
    CHECK(status.subtitleError.empty());

    hbn::VideoPlayer& player = world.registry().get<hbn::VideoPlayer>(world.lookup(id));
    player.subtitlesEnabled = false;
    REQUIRE(system.update(world, 0.0f, &error));
    status = system.playerStatus(id);
    CHECK_FALSE(status.subtitleActive);
    CHECK(status.subtitleText.empty());

    system.reset();
    std::error_code removeError;
    std::filesystem::remove(subtitlePath, removeError);
}

TEST_CASE("video system accepts an empty world and validates delta time") {
    hbn::World world;
    hbn::video::VideoSystem system;
    std::string error = "stale";

    CHECK(system.update(world, 1.0f / 60.0f, &error));
    CHECK(error.empty());
    CHECK_FALSE(system.update(world, -1.0f, &error));
    CHECK_FALSE(error.empty());

    system.reset();
    CHECK(system.update(world, 0.0f, &error));
}

TEST_CASE("video decoder probes a VP9 WebM") {
    hbn::video::VideoDecoder decoder;
    std::string error;
    REQUIRE(decoder.openFile(fixture("vp90-2-02-size-64x64.webm").string(), &error));
    CHECK(error.empty());
    CHECK(decoder.isOpen());

    const hbn::video::VideoClipProbe& probe = decoder.probe();
    CHECK(probe.width == 64);
    CHECK(probe.height == 64);
    CHECK(probe.videoCodec == "vp9");
    const bool matroskaContainer = probe.container.find("matroska") != std::string::npos;
    const bool webmContainer = probe.container.find("webm") != std::string::npos;
    CHECK(static_cast<int>(matroskaContainer) + static_cast<int>(webmContainer) >= 1);
    CHECK_FALSE(probe.hasAudio);
    CHECK(probe.pixelFormat == hbn::video::VideoPixelFormat::I420);
    CHECK(probe.frameRate > 0.0);
    CHECK(probe.durationSeconds > 0.0);

    hbn::video::VideoClipProbe freeProbe;
    error.clear();
    REQUIRE(hbn::video::probeVideoClip(fixture("vp90-2-02-size-64x64.webm").string(), freeProbe,
                                       &error));
    CHECK(freeProbe.width == probe.width);
    CHECK(freeProbe.height == probe.height);
}

TEST_CASE("video decoder outputs an owned I420 frame and reaches EOF") {
    hbn::video::VideoDecoder decoder;
    std::string error;
    REQUIRE(decoder.openFile(fixture("vp90-2-02-size-64x64.webm").string(), &error));

    hbn::video::VideoFramePtr frame;
    REQUIRE(decoder.decodeNext(frame, &error) == hbn::video::VideoDecodeStatus::Frame);
    REQUIRE(frame != nullptr);
    CHECK(frame->width == 64);
    CHECK(frame->height == 64);
    CHECK(frame->format == hbn::video::VideoPixelFormat::I420);
    CHECK(frame->planes[0].size() >= static_cast<std::size_t>(64 * 64));
    CHECK(frame->planes[1].size() >= static_cast<std::size_t>(32 * 32));
    CHECK(frame->planes[2].size() >= static_cast<std::size_t>(32 * 32));
    CHECK(frame->ptsSeconds >= 0.0);

    for (int attempt = 0; attempt < 64 && !decoder.finished(); ++attempt) {
        hbn::video::VideoDecodeStatus status = decoder.decodeNext(frame, &error);
        if (status == hbn::video::VideoDecodeStatus::EndOfStream) {
            break;
        }
        REQUIRE(status == hbn::video::VideoDecodeStatus::Frame);
    }
    CHECK(decoder.finished());

    error.clear();
    REQUIRE(decoder.seek(0.0, &error));
    CHECK_FALSE(decoder.finished());
    CHECK(decoder.decodeNext(frame, &error) == hbn::video::VideoDecodeStatus::Frame);
    REQUIRE(frame != nullptr);
    CHECK(frame->width == 64);
}

TEST_CASE("video decoder rejects invalid data and seek times") {
    hbn::video::VideoDecoder decoder;
    std::string error;
    CHECK_FALSE(decoder.openFile(std::string_view{}, &error));
    CHECK(error.find("empty") != std::string::npos);

    const std::filesystem::path broken =
        std::filesystem::temp_directory_path() / "hbn_broken_video.webm";
    {
        std::ofstream file(broken, std::ios::binary);
        file << "not a video";
    }
    error.clear();
    CHECK_FALSE(decoder.openFile(broken.string(), &error));
    CHECK_FALSE(error.empty());
    std::filesystem::remove(broken);

    REQUIRE(decoder.openFile(fixture("vp90-2-02-size-64x64.webm").string(), &error));
    error.clear();
    CHECK_FALSE(decoder.seek(-1.0, &error));
    CHECK(error.find("non-negative") != std::string::npos);
}

TEST_CASE("video system decodes asynchronously and exposes the current frame") {
    hbn::World world;
    hbn::video::VideoSystem system;

    const std::string path = fixture("vp90-2-2pass-akiyo.webm").string();
    const hbn::PersistentId id = world.commands().create(
        hbn::PersistentId::invalid(), [&world, path](const entt::entity entity) {
            hbn::VideoPlayer player;
            player.assetPath = path;
            player.playOnAwake = true;
            player.loop = false;
            player.playbackSpeed = 1.0f;
            world.registry().emplace<hbn::VideoPlayer>(entity, std::move(player));
        });
    world.commands().flush(world.registry());
    const entt::entity entity = world.lookup(id);
    REQUIRE(world.registry().valid(entity));

    waitForVideoFrame(world, system, id);
    const hbn::video::VideoPlayerStatus status = system.playerStatus(id);
    CHECK(status.ready);
    CHECK(status.duration > 0.0);

    const hbn::video::VideoFramePtr frame = system.playerFrame(id);
    REQUIRE(frame != nullptr);
    CHECK(frame->width > 0);
    CHECK(frame->height > 0);

    for (int attempt = 0; attempt < 400 && !system.playerStatus(id).finished; ++attempt) {
        system.update(world, 0.05f);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(system.playerStatus(id).finished);

    hbn::VideoPlayer& player = world.registry().get<hbn::VideoPlayer>(entity);
    player.restartRequested = true;
    CHECK(system.update(world, 0.0f));
    waitForVideoFrame(world, system, id);
    CHECK_FALSE(system.playerStatus(id).finished);
}

TEST_CASE("video system restarts across ten lifecycle cycles") {
    const std::string path = fixture("vp90-2-02-size-64x64.webm").string();
    for (int cycle = 0; cycle < 10; ++cycle) {
        hbn::World world;
        hbn::video::VideoSystem system;
        const hbn::PersistentId id = world.commands().create(
            hbn::PersistentId::invalid(), [&world, &path](const entt::entity entity) {
                hbn::VideoPlayer player;
                player.assetPath = path;
                player.playOnAwake = true;
                world.registry().emplace<hbn::VideoPlayer>(entity, std::move(player));
            });
        world.commands().flush(world.registry());

        waitForVideoFrame(world, system, id);
        const hbn::video::VideoPlayerStatus status = system.playerStatus(id);
        CAPTURE(cycle);
        CHECK(status.ready);
        CHECK(status.duration > 0.0);

        system.reset();
        CHECK_FALSE(system.playerStatus(id).ready);
    }
}

TEST_CASE("video system plays a user-provided webm file") {
#if defined(_MSC_VER)
    char* fileValue = nullptr;
    std::size_t fileSize = 0;
    _dupenv_s(&fileValue, &fileSize, "HBN_VIDEO_PLAY_FILE");
    const std::string userFile = fileValue != nullptr ? fileValue : "";
    std::free(fileValue);
#else
    const char* fileValue = std::getenv("HBN_VIDEO_PLAY_FILE");
    const std::string userFile = fileValue != nullptr ? fileValue : "";
#endif
    if (userFile.empty()) {
        MESSAGE("set HBN_VIDEO_PLAY_FILE=<path.webm> to test a local file");
        return;
    }

    hbn::World world;
    hbn::video::VideoSystem system;
    const hbn::PersistentId id = world.commands().create(
        hbn::PersistentId::invalid(), [&world, &userFile](const entt::entity entity) {
            hbn::VideoPlayer player;
            player.assetPath = userFile;
            player.playOnAwake = true;
            player.loop = true;
            world.registry().emplace<hbn::VideoPlayer>(entity, std::move(player));
        });
    world.commands().flush(world.registry());

    std::string error;
    hbn::video::VideoPlayerStatus status;
    for (int attempt = 0; attempt < 2000; ++attempt) {
        REQUIRE_MESSAGE(system.update(world, 1.0F / 60.0F, &error), error);
        status = system.playerStatus(id);
        if (status.ready) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    REQUIRE_MESSAGE(status.ready, error);
    CHECK(status.duration > 0.0);
    for (int frame = 0; frame < 120; ++frame) {
        REQUIRE(system.update(world, 1.0F / 60.0F, &error));
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    waitForVideoFrame(world, system, id);
    status = system.playerStatus(id);
    CHECK(status.ready);
    CHECK(status.time >= 0.0);
    CHECK(status.frameSerial > 0);
}

TEST_CASE("video system soaks thirty minutes of simulated playback") {
#if defined(_MSC_VER)
    char* soakValue = nullptr;
    std::size_t soakSize = 0;
    _dupenv_s(&soakValue, &soakSize, "HBN_VIDEO_SOAK");
    const bool soakEnabled = soakValue != nullptr;
    std::free(soakValue);
#else
    const bool soakEnabled = std::getenv("HBN_VIDEO_SOAK") != nullptr;
#endif
    if (!soakEnabled) {
        MESSAGE("set HBN_VIDEO_SOAK=1 to run the 30-minute simulated soak");
        return;
    }

    hbn::World world;
    hbn::video::VideoSystem system;
    const std::string path = fixture("vp90-2-02-size-64x64.webm").string();
    const hbn::PersistentId id = world.commands().create(
        hbn::PersistentId::invalid(), [&world, &path](const entt::entity entity) {
            hbn::VideoPlayer player;
            player.assetPath = path;
            player.playOnAwake = true;
            player.loop = true;
            world.registry().emplace<hbn::VideoPlayer>(entity, std::move(player));
        });
    world.commands().flush(world.registry());

    waitForVideoFrame(world, system, id);
    hbn::VideoPlayer& player = world.registry().get<hbn::VideoPlayer>(world.lookup(id));
    constexpr int kFrames = 30 * 60 * 60;
    for (int frame = 0; frame < kFrames; ++frame) {
        if (frame % 3600 == 0) {
            player.seekRequested = true;
            player.seekTime = 0.0;
        }
        REQUIRE(system.update(world, 1.0F / 60.0F));
        if (frame % 600 == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    waitForVideoFrame(world, system, id);
    const hbn::video::VideoPlayerStatus status = system.playerStatus(id);
    CHECK(status.ready);
    CHECK(status.duration > 0.0);
    CHECK(status.time >= 0.0);
}

TEST_CASE("video decoder rejects non-VP9 video codecs") {
    hbn::video::VideoDecoder decoder;
    std::string error;
    CHECK_FALSE(decoder.openFile(fixture("vp8_not_allowed.webm").string(), &error));
    CHECK(error.find("only VP9") != std::string::npos);
}

TEST_CASE("video system loops at the end of a clip") {
    hbn::World world;
    hbn::video::VideoSystem system;

    const std::string path = fixture("vp90-2-02-size-64x64.webm").string();
    const hbn::PersistentId id = world.commands().create(
        hbn::PersistentId::invalid(), [&world, path](const entt::entity entity) {
            hbn::VideoPlayer player;
            player.assetPath = path;
            player.playOnAwake = true;
            player.loop = true;
            world.registry().emplace<hbn::VideoPlayer>(entity, std::move(player));
        });
    world.commands().flush(world.registry());

    waitForVideoFrame(world, system, id);
    const std::uint64_t before = system.playerStatus(id).frameSerial;
    for (int attempt = 0; attempt < 400; ++attempt) {
        system.update(world, 0.1f);
        if (system.playerStatus(id).frameSerial > before) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    const hbn::video::VideoPlayerStatus status = system.playerStatus(id);
    CHECK(status.frameSerial > before);
    CHECK_FALSE(status.finished);
}

TEST_CASE("video system reports an unreadable player path") {
    hbn::World world;
    hbn::video::VideoSystem system;

    const hbn::PersistentId id =
        world.commands().create(hbn::PersistentId::invalid(), [](const entt::entity) {});
    world.commands().flush(world.registry());
    const entt::entity entity = world.lookup(id);
    REQUIRE(world.registry().valid(entity));
    hbn::VideoPlayer player;
    player.assetPath = "does_not_exist.webm";
    world.commands().addComponent<hbn::VideoPlayer>(entity, std::move(player));
    world.commands().flush(world.registry());

    std::string error;
    CHECK_FALSE(system.update(world, 1.0f / 60.0f, &error));
    CHECK(error.find("cannot open video file") != std::string::npos);
    CHECK_FALSE(system.playerStatus(id).ready);
}

TEST_CASE("video decoder outputs interleaved Opus audio frames") {
    hbn::video::VideoDecoder decoder;
    std::string error;
    REQUIRE(decoder.openFile(fixture("vp9_opus.webm").string(), &error));
    const hbn::video::VideoClipProbe& probe = decoder.probe();
    CHECK(probe.hasAudio);
    CHECK(probe.audioCodec == "opus");
    CHECK(probe.audioSampleRate == 48000);
    CHECK(probe.audioChannels == 2);

    hbn::video::VideoFramePtr frame;
    std::vector<hbn::video::VideoAudioFrame> audio;
    bool gotVideo = false;
    bool gotAudio = false;
    std::size_t audioSamples = 0;
    for (int attempt = 0; attempt < 200; ++attempt) {
        error.clear();
        const hbn::video::VideoDecodeStatus status = decoder.decodeNext(frame, audio, &error);
        if (status == hbn::video::VideoDecodeStatus::Error) {
            CAPTURE(error);
            FAIL("unexpected decode error");
        }
        if (status == hbn::video::VideoDecodeStatus::Frame) {
            gotVideo = true;
            REQUIRE(frame != nullptr);
        }
        for (const hbn::video::VideoAudioFrame& chunk : audio) {
            gotAudio = true;
            CHECK(chunk.sampleRate == 48000);
            CHECK(chunk.channels == 2);
            CHECK_FALSE(chunk.samples.empty());
            CHECK(chunk.samples.size() % chunk.channels == 0);
            CHECK(chunk.ptsSeconds >= 0.0);
            audioSamples += chunk.samples.size();
        }
        if (status == hbn::video::VideoDecodeStatus::EndOfStream) {
            break;
        }
    }
    CHECK(gotVideo);
    CHECK(gotAudio);
    CHECK(audioSamples > 48000);

    error.clear();
    REQUIRE(decoder.seek(0.25, &error));
    bool gotSeekAudio = false;
    for (int attempt = 0; attempt < 40; ++attempt) {
        const hbn::video::VideoDecodeStatus status = decoder.decodeNext(frame, audio, &error);
        if (status == hbn::video::VideoDecodeStatus::Error) {
            CAPTURE(error);
            FAIL("unexpected decode error after seek");
        }
        if (!audio.empty()) {
            gotSeekAudio = true;
            break;
        }
        if (status == hbn::video::VideoDecodeStatus::EndOfStream) {
            break;
        }
    }
    CHECK(gotSeekAudio);
}

TEST_CASE("video system drives embedded audio and follows pause and seek") {
    hbn::World world;
    hbn::audio::AudioService audio;
    hbn::audio::AudioDeviceConfig config;
    config.requestHrtf = false;
    config.requestEfx = false;
    config.openDevice = false;
    std::string error;
    REQUIRE(audio.initialize(config, &error));

    hbn::video::VideoSystem system;
    system.setAudioService(&audio);
    const std::string path = fixture("vp9_opus.webm").string();
    const hbn::PersistentId id = world.commands().create(
        hbn::PersistentId::invalid(), [&world, path](const entt::entity entity) {
            hbn::VideoPlayer player;
            player.assetPath = path;
            player.playOnAwake = true;
            player.loop = false;
            player.volume = 0.5f;
            world.registry().emplace<hbn::VideoPlayer>(entity, std::move(player));
        });
    world.commands().flush(world.registry());
    const entt::entity entity = world.lookup(id);
    REQUIRE(world.registry().valid(entity));

    bool sawAudio = false;
    bool sawAudioTime = false;
    for (int attempt = 0; attempt < 20; ++attempt) {
        CHECK(system.update(world, 1.0f / 60.0f, &error));
        audio.update(1.0f / 60.0f);
        const hbn::video::VideoPlayerStatus status = system.playerStatus(id);
        if (status.audioAvailable && status.audioActive) {
            sawAudio = true;
        }
        if (status.audioTime > 0.0) {
            sawAudioTime = true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(sawAudio);
    CHECK(sawAudioTime);

    hbn::VideoPlayer& player = world.registry().get<hbn::VideoPlayer>(entity);
    player.paused = true;
    REQUIRE(system.update(world, 1.0f / 60.0f, &error));
    audio.update(1.0f / 60.0f);
    const double pausedTime = system.playerStatus(id).time;
    for (int attempt = 0; attempt < 5; ++attempt) {
        REQUIRE(system.update(world, 1.0f / 60.0f, &error));
        audio.update(1.0f / 60.0f);
    }
    CHECK(system.playerStatus(id).paused);
    CHECK(system.playerStatus(id).time == doctest::Approx(pausedTime));

    player.paused = false;
    for (int attempt = 0; attempt < 10; ++attempt) {
        REQUIRE(system.update(world, 1.0f / 60.0f, &error));
        audio.update(1.0f / 60.0f);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(system.playerStatus(id).time > pausedTime);

    player.seekRequested = true;
    player.seekTime = 0.25;
    REQUIRE(system.update(world, 0.0f, &error));
    CHECK(system.playerStatus(id).time == doctest::Approx(0.25));
    for (int attempt = 0; attempt < 40; ++attempt) {
        REQUIRE(system.update(world, 0.01f, &error));
        audio.update(0.01);
        if (system.playerStatus(id).ready && system.playerStatus(id).audioActive) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(system.playerStatus(id).audioActive);

    for (int attempt = 0; attempt < 200 && !system.playerStatus(id).finished; ++attempt) {
        REQUIRE(system.update(world, 0.02f, &error));
        audio.update(0.02);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(system.playerStatus(id).finished);
    CHECK_FALSE(system.playerStatus(id).audioActive);

    system.reset();
    CHECK_FALSE(system.playerStatus(id).audioActive);
    audio.shutdown();
}

TEST_CASE("video system accepts a render device without an initialized GPU") {
    hbn::World world;
    hbn::render::RenderDevice device;
    hbn::video::VideoSystem system;
    system.setRenderDevice(&device);
    std::string error;
    CHECK(system.update(world, 1.0f / 60.0f, &error));
    system.setRenderDevice(nullptr);
    system.reset();
}