#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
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
