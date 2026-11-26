#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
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

hbn::asset::AssetGuid clipGuid() {
    hbn::asset::AssetGuid guid;
    guid.bytes[0] = 0x42;
    guid.bytes[15] = 0x5a;
    return guid;
}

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
    const std::vector<std::uint8_t> bytes = anim::encodeClip(clip);
    REQUIRE_FALSE(bytes.empty());
    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());

    hbn::scene::AnimatorSystem animator;
    std::string error;
    REQUIRE(animator.decodeClip(guid, data, &error));
    CHECK(error.empty());
    REQUIRE(animator.update(world, 0.5f, &error));
    CHECK(error.empty());
    CHECK(animator.stats().animators == 1);
    CHECK(animator.stats().sampled == 1);
    CHECK(animator.stats().bonesWritten == 2);
    CHECK(animator.stats().failed == 0);

    const hbn::LocalTransform& hips =
        world.registry().get<hbn::LocalTransform>(world.lookup(childJoint));
    CHECK(hips.position.x == doctest::Approx(5.0f));
    CHECK(hips.position.y == doctest::Approx(2.0f));
    CHECK(hips.position.z == doctest::Approx(3.0f));
    CHECK(world.registry().get<hbn::AnimationPlayer>(world.lookup(renderableId)).time ==
          doctest::Approx(0.5f));

    REQUIRE(animator.update(world, 0.75f, &error));
    CHECK(hips.position.x == doctest::Approx(10.0f));
    CHECK_FALSE(world.registry().get<hbn::AnimationPlayer>(world.lookup(renderableId)).playing);
    CHECK(world.registry().get<hbn::AnimationPlayer>(world.lookup(renderableId)).time ==
          doctest::Approx(1.0f));

    REQUIRE(animator.update(world, 1.0f, &error));
    CHECK(hips.position.x == doctest::Approx(10.0f));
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
