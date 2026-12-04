#include <hbn/editor/editor_avatar_mask_document.hpp>

#include <hbn/platform/platform.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <string>
#include <vector>

TEST_CASE("avatar_mask_editor edits presets saves and reloads weights") {
    hbn::editor::AvatarMaskDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.createNew("UpperBody", &error), error);
    REQUIRE(document.addBone("Hips", 1.0f, &error) == 0);
    REQUIRE(document.addBone("Spine", 1.0f, &error) == 1);
    REQUIRE(document.addBone("LeftArm", 1.0f, &error) == 2);
    REQUIRE(document.addBone("LeftLeg", 1.0f, &error) == 3);
    REQUIRE(document.addBone("RightArm", 1.0f, &error) == 4);
    document.applyUpperBodyPreset();
    REQUIRE(document.bones().size() == 5);
    CHECK(document.bones()[0].weight == 0.0f);
    CHECK(document.bones()[1].weight == 1.0f);
    CHECK(document.bones()[3].weight == 0.0f);
    CHECK(document.bones()[4].weight == 1.0f);
    document.applyLowerBodyPreset();
    CHECK(document.bones()[0].weight == 1.0f);
    CHECK(document.bones()[1].weight == 0.0f);
    document.applyLeftSidePreset();
    CHECK(document.bones()[2].weight == 1.0f);
    CHECK(document.bones()[4].weight == 0.0f);

    hbn::editor::AvatarMaskValidationReport report;
    REQUIRE_MESSAGE(document.validate(report), "avatar mask validation failed");
    CHECK(document.toText().find("boneWeights") != std::string::npos);
    CHECK(document.toText().find("LeftArm") != std::string::npos);

    hbn::editor::AvatarMaskDocument loaded;
    REQUIRE_MESSAGE(loaded.loadFromText(document.toText(), &error), error);
    CHECK(loaded.name() == "UpperBody");
    REQUIRE(loaded.bones().size() == 5);
    CHECK(loaded.bones()[2].name == "LeftArm");
    CHECK(loaded.boneWeights() == document.boneWeights());

    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_editor_avatar_mask";
    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root, fsError);
    const auto files = hbn::platform::createFileSystem();
    REQUIRE(files);
    const std::filesystem::path path = root / "upper.hbnmask";
    REQUIRE_MESSAGE(document.saveToFile(path.string(), *files, &error), error);
    CHECK_FALSE(document.isDirty());
    hbn::editor::AvatarMaskDocument fileLoaded;
    REQUIRE_MESSAGE(fileLoaded.loadFromFile(path.string(), *files, &error), error);
    CHECK(fileLoaded.bones().size() == 5);

    REQUIRE(document.undo());
    REQUIRE(document.redo());
}

TEST_CASE("avatar_mask_editor rejects invalid weights and duplicate names") {
    hbn::editor::AvatarMaskDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.createNew("Mask", &error), error);
    REQUIRE(document.addBone("Hips", 1.0f, &error) == 0);
    CHECK(document.addBone("Bad", 2.0f, &error) == -1);
    CHECK(document.setBoneWeight(0, -0.1f, &error) == false);
    REQUIRE(document.addBone("Spine", 1.0f, &error) == 1);
    CHECK(document.setBone(1, "Hips", 0.5f, &error) == false);
    CHECK(document.setBone(0, "Hips", 0.5f, &error));
    CHECK(document.bones()[0].weight == doctest::Approx(0.5f));
    hbn::editor::AvatarMaskValidationReport report;
    REQUIRE(document.validate(report));
}
