#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include <anim/clip/Clip.h>
#include <anim/clip/ClipIO.h>

#include <hbn/asset/asset.hpp>
#include <hbn/camera/camera.hpp>
#include <hbn/scene/animatable_properties.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/timeline_config.hpp>
#include <hbn/scene/video_components.hpp>
#include <hbn/timeline/cpu_particles.hpp>
#include <hbn/timeline/timeline.hpp>
#include <hbn/timeline/timeline_preview.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/skin.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_TIMELINE_TEST_HAS_LANG_PACK)
#include "lang_pack.hpp"
#endif

#if defined(HBN_TIMELINE_TEST_HAS_PARCEL)
#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/raw_file_asset.hpp>
#include <parcel/assets/scene_asset.hpp>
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
                            const std::string_view json,
                            const std::string_view prefabAddress = {}) {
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

    parcel::core::AssetGuid prefabParcelGuid;
    if (!prefabAddress.empty()) {
        parcel::assets::SceneAsset prefabAsset;
        prefabAsset.name = "timeline-control-prefab";
        parcel::scene::SceneEntityRecord rootRecord;
        rootRecord.id = parcel::scene::SceneEntityId{1};
        rootRecord.name = "ControlPrefabRoot";
        prefabAsset.scene.entities.push_back(rootRecord);
        const hbn::asset::AssetGuid prefabGuid = makeGuid(static_cast<std::uint8_t>(guidSeed + 2U));
        prefabParcelGuid.bytes = prefabGuid.bytes;
        const auto encodedPrefab = parcel::assets::EncodeAssetBytes(prefabAsset, registry);
        REQUIRE(encodedPrefab);
        std::ofstream file(cooked / (prefabParcelGuid.ToHex() + ".prca"), std::ios::binary);
        REQUIRE(file);
        const std::vector<std::byte>& bytes = encodedPrefab.Value();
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

    if (!prefabAddress.empty()) {
        parcel::pack::CollectorConfig prefabCollector;
        prefabCollector.name = "prefab";
        prefabCollector.type = parcel::pack::CollectorType::Main;
        prefabCollector.files = {prefabParcelGuid.ToHex() + ".prca"};
        prefabCollector.address_rule = parcel::pack::AddressRule::Address;
        prefabCollector.address = std::string(prefabAddress);
        prefabCollector.bundle = "prefab";
        prefabCollector.share = false;
        pack.collectors.push_back(std::move(prefabCollector));
    }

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

#if defined(HBN_TIMELINE_TEST_HAS_PARCEL)
TEST_CASE("timeline control prefab source auto-loads from an asset package") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_timeline_control_source";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root);
    const PackedTimeline base =
        packTimeline(root / "base", "hbn_timeline_control_source", 78, "timeline/control",
                     kPrefabControlJson, "fx/test.prefab");

    hbn::asset::AssetConfig config;
    config.packageName = "hbn_timeline_control_source";
    config.root = base.root.string();
    config.workerThreads = 1;
    hbn::asset::AssetService assets;
    std::string error;
    REQUIRE(assets.initialize(config, &error));

    hbn::World world;
    const hbn::PersistentId player =
        world.commands().create({}, [&world, &base](const entt::entity entity) {
            hbn::timeline::TimelinePlayer component;
            component.asset = base.guid;
            component.state = hbn::timeline::TimelinePlaybackState::Playing;
            world.registry().emplace<hbn::timeline::TimelinePlayer>(entity, std::move(component));
        });
    world.commands().flush(world.registry());

    hbn::timeline::TimelineService service;
    service.setAssetService(&assets);
    REQUIRE(service.loadAsset(assets, base.guid, &error));
    CHECK(error.empty());

    REQUIRE(service.update(world, 0.1f, &error));
    CHECK(error.empty());
    world.endFrame();
    const auto names = world.registry().view<hbn::Name>();
    REQUIRE(names.size() == 1);
    const entt::entity instanceEntity = *names.begin();
    CHECK(world.registry().try_get<hbn::Disabled>(instanceEntity) == nullptr);

    REQUIRE(service.update(world, 1.0f, &error));
    CHECK(error.empty());
    world.endFrame();
    CHECK(world.registry().try_get<hbn::Disabled>(instanceEntity) != nullptr);

    service.reset();
    world.endFrame();
    CHECK(world.registry().view<hbn::Name>().size() == 0);
    CHECK(world.registry().valid(world.lookup(player)));
}
#endif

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

TEST_CASE("timeline animation track applies an avatar mask") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }
    constexpr std::string_view kMaskedJson = R"json(
{
  "version": 1,
  "name": "TimelineMaskTest",
  "duration": 1.0,
  "bindings": [
    { "index": 0, "name": "AnimatedSkin", "kind": "animation" }
  ],
  "tracks": [
    { "index": 0, "kind": "animation", "name": "Move", "binding": 0, "clips": [0],
      "params": { "applyAvatarMask": true, "avatarMask": "masks/root-off.hbnmask" } }
  ],
  "clips": [
    { "index": 0, "track": 0, "start": 0.0, "duration": 1.0,
      "asset": { "type": "animationClip", "clip": "clips/test.ab" } }
  ],
  "markers": []
}
)json";
    constexpr std::string_view kMaskJson =
        R"json({"version":1,"name":"RootOff","boneWeights":[0.0,1.0]})json";

    anim::BoneLocalClip clip;
    clip.length = 1.0F;
    const auto addChannel = [&clip](const std::int32_t bone, const float from, const float to) {
        anim::BoneChannel channel;
        channel.boneIndex = bone;
        channel.hasPosition = 1;
        channel.position[0].keys = {
            anim::Keyframe{0.0F, from, 0.0F, 0.0F},
            anim::Keyframe{1.0F, to, 0.0F, 0.0F},
        };
        clip.channels.push_back(std::move(channel));
    };
    addChannel(0, 0.0F, 2.0F);
    addChannel(1, 1.0F, 3.0F);
    const std::vector<std::uint8_t> encoded = anim::encodeClip(clip);
    REQUIRE_FALSE(encoded.empty());

    hbn::World world;
    const hbn::PersistentId root = world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
    });
    const hbn::PersistentId child =
        world.commands().create(root, [&world](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = hbn::LocalTransform{}.position;
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    const hbn::PersistentId skin =
        world.commands().create({}, [&world, root, child](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {root, child};
            binding.inverseBindMatrices.assign(2, hbn::Mat4::identity());
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
        });
    const hbn::asset::AssetGuid guid = makeGuid(0x71);
    world.commands().create({}, [&world, guid, skin](const entt::entity entity) {
        hbn::timeline::TimelinePlayer component;
        component.asset = guid;
        component.state = hbn::timeline::TimelinePlaybackState::Playing;
        component.bindings = {skin};
        world.registry().emplace<hbn::timeline::TimelinePlayer>(entity, std::move(component));
    });
    world.commands().flush(world.registry());

    hbn::timeline::TimelineService service;
    std::string error;
    REQUIRE(service.loadAsset(
        guid,
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(kMaskedJson.data()),
                                   kMaskedJson.size()),
        &error));
    REQUIRE(service.loadAnimationClip(
        "clips/test.ab",
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(encoded.data()),
                                   encoded.size()),
        &error));
    REQUIRE(service.loadAvatarMask(
        "masks/root-off.hbnmask",
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(kMaskJson.data()),
                                   kMaskJson.size()),
        &error));
    REQUIRE(service.update(world, 0.5F, &error));
    const hbn::LocalTransform& rootTransform =
        world.registry().get<hbn::LocalTransform>(world.lookup(root));
    const hbn::LocalTransform& childTransform =
        world.registry().get<hbn::LocalTransform>(world.lookup(child));
    CHECK(rootTransform.position.x == doctest::Approx(0.0F).epsilon(1e-4));
    CHECK(childTransform.position.x == doctest::Approx(2.0F).epsilon(1e-4));
}

#if defined(HBN_TIMELINE_TEST_HAS_PARCEL)
TEST_CASE("timeline config auto-loads and syncs a player component") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_timeline_player_config";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root);
    const PackedTimeline base = packTimeline(root / "base", "hbn_timeline_config_base", 77,
                                             "timeline/config", kTimelineJson);

    hbn::asset::AssetConfig config;
    config.packageName = "hbn_timeline_config_base";
    config.root = base.root.string();
    config.workerThreads = 1;
    hbn::asset::AssetService assets;
    std::string error;
    REQUIRE(assets.initialize(config, &error));

    hbn::World world;
    const hbn::PersistentId activation = world.commands().create({});
    const hbn::PersistentId audio = world.commands().create({});
    const hbn::PersistentId player =
        world.commands().create({}, [&world, &base, activation, audio](const entt::entity entity) {
            hbn::TimelinePlayerConfig component;
            component.asset = base.guid;
            component.loop = true;
            component.speed = 0.5F;
            component.startTime = 0.25;
            component.bindings = {activation, audio};
            world.registry().emplace<hbn::TimelinePlayerConfig>(entity, std::move(component));
        });
    world.commands().flush(world.registry());

    hbn::timeline::TimelineService service;
    service.setAssetService(&assets);
    REQUIRE(service.update(world, 0.0F, &error));
    CHECK(error.empty());
    world.commands().flush(world.registry());

    const entt::entity playerEntity = world.lookup(player);
    REQUIRE(world.registry().valid(playerEntity));
    const auto* created = world.registry().try_get<hbn::timeline::TimelinePlayer>(playerEntity);
    REQUIRE(created != nullptr);
    CHECK(created->asset == base.guid);
    CHECK(created->loop);
    CHECK(created->speed == doctest::Approx(0.5F));
    CHECK(created->time == doctest::Approx(0.25));

    REQUIRE(service.update(world, 0.0F, &error));
    CHECK(service.stats().players == 1);

    hbn::TimelinePlayerConfig* editable =
        world.registry().try_get<hbn::TimelinePlayerConfig>(playerEntity);
    REQUIRE(editable != nullptr);
    editable->loop = false;
    editable->speed = 2.0F;
    editable->bindings = {activation};
    REQUIRE(service.update(world, 0.0F, &error));
    const auto& synced = world.registry().get<hbn::timeline::TimelinePlayer>(playerEntity);
    CHECK_FALSE(synced.loop);
    CHECK(synced.speed == doctest::Approx(2.0F));
    REQUIRE(synced.bindings.size() == 1);
    CHECK(synced.bindings[0] == activation);

    service.setAssetService(nullptr);
    service.unloadAsset(base.guid);
    REQUIRE(service.update(world, 0.0F, &error));
    CHECK(error.empty());
}
#endif

TEST_CASE("timeline auto-loads clips masks and nested timelines from the source root") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }
    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_timeline_source_root";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root / "clips");
    std::filesystem::create_directories(root / "masks");

    anim::BoneLocalClip clip;
    clip.length = 1.0F;
    anim::BoneChannel channel;
    channel.boneIndex = 0;
    channel.hasPosition = 1;
    channel.position[0].keys = {
        anim::Keyframe{0.0F, 0.0F, 0.0F, 0.0F},
        anim::Keyframe{1.0F, 1.0F, 0.0F, 0.0F},
    };
    clip.channels.push_back(std::move(channel));
    const std::vector<std::uint8_t> clipBytes = anim::encodeClip(clip);
    REQUIRE_FALSE(clipBytes.empty());
    {
        std::ofstream file(root / "clips" / "idle.ab", std::ios::binary);
        REQUIRE(file);
        file.write(reinterpret_cast<const char*>(clipBytes.data()),
                   static_cast<std::streamsize>(clipBytes.size()));
        REQUIRE(file);
    }
    writeTimelineFile(root / "masks" / "upper.hbnmask",
                      R"({"version":1,"name":"Upper","boneWeights":[1.0,1.0,0.0]})");
    writeTimelineFile(
        root / "nested.timeline.json",
        R"({"version":1,"name":"Nested","duration":1.0,"bindings":[],"tracks":[],"clips":[],"markers":[]})");
    constexpr std::string_view kAutoJson = R"json(
{
  "version": 1,
  "name": "AutoLoad",
  "duration": 1.0,
  "bindings": [],
  "tracks": [
    {
      "index": 0,
      "kind": "animation",
      "name": "Animation",
      "binding": -1,
      "clips": [0],
      "curves": "clips/idle.ab",
      "params": { "avatarMask": "masks/upper.hbnmask" }
    },
    {
      "index": 1,
      "kind": "playable",
      "typeId": "HBN.Test.Runtime",
      "name": "Nested",
      "binding": -1,
      "clips": [],
      "params": { "nestedTimeline": "nested.timeline.json" }
    }
  ],
  "clips": [
    {
      "index": 0,
      "track": 0,
      "start": 0.0,
      "duration": 1.0,
      "asset": { "type": "animationClip", "clip": "clips/idle.ab" }
    }
  ],
  "markers": []
}
)json";

    hbn::timeline::TimelineService service;
    service.setSourceRoot(root.string());
    hbn::asset::AssetGuid guid;
    guid.bytes[0] = 0x55;
    std::string error;
    REQUIRE(service.loadAsset(
        guid,
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(kAutoJson.data()),
                                   kAutoJson.size()),
        &error));
    CHECK(service.hasAnimationClip("clips/idle.ab"));
    CHECK(service.hasAvatarMask("masks/upper.hbnmask"));
    CHECK(service.hasNestedTimeline("nested.timeline.json"));

    constexpr std::string_view kMissingJson = R"json(
{
  "version": 1,
  "name": "Missing",
  "duration": 1.0,
  "bindings": [],
  "tracks": [
    { "index": 0, "kind": "animation", "name": "Animation", "binding": -1, "clips": [0] }
  ],
  "clips": [
    { "index": 0, "track": 0, "start": 0.0, "duration": 1.0,
      "asset": { "type": "animationClip", "clip": "clips/missing.ab" } }
  ],
  "markers": []
}
)json";
    hbn::asset::AssetGuid missingGuid;
    missingGuid.bytes[0] = 0x56;
    REQUIRE(service.loadAsset(
        missingGuid,
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(kMissingJson.data()),
                                   kMissingJson.size()),
        &error));
    CHECK_FALSE(service.hasAnimationClip("clips/missing.ab"));
    CHECK(service.stats().warnings > 0);
}

TEST_CASE("animatable property registry writes builtins and script values") {
    hbn::AnimatablePropertyRegistry registry;
    registry.registerBuiltins();
    CHECK(registry.builtinsRegistered());
    hbn::World world;
    const hbn::PersistentId entity =
        world.commands().create({}, [&world](const entt::entity value) {
            world.registry().emplace<hbn::LocalTransform>(value, hbn::LocalTransform{});
            hbn::MorphWeights morph;
            morph.weights = {0.25F, 0.5F};
            world.registry().emplace<hbn::MorphWeights>(value, std::move(morph));
            hbn::Script script;
            hbn::ScriptProperty property;
            property.name = "Speed";
            property.type = hbn::ScriptPropertyType::Float;
            property.floatValue = 1.5F;
            script.properties.push_back(property);
            world.registry().emplace<hbn::Script>(value, std::move(script));
        });
    world.commands().flush(world.registry());

    const auto positionHash =
        hbn::AnimatablePropertyRegistry::hashFor("LocalTransform", "position.x");
    CHECK(registry.setFloat(world, entity, positionHash, 4.0F));
    const hbn::LocalTransform* transform =
        world.registry().try_get<hbn::LocalTransform>(world.lookup(entity));
    REQUIRE(transform != nullptr);
    CHECK(transform->position.x == doctest::Approx(4.0F));

    const auto morphHash = hbn::AnimatablePropertyRegistry::hashFor("MorphWeights", "weights[1]");
    CHECK(registry.setFloat(world, entity, morphHash, 0.75F));
    const hbn::MorphWeights* morph =
        world.registry().try_get<hbn::MorphWeights>(world.lookup(entity));
    REQUIRE(morph != nullptr);
    CHECK(morph->weights[1] == doctest::Approx(0.75F));

    const auto scriptHash = hbn::AnimatablePropertyRegistry::hashFor("Script", "Speed");
    CHECK(registry.setFloat(world, entity, scriptHash, 3.0F));
    float readBack = 0.0F;
    CHECK(registry.getFloat(world, entity, scriptHash, readBack));
    CHECK(readBack == doctest::Approx(3.0F));

    const auto properties = registry.list(world, entity);
    CHECK(std::any_of(properties.begin(), properties.end(),
                      [positionHash](const hbn::AnimatableProperty& property) {
                          return property.hash == positionHash &&
                                 property.path == "LocalTransform" &&
                                 property.attribute == "position.x";
                      }));
    CHECK(std::any_of(properties.begin(), properties.end(),
                      [scriptHash](const hbn::AnimatableProperty& property) {
                          return property.hash == scriptHash;
                      }));
    CHECK_FALSE(registry.setFloat(world, entity, 0x12345678U, 1.0F));
}

TEST_CASE("timeline track curves drive a registered property target") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }
    constexpr std::string_view kCurveJson = R"json(
{
  "version": 1,
  "name": "Curves",
  "duration": 1.0,
  "bindings": [
    { "index": 0, "name": "Target", "kind": "activation" }
  ],
  "tracks": [
    { "index": 0, "kind": "activation", "name": "Curves", "binding": 0, "clips": [],
      "curves": "clips/curves.ab" }
  ],
  "clips": [],
  "markers": []
}
)json";

    anim::BoneLocalClip curveClip;
    curveClip.length = 1.0F;
    anim::PropertyChannel channel;
    channel.path = anim::hashString("LocalTransform");
    channel.attribute = anim::hashString("position.x");
    channel.curve.keys = {
        anim::Keyframe{0.0F, 0.0F, 0.0F, 0.0F},
        anim::Keyframe{1.0F, 10.0F, 0.0F, 0.0F},
    };
    curveClip.properties.push_back(std::move(channel));
    const std::vector<std::uint8_t> curveBytes = anim::encodeClip(curveClip);
    REQUIRE_FALSE(curveBytes.empty());

    hbn::World world;
    const hbn::PersistentId target =
        world.commands().create({}, [&world](const entt::entity value) {
            world.registry().emplace<hbn::LocalTransform>(value, hbn::LocalTransform{});
        });
    const hbn::asset::AssetGuid guid = makeGuid();
    const hbn::PersistentId player =
        world.commands().create({}, [&world, target, guid](const entt::entity value) {
            hbn::timeline::TimelinePlayer component;
            component.asset = guid;
            component.state = hbn::timeline::TimelinePlaybackState::Paused;
            component.bindings = {target};
            world.registry().emplace<hbn::timeline::TimelinePlayer>(value, std::move(component));
        });
    world.commands().flush(world.registry());

    hbn::AnimatablePropertyRegistry registry;
    registry.registerBuiltins();
    hbn::timeline::TimelineService service;
    service.setPropertyRegistry(&registry);
    std::string error;
    REQUIRE_MESSAGE(service.loadAsset(guid,
                                      std::span<const std::byte>(
                                          reinterpret_cast<const std::byte*>(kCurveJson.data()),
                                          kCurveJson.size()),
                                      &error),
                    error);
    REQUIRE(service.loadAnimationClip(
        "clips/curves.ab",
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(curveBytes.data()),
                                   curveBytes.size()),
        &error));
    REQUIRE(service.setTime(world, player, 0.5));
    REQUIRE(service.update(world, 0.0F, &error));
    const hbn::LocalTransform* transform =
        world.registry().try_get<hbn::LocalTransform>(world.lookup(target));
    REQUIRE(transform != nullptr);
    CHECK(transform->position.x == doctest::Approx(5.0F));
}

TEST_CASE("timeline track curves auto-load from a .curves.json sidecar") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }
    constexpr std::string_view kSidecarTimeline = R"json(
{
  "version": 1,
  "name": "CurvesSidecar",
  "duration": 1.0,
  "bindings": [
    { "index": 0, "name": "Target", "kind": "activation" }
  ],
  "tracks": [
    { "index": 0, "kind": "activation", "name": "Curves", "binding": 0, "clips": [],
      "curves": "clips/curves.curves.json" }
  ],
  "clips": [],
  "markers": []
}
)json";
    constexpr std::string_view kSidecar = R"json(
{
  "version": 1,
  "duration": 1.0,
  "curves": [
    {
      "path": "LocalTransform",
      "attribute": "position.x",
      "keys": [[0.0, 0.0], [1.0, 10.0]]
    }
  ]
}
)json";

    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_timeline_curve_sidecar";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root);
    writeTimelineFile(root / "clips" / "curves.curves.json", kSidecar);

    hbn::World world;
    const hbn::PersistentId target =
        world.commands().create({}, [&world](const entt::entity value) {
            world.registry().emplace<hbn::LocalTransform>(value, hbn::LocalTransform{});
        });
    const hbn::asset::AssetGuid guid = makeGuid();
    const hbn::PersistentId player =
        world.commands().create({}, [&world, target, guid](const entt::entity value) {
            hbn::timeline::TimelinePlayer component;
            component.asset = guid;
            component.state = hbn::timeline::TimelinePlaybackState::Paused;
            component.bindings = {target};
            world.registry().emplace<hbn::timeline::TimelinePlayer>(value, std::move(component));
        });
    world.commands().flush(world.registry());

    hbn::AnimatablePropertyRegistry registry;
    registry.registerBuiltins();
    hbn::timeline::TimelineService service;
    service.setPropertyRegistry(&registry);
    service.setSourceRoot(root.string());
    std::string error;
    REQUIRE_MESSAGE(service.loadAsset(guid,
                                      std::span<const std::byte>(reinterpret_cast<const std::byte*>(
                                                                     kSidecarTimeline.data()),
                                                                 kSidecarTimeline.size()),
                                      &error),
                    error);
    REQUIRE(service.setTime(world, player, 0.5));
    REQUIRE(service.update(world, 0.0F, &error));
    CHECK(error.empty());
    const hbn::LocalTransform* transform =
        world.registry().try_get<hbn::LocalTransform>(world.lookup(target));
    REQUIRE(transform != nullptr);
    CHECK(transform->position.x == doctest::Approx(5.0F));
}

TEST_CASE("timeline track curves reject malformed sidecars") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }
    constexpr std::string_view kInvalid = R"json(
{
  "version": 1,
  "curves": [
    { "path": "LocalTransform", "attribute": "position.x", "keys": [[1.0, 0.0], [0.0, 1.0]] }
  ]
}
)json";
    hbn::timeline::TimelineService service;
    std::string error;
    CHECK_FALSE(service.loadTrackCurves(
        "clips/invalid.curves.json",
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(kInvalid.data()),
                                   kInvalid.size()),
        &error));
    CHECK(error.find("sorted") != std::string::npos);
}

TEST_CASE("timeline loads a large document with many tracks and clips") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }
    constexpr int kTrackCount = 64;
    constexpr int kClipsPerTrack = 32;
    constexpr double kClipDuration = 0.9;

    std::ostringstream json;
    json << R"({"version":1,"name":"LargeTimeline","duration":)"
         << static_cast<double>(kClipsPerTrack) << R"(,"bindings":[)";
    for (int track = 0; track < kTrackCount; ++track) {
        if (track != 0) {
            json << ',';
        }
        json << R"({"index":)" << track << R"(,"name":"Binding)" << track
             << R"(","kind":"activation"})";
    }
    json << R"(],"tracks":[)";
    for (int track = 0; track < kTrackCount; ++track) {
        if (track != 0) {
            json << ',';
        }
        json << R"({"index":)" << track << R"(,"kind":"activation","name":"Track)" << track
             << R"(","binding":)" << track << R"(,"clips":[)";
        for (int clip = 0; clip < kClipsPerTrack; ++clip) {
            if (clip != 0) {
                json << ',';
            }
            json << (track * kClipsPerTrack + clip);
        }
        json << "]}";
    }
    json << R"(],"clips":[)";
    int clipIndex = 0;
    for (int track = 0; track < kTrackCount; ++track) {
        for (int clip = 0; clip < kClipsPerTrack; ++clip, ++clipIndex) {
            if (clipIndex != 0) {
                json << ',';
            }
            json << R"({"index":)" << clipIndex << R"(,"track":)" << track
                 << R"(,"displayName":"Clip)" << clipIndex << R"(","start":)"
                 << static_cast<double>(clip) << R"(,"duration":)" << kClipDuration
                 << R"(,"asset":{"type":"activation"}})";
        }
    }
    json << R"(],"markers":[]})";

    const std::string text = json.str();
    hbn::World world;
    std::vector<hbn::PersistentId> targets;
    targets.reserve(kTrackCount);
    for (int track = 0; track < kTrackCount; ++track) {
        targets.push_back(world.commands().create({}));
    }
    const hbn::PersistentId player =
        world.commands().create({}, [&world, &targets](const entt::entity entity) {
            hbn::timeline::TimelinePlayer component;
            component.asset = makeGuid(0x72);
            component.state = hbn::timeline::TimelinePlaybackState::Playing;
            component.bindings = targets;
            world.registry().emplace<hbn::timeline::TimelinePlayer>(entity, std::move(component));
        });
    world.commands().flush(world.registry());

    hbn::timeline::TimelineService service;
    std::string error;
    REQUIRE_MESSAGE(
        service.loadAsset(makeGuid(0x72),
                          std::span<const std::byte>(
                              reinterpret_cast<const std::byte*>(text.data()), text.size()),
                          &error),
        error);
    REQUIRE(service.update(world, 0.5F, &error));
    CHECK(error.empty());
    world.endFrame();

    CHECK(service.stats().assets == 1);
    CHECK(service.stats().players == 1);
    CHECK(service.stats().activationEvents >= static_cast<std::size_t>(kTrackCount));
    CHECK(world.registry().valid(world.lookup(player)));

    for (int frame = 0; frame < 120; ++frame) {
        REQUIRE(service.update(world, 1.0F / 60.0F, &error));
        world.endFrame();
    }
    CHECK(error.empty());
    CHECK(service.stats().assets == 1);
    CHECK(service.stats().players == 1);
    CHECK(world.registry().valid(world.lookup(player)));
}

TEST_CASE("timeline track curves accept large key sets") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }
    constexpr int kChannelCount = 64;
    constexpr int kKeysPerChannel = 512;

    std::ostringstream json;
    json << R"({"version":1,"duration":1.0,"curves":[)";
    for (int channel = 0; channel < kChannelCount; ++channel) {
        if (channel != 0) {
            json << ',';
        }
        json << R"({"path":"channel)" << channel << R"(","attribute":"value","keys":[)";
        for (int key = 0; key < kKeysPerChannel; ++key) {
            if (key != 0) {
                json << ',';
            }
            json << '[' << (static_cast<double>(key) / kKeysPerChannel) << ',' << key << ']';
        }
        json << "]}";
    }
    json << "]}";

    const std::string text = json.str();
    hbn::timeline::TimelineService service;
    std::string error;
    REQUIRE_MESSAGE(
        service.loadTrackCurves("clips/large.curves.json",
                                std::span<const std::byte>(
                                    reinterpret_cast<const std::byte*>(text.data()), text.size()),
                                &error),
        error);
}

TEST_CASE("timeline preview session clones a world and evaluates source curves") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }
    constexpr std::string_view kPreviewTimeline = R"json(
{
  "version": 1,
  "name": "PreviewSource",
  "duration": 1.0,
  "bindings": [
    { "index": 0, "name": "Target", "kind": "activation" }
  ],
  "tracks": [
    { "index": 0, "kind": "activation", "name": "Curves", "binding": 0, "clips": [],
      "curves": "clips/preview.curves.json" }
  ],
  "clips": [],
  "markers": []
}
)json";
    constexpr std::string_view kPreviewCurves = R"json(
{
  "version": 1,
  "duration": 1.0,
  "curves": [
    {
      "path": "LocalTransform",
      "attribute": "position.x",
      "keys": [[0.0, 0.0, 10.0, 10.0], [1.0, 10.0, 10.0, 10.0]]
    }
  ]
}
)json";

    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_timeline_preview_session";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root);
    writeTimelineFile(root / "clips" / "preview.curves.json", kPreviewCurves);

    hbn::World source;
    const hbn::PersistentId target =
        source.commands().create({}, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"PreviewTarget"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    source.endFrame();

    hbn::timeline::TimelinePreviewConfig config;
    config.sourceRoot = root.string();
    config.asset = makeGuid(0x71);
    config.bindings = {target};

    hbn::timeline::TimelinePreviewSession preview;
    std::string error;
    REQUIRE_MESSAGE(
        preview.initialize(
            source, config,
            std::span<const std::byte>(reinterpret_cast<const std::byte*>(kPreviewTimeline.data()),
                                       kPreviewTimeline.size()),
            &error),
        error);
    REQUIRE(preview.initialized());

    const entt::entity previewTarget = preview.world().lookup(target);
    REQUIRE(preview.world().registry().valid(previewTarget));
    const hbn::LocalTransform* transform =
        preview.world().registry().try_get<hbn::LocalTransform>(previewTarget);
    REQUIRE(transform != nullptr);

    REQUIRE(preview.pause(&error));
    CHECK(preview.state() == hbn::timeline::TimelinePlaybackState::Paused);
    REQUIRE(preview.setTime(0.5, &error));
    CHECK(transform->position.x == doctest::Approx(5.0F));

    REQUIRE(preview.play(&error));
    CHECK(preview.state() == hbn::timeline::TimelinePlaybackState::Playing);
    REQUIRE(preview.step(0.25F, &error));
    CHECK(preview.time() == doctest::Approx(0.75));
    CHECK(transform->position.x == doctest::Approx(7.5F).epsilon(1e-4));

    REQUIRE(preview.pause(&error));
    const double pausedTime = preview.time();
    REQUIRE(preview.step(0.5F, &error));
    CHECK(preview.time() == doctest::Approx(pausedTime));

    REQUIRE(preview.setTime(1.0, &error));
    CHECK(transform->position.x == doctest::Approx(10.0F));

    const hbn::LocalTransform* sourceTransform =
        source.registry().try_get<hbn::LocalTransform>(source.lookup(target));
    REQUIRE(sourceTransform != nullptr);
    CHECK(sourceTransform->position.x == doctest::Approx(0.0F));

    preview.shutdown();
    CHECK_FALSE(preview.initialized());
    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("timeline preview session applies speed and looping") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    constexpr std::string_view kLoopJson = R"json(
{
  "version": 1,
  "name": "PreviewLoop",
  "duration": 1.0,
  "bindings": [],
  "tracks": [],
  "clips": [],
  "markers": []
}
)json";

    hbn::World source;
    source.endFrame();

    hbn::timeline::TimelinePreviewConfig config;
    config.asset = makeGuid(0x7C);
    config.startTime = 0.8;
    config.speed = 2.0F;
    config.loop = true;

    hbn::timeline::TimelinePreviewSession preview;
    std::string error;
    REQUIRE_MESSAGE(preview.initialize(
                        source, config,
                        std::span<const std::byte>(
                            reinterpret_cast<const std::byte*>(kLoopJson.data()), kLoopJson.size()),
                        &error),
                    error);
    REQUIRE_MESSAGE(preview.play(&error), error);
    CHECK(preview.time() == doctest::Approx(0.8));
    REQUIRE(preview.step(0.2F, &error));
    CHECK(preview.time() == doctest::Approx(0.2).epsilon(1e-5));
    CHECK(preview.state() == hbn::timeline::TimelinePlaybackState::Playing);

    preview.shutdown();
}

TEST_CASE("timeline preview session rejects non-finite playback settings") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    hbn::World source;
    source.endFrame();

    const std::span<const std::byte> json(
        reinterpret_cast<const std::byte*>(kParticleControlJson.data()),
        kParticleControlJson.size());
    hbn::timeline::TimelinePreviewConfig config;
    config.asset = makeGuid(0x7A);

    hbn::timeline::TimelinePreviewSession preview;
    std::string error;
    config.startTime = std::numeric_limits<double>::quiet_NaN();
    CHECK_FALSE(preview.initialize(source, config, json, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(preview.initialized());

    config.startTime = 0.0;
    config.speed = std::numeric_limits<float>::infinity();
    error.clear();
    CHECK_FALSE(preview.initialize(source, config, json, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(preview.initialized());

    config.speed = 1.0F;
    REQUIRE_MESSAGE(preview.initialize(source, config, json, &error), error);
    CHECK(preview.initialized());
    preview.shutdown();
}

TEST_CASE("timeline preview session drives a registered particle target") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    hbn::World source;
    const hbn::PersistentId root =
        source.commands().create({}, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"ParticleRoot"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    source.commands().flush(source.registry());
    source.endFrame();

    hbn::timeline::TimelinePreviewConfig config;
    config.asset = makeGuid(0x73);
    config.bindings = {root};

    hbn::timeline::TimelinePreviewSession preview;
    std::string error;
    REQUIRE_MESSAGE(
        preview.initialize(source, config,
                           std::span<const std::byte>(
                               reinterpret_cast<const std::byte*>(kParticleControlJson.data()),
                               kParticleControlJson.size()),
                           &error),
        error);

    REQUIRE(preview.world().registry().valid(preview.world().lookup(root)));
    auto particle = std::make_shared<MockParticleTarget>();
    REQUIRE(preview.service().registerParticleTarget(root, particle, &error));
    REQUIRE(preview.play(&error));
    REQUIRE(preview.step(0.5F, &error));
    preview.world().endFrame();
    CHECK(particle->randomSeed != 0);
    CHECK(particle->simulateCalls >= 3);
    CHECK(particle->timeValue == doctest::Approx(0.5).epsilon(1e-5));

    preview.shutdown();
}

TEST_CASE("timeline preview session reload defers the graph until first evaluation") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    hbn::World source;
    const hbn::PersistentId root =
        source.commands().create({}, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"ParticleRoot"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    source.commands().flush(source.registry());
    source.endFrame();

    hbn::timeline::TimelinePreviewConfig config;
    config.asset = makeGuid(0x74);
    config.bindings = {root};

    const std::span<const std::byte> json(
        reinterpret_cast<const std::byte*>(kParticleControlJson.data()),
        kParticleControlJson.size());
    hbn::timeline::TimelinePreviewSession preview;
    std::string error;
    REQUIRE_MESSAGE(preview.initialize(source, config, json, &error), error);
    CHECK(preview.service().stats().players == 0);

    REQUIRE_MESSAGE(preview.reload(json, &error), error);
    CHECK(preview.service().stats().players == 0);

    auto particle = std::make_shared<MockParticleTarget>();
    REQUIRE(preview.service().registerParticleTarget(root, particle, &error));
    REQUIRE_MESSAGE(preview.play(&error), error);
    REQUIRE(preview.step(0.5F, &error));
    CHECK(preview.service().stats().players == 1);
    preview.world().endFrame();
    CHECK(particle->simulateCalls >= 3);
    CHECK(particle->timeValue == doctest::Approx(0.5).epsilon(1e-5));

    const std::size_t simulateCalls = particle->simulateCalls;
    REQUIRE_MESSAGE(preview.reload(json, &error), error);
    CHECK(preview.service().stats().players == 1);
    REQUIRE(preview.step(0.25F, &error));
    CHECK(preview.time() == doctest::Approx(0.75));
    preview.world().endFrame();
    CHECK(particle->simulateCalls > simulateCalls);

    preview.shutdown();
}

TEST_CASE("timeline preview session emits audio and marker events from a mid-clip start") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    hbn::World source;
    const hbn::PersistentId audioTarget = source.commands().create({});
    source.commands().flush(source.registry());
    source.endFrame();

    hbn::timeline::TimelinePreviewConfig config;
    config.asset = makeGuid(0x75);
    config.bindings = {audioTarget};
    config.startTime = 1.2;

    hbn::timeline::TimelinePreviewSession preview;
    std::string error;
    REQUIRE_MESSAGE(
        preview.initialize(source, config,
                           std::span<const std::byte>(
                               reinterpret_cast<const std::byte*>(kLocalizedTimelineJson.data()),
                               kLocalizedTimelineJson.size()),
                           &error),
        error);
    preview.service().registerAudioClip("audio/voice.ogg", 2.5);
    CHECK_FALSE(preview.service().muteAudioScrubbing());

    REQUIRE_MESSAGE(preview.play(&error), error);
    CHECK(preview.time() == doctest::Approx(1.2));
    CHECK(std::any_of(
        preview.service().audioEvents().begin(), preview.service().audioEvents().end(),
        [](const hbn::timeline::TimelineAudioEvent& event) {
            return event.action == hbn::timeline::TimelineAudioEvent::Action::Schedule &&
                   event.clip == "audio/voice.ogg" &&
                   event.duration == doctest::Approx(2.5).epsilon(1e-5);
        }));
    REQUIRE_MESSAGE(preview.step(0.4F, &error), error);
    CHECK(preview.time() == doctest::Approx(1.6).epsilon(1e-5));
    CHECK(std::any_of(preview.service().signals().begin(), preview.service().signals().end(),
                      [](const hbn::timeline::TimelineSignalEvent& signal) {
                          return signal.signalHash != 0 &&
                                 signal.time == doctest::Approx(1.6).epsilon(1e-5);
                      }));

    preview.shutdown();
}

TEST_CASE("timeline preview session applies animation to a cloned skin") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    anim::BoneLocalClip clip;
    clip.length = 1.0F;
    const auto addChannel = [&clip](const std::int32_t bone, const float from, const float to) {
        anim::BoneChannel channel;
        channel.boneIndex = bone;
        channel.hasPosition = 1;
        channel.position[0].keys = {
            anim::Keyframe{0.0F, from, 0.0F, 0.0F},
            anim::Keyframe{1.0F, to, 0.0F, 0.0F},
        };
        clip.channels.push_back(std::move(channel));
    };
    addChannel(0, 0.0F, 2.0F);
    addChannel(1, 1.0F, 3.0F);
    const std::vector<std::uint8_t> encoded = anim::encodeClip(clip);
    REQUIRE_FALSE(encoded.empty());

    hbn::World source;
    const hbn::PersistentId root =
        source.commands().create({}, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    const hbn::PersistentId child =
        source.commands().create(root, [&source](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{1.0F, 0.0F, 0.0F};
            source.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    const hbn::PersistentId skin =
        source.commands().create({}, [&source, root, child](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {root, child};
            binding.inverseBindMatrices.assign(2, hbn::Mat4::identity());
            source.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
        });
    source.commands().flush(source.registry());
    source.endFrame();

    hbn::timeline::TimelinePreviewConfig config;
    config.asset = makeGuid(0x76);
    config.bindings = {skin};

    hbn::timeline::TimelinePreviewSession preview;
    std::string error;
    REQUIRE_MESSAGE(
        preview.initialize(
            source, config,
            std::span<const std::byte>(reinterpret_cast<const std::byte*>(kAnimationJson.data()),
                                       kAnimationJson.size()),
            &error),
        error);
    REQUIRE_MESSAGE(preview.service().loadAnimationClip(
                        "clips/test.ab",
                        std::span<const std::byte>(
                            reinterpret_cast<const std::byte*>(encoded.data()), encoded.size()),
                        &error),
                    error);

    REQUIRE_MESSAGE(preview.play(&error), error);
    REQUIRE(preview.step(0.5F, &error));
    const hbn::LocalTransform& rootTransform =
        preview.world().registry().get<hbn::LocalTransform>(preview.world().lookup(root));
    const hbn::LocalTransform& childTransform =
        preview.world().registry().get<hbn::LocalTransform>(preview.world().lookup(child));
    CHECK(rootTransform.position.x == doctest::Approx(1.0F).epsilon(1e-4));
    CHECK(childTransform.position.x == doctest::Approx(2.0F).epsilon(1e-4));

    const hbn::LocalTransform& sourceRoot =
        source.registry().get<hbn::LocalTransform>(source.lookup(root));
    const hbn::LocalTransform& sourceChild =
        source.registry().get<hbn::LocalTransform>(source.lookup(child));
    CHECK(sourceRoot.position.x == doctest::Approx(0.0F));
    CHECK(sourceChild.position.x == doctest::Approx(1.0F));

    preview.shutdown();
}

TEST_CASE("timeline preview session auto-loads animation clips from the source root") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    anim::BoneLocalClip clip;
    clip.length = 1.0F;
    const auto addChannel = [&clip](const std::int32_t bone, const float from, const float to) {
        anim::BoneChannel channel;
        channel.boneIndex = bone;
        channel.hasPosition = 1;
        channel.position[0].keys = {
            anim::Keyframe{0.0F, from, 0.0F, 0.0F},
            anim::Keyframe{1.0F, to, 0.0F, 0.0F},
        };
        clip.channels.push_back(std::move(channel));
    };
    addChannel(0, 0.0F, 2.0F);
    addChannel(1, 1.0F, 3.0F);
    const std::vector<std::uint8_t> encoded = anim::encodeClip(clip);
    REQUIRE_FALSE(encoded.empty());

    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_timeline_preview_source";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root / "clips");
    {
        std::ofstream file(root / "clips" / "test.ab", std::ios::binary);
        REQUIRE(file);
        file.write(reinterpret_cast<const char*>(encoded.data()),
                   static_cast<std::streamsize>(encoded.size()));
        REQUIRE(file);
    }

    hbn::World source;
    const hbn::PersistentId boneRoot =
        source.commands().create({}, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    const hbn::PersistentId bone =
        source.commands().create(boneRoot, [&source](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{1.0F, 0.0F, 0.0F};
            source.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    const hbn::PersistentId skin =
        source.commands().create({}, [&source, boneRoot, bone](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {boneRoot, bone};
            binding.inverseBindMatrices.assign(2, hbn::Mat4::identity());
            source.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
        });
    source.commands().flush(source.registry());
    source.endFrame();

    hbn::timeline::TimelinePreviewConfig config;
    config.sourceRoot = root.string();
    config.asset = makeGuid(0x79);
    config.bindings = {skin};

    hbn::timeline::TimelinePreviewSession preview;
    std::string error;
    REQUIRE_MESSAGE(
        preview.initialize(
            source, config,
            std::span<const std::byte>(reinterpret_cast<const std::byte*>(kAnimationJson.data()),
                                       kAnimationJson.size()),
            &error),
        error);
    CHECK(preview.service().hasAnimationClip("clips/test.ab"));
    REQUIRE_MESSAGE(preview.play(&error), error);
    REQUIRE(preview.step(0.5F, &error));
    CHECK(preview.world()
              .registry()
              .get<hbn::LocalTransform>(preview.world().lookup(boneRoot))
              .position.x == doctest::Approx(1.0F).epsilon(1e-4));
    CHECK(preview.world()
              .registry()
              .get<hbn::LocalTransform>(preview.world().lookup(bone))
              .position.x == doctest::Approx(2.0F).epsilon(1e-4));

    preview.shutdown();
    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("timeline preview session auto-loads nested timelines from the source root") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_timeline_preview_nested";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root);
    writeTimelineFile(
        root / "nested.timeline.json",
        R"({"version":1,"name":"Nested","duration":1.0,"bindings":[],"tracks":[],"clips":[],"markers":[]})");
    constexpr std::string_view kOuterJson = R"json(
{
  "version": 1,
  "name": "Outer",
  "duration": 1.0,
  "bindings": [],
  "tracks": [
    {
      "index": 0,
      "kind": "playable",
      "typeId": "HBN.Test.Runtime",
      "name": "Nested",
      "binding": -1,
      "clips": [],
      "params": { "nestedTimeline": "nested.timeline.json" }
    }
  ],
  "clips": [],
  "markers": []
}
)json";

    hbn::World source;
    source.endFrame();

    hbn::timeline::TimelinePreviewConfig config;
    config.sourceRoot = root.string();
    config.asset = makeGuid(0x7B);

    hbn::timeline::TimelinePreviewSession preview;
    std::string error;
    REQUIRE_MESSAGE(preview.initialize(source, config,
                                       std::span<const std::byte>(
                                           reinterpret_cast<const std::byte*>(kOuterJson.data()),
                                           kOuterJson.size()),
                                       &error),
                    error);
    CHECK(preview.service().hasNestedTimeline("nested.timeline.json"));

    preview.shutdown();
    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("timeline preview session plays a source-root property clip") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    anim::BoneLocalClip clip;
    clip.length = 1.0F;
    anim::PropertyChannel channel;
    channel.path = anim::hashString("LocalTransform");
    channel.attribute = anim::hashString("position.x");
    channel.curve.keys = {
        anim::Keyframe{0.0F, 0.0F, 10.0F, 10.0F},
        anim::Keyframe{1.0F, 10.0F, 10.0F, 10.0F},
    };
    clip.properties.push_back(std::move(channel));
    const std::vector<std::uint8_t> encoded = anim::encodeClip(clip);
    REQUIRE_FALSE(encoded.empty());

    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_timeline_preview_property";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root / "clips");
    {
        std::ofstream file(root / "clips" / "property.ab", std::ios::binary);
        REQUIRE(file);
        file.write(reinterpret_cast<const char*>(encoded.data()),
                   static_cast<std::streamsize>(encoded.size()));
        REQUIRE(file);
    }
    constexpr std::string_view kPropertyTimeline = R"json(
{
  "version": 1,
  "name": "PreviewProperty",
  "duration": 1.0,
  "bindings": [
    { "index": 0, "name": "Target", "kind": "activation" }
  ],
  "tracks": [
    { "index": 0, "kind": "activation", "name": "Recorded", "binding": 0, "clips": [],
      "curves": "clips/property.ab" }
  ],
  "clips": [],
  "markers": []
}
)json";

    hbn::World source;
    const hbn::PersistentId target =
        source.commands().create({}, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    source.commands().flush(source.registry());
    source.endFrame();

    hbn::timeline::TimelinePreviewConfig config;
    config.sourceRoot = root.string();
    config.asset = makeGuid(0x7E);
    config.bindings = {target};

    hbn::timeline::TimelinePreviewSession preview;
    std::string error;
    REQUIRE_MESSAGE(
        preview.initialize(
            source, config,
            std::span<const std::byte>(reinterpret_cast<const std::byte*>(kPropertyTimeline.data()),
                                       kPropertyTimeline.size()),
            &error),
        error);
    CHECK(preview.service().hasAnimationClip("clips/property.ab"));
    REQUIRE_MESSAGE(preview.play(&error), error);
    REQUIRE(preview.step(0.5F, &error));

    const hbn::LocalTransform* transform =
        preview.world().registry().try_get<hbn::LocalTransform>(preview.world().lookup(target));
    REQUIRE(transform != nullptr);
    CHECK(transform->position.x == doctest::Approx(5.0F).epsilon(1e-4));
    const hbn::LocalTransform* sourceTransform =
        source.registry().try_get<hbn::LocalTransform>(source.lookup(target));
    REQUIRE(sourceTransform != nullptr);
    CHECK(sourceTransform->position.x == doctest::Approx(0.0F));

    preview.shutdown();
    std::filesystem::remove_all(root, fsError);
}

TEST_CASE("timeline preview session drives a cloned video player") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    hbn::World source;
    const hbn::PersistentId target =
        source.commands().create({}, [&source](const entt::entity entity) {
            hbn::VideoPlayer video;
            video.assetPath = "old.webm";
            video.paused = true;
            source.registry().emplace<hbn::VideoPlayer>(entity, std::move(video));
        });
    source.commands().flush(source.registry());
    source.endFrame();

    hbn::timeline::TimelinePreviewConfig config;
    config.asset = makeGuid(0x77);
    config.bindings = {target};

    hbn::timeline::TimelinePreviewSession preview;
    std::string error;
    REQUIRE_MESSAGE(
        preview.initialize(
            source, config,
            std::span<const std::byte>(reinterpret_cast<const std::byte*>(kVideoTrackJson.data()),
                                       kVideoTrackJson.size()),
            &error),
        error);
    REQUIRE_MESSAGE(preview.play(&error), error);
    CHECK(std::any_of(preview.service().videoEvents().begin(),
                      preview.service().videoEvents().end(),
                      [](const hbn::timeline::TimelineVideoEvent& event) {
                          return event.action == hbn::timeline::TimelineVideoEvent::Action::Start &&
                                 event.clip == "video/intro.webm";
                      }));
    REQUIRE(preview.step(0.25F, &error));

    hbn::VideoPlayer* video =
        preview.world().registry().try_get<hbn::VideoPlayer>(preview.world().lookup(target));
    REQUIRE(video != nullptr);
    CHECK(video->assetPath == "video/intro.webm");
    CHECK_FALSE(video->paused);
    CHECK(video->loop);
    CHECK(video->playbackSpeed == doctest::Approx(1.5F));
    CHECK(video->volume == doctest::Approx(0.5F));
    CHECK(video->seekRequested);
    CHECK(video->seekTime == doctest::Approx(0.25));

    const hbn::VideoPlayer* sourceVideo =
        source.registry().try_get<hbn::VideoPlayer>(source.lookup(target));
    REQUIRE(sourceVideo != nullptr);
    CHECK(sourceVideo->assetPath == "old.webm");
    CHECK(sourceVideo->paused);

    preview.shutdown();
}

TEST_CASE("timeline preview session drives a cloned camera rig") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    hbn::World source;
    const hbn::PersistentId group =
        source.commands().create({}, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::camera::CameraTargetGroup>(
                entity, hbn::camera::CameraTargetGroup{});
        });
    const hbn::PersistentId target =
        source.commands().create({}, [&source, group](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{9.0F, 9.0F, 9.0F};
            source.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::camera::CameraRig rig;
            rig.fieldOfView = 1.0F;
            rig.priority = 1;
            rig.followTarget = group;
            source.registry().emplace<hbn::camera::CameraRig>(entity, rig);
        });
    source.commands().flush(source.registry());
    source.registry()
        .get<hbn::camera::CameraTargetGroup>(source.lookup(group))
        .members.push_back(hbn::camera::CameraTargetGroupMember{target, 1.0F, 0.5F});
    source.endFrame();

    hbn::timeline::TimelinePreviewConfig config;
    config.asset = makeGuid(0x78);
    config.bindings = {target};

    hbn::timeline::TimelinePreviewSession preview;
    std::string error;
    REQUIRE_MESSAGE(
        preview.initialize(
            source, config,
            std::span<const std::byte>(reinterpret_cast<const std::byte*>(kCameraTrackJson.data()),
                                       kCameraTrackJson.size()),
            &error),
        error);
    REQUIRE_MESSAGE(preview.play(&error), error);
    REQUIRE(preview.step(0.1F, &error));

    const entt::entity clone = preview.world().lookup(target);
    REQUIRE(preview.world().registry().valid(clone));
    const hbn::LocalTransform* transform =
        preview.world().registry().try_get<hbn::LocalTransform>(clone);
    const hbn::camera::CameraRig* rig =
        preview.world().registry().try_get<hbn::camera::CameraRig>(clone);
    REQUIRE(transform != nullptr);
    REQUIRE(rig != nullptr);
    CHECK(transform->position.x == doctest::Approx(1.0F));
    CHECK(transform->position.y == doctest::Approx(2.0F));
    CHECK(transform->position.z == doctest::Approx(3.0F));
    CHECK(rig->enabled);
    CHECK(rig->fieldOfView == doctest::Approx(0.5F));
    CHECK(rig->priority == 7);
    CHECK(rig->followTarget == group);

    const entt::entity groupClone = preview.world().lookup(group);
    REQUIRE(preview.world().registry().valid(groupClone));
    const hbn::camera::CameraTargetGroup* clonedGroup =
        preview.world().registry().try_get<hbn::camera::CameraTargetGroup>(groupClone);
    REQUIRE(clonedGroup != nullptr);
    REQUIRE(clonedGroup->members.size() == 1);
    CHECK(clonedGroup->members.front().target == target);

    const hbn::LocalTransform* sourceTransform =
        source.registry().try_get<hbn::LocalTransform>(source.lookup(target));
    const hbn::camera::CameraRig* sourceRig =
        source.registry().try_get<hbn::camera::CameraRig>(source.lookup(target));
    REQUIRE(sourceTransform != nullptr);
    REQUIRE(sourceRig != nullptr);
    CHECK(sourceTransform->position.x == doctest::Approx(9.0F));
    CHECK(sourceRig->fieldOfView == doctest::Approx(1.0F));

    preview.shutdown();
}

#if defined(HBN_TIMELINE_TEST_HAS_PARCEL)
TEST_CASE("timeline preview session auto-loads control prefabs from an asset package") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_timeline_preview_prefab";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root);
    const PackedTimeline base =
        packTimeline(root / "base", "hbn_timeline_preview_prefab", 79, "timeline/preview_control",
                     kPrefabControlJson, "fx/test.prefab");

    hbn::asset::AssetConfig assetsConfig;
    assetsConfig.packageName = "hbn_timeline_preview_prefab";
    assetsConfig.root = base.root.string();
    assetsConfig.workerThreads = 1;
    hbn::asset::AssetService assets;
    std::string error;
    REQUIRE(assets.initialize(assetsConfig, &error));

    hbn::World source;
    source.endFrame();

    hbn::timeline::TimelinePreviewConfig config;
    config.sourceRoot = (root / "source").string();
    config.asset = base.guid;

    hbn::timeline::TimelinePreviewSession preview;
    preview.setAssetService(&assets);
    REQUIRE_MESSAGE(
        preview.initialize(source, config,
                           std::span<const std::byte>(
                               reinterpret_cast<const std::byte*>(kPrefabControlJson.data()),
                               kPrefabControlJson.size()),
                           &error),
        error);
    REQUIRE(preview.play(&error));
    REQUIRE(preview.step(0.1F, &error));
    preview.world().endFrame();

    const auto names = preview.world().registry().view<hbn::Name>();
    REQUIRE(names.size() == 1);
    const entt::entity instance = *names.begin();
    CHECK(preview.world().registry().try_get<hbn::Disabled>(instance) == nullptr);

    REQUIRE(preview.setTime(1.1, &error));
    preview.world().endFrame();
    CHECK(preview.world().registry().try_get<hbn::Disabled>(instance) != nullptr);

    preview.shutdown();
    std::filesystem::remove_all(root, fsError);
}
#endif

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

TEST_CASE("timeline player config contract has stable defaults") {
    hbn::TimelinePlayerConfig config;
    CHECK_FALSE(config.asset.valid());
    CHECK_FALSE(config.loop);
    CHECK(config.speed == 1.0f);
    CHECK(config.bindings.empty());
    CHECK(config.startTime == 0.0);
}
