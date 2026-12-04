#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <future>
#include <limits>
#include <span>
#include <string>
#include <vector>

#include <hbn/animation/abh_format.hpp>
#include <hbn/animation/animation.hpp>
#include <hbn/animation/authoring.hpp>
#include <hbn/animation/humanoid.hpp>
#include <hbn/animation/ik.hpp>
#include <hbn/core/ids.hpp>

#if defined(HBN_HAS_ANIM)
#include <anim/clip/Clip.h>
#include <anim/clip/ClipIO.h>
#include <anim/core/Hash.h>
#include <anim/core/Math.h>
#include <anim/skeleton/Skeleton.h>
#endif

namespace {

hbn::Quat multiply(const hbn::Quat& lhs, const hbn::Quat& rhs) {
    return hbn::Quat{lhs.w * rhs.x + lhs.x * rhs.w + lhs.y * rhs.z - lhs.z * rhs.y,
                     lhs.w * rhs.y - lhs.x * rhs.z + lhs.y * rhs.w + lhs.z * rhs.x,
                     lhs.w * rhs.z + lhs.x * rhs.y - lhs.y * rhs.x + lhs.z * rhs.w,
                     lhs.w * rhs.w - lhs.x * rhs.x - lhs.y * rhs.y - lhs.z * rhs.z};
}

hbn::Vec3 rotate(const hbn::Quat& rotation, const hbn::Vec3& value) {
    const hbn::Quat q = rotation;
    const hbn::Vec3 u{q.x, q.y, q.z};
    const hbn::Vec3 uv{u.y * value.z - u.z * value.y, u.z * value.x - u.x * value.z,
                       u.x * value.y - u.y * value.x};
    const hbn::Vec3 uuv{u.y * uv.z - u.z * uv.y, u.z * uv.x - u.x * uv.z, u.x * uv.y - u.y * uv.x};
    return hbn::Vec3{value.x + 2.0f * (q.w * uv.x + uuv.x), value.y + 2.0f * (q.w * uv.y + uuv.y),
                     value.z + 2.0f * (q.w * uv.z + uuv.z)};
}

struct ChainWorld {
    hbn::Vec3 position{};
    hbn::Quat rotation{};
};

ChainWorld chainWorld(const hbn::animation::Skeleton& skeleton, const hbn::animation::Pose& pose,
                      const std::size_t index) {
    const hbn::animation::Pose::Local& local = pose.locals[index];
    const std::int32_t parent = skeleton.bones[index].parent;
    if (parent < 0) {
        return ChainWorld{local.translation, local.rotation};
    }
    const ChainWorld parentWorld = chainWorld(skeleton, pose, static_cast<std::size_t>(parent));
    const hbn::Vec3 offset = rotate(parentWorld.rotation, local.translation);
    return ChainWorld{hbn::Vec3{parentWorld.position.x + offset.x,
                                parentWorld.position.y + offset.y,
                                parentWorld.position.z + offset.z},
                      multiply(parentWorld.rotation, local.rotation)};
}

} // namespace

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
TEST_CASE("animation clip decodes an abh container") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    anim::BoneLocalClip clip;
    clip.length = 2.0f;
    clip.looping = true;
    anim::BoneChannel channel;
    channel.boneIndex = 0;
    channel.hasPosition = 1;
    channel.position[0].keys = {anim::Keyframe{0.0f, 0.0f, 0.0f, 0.0f},
                                anim::Keyframe{2.0f, 4.0f, 0.0f, 0.0f}};
    clip.channels.push_back(channel);

    const std::vector<std::uint8_t> payloadBytes = anim::encodeClip(clip);
    REQUIRE_FALSE(payloadBytes.empty());
    const std::span<const std::byte> payload(
        reinterpret_cast<const std::byte*>(payloadBytes.data()), payloadBytes.size());

    hbn::animation::abh::Header header;
    header.sourceHash = hbn::animation::abh::hashBytes(payload);
    header.sourceBytes = payloadBytes.size();
    header.payloadBytes = payloadBytes.size();
    header.originalKeys = 2;
    header.reducedKeys = 2;
    header.epsilon = 1.0e-3f;
    header.payloadHash = hbn::animation::abh::hashBytes(payload);

    const auto makeContainer = [&payload](const hbn::animation::abh::Header& value) {
        const auto headerBytes = hbn::animation::abh::encodeHeader(value);
        std::vector<std::byte> container(headerBytes.begin(), headerBytes.end());
        container.insert(container.end(), payload.begin(), payload.end());
        return container;
    };

    std::string error;
    const std::vector<std::byte> container = makeContainer(header);
    const std::unique_ptr<hbn::animation::AnimationClip> decoded =
        hbn::animation::AnimationClip::decode(container, &error);
    REQUIRE(decoded != nullptr);
    CHECK(error.empty());
    CHECK(decoded->valid());
    CHECK(decoded->duration() == doctest::Approx(2.0f));
    CHECK(decoded->looping());

    hbn::animation::abh::Header corrupt = header;
    corrupt.payloadHash ^= 1ull;
    const std::vector<std::byte> corruptContainer = makeContainer(corrupt);
    error.clear();
    CHECK(hbn::animation::AnimationClip::decode(corruptContainer, &error) == nullptr);
    CHECK_FALSE(error.empty());
#endif
}

TEST_CASE("animation clip decodes a chunked abh container") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    anim::BoneLocalClip clip;
    clip.length = 1.0f;
    anim::BoneChannel channel;
    channel.boneIndex = 0;
    channel.hasPosition = 1;
    channel.position[0].keys = {anim::Keyframe{0.0f, 0.0f, 0.0f, 0.0f},
                                anim::Keyframe{1.0f, 3.0f, 0.0f, 0.0f}};
    clip.channels.push_back(channel);

    const std::vector<std::uint8_t> payloadBytes = anim::encodeClip(clip);
    REQUIRE_FALSE(payloadBytes.empty());
    const std::span<const std::byte> payload(
        reinterpret_cast<const std::byte*>(payloadBytes.data()), payloadBytes.size());
    std::vector<hbn::animation::abh::Chunk> chunks;
    const std::vector<std::byte> chunked =
        hbn::animation::abh::buildChunkedPayload(payload, 64, chunks);
    REQUIRE(chunks.size() > 1);

    hbn::animation::abh::Header header;
    header.flags = hbn::animation::abh::kFlagChunkedPayload;
    header.sourceHash = hbn::animation::abh::hashBytes(payload);
    header.sourceBytes = payloadBytes.size();
    header.payloadBytes = chunked.size();
    header.originalKeys = 2;
    header.reducedKeys = 2;
    header.payloadHash = hbn::animation::abh::hashBytes(chunked);

    const auto headerBytes = hbn::animation::abh::encodeHeader(header);
    std::vector<std::byte> container(headerBytes.begin(), headerBytes.end());
    container.insert(container.end(), chunked.begin(), chunked.end());

    std::string error;
    const std::unique_ptr<hbn::animation::AnimationClip> decoded =
        hbn::animation::AnimationClip::decode(container, &error);
    REQUIRE(decoded != nullptr);
    CHECK(error.empty());
    CHECK(decoded->valid());
    CHECK(decoded->duration() == doctest::Approx(1.0f));

    container[headerBytes.size() + 12] ^= std::byte{0x5a};
    error.clear();
    CHECK(hbn::animation::AnimationClip::decode(container, &error) == nullptr);
    CHECK_FALSE(error.empty());
#endif
}

TEST_CASE("animation clip decodes asynchronously") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    anim::BoneLocalClip clip;
    clip.length = 1.0f;
    anim::BoneChannel channel;
    channel.boneIndex = 0;
    channel.hasPosition = 1;
    channel.position[0].keys = {anim::Keyframe{0.0f, 0.0f, 0.0f, 0.0f},
                                anim::Keyframe{1.0f, 2.0f, 0.0f, 0.0f}};
    clip.channels.push_back(channel);
    const std::vector<std::uint8_t> payloadBytes = anim::encodeClip(clip);
    REQUIRE_FALSE(payloadBytes.empty());
    std::vector<std::byte> bytes(payloadBytes.size());
    for (std::size_t index = 0; index < payloadBytes.size(); ++index) {
        bytes[index] = std::byte{payloadBytes[index]};
    }

    std::future<hbn::animation::AnimationClip::DecodeResult> future =
        hbn::animation::AnimationClip::decodeAsync(std::move(bytes));
    hbn::animation::AnimationClip::DecodeResult result = future.get();
    REQUIRE(result.clip != nullptr);
    CHECK(result.error.empty());
    CHECK(result.clip->valid());
    CHECK(result.clip->duration() == doctest::Approx(1.0f));

    hbn::animation::AnimationClip::DecodeResult invalid =
        hbn::animation::AnimationClip::decodeAsync({}).get();
    CHECK(invalid.clip == nullptr);
    CHECK_FALSE(invalid.error.empty());
#endif
}

TEST_CASE("two-bone IK reaches targets and clamps unreachable chains") {
    hbn::animation::Skeleton skeleton;
    hbn::animation::Bone top;
    top.name = "UpperArm";
    skeleton.bones.push_back(top);
    hbn::animation::Bone mid;
    mid.name = "ForeArm";
    mid.parent = 0;
    mid.translation = {1.0f, 0.0f, 0.0f};
    skeleton.bones.push_back(mid);
    hbn::animation::Bone low;
    low.name = "Hand";
    low.parent = 1;
    low.translation = {1.0f, 0.0f, 0.0f};
    skeleton.bones.push_back(low);

    hbn::animation::Pose pose;
    pose.locals.resize(3);
    pose.locals[0].translation = {0.0f, 0.0f, 0.0f};
    pose.locals[1].translation = {1.0f, 0.0f, 0.0f};
    pose.locals[2].translation = {1.0f, 0.0f, 0.0f};
    for (hbn::animation::Pose::Local& local : pose.locals)
        local.rotation = hbn::Quat::identity();

    std::string error;
    hbn::animation::Pose untouched = pose;
    REQUIRE(hbn::animation::solveTwoBoneIK(untouched, skeleton, 0, 1, 2, {1.0f, 1.0f, 0.0f}, 0.0f,
                                           &error));
    CHECK(chainWorld(skeleton, untouched, 2).position.x == doctest::Approx(2.0f));

    REQUIRE(
        hbn::animation::solveTwoBoneIK(pose, skeleton, 0, 1, 2, {1.0f, 1.0f, 0.0f}, 1.0f, &error));
    const ChainWorld reached = chainWorld(skeleton, pose, 2);
    CHECK(std::abs(reached.position.x - 1.0f) < 1.0e-3f);
    CHECK(std::abs(reached.position.y - 1.0f) < 1.0e-3f);

    hbn::animation::Pose clamped = untouched;
    REQUIRE(hbn::animation::solveTwoBoneIK(clamped, skeleton, 0, 1, 2, {10.0f, 0.0f, 0.0f}, 1.0f,
                                           &error));
    const ChainWorld end = chainWorld(skeleton, clamped, 2);
    CHECK(end.position.x == doctest::Approx(2.0f).epsilon(1.0e-3f));
    CHECK(std::abs(end.position.y) < 1.0e-3f);
}

TEST_CASE("two-bone IK rejects invalid chains and mismatched poses") {
    hbn::animation::Skeleton skeleton;
    hbn::animation::Bone top;
    top.name = "Top";
    skeleton.bones.push_back(top);
    hbn::animation::Bone mid;
    mid.name = "Mid";
    mid.parent = 0;
    mid.translation = {1.0f, 0.0f, 0.0f};
    skeleton.bones.push_back(mid);
    hbn::animation::Bone low;
    low.name = "Low";
    low.parent = 1;
    low.translation = {1.0f, 0.0f, 0.0f};
    skeleton.bones.push_back(low);

    std::string error;
    hbn::animation::Pose shortPose;
    shortPose.locals.resize(2);
    CHECK_FALSE(hbn::animation::solveTwoBoneIK(shortPose, skeleton, 0, 1, 2, {1.0f, 0.0f, 0.0f},
                                               1.0f, &error));
    CHECK_FALSE(error.empty());

    hbn::animation::Pose pose;
    pose.locals.resize(3);
    for (hbn::animation::Pose::Local& local : pose.locals)
        local.rotation = hbn::Quat::identity();
    error.clear();
    CHECK_FALSE(
        hbn::animation::solveTwoBoneIK(pose, skeleton, 0, 2, 1, {1.0f, 0.0f, 0.0f}, 1.0f, &error));
    CHECK_FALSE(error.empty());

    error.clear();
    CHECK_FALSE(hbn::animation::solveTwoBoneIK(
        pose, skeleton, 0, 1, 2, {std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f}, 1.0f,
        &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("authoring clip round-trips bones properties morphs and events") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    anim::BoneLocalClip source;
    source.length = 1.25F;
    source.looping = true;
    source.averageSpeed = 0.5F;
    anim::BoneChannel bone;
    bone.boneIndex = 2;
    bone.hasPosition = 1;
    bone.position[0].preWrap = anim::WrapMode::Loop;
    bone.position[0].keys = {
        anim::Keyframe{0.0F, 1.0F, 1.0F, 2.0F},
        anim::Keyframe{1.25F, 3.0F, 3.0F, 1.0F},
    };
    source.channels.push_back(bone);
    anim::PropertyChannel property;
    property.path = anim::hashString("Mesh");
    property.attribute = anim::hashString("Shift");
    property.curve.keys = {
        anim::Keyframe{0.0F, 0.25F, 0.0F, 0.0F},
        anim::Keyframe{1.25F, 0.75F, 0.0F, 0.0F},
    };
    source.properties.push_back(property);
    source.markers.push_back(anim::EventMarker{0.5F, anim::hashString("Hit")});
    const std::vector<std::uint8_t> bytes = anim::encodeClip(source);
    REQUIRE_FALSE(bytes.empty());

    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());
    hbn::animation::AuthoringClip decoded;
    bool compressed = true;
    std::string error;
    REQUIRE_MESSAGE(hbn::animation::decodeAuthoringClip(data, decoded, &compressed, &error), error);
    CHECK_FALSE(compressed);
    CHECK(decoded.length == doctest::Approx(1.25F));
    CHECK(decoded.looping);
    CHECK(decoded.averageSpeed == doctest::Approx(0.5F));
    REQUIRE(decoded.bones.size() == 1);
    CHECK(decoded.bones[0].boneIndex == 2);
    CHECK(decoded.bones[0].hasPosition);
    REQUIRE(decoded.bones[0].position[0].keys.size() == 2);
    CHECK(decoded.bones[0].position[0].preWrap ==
          hbn::animation::AuthoringWrapMode::Loop);
    CHECK(decoded.bones[0].position[0].keys[1].value == doctest::Approx(3.0F));
    REQUIRE(decoded.properties.size() == 1);
    CHECK(decoded.properties[0].attribute == anim::hashString("Shift"));
    REQUIRE(decoded.events.size() == 1);
    CHECK(decoded.events[0].nameHash == anim::hashString("Hit"));

    hbn::animation::AuthoringMorphChannel morph;
    morph.morphIndex = 3;
    morph.curve.keys = {
        hbn::animation::AuthoringKeyframe{0.0F, 0.1F},
        hbn::animation::AuthoringKeyframe{1.25F, 0.9F},
    };
    decoded.morphs.push_back(morph);
    std::vector<std::byte> plain;
    REQUIRE_MESSAGE(hbn::animation::encodeAuthoringClip(decoded, false, plain, &error), error);
    hbn::animation::AuthoringClip plainDecoded;
    compressed = true;
    REQUIRE_MESSAGE(
        hbn::animation::decodeAuthoringClip(plain, plainDecoded, &compressed, &error), error);
    CHECK_FALSE(compressed);
    REQUIRE(plainDecoded.morphs.size() == 1);
    CHECK(plainDecoded.morphs[0].morphIndex == 3);
    CHECK(plainDecoded.morphs[0].curve.keys[1].value == doctest::Approx(0.9F));

    std::vector<std::byte> packed;
    REQUIRE_MESSAGE(hbn::animation::encodeAuthoringClip(decoded, true, packed, &error), error);
    hbn::animation::AuthoringClip packedDecoded;
    compressed = false;
    REQUIRE_MESSAGE(
        hbn::animation::decodeAuthoringClip(packed, packedDecoded, &compressed, &error), error);
    CHECK(compressed);
    CHECK(packedDecoded.length == doctest::Approx(1.25F));
    REQUIRE(packedDecoded.bones.size() == 1);
    CHECK(packedDecoded.bones[0].position[0].keys[0].value == doctest::Approx(1.0F));
#endif
}

TEST_CASE("humanoid clip samples through an avatar and bakes to bone local") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::animation::Skeleton skeleton;
    skeleton.bones.push_back(hbn::animation::Bone{
        "Hips", -1, hbn::Vec3{0.0f, 1.0f, 0.0f}, hbn::Quat::identity(),
        hbn::Vec3{1.0f, 1.0f, 1.0f}, hbn::Mat4::identity()});
    skeleton.bones.push_back(hbn::animation::Bone{
        "Spine", 0, hbn::Vec3{0.0f, 0.2f, 0.0f}, hbn::Quat::identity(),
        hbn::Vec3{1.0f, 1.0f, 1.0f}, hbn::Mat4::identity()});

    hbn::animation::HumanoidAvatarDesc desc;
    desc.bones.push_back({"Hips", "Hips"});
    desc.bones.push_back({"Spine", "Spine"});
    hbn::animation::HumanoidAvatar avatar;
    std::string error;
    REQUIRE_MESSAGE(hbn::animation::buildHumanoidAvatar(skeleton, desc, avatar, &error), error);

    hbn::animation::AuthoringClip authored;
    authored.humanoid = true;
    authored.length = 1.0f;
    authored.humanoidData.muscles.resize(95);
    authored.humanoidData.muscles[0].keys = {
        hbn::animation::AuthoringKeyframe{0.0f, 0.0f},
        hbn::animation::AuthoringKeyframe{1.0f, 0.5f},
    };
    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(
        hbn::animation::encodeAuthoringClip(authored, false, bytes, &error), error);
    hbn::animation::AuthoringClip decodedAuthoring;
    REQUIRE_MESSAGE(
        hbn::animation::decodeAuthoringClip(bytes, decodedAuthoring, nullptr, &error), error);
    CHECK(decodedAuthoring.humanoid);
    REQUIRE(decodedAuthoring.humanoidData.muscles.size() == 95);

    const std::span<const std::byte> data(bytes.data(), bytes.size());
    const std::unique_ptr<hbn::animation::AnimationClip> clip =
        hbn::animation::AnimationClip::decode(data, &error);
    REQUIRE(clip != nullptr);
    CHECK(clip->valid());

    CHECK(clip->makeSampler(skeleton, &error) == nullptr);
    CHECK(error.find("HumanoidAvatar") != std::string::npos);

    hbn::animation::Pose pose;
    REQUIRE_MESSAGE(clip->sample(skeleton, avatar, 0.5f, pose, &error), error);
    REQUIRE(pose.matches(skeleton));
    CHECK(std::abs(pose.locals[1].rotation.x) > 0.01f);

    hbn::animation::AuthoringClip baked;
    REQUIRE_MESSAGE(
        hbn::animation::bakeHumanoidClip(*clip, avatar, skeleton, 10.0f, baked, &error), error);
    CHECK_FALSE(baked.humanoid);
    REQUIRE(baked.bones.size() == skeleton.bones.size());
    CHECK(baked.bones[0].hasPosition);
    CHECK(baked.bones[0].position[0].keys.size() == 11);

    std::vector<std::byte> bakedBytes;
    REQUIRE_MESSAGE(
        hbn::animation::encodeAuthoringClip(baked, false, bakedBytes, &error), error);
    const std::span<const std::byte> bakedData(bakedBytes.data(), bakedBytes.size());
    const std::unique_ptr<hbn::animation::AnimationClip> bakedClip =
        hbn::animation::AnimationClip::decode(bakedData, &error);
    REQUIRE(bakedClip != nullptr);
    hbn::animation::Pose bakedPose;
    REQUIRE_MESSAGE(bakedClip->sample(skeleton, 0.5f, bakedPose, &error), error);
    CHECK(bakedPose.locals[1].rotation.x == doctest::Approx(pose.locals[1].rotation.x));
    CHECK(bakedPose.locals[1].rotation.w == doctest::Approx(pose.locals[1].rotation.w));
#endif
}

TEST_CASE("authoring humanoid clip round-trips root and muscle curves") {
#if !defined(HBN_HAS_ANIM)
    MESSAGE("AnimancerCpp is unavailable");
#else
    hbn::animation::AuthoringClip clip;
    clip.humanoid = true;
    clip.length = 0.5f;
    clip.humanoidData.muscles.resize(95);
    clip.humanoidData.muscles[0].keys = {
        hbn::animation::AuthoringKeyframe{0.0f, 0.1f},
        hbn::animation::AuthoringKeyframe{0.5f, 0.9f},
    };
    clip.humanoidData.hasRootT = true;
    clip.humanoidData.rootT[1].keys = {
        hbn::animation::AuthoringKeyframe{0.0f, 1.0f},
        hbn::animation::AuthoringKeyframe{0.5f, 2.0f},
    };
    std::vector<std::byte> bytes;
    std::string error;
    REQUIRE_MESSAGE(
        hbn::animation::encodeAuthoringClip(clip, true, bytes, &error), error);
    hbn::animation::AuthoringClip decoded;
    bool compressed = false;
    REQUIRE_MESSAGE(
        hbn::animation::decodeAuthoringClip(bytes, decoded, &compressed, &error), error);
    CHECK(compressed);
    CHECK(decoded.humanoid);
    REQUIRE(decoded.humanoidData.muscles.size() == 95);
    CHECK(decoded.humanoidData.muscles[0].keys[1].value == doctest::Approx(0.9f));
    CHECK(decoded.humanoidData.hasRootT);
    REQUIRE(decoded.humanoidData.rootT[1].keys.size() == 2);
    CHECK(decoded.humanoidData.rootT[1].keys[1].value == doctest::Approx(2.0f));
#endif
}

TEST_CASE("authoring clip contract has stable defaults") {
    hbn::animation::AuthoringClip clip;
    CHECK_FALSE(clip.humanoid);
    CHECK(clip.length == 0.0f);
    CHECK_FALSE(clip.looping);
    CHECK(clip.averageSpeed == 0.0f);
    CHECK(clip.bones.empty());
    CHECK(clip.properties.empty());
    CHECK(clip.morphs.empty());
    CHECK(clip.events.empty());
    CHECK(clip.humanoidData.muscles.empty());
    CHECK_FALSE(clip.humanoidData.hasRootT);
    CHECK_FALSE(clip.humanoidData.hasHandQ);

    hbn::animation::AuthoringBoneChannel bone;
    CHECK(bone.boneIndex == -1);
    CHECK_FALSE(bone.hasPosition);
    CHECK_FALSE(bone.hasRotation);
    CHECK_FALSE(bone.hasScale);
    CHECK(bone.position[0].keys.empty());
    CHECK(bone.rotation[0].keys.empty());
    CHECK(bone.scale[0].keys.empty());

    hbn::animation::AuthoringKeyframe key;
    CHECK(key.time == 0.0f);
    CHECK(key.value == 0.0f);
    CHECK(key.inWeight == doctest::Approx(1.0f / 3.0f));
    CHECK(key.outWeight == doctest::Approx(1.0f / 3.0f));
    CHECK_FALSE(key.constant);

    hbn::animation::AuthoringCurve curve;
    CHECK(curve.preWrap == hbn::animation::AuthoringWrapMode::ClampForever);
    CHECK(curve.postWrap == hbn::animation::AuthoringWrapMode::ClampForever);

    hbn::animation::AuthoringMorphChannel morph;
    CHECK(morph.morphIndex == 0u);
    CHECK(morph.curve.keys.empty());
}
