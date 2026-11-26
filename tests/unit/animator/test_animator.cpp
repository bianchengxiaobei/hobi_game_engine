#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <hbn/core/ids.hpp>
#include <hbn/scene/animator.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/persistent_id_index.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_HAS_ANIM)
#include <anim/clip/Clip.h>
#include <anim/clip/ClipIO.h>
#include <anim/core/Hash.h>
#include <anim/core/Math.h>
#include <anim/skeleton/Skeleton.h>
#endif

namespace {

hbn::asset::AssetGuid clipGuid(const std::uint8_t marker = 0x42) {
    hbn::asset::AssetGuid guid;
    guid.bytes[0] = marker;
    guid.bytes[15] = 0x5a;
    return guid;
}

#if defined(HBN_HAS_ANIM)
std::vector<std::uint8_t> encodePositionClip(const float x, const float length = 1.0f) {
    anim::BoneLocalClip clip;
    clip.length = length;
    anim::BoneChannel channel;
    channel.boneIndex = 0;
    channel.hasPosition = 1;
    channel.position[0].keys = {
        anim::Keyframe{0.0f, x, 0.0f, 0.0f},
        anim::Keyframe{length, x, 0.0f, 0.0f},
    };
    clip.channels.push_back(channel);
    return anim::encodeClip(clip);
}

std::vector<std::uint8_t> encodeMarkerPositionClip(const float x, const float markerNormalized,
                                                   const std::uint64_t marker,
                                                   const float length = 1.0f) {
    anim::BoneLocalClip clip;
    clip.length = length;
    anim::BoneChannel channel;
    channel.boneIndex = 0;
    channel.hasPosition = 1;
    channel.position[0].keys = {
        anim::Keyframe{0.0f, x, 0.0f, 0.0f},
        anim::Keyframe{length, x, 0.0f, 0.0f},
    };
    clip.channels.push_back(channel);
    clip.markers.push_back(anim::EventMarker{markerNormalized, marker});
    return anim::encodeClip(clip);
}

std::vector<std::uint8_t> encodeTwoBonePositionClip(const float rootX, const float childX,
                                                    const float length = 1.0f) {
    anim::BoneLocalClip clip;
    clip.length = length;
    for (std::uint32_t bone = 0; bone < 2; ++bone) {
        anim::BoneChannel channel;
        channel.boneIndex = bone;
        channel.hasPosition = 1;
        const float x = bone == 0 ? rootX : childX;
        channel.position[0].keys = {
            anim::Keyframe{0.0f, x, 0.0f, 0.0f},
            anim::Keyframe{length, x, 0.0f, 0.0f},
        };
        clip.channels.push_back(channel);
    }
    return anim::encodeClip(clip);
}

std::vector<std::uint8_t>
encodeMorphClip(const std::initializer_list<std::pair<const char*, float>> values,
                const float length = 1.0f) {
    anim::BoneLocalClip clip;
    clip.length = length;
    for (const auto& [name, value] : values) {
        anim::PropertyChannel property;
        property.path = anim::hashString("Mesh");
        property.attribute = anim::hashString(name);
        property.curve.keys = {
            anim::Keyframe{0.0f, value, 0.0f, 0.0f},
            anim::Keyframe{length, value, 0.0f, 0.0f},
        };
        clip.properties.push_back(property);
    }
    return anim::encodeClip(clip);
}
#endif

hbn::PersistentId createJoint(hbn::World& world, hbn::PersistentId parent, const char* name,
                              const hbn::Vec3& position) {
    const hbn::PersistentId id =
        world.commands().create(parent, [&world, name, position](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = position;
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            world.registry().emplace<hbn::Name>(entity, hbn::Name{name});
        });
    world.commands().flush(world.registry());
    return id;
}

struct AnimationEventRecorder {
    std::vector<hbn::scene::AnimationEvent> events;

    void onEvent(hbn::scene::AnimationEvent& event) { events.push_back(event); }
};

} // namespace

TEST_CASE("animator samples a clip onto skin joint local transforms") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId rootJoint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::PersistentId childJoint =
        createJoint(world, rootJoint, "Hips", hbn::Vec3{9.0f, 2.0f, 3.0f});

    const hbn::asset::AssetGuid guid = clipGuid();
    const hbn::PersistentId renderableId = world.commands().create(
        {}, [&world, &guid, rootJoint, childJoint](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {rootJoint, childJoint};
            binding.inverseBindMatrices = {hbn::Mat4::identity(), hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {guid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
            hbn::MorphWeights morph;
            morph.weights = {0.25f};
            morph.targetNames = {"Shift"};
            world.registry().emplace<hbn::MorphWeights>(entity, std::move(morph));
        });
    world.commands().flush(world.registry());
    REQUIRE(world.registry().valid(world.lookup(renderableId)));

    anim::Skeleton source;
    REQUIRE(source.addBone(anim::hashString("Root"), -1, anim::Transform::identity()) >= 0);
    anim::Transform hipsRest;
    hipsRest.translation = anim::Vec3(9.0f, 2.0f, 3.0f);
    REQUIRE(source.addBone(anim::hashString("Hips"), 0, hipsRest) >= 0);

    anim::BoneLocalClip clip;
    clip.length = 1.0f;
    anim::BoneChannel channel;
    channel.boneIndex = 1;
    channel.hasPosition = 1;
    channel.position[0].keys = {
        anim::Keyframe{0.0f, 0.0f, 0.0f, 10.0f},
        anim::Keyframe{1.0f, 10.0f, 10.0f, 0.0f},
    };
    clip.channels.push_back(channel);
    anim::PropertyChannel morphProperty;
    morphProperty.path = anim::hashString("Body");
    morphProperty.attribute = anim::hashString("Shift");
    morphProperty.curve.keys = {
        anim::Keyframe{0.0f, 0.0f, 0.0f, 0.0f},
        anim::Keyframe{1.0f, 1.0f, 0.0f, 0.0f},
    };
    clip.properties.push_back(morphProperty);
    clip.markers.push_back(anim::EventMarker{0.5f, anim::hashString("Footstep")});
    const std::vector<std::uint8_t> bytes = anim::encodeClip(clip);
    REQUIRE_FALSE(bytes.empty());
    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());

    hbn::scene::AnimatorSystem animator;
    AnimationEventRecorder recorder;
    world.events().sink<hbn::scene::AnimationEvent>().connect<&AnimationEventRecorder::onEvent>(
        recorder);
    std::string error;
    REQUIRE(animator.decodeClip(guid, data, &error));
    CHECK(error.empty());
    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(error.empty());
    CHECK(animator.stats().animators == 1);
    CHECK(animator.stats().sampled == 1);
    CHECK(animator.stats().bonesWritten == 2);
    CHECK(animator.stats().morphChannelsApplied == 1);
    CHECK(animator.stats().morphWeightsUpdated == 1);
    CHECK(animator.stats().eventsFired == 1);
    CHECK(animator.stats().failed == 0);
    world.endFrame();
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].entity == world.lookup(renderableId));
    CHECK(recorder.events[0].name == hbn::fnv1a64("Footstep"));
    CHECK(recorder.events[0].normalizedTime == doctest::Approx(0.5f));

    const hbn::LocalTransform& hips =
        world.registry().get<hbn::LocalTransform>(world.lookup(childJoint));
    CHECK(hips.position.x == doctest::Approx(5.0f));
    CHECK(hips.position.y == doctest::Approx(2.0f));
    CHECK(hips.position.z == doctest::Approx(3.0f));
    CHECK(world.registry().get<hbn::MorphWeights>(world.lookup(renderableId)).weights[0] ==
          doctest::Approx(0.5f));
    CHECK(world.registry().get<hbn::AnimationPlayer>(world.lookup(renderableId)).time ==
          doctest::Approx(0.5f));

    REQUIRE(animator.update(world, 0.75f, &error));
    CHECK(hips.position.x == doctest::Approx(10.0f));
    CHECK(world.registry().get<hbn::MorphWeights>(world.lookup(renderableId)).weights[0] ==
          doctest::Approx(1.0f));
    CHECK(animator.stats().eventsFired == 0);
    CHECK_FALSE(world.registry().get<hbn::AnimationPlayer>(world.lookup(renderableId)).playing);
    CHECK(world.registry().get<hbn::AnimationPlayer>(world.lookup(renderableId)).time ==
          doctest::Approx(1.0f));

    REQUIRE(animator.update(world, 1.0f, &error));
    CHECK(hips.position.x == doctest::Approx(10.0f));
#endif
}

TEST_CASE("animator crossfades between clips") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid sourceGuid = clipGuid(0x21);
    const hbn::asset::AssetGuid targetGuid = clipGuid(0x22);
    const hbn::PersistentId renderableId = world.commands().create(
        {}, [&world, joint, sourceGuid, targetGuid](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {sourceGuid, targetGuid};
            player.fadeDuration = 1.0f;
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
        });
    world.commands().flush(world.registry());

    const std::vector<std::uint8_t> sourceBytes = encodePositionClip(10.0f);
    const std::vector<std::uint8_t> targetBytes = encodePositionClip(30.0f);
    REQUIRE_FALSE(sourceBytes.empty());
    REQUIRE_FALSE(targetBytes.empty());
    const std::span<const std::byte> sourceData(
        reinterpret_cast<const std::byte*>(sourceBytes.data()), sourceBytes.size());
    const std::span<const std::byte> targetData(
        reinterpret_cast<const std::byte*>(targetBytes.data()), targetBytes.size());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    REQUIRE(animator.decodeClip(sourceGuid, sourceData, &error));
    REQUIRE(animator.decodeClip(targetGuid, targetData, &error));
    REQUIRE(animator.update(world, 0.1f, &error));

    hbn::AnimationPlayer& player =
        world.registry().get<hbn::AnimationPlayer>(world.lookup(renderableId));
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(10.0f));
    player.clipIndex = 1;
    player.time = 0.0f;

    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(animator.stats().transitionsStarted == 1);
    CHECK(player.time == doctest::Approx(0.5f));
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(20.0f));

    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(animator.stats().transitionsCompleted == 1);
    CHECK(animator.stats().endEventsFired == 1);
    CHECK_FALSE(player.playing);
    CHECK(player.time == doctest::Approx(1.0f));
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(30.0f));
#endif
}

TEST_CASE("animator applies normalized fade duration and from-start mode") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid sourceGuid = clipGuid(0x51);
    const hbn::asset::AssetGuid targetGuid = clipGuid(0x52);
    const hbn::PersistentId renderableId = world.commands().create(
        {}, [&world, joint, sourceGuid, targetGuid](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {sourceGuid, targetGuid};
            player.fadeDuration = 0.5f;
            player.fadeMode = hbn::AnimationFadeMode::NormalizedFromStart;
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
        });
    world.commands().flush(world.registry());

    const std::vector<std::uint8_t> sourceBytes = encodePositionClip(10.0f);
    const std::vector<std::uint8_t> targetBytes = encodePositionClip(30.0f, 2.0f);
    REQUIRE_FALSE(sourceBytes.empty());
    REQUIRE_FALSE(targetBytes.empty());
    const std::span<const std::byte> sourceData(
        reinterpret_cast<const std::byte*>(sourceBytes.data()), sourceBytes.size());
    const std::span<const std::byte> targetData(
        reinterpret_cast<const std::byte*>(targetBytes.data()), targetBytes.size());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    REQUIRE(animator.decodeClip(sourceGuid, sourceData, &error));
    REQUIRE(animator.decodeClip(targetGuid, targetData, &error));
    REQUIRE(animator.update(world, 0.1f, &error));

    hbn::AnimationPlayer& player =
        world.registry().get<hbn::AnimationPlayer>(world.lookup(renderableId));
    player.clipIndex = 1;
    player.time = 0.75f;

    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(animator.stats().transitionsStarted == 1);
    CHECK(player.time == doctest::Approx(0.5f));
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(20.0f));

    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(animator.stats().transitionsCompleted == 1);
    CHECK(player.time == doctest::Approx(1.0f));
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(30.0f));
#endif
}

TEST_CASE("animator applies a custom fade curve") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid sourceGuid = clipGuid(0x61);
    const hbn::asset::AssetGuid targetGuid = clipGuid(0x62);
    const hbn::PersistentId renderableId = world.commands().create(
        {}, [&world, joint, sourceGuid, targetGuid](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {sourceGuid, targetGuid};
            player.fadeDuration = 1.0f;
            player.fadeCurve = [](const float progress) { return progress * progress; };
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
        });
    world.commands().flush(world.registry());

    const std::vector<std::uint8_t> sourceBytes = encodePositionClip(10.0f);
    const std::vector<std::uint8_t> targetBytes = encodePositionClip(30.0f);
    REQUIRE_FALSE(sourceBytes.empty());
    REQUIRE_FALSE(targetBytes.empty());
    const std::span<const std::byte> sourceData(
        reinterpret_cast<const std::byte*>(sourceBytes.data()), sourceBytes.size());
    const std::span<const std::byte> targetData(
        reinterpret_cast<const std::byte*>(targetBytes.data()), targetBytes.size());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    REQUIRE(animator.decodeClip(sourceGuid, sourceData, &error));
    REQUIRE(animator.decodeClip(targetGuid, targetData, &error));
    REQUIRE(animator.update(world, 0.1f, &error));

    hbn::AnimationPlayer& player =
        world.registry().get<hbn::AnimationPlayer>(world.lookup(renderableId));
    player.clipIndex = 1;
    player.time = 0.0f;
    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(animator.stats().transitionsStarted == 1);
    CHECK(animator.stats().transitionsCompleted == 0);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(15.0f));

    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(animator.stats().transitionsCompleted == 1);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(30.0f));
#endif
}
TEST_CASE("animator advances through a clip sequence with crossfades") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid firstGuid = clipGuid(0x61);
    const hbn::asset::AssetGuid secondGuid = clipGuid(0x62);
    const hbn::asset::AssetGuid thirdGuid = clipGuid(0x63);
    const hbn::PersistentId renderableId = world.commands().create(
        {}, [&world, joint, firstGuid, secondGuid, thirdGuid](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {firstGuid, secondGuid, thirdGuid};
            player.fadeDuration = 0.5f;
            player.sequenceMode = hbn::AnimationSequenceMode::Once;
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
        });
    world.commands().flush(world.registry());

    const std::vector<std::uint8_t> firstBytes = encodePositionClip(10.0f, 0.5f);
    const std::vector<std::uint8_t> secondBytes = encodePositionClip(20.0f, 0.5f);
    const std::vector<std::uint8_t> thirdBytes = encodePositionClip(30.0f, 0.5f);
    const std::span<const std::byte> firstData(
        reinterpret_cast<const std::byte*>(firstBytes.data()), firstBytes.size());
    const std::span<const std::byte> secondData(
        reinterpret_cast<const std::byte*>(secondBytes.data()), secondBytes.size());
    const std::span<const std::byte> thirdData(
        reinterpret_cast<const std::byte*>(thirdBytes.data()), thirdBytes.size());

    hbn::scene::AnimatorSystem animator;
    AnimationEventRecorder recorder;
    world.events().sink<hbn::scene::AnimationEvent>().connect<&AnimationEventRecorder::onEvent>(
        recorder);
    std::string error;
    REQUIRE(animator.decodeClip(firstGuid, firstData, &error));
    REQUIRE(animator.decodeClip(secondGuid, secondData, &error));
    REQUIRE(animator.decodeClip(thirdGuid, thirdData, &error));

    REQUIRE(animator.update(world, 0.5f, &error));
    hbn::AnimationPlayer& player =
        world.registry().get<hbn::AnimationPlayer>(world.lookup(renderableId));
    CHECK(animator.stats().sequenceAdvances == 1);
    CHECK(animator.stats().endEventsFired == 0);
    CHECK(player.clipIndex == 1);
    CHECK(player.time == doctest::Approx(0.0f));
    CHECK(player.playing);
    world.endFrame();
    CHECK(recorder.events.empty());

    REQUIRE(animator.update(world, 0.25f, &error));
    CHECK(animator.stats().transitionsStarted == 1);
    CHECK(player.time == doctest::Approx(0.25f));
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(15.0f));

    REQUIRE(animator.update(world, 0.25f, &error));
    CHECK(animator.stats().transitionsCompleted == 1);
    CHECK(animator.stats().sequenceAdvances == 1);
    CHECK(animator.stats().endEventsFired == 0);
    CHECK(player.clipIndex == 2);
    CHECK(player.time == doctest::Approx(0.0f));
    CHECK(player.playing);
    world.endFrame();
    CHECK(recorder.events.empty());

    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(animator.stats().sequenceAdvances == 0);
    CHECK(animator.stats().endEventsFired == 1);
    CHECK_FALSE(player.playing);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(30.0f));
    world.endFrame();
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].clip == thirdGuid);
    CHECK(recorder.events[0].kind == hbn::scene::AnimationEventKind::End);
#endif
}

TEST_CASE("animator loops a clip sequence") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid firstGuid = clipGuid(0x71);
    const hbn::asset::AssetGuid secondGuid = clipGuid(0x72);
    const hbn::PersistentId renderableId = world.commands().create(
        {}, [&world, joint, firstGuid, secondGuid](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {firstGuid, secondGuid};
            player.sequenceMode = hbn::AnimationSequenceMode::Loop;
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
        });
    world.commands().flush(world.registry());

    const std::vector<std::uint8_t> firstBytes = encodePositionClip(10.0f, 0.5f);
    const std::vector<std::uint8_t> secondBytes = encodePositionClip(20.0f, 0.5f);
    const std::span<const std::byte> firstData(
        reinterpret_cast<const std::byte*>(firstBytes.data()), firstBytes.size());
    const std::span<const std::byte> secondData(
        reinterpret_cast<const std::byte*>(secondBytes.data()), secondBytes.size());

    hbn::scene::AnimatorSystem animator;
    AnimationEventRecorder recorder;
    world.events().sink<hbn::scene::AnimationEvent>().connect<&AnimationEventRecorder::onEvent>(
        recorder);
    std::string error;
    REQUIRE(animator.decodeClip(firstGuid, firstData, &error));
    REQUIRE(animator.decodeClip(secondGuid, secondData, &error));

    REQUIRE(animator.update(world, 0.5f, &error));
    hbn::AnimationPlayer& player =
        world.registry().get<hbn::AnimationPlayer>(world.lookup(renderableId));
    CHECK(animator.stats().sequenceAdvances == 1);
    CHECK(player.clipIndex == 1);
    world.endFrame();
    CHECK(recorder.events.empty());

    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(animator.stats().sequenceAdvances == 1);
    CHECK(animator.stats().endEventsFired == 1);
    CHECK(player.clipIndex == 0);
    CHECK(player.time == doctest::Approx(0.0f));
    CHECK(player.playing);
    world.endFrame();
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].clip == secondGuid);

    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(animator.stats().sequenceAdvances == 1);
    CHECK(player.clipIndex == 1);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(10.0f));
#endif
}

TEST_CASE("animator blends masked override layers") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId rootJoint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::PersistentId childJoint =
        createJoint(world, rootJoint, "Hips", hbn::Vec3{5.0f, 0.0f, 0.0f});
    const hbn::asset::AssetGuid baseGuid = clipGuid(0x81);
    const hbn::asset::AssetGuid layerGuid = clipGuid(0x82);
    const hbn::PersistentId renderableId = world.commands().create(
        {}, [&world, rootJoint, childJoint, baseGuid, layerGuid](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {rootJoint, childJoint};
            binding.inverseBindMatrices = {hbn::Mat4::identity(), hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {baseGuid, layerGuid};
            hbn::AnimationLayer layer;
            layer.clipIndex = 1;
            layer.weight = 0.5f;
            layer.boneMask = {1.0f, 0.0f};
            player.layers.push_back(std::move(layer));
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
        });
    world.commands().flush(world.registry());

    const std::vector<std::uint8_t> baseBytes = encodeTwoBonePositionClip(10.0f, 10.0f);
    const std::vector<std::uint8_t> layerBytes = encodeTwoBonePositionClip(40.0f, 80.0f);
    const std::span<const std::byte> baseData(reinterpret_cast<const std::byte*>(baseBytes.data()),
                                              baseBytes.size());
    const std::span<const std::byte> layerData(
        reinterpret_cast<const std::byte*>(layerBytes.data()), layerBytes.size());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    REQUIRE(animator.decodeClip(baseGuid, baseData, &error));
    REQUIRE(animator.decodeClip(layerGuid, layerData, &error));
    REQUIRE(animator.update(world, 0.25f, &error));
    CHECK(animator.stats().layersSampled == 1);
    CHECK(animator.stats().layerBonesBlended == 1);
    CHECK(animator.stats().layerClipsSkipped == 0);
    CHECK(animator.stats().bonesWritten == 2);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(rootJoint)).position.x ==
          doctest::Approx(25.0f));
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(childJoint)).position.x ==
          doctest::Approx(10.0f));
    const hbn::AnimationPlayer& player =
        world.registry().get<hbn::AnimationPlayer>(world.lookup(renderableId));
    REQUIRE(player.layers.size() == 1);
    CHECK(player.layers[0].time == doctest::Approx(0.25f));
#endif
}

TEST_CASE("animator applies additive layers") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid baseGuid = clipGuid(0x83);
    const hbn::asset::AssetGuid layerGuid = clipGuid(0x84);
    const hbn::PersistentId renderableId = world.commands().create(
        {}, [&world, joint, baseGuid, layerGuid](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {baseGuid, layerGuid};
            hbn::AnimationLayer layer;
            layer.clipIndex = 1;
            layer.weight = 0.5f;
            layer.additive = true;
            player.layers.push_back(std::move(layer));
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
        });
    world.commands().flush(world.registry());

    const std::vector<std::uint8_t> baseBytes = encodePositionClip(10.0f);
    const std::vector<std::uint8_t> layerBytes = encodePositionClip(5.0f);
    const std::span<const std::byte> baseData(reinterpret_cast<const std::byte*>(baseBytes.data()),
                                              baseBytes.size());
    const std::span<const std::byte> layerData(
        reinterpret_cast<const std::byte*>(layerBytes.data()), layerBytes.size());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    REQUIRE(animator.decodeClip(baseGuid, baseData, &error));
    REQUIRE(animator.decodeClip(layerGuid, layerData, &error));
    REQUIRE(animator.update(world, 0.25f, &error));
    CHECK(animator.stats().layersSampled == 1);
    CHECK(animator.stats().layerBonesBlended == 1);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(12.5f));
    CHECK(world.registry().get<hbn::AnimationPlayer>(world.lookup(renderableId)).layers[0].time ==
          doctest::Approx(0.25f));
#endif
}

TEST_CASE("animator fades layer weights") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid baseGuid = clipGuid(0x91);
    const hbn::asset::AssetGuid layerGuid = clipGuid(0x92);
    const hbn::PersistentId renderableId = world.commands().create(
        {}, [&world, joint, baseGuid, layerGuid](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {baseGuid, layerGuid};
            hbn::AnimationLayer layer;
            layer.clipIndex = 1;
            layer.weight = 0.0f;
            layer.targetWeight = 1.0f;
            layer.fadeSpeed = 2.0f;
            player.layers.push_back(std::move(layer));
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
        });
    world.commands().flush(world.registry());

    const std::vector<std::uint8_t> baseBytes = encodePositionClip(10.0f);
    const std::vector<std::uint8_t> layerBytes = encodePositionClip(30.0f);
    const std::span<const std::byte> baseData(reinterpret_cast<const std::byte*>(baseBytes.data()),
                                              baseBytes.size());
    const std::span<const std::byte> layerData(
        reinterpret_cast<const std::byte*>(layerBytes.data()), layerBytes.size());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    REQUIRE(animator.decodeClip(baseGuid, baseData, &error));
    REQUIRE(animator.decodeClip(layerGuid, layerData, &error));
    REQUIRE(animator.update(world, 0.25f, &error));
    hbn::AnimationPlayer& player =
        world.registry().get<hbn::AnimationPlayer>(world.lookup(renderableId));
    CHECK(animator.stats().layerWeightFades == 1);
    CHECK(player.layers[0].weight == doctest::Approx(0.5f));
    CHECK(player.layers[0].fadeSpeed == doctest::Approx(2.0f));
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(20.0f));

    REQUIRE(animator.update(world, 0.25f, &error));
    CHECK(animator.stats().layerWeightFades == 1);
    CHECK(player.layers[0].weight == doctest::Approx(1.0f));
    CHECK(player.layers[0].fadeSpeed == doctest::Approx(0.0f));
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(30.0f));

    REQUIRE(animator.update(world, 0.25f, &error));
    CHECK(animator.stats().layerWeightFades == 0);
    CHECK(player.layers[0].weight == doctest::Approx(1.0f));
#endif
}

TEST_CASE("animator transitions state machine states on end") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid firstGuid = clipGuid(0xa1);
    const hbn::asset::AssetGuid secondGuid = clipGuid(0xa2);
    const hbn::PersistentId renderableId = world.commands().create(
        {}, [&world, joint, firstGuid, secondGuid](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {firstGuid, secondGuid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
            hbn::AnimationStateMachine machine;
            hbn::AnimationStateTransition transition;
            transition.from = 0;
            transition.to = 1;
            transition.trigger = hbn::AnimationStateTrigger::End;
            transition.fadeDuration = 0.5f;
            machine.transitions.push_back(transition);
            world.registry().emplace<hbn::AnimationStateMachine>(entity, std::move(machine));
        });
    world.commands().flush(world.registry());

    const std::vector<std::uint8_t> firstBytes = encodePositionClip(10.0f, 0.5f);
    const std::vector<std::uint8_t> secondBytes = encodePositionClip(30.0f, 0.5f);
    const std::span<const std::byte> firstData(
        reinterpret_cast<const std::byte*>(firstBytes.data()), firstBytes.size());
    const std::span<const std::byte> secondData(
        reinterpret_cast<const std::byte*>(secondBytes.data()), secondBytes.size());

    hbn::scene::AnimatorSystem animator;
    AnimationEventRecorder recorder;
    world.events().sink<hbn::scene::AnimationEvent>().connect<&AnimationEventRecorder::onEvent>(
        recorder);
    std::string error;
    REQUIRE(animator.decodeClip(firstGuid, firstData, &error));
    REQUIRE(animator.decodeClip(secondGuid, secondData, &error));

    REQUIRE(animator.update(world, 0.5f, &error));
    hbn::AnimationPlayer& player =
        world.registry().get<hbn::AnimationPlayer>(world.lookup(renderableId));
    hbn::AnimationStateMachine& machine =
        world.registry().get<hbn::AnimationStateMachine>(world.lookup(renderableId));
    CHECK(animator.stats().stateTransitions == 1);
    CHECK(animator.stats().endEventsFired == 1);
    CHECK(machine.state == 1);
    CHECK(player.clipIndex == 1);
    CHECK(player.time == doctest::Approx(0.0f));
    CHECK(player.playing);
    CHECK(player.fadeDuration == doctest::Approx(0.5f));
    world.endFrame();
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].clip == firstGuid);
    CHECK(recorder.events[0].kind == hbn::scene::AnimationEventKind::End);

    REQUIRE(animator.update(world, 0.25f, &error));
    CHECK(animator.stats().transitionsStarted == 1);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(20.0f));

    REQUIRE(animator.update(world, 0.25f, &error));
    CHECK(animator.stats().transitionsCompleted == 1);
    CHECK(animator.stats().endEventsFired == 1);
    CHECK_FALSE(player.playing);
    CHECK(player.time == doctest::Approx(0.5f));
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(30.0f));
    world.endFrame();
    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[1].clip == secondGuid);
    CHECK(recorder.events[1].kind == hbn::scene::AnimationEventKind::End);
#endif
}

TEST_CASE("animator transitions state machine states on a marker") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid firstGuid = clipGuid(0xb1);
    const hbn::asset::AssetGuid secondGuid = clipGuid(0xb2);
    const hbn::PersistentId renderableId = world.commands().create(
        {}, [&world, joint, firstGuid, secondGuid](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {firstGuid, secondGuid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
            hbn::AnimationStateMachine machine;
            hbn::AnimationStateTransition transition;
            transition.from = 0;
            transition.to = 1;
            transition.trigger = hbn::AnimationStateTrigger::Marker;
            transition.marker = hbn::fnv1a64("Hit");
            machine.transitions.push_back(transition);
            world.registry().emplace<hbn::AnimationStateMachine>(entity, std::move(machine));
        });
    world.commands().flush(world.registry());

    const std::vector<std::uint8_t> firstBytes =
        encodeMarkerPositionClip(10.0f, 0.5f, hbn::fnv1a64("Hit"));
    const std::vector<std::uint8_t> secondBytes = encodePositionClip(50.0f);
    const std::span<const std::byte> firstData(
        reinterpret_cast<const std::byte*>(firstBytes.data()), firstBytes.size());
    const std::span<const std::byte> secondData(
        reinterpret_cast<const std::byte*>(secondBytes.data()), secondBytes.size());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    REQUIRE(animator.decodeClip(firstGuid, firstData, &error));
    REQUIRE(animator.decodeClip(secondGuid, secondData, &error));

    REQUIRE(animator.update(world, 0.25f, &error));
    hbn::AnimationPlayer& player =
        world.registry().get<hbn::AnimationPlayer>(world.lookup(renderableId));
    CHECK(animator.stats().stateTransitions == 0);
    CHECK(player.clipIndex == 0);
    CHECK(player.time == doctest::Approx(0.25f));

    REQUIRE(animator.update(world, 0.25f, &error));
    CHECK(animator.stats().stateTransitions == 1);
    CHECK(animator.stats().eventsFired == 1);
    CHECK(player.clipIndex == 1);
    CHECK(player.time == doctest::Approx(0.0f));
    CHECK(player.playing);
    CHECK(world.registry().get<hbn::AnimationStateMachine>(world.lookup(renderableId)).state == 1);

    REQUIRE(animator.update(world, 0.25f, &error));
    CHECK(animator.stats().stateTransitions == 0);
    CHECK(player.clipIndex == 1);
    CHECK(player.time == doctest::Approx(0.25f));
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(50.0f));
#endif
}

TEST_CASE("animator dispatches one end event when a clip finishes") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid guid = clipGuid(0x31);
    const hbn::PersistentId renderableId =
        world.commands().create({}, [&world, joint, guid](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {guid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
        });
    world.commands().flush(world.registry());

    const std::vector<std::uint8_t> bytes = encodePositionClip(10.0f);
    REQUIRE_FALSE(bytes.empty());
    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());

    hbn::scene::AnimatorSystem animator;
    AnimationEventRecorder recorder;
    world.events().sink<hbn::scene::AnimationEvent>().connect<&AnimationEventRecorder::onEvent>(
        recorder);
    std::string error;
    REQUIRE(animator.decodeClip(guid, data, &error));
    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(animator.stats().endEventsFired == 0);
    world.endFrame();
    CHECK(recorder.events.empty());

    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(animator.stats().endEventsFired == 1);
    CHECK_FALSE(world.registry().get<hbn::AnimationPlayer>(world.lookup(renderableId)).playing);
    world.endFrame();
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].entity == world.lookup(renderableId));
    CHECK(recorder.events[0].clip == guid);
    CHECK(recorder.events[0].kind == hbn::scene::AnimationEventKind::End);
    CHECK(recorder.events[0].name == 0);
    CHECK(recorder.events[0].normalizedTime == doctest::Approx(1.0f));
    CHECK(recorder.events[0].time == doctest::Approx(1.0f));

    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(animator.stats().endEventsFired == 0);
    world.endFrame();
    CHECK(recorder.events.size() == 1);
#endif
}
TEST_CASE("animator drives morph weights without a skin binding") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::asset::AssetGuid guid = clipGuid();
    const entt::entity entity = world.registry().create();
    hbn::AnimationPlayer player;
    player.clips = {guid};
    world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
    hbn::MorphWeights morph;
    morph.weights = {0.0f};
    morph.targetNames = {"Shift"};
    world.registry().emplace<hbn::MorphWeights>(entity, std::move(morph));

    anim::BoneLocalClip clip;
    clip.length = 1.0f;
    anim::PropertyChannel property;
    property.path = anim::hashString("Mesh");
    property.attribute = anim::hashString("Shift");
    property.curve.keys = {
        anim::Keyframe{0.0f, 0.0f, 0.0f, 0.0f},
        anim::Keyframe{1.0f, 1.0f, 0.0f, 0.0f},
    };
    clip.properties.push_back(property);
    clip.markers.push_back(anim::EventMarker{0.5f, anim::hashString("MorphPulse")});
    const std::vector<std::uint8_t> bytes = anim::encodeClip(clip);
    REQUIRE_FALSE(bytes.empty());
    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    REQUIRE(animator.decodeClip(guid, data, &error));
    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(error.empty());
    CHECK(animator.stats().animators == 1);
    CHECK(animator.stats().sampled == 1);
    CHECK(animator.stats().bonesWritten == 0);
    CHECK(animator.stats().morphChannelsApplied == 1);
    CHECK(animator.stats().morphWeightsUpdated == 1);
    CHECK(animator.stats().eventsFired == 1);
    CHECK(animator.stats().failed == 0);
    CHECK(world.registry().get<hbn::MorphWeights>(entity).weights[0] == doctest::Approx(0.5f));
    CHECK(world.registry().get<hbn::AnimationPlayer>(entity).time == doctest::Approx(0.5f));
#endif
}
TEST_CASE("animator crossfades morph weights between clips") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::asset::AssetGuid sourceGuid = clipGuid(0x95);
    const hbn::asset::AssetGuid targetGuid = clipGuid(0x96);
    const entt::entity entity = world.registry().create();
    hbn::AnimationPlayer player;
    player.clips = {sourceGuid, targetGuid};
    player.fadeDuration = 1.0f;
    world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
    hbn::MorphWeights morph;
    morph.weights = {0.0f};
    morph.targetNames = {"Shift"};
    world.registry().emplace<hbn::MorphWeights>(entity, std::move(morph));

    const std::vector<std::uint8_t> sourceBytes = encodeMorphClip({{"Shift", 0.0f}});
    const std::vector<std::uint8_t> targetBytes = encodeMorphClip({{"Shift", 1.0f}});
    const std::span<const std::byte> sourceData(
        reinterpret_cast<const std::byte*>(sourceBytes.data()), sourceBytes.size());
    const std::span<const std::byte> targetData(
        reinterpret_cast<const std::byte*>(targetBytes.data()), targetBytes.size());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    REQUIRE(animator.decodeClip(sourceGuid, sourceData, &error));
    REQUIRE(animator.decodeClip(targetGuid, targetData, &error));
    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(error.empty());
    CHECK(world.registry().get<hbn::MorphWeights>(entity).weights[0] == doctest::Approx(0.0f));

    hbn::AnimationPlayer& livePlayer = world.registry().get<hbn::AnimationPlayer>(entity);
    livePlayer.clipIndex = 1;
    livePlayer.time = 0.0f;
    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(error.empty());
    CHECK(animator.stats().transitionsStarted == 1);
    CHECK(animator.stats().morphChannelsApplied == 2);
    CHECK(animator.stats().morphWeightsUpdated == 1);
    CHECK(animator.stats().failed == 0);
    CHECK(world.registry().get<hbn::MorphWeights>(entity).weights[0] == doctest::Approx(0.5f));

    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(animator.stats().transitionsCompleted == 1);
    CHECK(animator.stats().failed == 0);
    CHECK(world.registry().get<hbn::MorphWeights>(entity).weights[0] == doctest::Approx(1.0f));
#endif
}

TEST_CASE("animator blends morph weights from multiple layers") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::asset::AssetGuid baseGuid = clipGuid(0xa1);
    const hbn::asset::AssetGuid overrideGuid = clipGuid(0xa2);
    const hbn::asset::AssetGuid additiveGuid = clipGuid(0xa3);
    const entt::entity entity = world.registry().create();
    hbn::AnimationPlayer player;
    player.clips = {baseGuid, overrideGuid, additiveGuid};
    hbn::AnimationLayer overrideLayer;
    overrideLayer.clipIndex = 1;
    overrideLayer.weight = 0.5f;
    hbn::AnimationLayer additiveLayer;
    additiveLayer.clipIndex = 2;
    additiveLayer.weight = 0.5f;
    additiveLayer.additive = true;
    player.layers = {overrideLayer, additiveLayer};
    world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
    hbn::MorphWeights morph;
    morph.weights = {0.0f};
    morph.targetNames = {"Shift"};
    world.registry().emplace<hbn::MorphWeights>(entity, std::move(morph));

    const std::vector<std::uint8_t> baseBytes = encodeMorphClip({{"Shift", 0.2f}});
    const std::vector<std::uint8_t> overrideBytes = encodeMorphClip({{"Shift", 0.8f}});
    const std::vector<std::uint8_t> additiveBytes = encodeMorphClip({{"Shift", 0.4f}});
    const std::span<const std::byte> baseData(reinterpret_cast<const std::byte*>(baseBytes.data()),
                                              baseBytes.size());
    const std::span<const std::byte> overrideData(
        reinterpret_cast<const std::byte*>(overrideBytes.data()), overrideBytes.size());
    const std::span<const std::byte> additiveData(
        reinterpret_cast<const std::byte*>(additiveBytes.data()), additiveBytes.size());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    REQUIRE(animator.decodeClip(baseGuid, baseData, &error));
    REQUIRE(animator.decodeClip(overrideGuid, overrideData, &error));
    REQUIRE(animator.decodeClip(additiveGuid, additiveData, &error));
    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(error.empty());
    CHECK(animator.stats().layersSampled == 2);
    CHECK(animator.stats().morphChannelsApplied == 3);
    CHECK(animator.stats().morphWeightsUpdated == 1);
    CHECK(animator.stats().failed == 0);
    CHECK(world.registry().get<hbn::MorphWeights>(entity).weights[0] == doctest::Approx(0.7f));

    hbn::AnimationPlayer& livePlayer = world.registry().get<hbn::AnimationPlayer>(entity);
    livePlayer.layers[0].weight = 0.0f;
    livePlayer.layers[1].weight = 0.0f;
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(animator.stats().layersSampled == 0);
    CHECK(animator.stats().morphChannelsApplied == 1);
    CHECK(world.registry().get<hbn::MorphWeights>(entity).weights[0] == doctest::Approx(0.2f));
#endif
}

TEST_CASE("animator rebinds morph weights when target names change") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::asset::AssetGuid guid = clipGuid(0xb1);
    const entt::entity entity = world.registry().create();
    hbn::AnimationPlayer player;
    player.clips = {guid};
    world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
    hbn::MorphWeights morph;
    morph.weights = {0.0f, 0.0f};
    morph.targetNames = {"Shift", "Twist"};
    world.registry().emplace<hbn::MorphWeights>(entity, std::move(morph));

    const std::vector<std::uint8_t> bytes = encodeMorphClip({{"Shift", 0.25f}, {"Twist", 0.75f}});
    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());
    hbn::scene::AnimatorSystem animator;
    std::string error;
    REQUIRE(animator.decodeClip(guid, data, &error));
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(error.empty());
    CHECK(animator.stats().morphChannelsApplied == 2);
    hbn::MorphWeights& liveMorph = world.registry().get<hbn::MorphWeights>(entity);
    CHECK(liveMorph.weights[0] == doctest::Approx(0.25f));
    CHECK(liveMorph.weights[1] == doctest::Approx(0.75f));

    liveMorph.weights = {0.4f, 0.0f, 0.0f};
    liveMorph.targetNames = {"Extra", "Shift", "Twist"};
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(animator.stats().morphChannelsApplied == 2);
    CHECK(liveMorph.weights[0] == doctest::Approx(0.4f));
    CHECK(liveMorph.weights[1] == doctest::Approx(0.25f));
    CHECK(liveMorph.weights[2] == doctest::Approx(0.75f));

    liveMorph.weights = {0.0f, 0.0f, 0.0f};
    liveMorph.targetNames = {"Twist", "Extra", "Shift"};
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(animator.stats().morphChannelsApplied == 2);
    CHECK(liveMorph.weights[0] == doctest::Approx(0.75f));
    CHECK(liveMorph.weights[1] == doctest::Approx(0.0f));
    CHECK(liveMorph.weights[2] == doctest::Approx(0.25f));
#endif
}
TEST_CASE("animator reports missing clips and rejects invalid skeletons") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    hbn::asset::AssetGuid missingGuid;
    missingGuid.bytes[0] = 0x11;
    missingGuid.bytes[15] = 0x5a;

    world.commands().create({}, [&world, joint, missingGuid](const entt::entity entity) {
        hbn::SkinBinding binding;
        binding.joints = {joint};
        binding.inverseBindMatrices = {hbn::Mat4::identity()};
        world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
        hbn::AnimationPlayer player;
        player.clips = {missingGuid};
        world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
    });
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    REQUIRE(animator.update(world, 0.1f, &error));
    CHECK(animator.stats().animators == 1);
    CHECK(animator.stats().missingClips == 1);
    CHECK(animator.stats().sampled == 0);

    hbn::SkinBinding invalid;
    hbn::animation::Skeleton skeleton;
    CHECK_FALSE(hbn::scene::buildSkeleton(world, invalid, skeleton, &error));
    CHECK_FALSE(error.empty());

    invalid.joints = {joint};
    CHECK_FALSE(hbn::scene::buildSkeleton(world, invalid, skeleton, &error));
#endif
}

TEST_CASE("animator keeps root motion continuous across loop boundaries") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid guid = clipGuid(0x92);

    const hbn::PersistentId renderableId =
        world.commands().create({}, [&world, joint, guid](const entt::entity entity) {
            hbn::LocalTransform owner;
            world.registry().emplace<hbn::LocalTransform>(entity, owner);
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {guid};
            player.applyRootMotion = true;
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
        });
    world.commands().flush(world.registry());

    anim::Skeleton source;
    REQUIRE(source.addBone(anim::hashString("Root"), -1, anim::Transform::identity()) >= 0);
    anim::BoneLocalClip clip;
    clip.length = 1.0f;
    clip.looping = true;
    anim::BoneChannel channel;
    channel.boneIndex = 0;
    channel.hasPosition = 1;
    channel.position[0].keys = {
        anim::Keyframe{0.0f, 0.0f, 0.0f, 10.0f},
        anim::Keyframe{1.0f, 10.0f, 10.0f, 0.0f},
    };
    clip.channels.push_back(channel);
    const std::vector<std::uint8_t> bytes = anim::encodeClip(clip);
    REQUIRE_FALSE(bytes.empty());
    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    REQUIRE(animator.decodeClip(guid, data, &error));
    const auto position = [&world, renderableId]() {
        return world.registry().get<hbn::LocalTransform>(world.lookup(renderableId)).position.x;
    };

    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(position() == doctest::Approx(0.0f));

    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(position() == doctest::Approx(5.0f));
    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(position() == doctest::Approx(10.0f));
    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(position() == doctest::Approx(15.0f));

    REQUIRE(animator.update(world, 2.5f, &error));
    CHECK(position() == doctest::Approx(40.0f));
    CHECK(animator.stats().rootMotionApplied == 1);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(0.0f));

    const entt::entity renderable = world.lookup(renderableId);
    world.registry().get<hbn::AnimationPlayer>(renderable).applyRootMotion = false;
    const float beforeDisable = position();
    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(position() == doctest::Approx(beforeDisable));
    CHECK(animator.stats().rootMotionApplied == 0);
#endif
}

TEST_CASE("animator keeps reverse root motion continuous across loop boundaries") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid guid = clipGuid(0x93);

    const hbn::PersistentId renderableId =
        world.commands().create({}, [&world, joint, guid](const entt::entity entity) {
            hbn::LocalTransform owner;
            world.registry().emplace<hbn::LocalTransform>(entity, owner);
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {guid};
            player.applyRootMotion = true;
            player.speed = -1.0f;
            player.time = 0.5f;
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
        });
    world.commands().flush(world.registry());

    anim::Skeleton source;
    REQUIRE(source.addBone(anim::hashString("Root"), -1, anim::Transform::identity()) >= 0);
    anim::BoneLocalClip clip;
    clip.length = 1.0f;
    clip.looping = true;
    anim::BoneChannel channel;
    channel.boneIndex = 0;
    channel.hasPosition = 1;
    channel.position[0].keys = {
        anim::Keyframe{0.0f, 0.0f, 0.0f, 10.0f},
        anim::Keyframe{1.0f, 10.0f, 10.0f, 0.0f},
    };
    clip.channels.push_back(channel);
    const std::vector<std::uint8_t> bytes = anim::encodeClip(clip);
    REQUIRE_FALSE(bytes.empty());
    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    REQUIRE(animator.decodeClip(guid, data, &error));
    const auto position = [&world, renderableId]() {
        return world.registry().get<hbn::LocalTransform>(world.lookup(renderableId)).position.x;
    };

    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(position() == doctest::Approx(0.0f));
    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(position() == doctest::Approx(-5.0f));
    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(position() == doctest::Approx(-10.0f));
    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(position() == doctest::Approx(-15.0f));

    REQUIRE(animator.update(world, 2.5f, &error));
    CHECK(position() == doctest::Approx(-40.0f));
    CHECK(animator.stats().rootMotionApplied == 1);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(0.0f));
#endif
}

TEST_CASE("animator applies root motion from the root bone") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid guid = clipGuid();

    const hbn::PersistentId renderableId =
        world.commands().create({}, [&world, joint, guid](const entt::entity entity) {
            hbn::LocalTransform owner;
            world.registry().emplace<hbn::LocalTransform>(entity, owner);
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {guid};
            player.applyRootMotion = true;
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
        });
    world.commands().flush(world.registry());

    anim::Skeleton source;
    REQUIRE(source.addBone(anim::hashString("Root"), -1, anim::Transform::identity()) >= 0);
    anim::BoneLocalClip clip;
    clip.length = 1.0f;
    anim::BoneChannel channel;
    channel.boneIndex = 0;
    channel.hasPosition = 1;
    channel.position[0].keys = {
        anim::Keyframe{0.0f, 0.0f, 0.0f, 10.0f},
        anim::Keyframe{1.0f, 10.0f, 10.0f, 0.0f},
    };
    clip.channels.push_back(channel);
    const std::vector<std::uint8_t> bytes = anim::encodeClip(clip);
    REQUIRE_FALSE(bytes.empty());
    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    REQUIRE(animator.decodeClip(guid, data, &error));
    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(animator.stats().rootMotionApplied == 0);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(renderableId)).position.x ==
          doctest::Approx(0.0f));

    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(animator.stats().rootMotionApplied == 1);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(renderableId)).position.x ==
          doctest::Approx(5.0f));
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(0.0f));
#endif
}
