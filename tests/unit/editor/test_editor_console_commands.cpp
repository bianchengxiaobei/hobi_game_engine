#include <hbn/editor/editor_command_service.hpp>
#include <hbn/editor/editor_command_stack.hpp>
#include <hbn/editor/editor_console_batch.hpp>
#include <hbn/editor/editor_console_commands.hpp>
#include <hbn/editor/editor_scene_document.hpp>

#include <hbn/scene/components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

namespace {

hbn::PersistentId findEntityId(const hbn::World& world, const std::string_view name) {
    for (const auto [entity, id] : world.registry().view<const hbn::PersistentId>().each()) {
        const auto* component = world.registry().try_get<hbn::Name>(entity);
        if (component != nullptr && component->value == name) {
            return id;
        }
    }
    return hbn::PersistentId::invalid();
}

std::string idJson(const hbn::PersistentId id) { return "\"" + std::to_string(id.value) + "\""; }

} // namespace

TEST_CASE("console_commands.metadata exposes editor command writes and summaries") {
    hbn::editor::EditorCommandService service;
    const auto commands = service.commands();
    REQUIRE(commands.size() == 16);
    for (const hbn::editor::EditorCommandInfo& info : commands) {
        CHECK_FALSE(info.name.empty());
        CHECK_FALSE(info.summary.empty());
    }

    const auto create = std::find_if(commands.begin(), commands.end(),
                                     [](const auto& info) { return info.name == "entity.create"; });
    REQUIRE(create != commands.end());
    CHECK(create->writes);

    const auto list = std::find_if(commands.begin(), commands.end(),
                                   [](const auto& info) { return info.name == "entity.list"; });
    REQUIRE(list != commands.end());
    CHECK_FALSE(list->writes);

    const auto remove = std::find_if(commands.begin(), commands.end(), [](const auto& info) {
        return info.name == "component.remove";
    });
    REQUIRE(remove != commands.end());
    CHECK(remove->writes);
}

TEST_CASE("console_commands.write snapshots and reject PIE writes") {
    hbn::editor::SceneDocument document;
    document.createNew();
    hbn::editor::EditorCommandStack history;
    hbn::editor::EditorCommandService service;
    hbn::diagnostics::ConsoleService console;
    hbn::editor::EditorConsoleCommands bridge(console, service, history);

    bool pieActive = false;
    hbn::editor::EditorConsoleCommandContext context;
    context.activeWorld = [&]() -> hbn::World* { return &document.world(); };
    context.settings = [&]() -> hbn::scene::SceneSettingsReferences* {
        return &document.settings();
    };
    context.pieActive = [&] { return pieActive; };
    bridge.setContext(std::move(context));
    REQUIRE(bridge.registerCommands());
    CHECK(bridge.isWriteCommand("entity.create"));
    CHECK_FALSE(bridge.isWriteCommand("entity.list"));

    const hbn::PersistentId scene = findEntityId(document.world(), "Scene");
    REQUIRE(scene.valid());

    const std::string createArgs = R"({"name":"ConsoleCube","parent":)" + idJson(scene) + "}";
    const hbn::diagnostics::ConsoleResult created = console.execute("entity.create " + createArgs);
    REQUIRE_MESSAGE(created.ok, created.error);
    const hbn::PersistentId cube = findEntityId(document.world(), "ConsoleCube");
    REQUIRE(cube.valid());
    CHECK(history.undoSize() == 1);
    CHECK(history.redoSize() == 0);

    CHECK(history.undo());
    CHECK_FALSE(findEntityId(document.world(), "ConsoleCube").valid());
    CHECK(history.redo());
    CHECK(findEntityId(document.world(), "ConsoleCube") == cube);

    pieActive = true;
    const hbn::diagnostics::ConsoleResult rejected =
        console.execute("entity.rename {\"id\":" + idJson(cube) + ",\"name\":\"Blocked\"}");
    CHECK_FALSE(rejected.ok);
    CHECK(rejected.error.find("PIE") != std::string::npos);
    CHECK(history.undoSize() == 1);
    CHECK(findEntityId(document.world(), "Blocked").valid() == false);

    const hbn::diagnostics::ConsoleResult read = console.execute("entity.list {}");
    CHECK(read.ok);
    pieActive = false;
}

TEST_CASE("console_batch.applies JSONL and reports the failing line") {
    hbn::editor::SceneDocument document;
    document.createNew();
    hbn::editor::EditorCommandStack history;
    hbn::editor::EditorCommandService service;
    hbn::diagnostics::ConsoleService console;
    hbn::editor::EditorConsoleCommands bridge(console, service, history);

    hbn::editor::EditorConsoleCommandContext context;
    context.activeWorld = [&]() -> hbn::World* { return &document.world(); };
    context.settings = [&]() -> hbn::scene::SceneSettingsReferences* {
        return &document.settings();
    };
    bridge.setContext(std::move(context));
    REQUIRE(bridge.registerCommands());

    const hbn::PersistentId scene = findEntityId(document.world(), "Scene");
    REQUIRE(scene.valid());

    const std::string batch =
        std::string("{\"cmd\":\"entity.create\",\"args\":{\"name\":\"BatchCube\",\"parent\":") +
        idJson(scene) + "}}\n" + "{\"cmd\":\"entity.rename\",\"args\":{\"id\":" + idJson(scene) +
        ",\"name\":\"BatchScene\"}}\n" + "{bad json}\n";

    const hbn::editor::EditorConsoleBatchResult result =
        hbn::editor::runEditorConsoleBatch(batch, console);
    CHECK_FALSE(result.ok);
    CHECK(result.failedLine == 3);
    CHECK(result.applied == 2);
    CHECK(result.mutated);
    CHECK(result.error.find("invalid JSON") != std::string::npos);
    CHECK(result.lines.size() == 3);
    CHECK(history.undoSize() == 2);
    CHECK(console.history().size() == 2);
    CHECK(findEntityId(document.world(), "BatchCube").valid());
    CHECK(findEntityId(document.world(), "BatchScene").valid());

    REQUIRE(history.undo());
    REQUIRE(history.undo());
    CHECK_FALSE(findEntityId(document.world(), "BatchCube").valid());
    CHECK(findEntityId(document.world(), "Scene").valid());
}

TEST_CASE("console_batch.dry run skips writes and continue-on-error keeps going") {
    hbn::editor::SceneDocument document;
    document.createNew();
    hbn::editor::EditorCommandStack history;
    hbn::editor::EditorCommandService service;
    hbn::diagnostics::ConsoleService console;
    hbn::editor::EditorConsoleCommands bridge(console, service, history);

    hbn::editor::EditorConsoleCommandContext context;
    context.activeWorld = [&]() -> hbn::World* { return &document.world(); };
    context.settings = [&]() -> hbn::scene::SceneSettingsReferences* {
        return &document.settings();
    };
    bridge.setContext(std::move(context));
    REQUIRE(bridge.registerCommands());

    const hbn::PersistentId scene = findEntityId(document.world(), "Scene");
    REQUIRE(scene.valid());

    const std::string create =
        std::string("{\"cmd\":\"entity.create\",\"args\":{\"name\":\"DryCube\",\"parent\":") +
        idJson(scene) + "}}\n";
    hbn::editor::EditorConsoleBatchOptions dryOptions;
    dryOptions.dryRun = true;
    const hbn::editor::EditorConsoleBatchResult dry = hbn::editor::runEditorConsoleBatch(
        create + "{\"cmd\":\"entity.list\",\"args\":{}}\n", console, dryOptions);
    CHECK(dry.ok);
    CHECK(dry.applied == 1);
    CHECK(dry.skipped == 1);
    CHECK_FALSE(dry.mutated);
    CHECK(history.undoSize() == 0);
    CHECK_FALSE(findEntityId(document.world(), "DryCube").valid());
    REQUIRE(dry.lines.size() == 2);
    CHECK(dry.lines[0].skipped);
    CHECK(dry.lines[1].command == "entity.list");

    const std::string continuing = "not json\n" + create +
                                   "{\"cmd\":\"entity.get\",\"args\":{\"id\":" + idJson(scene) +
                                   "}}\n";
    hbn::editor::EditorConsoleBatchOptions continueOptions;
    continueOptions.continueOnError = true;
    const hbn::editor::EditorConsoleBatchResult continued =
        hbn::editor::runEditorConsoleBatch(continuing, console, continueOptions);
    CHECK_FALSE(continued.ok);
    CHECK(continued.failedLine == 1);
    CHECK(continued.applied == 2);
    CHECK(continued.mutated);
    CHECK(continued.lines.size() == 3);
    CHECK(history.undoSize() == 1);
    CHECK(findEntityId(document.world(), "DryCube").valid());
}

TEST_CASE("console_batch.rejects non-object args") {
    hbn::diagnostics::ConsoleService console;
    const hbn::editor::EditorConsoleBatchResult result =
        hbn::editor::runEditorConsoleBatch("{\"cmd\":\"entity.create\",\"args\":[]}\n", console);
    CHECK_FALSE(result.ok);
    CHECK(result.failedLine == 1);
    CHECK(result.applied == 0);
    CHECK(result.error.find("args") != std::string::npos);
}
