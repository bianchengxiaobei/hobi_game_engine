#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include <anim/clip/Clip.h>
#include <anim/clip/ClipIO.h>

#include <hbn/asset/asset.hpp>
#include <hbn/camera/camera.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/video_components.hpp>
#include <hbn/timeline/cpu_particles.hpp>
#include <hbn/timeline/timeline.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/skin.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_TIMELINE_TEST_HAS_LANG_PACK)
#include "lang_pack.hpp"
#endif

#if defined(HBN_TIMELINE_TEST_HAS_PARCEL)
#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/raw_file_asset.hpp>
#include <parcel/assets/serializers.hpp>
#include <parcel/core/hash.hpp>
#include <parcel/pack/pack.hpp>
#endif

namespace {

constexpr std::string_view kTimelineJson = R"json(
{
  "version": 1,
  "name": "TimelineTest",
  "duration": 2.0,
  "markerTrack": 2,
  "bindings": [
    { "index": 0, "name": "ActivationTarget", "kind": "activation" },
    { "index": 1, "name": "AudioTarget", "kind": "audio" }
  ],
  "tracks": [
    { "index": 0, "kind": "activation", "name": "Activation", "binding": 0, "clips": [0] },
    { "index": 1, "kind": "audio", "name": "Audio", "binding": 1, "clips": [1] },
    { "index": 2, "kind": "signal", "name": "Signals", "binding": -1, "clips": [] }
  ],
  "clips": [
    {
      "index": 0,
      "track": 0,
      "displayName": "Show",
      "start": 0.0,
      "duration": 2.0,
      "asset": { "type": "activation" }
    },
    {
      "index": 1,
      "track": 1,
      "displayName": "Bgm",
      "start": 0.0,
      "duration": 2.0,
      "asset": { "type": "audioClip", "clip": "audio/bgm.ogg", "loop": true }
    }
  ],
  "markers": [
    {
      "index": 0,
      "track": 2,
      "time": 0.5,
      "type": "signal",
      "signal": "signals/footstep",
      "flags": ["retroactive"]
    },
    {
      "index": 1,
      "track": 2,
      "time": 1.5,
      "type": "signal",
      "signal": "signals/door",
      "flags": ["triggerOnce"]
    }
  ]
}
)json";

constexpr std::string_view kControlJson = R"json(
{
  "version": 1,
  "name": "TimelineControlTest",
  "duration": 1.0,
  "bindings": [
    { "index": 0, "name": "TimeControlTarget", "kind": "gameObject" }
  ],
  "tracks": [
    { "index": 0, "kind": "control", "name": "Control", "binding": 0, "clips": [0] }
  ],
  "clips": [
    {
      "index": 0,
      "track": 0,
      "displayName": "Control",
      "start": 0.0,
      "duration": 1.0,
      "asset": {
        "type": "control",
        "active": false,
        "updateParticle": false,
        "updateDirector": false,
        "updateTimeControl": true,
        "searchHierarchy": false
      }
    }
  ],
  "markers": []
}
)json";

constexpr std::string_view kHierarchyControlJson = R"json(
{
  "version": 1,
  "name": "TimelineHierarchyControlTest",
  "duration": 1.0,
  "bindings": [
    { "index": 0, "name": "TimeControlRoot", "kind": "gameObject" }
  ],
  "tracks": [
    { "index": 0, "kind": "control", "name": "Control", "binding": 0, "clips": [0] }
  ],
  "clips": [
    {
      "index": 0,
      "track": 0,
      "displayName": "Control",
      "start": 0.0,
      "duration": 1.0,
      "asset": {
        "type": "control",
        "active": false,
        "updateParticle": false,
        "updateDirector": false,
        "updateTimeControl": true,
        "searchHierarchy": true
      }
    }
  ],
  "markers": []
}
)json";

constexpr std::string_view kNestedTimelineJson = R"json(
{
  "version": 1,
  "name": "NestedTimelineTest",
  "duration": 2.0,
  "bindings": [],
  "tracks": [],
  "clips": [],
  "markers": []
}
)json";

constexpr std::string_view kNestedDirectorControlJson = R"json(
{
  "version": 1,
  "name": "TimelineNestedDirectorTest",
  "duration": 1.0,
  "bindings": [
    { "index": 0, "name": "DirectorRoot", "kind": "gameObject" }
  ],
  "tracks": [
    { "index": 0, "kind": "control", "name": "Control", "binding": 0, "clips": [0] }
  ],
  "clips": [
    {
      "index": 0,
      "track": 0,
      "displayName": "Control",
      "start": 0.0,
      "duration": 1.0,
      "asset": {
        "type": "control",
        "active": false,
        "updateParticle": false,
        "updateDirector": true,
        "updateTimeControl": false,
        "searchHierarchy": true
      }
    }
  ],
  "markers": []
}
)json";

constexpr std::string_view kPrefabControlJson = R"json(
{
  "version": 1,
  "name": "TimelinePrefabTest",
  "duration": 1.0,
  "bindings": [
    { "index": 0, "name": "PrefabBinding", "kind": "gameObject" }
  ],
  "tracks": [
    { "index": 0, "kind": "control", "name": "Prefab", "binding": 0, "clips": [0] }
  ],
  "clips": [
    {
      "index": 0,
      "track": 0,
      "displayName": "Prefab",
      "start": 0.0,
      "duration": 1.0,
      "asset": {
        "type": "control",
        "active": true,
        "prefab": "fx/test.prefab",
        "updateParticle": false,
        "updateDirector": false,
        "updateTimeControl": false,
        "searchHierarchy": false
      }
    }
  ],
  "markers": []
}
)json";

constexpr std::string_view kCameraTrackJson = R"json(
{
  "version": 1,
  "name": "TimelineCameraTest",
  "duration": 1.0,
  "bindings": [
    { "index": 0, "name": "Camera", "kind": "gameObject" }
  ],
  "tracks": [
    {
      "index": 0,
      "kind": "custom",
      "typeId": "HBN.CameraTrack",
      "name": "Camera",
      "binding": 0,
      "clips": [0]
    }
  ],
  "clips": [
    {
      "index": 0,
      "track": 0,
      "displayName": "Shot",
      "start": 0.0,
      "duration": 1.0,
      "asset": {
        "type": "custom",
        "typeId": "HBN.CameraClip",
        "params": {
          "positionX": 1.0,
          "positionY": 2.0,
          "positionZ": 3.0,
          "rotationY": 90.0,
          "fieldOfView": 0.5,
          "priority": 7,
          "enabled": true
        }
      }
    }
  ],
  "markers": []
}
)json";

constexpr std::string_view kVideoTrackJson = R"json(
{
  "version": 1,
  "name": "TimelineVideoTest",
  "duration": 1.0,
  "bindings": [
    { "index": 0, "name": "Video", "kind": "gameObject" }
  ],
  "tracks": [
    {
      "index": 0,
      "kind": "custom",
      "typeId": "HBN.VideoTrack",
      "name": "Video",
      "binding": 0,
      "clips": [0]
    }
  ],
  "clips": [
    {
      "index": 0,
      "track": 0,
      "displayName": "Intro",
      "start": 0.0,
      "duration": 1.0,
      "asset": {
        "type": "custom",
        "typeId": "HBN.VideoClip",
        "params": {
          "clip": "video/intro.webm",
          "loop": true,
          "speed": 1.5,
          "volume": 0.5,
          "mute": false
        }
      }
    }
  ],
  "markers": []
}
)json";

constexpr std::string_view kParticleControlJson = R"json(
{
  "version": 1,
  "name": "TimelineParticleTest",
  "duration": 1.0,
  "bindings": [
    { "index": 0, "name": "ParticleRoot", "kind": "particle" }
  ],
  "tracks": [
    { "index": 0, "kind": "control", "name": "Particles", "binding": 0, "clips": [0] }
  ],
  "clips": [
    {
      "index": 0,
      "track": 0,
      "displayName": "Burst",
      "start": 0.0,
      "duration": 1.0,
      "asset": {
        "type": "control",
        "active": false,
        "updateParticle": true,
        "updateDirector": false,
        "updateTimeControl": false,
        "searchHierarchy": true
      }
    }
  ],
  "markers": []
}
)json";

class MockPrefabSource final : public hbn::timeline::TimelinePrefabSource {
  public:
    hbn::PersistentId instantiate(hbn::World& world, const hbn::PersistentId parent,
                                  std::string* error) override {
        ++instantiateCalls;
        lastParent = parent;
        if (error != nullptr) {
            error->clear();
        }
        lastRoot = world.commands().create(parent);
        return lastRoot;
    }

    void destroy(hbn::World& world, const hbn::PersistentId root) noexcept override {
        ++destroyCalls;
        lastDestroyed = root;
        world.commands().destroy(root);
    }

    std::size_t instantiateCalls = 0;
    std::size_t destroyCalls = 0;
    hbn::PersistentId lastParent{};
    hbn::PersistentId lastRoot{};
    hbn::PersistentId lastDestroyed{};
};

class MockParticleTarget final : public hbn::timeline::TimelineParticleTarget {
  public:
    void simulate(const double seconds, const bool restart, const bool fixedTimeStep) override {
        ++simulateCalls;
        restartSeen = restartSeen || restart;
        fixedTimeStepSeen = fixedTimeStepSeen || fixedTimeStep;
        timeValue += seconds;
    }

    void stop(const bool clear) override {
        ++stopCalls;
        if (clear) {
            timeValue = 0.0;
        }
    }

    void setRandomSeed(const std::uint32_t seed) override { randomSeed = seed; }
    double duration() const override { return 1.0; }
    bool looping() const override { return false; }
    double time() const override { return timeValue; }

    std::size_t simulateCalls = 0;
    std::size_t stopCalls = 0;
    std::uint32_t randomSeed = 0;
    bool restartSeen = false;
    bool fixedTimeStepSeen = false;
    double timeValue = 0.0;
};
constexpr std::string_view kLocalizedTimelineJson = R"json(
{
  "version": 1,
  "id": "timeline.intro",
  "name": "TimelineLocalizedTest",
  "duration": 3.0,
  "markerTrack": 1,
  "bindings": [
    { "index": 0, "id": "binding.audio", "name": "AudioTarget", "kind": "audio" }
  ],
  "tracks": [
    { "index": 0, "id": "track.audio", "kind": "audio", "name": "Audio", "binding": 0, "clips": [0] },
    { "index": 1, "id": "track.markers", "kind": "signal", "name": "Signals", "binding": -1, "clips": [] }
  ],
  "clips": [
    {
      "index": 0,
      "id": "clip.voice",
      "trackId": "track.audio",
      "track": 0,
      "displayName": "Voice",
      "start": 1.0,
      "duration": 2.5,
      "asset": { "type": "audioClip", "clip": "audio/voice.ogg" }
    }
  ],
  "markers": [
    {
      "index": 0,
      "id": "marker.cue",
      "trackId": "track.markers",
      "track": 1,
      "time": 1.5,
      "type": "signal",
      "signal": "signals/cue",
      "flags": ["retroactive"]
    }
  ]
}
)json";

constexpr std::string_view kTimelineLanguageJson = R"json(
{
  "version": 1,
  "id": "timeline.intro",
  "name": "TimelineLocalizedTest",
  "duration": 2.0,
  "markerTrack": 1,
  "bindings": [
    { "index": 0, "id": "binding.audio", "name": "AudioTarget", "kind": "audio" }
  ],
  "tracks": [
    { "index": 0, "id": "track.audio", "kind": "audio", "name": "Audio", "binding": 0, "clips": [0] },
    { "index": 1, "id": "track.markers", "kind": "signal", "name": "Signals", "binding": -1, "clips": [] }
  ],
  "clips": [
    {
      "index": 0,
      "id": "clip.voice",
      "trackId": "track.audio",
      "track": 0,
      "displayName": "Voice",
      "start": 0.0,
      "duration": 2.0,
      "asset": { "type": "audioClip", "clip": "audio/voice.ogg" }
    }
  ],
  "markers": [
    {
      "index": 0,
      "id": "marker.cue",
      "trackId": "track.markers",
      "track": 1,
      "time": 0.5,
      "type": "signal",
      "signal": "signals/cue",
      "flags": ["retroactive"]
    },
    {
      "index": 1,
      "id": "marker.tail",
      "trackId": "track.markers",
      "track": 1,
      "time": 1.8,
      "type": "signal",
      "signal": "signals/tail",
      "flags": ["retroactive"]
    }
  ]
}
)json";

constexpr std::string_view kTimelineLanguageMismatchJson = R"json(
{
  "version": 1,
  "id": "timeline.intro",
  "name": "TimelineLocalizedMismatch",
  "duration": 2.0,
  "markerTrack": 1,
  "bindings": [
    { "index": 0, "id": "binding.audio", "name": "AudioTarget", "kind": "audio" }
  ],
  "tracks": [
    { "index": 0, "id": "track.audio", "kind": "audio", "name": "Audio", "binding": 0, "clips": [0] },
    { "index": 1, "id": "track.markers", "kind": "signal", "name": "Signals", "binding": -1, "clips": [] }
  ],
  "clips": [
    {
      "index": 0,
      "id": "clip.voice",
      "trackId": "track.audio",
      "track": 0,
      "displayName": "Voice",
      "start": 0.0,
      "duration": 2.0,
      "asset": { "type": "audioClip", "clip": "audio/voice.ogg" }
    }
  ],
  "markers": [
    {
      "index": 0,
      "id": "marker.other",
      "trackId": "track.markers",
      "track": 1,
      "time": 0.5,
      "type": "signal",
      "signal": "signals/cue",
      "flags": ["retroactive"]
    }
  ]
}
)json";

constexpr std::string_view kAnimationJson = R"json(
{
  "version": 1,
  "name": "TimelineAnimationTest",
  "duration": 1.0,
  "bindings": [
    { "index": 0, "name": "AnimatedSkin", "kind": "animation" }
  ],
  "tracks": [
    { "index": 0, "kind": "animation", "name": "Move", "binding": 0, "clips": [0] }
  ],
  "clips": [
    {
      "index": 0,
      "track": 0,
      "displayName": "Move",
      "start": 0.0,
      "duration": 1.0,
      "asset": { "type": "animationClip", "clip": "clips/test.ab" }
    }
  ],
  "markers": []
}
)json";

hbn::asset::AssetGuid makeGuid(const std::uint8_t first = 0x91) {
    hbn::asset::AssetGuid guid;
    guid.bytes[0] = first;
    guid.bytes[15] = 0x2c;
    return guid;
}

void writeTimelineFile(const std::filesystem::path& path, const std::string_view text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary);
    REQUIRE(file);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    REQUIRE(file);
}

#if defined(HBN_TIMELINE_TEST_HAS_PARCEL)
struct PackedTimeline {
    std::filesystem::path root;
    std::string address;
    hbn::asset::AssetGuid guid;
};

PackedTimeline packTimeline(const std::filesystem::path& root, const std::string_view packageName,
                            const std::uint8_t guidSeed, const std::string_view address,
                            const std::string_view json) {
    const std::filesystem::path project = root / "project";
    const std::filesystem::path cooked = root / "cooked";
    const std::filesystem::path output = root / "build";
    std::filesystem::create_directories(project);
    std::filesystem::create_directories(cooked);

    parcel::assets::TypeRegistry registry;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(registry));
    parcel::assets::RawFileAsset raw;
    raw.name = "timeline.json";
    raw.data.resize(json.size());
    for (std::size_t index = 0; index < json.size(); ++index) {
        raw.data[index] = static_cast<std::byte>(json[index]);
    }
    const auto encoded = parcel::assets::EncodeAssetBytes(raw, registry);
    REQUIRE(encoded);

    const hbn::asset::AssetGuid guid = makeGuid(guidSeed);
    parcel::core::AssetGuid parcelGuid;
    parcelGuid.bytes = guid.bytes;
    const std::filesystem::path cookedFile = cooked / (parcelGuid.ToHex() + ".prca");
    {
        std::ofstream file(cookedFile, std::ios::binary);
        REQUIRE(file);
        const std::vector<std::byte>& bytes = encoded.Value();
        file.write(reinterpret_cast<const char*>(bytes.data()),
                   static_cast<std::streamsize>(bytes.size()));
        REQUIRE(file);
    }

    const hbn::asset::AssetGuid noteGuid = makeGuid(static_cast<std::uint8_t>(guidSeed + 1U));
    parcel::core::AssetGuid noteParcelGuid;
    noteParcelGuid.bytes = noteGuid.bytes;
    parcel::assets::RawFileAsset note;
    note.name = "note.txt";
    const std::string noteText = "translated note";
    note.data.resize(noteText.size());
    for (std::size_t index = 0; index < noteText.size(); ++index) {
        note.data[index] = static_cast<std::byte>(noteText[index]);
    }
    const auto encodedNote = parcel::assets::EncodeAssetBytes(note, registry);
    REQUIRE(encodedNote);
    {
        std::ofstream file(cooked / (noteParcelGuid.ToHex() + ".prca"), std::ios::binary);
        REQUIRE(file);
        const std::vector<std::byte>& bytes = encodedNote.Value();
        file.write(reinterpret_cast<const char*>(bytes.data()),
                   static_cast<std::streamsize>(bytes.size()));
        REQUIRE(file);
    }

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
    collector.name = "timeline";
    collector.type = parcel::pack::CollectorType::Main;
    collector.files = {parcelGuid.ToHex() + ".prca"};
    collector.address_rule = parcel::pack::AddressRule::Address;
    collector.address = std::string(address);
    collector.bundle = "timeline";
    collector.share = false;
    pack.collectors.push_back(std::move(collector));

    parcel::pack::CollectorConfig noteCollector;
    noteCollector.name = "note";
    noteCollector.type = parcel::pack::CollectorType::Main;
    noteCollector.files = {noteParcelGuid.ToHex() + ".prca"};
    noteCollector.address_rule = parcel::pack::AddressRule::Address;
    noteCollector.address = "text/note";
    noteCollector.bundle = "note";
    noteCollector.share = false;
    pack.collectors.push_back(std::move(noteCollector));

    const auto packed = parcel::pack::RunPack(pack);
    if (!packed) {
        MESSAGE("timeline pack failed: " << packed.GetError().ToString());
    }
    REQUIRE(packed);
    return PackedTimeline{std::filesystem::path(packed.Value().output_directory),
                          std::string(address), guid};
}
#endif

struct TimelineFixture {
    hbn::World world;
    hbn::timeline::TimelineService service;
    hbn::PersistentId activation{};
    hbn::PersistentId audio{};
    hbn::PersistentId player{};
    bool loaded = false;

    TimelineFixture() {
        loaded = service.loadAsset(
            makeGuid(),
            std::span<const std::byte>(reinterpret_cast<const std::byte*>(kTimelineJson.data()),
                                       kTimelineJson.size()));
        if (!loaded) {
            return;
        }
        activation = world.commands().create({}, [this](const entt::entity entity) {
            world.registry().emplace<hbn::Disabled>(entity, hbn::Disabled{1});
        });
        audio = world.commands().create({});
        player = world.commands().create({}, [this](const entt::entity entity) {
            hbn::timeline::TimelinePlayer component;
            component.asset = makeGuid();
            component.state = hbn::timeline::TimelinePlaybackState::Playing;
            component.bindings = {activation, audio};
            world.registry().emplace<hbn::timeline::TimelinePlayer>(entity, std::move(component));
        });
        world.commands().flush(world.registry());
    }

    hbn::timeline::TimelinePlayer& component() {
        return world.registry().get<hbn::timeline::TimelinePlayer>(world.lookup(player));
    }

    void step(const float dt) {
        std::string error;
        CHECK(service.update(world, dt, &error));
        CHECK(error.empty());
    }
};

} // namespace

TEST_CASE("timeline service loads signal activation and audio tracks") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    TimelineFixture fixture;
    REQUIRE(fixture.loaded);
    fixture.step(0.5f);
    fixture.world.endFrame();

    CHECK(fixture.service.stats().players == 1);
    CHECK(fixture.service.stats().playing == 1);
    CHECK(fixture.component().time == doctest::Approx(0.5).epsilon(1e-6));
    CHECK_FALSE(fixture.service.signals().empty());
    CHECK(fixture.service.signals().front().signalHash != 0);
    CHECK(fixture.service.signals().front().target == fixture.player);
    CHECK_FALSE(fixture.service.activationEvents().empty());
    CHECK(fixture.service.activationEvents().front().target == fixture.activation);
    CHECK(fixture.service.activationEvents().front().active);
    CHECK_FALSE(fixture.service.audioEvents().empty());
    CHECK(fixture.service.audioEvents().front().target == fixture.audio);
    CHECK_FALSE(
        fixture.world.registry().all_of<hbn::Disabled>(fixture.world.lookup(fixture.activation)));
}

TEST_CASE("timeline pause stops time and speed scales playback") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    TimelineFixture fixture;
    REQUIRE(fixture.loaded);
    fixture.step(0.5f);
    REQUIRE(fixture.service.pause(fixture.world, fixture.player));
    const double pausedTime = fixture.component().time;

    fixture.step(1.0f);
    CHECK(fixture.component().time == doctest::Approx(pausedTime).epsilon(1e-6));
    CHECK(fixture.component().state == hbn::timeline::TimelinePlaybackState::Paused);

    CHECK(fixture.service.play(fixture.world, fixture.player));
    fixture.component().speed = 2.0f;
    fixture.step(0.25f);
    CHECK(fixture.component().time == doctest::Approx(pausedTime + 0.5).epsilon(1e-5));
    CHECK(fixture.component().state == hbn::timeline::TimelinePlaybackState::Playing);
}

TEST_CASE("timeline playback fires a later marker at its frame") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    TimelineFixture fixture;
    REQUIRE(fixture.loaded);
    fixture.step(1.5f);

    CHECK(fixture.component().time == doctest::Approx(1.5).epsilon(1e-5));
    REQUIRE(fixture.service.signals().size() >= 2);
    CHECK(fixture.service.signals().back().target == fixture.player);
    CHECK(fixture.service.signals().back().time == doctest::Approx(1.5).epsilon(1e-5));
}

TEST_CASE("timeline seek does not dispatch markers") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    TimelineFixture fixture;
    REQUIRE(fixture.loaded);
    fixture.step(0.25f);
    REQUIRE(fixture.service.setTime(fixture.world, fixture.player, 1.4));
    fixture.step(0.1f);

    CHECK(fixture.component().time == doctest::Approx(1.5).epsilon(1e-5));
    CHECK(fixture.service.signals().empty());
}

TEST_CASE("timeline control track drives the bound time control target") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    hbn::World world;
    hbn::timeline::TimelineService service;
    const hbn::asset::AssetGuid guid = makeGuid();
    std::string error;
    REQUIRE(service.loadAsset(
        guid,
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(kControlJson.data()),
                                   kControlJson.size()),
        &error));
    CHECK(error.empty());

    const hbn::PersistentId target = world.commands().create({});
    const hbn::PersistentId child = world.commands().create(target);
    const hbn::PersistentId player =
        world.commands().create({}, [&world, guid, target](const entt::entity entity) {
            hbn::timeline::TimelinePlayer component;
            component.asset = guid;
            component.state = hbn::timeline::TimelinePlaybackState::Playing;
            component.bindings = {target};
            world.registry().emplace<hbn::timeline::TimelinePlayer>(entity, std::move(component));
        });
    world.commands().flush(world.registry());
    world.registry()
        .get_or_emplace<hbn::Children>(world.lookup(target))
        .value.push_back(world.lookup(child));

    REQUIRE(service.update(world, 0.5f, &error));
    CHECK(error.empty());
    bool started = false;
    bool timeSet = false;
    for (const hbn::timeline::TimelineControlEvent& event : service.controlEvents()) {
        CHECK(event.player == player);
        CHECK(event.target == target);
        started = started || event.action == hbn::timeline::TimelineControlEvent::Action::Start;
        timeSet =
            timeSet || (event.action == hbn::timeline::TimelineControlEvent::Action::SetTime &&
                        std::abs(event.time - 0.5) < 1e-5);
    }
    CHECK(started);
    CHECK(timeSet);

    REQUIRE(service.update(world, 0.6f, &error));
    CHECK(error.empty());
    bool stopped = false;
    for (const hbn::timeline::TimelineControlEvent& event : service.controlEvents()) {
        stopped = stopped || event.action == hbn::timeline::TimelineControlEvent::Action::Stop;
    }
    CHECK(stopped);
}

TEST_CASE("timeline control track searches child time control targets") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    hbn::World world;
    hbn::timeline::TimelineService service;
    const hbn::asset::AssetGuid guid = makeGuid();
    std::string error;
    REQUIRE(service.loadAsset(
        guid,
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(kHierarchyControlJson.data()),
                                   kHierarchyControlJson.size()),
        &error));
    CHECK(error.empty());

    const hbn::PersistentId root = world.commands().create({});
    const hbn::PersistentId child = world.commands().create(root);
    const hbn::PersistentId grandchild = world.commands().create(child);
    const hbn::PersistentId player =
        world.commands().create({}, [&world, guid, root](const entt::entity entity) {
            hbn::timeline::TimelinePlayer component;
            component.asset = guid;
            component.state = hbn::timeline::TimelinePlaybackState::Playing;
            component.bindings = {root};
            world.registry().emplace<hbn::timeline::TimelinePlayer>(entity, std::move(component));
        });
    world.commands().flush(world.registry());
    world.registry()
        .get_or_emplace<hbn::Children>(world.lookup(root))
        .value.push_back(world.lookup(child));
    world.registry()
        .get_or_emplace<hbn::Children>(world.lookup(child))
        .value.push_back(world.lookup(grandchild));

    REQUIRE(service.update(world, 0.5f, &error));
    CHECK(error.empty());
    bool rootTime = false;
    bool childTime = false;
    bool grandchildTime = false;
    for (const hbn::timeline::TimelineControlEvent& event : service.controlEvents()) {
        CHECK(event.player == player);
        if (event.action != hbn::timeline::TimelineControlEvent::Action::SetTime ||
            std::abs(event.time - 0.5) >= 1e-5) {
            continue;
        }
        rootTime = rootTime || event.target == root;
        childTime = childTime || event.target == child;
        grandchildTime = grandchildTime || event.target == grandchild;
    }
    CHECK(rootTime);
    CHECK(childTime);
    CHECK(grandchildTime);
}

TEST_CASE("timeline control track drives a nested director player") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    hbn::World world;
    hbn::timeline::TimelineService service;
    const hbn::asset::AssetGuid outerGuid = makeGuid(0x91);
    const hbn::asset::AssetGuid nestedGuid = makeGuid(0x92);
    std::string error;
    REQUIRE(service.loadAsset(outerGuid,
                              std::span<const std::byte>(reinterpret_cast<const std::byte*>(
                                                             kNestedDirectorControlJson.data()),
                                                         kNestedDirectorControlJson.size()),
                              &error));
    REQUIRE(service.loadAsset(
        nestedGuid,
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(kNestedTimelineJson.data()),
                                   kNestedTimelineJson.size()),
        &error));
    CHECK(error.empty());

    const hbn::PersistentId root = world.commands().create({});
    const hbn::PersistentId nested =
        world.commands().create(root, [&world, nestedGuid](const entt::entity entity) {
            hbn::timeline::TimelinePlayer component;
            component.asset = nestedGuid;
            component.state = hbn::timeline::TimelinePlaybackState::Stopped;
            world.registry().emplace<hbn::timeline::TimelinePlayer>(entity, std::move(component));
        });
    world.commands().create({}, [&world, outerGuid, root](const entt::entity entity) {
        hbn::timeline::TimelinePlayer component;
        component.asset = outerGuid;
        component.state = hbn::timeline::TimelinePlaybackState::Playing;
        component.bindings = {root};
        world.registry().emplace<hbn::timeline::TimelinePlayer>(entity, std::move(component));
    });
    world.commands().flush(world.registry());
    world.registry()
        .get_or_emplace<hbn::Children>(world.lookup(root))
        .value.push_back(world.lookup(nested));

    REQUIRE(service.update(world, 0.5f, &error));
    CHECK(error.empty());
    const auto* nestedComponent =
        world.registry().try_get<hbn::timeline::TimelinePlayer>(world.lookup(nested));
    REQUIRE(nestedComponent != nullptr);
    CHECK(nestedComponent->state == hbn::timeline::TimelinePlaybackState::Playing);
    CHECK(std::abs(nestedComponent->time - 0.5) < 1e-5);

    REQUIRE(service.update(world, 0.6f, &error));
    CHECK(error.empty());
    CHECK(nestedComponent->state == hbn::timeline::TimelinePlaybackState::Stopped);
    CHECK(std::abs(nestedComponent->time) < 1e-5);
}

TEST_CASE("timeline control track drives a registered particle target") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    hbn::World world;
    hbn::timeline::TimelineService service;
    const hbn::asset::AssetGuid guid = makeGuid();
    std::string error;
    REQUIRE(service.loadAsset(
        guid,
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(kParticleControlJson.data()),
                                   kParticleControlJson.size()),
        &error));
    CHECK(error.empty());

    const hbn::PersistentId root = world.commands().create({});
    const hbn::PersistentId particleEntity = world.commands().create(root);
    const hbn::PersistentId player =
        world.commands().create({}, [&world, guid, root](const entt::entity entity) {
            hbn::timeline::TimelinePlayer component;
            component.asset = guid;
            component.state = hbn::timeline::TimelinePlaybackState::Playing;
            component.bindings = {root};
            world.registry().emplace<hbn::timeline::TimelinePlayer>(entity, std::move(component));
        });
    world.commands().flush(world.registry());
    world.registry()
        .get_or_emplace<hbn::Children>(world.lookup(root))
        .value.push_back(world.lookup(particleEntity));

    auto particle = std::make_shared<MockParticleTarget>();
    REQUIRE(service.registerParticleTarget(particleEntity, particle, &error));
    CHECK(error.empty());

    REQUIRE(service.update(world, 0.5f, &error));
    CHECK(error.empty());
    CHECK(particle->randomSeed != 0);
    CHECK(particle->restartSeen);
    CHECK(particle->simulateCalls >= 3);
    CHECK(particle->timeValue == doctest::Approx(0.5).epsilon(1e-5));

    REQUIRE(service.update(world, 0.1f, &error));
    CHECK(error.empty());
    CHECK(particle->timeValue == doctest::Approx(0.6).epsilon(1e-5));

    const std::size_t simulateCalls = particle->simulateCalls;
    service.unregisterParticleTarget(particleEntity);
    REQUIRE(service.update(world, 0.1f, &error));
    CHECK(particle->simulateCalls == simulateCalls);
}

TEST_CASE("timeline control track activates a pooled prefab instance") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    hbn::World world;
    hbn::timeline::TimelineService service;
    const hbn::asset::AssetGuid guid = makeGuid();
    std::string error;
    REQUIRE(service.loadAsset(
        guid,
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(kPrefabControlJson.data()),
                                   kPrefabControlJson.size()),
        &error));
    CHECK(error.empty());

    const hbn::PersistentId prefab = world.commands().create({});
    const hbn::PersistentId player =
        world.commands().create({}, [&world, guid, prefab](const entt::entity entity) {
            hbn::timeline::TimelinePlayer component;
            component.asset = guid;
            component.state = hbn::timeline::TimelinePlaybackState::Playing;
            component.bindings = {prefab};
            world.registry().emplace<hbn::timeline::TimelinePlayer>(entity, std::move(component));
        });
    world.commands().flush(world.registry());
    REQUIRE(service.registerPrefabInstance("fx/test.prefab", prefab, &error));
    CHECK(error.empty());

    REQUIRE(service.update(world, 0.1f, &error));
    CHECK(error.empty());
    world.endFrame();
    CHECK(world.registry().valid(world.lookup(prefab)));
    CHECK(world.registry().try_get<hbn::Disabled>(world.lookup(prefab)) == nullptr);
    bool activated = false;
    for (const hbn::timeline::TimelineActivationEvent& event : service.activationEvents()) {
        if (event.target == prefab && event.active) {
            activated = true;
        }
    }
    CHECK(activated);

    REQUIRE(service.update(world, 1.0f, &error));
    CHECK(error.empty());
    world.endFrame();
    CHECK(world.registry().try_get<hbn::Disabled>(world.lookup(prefab)) != nullptr);
    bool deactivated = false;
    for (const hbn::timeline::TimelineActivationEvent& event : service.activationEvents()) {
        if (event.target == prefab && !event.active) {
            deactivated = true;
        }
    }
    CHECK(deactivated);
    CHECK(world.registry().valid(world.lookup(prefab)));
    CHECK(world.registry().valid(world.lookup(player)));
}

TEST_CASE("timeline control track instantiates a prefab from a runtime source") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    hbn::World world;
    hbn::timeline::TimelineService service;
    const hbn::asset::AssetGuid guid = makeGuid();
    std::string error;
    REQUIRE(service.loadAsset(
        guid,
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(kPrefabControlJson.data()),
                                   kPrefabControlJson.size()),
        &error));
    CHECK(error.empty());

    const hbn::PersistentId player =
        world.commands().create({}, [&world, guid](const entt::entity entity) {
            hbn::timeline::TimelinePlayer component;
            component.asset = guid;
            component.state = hbn::timeline::TimelinePlaybackState::Playing;
            world.registry().emplace<hbn::timeline::TimelinePlayer>(entity, std::move(component));
        });
    world.commands().flush(world.registry());

    auto source = std::make_shared<MockPrefabSource>();
    REQUIRE(service.registerPrefabSource("fx/test.prefab", source, &error));
    CHECK(error.empty());

    REQUIRE(service.update(world, 0.1f, &error));
    CHECK(error.empty());
    world.endFrame();
    CHECK(source->instantiateCalls == 1);
    CHECK(source->lastRoot.valid());
    CHECK(source->lastParent == hbn::PersistentId::invalid());
    const entt::entity instanceEntity = world.lookup(source->lastRoot);
    REQUIRE(world.registry().valid(instanceEntity));
    CHECK(world.registry().try_get<hbn::Disabled>(instanceEntity) == nullptr);

    REQUIRE(service.update(world, 1.0f, &error));
    CHECK(error.empty());
    world.endFrame();
    CHECK(world.registry().valid(instanceEntity));
    CHECK(world.registry().try_get<hbn::Disabled>(instanceEntity) != nullptr);

    service.reset();
    world.endFrame();
    CHECK(source->destroyCalls == 1);
    CHECK(source->lastDestroyed == source->lastRoot);
    CHECK_FALSE(world.registry().valid(instanceEntity));
    CHECK(world.registry().valid(world.lookup(player)));
}

TEST_CASE("cpu particle target simulates deterministically") {
    hbn::timeline::CpuParticleSettings settings;
    settings.emissionRate = 100.0f;
    settings.lifetime = 1.0f;
    settings.startSpeed = 0.0f;
    settings.gravity = {};
    settings.maxParticles = 1000;
    settings.duration = 2.0;
    settings.seed = 7;

    hbn::timeline::CpuParticleTarget first(settings);
    hbn::timeline::CpuParticleTarget second(settings);
    first.simulate(0.5, true, false);
    second.simulate(0.5, true, false);
    REQUIRE(first.particles().size() == 50);
    REQUIRE(second.particles().size() == first.particles().size());
    for (std::size_t index = 0; index < first.particles().size(); ++index) {
        CHECK(first.particles()[index].velocity.x ==
              doctest::Approx(second.particles()[index].velocity.x));
        CHECK(first.particles()[index].velocity.y ==
              doctest::Approx(second.particles()[index].velocity.y));
        CHECK(first.particles()[index].velocity.z ==
              doctest::Approx(second.particles()[index].velocity.z));
    }
    CHECK(first.time() == doctest::Approx(0.5));
    CHECK(first.active());

    first.simulate(2.0, false, false);
    CHECK_FALSE(first.active());
    CHECK(first.time() == doctest::Approx(2.0));
    CHECK(first.particles().size() <= static_cast<std::size_t>(settings.maxParticles));

    first.stop(true);
    CHECK(first.particles().empty());
    CHECK(first.time() == doctest::Approx(0.0));
}

TEST_CASE("timeline camera track drives a bound camera rig") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    hbn::World world;
    hbn::timeline::TimelineService service;
    const hbn::asset::AssetGuid guid = makeGuid();
    std::string error;
    REQUIRE(service.loadAsset(
        guid,
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(kCameraTrackJson.data()),
                                   kCameraTrackJson.size()),
        &error));
    CHECK(error.empty());

    const hbn::PersistentId target =
        world.commands().create({}, [&world](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = {9.0f, 9.0f, 9.0f};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::camera::CameraRig rig;
            rig.fieldOfView = 1.0f;
            rig.priority = 1;
            world.registry().emplace<hbn::camera::CameraRig>(entity, rig);
        });
    const hbn::PersistentId player =
        world.commands().create({}, [&world, guid, target](const entt::entity entity) {
            hbn::timeline::TimelinePlayer component;
            component.asset = guid;
            component.state = hbn::timeline::TimelinePlaybackState::Playing;
            component.bindings = {target};
            world.registry().emplace<hbn::timeline::TimelinePlayer>(entity, std::move(component));
        });
    world.commands().flush(world.registry());

    REQUIRE(service.update(world, 0.1f, &error));
    CHECK(error.empty());
    const entt::entity targetEntity = world.lookup(target);
    REQUIRE(world.registry().valid(targetEntity));
    const hbn::LocalTransform* transform =
        world.registry().try_get<hbn::LocalTransform>(targetEntity);
    const hbn::camera::CameraRig* rig =
        world.registry().try_get<hbn::camera::CameraRig>(targetEntity);
    REQUIRE(transform != nullptr);
    REQUIRE(rig != nullptr);
    CHECK(transform->position.x == doctest::Approx(1.0f));
    CHECK(transform->position.y == doctest::Approx(2.0f));
    CHECK(transform->position.z == doctest::Approx(3.0f));
    CHECK(transform->rotation.y == doctest::Approx(0.70710678f));
    CHECK(rig->enabled);
    CHECK(rig->fieldOfView == doctest::Approx(0.5f));
    CHECK(rig->priority == 7);
    REQUIRE(service.cameraEvents().size() == 1);
    CHECK(service.cameraEvents().front().active);
    CHECK(service.cameraEvents().front().target == target);
    CHECK(service.cameraEvents().front().player == player);

    REQUIRE(service.update(world, 1.0f, &error));
    CHECK(error.empty());
    transform = world.registry().try_get<hbn::LocalTransform>(targetEntity);
    rig = world.registry().try_get<hbn::camera::CameraRig>(targetEntity);
    REQUIRE(transform != nullptr);
    REQUIRE(rig != nullptr);
    CHECK(transform->position.x == doctest::Approx(9.0f));
    CHECK(transform->position.y == doctest::Approx(9.0f));
    CHECK(transform->position.z == doctest::Approx(9.0f));
    CHECK(rig->fieldOfView == doctest::Approx(1.0f));
    CHECK(rig->priority == 1);
    CHECK(service.cameraEvents().empty());
}

TEST_CASE("timeline video track drives a bound VideoPlayer") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    hbn::World world;
    hbn::timeline::TimelineService service;
    const hbn::asset::AssetGuid guid = makeGuid(0x92);
    std::string error;
    REQUIRE(service.loadAsset(
        guid,
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(kVideoTrackJson.data()),
                                   kVideoTrackJson.size()),
        &error));
    CHECK(error.empty());

    const hbn::PersistentId target =
        world.commands().create({}, [&world](const entt::entity entity) {
            hbn::VideoPlayer video;
            video.assetPath = "old.webm";
            video.paused = true;
            world.registry().emplace<hbn::VideoPlayer>(entity, std::move(video));
        });
    const hbn::PersistentId player =
        world.commands().create({}, [&world, guid, target](const entt::entity entity) {
            hbn::timeline::TimelinePlayer component;
            component.asset = guid;
            component.state = hbn::timeline::TimelinePlaybackState::Playing;
            component.bindings = {target};
            world.registry().emplace<hbn::timeline::TimelinePlayer>(entity, std::move(component));
        });
    world.commands().flush(world.registry());

    REQUIRE(service.update(world, 0.25f, &error));
    CHECK(error.empty());
    REQUIRE_FALSE(service.videoEvents().empty());
    const hbn::timeline::TimelineVideoEvent& first = service.videoEvents().front();
    CHECK(first.action == hbn::timeline::TimelineVideoEvent::Action::Start);
    CHECK(first.player == player);
    CHECK(first.target == target);
    CHECK(first.clip == "video/intro.webm");
    CHECK(first.loop);
    CHECK(first.time == doctest::Approx(0.25));
    CHECK(first.duration == doctest::Approx(1.0));
    CHECK(service.stats().videoEvents == service.videoEvents().size());

    const entt::entity targetEntity = world.lookup(target);
    REQUIRE(world.registry().valid(targetEntity));
    hbn::VideoPlayer* video = world.registry().try_get<hbn::VideoPlayer>(targetEntity);
    REQUIRE(video != nullptr);
    CHECK(video->assetPath == "video/intro.webm");
    CHECK_FALSE(video->paused);
    CHECK(video->loop);
    CHECK(video->playbackSpeed == doctest::Approx(1.5f));
    CHECK(video->volume == doctest::Approx(0.5f));
    CHECK(video->seekRequested);
    CHECK(video->seekTime == doctest::Approx(0.25));

    REQUIRE(service.update(world, 0.25f, &error));
    CHECK(error.empty());
    CHECK(std::any_of(service.videoEvents().begin(), service.videoEvents().end(),
                      [](const hbn::timeline::TimelineVideoEvent& event) {
                          return event.action == hbn::timeline::TimelineVideoEvent::Action::SetTime;
                      }));
    CHECK(video->assetPath == "video/intro.webm");

    REQUIRE(service.pause(world, player));
    REQUIRE(service.update(world, 0.1f, &error));
    CHECK(video->paused);
    CHECK(std::any_of(service.videoEvents().begin(), service.videoEvents().end(),
                      [](const hbn::timeline::TimelineVideoEvent& event) {
                          return event.action == hbn::timeline::TimelineVideoEvent::Action::Pause;
                      }));

    REQUIRE(service.stop(world, player));
    REQUIRE(service.update(world, 0.1f, &error));
    CHECK(video->paused);
    CHECK(std::any_of(service.videoEvents().begin(), service.videoEvents().end(),
                      [](const hbn::timeline::TimelineVideoEvent& event) {
                          return event.action == hbn::timeline::TimelineVideoEvent::Action::Stop;
                      }));
}

TEST_CASE("timeline animation track applies the decoded clip pose") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    anim::BoneLocalClip clip;
    clip.length = 1.0f;
    clip.looping = false;
    const auto addChannel = [&clip](const std::int32_t bone, const float from, const float to) {
        anim::BoneChannel channel;
        channel.boneIndex = bone;
        channel.hasPosition = 1;
        channel.position[0].keys = {
            anim::Keyframe{0.0f, from, 0.0f, 0.0f},
            anim::Keyframe{1.0f, to, 0.0f, 0.0f},
        };
        clip.channels.push_back(std::move(channel));
    };
    addChannel(0, 0.0f, 2.0f);
    addChannel(1, 1.0f, 3.0f);
    const std::vector<std::uint8_t> encoded = anim::encodeClip(clip);
    REQUIRE_FALSE(encoded.empty());

    hbn::World world;
    hbn::timeline::TimelineService service;
    const hbn::asset::AssetGuid guid = makeGuid();
    std::string error;
    REQUIRE(service.loadAsset(
        guid,
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(kAnimationJson.data()),
                                   kAnimationJson.size()),
        &error));
    CHECK(error.empty());
    REQUIRE(service.loadAnimationClip(
        "clips/test.ab",
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(encoded.data()),
                                   encoded.size()),
        &error));
    CHECK(error.empty());

    const hbn::PersistentId root = world.commands().create({}, [&world](const entt::entity entity) {
        hbn::LocalTransform transform;
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
    });
    const hbn::PersistentId child =
        world.commands().create(root, [&world](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{1.0f, 0.0f, 0.0f};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    const hbn::PersistentId skin =
        world.commands().create({}, [&world, root, child](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {root, child};
            binding.inverseBindMatrices.assign(2, hbn::Mat4::identity());
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
        });
    world.commands().create({}, [&world, guid, skin](const entt::entity entity) {
        hbn::timeline::TimelinePlayer component;
        component.asset = guid;
        component.state = hbn::timeline::TimelinePlaybackState::Playing;
        component.bindings = {skin};
        world.registry().emplace<hbn::timeline::TimelinePlayer>(entity, std::move(component));
    });
    world.commands().flush(world.registry());

    CHECK(service.update(world, 0.5f, &error));
    CHECK(error.empty());
    const hbn::LocalTransform& rootTransform =
        world.registry().get<hbn::LocalTransform>(world.lookup(root));
    const hbn::LocalTransform& childTransform =
        world.registry().get<hbn::LocalTransform>(world.lookup(child));
    CHECK(rootTransform.position.x == doctest::Approx(1.0f).epsilon(1e-4));
    CHECK(childTransform.position.x == doctest::Approx(2.0f).epsilon(1e-4));
}

#if defined(HBN_TIMELINE_TEST_HAS_LANG_PACK) && defined(HBN_TIMELINE_TEST_HAS_PARCEL)
TEST_CASE("timeline reloads localized assets and restores player time") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_timeline_language_pack";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root);

    constexpr std::string_view kAddress = "timeline/intro";
    const PackedTimeline base =
        packTimeline(root / "base", "hbn_timeline_l10n_base", 42, kAddress, kTimelineLanguageJson);
    writeTimelineFile(root / "en_timeline.json", kLocalizedTimelineJson);
    writeTimelineFile(root / "fr_timeline.json", kTimelineLanguageMismatchJson);
    writeTimelineFile(root / "ja_note.txt", "translated note");
    writeTimelineFile(
        root / "resources.json",
        std::string(R"({"schema":1,"resources":[{"address":")") + std::string(kAddress) +
            R"(","type":"timeline","sources":{"en":"en_timeline.json","fr":"fr_timeline.json"}},)" +
            R"({"address":"text/note","type":"text","sources":{"ja":"ja_note.txt"}}]})");

    const auto buildLanguage = [&root, &base](const std::string_view locale,
                                              hbn::lang_pack::BuildReport& report,
                                              std::string& error) {
        hbn::lang_pack::BuildOptions options;
        options.basePackage = base.root;
        options.resourcesFile = root / "resources.json";
        options.outputRoot = root / "languages";
        options.locale = std::string(locale);
        options.name = std::string(locale);
        options.jobs = 1;
        return hbn::lang_pack::buildLanguagePack(options, report, &error);
    };
    hbn::lang_pack::BuildReport enReport;
    std::string error;
    REQUIRE_MESSAGE(buildLanguage("en", enReport, error), error);
    hbn::lang_pack::BuildReport frReport;
    REQUIRE_MESSAGE(buildLanguage("fr", frReport, error), error);
    hbn::lang_pack::BuildReport jaReport;
    REQUIRE_MESSAGE(buildLanguage("ja", jaReport, error), error);

    hbn::asset::AssetConfig config;
    config.packageName = "hbn_timeline_l10n_base";
    config.root = base.root.string();
    config.workerThreads = 1;
    hbn::asset::AssetService assets;
    REQUIRE(assets.initialize(config, &error));

    hbn::World world;
    hbn::timeline::TimelineService service;
    REQUIRE(service.loadAsset(assets, base.guid, &error));
    CHECK(error.empty());
    CHECK(service.localizationReport().valid());

    const hbn::PersistentId audioTarget = world.commands().create({});
    const hbn::PersistentId player =
        world.commands().create({}, [&world, &base, audioTarget](const entt::entity entity) {
            hbn::timeline::TimelinePlayer component;
            component.asset = base.guid;
            component.state = hbn::timeline::TimelinePlaybackState::Playing;
            component.bindings = {audioTarget};
            world.registry().emplace<hbn::timeline::TimelinePlayer>(entity, std::move(component));
        });
    world.commands().flush(world.registry());

    REQUIRE(service.update(world, 0.75f, &error));
    CHECK(error.empty());
    hbn::timeline::TimelinePlayer& timelinePlayer =
        world.registry().get<hbn::timeline::TimelinePlayer>(world.lookup(player));
    CHECK(timelinePlayer.time == doctest::Approx(0.75).epsilon(1e-6));
    REQUIRE(service.pause(world, player));

    const hbn::asset::LanguagePackMount enMount{enReport.packageName, enReport.assetsRoot.string(),
                                                "en"};
    REQUIRE(assets.mountLanguagePack(enMount, &error));
    REQUIRE(assets.setActiveLanguagePack("en"));
    REQUIRE(service.handleLocaleChanged(world, assets, {}, &error));
    CHECK(error.empty());
    CHECK(service.localizationReport().valid());
    CHECK(service.localizationReport().audioDurationChanges == 1);
    CHECK(timelinePlayer.time == doctest::Approx(0.75).epsilon(1e-6));
    CHECK(timelinePlayer.state == hbn::timeline::TimelinePlaybackState::Paused);

    REQUIRE(service.play(world, player));
    REQUIRE(service.update(world, 0.85f, &error));
    CHECK(timelinePlayer.time == doctest::Approx(1.6).epsilon(1e-5));
    CHECK(std::any_of(service.signals().begin(), service.signals().end(),
                      [](const hbn::timeline::TimelineSignalEvent& signal) {
                          return signal.time == doctest::Approx(1.6).epsilon(1e-5);
                      }));
    CHECK(std::any_of(service.audioEvents().begin(), service.audioEvents().end(),
                      [](const hbn::timeline::TimelineAudioEvent& event) {
                          return event.action ==
                                     hbn::timeline::TimelineAudioEvent::Action::Schedule &&
                                 event.clip == "audio/voice.ogg" &&
                                 event.duration == doctest::Approx(2.5).epsilon(1e-5);
                      }));

    const hbn::asset::LanguagePackMount frMount{frReport.packageName, frReport.assetsRoot.string(),
                                                "fr"};
    REQUIRE(assets.mountLanguagePack(frMount, &error));
    REQUIRE(assets.setActiveLanguagePack("fr"));
    hbn::timeline::TimelineLocalizationOptions strict;
    strict.strict = true;
    error.clear();
    CHECK_FALSE(service.reloadLocalizedAssets(world, assets, strict, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(service.localizationReport().valid());
    CHECK(timelinePlayer.time == doctest::Approx(1.6).epsilon(1e-5));

    REQUIRE(service.reloadLocalizedAssets(world, assets, {}, &error));
    CHECK(service.localizationReport().valid());
    CHECK(service.localizationReport().errors.empty());
    CHECK_FALSE(service.localizationReport().warnings.empty());
    CHECK(timelinePlayer.time == doctest::Approx(1.6).epsilon(1e-5));

    const hbn::asset::LanguagePackMount jaMount{jaReport.packageName, jaReport.assetsRoot.string(),
                                                "ja"};
    REQUIRE(assets.mountLanguagePack(jaMount, &error));
    REQUIRE(assets.setActiveLanguagePack("ja"));
    REQUIRE(service.reloadLocalizedAssets(world, assets, {}, &error));
    CHECK(timelinePlayer.time == doctest::Approx(1.6).epsilon(1e-5));
    REQUIRE(service.update(world, 0.3f, &error));
    CHECK(timelinePlayer.time == doctest::Approx(1.9).epsilon(1e-5));
    CHECK(std::any_of(service.signals().begin(), service.signals().end(),
                      [](const hbn::timeline::TimelineSignalEvent& signal) {
                          return signal.time == doctest::Approx(1.9).epsilon(1e-5);
                      }));

    REQUIRE(assets.setActiveLanguagePack(""));
    REQUIRE(service.reloadLocalizedAssets(world, assets, {}, &error));
    CHECK(timelinePlayer.time == doctest::Approx(1.9).epsilon(1e-5));

    service.reset();
    assets.shutdown();
    CHECK(assets.leaks());
    std::filesystem::remove_all(root, fsError);
}
#endif
