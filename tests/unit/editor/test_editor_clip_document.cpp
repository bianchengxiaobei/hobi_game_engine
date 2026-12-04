#include <hbn/editor/editor_clip_document.hpp>

#include <hbn/animation/animation.hpp>
#include <hbn/platform/platform.hpp>

#include <doctest/doctest.h>

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace {

hbn::animation::AuthoringCurve curve(const float endValue, const float length = 1.0f) {
    hbn::animation::AuthoringCurve result;
    result.keys.push_back(hbn::animation::AuthoringKeyframe{0.0f, 0.0f});
    result.keys.push_back(hbn::animation::AuthoringKeyframe{length, endValue});
    return result;
}

} // namespace

TEST_CASE("clip_editor edits validates saves and reloads channels and events") {
    hbn::editor::ClipDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.createNew(1.0f, false, &error), error);
    REQUIRE(document.addBoneChannel(2, true, true, false, &error) == 0);
    auto bone = document.clip().bones[0];
    bone.position[0] = curve(2.0f);
    bone.rotation[3] = curve(1.0f);
    bone.rotation[3].keys[1].value = 1.0f;
    REQUIRE_MESSAGE(document.setBoneChannel(0, bone, &error), error);
    REQUIRE(document.addPropertyChannel(11, 22, &error) == 0);
    auto property = document.clip().properties[0];
    property.curve = curve(0.75f);
    REQUIRE_MESSAGE(document.setPropertyChannel(0, property, &error), error);
    REQUIRE(document.addMorphChannel(3, &error) == 0);
    auto morph = document.clip().morphs[0];
    morph.curve = curve(0.5f);
    REQUIRE_MESSAGE(document.setMorphChannel(0, morph, &error), error);
    REQUIRE(document.addEvent(0.5f, 0x1234u, &error) == 0);
    CHECK(document.summary().bones == 1);
    CHECK(document.summary().properties == 1);
    CHECK(document.summary().morphs == 1);
    CHECK(document.summary().events == 1);

    hbn::editor::ClipValidationReport report;
    REQUIRE_MESSAGE(document.validate(report), "clip validation failed");
    CHECK(report.warningCount() == 0);

    hbn::animation::Skeleton skeleton;
    for (int index = 0; index < 3; ++index) {
        hbn::animation::Bone boneData;
        boneData.name = "Bone" + std::to_string(index);
        boneData.parent = index == 0 ? -1 : index - 1;
        skeleton.bones.push_back(std::move(boneData));
    }
    hbn::animation::Pose pose;
    REQUIRE_MESSAGE(document.previewPose(skeleton, 0.5f, pose, nullptr, &error), error);
    REQUIRE(pose.locals.size() == 3);
    CHECK(pose.locals[2].translation.x == doctest::Approx(1.0f));

    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(document.toBytes(false, bytes, &error), error);
    hbn::editor::ClipDocument reloaded;
    bool compressed = true;
    REQUIRE_MESSAGE(reloaded.loadFromBytes(bytes, &compressed, &error), error);
    CHECK_FALSE(compressed);
    CHECK(reloaded.summary().bones == 1);
    CHECK(reloaded.summary().morphs == 1);
    CHECK(reloaded.clip().events[0].nameHash == 0x1234u);

    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_editor_clip_document";
    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root, fsError);
    const auto files = hbn::platform::createFileSystem();
    REQUIRE(files);
    const std::filesystem::path path = root / "walk.ab";
    REQUIRE_MESSAGE(document.saveToFile(path.string(), *files, false, &error), error);
    CHECK_FALSE(document.isDirty());
    hbn::editor::ClipDocument loaded;
    REQUIRE_MESSAGE(loaded.loadFromFile(path.string(), *files, &compressed, &error), error);
    CHECK_FALSE(compressed);
    CHECK(loaded.clip().properties[0].path == 11);

    REQUIRE(document.undo());
    REQUIRE(document.redo());
}

TEST_CASE("clip_editor rejects invalid keys and supports humanoid authoring") {
    hbn::editor::ClipDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.createNew(1.0f, true, &error), error);
    REQUIRE(document.addBoneChannel(0, true, false, false, &error) == 0);
    auto bone = document.clip().bones[0];
    bone.position[0].keys.push_back(hbn::animation::AuthoringKeyframe{2.0f, 1.0f});
    CHECK_FALSE(document.setBoneChannel(0, bone, &error));
    CHECK(error.find("outside") != std::string::npos);
    CHECK(document.addBoneChannel(0, true, false, false, &error) == -1);
    CHECK(document.addEvent(1.5f, 1, &error) == -1);

    hbn::animation::AuthoringHumanoid humanoid;
    humanoid.muscles.resize(95);
    humanoid.muscles[0] = curve(0.5f);
    humanoid.hasRootT = true;
    humanoid.rootT[1] = curve(1.0f);
    REQUIRE_MESSAGE(document.setHumanoidData(true, humanoid, &error), error);
    CHECK(document.summary().humanoid);
    CHECK(document.summary().muscles == 95);
    REQUIRE_MESSAGE(document.setMuscleCurve(1, curve(0.25f), &error), error);

    hbn::editor::ClipValidationReport report;
    REQUIRE_MESSAGE(document.validate(report), "humanoid clip validation failed");
    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(document.toBytes(true, bytes, &error), error);
    hbn::editor::ClipDocument loaded;
    bool compressed = false;
    REQUIRE_MESSAGE(loaded.loadFromBytes(bytes, &compressed, &error), error);
    CHECK(compressed);
    CHECK(loaded.summary().humanoid);
    CHECK(loaded.summary().muscles == 95);
    CHECK(loaded.clip().humanoidData.hasRootT);
}
