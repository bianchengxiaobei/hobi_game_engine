#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

#include <hbn/core/assert.hpp>
#include <hbn/core/cell_id.hpp>
#include <hbn/core/ids.hpp>
#include <hbn/core/jobs.hpp>
#include <hbn/core/log.hpp>
#include <hbn/core/module_manifest.hpp>
#include <hbn/core/profile.hpp>
#include <hbn/core/result.hpp>
#include <hbn/core/span.hpp>
#include <hbn/core/thread.hpp>
#include <hbn/core/time.hpp>

namespace {

struct MoveOnly {
    int value;
};

struct AssertCapture {
    bool called = false;
    std::string expression;
    std::string message;
};

struct JobSystemGuard {
    ~JobSystemGuard() { hbn::jobs::shutdown(); }
};

AssertCapture* g_assertCapture = nullptr;

void captureAssert(const hbn::AssertInfo& info) noexcept {
    if (g_assertCapture == nullptr) {
        return;
    }
    g_assertCapture->called = true;
    g_assertCapture->expression = info.expression;
    g_assertCapture->message = info.message;
}

} // namespace

TEST_CASE("fnv1a64 hashes strings and bytes") {
    static_assert(hbn::fnv1a64("") == hbn::kFnv1a64OffsetBasis);
    static_assert(hbn::fnv1a64("a") == 0xaf63dc4c8601ec8cull);

    CHECK(hbn::fnv1a64("a") == 0xaf63dc4c8601ec8cull);
    CHECK(hbn::fnv1a64("a") != hbn::fnv1a64("b"));

    const std::array<std::byte, 1> bytes{std::byte{'a'}};
    CHECK(hbn::fnv1a64(std::span<const std::byte>(bytes)) == hbn::fnv1a64("a"));
}

TEST_CASE("persistent ids are monotonic and unique") {
    hbn::PersistentIdAllocator allocator;
    const hbn::PersistentId first = allocator.allocate();
    const hbn::PersistentId second = allocator.allocate();

    CHECK(first.valid());
    CHECK(first == hbn::PersistentId(1));
    CHECK(second == hbn::PersistentId(2));
    CHECK(allocator.next() == hbn::PersistentId(3));
    CHECK(hbn::PersistentId::invalid().valid() == false);

    hbn::PersistentIdAllocator shared;
    std::mutex mutex;
    std::set<hbn::PersistentId::Value> ids;
    std::vector<std::thread> workers;
    for (int t = 0; t < 4; ++t) {
        workers.emplace_back([&] {
            for (int i = 0; i < 500; ++i) {
                const hbn::PersistentId id = shared.allocate();
                std::lock_guard lock(mutex);
                ids.insert(id.value);
            }
        });
    }
    for (std::thread& worker : workers) {
        worker.join();
    }
    CHECK(ids.size() == 2000);
}

TEST_CASE("cell entity ids pack a slot and a local id") {
    const hbn::PersistentId id = hbn::makeCellEntityId(7, 42);
    REQUIRE(id.valid());
    CHECK(hbn::cellSlotOf(id) == 7);
    CHECK(hbn::cellLocalIdOf(id) == 42);
    CHECK(id.value == ((7ull << 48) | 42ull));

    CHECK(hbn::makeCellEntityId(0, 42) == hbn::PersistentId::invalid());
    CHECK(hbn::makeCellEntityId(1, 0) == hbn::PersistentId::invalid());
    CHECK(hbn::makeCellEntityId(1, hbn::kMaxCellLocalId + 1) ==
          hbn::PersistentId::invalid());

    const hbn::PersistentId maxId = hbn::makeCellEntityId(0xffff, hbn::kMaxCellLocalId);
    REQUIRE(maxId.valid());
    CHECK(hbn::cellSlotOf(maxId) == 0xffff);
    CHECK(hbn::cellLocalIdOf(maxId) == hbn::kMaxCellLocalId);

    CHECK(hbn::toCellEntityId(hbn::PersistentId(42), 3) == hbn::makeCellEntityId(3, 42));
    CHECK(hbn::toCellEntityId(hbn::PersistentId::invalid(), 3) ==
          hbn::PersistentId::invalid());
    CHECK(hbn::toCellEntityId(hbn::PersistentId(hbn::kMaxCellLocalId + 1), 3) ==
          hbn::PersistentId::invalid());
}

TEST_CASE("time service advances scaled and fixed time") {
    hbn::TimeService time;
    CHECK(time.fixedDeltaTime() == doctest::Approx(1.0 / 60.0));

    CHECK(time.advance(1.0 / 30.0) == 2);
    CHECK(time.deltaTime() == doctest::Approx(1.0 / 30.0));
    CHECK(time.unscaledDeltaTime() == doctest::Approx(1.0 / 30.0));
    CHECK(time.time() == doctest::Approx(1.0 / 30.0));
    CHECK(time.unscaledTime() == doctest::Approx(1.0 / 30.0));
    CHECK(time.fixedStepCount() == 2);
    CHECK(time.fixedAlpha() == doctest::Approx(0.0));
    CHECK(time.frameIndex() == 1);

    time.reset();
    time.advance(0.01);
    CHECK(time.fixedStepCount() == 0);
    CHECK(time.fixedAlpha() == doctest::Approx(0.6));

    time.reset();
    time.setTimeScale(0.5);
    CHECK(time.advance(1.0 / 60.0) == 0);
    CHECK(time.deltaTime() == doctest::Approx(1.0 / 120.0));
    CHECK(time.time() == doctest::Approx(1.0 / 120.0));

    time.reset();
    time.setPaused(true);
    CHECK(time.advance(0.5) == 0);
    CHECK(time.deltaTime() == doctest::Approx(0.0));
    CHECK(time.time() == doctest::Approx(0.0));
    CHECK(time.unscaledTime() == doctest::Approx(0.5));
    CHECK(time.fixedStepCount() == 0);
    time.setPaused(false);
    CHECK(time.advance(1.0 / 60.0) == 1);
}

TEST_CASE("time service caps fixed steps") {
    hbn::log::setLevel(hbn::LogLevel::Off);
    hbn::TimeService time;
    CHECK(time.advance(1.0) == hbn::TimeService::kMaxFixedStepsPerFrame);
    CHECK(time.fixedStepCount() == hbn::TimeService::kMaxFixedStepsPerFrame);
    CHECK(time.fixedAlpha() == doctest::Approx(0.0));
    CHECK(time.time() == doctest::Approx(1.0));
    CHECK(time.advance(-1.0) == 0);
    CHECK(time.deltaTime() == doctest::Approx(0.0));
    hbn::log::setLevel(hbn::LogLevel::Info);
}

TEST_CASE("assertions invoke the installed handler") {
    AssertCapture capture;
    g_assertCapture = &capture;
    hbn::setAssertHandler(captureAssert);

    HBN_ASSERT(1 == 1);
    CHECK_FALSE(capture.called);

    HBN_ASSERT_MSG(1 == 2, "expected failure");
    CHECK(capture.called);
    CHECK(capture.expression == "1 == 2");
    CHECK(capture.message == "expected failure");

    g_assertCapture = nullptr;
    hbn::setAssertHandler(nullptr);
}

TEST_CASE("log records level, category, and message") {
    hbn::log::setLevel(hbn::LogLevel::Trace);
    hbn::LogLevel capturedLevel = hbn::LogLevel::Off;
    std::string capturedCategory;
    std::string capturedMessage;
    int calls = 0;
    hbn::log::setSink([&](const hbn::LogRecord& record) {
        ++calls;
        capturedLevel = record.level;
        capturedCategory.assign(record.category);
        capturedMessage.assign(record.message);
    });

    HBN_LOG_INFO("core-test") << "value=" << 7;
    CHECK(calls == 1);
    CHECK(capturedLevel == hbn::LogLevel::Info);
    CHECK(capturedCategory == "core-test");
    CHECK(capturedMessage == "value=7");

    hbn::log::setLevel(hbn::LogLevel::Error);
    HBN_LOG_INFO("core-test") << "filtered";
    CHECK(calls == 1);

    HBN_LOG_ERROR("core-test") << "error";
    CHECK(calls == 2);
    CHECK(capturedLevel == hbn::LogLevel::Error);

    hbn::log::setSink({});
    hbn::log::setLevel(hbn::LogLevel::Info);
}

TEST_CASE("log multiple sinks receive records and can be removed") {
    hbn::log::setLevel(hbn::LogLevel::Trace);
    int legacyCalls = 0;
    std::vector<std::string> firstMessages;
    std::vector<std::string> secondMessages;
    hbn::log::setSink([&](const hbn::LogRecord& record) {
        ++legacyCalls;
        (void)record;
    });
    const hbn::LogSinkId first = hbn::log::addSink([&](const hbn::LogRecord& record) {
        firstMessages.emplace_back(record.message);
    });
    const hbn::LogSinkId second = hbn::log::addSink([&](const hbn::LogRecord& record) {
        secondMessages.emplace_back(record.message);
    });
    REQUIRE(first != 0);
    REQUIRE(second != 0);
    CHECK(first != second);
    CHECK(hbn::log::addSink({}) == 0);

    HBN_LOG_INFO("multi-sink") << "first";
    CHECK(legacyCalls == 1);
    CHECK(firstMessages == std::vector<std::string>{"first"});
    CHECK(secondMessages == std::vector<std::string>{"first"});

    hbn::log::removeSink(first);
    hbn::log::removeSink(0);
    HBN_LOG_INFO("multi-sink") << "second";
    CHECK(legacyCalls == 2);
    CHECK(firstMessages == std::vector<std::string>{"first"});
    CHECK(secondMessages == std::vector<std::string>{"first", "second"});

    hbn::log::removeSink(second);
    hbn::log::setSink({});
    hbn::log::setLevel(hbn::LogLevel::Info);
}

TEST_CASE("result carries values and errors") {
    auto success = hbn::Result<int>::success(42);
    CHECK(success.hasValue());
    CHECK(static_cast<bool>(success));
    CHECK(success.value() == 42);

    auto failure = hbn::Result<int>::failure("bad value");
    CHECK_FALSE(failure.hasValue());
    CHECK(failure.error() == "bad value");

    auto moveOnly = hbn::Result<MoveOnly>::success(MoveOnly{9});
    CHECK(moveOnly.value().value == 9);

    auto voidSuccess = hbn::Result<void>::success();
    CHECK(voidSuccess.hasValue());
    auto voidFailure = hbn::Result<void>::failure("failed");
    CHECK_FALSE(voidFailure.hasValue());
    CHECK(voidFailure.error() == "failed");
}

TEST_CASE("span aliases std::span") {
    int values[] = {1, 2, 3};
    const hbn::Span<int> span(values, 3);
    CHECK(span.size() == 3);
    CHECK(span[1] == 2);

    const std::byte data[] = {std::byte{1}, std::byte{2}};
    const hbn::ByteSpan bytes(data);
    CHECK(bytes.size() == 2);
}

TEST_CASE("thread name and priority round-trip") {
    hbn::setCurrentThreadName("hbn-core-test");
    CHECK(hbn::currentThreadName() == "hbn-core-test");

    hbn::setCurrentThreadPriority(hbn::ThreadPriority::AboveNormal);
    CHECK(hbn::currentThreadPriority() == hbn::ThreadPriority::AboveNormal);

    hbn::setCurrentThreadPriority(hbn::ThreadPriority::Normal);
    CHECK(hbn::currentThreadPriority() == hbn::ThreadPriority::Normal);
}

TEST_CASE("module manifest parses modules and dependencies") {
    constexpr std::string_view json = R"({
        "schema": 1,
        "modules": [
            {"name": "core", "target": "hbn_core", "optional": false, "requires": []},
            {"name": "world", "target": "hbn_world", "optional": false, "requires": ["core"]},
            {"name": "extra", "target": "hbn_extra", "optional": true, "requires": ["core", "world"]}
        ]
    })";

    const auto parsed = hbn::parseModuleManifest(json);
    REQUIRE(parsed.hasValue());
    REQUIRE(parsed.value().size() == 3);

    CHECK(parsed.value()[0].name == "core");
    CHECK(parsed.value()[0].target == "hbn_core");
    CHECK_FALSE(parsed.value()[0].optional);
    CHECK(parsed.value()[0].dependencies.empty());

    CHECK(parsed.value()[1].name == "world");
    REQUIRE(parsed.value()[1].dependencies.size() == 1);
    CHECK(parsed.value()[1].dependencies[0] == "core");

    CHECK(parsed.value()[2].optional);
    REQUIRE(parsed.value()[2].dependencies.size() == 2);
    CHECK(parsed.value()[2].dependencies[1] == "world");
}

TEST_CASE("module manifest rejects invalid input") {
    const auto missingModules = hbn::parseModuleManifest(R"({"schema": 1})");
    CHECK_FALSE(missingModules.hasValue());
    CHECK(missingModules.error().find("modules") != std::string::npos);

    const auto badSchema = hbn::parseModuleManifest(R"({"schema": 2, "modules": []})");
    CHECK_FALSE(badSchema.hasValue());
    CHECK(badSchema.error().find("schema") != std::string::npos);

    const auto malformed =
        hbn::parseModuleManifest(R"({"schema": 1, "modules": [{"target": "x"}]})");
    CHECK_FALSE(malformed.hasValue());
    CHECK(malformed.error().find("name") != std::string::npos);
}

#if defined(HBN_MODULES_JSON)
TEST_CASE("generated module manifest parses") {
    std::ifstream stream(HBN_MODULES_JSON, std::ios::binary);
    REQUIRE(stream.good());
    const std::string json((std::istreambuf_iterator<char>(stream)),
                           std::istreambuf_iterator<char>());

    const auto parsed = hbn::parseModuleManifest(json);
    REQUIRE(parsed.hasValue());
    CHECK(parsed.value().size() >= 3);

    bool hasCore = false;
    bool hasWorld = false;
    for (const auto& module : parsed.value()) {
        hasCore = hasCore || module.name == "core";
        hasWorld = hasWorld || module.name == "world";
    }
    CHECK(hasCore);
    CHECK(hasWorld);
}
#endif

TEST_CASE("log categories honor per-category thresholds") {
    hbn::log::setLevel(hbn::LogLevel::Trace);
    hbn::log::setCategoryLevel("quiet", hbn::LogLevel::Off);

    int calls = 0;
    std::string category;
    hbn::log::setSink([&](const hbn::LogRecord& record) {
        ++calls;
        category.assign(record.category);
    });

    HBN_LOG_INFO("quiet") << "hidden";
    HBN_LOG_INFO("loud") << "visible";

    CHECK(calls == 1);
    CHECK(category == "loud");
    CHECK(hbn::log::categoryLevel("quiet") == hbn::LogLevel::Off);
    CHECK_FALSE(hbn::log::enabled(hbn::LogLevel::Error, "quiet"));

    hbn::log::clearCategoryLevel("quiet");
    HBN_LOG_INFO("quiet") << "visible again";
    CHECK(calls == 2);

    hbn::log::setSink({});
    hbn::log::setLevel(hbn::LogLevel::Info);
}

TEST_CASE("profile runtime gate follows explicit toggles") {
    const bool original = hbn::profile::tracyEnabled();
    hbn::profile::setTracyEnabled(true);
    CHECK(hbn::profile::tracyEnabled());
    hbn::profile::setTracyEnabled(false);
    CHECK_FALSE(hbn::profile::tracyEnabled());
    hbn::profile::setTracyEnabled(original);
}

TEST_CASE("log writes a rotating file sink") {
    std::error_code error;
    const std::filesystem::path directory =
        std::filesystem::temp_directory_path(error) / "hbn_core_log_test";
    REQUIRE_FALSE(error);
    std::filesystem::remove_all(directory, error);
    error.clear();
    REQUIRE(std::filesystem::create_directories(directory, error));
    REQUIRE_FALSE(error);

    hbn::LogFileOptions options;
    options.path = (directory / "engine.log").string();
    options.maxBytes = 1024 * 1024;
    options.maxFiles = 2;
    REQUIRE(hbn::log::addFileSink(options).hasValue());

    hbn::log::setLevel(hbn::LogLevel::Trace);
    HBN_LOG_INFO("file-test") << "file-message";
    hbn::log::flush();
    hbn::log::removeFileSink();

    std::ifstream input(options.path, std::ios::binary);
    REQUIRE(input.good());
    const std::string content((std::istreambuf_iterator<char>(input)),
                              std::istreambuf_iterator<char>());
    CHECK(content.find("[file-test]") != std::string::npos);
    CHECK(content.find("file-message") != std::string::npos);

    hbn::log::setLevel(hbn::LogLevel::Info);
    std::filesystem::remove_all(directory, error);
}

TEST_CASE("job system parallelFor covers every item exactly once") {
    JobSystemGuard guard;
    std::string error;
    REQUIRE_MESSAGE(hbn::jobs::initialize(hbn::jobs::Config{4}, &error), error);
    CHECK(hbn::jobs::initialized());
    if (!hbn::jobs::compiledIn()) {
        CHECK(hbn::jobs::workerCount() == 1);
        return;
    }
    CHECK(hbn::jobs::workerCount() == 4);
    hbn::jobs::resetStats();

    constexpr std::size_t count = 10003;
    std::vector<std::uint8_t> hits(count, 0);
    hbn::jobs::parallelFor(count, 7, [&hits](const std::size_t begin, const std::size_t end) {
        for (std::size_t index = begin; index < end; ++index) {
            hits[index] = 1;
        }
    });

    bool allHit = true;
    for (const std::uint8_t hit : hits) {
        if (hit == 0) {
            allHit = false;
            break;
        }
    }
    CHECK(allHit);

    const hbn::jobs::Stats stats = hbn::jobs::stats();
    CHECK(stats.parallelCalls == 1);
    CHECK(stats.serialCalls == 0);
    CHECK(stats.tasks > 1);
    CHECK(stats.items == count);
}

TEST_CASE("job system serializes when uninitialized or single threaded") {
    hbn::jobs::shutdown();
    hbn::jobs::resetStats();
    std::size_t total = 0;
    hbn::jobs::parallelFor(1000, 16, [&total](const std::size_t begin, const std::size_t end) {
        total += end - begin;
    });
    CHECK(total == 1000);
    hbn::jobs::Stats stats = hbn::jobs::stats();
    CHECK(stats.serialCalls == 1);
    CHECK(stats.parallelCalls == 0);

    JobSystemGuard guard;
    std::string error;
    REQUIRE_MESSAGE(hbn::jobs::initialize(hbn::jobs::Config{1}, &error), error);
    CHECK(hbn::jobs::workerCount() == 1);
    hbn::jobs::resetStats();
    total = 0;
    hbn::jobs::parallelFor(1000, 16, [&total](const std::size_t begin, const std::size_t end) {
        total += end - begin;
    });
    CHECK(total == 1000);
    stats = hbn::jobs::stats();
    CHECK(stats.serialCalls == 1);
    CHECK(stats.parallelCalls == 0);
}

TEST_CASE("job system runs nested parallelFor calls inline") {
    JobSystemGuard guard;
    std::string error;
    REQUIRE_MESSAGE(hbn::jobs::initialize(hbn::jobs::Config{4}, &error), error);
    if (!hbn::jobs::compiledIn()) {
        return;
    }
    hbn::jobs::resetStats();

    std::atomic<std::size_t> total{0};
    hbn::jobs::parallelFor(8, 1, [&total](const std::size_t begin, const std::size_t end) {
        for (std::size_t index = begin; index < end; ++index) {
            hbn::jobs::parallelFor(
                16, 1, [&total](const std::size_t innerBegin, const std::size_t innerEnd) {
                    total.fetch_add(innerEnd - innerBegin, std::memory_order_relaxed);
                });
        }
    });

    CHECK(total.load() == 8 * 16);
    const hbn::jobs::Stats stats = hbn::jobs::stats();
    CHECK(stats.parallelCalls == 1);
    CHECK(stats.serialCalls == 8);
}

TEST_CASE("job system rethrows callback failures and stays usable") {
    JobSystemGuard guard;
    std::string error;
    REQUIRE_MESSAGE(hbn::jobs::initialize(hbn::jobs::Config{4}, &error), error);
    if (!hbn::jobs::compiledIn()) {
        return;
    }

    std::atomic<int> executions{0};
    CHECK_THROWS_AS(
        hbn::jobs::parallelFor(64, 4,
                               [&executions](const std::size_t begin, const std::size_t) {
                                   if (begin == 16) {
                                       throw std::runtime_error("job failure");
                                   }
                                   executions.fetch_add(1, std::memory_order_relaxed);
                               }),
        std::runtime_error);
    CHECK(executions.load() == 15);

    std::atomic<std::size_t> total{0};
    hbn::jobs::parallelFor(256, 8, [&total](const std::size_t begin, const std::size_t end) {
        total.fetch_add(end - begin, std::memory_order_relaxed);
    });
    CHECK(total.load() == 256);
}

TEST_CASE("job system clamps and reports lifecycle state") {
    JobSystemGuard guard;
    std::string error;
    REQUIRE_MESSAGE(hbn::jobs::initialize(hbn::jobs::Config{2}, &error), error);
    CHECK(hbn::jobs::initialized());
    CHECK(hbn::jobs::workerCount() == (hbn::jobs::compiledIn() ? 2u : 1u));
    hbn::jobs::shutdown();
    CHECK_FALSE(hbn::jobs::initialized());
    CHECK(hbn::jobs::workerCount() == 1);
}
