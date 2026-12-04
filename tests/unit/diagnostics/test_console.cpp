#include <doctest/doctest.h>

#include <algorithm>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <hbn/core/log.hpp>
#include <hbn/diagnostics/console.hpp>

namespace {

hbn::diagnostics::ConsoleCommandDesc makeCommand(std::string name, std::string usage = {},
                                                 std::string help = {}, std::string category = {}) {
    hbn::diagnostics::ConsoleCommandDesc desc;
    desc.name = std::move(name);
    desc.usage = std::move(usage);
    desc.help = std::move(help);
    desc.category = std::move(category);
    return desc;
}

std::string joinArguments(const std::span<const std::string_view> args) {
    std::string result;
    for (const std::string_view argument : args) {
        if (!result.empty()) {
            result.push_back('|');
        }
        result.append(argument);
    }
    return result;
}

} // namespace

TEST_CASE("console.parses quoted and raw JSON arguments") {
    hbn::diagnostics::ConsoleService console;
    std::vector<std::string> lastArguments;
    REQUIRE(console.registerCommand(
        makeCommand("echo", "echo <args>", "echo arguments", "test"),
        [&](const std::span<const std::string_view> args) {
            lastArguments.clear();
            for (const std::string_view argument : args) {
                lastArguments.emplace_back(argument);
            }
            return hbn::diagnostics::ConsoleResult{true, joinArguments(args), {}};
        }));

    const hbn::diagnostics::ConsoleResult quoted =
        console.execute(R"(echo hello "two words" "say \"hi\"")");
    REQUIRE(quoted.ok);
    CHECK(quoted.text == R"(hello|two words|say "hi")");
    REQUIRE(lastArguments.size() == 3);
    CHECK(lastArguments[0] == "hello");
    CHECK(lastArguments[1] == "two words");
    CHECK(lastArguments[2] == "say \"hi\"");

    const hbn::diagnostics::ConsoleResult empty = console.execute(R"(echo "")");
    REQUIRE(empty.ok);
    CHECK(empty.text.empty());
    REQUIRE(lastArguments.size() == 1);
    CHECK(lastArguments[0].empty());

    REQUIRE(console.registerCommand(
        makeCommand("json"), [](const std::span<const std::string_view> args) {
            return hbn::diagnostics::ConsoleResult{
                true, args.empty() ? std::string{} : std::string(args.front()), {}};
        }));
    const hbn::diagnostics::ConsoleResult json = console.execute(R"(json {"a": 1, "b": [2, 3]})");
    REQUIRE(json.ok);
    CHECK(json.text == R"({"a": 1, "b": [2, 3]})");

    const hbn::diagnostics::ConsoleResult unterminated = console.execute(R"(echo "oops)");
    CHECK_FALSE(unterminated.ok);
    CHECK(unterminated.error.find("unterminated") != std::string::npos);

    const auto commands = console.commands();
    REQUIRE(commands.size() == 2);
    CHECK(commands[0].name == "echo");
    CHECK(commands[0].usage == "echo <args>");
    CHECK(commands[0].help == "echo arguments");
    CHECK(commands[0].category == "test");
    CHECK(console.commands("ec").size() == 1);
    CHECK(console.commands("missing").empty());

    CHECK_FALSE(
        console.registerCommand(makeCommand("echo"), [](const std::span<const std::string_view>) {
            return hbn::diagnostics::ConsoleResult{true, "replacement", {}};
        }));
    const hbn::diagnostics::ConsoleResult preserved = console.execute("echo still-old");
    REQUIRE(preserved.ok);
    CHECK(preserved.text == "still-old");

    CHECK_FALSE(console.registerCommand({}, {}));
    CHECK_FALSE(console.registerCommand(makeCommand("with space"),
                                        [](const std::span<const std::string_view>) {
                                            return hbn::diagnostics::ConsoleResult{true, {}, {}};
                                        }));
    CHECK_FALSE(
        console.registerCommand(makeCommand(""), [](const std::span<const std::string_view>) {
            return hbn::diagnostics::ConsoleResult{true, {}, {}};
        }));

    CHECK(console.registerCommand(
        makeCommand("boom"),
        [](const std::span<const std::string_view>) -> hbn::diagnostics::ConsoleResult {
            throw std::runtime_error("boom");
        }));
    const hbn::diagnostics::ConsoleResult threw = console.execute("boom");
    CHECK_FALSE(threw.ok);
    CHECK(threw.error.find("boom") != std::string::npos);

    console.unregisterCommand("echo");
    const hbn::diagnostics::ConsoleResult unknown = console.execute("echo");
    CHECK_FALSE(unknown.ok);
    CHECK(unknown.error.find("unknown command") != std::string::npos);
}

TEST_CASE("console.records command output and errors") {
    hbn::diagnostics::ConsoleService console;
    REQUIRE(
        console.registerCommand(makeCommand("fail"), [](const std::span<const std::string_view>) {
            return hbn::diagnostics::ConsoleResult{false, "partial", "failed"};
        }));

    const hbn::diagnostics::ConsoleResult result = console.execute("fail");
    CHECK_FALSE(result.ok);
    CHECK(result.text == "partial");
    CHECK(result.error == "failed");

    const auto entries = console.entriesSince(0);
    REQUIRE(entries.size() == 3);
    CHECK(entries[0].kind == hbn::diagnostics::ConsoleEntryKind::Input);
    CHECK(entries[0].text == "fail");
    CHECK(entries[1].kind == hbn::diagnostics::ConsoleEntryKind::Output);
    CHECK(entries[1].text == "partial");
    CHECK(entries[2].kind == hbn::diagnostics::ConsoleEntryKind::Error);
    CHECK(entries[2].level == hbn::LogLevel::Error);
    CHECK(entries[2].text == "failed");
}

TEST_CASE("console.records history and bounds entries") {
    hbn::diagnostics::ConsoleService console(3);
    REQUIRE(console.registerCommand(
        makeCommand("out"), [](const std::span<const std::string_view> args) {
            return hbn::diagnostics::ConsoleResult{true, joinArguments(args), {}};
        }));

    for (int value = 1; value <= 5; ++value) {
        CHECK(console.execute("out " + std::to_string(value)).ok);
    }

    const auto entries = console.entriesSince(0);
    REQUIRE(entries.size() == 3);
    CHECK(entries.back().text == "5");
    CHECK(entries.back().kind == hbn::diagnostics::ConsoleEntryKind::Output);
    CHECK(entries[0].sequence < entries[1].sequence);
    CHECK(entries[1].sequence < entries[2].sequence);
    CHECK(console.entriesSince(entries.back().sequence).empty());

    const auto history = console.history();
    REQUIRE(history.size() == 5);
    CHECK(history.front() == "out 1");
    CHECK(history.back() == "out 5");

    console.clearEntries();
    CHECK(console.entriesSince(0).empty());
    CHECK(console.history().size() == 5);
    console.clearHistory();
    CHECK(console.history().empty());

    const hbn::diagnostics::ConsoleResult empty = console.execute("   ");
    CHECK_FALSE(empty.ok);
    CHECK(empty.error == "empty command");
    CHECK(console.history().empty());
}

TEST_CASE("console.captures thread-safe log entries") {
    hbn::log::setLevel(hbn::LogLevel::Info);
    hbn::log::setSink([](const hbn::LogRecord&) {});
    hbn::diagnostics::ConsoleService console(128);

    constexpr int threadCount = 4;
    constexpr int messagesPerThread = 10;
    std::vector<std::thread> workers;
    workers.reserve(threadCount);
    for (int thread = 0; thread < threadCount; ++thread) {
        workers.emplace_back([thread] {
            for (int message = 0; message < messagesPerThread; ++message) {
                HBN_LOG_INFO("console-log") << "message-" << thread << "-" << message;
            }
        });
    }
    for (std::thread& worker : workers) {
        worker.join();
    }

    const auto entries = console.entriesSince(0);
    REQUIRE(entries.size() == threadCount * messagesPerThread);
    std::uint64_t previousSequence = 0;
    for (const hbn::diagnostics::ConsoleEntry& entry : entries) {
        CHECK(entry.kind == hbn::diagnostics::ConsoleEntryKind::Log);
        CHECK(entry.level == hbn::LogLevel::Info);
        CHECK(entry.category == "console-log");
        CHECK(entry.sequence > previousSequence);
        previousSequence = entry.sequence;
    }

    hbn::log::setSink({});
    hbn::log::setLevel(hbn::LogLevel::Info);
}
