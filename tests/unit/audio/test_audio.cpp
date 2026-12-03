#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include <hbn/audio/audio.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/occlusion_query.hpp>
#include <hbn/timeline/timeline.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_AUDIO_TEST_HAS_LANG_PACK)
#include "lang_pack.hpp"
#include <hbn/asset/asset.hpp>
#endif

#if defined(HBN_AUDIO_TEST_HAS_PARCEL)
#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/raw_file_asset.hpp>
#include <parcel/assets/serializers.hpp>
#include <parcel/core/hash.hpp>
#include <parcel/pack/pack.hpp>
#endif

namespace {

std::vector<std::byte> makeWav(const std::uint32_t sampleRate = 8000) {
    constexpr std::uint16_t kSamples = 16;
    std::vector<std::byte> bytes;
    const auto push16 = [&bytes](const std::uint16_t value) {
        bytes.push_back(static_cast<std::byte>(value & 0xffU));
        bytes.push_back(static_cast<std::byte>((value >> 8U) & 0xffU));
    };
    const auto push32 = [&bytes](const std::uint32_t value) {
        bytes.push_back(static_cast<std::byte>(value & 0xffU));
        bytes.push_back(static_cast<std::byte>((value >> 8U) & 0xffU));
        bytes.push_back(static_cast<std::byte>((value >> 16U) & 0xffU));
        bytes.push_back(static_cast<std::byte>((value >> 24U) & 0xffU));
    };
    const auto pushText = [&bytes](const char* text) {
        for (const char* cursor = text; *cursor != '\0'; ++cursor) {
            bytes.push_back(static_cast<std::byte>(*cursor));
        }
    };

    const std::uint32_t dataSize = kSamples * 2U;
    pushText("RIFF");
    push32(36U + dataSize);
    pushText("WAVE");
    pushText("fmt ");
    push32(16);
    push16(1);
    push16(1);
    push32(sampleRate);
    push32(sampleRate * 2U);
    push16(2);
    push16(16);
    pushText("data");
    push32(dataSize);
    for (std::uint16_t index = 0; index < kSamples; ++index) {
        const auto sample = static_cast<std::int16_t>((index % 2U) == 0 ? 4096 : -4096);
        push16(static_cast<std::uint16_t>(sample));
    }
    return bytes;
}

hbn::asset::AssetGuid makeGuid(const std::uint8_t value) {
    hbn::asset::AssetGuid guid;
    guid.bytes[0] = value;
    guid.bytes[15] = static_cast<std::uint8_t>(value ^ 0x5aU);
    return guid;
}

void writeBytes(const std::filesystem::path& path, const std::vector<std::byte>& bytes) {
    std::ofstream file(path, std::ios::binary);
    REQUIRE(file);
    file.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    REQUIRE(file);
}

void writeTextFile(const std::filesystem::path& path, std::string_view text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary);
    REQUIRE(file);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    REQUIRE(file);
}

#if defined(HBN_AUDIO_TEST_HAS_PARCEL)
struct PackedAudio {
    std::filesystem::path root;
    std::string address;
    hbn::asset::AssetGuid guid;
};

PackedAudio packAudio(const std::filesystem::path& root, std::string_view packageName,
                      const std::uint8_t guidSeed, std::string_view address,
                      const std::vector<std::byte>& bytes) {
    const std::filesystem::path project = root / "project";
    const std::filesystem::path cooked = root / "cooked";
    const std::filesystem::path output = root / "build";
    std::filesystem::create_directories(project);
    std::filesystem::create_directories(cooked);

    parcel::assets::TypeRegistry registry;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(registry));
    parcel::assets::RawFileAsset raw;
    raw.name = "voice.wav";
    raw.data = bytes;
    const auto encoded = parcel::assets::EncodeAssetBytes(raw, registry);
    REQUIRE(encoded);

    const hbn::asset::AssetGuid guid = makeGuid(guidSeed);
    parcel::core::AssetGuid parcelGuid;
    parcelGuid.bytes = guid.bytes;
    writeBytes(cooked / (parcelGuid.ToHex() + ".prca"), encoded.Value());

    parcel::pack::PackConfig pack;
    pack.project_root = project.string();
    pack.cooked_root = cooked.string();
    pack.output_root = output.string();
    pack.package_name = std::string(packageName);
    pack.package_version = "1.0.0";
    pack.target = "windows";
    pack.jobs = 1;
    pack.use_source_path = false;
    pack.auto_collect_shaders = false;
    pack.clean_output = true;
    parcel::pack::CollectorConfig collector;
    collector.name = "voice";
    collector.type = parcel::pack::CollectorType::Main;
    collector.files = {parcelGuid.ToHex() + ".prca"};
    collector.address_rule = parcel::pack::AddressRule::Address;
    collector.address = std::string(address);
    collector.bundle = "voice";
    collector.share = false;
    pack.collectors.push_back(std::move(collector));
    const auto packed = parcel::pack::RunPack(pack);
    if (!packed) {
        MESSAGE("audio pack failed: " << packed.GetError().ToString());
    }
    REQUIRE(packed);
    return PackedAudio{std::filesystem::path(packed.Value().output_directory), std::string(address),
                       guid};
}
#endif

} // namespace

TEST_CASE("audio service decodes WAV and plays logical voices") {
    hbn::audio::AudioService service;
    std::string error;
    REQUIRE(service.initialize(&error));
    CHECK(error.empty());

    const std::vector<std::byte> bytes = makeWav(16000);
    const hbn::audio::AudioClipId clip =
        service.loadWav("beep.wav", std::span<const std::byte>(bytes), &error);
    CHECK(error.empty());
    REQUIRE(clip != 0);
    CHECK(service.findClip("beep.wav") == clip);
    const hbn::audio::AudioClipInfo info = service.clipInfo(clip);
    CHECK(info.sampleRate == 16000);
    CHECK(info.channels == 1);
    CHECK(info.duration == doctest::Approx(16.0 / 16000.0));

    hbn::audio::AudioPlayRequest request;
    request.clip = clip;
    request.bus = hbn::audio::AudioBus::Music;
    request.loop = true;
    const hbn::audio::AudioVoiceId voice = service.play(request, &error);
    CHECK(error.empty());
    REQUIRE(voice != 0);
    CHECK(service.stats().voices == 1);
    CHECK(service.stats().playing == 1);
    CHECK(service.voiceInfo(voice).bus == hbn::audio::AudioBus::Music);
    CHECK(service.voiceInfo(voice).gain == doctest::Approx(1.0f));

    service.setBusGain(hbn::audio::AudioBus::Music, 0.5f);
    CHECK(service.busGain(hbn::audio::AudioBus::Music) == doctest::Approx(0.5f));
    CHECK(service.voiceInfo(voice).gain == doctest::Approx(0.5f));
    service.setVoiceVolume(voice, 0.25f);
    CHECK(service.voiceInfo(voice).gain == doctest::Approx(0.125f));
    service.setBusGain(hbn::audio::AudioBus::Master, 0.5f);
    CHECK(service.voiceInfo(voice).gain == doctest::Approx(0.0625f));

    service.setVoiceVolume(voice, 0.25f);
    service.setVoicePitch(voice, 2.0f);
    service.setVoiceTime(voice, 0.001);
    service.update();
    service.stop(voice);
    CHECK(service.stats().voices == 0);

    hbn::audio::AudioPlayRequest streamRequest;
    streamRequest.clip = clip;
    streamRequest.loop = true;
    const hbn::audio::AudioVoiceId streamVoice = service.playStream(streamRequest, 4, &error);
    CHECK(error.empty());
    REQUIRE(streamVoice != 0);
    CHECK(service.voiceInfo(streamVoice).streaming);
    const hbn::audio::AudioStreamInfo stream = service.streamInfo(streamVoice);
    CHECK(stream.chunkFrames == 4);
    CHECK(stream.sampleRate == 16000);
    CHECK(stream.channels == 1);
    CHECK(stream.active);
    CHECK(stream.loop);
    CHECK(service.stats().streams == 1);
    service.update();
    service.stop(streamVoice);
    CHECK_FALSE(service.streamInfo(streamVoice).active);
    CHECK(service.stats().voices == 0);
    CHECK(service.stats().streams == 0);
    service.shutdown();
}

TEST_CASE("audio service applies voice occlusion gain and low-pass settings") {
    hbn::audio::AudioService service;
    std::string error;
    REQUIRE(service.initialize(&error));

    const std::vector<std::byte> bytes = makeWav();
    const hbn::audio::AudioClipId clip =
        service.loadWav("occlusion.wav", std::span<const std::byte>(bytes), &error);
    REQUIRE(clip != 0);
    hbn::audio::AudioPlayRequest request;
    request.clip = clip;
    const hbn::audio::AudioVoiceId voice = service.play(request, &error);
    REQUIRE(voice != 0);
    CHECK(service.voiceOcclusion(voice).amount == doctest::Approx(0.0f));

    hbn::audio::AudioOcclusionSettings occlusion;
    occlusion.amount = 1.0f;
    occlusion.gain = 0.25f;
    occlusion.lowPassGain = 0.5f;
    occlusion.lowPassGainHighFrequency = 0.125f;
    service.setVoiceOcclusion(voice, occlusion);
    const hbn::audio::AudioOcclusionSettings applied = service.voiceOcclusion(voice);
    CHECK(applied.amount == doctest::Approx(1.0f));
    CHECK(applied.gain == doctest::Approx(0.25f));
    CHECK(applied.lowPassGain == doctest::Approx(0.5f));
    CHECK(applied.lowPassGainHighFrequency == doctest::Approx(0.125f));
    CHECK(service.voiceInfo(voice).occlusion == doctest::Approx(1.0f));
    CHECK(service.voiceInfo(voice).gain == doctest::Approx(0.25f));

    service.setVoiceVolume(voice, 0.5f);
    CHECK(service.voiceInfo(voice).gain == doctest::Approx(0.125f));
    service.setVoiceOcclusion(voice, hbn::audio::AudioOcclusionSettings{});
    CHECK(service.voiceOcclusion(voice).amount == doctest::Approx(0.0f));
    CHECK(service.voiceInfo(voice).occlusion == doctest::Approx(0.0f));
    CHECK(service.voiceInfo(voice).gain == doctest::Approx(0.5f));

    service.stop(voice);
    service.shutdown();
}

TEST_CASE("audio service streams WAV files in chunks") {
    hbn::audio::AudioService service;
    hbn::audio::AudioDeviceConfig config;
    config.requestHrtf = false;
    config.requestEfx = false;
    std::string error;
    REQUIRE(service.initialize(config, &error));

    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "hbn_audio_stream_test.wav";
    std::error_code fsError;
    std::filesystem::remove(path, fsError);
    const std::vector<std::byte> bytes = makeWav(8000);
    writeBytes(path, bytes);
    const std::string name = path.string();

    hbn::audio::AudioPlayRequest request;
    request.loop = true;
    const hbn::audio::AudioVoiceId voice = service.playFileStream(name, request, 4, &error);
    CHECK(error.empty());
    REQUIRE(voice != 0);
    const hbn::audio::AudioStreamInfo stream = service.streamInfo(voice);
    CHECK(stream.kind == hbn::audio::AudioStreamKind::File);
    CHECK(stream.source == name);
    CHECK(stream.sampleRate == 8000);
    CHECK(stream.channels == 1);
    CHECK(stream.chunkFrames == 4);
    CHECK(stream.duration == doctest::Approx(16.0 / 8000.0));
    CHECK(stream.active);
    CHECK(stream.loop);
    CHECK(service.stats().streams == 1);

    service.update();
    if (service.deviceAvailable()) {
        CHECK(service.streamInfo(voice).decodedFrames > 0);
        CHECK(service.streamInfo(voice).queuedBuffers > 0);
    }
    service.stop(voice);
    CHECK_FALSE(service.streamInfo(voice).active);
    CHECK(service.stats().streams == 0);
    service.shutdown();
}

TEST_CASE("audio system resolves ECS source occlusion") {
    hbn::audio::AudioService service;
    std::string error;
    REQUIRE(service.initialize(&error));

    const std::vector<std::byte> bytes = makeWav();
    const hbn::audio::AudioClipId clip =
        service.loadWav("occluded-source.wav", std::span<const std::byte>(bytes), &error);
    REQUIRE(clip != 0);
    const hbn::asset::AssetGuid guid = makeGuid(11);

    hbn::World world;
    const hbn::PersistentId root = world.commands().create({}, [&world](const entt::entity entity) {
        hbn::LocalTransform transform;
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        world.registry().emplace<hbn::AudioListener>(entity, hbn::AudioListener{});
    });
    const hbn::PersistentId source =
        world.commands().create(root, [&world, guid](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = {0.0f, 0.0f, 5.0f};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::AudioSource component;
            component.clip = guid;
            component.loop = true;
            component.occlusionEnabled = true;
            component.occlusionGain = 0.4f;
            component.occlusionLowPassGain = 0.5f;
            component.occlusionLowPassGainHighFrequency = 0.2f;
            world.registry().emplace<hbn::AudioSource>(entity, component);
        });
    world.commands().flush(world.registry());

    hbn::audio::AudioSystem system(service);
    system.setClipResolver([clip, guid](const hbn::asset::AssetGuid& value) {
        return value == guid ? clip : hbn::audio::AudioClipId{};
    });
    float amount = 0.5f;
    int queries = 0;
    system.setOcclusionResolver(
        [&](hbn::World&, const hbn::PersistentId id, const hbn::Vec3, const hbn::Vec3) {
            ++queries;
            return id == source ? amount : 0.0f;
        });

    REQUIRE(system.update(world, &error));
    CHECK(queries == 1);
    CHECK(system.stats().occludedSources == 1);
    const hbn::audio::AudioOcclusionSettings occlusion = service.voiceOcclusion(1);
    CHECK(occlusion.amount == doctest::Approx(0.5f));
    CHECK(occlusion.gain == doctest::Approx(0.7f));
    CHECK(occlusion.lowPassGain == doctest::Approx(0.75f));
    CHECK(occlusion.lowPassGainHighFrequency == doctest::Approx(0.6f));
    CHECK(service.voiceInfo(1).occlusion == doctest::Approx(0.5f));
    CHECK(service.voiceInfo(1).gain == doctest::Approx(0.7f));

    amount = 1.0f;
    REQUIRE(system.update(world, &error));
    CHECK(queries == 2);
    CHECK(system.stats().occludedSources == 1);
    CHECK(service.voiceOcclusion(1).amount == doctest::Approx(1.0f));
    CHECK(service.voiceInfo(1).gain == doctest::Approx(0.4f));

    world.registry().get<hbn::AudioSource>(world.lookup(source)).occlusionEnabled = false;
    REQUIRE(system.update(world, &error));
    CHECK(queries == 2);
    CHECK(system.stats().occludedSources == 0);
    CHECK(service.voiceOcclusion(1).amount == doctest::Approx(0.0f));
    CHECK(service.voiceInfo(1).gain == doctest::Approx(1.0f));

    system.reset();
    service.shutdown();
}

TEST_CASE("audio occlusion resolver wraps scene collider query") {
    hbn::audio::AudioService service;
    std::string error;
    REQUIRE(service.initialize(&error));

    const std::vector<std::byte> bytes = makeWav();
    const hbn::audio::AudioClipId clip =
        service.loadWav("collider-occlusion.wav", std::span<const std::byte>(bytes), &error);
    REQUIRE(clip != 0);
    const hbn::asset::AssetGuid guid = makeGuid(12);

    hbn::World world;
    const hbn::PersistentId root = world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        world.registry().emplace<hbn::AudioListener>(entity, hbn::AudioListener{});
    });
    const hbn::PersistentId wall =
        world.commands().create(root, [&world](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = {0.0f, 0.0f, 5.0f};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            world.registry().emplace<hbn::Collider>(entity, hbn::Collider{});
        });
    const hbn::PersistentId source =
        world.commands().create(root, [&world, guid](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = {0.0f, 0.0f, 10.0f};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::AudioSource component;
            component.clip = guid;
            component.loop = true;
            component.occlusionEnabled = true;
            component.occlusionGain = 0.3f;
            world.registry().emplace<hbn::AudioSource>(entity, component);
        });
    world.commands().flush(world.registry());

    hbn::scene::SceneOcclusionQuery query(world);
    hbn::audio::AudioSystem system(service);
    system.setClipResolver([clip, guid](const hbn::asset::AssetGuid& value) {
        return value == guid ? clip : hbn::audio::AudioClipId{};
    });
    system.setOcclusionResolver([&query, source](hbn::World&, const hbn::PersistentId id,
                                                 const hbn::Vec3 sourcePosition,
                                                 const hbn::Vec3 listenerPosition) {
        if (id != source) {
            return 0.0f;
        }
        const hbn::Vec3 direction{sourcePosition.x - listenerPosition.x,
                                  sourcePosition.y - listenerPosition.y,
                                  sourcePosition.z - listenerPosition.z};
        const float distance = std::sqrt(direction.x * direction.x + direction.y * direction.y +
                                         direction.z * direction.z);
        hbn::camera::CameraOcclusionHit hit;
        return query.raycast(listenerPosition, direction, distance, 1U, source, &hit) ? 1.0f : 0.0f;
    });

    REQUIRE(system.update(world, &error));
    CHECK(system.stats().occludedSources == 1);
    CHECK(service.voiceOcclusion(1).amount == doctest::Approx(1.0f));
    CHECK(service.voiceInfo(1).gain == doctest::Approx(0.3f));

    world.commands().destroy(wall);
    world.commands().flush(world.registry());
    REQUIRE(system.update(world, &error));
    CHECK(system.stats().occludedSources == 0);
    CHECK(service.voiceOcclusion(1).amount == doctest::Approx(0.0f));
    CHECK(service.voiceInfo(1).gain == doctest::Approx(1.0f));

    system.reset();
    service.shutdown();
}

TEST_CASE("audio service streams WAV bytes") {
    hbn::audio::AudioService service;
    hbn::audio::AudioDeviceConfig config;
    config.requestHrtf = false;
    config.requestEfx = false;
    std::string error;
    REQUIRE(service.initialize(config, &error));

    const std::vector<std::byte> bytes = makeWav(16000);
    hbn::audio::AudioPlayRequest request;
    request.loop = false;
    const hbn::audio::AudioVoiceId voice = service.playMemoryStream(
        "memory.wav", std::span<const std::byte>(bytes), request, 4, &error);
    CHECK(error.empty());
    REQUIRE(voice != 0);
    const hbn::audio::AudioStreamInfo stream = service.streamInfo(voice);
    CHECK(stream.kind == hbn::audio::AudioStreamKind::Memory);
    CHECK(stream.source == "memory.wav");
    CHECK(stream.sampleRate == 16000);
    CHECK(stream.channels == 1);
    CHECK(stream.chunkFrames == 4);
    CHECK(stream.duration == doctest::Approx(16.0 / 16000.0));
    CHECK(stream.active);
    CHECK_FALSE(stream.loop);

    service.update();
    if (service.deviceAvailable()) {
        CHECK(service.streamInfo(voice).decodedFrames > 0);
    }
    service.stop(voice);
    CHECK_FALSE(service.streamInfo(voice).active);
    service.shutdown();
}

TEST_CASE("audio service streams OGG files and memory") {
    hbn::audio::AudioService service;
    hbn::audio::AudioDeviceConfig config;
    config.requestHrtf = false;
    config.requestEfx = false;
    std::string error;
    REQUIRE(service.initialize(config, &error));

    const std::filesystem::path fixture{HBN_AUDIO_OGG_FIXTURE};
    REQUIRE(std::filesystem::exists(fixture));
    hbn::audio::AudioPlayRequest request;
    request.loop = false;

    const hbn::audio::AudioVoiceId fileVoice =
        service.playFileStream(fixture.string(), request, 1024, &error);
    CHECK(error.empty());
    REQUIRE(fileVoice != 0);
    hbn::audio::AudioStreamInfo fileInfo = service.streamInfo(fileVoice);
    CHECK(fileInfo.kind == hbn::audio::AudioStreamKind::File);
    CHECK(fileInfo.source.find("tone.ogg") != std::string::npos);
    CHECK(fileInfo.sampleRate > 0);
    CHECK(fileInfo.channels > 0);
    CHECK(fileInfo.duration > 0.0);
    CHECK(fileInfo.decodedFrames > 0);
    service.update(0.01);
    fileInfo = service.streamInfo(fileVoice);
    CHECK(fileInfo.decodedFrames > 0);
    service.stop(fileVoice);

    std::ifstream file(fixture, std::ios::binary | std::ios::ate);
    REQUIRE(file);
    const std::streamoff size = file.tellg();
    REQUIRE(size > 0);
    file.seekg(0, std::ios::beg);
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    file.read(reinterpret_cast<char*>(bytes.data()), size);
    REQUIRE(static_cast<std::streamoff>(file.gcount()) == size);
    REQUIRE_FALSE(bytes.empty());
    const hbn::audio::AudioVoiceId memoryVoice = service.playMemoryStream(
        "tone.ogg", std::span<const std::byte>(bytes), request, 512, &error);
    CHECK(error.empty());
    REQUIRE(memoryVoice != 0);
    const hbn::audio::AudioStreamInfo memoryInfo = service.streamInfo(memoryVoice);
    CHECK(memoryInfo.kind == hbn::audio::AudioStreamKind::Memory);
    CHECK(memoryInfo.source == "tone.ogg");
    CHECK(memoryInfo.sampleRate == fileInfo.sampleRate);
    CHECK(memoryInfo.channels == fileInfo.channels);
    CHECK(memoryInfo.duration == doctest::Approx(fileInfo.duration));
    CHECK(memoryInfo.decodedFrames > 0);
    service.stop(memoryVoice);
    service.shutdown();
}

TEST_CASE("audio service rejects unavailable asset streams") {
    hbn::audio::AudioService service;
    hbn::audio::AudioDeviceConfig config;
    config.requestHrtf = false;
    config.requestEfx = false;
    std::string error;
    REQUIRE(service.initialize(config, &error));

    hbn::asset::AssetService assets;
    hbn::audio::AudioPlayRequest request;
    const hbn::audio::AudioVoiceId voice =
        service.playAssetStream(assets, "missing.wav", request, 4, &error);
    CHECK(voice == 0);
    CHECK_FALSE(error.empty());
    service.shutdown();
}

TEST_CASE("audio service transitions between reverb presets") {
    hbn::audio::AudioService service;
    hbn::audio::AudioDeviceConfig config;
    config.requestHrtf = false;
    config.requestEfx = false;
    std::string error;
    REQUIRE(service.initialize(config, &error));

    const hbn::audio::AudioReverbSettings hall =
        hbn::audio::makeReverbPreset(hbn::audio::AudioReverbPreset::Hall);
    const hbn::audio::AudioReverbSettings room =
        hbn::audio::makeReverbPreset(hbn::audio::AudioReverbPreset::Room);
    CHECK(hall.enabled);
    CHECK(hall.decayTime == doctest::Approx(3.5f));
    CHECK(room.decayTime == doctest::Approx(0.8f));

    service.setBusReverbPreset(hbn::audio::AudioBus::Music, hbn::audio::AudioReverbPreset::Hall);
    CHECK_FALSE(service.busReverbTransitioning(hbn::audio::AudioBus::Music));
    CHECK(service.busReverb(hbn::audio::AudioBus::Music).decayTime == doctest::Approx(3.5f));

    service.setBusReverbPreset(hbn::audio::AudioBus::Music, hbn::audio::AudioReverbPreset::Room,
                               1.0);
    CHECK(service.busReverbTransitioning(hbn::audio::AudioBus::Music));
    service.update(0.5);
    CHECK(service.busReverbTransitioning(hbn::audio::AudioBus::Music));
    CHECK(service.busReverb(hbn::audio::AudioBus::Music).decayTime == doctest::Approx(2.15f));
    service.update(0.5);
    CHECK_FALSE(service.busReverbTransitioning(hbn::audio::AudioBus::Music));
    CHECK(service.busReverb(hbn::audio::AudioBus::Music).decayTime == doctest::Approx(0.8f));

    service.setBusReverbPreset(hbn::audio::AudioBus::Music, hbn::audio::AudioReverbPreset::Off,
                               0.5);
    CHECK(service.busReverbTransitioning(hbn::audio::AudioBus::Music));
    service.update(0.5);
    CHECK_FALSE(service.busReverbTransitioning(hbn::audio::AudioBus::Music));
    CHECK_FALSE(service.busReverb(hbn::audio::AudioBus::Music).enabled);
    service.shutdown();
}

TEST_CASE("audio device configures EFX reverb and reports HRTF") {
    hbn::audio::AudioService service;
    hbn::audio::AudioDeviceConfig config;
    config.requestHrtf = true;
    config.requestEfx = true;
    std::string error;
    REQUIRE(service.initialize(config, &error));

    const hbn::audio::AudioDeviceInfo device = service.deviceInfo();
    CHECK(device.hrtfRequested);
    CHECK(device.efxRequested);
    if (!device.hrtfAvailable) {
        CHECK_FALSE(device.hrtfEnabled);
    }
    if (device.efxAvailable) {
        CHECK(device.auxiliarySends > 0);
    }

    hbn::audio::AudioReverbSettings reverb;
    reverb.enabled = true;
    reverb.density = 0.7f;
    reverb.diffusion = 0.6f;
    reverb.gain = 0.4f;
    reverb.gainHighFrequency = 0.5f;
    reverb.decayTime = 2.2f;
    service.setBusReverb(hbn::audio::AudioBus::Music, reverb);
    const hbn::audio::AudioReverbSettings stored = service.busReverb(hbn::audio::AudioBus::Music);
    CHECK(stored.enabled);
    CHECK(stored.density == doctest::Approx(0.7f));
    CHECK(stored.diffusion == doctest::Approx(0.6f));
    CHECK(stored.gain == doctest::Approx(0.4f));
    CHECK(stored.gainHighFrequency == doctest::Approx(0.5f));
    CHECK(stored.decayTime == doctest::Approx(2.2f));
    CHECK_FALSE(service.busReverb(hbn::audio::AudioBus::Sfx).enabled);

    hbn::audio::AudioLowPassSettings lowPass;
    lowPass.enabled = true;
    lowPass.gain = 0.4f;
    lowPass.gainHighFrequency = 0.3f;
    service.setBusLowPass(hbn::audio::AudioBus::Music, lowPass);
    const hbn::audio::AudioLowPassSettings storedLowPass =
        service.busLowPass(hbn::audio::AudioBus::Music);
    CHECK(storedLowPass.enabled);
    CHECK(storedLowPass.gain == doctest::Approx(0.4f));
    CHECK(storedLowPass.gainHighFrequency == doctest::Approx(0.3f));
    CHECK_FALSE(service.busLowPass(hbn::audio::AudioBus::Sfx).enabled);

    const std::vector<std::byte> bytes = makeWav(16000);
    const hbn::audio::AudioClipId clip =
        service.loadWav("reverb.wav", std::span<const std::byte>(bytes), &error);
    REQUIRE(clip != 0);
    hbn::audio::AudioPlayRequest request;
    request.clip = clip;
    request.bus = hbn::audio::AudioBus::Music;
    request.loop = true;
    const hbn::audio::AudioVoiceId voice = service.play(request, &error);
    CHECK(error.empty());
    REQUIRE(voice != 0);
    CHECK(service.voiceInfo(voice).active);
    service.update();
    hbn::audio::AudioEnvironmentZone zone;
    zone.center = hbn::Vec3{0.0f, 0.0f, 0.0f};
    zone.halfExtents = hbn::Vec3{10.0f, 10.0f, 10.0f};
    zone.preset = hbn::audio::AudioReverbPreset::Hall;
    zone.transitionSeconds = 0.0f;
    const std::array<hbn::audio::AudioEnvironmentZone, 1> zones{zone};
    service.setEnvironmentZones(zones);
    CHECK(service.activeEnvironmentZone() == 0);
    service.update();
    service.setBusReverbPreset(hbn::audio::AudioBus::Music, hbn::audio::AudioReverbPreset::Hall,
                               0.5);
    CHECK(service.busReverbTransitioning(hbn::audio::AudioBus::Music));
    service.update(0.5);
    CHECK_FALSE(service.busReverbTransitioning(hbn::audio::AudioBus::Music));
    service.stop(voice);
    service.shutdown();
}

TEST_CASE("audio environment zones follow listener priority and transitions") {
    hbn::audio::AudioService service;
    hbn::audio::AudioDeviceConfig config;
    config.requestEfx = true;
    std::string error;
    REQUIRE(service.initialize(config, &error));

    std::vector<hbn::audio::AudioEnvironmentZone> zones(3);
    zones[0].center = hbn::Vec3{0.0f, 0.0f, 0.0f};
    zones[0].halfExtents = hbn::Vec3{2.0f, 2.0f, 2.0f};
    zones[0].preset = hbn::audio::AudioReverbPreset::Room;
    zones[0].transitionSeconds = 1.0f;
    zones[1].center = hbn::Vec3{10.0f, 0.0f, 0.0f};
    zones[1].halfExtents = hbn::Vec3{1.0f, 1.0f, 1.0f};
    zones[1].preset = hbn::audio::AudioReverbPreset::Hall;
    zones[1].priority = 5;
    zones[1].transitionSeconds = 0.5f;
    zones[2] = zones[1];
    zones[2].preset = hbn::audio::AudioReverbPreset::Cave;
    zones[2].priority = 10;
    zones[2].transitionSeconds = 0.25f;

    service.setEnvironmentZones(zones);
    CHECK(service.environmentZoneCount() == 3);
    CHECK(service.activeEnvironmentZone() == 0);
    CHECK(service.environmentReverb().enabled);
    CHECK(service.environmentReverbTransitioning());
    service.update(1.0);
    CHECK_FALSE(service.environmentReverbTransitioning());
    CHECK(service.environmentReverb().decayTime == doctest::Approx(0.8f));

    service.setListener(hbn::Vec3{10.0f, 0.0f, 0.0f}, hbn::Quat::identity());
    CHECK(service.activeEnvironmentZone() == 2);
    CHECK(service.environmentReverbTransitioning());
    service.update(0.25);
    CHECK_FALSE(service.environmentReverbTransitioning());
    CHECK(service.environmentReverb().decayTime == doctest::Approx(2.8f));

    service.setListener(hbn::Vec3{20.0f, 0.0f, 0.0f}, hbn::Quat::identity());
    CHECK(service.activeEnvironmentZone() == -1);
    CHECK(service.environmentReverbTransitioning());
    service.update(0.25);
    CHECK_FALSE(service.environmentReverbTransitioning());
    CHECK_FALSE(service.environmentReverb().enabled);

    service.clearEnvironmentZones();
    CHECK(service.environmentZoneCount() == 0);
    CHECK(service.activeEnvironmentZone() == -1);
    service.shutdown();
}

TEST_CASE("audio service applies timeline schedule and stop events") {
    hbn::audio::AudioService service;
    std::string error;
    REQUIRE(service.initialize(&error));

    const std::vector<std::byte> bytes = makeWav();
    REQUIRE(service.loadWav("timeline.wav", std::span<const std::byte>(bytes), &error) != 0);

    hbn::World world;
    const hbn::PersistentId target =
        world.commands().create({}, [&world](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = {3.0f, 4.0f, 5.0f};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    world.commands().flush(world.registry());

    hbn::timeline::TimelineAudioEvent schedule;
    schedule.action = hbn::timeline::TimelineAudioEvent::Action::Schedule;
    schedule.player = hbn::PersistentId(100);
    schedule.target = target;
    schedule.clip = "timeline.wav";
    schedule.loop = true;
    service.consumeTimelineEvent(schedule, world);
    CHECK(service.stats().voices == 1);

    hbn::timeline::TimelineAudioEvent volume;
    volume.action = hbn::timeline::TimelineAudioEvent::Action::Volume;
    volume.player = schedule.player;
    volume.target = target;
    volume.clip = schedule.clip;
    volume.value = 0.5f;
    service.consumeTimelineEvent(volume, world);

    hbn::timeline::TimelineAudioEvent stop;
    stop.action = hbn::timeline::TimelineAudioEvent::Action::Stop;
    stop.player = schedule.player;
    stop.target = target;
    stop.clip = schedule.clip;
    service.consumeTimelineEvent(stop, world);
    CHECK(service.stats().voices == 0);
    service.shutdown();
}

TEST_CASE("audio system publishes ECS reverb zones") {
    hbn::audio::AudioService service;
    std::string error;
    REQUIRE(service.initialize(&error));

    hbn::World world;
    const hbn::PersistentId root = world.commands().create({}, [&world](const entt::entity entity) {
        hbn::LocalTransform transform;
        transform.position = {0.0f, 0.0f, 0.0f};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        world.registry().emplace<hbn::AudioListener>(entity, hbn::AudioListener{});
        hbn::AudioReverbZone zone;
        zone.halfExtents = {5.0f, 5.0f, 5.0f};
        zone.preset = hbn::AudioReverbPreset::Room;
        zone.transitionSeconds = 0.0f;
        world.registry().emplace<hbn::AudioReverbZone>(entity, zone);
    });
    world.commands().flush(world.registry());

    hbn::audio::AudioSystem system(service);
    REQUIRE(system.update(world, &error));
    CHECK(error.empty());
    CHECK(system.stats().environmentZones == 1);
    CHECK(service.activeEnvironmentZone() == 0);
    CHECK(service.environmentReverb().enabled);
    CHECK(service.environmentReverb().decayTime == doctest::Approx(0.8f));
    CHECK_FALSE(service.environmentReverbTransitioning());

    REQUIRE(system.update(world, &error));
    CHECK(system.stats().environmentZones == 1);
    CHECK(service.activeEnvironmentZone() == 0);

    world.commands().removeComponent<hbn::AudioReverbZone>(world.lookup(root));
    world.commands().flush(world.registry());
    REQUIRE(system.update(world, &error));
    CHECK(system.stats().environmentZones == 0);
    CHECK(service.activeEnvironmentZone() == -1);
    CHECK(service.environmentReverbTransitioning());
    service.update(0.5);
    CHECK_FALSE(service.environmentReverbTransitioning());
    CHECK_FALSE(service.environmentReverb().enabled);

    system.reset();
    CHECK(system.stats().environmentZones == 0);
    service.shutdown();
}

TEST_CASE("audio system drives ECS sources and listeners") {
    hbn::audio::AudioService service;
    std::string error;
    REQUIRE(service.initialize(&error));

    const std::vector<std::byte> bytes = makeWav();
    const hbn::audio::AudioClipId clip =
        service.loadWav("ecs.wav", std::span<const std::byte>(bytes), &error);
    REQUIRE(clip != 0);
    const hbn::asset::AssetGuid guid = makeGuid(7);

    hbn::World world;
    const hbn::PersistentId root = world.commands().create({}, [&world](const entt::entity entity) {
        hbn::LocalTransform transform;
        transform.position = {1.0f, 2.0f, 3.0f};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        world.registry().emplace<hbn::AudioListener>(entity, hbn::AudioListener{});
    });
    const hbn::PersistentId source =
        world.commands().create(root, [&world, guid](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = {0.0f, 0.0f, 4.0f};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::AudioSource component;
            component.clip = guid;
            component.bus = hbn::AudioBus::Music;
            component.volume = 0.4f;
            component.loop = true;
            world.registry().emplace<hbn::AudioSource>(entity, component);
        });
    world.commands().flush(world.registry());

    hbn::audio::AudioSystem system(service);
    system.setClipResolver([clip, guid](const hbn::asset::AssetGuid& value) {
        return value == guid ? clip : hbn::audio::AudioClipId{};
    });
    REQUIRE(system.update(world, &error));
    CHECK(error.empty());
    CHECK(system.stats().sources == 1);
    CHECK(system.stats().started == 1);
    CHECK(system.stats().voices == 1);
    CHECK(system.stats().listenerUpdates == 1);

    const hbn::audio::AudioVoiceInfo info = service.voiceInfo(1);
    CHECK(info.active);
    CHECK(info.bus == hbn::audio::AudioBus::Music);
    CHECK(info.gain == doctest::Approx(0.4f));
    CHECK(info.position.x == doctest::Approx(1.0f));
    CHECK(info.position.y == doctest::Approx(2.0f));
    CHECK(info.position.z == doctest::Approx(7.0f));

    world.commands().removeComponent<hbn::AudioSource>(world.lookup(source));
    world.commands().flush(world.registry());
    REQUIRE(system.update(world, &error));
    CHECK(system.stats().sources == 0);
    CHECK(system.stats().voices == 0);
    CHECK(service.stats().voices == 0);
    service.stopAll();

    for (int index = 0; index < 2; ++index) {
        world.commands().create(root, [&world, guid, index](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = {static_cast<float>(index), 0.0f, 0.0f};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::AudioSource component;
            component.clip = guid;
            component.loop = true;
            component.priority = index == 0 ? 0 : 10;
            world.registry().emplace<hbn::AudioSource>(entity, component);
        });
    }
    world.commands().flush(world.registry());
    system.setMaxVoices(1);
    REQUIRE(system.update(world, &error));
    CHECK(system.stats().started == 1);
    CHECK(system.stats().capped == 1);
    CHECK(system.stats().virtualized == 1);
    CHECK(system.stats().voices == 1);
    CHECK(service.voiceInfo(1).position.x == doctest::Approx(2.0f));

    for (const auto [entity, ignored] : world.registry().view<const hbn::AudioSource>().each()) {
        (void)ignored;
        world.commands().removeComponent<hbn::AudioSource>(entity);
    }
    world.commands().flush(world.registry());
    system.reset();
    service.stopAll();

    world.commands().create(root, [&world, guid](const entt::entity entity) {
        hbn::LocalTransform transform;
        transform.position = {0.0f, 0.0f, 0.0f};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::AudioSource component;
        component.clip = guid;
        component.loop = true;
        component.priority = -1;
        world.registry().emplace<hbn::AudioSource>(entity, component);
    });
    world.commands().flush(world.registry());
    REQUIRE(system.update(world, &error));
    CHECK(system.stats().started == 1);
    CHECK(system.stats().voices == 1);

    world.commands().create(root, [&world, guid](const entt::entity entity) {
        hbn::LocalTransform transform;
        transform.position = {1.0f, 0.0f, 0.0f};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::AudioSource component;
        component.clip = guid;
        component.loop = true;
        component.priority = 10;
        world.registry().emplace<hbn::AudioSource>(entity, component);
    });
    world.commands().flush(world.registry());
    REQUIRE(system.update(world, &error));
    CHECK(system.stats().preempted == 1);
    CHECK(system.stats().voices == 1);
    CHECK_FALSE(service.voiceInfo(1).active);
    CHECK(service.voiceInfo(2).active);
    CHECK(service.voiceInfo(2).position.x == doctest::Approx(2.0f));

    system.reset();
    CHECK(system.stats().voices == 0);
    CHECK(service.stats().voices == 0);
    service.shutdown();
}

TEST_CASE("audio service streams pushed PCM and advances its logical clock") {
    hbn::audio::AudioService service;
    hbn::audio::AudioDeviceConfig config;
    config.requestHrtf = false;
    config.requestEfx = false;
    config.openDevice = false;
    std::string error;
    REQUIRE(service.initialize(config, &error));
    CHECK_FALSE(service.deviceAvailable());

    hbn::audio::AudioPcmStreamDesc desc;
    desc.sampleRate = 48000;
    desc.channels = 2;
    desc.bus = hbn::audio::AudioBus::Music;
    desc.volume = 0.5f;
    const hbn::audio::AudioVoiceId voice = service.playPcmStream(desc, &error);
    CHECK(error.empty());
    REQUIRE(voice != 0);
    CHECK(service.voiceInfo(voice).streaming);
    CHECK(service.voiceInfo(voice).bus == hbn::audio::AudioBus::Music);
    CHECK(service.streamInfo(voice).kind == hbn::audio::AudioStreamKind::Pcm);
    CHECK(service.streamInfo(voice).sampleRate == 48000);
    CHECK(service.streamInfo(voice).channels == 2);
    CHECK(service.pcmStreamTime(voice) == doctest::Approx(0.0));
    CHECK(service.stats().streams == 1);

    std::vector<float> samples(480 * 2, 0.25f);
    CHECK(service.pushPcm(voice, samples, &error));
    CHECK(error.empty());
    CHECK(service.streamInfo(voice).decodedFrames == 480);
    service.update(0.005);
    CHECK(service.pcmStreamTime(voice) == doctest::Approx(0.005));

    CHECK(service.setPcmStreamPaused(voice, true));
    CHECK(service.voiceInfo(voice).paused);
    service.update(0.01);
    CHECK(service.pcmStreamTime(voice) == doctest::Approx(0.005));
    CHECK(service.setPcmStreamPaused(voice, false));
    service.update(0.005);
    CHECK(service.pcmStreamTime(voice) == doctest::Approx(0.01));

    std::vector<float> tail(240 * 2, -0.25f);
    CHECK(service.pushPcm(voice, tail, &error));
    service.update(0.005);
    CHECK(service.pcmStreamTime(voice) == doctest::Approx(0.015));

    CHECK(service.setPcmStreamTime(voice, 2.0));
    CHECK(service.pcmStreamTime(voice) == doctest::Approx(2.0));
    CHECK(service.streamInfo(voice).decodedFrames == 0);
    CHECK(service.pushPcm(voice, samples, &error));
    service.update(0.01);
    CHECK(service.pcmStreamTime(voice) == doctest::Approx(2.01));

    const std::array<float, 3> malformed{0.0f, 0.0f, 0.0f};
    CHECK_FALSE(service.pushPcm(voice, malformed, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(service.setPcmStreamTime(voice, -1.0));

    hbn::audio::AudioPcmStreamDesc invalid;
    invalid.channels = 3;
    CHECK(service.playPcmStream(invalid, &error) == 0);
    CHECK_FALSE(error.empty());

    std::vector<float> full(96000 * 2, 0.0f);
    CHECK(service.pushPcm(voice, full, &error));
    const std::array<float, 2> oneFrame{0.0f, 0.0f};
    CHECK_FALSE(service.pushPcm(voice, oneFrame, &error));
    CHECK_FALSE(error.empty());

    service.stop(voice);
    CHECK_FALSE(service.streamInfo(voice).active);
    CHECK(service.stats().streams == 0);
    CHECK_FALSE(service.pushPcm(voice, samples, &error));
    service.shutdown();
}

#if defined(HBN_AUDIO_TEST_HAS_LANG_PACK) && defined(HBN_AUDIO_TEST_HAS_PARCEL)
TEST_CASE("audio system reloads clips after active language pack changes") {
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_audio_language_pack";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root);

    constexpr std::string_view kAddress = "audio/voice";
    const std::vector<std::byte> baseWav = makeWav(8000);
    const std::vector<std::byte> localizedWav = makeWav(16000);
    const PackedAudio base = packAudio(root / "base", "hbn_audio_l10n_base", 41, kAddress, baseWav);
    writeBytes(root / "localized.wav", localizedWav);
    writeTextFile(root / "resources.json",
                  std::string(R"({"schema":1,"resources":[{"address":")") + std::string(kAddress) +
                      R"(","type":"audio","sources":{"en":"localized.wav"}}]})");

    hbn::lang_pack::BuildOptions options;
    options.basePackage = base.root;
    options.resourcesFile = root / "resources.json";
    options.outputRoot = root / "languages";
    options.locale = "en";
    options.name = "English";
    options.jobs = 1;
    hbn::lang_pack::BuildReport report;
    std::string error;
    REQUIRE_MESSAGE(hbn::lang_pack::buildLanguagePack(options, report, &error), error);

    hbn::asset::AssetConfig config;
    config.packageName = "hbn_audio_l10n_base";
    config.root = base.root.string();
    config.workerThreads = 1;
    hbn::asset::AssetService assets;
    REQUIRE(assets.initialize(config, &error));

    hbn::audio::AudioService service;
    REQUIRE(service.initialize(&error));
    hbn::World world;
    const hbn::PersistentId parent =
        world.commands().create({}, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    world.commands().create(parent, [&world, &base](const entt::entity entity) {
        world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        hbn::AudioSource source;
        source.clip = base.guid;
        source.playOnAwake = true;
        source.loop = true;
        world.registry().emplace<hbn::AudioSource>(entity, source);
    });
    world.commands().flush(world.registry());

    hbn::audio::AudioSystem system(service);
    system.setAssetService(&assets);
    REQUIRE(system.update(world, &error));
    CHECK(system.stats().started == 1);
    CHECK(service.stats().voices == 1);
    const hbn::audio::AudioClipId baseClip = service.findClip(base.address);
    REQUIRE(baseClip != 0);
    CHECK(service.clipInfo(baseClip).duration == doctest::Approx(16.0 / 8000.0));

    const hbn::asset::LanguagePackMount mount{report.packageName, report.assetsRoot.string(), "en"};
    REQUIRE(assets.mountLanguagePack(mount, &error));
    REQUIRE(assets.setActiveLanguagePack("en"));
    system.handleLocaleChanged();
    CHECK(service.stats().voices == 0);
    CHECK(service.findClip(base.address) == 0);

    REQUIRE(system.update(world, &error));
    CHECK(system.stats().started == 0);
    const hbn::audio::AudioClipId localizedClip = service.findClip(base.address);
    REQUIRE(localizedClip != 0);
    CHECK(service.clipInfo(localizedClip).duration == doctest::Approx(16.0 / 16000.0));

    REQUIRE(assets.setActiveLanguagePack(""));
    system.handleLocaleChanged();
    REQUIRE(system.update(world, &error));
    const hbn::audio::AudioClipId restoredClip = service.findClip(base.address);
    REQUIRE(restoredClip != 0);
    CHECK(service.clipInfo(restoredClip).duration == doctest::Approx(16.0 / 8000.0));

    system.reset();
    service.shutdown();
    assets.shutdown();
    CHECK(assets.leaks());
    std::filesystem::remove_all(root, fsError);
}
#endif