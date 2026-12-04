#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <hbn/editor/editor_animator_document.hpp>

#include <hbn/platform/platform.hpp>
#include <hbn/world/world.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <string>
#include <vector>

namespace {

hbn::asset::AssetGuid guid(const std::uint8_t value) {
    hbn::asset::AssetGuid result;
    result.bytes[0] = value;
    result.bytes[15] = 0x5a;
    return result;
}

bool hasIssue(const hbn::editor::AnimatorValidationReport& report, const std::string& code) {
    for (const hbn::editor::AnimatorValidationIssue& issue : report.issues) {
        if (issue.code == code) {
            return true;
        }
    }
    return false;
}

} // namespace

TEST_CASE("animator_editor edits validates saves and bakes a graph") {
    hbn::editor::AnimatorDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.createNew({guid(1), guid(2)}, &error), error);
    CHECK(document.summary().clips == 2);
    CHECK(document.summary().layers == 1);

    REQUIRE(document.addParameter("speed", hbn::AnimationParameterType::Float, 0.5f, false,
                                  &error) == 0);
    REQUIRE(document.addParameter("jump", hbn::AnimationParameterType::Trigger, 0.0f, false,
                                  &error) == 1);
    REQUIRE(document.addState(0, "idle", 0, &error) == 0);
    REQUIRE(document.addState(0, "run", 1, &error) == 1);
    REQUIRE_MESSAGE(document.setStateBlendTree(
                        0, 1, hbn::AnimationBlendMode::Linear1D, 0, -1, true,
                        {{0, 0.0f, 0.0f}, {1, 1.0f, 0.0f}}, &error),
                    error);
    REQUIRE(document.addTransition(0, 0, 1, &error) == 0);
    hbn::AnimationGraphTransition transition =
        document.asset().graph.layers[0].transitions[0];
    transition.conditions.push_back(hbn::AnimationTransitionCondition{1, hbn::AnimationConditionOp::Trigger, 0.0f});
    REQUIRE_MESSAGE(document.updateTransition(0, 0, transition, &error), error);
    REQUIRE_MESSAGE(document.updateLayer(0, "Base", false, 1.0f, 1.0f, 0.0f, {1.0f, 0.0f},
                                         &error),
                    error);
    CHECK(document.isDirty());

    hbn::editor::AnimatorValidationReport report;
    REQUIRE_MESSAGE(document.validate(report), "animator validation failed");
    CHECK_FALSE(hasIssue(report, "duplicate-state"));

    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_editor_animator_document";
    std::error_code fsError;
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root, fsError);
    const auto files = hbn::platform::createFileSystem();
    REQUIRE(files);
    const std::filesystem::path path = root / "character.animator.json";
    REQUIRE_MESSAGE(document.saveToFile(path.string(), *files, &error), error);
    CHECK_FALSE(document.isDirty());

    hbn::editor::AnimatorDocument reloaded;
    REQUIRE_MESSAGE(reloaded.loadFromFile(path.string(), *files, &error), error);
    CHECK(reloaded.summary().clips == 2);
    CHECK(reloaded.summary().parameters == 2);
    CHECK(reloaded.summary().states == 2);
    CHECK(reloaded.summary().transitions == 1);
    CHECK(reloaded.asset().graph.layers[0].states[1].useBlendTree);
    CHECK(reloaded.asset().graph.layers[0].transitions[0].conditions.size() == 1);

    REQUIRE(reloaded.undo() == false);
    REQUIRE(document.undo());
    CHECK(document.isDirty());
    REQUIRE(document.redo());
    CHECK(document.asset().graph.layers[0].boneMask == std::vector<float>{1.0f, 0.0f});

    hbn::World world;
    const hbn::PersistentId entityId = world.commands().create({});
    world.commands().flush(world.registry());
    REQUIRE_MESSAGE(document.applyBaked(world, world.lookup(entityId), &error), error);
    const hbn::AnimationGraph* graph =
        world.registry().try_get<hbn::AnimationGraph>(world.lookup(entityId));
    REQUIRE(graph != nullptr);
    CHECK(graph->enabled);
    REQUIRE(graph->layers.size() == 1);
    CHECK(graph->layers[0].currentState == 0);
    CHECK(graph->parameterValues.empty());
}

TEST_CASE("animator_editor rejects dangling references and keeps at least one layer") {
    hbn::editor::AnimatorDocument document;
    std::string error;
    REQUIRE_MESSAGE(document.createNew({guid(3)}, &error), error);
    REQUIRE(document.addState(0, "only", 0, &error) == 0);

    CHECK(document.addState(0, "bad", 5, &error) == -1);
    CHECK(error.find("clip") != std::string::npos);
    CHECK_FALSE(document.removeClip(0, &error));
    CHECK(error.find("referenced") != std::string::npos);
    CHECK(document.addTransition(0, 0, 4, &error) == -1);
    CHECK_FALSE(document.removeLayer(0, &error));
    CHECK(error.find("at least one") != std::string::npos);
    CHECK(document.addParameter("", hbn::AnimationParameterType::Float, 0.0f, false, &error) ==
          -1);
}

