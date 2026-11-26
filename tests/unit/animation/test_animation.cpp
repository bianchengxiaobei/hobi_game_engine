#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstddef>
#include <limits>
#include <span>
#include <string>
#include <vector>

#include <hbn/animation/animation.hpp>
#include <hbn/core/ids.hpp>

#if defined(HBN_HAS_ANIM)
#include <anim/clip/Clip.h>
#include <anim/clip/ClipIO.h>
#include <anim/core/Hash.h>
#include <anim/core/Math.h>
#include <anim/skeleton/Skeleton.h>
#endif

TEST_CASE("animation clip decodes and samples a bone local clip") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    anim::Skeleton skeleton;
    REQUIRE(skeleton.addBone(anim::hashString("Root"), -1, anim::Transform::identity()) >= 0);
    anim::Transform hipsRest;
    hipsRest.translation = anim::Vec3(9.0f, 2.0f, 3.0f);
    REQUIRE(skeleton.addBone(anim::hashString("Hips"), 0, hipsRest) >= 0);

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

    anim::PropertyChannel property;
    property.path = anim::hashString("Body");
    property.attribute = anim::hashString("Shift");
    property.curve.keys = {
        anim::Keyframe{0.0f, 0.0f, 0.0f, 0.0f},
        anim::Keyframe{1.0f, 1.0f, 0.0f, 0.0f},
    };
    clip.properties.push_back(property);

    const std::vector<std::uint8_t> bytes = anim::encodeClip(clip);
    REQUIRE_FALSE(bytes.empty());
    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());
    std::string error;
    const std::unique_ptr<hbn::animation::AnimationClip> decoded =
        hbn::animation::AnimationClip::decode(data, &error);
    REQUIRE(decoded != nullptr);
    CHECK(error.empty());
    CHECK(decoded->valid());
    CHECK(decoded->duration() == doctest::Approx(1.0f));
    CHECK_FALSE(decoded->looping());
    REQUIRE(decoded->properties().size() == 1);
    CHECK(decoded->properties()[0].path == hbn::fnv1a64("Body"));
    CHECK(decoded->properties()[0].attribute == hbn::fnv1a64("Shift"));
    float propertyValue = 0.0f;
    REQUIRE(decoded->sampleProperty(0, 0.5f, propertyValue, &error));
    CHECK(propertyValue == doctest::Approx(0.5f));
    CHECK_FALSE(decoded->sampleProperty(1, 0.5f, propertyValue, &error));
    CHECK_FALSE(
        decoded->sampleProperty(0, std::numeric_limits<float>::quiet_NaN(), propertyValue, &error));

    hbn::animation::Skeleton target;
    hbn::animation::Bone root;
    root.name = "Root";
    target.bones.push_back(root);
    hbn::animation::Bone hips;
    hips.name = "Hips";
    hips.parent = 0;
    hips.translation = hbn::Vec3{9.0f, 2.0f, 3.0f};
    target.bones.push_back(hips);
    REQUIRE(target.validate(&error));

    hbn::animation::Pose pose;
    REQUIRE(decoded->sample(target, 0.5f, pose, &error));
    REQUIRE(pose.matches(target));
    CHECK(pose.locals[1].translation.x == doctest::Approx(5.0f));
    CHECK(pose.locals[1].translation.y == doctest::Approx(2.0f));
    CHECK(pose.locals[1].translation.z == doctest::Approx(3.0f));

    std::unique_ptr<hbn::animation::AnimationClip::Sampler> sampler =
        decoded->makeSampler(target, &error);
    REQUIRE(sampler != nullptr);
    hbn::animation::Pose sampled;
    REQUIRE(decoded->sample(*sampler, 0.25f, sampled, &error));
    CHECK(sampled.locals[1].translation.x == doctest::Approx(2.5f));
    REQUIRE(decoded->sample(*sampler, 0.75f, sampled, &error));
    CHECK(sampled.locals[1].translation.x == doctest::Approx(7.5f));

    hbn::animation::Skeleton invalid;
    hbn::animation::Bone child;
    child.parent = 1;
    invalid.bones.push_back(child);
    CHECK_FALSE(invalid.validate(&error));
    CHECK_FALSE(decoded->sample(invalid, 0.0f, pose, &error));
    CHECK_FALSE(error.empty());
    CHECK(decoded->makeSampler(invalid, &error) == nullptr);

    CHECK(hbn::animation::AnimationClip::decode({}, &error) == nullptr);
#endif
}
