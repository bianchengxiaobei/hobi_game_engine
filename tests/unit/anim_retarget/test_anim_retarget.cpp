#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "AbWriter.h"
#include "AnimRetarget.h"
#include "AvatarBuilder.h"
#include "SkeletonLoader.h"

#include "anim/clip/ClipIO.h"
#include "anim/core/Hash.h"
#include "anim/core/Math.h"

namespace {

using hbn::anim_retarget::RetargetReport;
using hbn::anim_retarget::RetargetSettings;

struct Rig {
    anim::converter::SkeletonAsset skeleton;
    anim::converter::AvatarConfig config;
    anim::HumanoidAvatar avatar;
};

int addBone(Rig& rig, const char* name, int parent, const anim::Vec3& translation) {
    const int index =
        rig.skeleton.skeleton.addBone(anim::hashString(name), parent, anim::Transform{translation});
    REQUIRE(index == static_cast<int>(rig.skeleton.boneNames.size()));
    rig.skeleton.boneNames.emplace_back(name);
    return index;
}

Rig makeRig(float scale, bool omitLeftHand = false) {
    Rig rig;
    const auto position = [scale](float x, float y, float z) {
        return anim::Vec3{x * scale, y * scale, z * scale};
    };

    const int root = addBone(rig, "Root", -1, position(0.0f, 0.0f, 0.0f));
    const int hips = addBone(rig, "Hips", root, position(0.0f, 1.0f, 0.0f));
    const int spine = addBone(rig, "Spine", hips, position(0.0f, 0.2f, 0.0f));
    const int chest = addBone(rig, "Chest", spine, position(0.0f, 0.2f, 0.0f));
    const int neck = addBone(rig, "Neck", chest, position(0.0f, 0.2f, 0.0f));
    const int head = addBone(rig, "Head", neck, position(0.0f, 0.2f, 0.0f));

    const int leftShoulder = addBone(rig, "LeftShoulder", chest, position(0.15f, 0.1f, 0.0f));
    const int leftUpperArm = addBone(rig, "LeftUpperArm", leftShoulder, position(0.1f, 0.0f, 0.0f));
    const int leftLowerArm = addBone(rig, "LeftLowerArm", leftUpperArm, position(0.3f, 0.0f, 0.0f));
    const int leftHand = addBone(rig, "LeftHand", leftLowerArm, position(0.3f, 0.0f, 0.0f));

    const int rightShoulder = addBone(rig, "RightShoulder", chest, position(-0.15f, 0.1f, 0.0f));
    const int rightUpperArm =
        addBone(rig, "RightUpperArm", rightShoulder, position(-0.1f, 0.0f, 0.0f));
    const int rightLowerArm =
        addBone(rig, "RightLowerArm", rightUpperArm, position(-0.3f, 0.0f, 0.0f));
    const int rightHand = addBone(rig, "RightHand", rightLowerArm, position(-0.3f, 0.0f, 0.0f));

    const int leftUpperLeg = addBone(rig, "LeftUpperLeg", hips, position(0.1f, -0.05f, 0.0f));
    const int leftLowerLeg =
        addBone(rig, "LeftLowerLeg", leftUpperLeg, position(0.0f, -0.45f, 0.0f));
    const int leftFoot = addBone(rig, "LeftFoot", leftLowerLeg, position(0.0f, -0.45f, 0.0f));

    const int rightUpperLeg = addBone(rig, "RightUpperLeg", hips, position(-0.1f, -0.05f, 0.0f));
    const int rightLowerLeg =
        addBone(rig, "RightLowerLeg", rightUpperLeg, position(0.0f, -0.45f, 0.0f));
    const int rightFoot = addBone(rig, "RightFoot", rightLowerLeg, position(0.0f, -0.45f, 0.0f));

    auto& names = rig.config.boneNames;
    names[static_cast<std::size_t>(anim::humanBoneIndex(anim::HumanBone::Hips))] = "Hips";
    names[static_cast<std::size_t>(anim::humanBoneIndex(anim::HumanBone::Spine))] = "Spine";
    names[static_cast<std::size_t>(anim::humanBoneIndex(anim::HumanBone::Chest))] = "Chest";
    names[static_cast<std::size_t>(anim::humanBoneIndex(anim::HumanBone::Neck))] = "Neck";
    names[static_cast<std::size_t>(anim::humanBoneIndex(anim::HumanBone::Head))] = "Head";
    names[static_cast<std::size_t>(anim::humanBoneIndex(anim::HumanBone::LeftShoulder))] =
        "LeftShoulder";
    names[static_cast<std::size_t>(anim::humanBoneIndex(anim::HumanBone::RightShoulder))] =
        "RightShoulder";
    names[static_cast<std::size_t>(anim::humanBoneIndex(anim::HumanBone::LeftUpperArm))] =
        "LeftUpperArm";
    names[static_cast<std::size_t>(anim::humanBoneIndex(anim::HumanBone::RightUpperArm))] =
        "RightUpperArm";
    names[static_cast<std::size_t>(anim::humanBoneIndex(anim::HumanBone::LeftLowerArm))] =
        "LeftLowerArm";
    names[static_cast<std::size_t>(anim::humanBoneIndex(anim::HumanBone::RightLowerArm))] =
        "RightLowerArm";
    names[static_cast<std::size_t>(anim::humanBoneIndex(anim::HumanBone::LeftUpperLeg))] =
        "LeftUpperLeg";
    names[static_cast<std::size_t>(anim::humanBoneIndex(anim::HumanBone::RightUpperLeg))] =
        "RightUpperLeg";
    names[static_cast<std::size_t>(anim::humanBoneIndex(anim::HumanBone::LeftLowerLeg))] =
        "LeftLowerLeg";
    names[static_cast<std::size_t>(anim::humanBoneIndex(anim::HumanBone::RightLowerLeg))] =
        "RightLowerLeg";
    names[static_cast<std::size_t>(anim::humanBoneIndex(anim::HumanBone::LeftFoot))] = "LeftFoot";
    names[static_cast<std::size_t>(anim::humanBoneIndex(anim::HumanBone::RightFoot))] = "RightFoot";
    if (!omitLeftHand) {
        names[static_cast<std::size_t>(anim::humanBoneIndex(anim::HumanBone::LeftHand))] =
            "LeftHand";
    }
    names[static_cast<std::size_t>(anim::humanBoneIndex(anim::HumanBone::RightHand))] = "RightHand";
    rig.config.hipsHeight = scale;

    std::string error;
    REQUIRE(anim::converter::buildHumanoidAvatar(rig.skeleton, rig.config, rig.avatar, error));
    (void)hips;
    (void)head;
    (void)leftHand;
    (void)rightHand;
    (void)leftFoot;
    (void)rightFoot;
    return rig;
}

anim::BoneLocalClip makeSourceClip() {
    anim::BoneLocalClip clip;
    clip.length = 1.0f;
    clip.looping = false;
    clip.averageSpeed = 2.0f;
    clip.markers.push_back(anim::EventMarker{0.5f, anim::hashString("footstep")});

    anim::PropertyChannel property;
    property.attribute = anim::hashString("Speed");
    anim::Curve propertyCurve;
    propertyCurve.keys = {anim::Keyframe{0.0f, 0.0f, 0.0f, 0.0f},
                          anim::Keyframe{1.0f, 1.0f, 0.0f, 0.0f}};
    property.curve = propertyCurve;
    clip.properties.push_back(property);

    anim::BoneChannel hips;
    hips.boneIndex = 1;
    hips.hasPosition = 1;
    hips.hasRotation = 1;
    hips.position[1].keys = {anim::Keyframe{0.0f, 1.0f, 0.0f, 0.0f},
                             anim::Keyframe{1.0f, 1.1f, 0.0f, 0.0f}};
    const anim::Quat rotation = glm::angleAxis(anim::radians(45.0f), anim::Vec3{0.0f, 1.0f, 0.0f});
    for (int component = 0; component < 4; ++component) {
        const float rest = component == 3 ? 1.0f : 0.0f;
        const float value = component == 1 ? rotation.y : component == 3 ? rotation.w : 0.0f;
        hips.rotation[component].keys = {anim::Keyframe{0.0f, rest, 0.0f, 0.0f},
                                         anim::Keyframe{1.0f, value, 0.0f, 0.0f}};
    }
    clip.channels.push_back(hips);
    return clip;
}

void writeSkeletonJson(const Rig& rig, const std::filesystem::path& path) {
    std::ofstream file(path);
    REQUIRE(file);
    file << "{\n  \"version\": 1,\n  \"bones\": [\n";
    for (std::size_t index = 0; index < rig.skeleton.skeleton.bones.size(); ++index) {
        const anim::Bone& bone = rig.skeleton.skeleton.bones[index];
        const anim::Vec4 rotation = anim::quatToXYZW(bone.restLocal.rotation);
        file << "    {\"name\": \"" << rig.skeleton.boneNames[index]
             << "\", \"parent\": " << bone.parent << ", \"translation\": ["
             << bone.restLocal.translation.x << ", " << bone.restLocal.translation.y << ", "
             << bone.restLocal.translation.z << "], \"rotation\": [" << rotation.x << ", "
             << rotation.y << ", " << rotation.z << ", " << rotation.w << "], \"scale\": ["
             << bone.restLocal.scale.x << ", " << bone.restLocal.scale.y << ", "
             << bone.restLocal.scale.z << "]}"
             << (index + 1 == rig.skeleton.skeleton.bones.size() ? "\n" : ",\n");
    }
    file << "  ]\n}\n";
}

void writeAvatarJson(const Rig& rig, const std::filesystem::path& path) {
    std::ofstream file(path);
    REQUIRE(file);
    file << "{\n  \"name\": \"retarget_test\",\n  \"hipsHeight\": " << rig.config.hipsHeight
         << ",\n  \"bones\": {\n";
    bool first = true;
    for (int index = 0; index < anim::kHumanBoneCount; ++index) {
        const std::string& boneName = rig.config.boneNames[static_cast<std::size_t>(index)];
        if (boneName.empty())
            continue;
        if (!first)
            file << ",\n";
        first = false;
        file << "    \"" << anim::humanBoneName(static_cast<anim::HumanBone>(index)) << "\": \""
             << boneName << "\"";
    }
    file << "\n  }\n}\n";
}

} // namespace

TEST_CASE("retarget bakes a 1.35x humanoid clip") {
    Rig source = makeRig(1.0f);
    Rig target = makeRig(1.35f);
    const anim::BoneLocalClip sourceClip = makeSourceClip();

    RetargetSettings settings;
    settings.fps = 2;
    std::unique_ptr<anim::BoneLocalClip> output;
    RetargetReport report;
    std::string error;
    REQUIRE(hbn::anim_retarget::retargetClip(sourceClip, source.skeleton.skeleton, source.avatar,
                                             target.skeleton.skeleton, target.avatar, settings,
                                             output, report, error));

    REQUIRE(output != nullptr);
    CHECK(output->length == doctest::Approx(1.0f));
    CHECK_FALSE(output->looping);
    CHECK(output->averageSpeed == doctest::Approx(2.7f));
    CHECK(output->markers.size() == 1);
    CHECK(output->properties.size() == 1);
    CHECK(output->channels.size() == target.skeleton.skeleton.boneCount());
    CHECK(report.sampleCount == 3);
    CHECK(report.boneCount == target.skeleton.skeleton.boneCount());

    const anim::BoneChannel& hips = output->channels[1];
    REQUIRE(hips.position[1].keys.size() == 3);
    CHECK(hips.position[1].keys.front().value == doctest::Approx(1.35f));
    CHECK(hips.position[1].keys.back().value == doctest::Approx(1.485f));
    bool hipsRotated = false;
    for (int component = 0; component < 4; ++component) {
        const anim::Curve& curve = hips.rotation[component];
        if (std::abs(curve.keys.front().value - curve.keys.back().value) > 0.01f) {
            hipsRotated = true;
        }
    }
    CHECK(hipsRotated);

    const std::vector<std::uint8_t> bytes = anim::encodeClip(*output, &error);
    REQUIRE_FALSE(bytes.empty());
    std::unique_ptr<anim::Clip> decoded = anim::decodeClip(bytes, &error);
    REQUIRE(decoded != nullptr);
    const anim::BoneLocalClip* decodedBoneClip =
        dynamic_cast<const anim::BoneLocalClip*>(decoded.get());
    REQUIRE(decodedBoneClip != nullptr);
    CHECK(decodedBoneClip->channels.size() == output->channels.size());
    CHECK(decodedBoneClip->channels[1].position[1].keys.size() == 3);
}

TEST_CASE("retarget falls back for a missing target hand") {
    Rig source = makeRig(1.0f);
    Rig target = makeRig(1.35f, true);
    const anim::BoneLocalClip sourceClip = makeSourceClip();

    RetargetSettings settings;
    settings.fps = 4;
    std::unique_ptr<anim::BoneLocalClip> output;
    RetargetReport report;
    std::string error;
    REQUIRE(hbn::anim_retarget::retargetClip(sourceClip, source.skeleton.skeleton, source.avatar,
                                             target.skeleton.skeleton, target.avatar, settings,
                                             output, report, error));

    REQUIRE(output != nullptr);
    const anim::BoneChannel& leftHand = output->channels[9];
    CHECK(leftHand.position[0].keys.front().value == doctest::Approx(0.405f));
    CHECK(leftHand.position[0].keys.back().value == doctest::Approx(0.405f));
}

TEST_CASE("retarget rejects an invalid fps") {
    Rig source = makeRig(1.0f);
    Rig target = makeRig(1.0f);
    const anim::BoneLocalClip sourceClip = makeSourceClip();

    RetargetSettings settings;
    settings.fps = 0;
    std::unique_ptr<anim::BoneLocalClip> output;
    RetargetReport report;
    std::string error;
    CHECK_FALSE(hbn::anim_retarget::retargetClip(sourceClip, source.skeleton.skeleton,
                                                 source.avatar, target.skeleton.skeleton,
                                                 target.avatar, settings, output, report, error));
    CHECK_FALSE(error.empty());
}
TEST_CASE("retarget file roundtrip verifies output") {
    Rig source = makeRig(1.0f);
    Rig target = makeRig(1.35f);
    const anim::BoneLocalClip sourceClip = makeSourceClip();

    const std::filesystem::path directory =
        std::filesystem::temp_directory_path() / "hbn_anim_retarget_roundtrip";
    std::error_code directoryError;
    std::filesystem::remove_all(directory, directoryError);
    std::filesystem::create_directories(directory, directoryError);
    REQUIRE_FALSE(static_cast<bool>(directoryError));

    hbn::anim_retarget::RetargetFileOptions options;
    options.sourceClip = (directory / "source.ab").string();
    options.sourceSkeleton = (directory / "source.skeleton.json").string();
    options.sourceAvatar = (directory / "source.avatar.json").string();
    options.targetSkeleton = (directory / "target.skeleton.json").string();
    options.targetAvatar = (directory / "target.avatar.json").string();
    options.output = (directory / "target.ab").string();
    options.skeletonOutput = (directory / "target.baked.skeleton.json").string();
    options.manifest = (directory / "target.retarget.json").string();
    options.settings.fps = 8;
    options.verify = true;

    writeSkeletonJson(source, options.sourceSkeleton);
    writeAvatarJson(source, options.sourceAvatar);
    writeSkeletonJson(target, options.targetSkeleton);
    writeAvatarJson(target, options.targetAvatar);

    std::string error;
    REQUIRE(anim::converter::writeAbFile(sourceClip, options.sourceClip, error));

    RetargetReport report;
    REQUIRE_MESSAGE(hbn::anim_retarget::retargetFile(options, report, error), error);
    CHECK(report.sampleCount == 9);
    CHECK(report.boneCount == target.skeleton.skeleton.boneCount());
    CHECK(report.maxTranslationError <= 1.0e-4f);
    CHECK(report.maxRotationErrorDegrees <= 0.05f);
    CHECK(report.maxScaleError <= 1.0e-4f);
    CHECK(std::filesystem::exists(options.output));
    CHECK(std::filesystem::exists(options.skeletonOutput));
    CHECK(std::filesystem::exists(options.manifest));

    anim::converter::SkeletonAsset bakedSkeleton;
    std::string loadError;
    REQUIRE(anim::converter::loadSkeletonFile(options.skeletonOutput, bakedSkeleton, loadError));
    CHECK(bakedSkeleton.skeleton.boneCount() == target.skeleton.skeleton.boneCount());

    std::ifstream manifestFile(options.manifest);
    REQUIRE(manifestFile.good());
    const std::string manifest((std::istreambuf_iterator<char>(manifestFile)),
                               std::istreambuf_iterator<char>());
    CHECK(manifest.find("\"version\": 1") != std::string::npos);
    CHECK(manifest.find("\"samples\": 9") != std::string::npos);
    CHECK(manifest.find("\"fps\": 8") != std::string::npos);
    CHECK(manifest.find("\"skeletonGenerated\": true") != std::string::npos);
    CHECK(manifest.find("\"verified\": true") != std::string::npos);

    RetargetReport validationReport;
    REQUIRE_MESSAGE(hbn::anim_retarget::validateManifest(options.manifest, validationReport, error),
                    error);
    CHECK(validationReport.sampleCount == 9);
    CHECK(validationReport.boneCount == target.skeleton.skeleton.boneCount());
    CHECK(validationReport.maxTranslationError <= 1.0e-4f);
    CHECK(validationReport.maxRotationErrorDegrees <= 0.05f);

    const std::string hashKey = "\"clipHash\": \"";
    const std::size_t hashPosition = manifest.find(hashKey);
    REQUIRE(hashPosition != std::string::npos);
    std::string badManifest = manifest;
    badManifest.replace(hashPosition + hashKey.size(), 16, 16, '0');
    const std::filesystem::path badManifestPath = directory / "bad.manifest.json";
    {
        std::ofstream badFile(badManifestPath);
        REQUIRE(badFile.good());
        badFile << badManifest;
    }
    error.clear();
    CHECK_FALSE(
        hbn::anim_retarget::validateManifest(badManifestPath.string(), validationReport, error));
    CHECK_FALSE(error.empty());
}
