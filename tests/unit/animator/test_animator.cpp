#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <chrono>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <hbn/core/ids.hpp>
#include <hbn/scene/animator.hpp>
#include <hbn/scene/animator_controller.hpp>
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

hbn::Quat multiply(const hbn::Quat& lhs, const hbn::Quat& rhs) {
    return hbn::Quat{lhs.w * rhs.x + lhs.x * rhs.w + lhs.y * rhs.z - lhs.z * rhs.y,
                     lhs.w * rhs.y - lhs.x * rhs.z + lhs.y * rhs.w + lhs.z * rhs.x,
                     lhs.w * rhs.z + lhs.x * rhs.y - lhs.y * rhs.x + lhs.z * rhs.w,
                     lhs.w * rhs.w - lhs.x * rhs.x - lhs.y * rhs.y - lhs.z * rhs.z};
}

hbn::Vec3 rotate(const hbn::Quat& rotation, const hbn::Vec3& value) {
    const hbn::Vec3 u{rotation.x, rotation.y, rotation.z};
    const hbn::Vec3 uv{u.y * value.z - u.z * value.y, u.z * value.x - u.x * value.z,
                       u.x * value.y - u.y * value.x};
    const hbn::Vec3 uuv{u.y * uv.z - u.z * uv.y, u.z * uv.x - u.x * uv.z, u.x * uv.y - u.y * uv.x};
    return hbn::Vec3{value.x + 2.0f * (rotation.w * uv.x + uuv.x),
                     value.y + 2.0f * (rotation.w * uv.y + uuv.y),
                     value.z + 2.0f * (rotation.w * uv.z + uuv.z)};
}

#if defined(HBN_HAS_ANIM)
std::vector<std::uint8_t> encodePositionClip(const float x, const float length = 1.0f,
                                             const bool looping = false) {
    anim::BoneLocalClip clip;
    clip.length = length;
    clip.looping = looping;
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
                                                   const float length = 1.0f,
                                                   const bool looping = false) {
    anim::BoneLocalClip clip;
    clip.length = length;
    clip.looping = looping;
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

std::vector<std::uint8_t> encodeMovingPositionClip(const float startX, const float endX,
                                                   const float length = 1.0f,
                                                   const bool looping = false) {
    anim::BoneLocalClip clip;
    clip.length = length;
    clip.looping = looping;
    anim::BoneChannel channel;
    channel.boneIndex = 0;
    channel.hasPosition = 1;
    channel.position[0].keys = {
        anim::Keyframe{0.0f, startX, 0.0f, 0.0f},
        anim::Keyframe{length, endX, 0.0f, 0.0f},
    };
    clip.channels.push_back(channel);
    return anim::encodeClip(clip);
}

std::vector<std::uint8_t> encodeMorphRampClip(const char* name, const float startValue,
                                              const float endValue, const float length = 1.0f,
                                              const bool looping = true) {
    anim::BoneLocalClip clip;
    clip.length = length;
    clip.looping = looping;
    anim::PropertyChannel property;
    property.path = anim::hashString("Mesh");
    property.attribute = anim::hashString(name);
    property.curve.keys = {
        anim::Keyframe{0.0f, startValue, 0.0f, 0.0f},
        anim::Keyframe{length, endValue, 0.0f, 0.0f},
    };
    clip.properties.push_back(property);
    return anim::encodeClip(clip);
}

std::vector<std::uint8_t> encodeMorphPoseClip(const char* name, const float morphValue,
                                              const float positionX, const float length = 1.0f,
                                              const bool looping = true) {
    anim::BoneLocalClip clip;
    clip.length = length;
    clip.looping = looping;
    anim::BoneChannel channel;
    channel.boneIndex = 0;
    channel.hasPosition = 1;
    channel.position[0].keys = {
        anim::Keyframe{0.0f, positionX, 0.0f, 0.0f},
        anim::Keyframe{length, positionX, 0.0f, 0.0f},
    };
    clip.channels.push_back(channel);
    anim::PropertyChannel property;
    property.path = anim::hashString("Mesh");
    property.attribute = anim::hashString(name);
    property.curve.keys = {
        anim::Keyframe{0.0f, morphValue, 0.0f, 0.0f},
        anim::Keyframe{length, morphValue, 0.0f, 0.0f},
    };
    clip.properties.push_back(property);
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

struct JointWorld {
    hbn::Vec3 position{};
    hbn::Quat rotation{};
};

JointWorld jointWorld(hbn::World& world, const entt::entity entity) {
    const hbn::LocalTransform* transform = world.registry().try_get<hbn::LocalTransform>(entity);
    if (transform == nullptr) {
        return {};
    }
    const hbn::Parent* parent = world.registry().try_get<hbn::Parent>(entity);
    if (parent == nullptr || parent->value == entt::null) {
        return JointWorld{transform->position, transform->rotation};
    }
    const JointWorld parentWorld = jointWorld(world, parent->value);
    const hbn::Vec3 offset = rotate(parentWorld.rotation, transform->position);
    return JointWorld{hbn::Vec3{parentWorld.position.x + offset.x,
                                parentWorld.position.y + offset.y,
                                parentWorld.position.z + offset.z},
                      multiply(parentWorld.rotation, transform->rotation)};
}

struct TestGroundQuery : hbn::scene::AnimationGroundQuery {
    hbn::scene::AnimationGroundHit result{};
    mutable std::size_t calls = 0;

    bool raycast(hbn::Vec3, hbn::Vec3, float, std::uint32_t, hbn::PersistentId,
                 hbn::scene::AnimationGroundHit* hit) const override {
        ++calls;
        if (hit != nullptr) {
            *hit = result;
        }
        return result.hit;
    }
};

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

TEST_CASE("animator installs an async decoded clip on update") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid guid = clipGuid(0x65);
    const hbn::PersistentId entityId =
        world.commands().create({}, [&world, &guid, joint](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {guid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
        });
    world.commands().flush(world.registry());
    REQUIRE(world.registry().valid(world.lookup(entityId)));

    const std::vector<std::uint8_t> source = encodeMorphPoseClip("Async", 0.0f, 3.0f);
    std::vector<std::byte> bytes(source.size());
    for (std::size_t index = 0; index < source.size(); ++index) {
        bytes[index] = std::byte{source[index]};
    }

    hbn::scene::AnimatorSystem animator;
    animator.setDecodeWorkerCount(2);
    CHECK(animator.decodeWorkerCount() == 2);
    std::string error;
    REQUIRE(animator.decodeClipAsync(guid, std::move(bytes), &error));
    CHECK(error.empty());

    bool sampled = false;
    for (int attempt = 0; attempt < 200 && !sampled; ++attempt) {
        REQUIRE(animator.update(world, 0.0f, &error));
        sampled = animator.stats().sampled > 0;
        if (!sampled) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    REQUIRE(sampled);
    CHECK(error.empty());
    CHECK(animator.stats().residentClips == 1);
    CHECK(animator.stats().decodeMs >= 0.0);
#endif
}

TEST_CASE("animator caps async clip installs per update") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    std::vector<hbn::asset::AssetGuid> guids;
    for (std::uint8_t index = 0; index < 4; ++index) {
        const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
        const hbn::asset::AssetGuid guid = clipGuid(static_cast<std::uint8_t>(0x70 + index));
        guids.push_back(guid);
        world.commands().create({}, [&world, joint, guid](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {guid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
        });
    }
    world.commands().flush(world.registry());

    const std::vector<std::uint8_t> source = encodeMorphPoseClip("Budget", 0.0f, 1.0f);
    hbn::scene::AnimatorSystem animator;
    animator.setDecodeBudget(1);
    CHECK(animator.decodeBudget() == 1);
    std::string error;
    for (const hbn::asset::AssetGuid& guid : guids) {
        std::vector<std::byte> bytes(source.size());
        for (std::size_t index = 0; index < source.size(); ++index) {
            bytes[index] = std::byte{source[index]};
        }
        REQUIRE(animator.decodeClipAsync(guid, std::move(bytes), &error));
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(250));
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(animator.stats().decodeBudgetSkipped > 0);
    CHECK(animator.stats().sampled == 1);
    CHECK(animator.stats().residentClips == 1);

    for (int update = 0; update < 8 && animator.stats().residentClips < guids.size(); ++update) {
        REQUIRE(animator.update(world, 0.0f, &error));
    }
    CHECK(error.empty());
    CHECK(animator.stats().residentClips == guids.size());
    CHECK(animator.stats().sampled == guids.size());
#endif
}

TEST_CASE("animator keeps clips referenced by players resident") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid firstGuid = clipGuid(0x63);
    const hbn::asset::AssetGuid secondGuid = clipGuid(0x64);
    const hbn::PersistentId entityId = world.commands().create(
        {}, [&world, &firstGuid, &secondGuid, joint](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {firstGuid, secondGuid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
        });
    world.commands().flush(world.registry());
    REQUIRE(world.registry().valid(world.lookup(entityId)));

    const std::vector<std::uint8_t> firstBytes = encodeMorphPoseClip("First", 0.0f, 0.0f);
    const std::vector<std::uint8_t> secondBytes = encodeMorphPoseClip("Second", 1.0f, 0.0f);
    const std::span<const std::byte> firstData(
        reinterpret_cast<const std::byte*>(firstBytes.data()), firstBytes.size());
    const std::span<const std::byte> secondData(
        reinterpret_cast<const std::byte*>(secondBytes.data()), secondBytes.size());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    REQUIRE(animator.decodeClip(firstGuid, firstData, &error));
    REQUIRE(animator.decodeClip(secondGuid, secondData, &error));
    animator.setClipCacheBudget(0, 1);
    REQUIRE(animator.update(world, 0.1f, &error));
    CHECK(error.empty());
    CHECK(animator.stats().residentClips == 2);
    CHECK(animator.stats().evictedClips == 0);
    CHECK(animator.stats().streamingBytes > 0);
#endif
}

TEST_CASE("animator evicts idle clips to honor the cache budget") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid firstGuid = clipGuid(0x61);
    const hbn::asset::AssetGuid secondGuid = clipGuid(0x62);
    const hbn::PersistentId entityId =
        world.commands().create({}, [&world, &firstGuid, joint](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {firstGuid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
        });
    world.commands().flush(world.registry());
    REQUIRE(world.registry().valid(world.lookup(entityId)));

    const std::vector<std::uint8_t> firstBytes = encodeMorphPoseClip("First", 0.0f, 0.0f);
    const std::vector<std::uint8_t> secondBytes = encodeMorphPoseClip("Second", 1.0f, 0.0f);
    const std::span<const std::byte> firstData(
        reinterpret_cast<const std::byte*>(firstBytes.data()), firstBytes.size());
    const std::span<const std::byte> secondData(
        reinterpret_cast<const std::byte*>(secondBytes.data()), secondBytes.size());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    REQUIRE(animator.decodeClip(firstGuid, firstData, &error));
    REQUIRE(animator.decodeClip(secondGuid, secondData, &error));
    animator.setClipCacheBudget(0, 1);
    REQUIRE(animator.update(world, 0.1f, &error));
    CHECK(error.empty());
    CHECK(animator.stats().residentClips == 1);
    CHECK(animator.stats().evictedClips == 1);
    CHECK(animator.stats().streamingBytes > 0);

    REQUIRE(animator.update(world, 0.1f, &error));
    CHECK(animator.stats().residentClips == 1);
    CHECK(animator.stats().evictedClips == 0);
#endif
}

TEST_CASE("animator refreshes cached clips when the asset changes") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid guid = clipGuid(0x31);
    const hbn::PersistentId entityId =
        world.commands().create({}, [&world, &guid, joint](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {guid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
        });
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    const auto decode = [&animator, &guid, &error](const float x) {
        const std::vector<std::uint8_t> bytes = encodePositionClip(x);
        const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                              bytes.size());
        REQUIRE(animator.decodeClip(guid, data, &error));
    };
    const auto localX = [&world, joint]() {
        return world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x;
    };

    decode(2.0f);
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(localX() == doctest::Approx(2.0f));

    decode(7.0f);
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(localX() == doctest::Approx(7.0f));

    animator.clearClips();
    decode(9.0f);
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(localX() == doctest::Approx(9.0f));
    CHECK(world.registry().valid(world.lookup(entityId)));
#endif
}

TEST_CASE("animator blends a 1D blend tree") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid firstGuid = clipGuid(0x41);
    const hbn::asset::AssetGuid secondGuid = clipGuid(0x42);
    const hbn::PersistentId entityId = world.commands().create(
        {}, [&world, &firstGuid, &secondGuid, joint](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {firstGuid, secondGuid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
            hbn::AnimationBlendTree tree;
            tree.enabled = true;
            tree.parameterX = 0.5f;
            tree.samples = {{0, 0.0f, 0.0f}, {1, 1.0f, 0.0f}};
            world.registry().emplace<hbn::AnimationBlendTree>(entity, std::move(tree));
        });
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    const auto decode = [&animator, &error](const hbn::asset::AssetGuid& guid, const float x) {
        const std::vector<std::uint8_t> bytes = encodePositionClip(x, 1.0f, true);
        const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                              bytes.size());
        REQUIRE(animator.decodeClip(guid, data, &error));
    };
    decode(firstGuid, 0.0f);
    decode(secondGuid, 10.0f);

    const auto localX = [&world, joint]() {
        return world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x;
    };
    const entt::entity entity = world.lookup(entityId);
    hbn::AnimationBlendTree* tree = world.registry().try_get<hbn::AnimationBlendTree>(entity);
    REQUIRE(tree != nullptr);

    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(localX() == doctest::Approx(5.0f));
    CHECK(animator.stats().sampled == 1);
    CHECK(animator.stats().bonesWritten == 1);
    CHECK(animator.stats().blendTreeSamples == 2);
    CHECK(animator.stats().failed == 0);

    tree->parameterX = 0.25f;
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(localX() == doctest::Approx(2.5f));

    tree->parameterX = 0.0f;
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(localX() == doctest::Approx(0.0f));

    tree->parameterX = 1.0f;
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(localX() == doctest::Approx(10.0f));

    tree->samples = {{1, 1.0f, 0.0f}, {0, 0.0f, 0.0f}};
    tree->parameterX = 0.5f;
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(localX() == doctest::Approx(5.0f));

    REQUIRE(animator.update(world, 0.25f, &error));
    CHECK(world.registry().get<hbn::AnimationPlayer>(entity).time == doctest::Approx(0.25f));
    CHECK(localX() == doctest::Approx(5.0f));
#endif
}

TEST_CASE("animator blends a directional 2D blend tree") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid rightGuid = clipGuid(0x50);
    const hbn::asset::AssetGuid upGuid = clipGuid(0x51);
    const hbn::asset::AssetGuid leftGuid = clipGuid(0x52);
    const hbn::PersistentId entityId = world.commands().create(
        {}, [&world, &rightGuid, &upGuid, &leftGuid, joint](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {rightGuid, upGuid, leftGuid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
            hbn::AnimationBlendTree tree;
            tree.enabled = true;
            tree.mode = hbn::AnimationBlendMode::Directional2D;
            tree.parameterX = 0.70710678f;
            tree.parameterY = 0.70710678f;
            tree.samples = {{0, 1.0f, 0.0f}, {1, 0.0f, 1.0f}, {2, -1.0f, 0.0f}};
            world.registry().emplace<hbn::AnimationBlendTree>(entity, std::move(tree));
        });
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    const auto decode = [&animator, &error](const hbn::asset::AssetGuid& guid,
                                            const std::vector<std::uint8_t>& bytes) {
        const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                              bytes.size());
        REQUIRE(animator.decodeClip(guid, data, &error));
    };
    decode(rightGuid, encodePositionClip(0.0f, 1.0f, true));
    decode(upGuid, encodePositionClip(10.0f, 1.0f, true));
    decode(leftGuid, encodePositionClip(20.0f, 1.0f, true));

    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(error.empty());
    CHECK(animator.stats().failed == 0);
    CHECK(animator.stats().blendTreeSamples == 2);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(5.0f));

    hbn::AnimationBlendTree* tree =
        world.registry().try_get<hbn::AnimationBlendTree>(world.lookup(entityId));
    REQUIRE(tree != nullptr);
    tree->parameterX = 0.8660254f;
    tree->parameterY = 0.5f;
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(10.0f / 3.0f));
#endif
}

TEST_CASE("animator blends a cartesian 2D blend tree") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid firstGuid = clipGuid(0x53);
    const hbn::asset::AssetGuid secondGuid = clipGuid(0x54);
    const hbn::asset::AssetGuid thirdGuid = clipGuid(0x55);
    const hbn::asset::AssetGuid fourthGuid = clipGuid(0x56);
    const hbn::PersistentId entityId =
        world.commands().create({}, [&world, &firstGuid, &secondGuid, &thirdGuid, &fourthGuid,
                                     joint](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {firstGuid, secondGuid, thirdGuid, fourthGuid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
            hbn::AnimationBlendTree tree;
            tree.enabled = true;
            tree.mode = hbn::AnimationBlendMode::Cartesian2D;
            tree.parameterX = 0.5f;
            tree.parameterY = 0.5f;
            tree.samples = {{0, 0.0f, 0.0f}, {1, 1.0f, 0.0f}, {2, 0.0f, 1.0f}, {3, 1.0f, 1.0f}};
            world.registry().emplace<hbn::AnimationBlendTree>(entity, std::move(tree));
        });
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    const auto decode = [&animator, &error](const hbn::asset::AssetGuid& guid,
                                            const std::vector<std::uint8_t>& bytes) {
        const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                              bytes.size());
        REQUIRE(animator.decodeClip(guid, data, &error));
    };
    decode(firstGuid, encodePositionClip(0.0f, 1.0f, true));
    decode(secondGuid, encodePositionClip(10.0f, 1.0f, true));
    decode(thirdGuid, encodePositionClip(20.0f, 1.0f, true));
    decode(fourthGuid, encodePositionClip(30.0f, 1.0f, true));

    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(error.empty());
    CHECK(animator.stats().failed == 0);
    CHECK(animator.stats().blendTreeSamples == 4);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(15.0f));
#endif
}

TEST_CASE("animator fires blend tree events from the dominant clip") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid firstGuid = clipGuid(0x43);
    const hbn::asset::AssetGuid secondGuid = clipGuid(0x44);
    const hbn::PersistentId entityId = world.commands().create(
        {}, [&world, &firstGuid, &secondGuid, joint](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {firstGuid, secondGuid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
            hbn::AnimationBlendTree tree;
            tree.enabled = true;
            tree.parameterX = 0.0f;
            tree.samples = {{0, 0.0f, 0.0f}, {1, 1.0f, 0.0f}};
            world.registry().emplace<hbn::AnimationBlendTree>(entity, std::move(tree));
        });
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    const std::vector<std::uint8_t> firstBytes =
        encodeMarkerPositionClip(0.0f, 0.5f, hbn::fnv1a64("Hit"), 1.0f, true);
    const std::vector<std::uint8_t> secondBytes = encodePositionClip(10.0f, 1.0f, true);
    const std::span<const std::byte> firstData(
        reinterpret_cast<const std::byte*>(firstBytes.data()), firstBytes.size());
    const std::span<const std::byte> secondData(
        reinterpret_cast<const std::byte*>(secondBytes.data()), secondBytes.size());
    REQUIRE(animator.decodeClip(firstGuid, firstData, &error));
    REQUIRE(animator.decodeClip(secondGuid, secondData, &error));

    AnimationEventRecorder recorder;
    world.events().sink<hbn::scene::AnimationEvent>().connect<&AnimationEventRecorder::onEvent>(
        recorder);
    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(animator.stats().eventsFired == 1);
    CHECK(animator.stats().blendTreeSamples == 1);
    world.endFrame();
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].entity == world.lookup(entityId));
    CHECK(recorder.events[0].name == hbn::fnv1a64("Hit"));
    CHECK(recorder.events[0].normalizedTime == doctest::Approx(0.5f));
#endif
}

TEST_CASE("animator rejects unsupported blend tree combinations") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid firstGuid = clipGuid(0x45);
    const hbn::asset::AssetGuid secondGuid = clipGuid(0x46);
    const hbn::PersistentId entityId = world.commands().create(
        {}, [&world, &firstGuid, &secondGuid, joint](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {firstGuid, secondGuid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
            hbn::AnimationBlendTree tree;
            tree.enabled = true;
            tree.samples = {{0, 0.0f, 0.0f}, {1, 1.0f, 0.0f}};
            world.registry().emplace<hbn::AnimationBlendTree>(entity, std::move(tree));
        });
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    const std::vector<std::uint8_t> firstBytes = encodePositionClip(0.0f, 1.0f, true);
    const std::vector<std::uint8_t> secondBytes = encodePositionClip(10.0f, 1.0f, true);
    const std::span<const std::byte> firstData(
        reinterpret_cast<const std::byte*>(firstBytes.data()), firstBytes.size());
    const std::span<const std::byte> secondData(
        reinterpret_cast<const std::byte*>(secondBytes.data()), secondBytes.size());
    REQUIRE(animator.decodeClip(firstGuid, firstData, &error));
    REQUIRE(animator.decodeClip(secondGuid, secondData, &error));

    const entt::entity entity = world.lookup(entityId);
    hbn::AnimationBlendTree* tree = world.registry().try_get<hbn::AnimationBlendTree>(entity);
    REQUIRE(tree != nullptr);
    tree->synchronizePhase = false;
    CHECK_FALSE(animator.update(world, 0.0f, &error));
    CHECK(animator.stats().failed == 1);
    CHECK(error.find("synchronized") != std::string::npos);

    tree->synchronizePhase = true;

    hbn::AnimationStateMachine machine;
    machine.enabled = true;
    world.registry().emplace<hbn::AnimationStateMachine>(entity, machine);
    CHECK_FALSE(animator.update(world, 0.0f, &error));
    CHECK(animator.stats().failed == 1);
    CHECK(error.find("state machine") != std::string::npos);
#endif
}

TEST_CASE("animator blends a 1D blend tree with layers") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid firstGuid = clipGuid(0x47);
    const hbn::asset::AssetGuid secondGuid = clipGuid(0x48);
    const hbn::asset::AssetGuid layerGuid = clipGuid(0x49);
    const hbn::PersistentId entityId = world.commands().create(
        {}, [&world, &firstGuid, &secondGuid, &layerGuid, joint](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {firstGuid, secondGuid, layerGuid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
            hbn::AnimationBlendTree tree;
            tree.enabled = true;
            tree.parameterX = 0.5f;
            tree.samples = {{0, 0.0f, 0.0f}, {1, 1.0f, 0.0f}};
            world.registry().emplace<hbn::AnimationBlendTree>(entity, std::move(tree));
        });
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    const auto decode = [&animator, &error](const hbn::asset::AssetGuid& guid, const float x) {
        const std::vector<std::uint8_t> bytes = encodePositionClip(x, 1.0f, true);
        const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                              bytes.size());
        REQUIRE(animator.decodeClip(guid, data, &error));
    };
    decode(firstGuid, 0.0f);
    decode(secondGuid, 10.0f);
    decode(layerGuid, 20.0f);

    const entt::entity entity = world.lookup(entityId);
    hbn::AnimationPlayer& player = world.registry().get<hbn::AnimationPlayer>(entity);
    hbn::AnimationLayer layer;
    layer.clipIndex = 2;
    layer.speed = 0.0f;
    layer.weight = 1.0f;
    layer.targetWeight = 1.0f;
    player.layers.push_back(layer);

    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(20.0f));
    CHECK(animator.stats().blendTreeSamples == 2);
    CHECK(animator.stats().layersSampled == 1);
    CHECK(animator.stats().layerBonesBlended == 1);
    CHECK(animator.stats().failed == 0);
#endif
}

TEST_CASE("animator evaluates graph layers with independent time weight and masks") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid baseGuid = clipGuid(0x70);
    const hbn::asset::AssetGuid upperGuid = clipGuid(0x71);
    const hbn::PersistentId entityId = world.commands().create(
        {}, [&world, &baseGuid, &upperGuid, joint](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {baseGuid, upperGuid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));

            hbn::AnimationStateMachine machine;
            machine.enabled = true;
            machine.state = 1;
            world.registry().emplace<hbn::AnimationStateMachine>(entity, machine);

            hbn::AnimationBlendTree legacyTree;
            legacyTree.enabled = true;
            legacyTree.samples = {{0, 0.0f, 0.0f}};
            world.registry().emplace<hbn::AnimationBlendTree>(entity, std::move(legacyTree));

            hbn::AnimationGraph graph;
            graph.enabled = true;
            hbn::AnimationGraphLayer base;
            base.name = "Base";
            hbn::AnimationGraphState baseState;
            baseState.name = "idle";
            baseState.clipIndex = 0;
            baseState.loop = true;
            base.states.push_back(baseState);
            graph.layers.push_back(base);

            hbn::AnimationGraphLayer upper;
            upper.name = "Upper";
            upper.weight = 0.5F;
            upper.targetWeight = 0.5F;
            upper.boneMask = {0.5F};
            hbn::AnimationGraphState upperState;
            upperState.name = "wave";
            upperState.clipIndex = 1;
            upperState.speed = 2.0F;
            upperState.loop = true;
            upper.states.push_back(upperState);
            graph.layers.push_back(std::move(upper));
            world.registry().emplace<hbn::AnimationGraph>(entity, std::move(graph));
        });
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    const auto decode = [&animator, &error](const hbn::asset::AssetGuid& guid, const float x) {
        const std::vector<std::uint8_t> bytes = encodePositionClip(x, 1.0f, true);
        const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                              bytes.size());
        REQUIRE(animator.decodeClip(guid, data, &error));
    };
    decode(baseGuid, 10.0F);
    decode(upperGuid, 20.0F);

    REQUIRE(animator.update(world, 0.0F, &error));
    CHECK(error.empty());
    CHECK(animator.stats().failed == 0);
    CHECK(animator.stats().layersSampled == 2);
    CHECK(animator.stats().layerBonesBlended == 1);
    const entt::entity entity = world.lookup(entityId);
    hbn::AnimationGraph& graph = world.registry().get<hbn::AnimationGraph>(entity);
    hbn::AnimationPlayer& player = world.registry().get<hbn::AnimationPlayer>(entity);
    CHECK(player.clipIndex == 0);
    CHECK(player.time == doctest::Approx(0.0F));
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(12.5F));

    REQUIRE(animator.update(world, 0.25F, &error));
    CHECK(error.empty());
    CHECK(player.time == doctest::Approx(0.25F));
    CHECK(graph.layers[0].time == doctest::Approx(0.25F));
    CHECK(graph.layers[1].time == doctest::Approx(0.5F));

    graph.layers[1].weight = 0.0F;
    graph.layers[1].targetWeight = 1.0F;
    graph.layers[1].fadeSpeed = 4.0F;
    REQUIRE(animator.update(world, 0.25F, &error));
    CHECK(error.empty());
    CHECK(graph.layers[1].weight == doctest::Approx(1.0F));
    CHECK(animator.stats().layerWeightFades == 1);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(15.0F));

    graph.layers[1].additive = true;
    REQUIRE(animator.update(world, 0.0F, &error));
    CHECK(error.empty());
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(20.0F));
#endif
}

TEST_CASE("animator evaluates graph parameters any state exit time and phase sync") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid idleGuid = clipGuid(0x72);
    const hbn::asset::AssetGuid runGuid = clipGuid(0x73);
    const hbn::asset::AssetGuid jumpGuid = clipGuid(0x74);
    const hbn::PersistentId entityId = world.commands().create(
        {}, [&world, &idleGuid, &runGuid, &jumpGuid, joint](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {idleGuid, runGuid, jumpGuid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));

            hbn::AnimationGraph graph;
            graph.enabled = true;
            graph.parameters = {
                hbn::AnimationParameter{"speed", hbn::AnimationParameterType::Float, 0.0F, false},
                hbn::AnimationParameter{"jump", hbn::AnimationParameterType::Trigger, 0.0F,
                                        false},
            };
            hbn::AnimationGraphLayer layer;
            layer.name = "Base";
            hbn::AnimationGraphState idle;
            idle.name = "idle";
            idle.clipIndex = 0;
            hbn::AnimationGraphState run;
            run.name = "run";
            run.clipIndex = 1;
            hbn::AnimationGraphState jump;
            jump.name = "jump";
            jump.clipIndex = 2;
            layer.states = {idle, run, jump};
            hbn::AnimationGraphTransition toRun;
            toRun.fromState = 0;
            toRun.toState = 1;
            toRun.synchronizePhase = true;
            toRun.conditions = {
                hbn::AnimationTransitionCondition{0, hbn::AnimationConditionOp::Greater, 0.5F}};
            hbn::AnimationGraphTransition toIdle;
            toIdle.fromState = 1;
            toIdle.toState = 0;
            toIdle.conditions = {
                hbn::AnimationTransitionCondition{0, hbn::AnimationConditionOp::Less, 0.5F}};
            hbn::AnimationGraphTransition toJump;
            toJump.fromState = -1;
            toJump.toState = 2;
            toJump.synchronizePhase = true;
            toJump.conditions = {
                hbn::AnimationTransitionCondition{1, hbn::AnimationConditionOp::Trigger, 0.0F}};
            hbn::AnimationGraphTransition exitJump;
            exitJump.fromState = 2;
            exitJump.toState = 0;
            exitJump.hasExitTime = true;
            exitJump.exitTime = 0.75F;
            layer.transitions = {toRun, toIdle, toJump, exitJump};
            graph.layers.push_back(std::move(layer));
            world.registry().emplace<hbn::AnimationGraph>(entity, std::move(graph));
        });
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    const auto decode = [&animator, &error](const hbn::asset::AssetGuid& guid, const float x) {
        const std::vector<std::uint8_t> bytes = encodePositionClip(x, 1.0f, true);
        const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                              bytes.size());
        REQUIRE(animator.decodeClip(guid, data, &error));
    };
    decode(idleGuid, 10.0F);
    decode(runGuid, 20.0F);
    decode(jumpGuid, 30.0F);

    REQUIRE(animator.update(world, 0.1F, &error));
    const entt::entity entity = world.lookup(entityId);
    hbn::AnimationGraph& graph = world.registry().get<hbn::AnimationGraph>(entity);
    hbn::AnimationPlayer& player = world.registry().get<hbn::AnimationPlayer>(entity);
    REQUIRE(graph.parameterValues.size() == 2);
    CHECK(graph.layers[0].currentState == 0);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(10.0F));

    graph.parameterValues[0] = 1.0F;
    REQUIRE(animator.update(world, 0.25F, &error));
    CHECK(error.empty());
    CHECK(graph.layers[0].currentState == 1);
    CHECK(player.clipIndex == 1);
    CHECK(player.time == doctest::Approx(0.35F));
    CHECK(graph.layers[0].time == doctest::Approx(0.35F));
    CHECK(animator.stats().stateTransitions == 1);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(20.0F));

    graph.parameterValues[1] = 1.0F;
    REQUIRE(animator.update(world, 0.25F, &error));
    CHECK(error.empty());
    CHECK(graph.layers[0].currentState == 2);
    CHECK(graph.parameterValues[1] == doctest::Approx(0.0F));
    CHECK(graph.layers[0].time == doctest::Approx(0.6F));
    CHECK(animator.stats().stateTransitions == 1);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(30.0F));

    REQUIRE(animator.update(world, 0.1F, &error));
    CHECK(graph.layers[0].currentState == 2);
    REQUIRE(animator.update(world, 0.1F, &error));
    CHECK(error.empty());
    CHECK(graph.layers[0].currentState == 0);
    CHECK(graph.layers[0].time == doctest::Approx(0.0F));
    CHECK(animator.stats().stateTransitions == 1);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(10.0F));
#endif
}

TEST_CASE("animator evaluates graph state blend trees with parameters") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid baseGuid = clipGuid(0x75);
    const hbn::asset::AssetGuid slowGuid = clipGuid(0x76);
    const hbn::asset::AssetGuid fastGuid = clipGuid(0x77);
    const hbn::PersistentId entityId = world.commands().create(
        {}, [&world, &baseGuid, &slowGuid, &fastGuid, joint](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {baseGuid, slowGuid, fastGuid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));

            hbn::AnimationGraph graph;
            graph.enabled = true;
            graph.parameters = {
                hbn::AnimationParameter{"speed", hbn::AnimationParameterType::Float, 0.0F, false}};
            hbn::AnimationGraphLayer base;
            base.name = "Base";
            hbn::AnimationGraphState idle;
            idle.name = "idle";
            idle.clipIndex = 0;
            base.states.push_back(idle);
            graph.layers.push_back(base);

            hbn::AnimationGraphLayer upper;
            upper.name = "Locomotion";
            hbn::AnimationGraphState locomotion;
            locomotion.name = "locomotion";
            locomotion.useBlendTree = true;
            locomotion.blendMode = hbn::AnimationBlendMode::Linear1D;
            locomotion.blendParameterX = 0;
            locomotion.synchronizePhase = true;
            locomotion.samples = {{1, 0.0F, 0.0F}, {2, 1.0F, 0.0F}};
            upper.states.push_back(std::move(locomotion));
            graph.layers.push_back(std::move(upper));
            world.registry().emplace<hbn::AnimationGraph>(entity, std::move(graph));
        });
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    const auto decode = [&animator, &error](const hbn::asset::AssetGuid& guid, const float x) {
        const std::vector<std::uint8_t> bytes = encodePositionClip(x, 1.0f, true);
        const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                              bytes.size());
        REQUIRE(animator.decodeClip(guid, data, &error));
    };
    decode(baseGuid, 0.0F);
    decode(slowGuid, 10.0F);
    decode(fastGuid, 30.0F);

    const entt::entity entity = world.lookup(entityId);
    hbn::AnimationGraph& graph = world.registry().get<hbn::AnimationGraph>(entity);
    graph.parameterValues = {0.5F};
    REQUIRE(animator.update(world, 0.25F, &error));
    CHECK(error.empty());
    CHECK(graph.layers[1].time == doctest::Approx(0.25F));
    CHECK(animator.stats().blendTreeSamples == 2);
    CHECK(animator.stats().layersSampled == 2);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(20.0F));

    graph.parameterValues[0] = 0.25F;
    REQUIRE(animator.update(world, 0.25F, &error));
    CHECK(error.empty());
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(15.0F));
    CHECK(graph.layers[1].time == doctest::Approx(0.5F));
#endif
}

TEST_CASE("animator crossfades and interrupts graph transitions") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid idleGuid = clipGuid(0x78);
    const hbn::asset::AssetGuid runGuid = clipGuid(0x79);
    const hbn::asset::AssetGuid jumpGuid = clipGuid(0x7a);
    const hbn::PersistentId entityId = world.commands().create(
        {}, [&world, &idleGuid, &runGuid, &jumpGuid, joint](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {idleGuid, runGuid, jumpGuid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));

            hbn::AnimationGraph graph;
            graph.enabled = true;
            graph.parameters = {
                hbn::AnimationParameter{"speed", hbn::AnimationParameterType::Float, 0.0F, false}};
            hbn::AnimationGraphLayer layer;
            layer.name = "Base";
            hbn::AnimationGraphState idle;
            idle.name = "idle";
            idle.clipIndex = 0;
            hbn::AnimationGraphState run;
            run.name = "run";
            run.clipIndex = 1;
            hbn::AnimationGraphState jump;
            jump.name = "jump";
            jump.clipIndex = 2;
            layer.states = {idle, run, jump};
            hbn::AnimationGraphTransition toRun;
            toRun.fromState = 0;
            toRun.toState = 1;
            toRun.fadeDuration = 1.0F;
            toRun.synchronizePhase = true;
            toRun.conditions = {
                hbn::AnimationTransitionCondition{0, hbn::AnimationConditionOp::Greater, 0.5F}};
            layer.transitions = {toRun};
            graph.layers.push_back(std::move(layer));
            world.registry().emplace<hbn::AnimationGraph>(entity, std::move(graph));
        });
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    const auto decode = [&animator, &error](const hbn::asset::AssetGuid& guid, const float x) {
        const std::vector<std::uint8_t> bytes = encodePositionClip(x, 1.0f, true);
        const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                              bytes.size());
        REQUIRE(animator.decodeClip(guid, data, &error));
    };
    decode(idleGuid, 0.0F);
    decode(runGuid, 10.0F);
    decode(jumpGuid, 20.0F);

    REQUIRE(animator.update(world, 0.0F, &error));
    const entt::entity entity = world.lookup(entityId);
    hbn::AnimationGraph& graph = world.registry().get<hbn::AnimationGraph>(entity);
    graph.parameterValues[0] = 1.0F;
    REQUIRE(animator.update(world, 0.25F, &error));
    CHECK(error.empty());
    CHECK(animator.stats().transitionsStarted == 1);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(2.5F));

    REQUIRE(animator.update(world, 0.25F, &error));
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(5.0F));

    hbn::AnimationGraphTransition toJump;
    toJump.fromState = 1;
    toJump.toState = 2;
    toJump.fadeDuration = 1.0F;
    toJump.synchronizePhase = true;
    toJump.conditions = {
        hbn::AnimationTransitionCondition{0, hbn::AnimationConditionOp::Greater, 1.5F}};
    graph.layers[0].transitions.push_back(toJump);
    graph.parameterValues[0] = 2.0F;
    REQUIRE(animator.update(world, 0.25F, &error));
    CHECK(error.empty());
    CHECK(graph.layers[0].currentState == 2);
    CHECK(animator.stats().transitionsStarted == 1);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(8.75F));

    REQUIRE(animator.update(world, 0.75F, &error));
    CHECK(animator.stats().transitionsCompleted == 1);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(20.0F));
#endif
}

TEST_CASE("animator graph marker transitions report layer events") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid markerGuid = clipGuid(0x7b);
    const hbn::asset::AssetGuid targetGuid = clipGuid(0x7c);
    const std::uint64_t marker = hbn::fnv1a64("Hit");
    const hbn::PersistentId entityId = world.commands().create(
        {}, [&world, &markerGuid, &targetGuid, joint, marker](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {markerGuid, targetGuid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));

            hbn::AnimationGraph graph;
            graph.enabled = true;
            hbn::AnimationGraphLayer layer;
            layer.name = "Base";
            hbn::AnimationGraphState idle;
            idle.name = "idle";
            idle.clipIndex = 0;
            idle.loop = false;
            hbn::AnimationGraphState hit;
            hit.name = "hit";
            hit.clipIndex = 1;
            layer.states = {idle, hit};
            hbn::AnimationGraphTransition transition;
            transition.fromState = 0;
            transition.toState = 1;
            transition.trigger = hbn::AnimationStateTrigger::Marker;
            transition.marker = marker;
            layer.transitions = {transition};
            graph.layers.push_back(std::move(layer));
            world.registry().emplace<hbn::AnimationGraph>(entity, std::move(graph));
        });
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    const std::vector<std::uint8_t> markerBytes =
        encodeMarkerPositionClip(0.0F, 0.5F, marker, 1.0F, false);
    const std::vector<std::uint8_t> targetBytes = encodePositionClip(10.0F, 1.0F, false);
    const std::span<const std::byte> markerData(
        reinterpret_cast<const std::byte*>(markerBytes.data()), markerBytes.size());
    const std::span<const std::byte> targetData(
        reinterpret_cast<const std::byte*>(targetBytes.data()), targetBytes.size());
    REQUIRE(animator.decodeClip(markerGuid, markerData, &error));
    REQUIRE(animator.decodeClip(targetGuid, targetData, &error));

    AnimationEventRecorder recorder;
    world.events().sink<hbn::scene::AnimationEvent>().connect<&AnimationEventRecorder::onEvent>(
        recorder);
    REQUIRE(animator.update(world, 0.25F, &error));
    CHECK(animator.stats().eventsFired == 0);
    REQUIRE(animator.update(world, 0.3F, &error));
    CHECK(error.empty());
    CHECK(animator.stats().eventsFired == 1);
    const entt::entity entity = world.lookup(entityId);
    CHECK(world.registry().get<hbn::AnimationGraph>(entity).layers[0].currentState == 1);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(10.0F));
    world.endFrame();
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].name == marker);
    CHECK(recorder.events[0].layerIndex == 0);
#endif
}

TEST_CASE("animator extracts graph layer zero root motion once") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid motionGuid = clipGuid(0x7d);
    const hbn::PersistentId entityId = world.commands().create(
        {}, [&world, &motionGuid, joint](const entt::entity entity) {
            world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {motionGuid};
            player.applyRootMotion = true;
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
            hbn::AnimationGraph graph;
            graph.enabled = true;
            hbn::AnimationGraphLayer layer;
            hbn::AnimationGraphState state;
            state.clipIndex = 0;
            layer.states.push_back(state);
            graph.layers.push_back(std::move(layer));
            world.registry().emplace<hbn::AnimationGraph>(entity, std::move(graph));
        });
    world.commands().flush(world.registry());

    anim::BoneLocalClip motion;
    motion.length = 1.0F;
    motion.looping = true;
    anim::BoneChannel channel;
    channel.boneIndex = 0;
    channel.hasPosition = 1;
    channel.position[0].keys = {
        anim::Keyframe{0.0F, 0.0F, 0.0F, 10.0F},
        anim::Keyframe{1.0F, 10.0F, 10.0F, 0.0F},
    };
    motion.channels.push_back(channel);
    const std::vector<std::uint8_t> bytes = anim::encodeClip(motion);
    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());
    hbn::scene::AnimatorSystem animator;
    std::string error;
    REQUIRE(animator.decodeClip(motionGuid, data, &error));
    REQUIRE(animator.update(world, 0.5F, &error));
    CHECK(animator.stats().rootMotionApplied == 0);
    REQUIRE(animator.update(world, 0.5F, &error));
    CHECK(error.empty());
    CHECK(animator.stats().rootMotionApplied == 1);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(entityId)).position.x ==
          doctest::Approx(5.0F));
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(0.0F));
#endif
}

TEST_CASE("animator applies dominant blend tree root motion") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid motionGuid = clipGuid(0x4a);
    const hbn::asset::AssetGuid staticGuid = clipGuid(0x4b);
    const hbn::PersistentId entityId = world.commands().create(
        {}, [&world, &motionGuid, &staticGuid, joint](const entt::entity entity) {
            world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {motionGuid, staticGuid};
            player.applyRootMotion = true;
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
            hbn::AnimationBlendTree tree;
            tree.enabled = true;
            tree.parameterX = 0.0f;
            tree.samples = {{0, 0.0f, 0.0f}, {1, 1.0f, 0.0f}};
            world.registry().emplace<hbn::AnimationBlendTree>(entity, std::move(tree));
        });
    world.commands().flush(world.registry());

    anim::BoneLocalClip motion;
    motion.length = 1.0f;
    motion.looping = true;
    anim::BoneChannel channel;
    channel.boneIndex = 0;
    channel.hasPosition = 1;
    channel.position[0].keys = {
        anim::Keyframe{0.0f, 0.0f, 0.0f, 10.0f},
        anim::Keyframe{1.0f, 10.0f, 10.0f, 0.0f},
    };
    motion.channels.push_back(channel);
    const std::vector<std::uint8_t> motionBytes = anim::encodeClip(motion);
    const std::vector<std::uint8_t> staticBytes = encodePositionClip(0.0f, 1.0f, true);
    const std::span<const std::byte> motionData(
        reinterpret_cast<const std::byte*>(motionBytes.data()), motionBytes.size());
    const std::span<const std::byte> staticData(
        reinterpret_cast<const std::byte*>(staticBytes.data()), staticBytes.size());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    REQUIRE(animator.decodeClip(motionGuid, motionData, &error));
    REQUIRE(animator.decodeClip(staticGuid, staticData, &error));
    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(animator.stats().rootMotionApplied == 0);
    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(animator.stats().rootMotionApplied == 1);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(entityId)).position.x ==
          doctest::Approx(5.0f));
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(0.0f));
#endif
}

TEST_CASE("animator blends morph weights in a 1D blend tree") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::asset::AssetGuid firstGuid = clipGuid(0x4c);
    const hbn::asset::AssetGuid secondGuid = clipGuid(0x4d);
    const hbn::asset::AssetGuid layerGuid = clipGuid(0x4e);
    const hbn::asset::AssetGuid additiveGuid = clipGuid(0x4f);
    const hbn::PersistentId entityId =
        world.commands().create({}, [&world, &firstGuid, &secondGuid, &layerGuid, &additiveGuid,
                                     joint](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {firstGuid, secondGuid, layerGuid, additiveGuid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
            hbn::AnimationBlendTree tree;
            tree.enabled = true;
            tree.parameterX = 0.5f;
            tree.samples = {{0, 0.0f, 0.0f}, {1, 1.0f, 0.0f}};
            world.registry().emplace<hbn::AnimationBlendTree>(entity, std::move(tree));
            hbn::MorphWeights morph;
            morph.weights = {0.0f};
            morph.targetNames = {"Shift"};
            world.registry().emplace<hbn::MorphWeights>(entity, std::move(morph));
        });
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    const auto decode = [&animator, &error](const hbn::asset::AssetGuid& guid,
                                            const std::vector<std::uint8_t>& bytes) {
        const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                              bytes.size());
        REQUIRE(animator.decodeClip(guid, data, &error));
    };
    decode(firstGuid, encodeMorphPoseClip("Shift", 0.0f, 0.0f));
    decode(secondGuid, encodeMorphPoseClip("Shift", 1.0f, 10.0f));
    decode(layerGuid, encodeMorphPoseClip("Shift", 0.8f, 20.0f));
    decode(additiveGuid, encodeMorphPoseClip("Shift", 0.1f, 30.0f));

    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(error.empty());
    CHECK(animator.stats().failed == 0);
    CHECK(animator.stats().morphChannelsApplied == 2);
    CHECK(animator.stats().morphWeightsUpdated == 1);
    CHECK(world.registry().get<hbn::MorphWeights>(world.lookup(entityId)).weights[0] ==
          doctest::Approx(0.5f));
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(5.0f));

    hbn::AnimationPlayer& player =
        world.registry().get<hbn::AnimationPlayer>(world.lookup(entityId));
    hbn::AnimationLayer layer;
    layer.clipIndex = 2;
    layer.speed = 0.0f;
    layer.weight = 1.0f;
    layer.targetWeight = 1.0f;
    player.layers.push_back(layer);
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(error.empty());
    CHECK(animator.stats().failed == 0);
    CHECK(animator.stats().layersSampled == 1);
    CHECK(animator.stats().morphChannelsApplied == 3);
    CHECK(world.registry().get<hbn::MorphWeights>(world.lookup(entityId)).weights[0] ==
          doctest::Approx(0.8f));

    hbn::AnimationLayer additiveLayer;
    additiveLayer.clipIndex = 3;
    additiveLayer.speed = 0.0f;
    additiveLayer.weight = 1.0f;
    additiveLayer.targetWeight = 1.0f;
    additiveLayer.additive = true;
    player.layers.push_back(additiveLayer);
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(error.empty());
    CHECK(animator.stats().failed == 0);
    CHECK(animator.stats().layersSampled == 2);
    CHECK(animator.stats().morphChannelsApplied == 4);
    CHECK(world.registry().get<hbn::MorphWeights>(world.lookup(entityId)).weights[0] ==
          doctest::Approx(0.9f));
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
    invalid.inverseBindMatrices = {hbn::Mat4::identity(), hbn::Mat4::identity()};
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
    const hbn::PersistentId drivenId =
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
            world.registry().emplace<hbn::CharacterController>(entity, hbn::CharacterController{});
        });
    const hbn::PersistentId ikId =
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
            hbn::AnimationRig rig;
            rig.bones = {{hbn::AnimationBoneRole::Hips, "Root"}};
            world.registry().emplace<hbn::AnimationRig>(entity, std::move(rig));
            hbn::AnimationFootIK foot;
            foot.useGroundQuery = false;
            foot.left.space = hbn::AnimationIKSpace::World;
            foot.left.position = hbn::Vec3{0.0f, -1.0f, 0.0f};
            foot.right.positionWeight = 0.0f;
            foot.hipOffset = 0.1f;
            world.registry().emplace<hbn::AnimationFootIK>(entity, std::move(foot));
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
    CHECK(animator.stats().rootMotionApplied == 3);
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(renderableId)).position.x ==
          doctest::Approx(5.0f));
    CHECK(world.registry().get<hbn::LocalTransform>(world.lookup(joint)).position.x ==
          doctest::Approx(0.0f));

    const hbn::LocalTransform& ikTransform =
        world.registry().get<hbn::LocalTransform>(world.lookup(ikId));
    CHECK(ikTransform.position.x == doctest::Approx(5.0f));
    CHECK(ikTransform.position.y == doctest::Approx(0.0f));

    const entt::entity driven = world.lookup(drivenId);
    const hbn::LocalTransform& drivenTransform = world.registry().get<hbn::LocalTransform>(driven);
    const hbn::CharacterController& controller =
        world.registry().get<hbn::CharacterController>(driven);
    CHECK(drivenTransform.position.x == doctest::Approx(0.0f));
    CHECK(controller.rootMotionTranslation.x == doctest::Approx(5.0f));
    CHECK(controller.rootMotionRotation == hbn::Quat::identity());
    CHECK(controller.hasRootMotion);
#endif
}

TEST_CASE("animator applies hand IK in world and entity target spaces") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId upper = createJoint(world, {}, "UpperArm", hbn::Vec3{});
    const hbn::PersistentId lower =
        createJoint(world, upper, "LowerArm", hbn::Vec3{1.0f, 0.0f, 0.0f});
    const hbn::PersistentId hand = createJoint(world, lower, "Hand", hbn::Vec3{1.0f, 0.0f, 0.0f});
    const hbn::asset::AssetGuid guid = clipGuid(0x71);
    const hbn::PersistentId entityId =
        world.commands().create({}, [&world, &guid, upper, lower, hand](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {upper, lower, hand};
            binding.inverseBindMatrices = {hbn::Mat4::identity(), hbn::Mat4::identity(),
                                           hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {guid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
            hbn::AnimationRig rig;
            rig.bones = {{hbn::AnimationBoneRole::LeftUpperArm, "UpperArm"},
                         {hbn::AnimationBoneRole::LeftLowerArm, "LowerArm"},
                         {hbn::AnimationBoneRole::LeftHand, "Hand"}};
            world.registry().emplace<hbn::AnimationRig>(entity, std::move(rig));
            hbn::AnimationHandIK ik;
            ik.left.space = hbn::AnimationIKSpace::World;
            ik.left.position = hbn::Vec3{1.0f, 1.0f, 0.0f};
            world.registry().emplace<hbn::AnimationHandIK>(entity, std::move(ik));
        });
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    const std::vector<std::uint8_t> bytes = encodePositionClip(0.0f, 1.0f, false);
    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());
    REQUIRE(animator.decodeClip(guid, data, &error));
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(animator.stats().ikChains == 1);
    CHECK(animator.stats().ikFailures == 0);
    const JointWorld reached = jointWorld(world, world.lookup(hand));
    CHECK(reached.position.x == doctest::Approx(1.0f));
    CHECK(reached.position.y == doctest::Approx(1.0f));
    CHECK(reached.position.z == doctest::Approx(0.0f));

    const hbn::PersistentId target =
        world.commands().create({}, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::LocalTransform>(
                entity, hbn::LocalTransform{hbn::Vec3{0.5f, 1.5f, 0.0f}});
        });
    world.commands().flush(world.registry());
    hbn::AnimationHandIK* ik =
        world.registry().try_get<hbn::AnimationHandIK>(world.lookup(entityId));
    REQUIRE(ik != nullptr);
    ik->left.space = hbn::AnimationIKSpace::Entity;
    ik->left.entity = target;

    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(animator.stats().ikChains == 1);
    const JointWorld entityReached = jointWorld(world, world.lookup(hand));
    CHECK(entityReached.position.x == doctest::Approx(0.5f));
    CHECK(entityReached.position.y == doctest::Approx(1.5f));
    CHECK(entityReached.position.z == doctest::Approx(0.0f));
#endif
}

TEST_CASE("animator caps IK chains by budget") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId leftUpper = createJoint(world, {}, "LeftUpperArm", hbn::Vec3{});
    const hbn::PersistentId leftLower =
        createJoint(world, leftUpper, "LeftLowerArm", hbn::Vec3{1.0f, 0.0f, 0.0f});
    const hbn::PersistentId leftHand =
        createJoint(world, leftLower, "LeftHand", hbn::Vec3{1.0f, 0.0f, 0.0f});
    const hbn::PersistentId rightUpper =
        createJoint(world, {}, "RightUpperArm", hbn::Vec3{0.0f, 0.0f, 2.0f});
    const hbn::PersistentId rightLower =
        createJoint(world, rightUpper, "RightLowerArm", hbn::Vec3{1.0f, 0.0f, 0.0f});
    const hbn::PersistentId rightHand =
        createJoint(world, rightLower, "RightHand", hbn::Vec3{1.0f, 0.0f, 0.0f});
    const hbn::asset::AssetGuid guid = clipGuid(0x75);
    world.commands().create({}, [&world, &guid, leftUpper, leftLower, leftHand, rightUpper,
                                 rightLower, rightHand](const entt::entity entity) {
        hbn::SkinBinding binding;
        binding.joints = {leftUpper, leftLower, leftHand, rightUpper, rightLower, rightHand};
        binding.inverseBindMatrices.assign(binding.joints.size(), hbn::Mat4::identity());
        world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
        hbn::AnimationPlayer player;
        player.clips = {guid};
        world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
        hbn::AnimationRig rig;
        rig.bones = {{hbn::AnimationBoneRole::LeftUpperArm, "LeftUpperArm"},
                     {hbn::AnimationBoneRole::LeftLowerArm, "LeftLowerArm"},
                     {hbn::AnimationBoneRole::LeftHand, "LeftHand"},
                     {hbn::AnimationBoneRole::RightUpperArm, "RightUpperArm"},
                     {hbn::AnimationBoneRole::RightLowerArm, "RightLowerArm"},
                     {hbn::AnimationBoneRole::RightHand, "RightHand"}};
        world.registry().emplace<hbn::AnimationRig>(entity, std::move(rig));
        hbn::AnimationHandIK ik;
        ik.left.space = hbn::AnimationIKSpace::World;
        ik.left.position = hbn::Vec3{1.5f, 1.0f, 0.0f};
        ik.right.space = hbn::AnimationIKSpace::World;
        ik.right.position = hbn::Vec3{1.5f, 1.0f, 2.0f};
        world.registry().emplace<hbn::AnimationHandIK>(entity, std::move(ik));
    });
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    animator.setIKChainBudget(1);
    CHECK(animator.ikChainBudget() == 1);
    std::string error;
    const std::vector<std::uint8_t> bytes = encodePositionClip(0.0f, 1.0f, false);
    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());
    REQUIRE(animator.decodeClip(guid, data, &error));
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(animator.stats().animators == 1);
    CHECK(animator.stats().missingSkeletons == 0);
    CHECK(animator.stats().ikChains == 1);
    CHECK(animator.stats().ikFailures == 0);
    CHECK(animator.stats().ikChainBudgetSkipped == 1);
    CHECK(animator.stats().lastIKIssue == hbn::scene::AnimationIKIssue::BudgetExceeded);
    CHECK(jointWorld(world, world.lookup(leftHand)).position.y == doctest::Approx(1.0f));
    CHECK(jointWorld(world, world.lookup(rightHand)).position.y == doctest::Approx(0.0f));

    animator.setIKChainBudget(0);
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(animator.stats().ikChains == 2);
    CHECK(animator.stats().ikChainBudgetSkipped == 0);
    CHECK(jointWorld(world, world.lookup(rightHand)).position.y == doctest::Approx(1.0f));
#endif
}

TEST_CASE("animator applies foot IK through a ground query and target fallback") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId hips = createJoint(world, {}, "Hips", hbn::Vec3{});
    const hbn::PersistentId upper = createJoint(world, hips, "LeftUpperLeg", hbn::Vec3{});
    const hbn::PersistentId lower =
        createJoint(world, upper, "LeftLowerLeg", hbn::Vec3{0.0f, -1.0f, 0.0f});
    const hbn::PersistentId foot =
        createJoint(world, lower, "LeftFoot", hbn::Vec3{0.0f, -1.0f, 0.0f});
    const hbn::asset::AssetGuid guid = clipGuid(0x72);
    const hbn::PersistentId entityId = world.commands().create(
        {}, [&world, &guid, hips, upper, lower, foot](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {hips, upper, lower, foot};
            binding.inverseBindMatrices = {hbn::Mat4::identity(), hbn::Mat4::identity(),
                                           hbn::Mat4::identity(), hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {guid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
            hbn::AnimationRig rig;
            rig.bones = {{hbn::AnimationBoneRole::Hips, "Hips"},
                         {hbn::AnimationBoneRole::LeftUpperLeg, "LeftUpperLeg"},
                         {hbn::AnimationBoneRole::LeftLowerLeg, "LeftLowerLeg"},
                         {hbn::AnimationBoneRole::LeftFoot, "LeftFoot"}};
            world.registry().emplace<hbn::AnimationRig>(entity, std::move(rig));
            hbn::AnimationFootIK ik;
            ik.useGroundQuery = true;
            ik.maxStepHeight = 0.5f;
            ik.footOffset = 0.1f;
            ik.right.positionWeight = 0.0f;
            world.registry().emplace<hbn::AnimationFootIK>(entity, std::move(ik));
        });
    world.commands().flush(world.registry());

    TestGroundQuery ground;
    ground.result.hit = true;
    ground.result.position = hbn::Vec3{0.0f, -2.0f, 0.0f};
    ground.result.normal = hbn::Vec3{0.0f, 1.0f, 0.0f};

    hbn::scene::AnimatorSystem animator;
    animator.setGroundQuery(&ground);
    std::string error;
    const std::vector<std::uint8_t> bytes = encodePositionClip(0.0f, 1.0f, false);
    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());
    REQUIRE(animator.decodeClip(guid, data, &error));
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(ground.calls == 1);
    CHECK(animator.stats().ikChains == 1);
    CHECK(animator.stats().ikFailures == 0);
    CHECK(animator.stats().ikGroundQueries == 1);
    CHECK(animator.stats().ikGroundHits == 1);
    CHECK(animator.stats().lastIKIssue == hbn::scene::AnimationIKIssue::None);
    const JointWorld grounded = jointWorld(world, world.lookup(foot));
    CHECK(grounded.position.y == doctest::Approx(-1.9f));

    hbn::AnimationFootIK* ik =
        world.registry().try_get<hbn::AnimationFootIK>(world.lookup(entityId));
    REQUIRE(ik != nullptr);
    ik->left.rotationWeight = 1.0f;
    ground.result.normal = hbn::Vec3{0.0f, 0.8f, 0.6f};
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(animator.stats().ikFailures == 0);
    const hbn::Vec3 footUp =
        rotate(jointWorld(world, world.lookup(foot)).rotation, hbn::Vec3{0.0f, 1.0f, 0.0f});
    CHECK(footUp.y == doctest::Approx(0.8f));
    CHECK(footUp.z == doctest::Approx(0.6f));

    ik->left.rotationWeight = 0.0f;
    ik->hipOffset = 0.1f;
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(animator.stats().ikFailures == 0);
    CHECK(jointWorld(world, world.lookup(upper)).position.y == doctest::Approx(-0.1f));

    ground.result.hit = false;
    ik->hipOffset = 0.0f;
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(animator.stats().ikChains == 0);
    CHECK(animator.stats().ikFailures == 0);
    CHECK(animator.stats().ikGroundMisses == 1);
    CHECK(animator.stats().lastIKIssue == hbn::scene::AnimationIKIssue::GroundMiss);

    ground.result.hit = true;
    animator.setGroundQuery(nullptr);
    ik->right.positionWeight = 0.0f;
    ik->left.space = hbn::AnimationIKSpace::World;
    ik->left.position = hbn::Vec3{0.0f, -1.5f, 0.0f};
    ik->left.rotation = hbn::Quat{0.0f, 0.0f, 0.258819f, 0.965926f};
    ik->left.rotationWeight = 1.0f;
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(animator.stats().ikChains == 1);
    CHECK(animator.stats().ikFailures == 0);
    CHECK(animator.stats().ikMissingGroundQueries == 1);
    CHECK(animator.stats().lastIKIssue == hbn::scene::AnimationIKIssue::GroundQueryMissing);
    const JointWorld fallback = jointWorld(world, world.lookup(foot));
    CHECK(fallback.position.y == doctest::Approx(-1.5f));
    const hbn::Vec3 fallbackUp = rotate(fallback.rotation, hbn::Vec3{0.0f, 1.0f, 0.0f});
    CHECK(fallbackUp.x == doctest::Approx(-0.5f).epsilon(0.001));
    CHECK(fallbackUp.y == doctest::Approx(0.866025f).epsilon(0.001));
#endif
}

TEST_CASE("animator applies clamped head look-at") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId head = createJoint(world, {}, "Head", hbn::Vec3{});
    const hbn::asset::AssetGuid guid = clipGuid(0x73);
    const hbn::PersistentId entityId =
        world.commands().create({}, [&world, &guid, head](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {head};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {guid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
            hbn::AnimationRig rig;
            rig.bones = {{hbn::AnimationBoneRole::Head, "Head"}};
            world.registry().emplace<hbn::AnimationRig>(entity, std::move(rig));
            hbn::AnimationLookAtIK ik;
            ik.target.space = hbn::AnimationIKSpace::World;
            ik.target.position = hbn::Vec3{110.0f, 0.0f, 0.0f};
            ik.maxYawDegrees = 90.0f;
            ik.maxPitchDegrees = 60.0f;
            ik.clampWeight = 1.0f;
            world.registry().emplace<hbn::AnimationLookAtIK>(entity, std::move(ik));
        });
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    const std::vector<std::uint8_t> bytes = encodePositionClip(0.0f, 1.0f, false);
    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());
    REQUIRE(animator.decodeClip(guid, data, &error));
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(animator.stats().ikChains == 1);
    hbn::Vec3 forward =
        rotate(jointWorld(world, world.lookup(head)).rotation, hbn::Vec3{0.0f, 0.0f, 1.0f});
    CHECK(forward.x == doctest::Approx(1.0f).epsilon(0.001));
    CHECK(forward.y == doctest::Approx(0.0f).epsilon(0.001));
    CHECK(forward.z == doctest::Approx(0.0f).epsilon(0.001));

    hbn::AnimationLookAtIK* ik =
        world.registry().try_get<hbn::AnimationLookAtIK>(world.lookup(entityId));
    REQUIRE(ik != nullptr);
    ik->target.position = hbn::Vec3{0.0f, 10.0f, 0.0f};
    REQUIRE(animator.update(world, 0.0f, &error));
    forward = rotate(jointWorld(world, world.lookup(head)).rotation, hbn::Vec3{0.0f, 0.0f, 1.0f});
    CHECK(forward.y == doctest::Approx(std::sin(1.0471975512f)).epsilon(0.001));
    CHECK(forward.z == doctest::Approx(std::cos(1.0471975512f)).epsilon(0.001));

    ik->clampWeight = 0.0f;
    REQUIRE(animator.update(world, 0.0f, &error));
    forward = rotate(jointWorld(world, world.lookup(head)).rotation, hbn::Vec3{0.0f, 0.0f, 1.0f});
    CHECK(forward.y == doctest::Approx(1.0f).epsilon(0.001));

    ik->clampWeight = 0.5f;
    REQUIRE(animator.update(world, 0.0f, &error));
    forward = rotate(jointWorld(world, world.lookup(head)).rotation, hbn::Vec3{0.0f, 0.0f, 1.0f});
    CHECK(forward.y == doctest::Approx(std::sin(1.308996939f)).epsilon(0.001));

    ik->clampWeight = 1.0f;
    ik->target.position = hbn::Vec3{0.0f, 0.0f, -10.0f};
    REQUIRE(animator.update(world, 0.0f, &error));
    forward = rotate(jointWorld(world, world.lookup(head)).rotation, hbn::Vec3{0.0f, 0.0f, 1.0f});
    CHECK(std::abs(forward.z) == doctest::Approx(0.0f).epsilon(0.001));
    CHECK(std::abs(forward.x) == doctest::Approx(1.0f).epsilon(0.001));
#endif
}

TEST_CASE("animator distributes look-at across body and eyes") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId hips = createJoint(world, {}, "Hips", hbn::Vec3{});
    const hbn::PersistentId spine = createJoint(world, hips, "Spine", hbn::Vec3{0.0f, 1.0f, 0.0f});
    const hbn::PersistentId chest = createJoint(world, spine, "Chest", hbn::Vec3{0.0f, 1.0f, 0.0f});
    const hbn::PersistentId neck = createJoint(world, chest, "Neck", hbn::Vec3{0.0f, 0.5f, 0.0f});
    const hbn::PersistentId head = createJoint(world, neck, "Head", hbn::Vec3{0.0f, 0.5f, 0.0f});
    const hbn::PersistentId leftEye =
        createJoint(world, head, "LeftEye", hbn::Vec3{0.1f, 0.0f, 0.4f});
    const hbn::PersistentId rightEye =
        createJoint(world, head, "RightEye", hbn::Vec3{-0.1f, 0.0f, 0.4f});
    const hbn::asset::AssetGuid guid = clipGuid(0x74);
    const hbn::PersistentId entityId =
        world.commands().create({}, [&world, &guid, hips, spine, chest, neck, head, leftEye,
                                     rightEye](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {hips, spine, chest, neck, head, leftEye, rightEye};
            binding.inverseBindMatrices.assign(binding.joints.size(), hbn::Mat4::identity());
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {guid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
            hbn::AnimationRig rig;
            rig.bones = {{hbn::AnimationBoneRole::Hips, "Hips"},
                         {hbn::AnimationBoneRole::Spine, "Spine"},
                         {hbn::AnimationBoneRole::Chest, "Chest"},
                         {hbn::AnimationBoneRole::Neck, "Neck"},
                         {hbn::AnimationBoneRole::Head, "Head"},
                         {hbn::AnimationBoneRole::LeftEye, "LeftEye"},
                         {hbn::AnimationBoneRole::RightEye, "RightEye"}};
            world.registry().emplace<hbn::AnimationRig>(entity, std::move(rig));
            hbn::AnimationLookAtIK ik;
            ik.target.space = hbn::AnimationIKSpace::World;
            ik.target.position = hbn::Vec3{10.0f, 0.0f, 0.0f};
            ik.bodyWeight = 0.5f;
            ik.headWeight = 0.0f;
            ik.clampWeight = 1.0f;
            world.registry().emplace<hbn::AnimationLookAtIK>(entity, std::move(ik));
        });
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    const std::vector<std::uint8_t> bytes = encodePositionClip(0.0f, 1.0f, false);
    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());
    REQUIRE(animator.decodeClip(guid, data, &error));
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(animator.stats().ikChains == 1);
    const hbn::Vec3 headForward =
        rotate(jointWorld(world, world.lookup(head)).rotation, hbn::Vec3{0.0f, 0.0f, 1.0f});
    const hbn::Vec3 hipsForward =
        rotate(jointWorld(world, world.lookup(hips)).rotation, hbn::Vec3{0.0f, 0.0f, 1.0f});
    CHECK(headForward.x > 0.6f);
    CHECK(hipsForward.x > 0.05f);

    hbn::AnimationLookAtIK* ik =
        world.registry().try_get<hbn::AnimationLookAtIK>(world.lookup(entityId));
    REQUIRE(ik != nullptr);
    ik->bodyWeight = 0.0f;
    ik->eyesWeight = 1.0f;
    REQUIRE(animator.update(world, 0.0f, &error));
    const hbn::Vec3 stillHead =
        rotate(jointWorld(world, world.lookup(head)).rotation, hbn::Vec3{0.0f, 0.0f, 1.0f});
    const hbn::Vec3 leftForward =
        rotate(jointWorld(world, world.lookup(leftEye)).rotation, hbn::Vec3{0.0f, 0.0f, 1.0f});
    const hbn::Vec3 rightForward =
        rotate(jointWorld(world, world.lookup(rightEye)).rotation, hbn::Vec3{0.0f, 0.0f, 1.0f});
    CHECK(stillHead.z > 0.99f);
    CHECK(leftForward.x > 0.9f);
    CHECK(rightForward.x > 0.9f);
#endif
}

TEST_CASE("animator applies LOD stride, accumulated time, and culling") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::asset::AssetGuid guid = clipGuid(0x75);
    const std::vector<std::uint8_t> bytes = encodePositionClip(0.0f, 10.0f, false);
    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());

    const auto createAnimated = [&world, &guid](const float x, const bool lod, const bool culled) {
        const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
        const hbn::PersistentId owner = world.commands().create(
            {}, [&world, &guid, joint, x, lod, culled](const entt::entity entity) {
                hbn::SkinBinding binding;
                binding.joints = {joint};
                binding.inverseBindMatrices = {hbn::Mat4::identity()};
                world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
                hbn::AnimationPlayer player;
                player.clips = {guid};
                world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
                hbn::LocalTransform transform;
                transform.position = hbn::Vec3{x, 0.0f, 0.0f};
                world.registry().emplace<hbn::LocalTransform>(entity, transform);
                if (lod) {
                    hbn::AnimationLOD settings;
                    settings.fullRateDistance = 20.0f;
                    settings.halfRateDistance = 40.0f;
                    settings.lowRateDistance = 80.0f;
                    settings.cullDistance = culled ? 120.0f : 1000.0f;
                    settings.maxUpdateStride = 4;
                    world.registry().emplace<hbn::AnimationLOD>(entity, settings);
                }
            });
        return owner;
    };
    const hbn::PersistentId nearId = createAnimated(0.0f, false, false);
    const hbn::PersistentId farId = createAnimated(100.0f, true, false);
    const hbn::PersistentId culledId = createAnimated(200.0f, true, true);
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    animator.setViewPosition(hbn::Vec3{});
    std::string error;
    REQUIRE(animator.decodeClip(guid, data, &error));

    bool finalSample = false;
    for (int frame = 1; frame <= 16; ++frame) {
        REQUIRE(animator.update(world, 0.25f, &error));
        CHECK(error.empty());
        if (frame == 1) {
            CHECK(animator.stats().sampled == 2);
            CHECK(animator.stats().lodSkipped == 1);
        }
        const hbn::AnimationPlayer& farPlayer =
            world.registry().get<hbn::AnimationPlayer>(world.lookup(farId));
        if (frame > 1 && animator.stats().lodReduced > 0 && farPlayer.time >= 2.0f) {
            finalSample = true;
            break;
        }
    }
    REQUIRE(finalSample);
    CHECK(animator.stats().lodReduced == 1);
    CHECK(animator.stats().lodSkipped == 1);
    CHECK(world.registry().get<hbn::AnimationPlayer>(world.lookup(nearId)).time ==
          doctest::Approx(world.registry().get<hbn::AnimationPlayer>(world.lookup(farId)).time));
    CHECK(world.registry().get<hbn::AnimationPlayer>(world.lookup(culledId)).time ==
          doctest::Approx(0.0f));

    animator.setViewPosition(hbn::Vec3{200.0f, 0.0f, 0.0f});
    REQUIRE(animator.update(world, 0.25f, &error));
    CHECK(error.empty());
    CHECK(world.registry().get<hbn::AnimationPlayer>(world.lookup(culledId)).time ==
          doctest::Approx(0.25f));
    animator.setViewPosition(hbn::Vec3{});
    REQUIRE(animator.update(world, 0.25f, &error));
    CHECK(error.empty());
    CHECK(world.registry().get<hbn::AnimationPlayer>(world.lookup(culledId)).time ==
          doctest::Approx(0.25f));
    animator.setViewPosition(hbn::Vec3{200.0f, 0.0f, 0.0f});
    REQUIRE(animator.update(world, 0.25f, &error));
    CHECK(error.empty());
    CHECK(world.registry().get<hbn::AnimationPlayer>(world.lookup(culledId)).time ==
          doctest::Approx(0.5f));
#endif
}

TEST_CASE("animator staggers LOD sampling by entity") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::asset::AssetGuid guid = clipGuid(0x7a);
    const std::vector<std::uint8_t> bytes = encodePositionClip(0.0f, 10.0f, false);
    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());
    constexpr int instances = 8;
    for (int index = 0; index < instances; ++index) {
        const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
        world.commands().create({}, [&world, &guid, joint](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {guid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{60.0f, 0.0f, 0.0f};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::AnimationLOD lod;
            lod.fullRateDistance = 20.0f;
            lod.halfRateDistance = 40.0f;
            lod.lowRateDistance = 80.0f;
            lod.cullDistance = 120.0f;
            lod.maxUpdateStride = 4;
            world.registry().emplace<hbn::AnimationLOD>(entity, lod);
        });
    }
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    animator.setViewPosition(hbn::Vec3{});
    std::string error;
    REQUIRE(animator.decodeClip(guid, data, &error));
    REQUIRE(animator.update(world, 0.25f, &error));
    CHECK(animator.stats().sampled == instances);
    REQUIRE(animator.update(world, 0.25f, &error));
    CHECK(animator.stats().sampled > 0);
    CHECK(animator.stats().sampled < instances);
    CHECK(animator.stats().lodSkipped > 0);
#endif
}

TEST_CASE("animator keeps root motion continuous across LOD skips") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::asset::AssetGuid guid = clipGuid(0x7b);
    const std::vector<std::uint8_t> bytes = encodeMovingPositionClip(0.0f, 4.0f, 4.0f);
    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());
    const auto createAnimated = [&world, &guid](const float x, const bool lod) {
        const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
        return world.commands().create(
            {}, [&world, &guid, joint, x, lod](const entt::entity entity) {
                hbn::SkinBinding binding;
                binding.joints = {joint};
                binding.inverseBindMatrices = {hbn::Mat4::identity()};
                world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
                hbn::AnimationPlayer player;
                player.clips = {guid};
                player.applyRootMotion = true;
                world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
                hbn::LocalTransform transform;
                transform.position = hbn::Vec3{x, 0.0f, 0.0f};
                world.registry().emplace<hbn::LocalTransform>(entity, transform);
                if (lod) {
                    hbn::AnimationLOD settings;
                    settings.fullRateDistance = 20.0f;
                    settings.halfRateDistance = 40.0f;
                    settings.lowRateDistance = 80.0f;
                    settings.cullDistance = 1000.0f;
                    settings.maxUpdateStride = 4;
                    world.registry().emplace<hbn::AnimationLOD>(entity, settings);
                }
            });
    };
    const hbn::PersistentId nearId = createAnimated(0.0f, false);
    const hbn::PersistentId farId = createAnimated(100.0f, true);
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    animator.setViewPosition(hbn::Vec3{});
    std::string error;
    REQUIRE(animator.decodeClip(guid, data, &error));
    bool finalSample = false;
    for (int frame = 1; frame <= 16; ++frame) {
        REQUIRE(animator.update(world, 0.25f, &error));
        CHECK(error.empty());
        const hbn::AnimationPlayer& farPlayer =
            world.registry().get<hbn::AnimationPlayer>(world.lookup(farId));
        if (frame > 1 && animator.stats().lodReduced > 0 && farPlayer.time >= 2.0f) {
            finalSample = true;
            break;
        }
    }
    REQUIRE(finalSample);
    CHECK(animator.stats().rootMotionApplied > 0);
    const hbn::Vec3 nearPosition =
        world.registry().get<hbn::LocalTransform>(world.lookup(nearId)).position;
    const hbn::Vec3 farPosition =
        world.registry().get<hbn::LocalTransform>(world.lookup(farId)).position;
    CHECK(farPosition.x - 100.0f == doctest::Approx(nearPosition.x).epsilon(0.001));
    CHECK(farPosition.x > 101.5f);
#endif
}

TEST_CASE("animator applies morph weights consistently after LOD skips") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::asset::AssetGuid guid = clipGuid(0x7c);
    const std::vector<std::uint8_t> bytes = encodeMorphRampClip("Shift", 0.0f, 1.0f, 4.0f, false);
    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());
    const auto createAnimated = [&world, &guid](const float x, const bool lod) {
        const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
        return world.commands().create(
            {}, [&world, &guid, joint, x, lod](const entt::entity entity) {
                hbn::SkinBinding binding;
                binding.joints = {joint};
                binding.inverseBindMatrices = {hbn::Mat4::identity()};
                world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
                hbn::AnimationPlayer player;
                player.clips = {guid};
                world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
                hbn::LocalTransform transform;
                transform.position = hbn::Vec3{x, 0.0f, 0.0f};
                world.registry().emplace<hbn::LocalTransform>(entity, transform);
                hbn::MorphWeights morph;
                morph.weights = {0.0f};
                morph.targetNames = {"Shift"};
                world.registry().emplace<hbn::MorphWeights>(entity, std::move(morph));
                if (lod) {
                    hbn::AnimationLOD settings;
                    settings.fullRateDistance = 20.0f;
                    settings.halfRateDistance = 40.0f;
                    settings.lowRateDistance = 80.0f;
                    settings.cullDistance = 1000.0f;
                    settings.maxUpdateStride = 4;
                    world.registry().emplace<hbn::AnimationLOD>(entity, settings);
                }
            });
    };
    const hbn::PersistentId nearId = createAnimated(0.0f, false);
    const hbn::PersistentId farId = createAnimated(100.0f, true);
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    animator.setViewPosition(hbn::Vec3{});
    std::string error;
    REQUIRE(animator.decodeClip(guid, data, &error));
    bool finalSample = false;
    for (int frame = 1; frame <= 16; ++frame) {
        REQUIRE(animator.update(world, 0.25f, &error));
        CHECK(error.empty());
        const hbn::MorphWeights& farMorph =
            world.registry().get<hbn::MorphWeights>(world.lookup(farId));
        if (frame > 1 && animator.stats().lodReduced > 0 && farMorph.weights[0] > 0.49f) {
            finalSample = true;
            break;
        }
    }
    REQUIRE(finalSample);
    CHECK(animator.stats().morphWeightsUpdated > 0);
    const hbn::MorphWeights& nearMorph =
        world.registry().get<hbn::MorphWeights>(world.lookup(nearId));
    const hbn::MorphWeights& farMorph =
        world.registry().get<hbn::MorphWeights>(world.lookup(farId));
    CHECK(farMorph.weights[0] == doctest::Approx(nearMorph.weights[0]).epsilon(0.001));
    CHECK(farMorph.weights[0] > 0.5f);
#endif
}

TEST_CASE("animator suppresses IK on reduced LOD samples") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId head = createJoint(world, {}, "Head", hbn::Vec3{});
    const hbn::asset::AssetGuid guid = clipGuid(0x7d);
    const hbn::PersistentId entityId =
        world.commands().create({}, [&world, &guid, head](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {head};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {guid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{100.0f, 0.0f, 0.0f};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::AnimationLOD lod;
            lod.fullRateDistance = 20.0f;
            lod.halfRateDistance = 40.0f;
            lod.lowRateDistance = 80.0f;
            lod.cullDistance = 1000.0f;
            lod.maxUpdateStride = 4;
            world.registry().emplace<hbn::AnimationLOD>(entity, std::move(lod));
            hbn::AnimationRig rig;
            rig.bones = {{hbn::AnimationBoneRole::Head, "Head"}};
            world.registry().emplace<hbn::AnimationRig>(entity, std::move(rig));
            hbn::AnimationLookAtIK ik;
            ik.target.space = hbn::AnimationIKSpace::World;
            ik.target.position = hbn::Vec3{110.0f, 0.0f, 0.0f};
            ik.maxYawDegrees = 90.0f;
            ik.maxPitchDegrees = 60.0f;
            ik.clampWeight = 1.0f;
            world.registry().emplace<hbn::AnimationLookAtIK>(entity, std::move(ik));
        });
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    animator.setViewPosition(hbn::Vec3{});
    std::string error;
    const std::vector<std::uint8_t> bytes = encodePositionClip(0.0f, 1.0f, false);
    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());
    REQUIRE(animator.decodeClip(guid, data, &error));
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(animator.stats().ikChains == 1);

    bool reducedSample = false;
    for (int frame = 1; frame <= 8; ++frame) {
        REQUIRE(animator.update(world, 0.0f, &error));
        if (animator.stats().lodReduced > 0) {
            reducedSample = true;
            CHECK(animator.stats().ikChains == 0);
            const hbn::Vec3 forward =
                rotate(jointWorld(world, world.lookup(head)).rotation, hbn::Vec3{0.0f, 0.0f, 1.0f});
            CHECK(forward.z == doctest::Approx(1.0f).epsilon(0.001));
            break;
        }
    }
    REQUIRE(reducedSample);

    animator.setViewPosition(hbn::Vec3{100.0f, 0.0f, 0.0f});
    REQUIRE(animator.update(world, 0.0f, &error));
    CHECK(animator.stats().ikChains == 1);
    const hbn::Vec3 forward =
        rotate(jointWorld(world, world.lookup(head)).rotation, hbn::Vec3{0.0f, 0.0f, 1.0f});
    CHECK(forward.x == doctest::Approx(1.0f).epsilon(0.001));
    (void)entityId;
#endif
}

TEST_CASE("animator emits marker events after LOD skipped frames") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::asset::AssetGuid guid = clipGuid(0x76);
    const hbn::PersistentId joint = createJoint(world, {}, "Root", hbn::Vec3{});
    const hbn::PersistentId owner =
        world.commands().create({}, [&world, &guid, joint](const entt::entity entity) {
            hbn::SkinBinding binding;
            binding.joints = {joint};
            binding.inverseBindMatrices = {hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {guid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{60.0f, 0.0f, 0.0f};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::AnimationLOD lod;
            lod.fullRateDistance = 20.0f;
            lod.halfRateDistance = 40.0f;
            lod.lowRateDistance = 80.0f;
            lod.cullDistance = 120.0f;
            lod.maxUpdateStride = 4;
            world.registry().emplace<hbn::AnimationLOD>(entity, lod);
        });
    world.commands().flush(world.registry());

    const std::uint64_t marker = hbn::fnv1a64("LodMarker");
    const std::vector<std::uint8_t> bytes =
        encodeMarkerPositionClip(0.0f, 0.05f, marker, 10.0f, false);
    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());
    hbn::scene::AnimatorSystem animator;
    AnimationEventRecorder recorder;
    world.events().sink<hbn::scene::AnimationEvent>().connect<&AnimationEventRecorder::onEvent>(
        recorder);
    animator.setViewPosition(hbn::Vec3{});
    std::string error;
    REQUIRE(animator.decodeClip(guid, data, &error));
    REQUIRE(animator.update(world, 0.25f, &error));
    CHECK(animator.stats().sampled == 1);
    CHECK(animator.stats().eventsFired == 0);
    bool sawSkipped = false;
    for (int frame = 2; frame <= 8; ++frame) {
        REQUIRE(animator.update(world, 0.25f, &error));
        sawSkipped = sawSkipped || animator.stats().lodSkipped > 0;
        if (animator.stats().eventsFired > 0) {
            break;
        }
    }
    CHECK(sawSkipped);
    CHECK(animator.stats().eventsFired == 1);
    world.endFrame();
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events.front().entity == world.lookup(owner));
    CHECK(recorder.events.front().name == marker);
#endif
}

TEST_CASE("animator controller JSON compiles clips parameters layers and transitions") {
    const std::string json = R"({
        "version": 1,
        "clips": [
            {"id": "idle", "asset": "guid:00000000000000000000000000000001"},
            {"id": "run", "asset": "guid:00000000000000000000000000000002"},
            {"id": "air", "asset": "guid:00000000000000000000000000000003"}
        ],
        "parameters": [
            {"name": "speed", "type": "float", "default": 0.5},
            {"name": "grounded", "type": "bool", "default": true},
            {"name": "jump", "type": "trigger"}
        ],
        "layers": [
            {
                "name": "Base",
                "states": [
                    {
                        "name": "locomotion",
                        "blendTree": {
                            "mode": "Linear1D",
                            "parameterX": "speed",
                            "synchronizePhase": true,
                            "samples": [
                                {"clip": "idle", "x": 0.0},
                                {"clip": "run", "x": 1.0}
                            ]
                        }
                    },
                    {"name": "air", "clip": "air"}
                ],
                "defaultState": "locomotion",
                "transitions": [
                    {
                        "from": "locomotion",
                        "to": "air",
                        "synchronizePhase": true,
                        "conditions": [{"parameter": "jump", "op": "Trigger"}]
                    }
                ]
            },
            {
                "name": "Upper",
                "weight": 0.5,
                "boneMask": [1.0, 0.0],
                "states": [{"name": "wave", "clip": "run"}]
            }
        ]
    })";

    hbn::scene::AnimatorControllerAsset asset;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::parseAnimatorController(json, asset, &error), error);
    REQUIRE(asset.clips.size() == 3);
    CHECK(asset.clips[0] ==
          hbn::asset::AssetGuid{{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}});
    REQUIRE(asset.graph.parameters.size() == 3);
    CHECK(asset.graph.parameters[0].name == "speed");
    CHECK(asset.graph.parameters[0].defaultValue == doctest::Approx(0.5F));
    CHECK(asset.graph.parameters[1].type == hbn::AnimationParameterType::Bool);
    CHECK(asset.graph.parameters[1].defaultBool);
    CHECK(asset.graph.parameters[2].type == hbn::AnimationParameterType::Trigger);
    REQUIRE(asset.graph.layers.size() == 2);
    REQUIRE(asset.graph.layers[0].states.size() == 2);
    CHECK(asset.graph.layers[0].name == "Base");
    CHECK(asset.graph.layers[0].states[0].name == "locomotion");
    CHECK(asset.graph.layers[0].states[0].useBlendTree);
    CHECK(asset.graph.layers[0].states[0].blendParameterX == 0);
    REQUIRE(asset.graph.layers[0].states[0].samples.size() == 2);
    CHECK(asset.graph.layers[0].states[0].samples[1].clipIndex == 1);
    CHECK(asset.graph.layers[0].states[1].clipIndex == 2);
    CHECK(asset.graph.layers[0].defaultState == 0);
    REQUIRE(asset.graph.layers[0].transitions.size() == 1);
    CHECK(asset.graph.layers[0].transitions[0].toState == 1);
    CHECK(asset.graph.layers[0].transitions[0].synchronizePhase);
    REQUIRE(asset.graph.layers[0].transitions[0].conditions.size() == 1);
    CHECK(asset.graph.layers[0].transitions[0].conditions[0].parameter == 2);
    CHECK(asset.graph.layers[0].transitions[0].conditions[0].op ==
          hbn::AnimationConditionOp::Trigger);
    CHECK(asset.graph.layers[1].weight == doctest::Approx(0.5F));
    CHECK(asset.graph.layers[1].boneMask == std::vector<float>{1.0F, 0.0F});

    std::string saved;
    REQUIRE_MESSAGE(hbn::scene::serializeAnimatorController(asset, saved, &error), error);
    hbn::scene::AnimatorControllerAsset reparsed;
    REQUIRE_MESSAGE(hbn::scene::parseAnimatorController(saved, reparsed, &error), error);
    REQUIRE(reparsed.clips.size() == asset.clips.size());
    REQUIRE(reparsed.graph.parameters.size() == asset.graph.parameters.size());
    REQUIRE(reparsed.graph.layers.size() == asset.graph.layers.size());
    CHECK(reparsed.graph.layers[0].states[0].useBlendTree);
    REQUIRE(reparsed.graph.layers[0].states[0].samples.size() == 2);
    CHECK(reparsed.graph.layers[0].states[0].samples[1].clipIndex == 1);
    REQUIRE(reparsed.graph.layers[0].transitions.size() == 1);
    CHECK(reparsed.graph.layers[0].transitions[0].conditions[0].parameter == 2);
    CHECK(reparsed.graph.layers[1].boneMask == std::vector<float>{1.0F, 0.0F});

    const std::string invalid = R"({"version":1,"clips":[],"layers":[]})";
    CHECK_FALSE(hbn::scene::parseAnimatorController(invalid, asset, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("animation graph contract has stable defaults") {
    hbn::AnimationGraph graph;
    CHECK_FALSE(graph.enabled);
    CHECK(graph.parameters.empty());
    CHECK(graph.layers.empty());
    CHECK(graph.parameterValues.empty());
    CHECK(graph.parameterFlags.empty());

    hbn::AnimationParameter parameter;
    CHECK(parameter.name.empty());
    CHECK(parameter.type == hbn::AnimationParameterType::Float);
    CHECK(parameter.defaultValue == 0.0f);
    CHECK_FALSE(parameter.defaultBool);

    hbn::AnimationGraphState state;
    CHECK(state.name.empty());
    CHECK(state.clipIndex == -1);
    CHECK_FALSE(state.useBlendTree);
    CHECK(state.blendMode == hbn::AnimationBlendMode::Linear1D);
    CHECK(state.blendParameterX == -1);
    CHECK(state.blendParameterY == -1);
    CHECK(state.synchronizePhase);
    CHECK(state.speed == 1.0f);
    CHECK(state.loop);

    hbn::AnimationTransitionCondition condition;
    CHECK(condition.parameter == -1);
    CHECK(condition.op == hbn::AnimationConditionOp::Greater);
    CHECK(condition.threshold == 0.0f);

    hbn::AnimationGraphTransition transition;
    CHECK(transition.fromState == -1);
    CHECK(transition.toState == 0);
    CHECK(transition.trigger == hbn::AnimationStateTrigger::End);
    CHECK_FALSE(transition.hasExitTime);
    CHECK(transition.exitTime == 1.0f);
    CHECK_FALSE(transition.synchronizePhase);
    CHECK(transition.fadeMode == hbn::AnimationFadeMode::FixedDuration);
    CHECK(transition.conditions.empty());

    hbn::AnimationGraphLayer layer;
    CHECK(layer.name.empty());
    CHECK_FALSE(layer.additive);
    CHECK(layer.weight == 1.0f);
    CHECK(layer.targetWeight == 1.0f);
    CHECK(layer.defaultState == 0);
    CHECK(layer.currentState == 0);
    CHECK(layer.states.empty());
    CHECK(layer.transitions.empty());

    hbn::AnimatorController controller;
    CHECK_FALSE(controller.controller.valid());
    CHECK(controller.enabled);

    hbn::scene::AnimationEvent event;
    CHECK(event.layerIndex == 0);
}

TEST_CASE("animator script parameter API sets graph float bool and triggers") {
    hbn::World world;
    const hbn::PersistentId entityId =
        world.commands().create({}, [&world](const entt::entity entity) {
            hbn::AnimationPlayer player;
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
            hbn::AnimationGraph graph;
            graph.enabled = true;
            graph.parameters = {
                hbn::AnimationParameter{"speed", hbn::AnimationParameterType::Float, 0.25f,
                                        false},
                hbn::AnimationParameter{"grounded", hbn::AnimationParameterType::Bool, 0.0f,
                                        true},
                hbn::AnimationParameter{"jump", hbn::AnimationParameterType::Trigger, 0.0f,
                                        false},
            };
            world.registry().emplace<hbn::AnimationGraph>(entity, std::move(graph));
        });
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    REQUIRE(animator.setParameterFloat(world, entityId, "speed", 1.5f, &error));
    float speed = 0.0f;
    REQUIRE(animator.tryGetParameterFloat(world, entityId, "speed", speed, &error));
    CHECK(speed == doctest::Approx(1.5f));
    REQUIRE(animator.setParameterBool(world, entityId, "grounded", false, &error));
    bool grounded = true;
    REQUIRE(animator.tryGetParameterBool(world, entityId, "grounded", grounded, &error));
    CHECK_FALSE(grounded);
    REQUIRE(animator.setTrigger(world, entityId, "jump", &error));
    const entt::entity entity = world.lookup(entityId);
    const hbn::AnimationGraph& graph =
        world.registry().get<hbn::AnimationGraph>(entity);
    REQUIRE(graph.parameterValues.size() == 3);
    CHECK(graph.parameterValues[2] == 1.0f);
    REQUIRE(animator.resetTrigger(world, entityId, "jump", &error));
    CHECK(graph.parameterValues[2] == 0.0f);
    CHECK_FALSE(animator.setParameterFloat(world, entityId, "missing", 1.0f, &error));
    CHECK_FALSE(animator.setParameterFloat(world, entityId, "grounded", 1.0f, &error));
    CHECK(graph.parameterValues[1] == 0.0f);
}

TEST_CASE("animator script state API reports graph layer state") {
    hbn::World world;
    const hbn::PersistentId entityId =
        world.commands().create({}, [&world](const entt::entity entity) {
            hbn::AnimationPlayer player;
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
            hbn::AnimationGraph graph;
            graph.enabled = true;
            hbn::AnimationGraphLayer layer;
            layer.name = "Base";
            layer.currentState = 0;
            layer.time = 0.5F;
            layer.weight = 0.75F;
            layer.targetWeight = 1.0F;
            hbn::AnimationGraphState state;
            state.name = "idle";
            state.clipIndex = 3;
            state.speed = 1.25F;
            layer.states.push_back(std::move(state));
            graph.layers.push_back(std::move(layer));
            world.registry().emplace<hbn::AnimationGraph>(entity, std::move(graph));
        });
    world.commands().flush(world.registry());

    hbn::scene::AnimatorSystem animator;
    hbn::scene::AnimatorLayerState state;
    std::string error;
    REQUIRE(animator.tryGetLayerState(world, entityId, 0, state, &error));
    CHECK(state.valid);
    CHECK(state.clipIndex == 3);
    CHECK(state.time == doctest::Approx(0.5F));
    CHECK(state.speed == doctest::Approx(1.25F));
    CHECK(state.weight == doctest::Approx(0.75F));
    CHECK_FALSE(animator.tryGetLayerState(world, entityId, 1, state, &error));
}

TEST_CASE("animator samples a humanoid clip through an animation rig avatar") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::World world;
    const hbn::PersistentId hips = createJoint(world, {}, "Hips", hbn::Vec3{0.0f, 1.0f, 0.0f});
    const hbn::PersistentId spine =
        createJoint(world, hips, "Spine", hbn::Vec3{0.0f, 0.2f, 0.0f});

    const hbn::asset::AssetGuid guid = clipGuid(0x77);
    const hbn::PersistentId ownerId =
        world.commands().create({}, [&world, &guid, hips, spine](const entt::entity entity) {
            hbn::LocalTransform transform;
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::SkinBinding binding;
            binding.joints = {hips, spine};
            binding.inverseBindMatrices = {hbn::Mat4::identity(), hbn::Mat4::identity()};
            world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
            hbn::AnimationPlayer player;
            player.clips = {guid};
            world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
            hbn::AnimationRig rig;
            rig.bones = {{hbn::AnimationBoneRole::Hips, "Hips"},
                         {hbn::AnimationBoneRole::Spine, "Spine"}};
            world.registry().emplace<hbn::AnimationRig>(entity, std::move(rig));
        });
    world.commands().flush(world.registry());

    anim::HumanoidClip clip;
    clip.length = 1.0f;
    clip.muscles.resize(95);
    clip.muscles[0].keys = {
        anim::Keyframe{0.0f, 0.0f, 0.0f, 0.0f},
        anim::Keyframe{1.0f, 0.5f, 0.0f, 0.0f},
    };
    const std::vector<std::uint8_t> bytes = anim::encodeClip(clip);
    REQUIRE_FALSE(bytes.empty());
    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    REQUIRE(animator.decodeClip(guid, data, &error));
    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(error.empty());
    CHECK(animator.stats().failed == 0);

    const hbn::LocalTransform& spineTransform =
        world.registry().get<hbn::LocalTransform>(world.lookup(spine));
    CHECK(std::abs(spineTransform.rotation.x) > 0.01f);
    CHECK(world.registry().valid(world.lookup(ownerId)));
#endif
}
