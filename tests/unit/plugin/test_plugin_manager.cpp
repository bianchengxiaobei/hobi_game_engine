#include <hbn/plugin/plugin_manager.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include <hbn/plugin/foreign_component_store.hpp>
#include <hbn/plugin/plugin_host.hpp>
#include <hbn/world/world.hpp>

namespace {

std::string jsonEscape(const std::string& value) {
    std::string escaped;
    escaped.reserve(value.size());
    for (const char character : value) {
        if (character == '\\' || character == '"') {
            escaped.push_back('\\');
        }
        escaped.push_back(character);
    }
    return escaped;
}

std::filesystem::path temporaryManifestPath() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
           ("hbn_plugin_manifest_" + std::to_string(stamp) + ".json");
}

const hbn::plugin::PluginStatus* findStatus(const std::vector<hbn::plugin::PluginStatus>& statuses,
                                            const std::string& name) {
    for (const hbn::plugin::PluginStatus& status : statuses) {
        if (status.info.name == name) {
            return &status;
        }
    }
    return nullptr;
}

} // namespace

TEST_CASE("plugin manager loads, reports, and unloads a plugin") {
    hbn::World world;
    hbn::plugin::PluginManager manager(world);

    REQUIRE(manager.load(HBN_HELLO_PLUGIN).hasValue());
    std::vector<hbn::plugin::PluginStatus> statuses = manager.statuses();
    REQUIRE(statuses.size() == 1);
    CHECK(statuses[0].state == hbn::plugin::PluginState::Active);
    CHECK(statuses[0].info.name == "hello");
    CHECK(statuses[0].stats.entities == 1);
    CHECK(statuses[0].stats.componentTypes == 1);
    CHECK(statuses[0].stats.componentBytes > 0);
    REQUIRE(statuses[0].componentAllocations.size() == 1);
    CHECK(statuses[0].componentAllocations[0].count == 1);
    CHECK(statuses[0].componentAllocations[0].bytes > 0);
    CHECK(statuses[0].hostRefs == 1);
    CHECK_FALSE(statuses[0].sticky);
    CHECK(statuses[0].libraryLoaded);
    CHECK(statuses[0].stats.systems == 1);
    CHECK(statuses[0].stats.assetTypes == 1);

    world.endFrame();
    REQUIRE(statuses[0].stats.entities == 1);
    REQUIRE(manager.requestUnload("hello"));
    CHECK_FALSE(manager.requestUnload("missing"));
    manager.beginFrame();

    statuses = manager.statuses();
    REQUIRE(statuses.size() == 1);
    CHECK(statuses[0].state == hbn::plugin::PluginState::Unloaded);
    CHECK(statuses[0].stats.entities == 0);
    CHECK(statuses[0].stats.componentTypes == 0);
    CHECK(statuses[0].stats.componentBytes == 0);
    CHECK(statuses[0].componentAllocations.empty());
    CHECK(statuses[0].leakedAllocations.empty());
    CHECK(statuses[0].hostRefs == 0);
    CHECK_FALSE(statuses[0].libraryLoaded);
    CHECK(statuses[0].stats.systems == 0);
    CHECK(statuses[0].stats.assetTypes == 0);
    CHECK(world.scheduler().size() == 0);
}

TEST_CASE("plugin manager queues load and reload requests to frame boundaries") {
    hbn::World world;
    hbn::plugin::PluginManager manager(world);

    REQUIRE(manager.requestLoad(HBN_HELLO_PLUGIN));
    CHECK(manager.statuses().empty());
    manager.beginFrame();
    CHECK(manager.statuses().size() == 1);
    REQUIRE(manager.statuses()[0].state == hbn::plugin::PluginState::Active);

    REQUIRE(manager.requestReload("hello"));
    manager.beginFrame();
    REQUIRE(manager.statuses().size() == 1);
    CHECK(manager.statuses()[0].state == hbn::plugin::PluginState::Active);
    CHECK(manager.statuses()[0].stats.entities == 1);

    manager.shutdown(true);
    CHECK(manager.statuses()[0].state == hbn::plugin::PluginState::Unloaded);
    CHECK(world.scheduler().size() == 0);
}

TEST_CASE("plugin manager refuses reload while another world holds the library") {
    hbn::World worldA;
    hbn::World worldB;
    hbn::plugin::PluginManager managerA(worldA);
    hbn::plugin::PluginManager managerB(worldB);

    REQUIRE(managerA.load(HBN_HELLO_PLUGIN).hasValue());
    REQUIRE(managerB.load(HBN_HELLO_PLUGIN).hasValue());
    REQUIRE(managerA.statuses().size() == 1);
    REQUIRE(managerB.statuses().size() == 1);
    CHECK(managerA.statuses()[0].hostRefs == 2);

    REQUIRE(managerA.requestReload("hello"));
    managerA.beginFrame();
    REQUIRE(managerA.statuses().size() == 1);
    CHECK(managerA.statuses()[0].state == hbn::plugin::PluginState::Unloaded);
    CHECK_FALSE(managerA.statuses()[0].enabled);
    CHECK(managerA.statuses()[0].lastError.find("busy") != std::string::npos);
    CHECK(managerB.statuses()[0].state == hbn::plugin::PluginState::Active);
    CHECK(managerB.statuses()[0].hostRefs == 1);

    managerB.shutdown(false);
    REQUIRE(managerA.load(HBN_HELLO_PLUGIN).hasValue());
    CHECK(managerA.statuses()[0].state == hbn::plugin::PluginState::Active);
    managerA.shutdown(false);
}

TEST_CASE("plugin manager suspends and resumes without unloading the library") {
    hbn::World world;
    hbn::plugin::PluginManager manager(world);

    REQUIRE(manager.load(HBN_HELLO_PLUGIN).hasValue());
    world.endFrame();
    manager.suspendAll();
    REQUIRE(manager.statuses().size() == 1);
    CHECK(manager.statuses()[0].state == hbn::plugin::PluginState::Suspended);
    CHECK(manager.statuses()[0].stats.entities == 0);
    CHECK(manager.statuses()[0].hostRefs == 0);
    CHECK(manager.statuses()[0].sticky);
    CHECK(manager.statuses()[0].libraryLoaded);
    CHECK(world.scheduler().size() == 0);

    manager.resumeAll();
    REQUIRE(manager.statuses().size() == 1);
    CHECK(manager.statuses()[0].state == hbn::plugin::PluginState::Active);
    CHECK(manager.statuses()[0].stats.entities == 1);
    CHECK(manager.statuses()[0].hostRefs == 1);
    manager.shutdown(false);
}

TEST_CASE("plugin manager reports load failures and keeps status") {
    hbn::World world;
    hbn::plugin::PluginManager manager(world);

    const auto result = manager.load(HBN_BAD_API_PLUGIN);
    CHECK_FALSE(result.hasValue());
    CHECK(result.error().find("API version") != std::string::npos);
    REQUIRE(manager.statuses().size() == 1);
    CHECK(manager.statuses()[0].state == hbn::plugin::PluginState::Failed);
    CHECK(manager.statuses()[0].lastError.find("API version") != std::string::npos);
    CHECK(world.scheduler().size() == 0);
}

TEST_CASE("plugin manager discovers and loads enabled plugins from a manifest") {
    const std::filesystem::path manifestPath = temporaryManifestPath();
    {
        std::ofstream manifest(manifestPath, std::ios::binary);
        REQUIRE(manifest.good());
        manifest << "{\n"
                 << "  \"schema\": 1,\n"
                 << "  \"modules\": [ { \"name\": \"render\", \"enabled\": true } ],\n"
                 << "  \"plugins\": [\n"
                 << "    { \"path\": \"" << jsonEscape(HBN_HELLO_PLUGIN)
                 << "\", \"enabled\": true },\n"
                 << "    { \"path\": \"" << jsonEscape(HBN_BAD_API_PLUGIN)
                 << "\", \"enabled\": false }\n"
                 << "  ]\n"
                 << "}\n";
    }

    hbn::World world;
    hbn::plugin::PluginManager manager(world);
    REQUIRE(manager.discover(manifestPath.string()).hasValue());
    CHECK(manager.enabledPaths().size() == 1);
    REQUIRE(manager.loadEnabled().hasValue());

    const std::vector<hbn::plugin::PluginStatus> statuses = manager.statuses();
    CHECK(statuses.size() == 2);
    const hbn::plugin::PluginStatus* hello = findStatus(statuses, "hello");
    REQUIRE(hello != nullptr);
    CHECK(hello->state == hbn::plugin::PluginState::Active);
    CHECK(hello->stats.entities == 1);

    std::error_code error;
    std::filesystem::remove(manifestPath, error);
}

TEST_CASE("plugin manager rejects a missing manifest") {
    hbn::World world;
    hbn::plugin::PluginManager manager(world);
    const auto result = manager.discover("missing-plugin-manifest.json");
    CHECK_FALSE(result.hasValue());
    CHECK(result.error().find("could not read") != std::string::npos);
}

#if defined(HBN_DEP_PLUGIN)
TEST_CASE("plugin manager loads dependencies before dependents") {
    hbn::World world;
    hbn::plugin::PluginManager manager(world);

    const auto missingDependency = manager.load(HBN_DEP_PLUGIN);
    CHECK_FALSE(missingDependency.hasValue());
    CHECK(missingDependency.error().find("missing plugin dependency") != std::string::npos);

    REQUIRE(manager.load(HBN_HELLO_PLUGIN).hasValue());
    REQUIRE(manager.load(HBN_DEP_PLUGIN).hasValue());

    const std::vector<hbn::plugin::PluginStatus> statuses = manager.statuses();
    REQUIRE(statuses.size() == 2);
    const hbn::plugin::PluginStatus* hello = findStatus(statuses, "hello");
    const hbn::plugin::PluginStatus* dep = findStatus(statuses, "dep");
    REQUIRE(hello != nullptr);
    REQUIRE(dep != nullptr);
    CHECK(hello->state == hbn::plugin::PluginState::Active);
    CHECK(dep->state == hbn::plugin::PluginState::Active);
    CHECK(dep->stats.componentTypes == 1);
    manager.shutdown(false);
}
#endif

#if defined(HBN_HELLO_PLUGIN)
TEST_CASE("plugin manager survives 100 reloads") {
    hbn::World world;
    hbn::plugin::PluginManager manager(world);
    REQUIRE(manager.load(HBN_HELLO_PLUGIN).hasValue());

    for (int iteration = 0; iteration < 100; ++iteration) {
        REQUIRE(manager.requestReload("hello"));
        manager.beginFrame();
        const std::vector<hbn::plugin::PluginStatus> statuses = manager.statuses();
        REQUIRE(statuses.size() == 1);
        REQUIRE(statuses[0].state == hbn::plugin::PluginState::Active);
        CHECK(statuses[0].stats.entities == 1);
        CHECK(statuses[0].stats.componentBytes > 0);
        CHECK(world.scheduler().size() == 1);
    }

    manager.shutdown(false);
    CHECK(world.scheduler().size() == 0);
}
#endif

#if defined(HBN_CRASH_PLUGIN)
TEST_CASE("plugin manager quarantines a system that throws") {
    hbn::World world;
    hbn::plugin::PluginManager manager(world);

    REQUIRE(manager.load(HBN_CRASH_PLUGIN).hasValue());
    world.runFrame(0.016f);
    manager.beginFrame();

    const std::vector<hbn::plugin::PluginStatus> statuses = manager.statuses();
    const hbn::plugin::PluginStatus* crash = findStatus(statuses, "crash");
    REQUIRE(crash != nullptr);
    CHECK(crash->state == hbn::plugin::PluginState::Failed);
    CHECK(crash->lastError.find("exception") != std::string::npos);
    CHECK_FALSE(crash->enabled);
    CHECK(manager.enabledPaths().empty());

    REQUIRE(manager.requestReload("crash"));
    manager.beginFrame();
    const std::vector<hbn::plugin::PluginStatus> reloaded = manager.statuses();
    const hbn::plugin::PluginStatus* crashReloaded = findStatus(reloaded, "crash");
    REQUIRE(crashReloaded != nullptr);
    CHECK(crashReloaded->state == hbn::plugin::PluginState::Active);

    world.runFrame(0.016f);
    manager.shutdown(false);
}
#endif

#if defined(HBN_SEH_PLUGIN)
TEST_CASE("plugin manager quarantines a system that raises SEH") {
    hbn::World world;
    hbn::plugin::PluginManager manager(world);

    REQUIRE(manager.load(HBN_SEH_PLUGIN).hasValue());
    world.runFrame(0.016f);
    manager.beginFrame();

    const std::vector<hbn::plugin::PluginStatus> statuses = manager.statuses();
    const hbn::plugin::PluginStatus* seh = findStatus(statuses, "seh");
    REQUIRE(seh != nullptr);
    CHECK(seh->state == hbn::plugin::PluginState::Failed);
#if defined(_WIN32)
    CHECK(seh->lastError.find("structured exception") != std::string::npos);
#endif
    world.runFrame(0.016f);
    manager.shutdown(false);
}
#endif

#if defined(HBN_QUOTA_PLUGIN)
TEST_CASE("plugin manager rejects a plugin that exceeds entity quota") {
    hbn::World world;
    hbn::plugin::PluginManager manager(world);
    hbn::plugin::PluginLimits limits;
    limits.maxEntities = 4;
    manager.setLimits(limits);

    const auto loaded = manager.load(HBN_QUOTA_PLUGIN);
    CHECK_FALSE(loaded.hasValue());
    CHECK(loaded.error().find("quota") != std::string::npos);

    const std::vector<hbn::plugin::PluginStatus> statuses = manager.statuses();
    const hbn::plugin::PluginStatus* quota = findStatus(statuses, "quota");
    REQUIRE(quota != nullptr);
    CHECK(quota->state == hbn::plugin::PluginState::Failed);
    manager.shutdown(false);
}

TEST_CASE("plugin manager rejects a plugin that exceeds component type quota") {
    hbn::World world;
    hbn::plugin::PluginManager manager(world);
    hbn::plugin::PluginLimits limits;
    limits.maxComponentTypes = 4;
    manager.setLimits(limits);

    const auto loaded = manager.load(HBN_QUOTA_PLUGIN);
    CHECK_FALSE(loaded.hasValue());
    CHECK(loaded.error().find("component type quota") != std::string::npos);
    manager.shutdown(false);
}

TEST_CASE("plugin manager rejects a plugin that exceeds asset type quota") {
    hbn::World world;
    hbn::plugin::PluginManager manager(world);
    hbn::plugin::PluginLimits limits;
    limits.maxAssets = 4;
    manager.setLimits(limits);

    const auto loaded = manager.load(HBN_QUOTA_PLUGIN);
    CHECK_FALSE(loaded.hasValue());
    CHECK(loaded.error().find("asset type quota") != std::string::npos);
    manager.shutdown(false);
}

TEST_CASE("plugin manager rejects a plugin that exceeds component byte quota") {
    hbn::World world;
    hbn::plugin::PluginManager manager(world);
    hbn::plugin::PluginLimits limits;
    limits.maxComponentBytes = 8;
    manager.setLimits(limits);

    const auto loaded = manager.load(HBN_QUOTA_PLUGIN);
    CHECK_FALSE(loaded.hasValue());
    CHECK(loaded.error().find("component byte quota") != std::string::npos);
    manager.shutdown(false);
}
#endif

#if defined(HBN_THREAD_PLUGIN)
TEST_CASE("plugin manager rejects HostApi calls from a worker thread") {
    hbn::World world;
    hbn::plugin::PluginManager manager(world);

    const auto loaded = manager.load(HBN_THREAD_PLUGIN);
    CHECK_FALSE(loaded.hasValue());
    CHECK(loaded.error().find("non-owner thread") != std::string::npos);

    const std::vector<hbn::plugin::PluginStatus> statuses = manager.statuses();
    const hbn::plugin::PluginStatus* thread = findStatus(statuses, "thread");
    REQUIRE(thread != nullptr);
    CHECK(thread->state == hbn::plugin::PluginState::Failed);
    manager.shutdown(false);
}
#endif

#if defined(HBN_SLOW_PLUGIN)
TEST_CASE("plugin manager quarantines a system that exceeds the frame budget") {
    hbn::World world;
    hbn::plugin::PluginManager manager(world);
    hbn::plugin::PluginLimits limits;
    limits.maxSystemUpdateMs = 0.001;
    limits.maxConsecutiveOverBudget = 2;
    manager.setLimits(limits);

    REQUIRE(manager.load(HBN_SLOW_PLUGIN).hasValue());
    world.runFrame(0.016f);
    world.runFrame(0.016f);
    manager.beginFrame();

    const std::vector<hbn::plugin::PluginStatus> statuses = manager.statuses();
    const hbn::plugin::PluginStatus* slow = findStatus(statuses, "slow");
    REQUIRE(slow != nullptr);
    CHECK(slow->state == hbn::plugin::PluginState::Failed);
    CHECK(slow->lastError.find("frame budget") != std::string::npos);
    manager.shutdown(false);
}
#endif

#if defined(HBN_ATTACH_CRASH_PLUGIN)
TEST_CASE("plugin manager isolates an attach exception") {
    hbn::World world;
    hbn::plugin::PluginManager manager(world);

    const auto loaded = manager.load(HBN_ATTACH_CRASH_PLUGIN);
    CHECK_FALSE(loaded.hasValue());
    CHECK(loaded.error().find("attach raised an exception") != std::string::npos);

    const std::vector<hbn::plugin::PluginStatus> statuses = manager.statuses();
    const hbn::plugin::PluginStatus* crash = findStatus(statuses, "attach_crash");
    REQUIRE(crash != nullptr);
    CHECK(crash->state == hbn::plugin::PluginState::Failed);
    manager.shutdown(false);
}
#endif

#if defined(HBN_DETACH_CRASH_PLUGIN)
TEST_CASE("plugin manager isolates a detach exception and retains the library") {
    hbn::World world;
    hbn::plugin::PluginManager manager(world);

    REQUIRE(manager.load(HBN_DETACH_CRASH_PLUGIN).hasValue());
    REQUIRE(manager.requestUnload("detach_crash"));
    manager.beginFrame();

    const std::vector<hbn::plugin::PluginStatus> statuses = manager.statuses();
    const hbn::plugin::PluginStatus* crash = findStatus(statuses, "detach_crash");
    REQUIRE(crash != nullptr);
    CHECK(crash->state == hbn::plugin::PluginState::Failed);
    CHECK(crash->lastError.find("library retained") != std::string::npos);
    CHECK(crash->quarantined);
    CHECK(crash->hostRefs == 0);
    CHECK(crash->sticky);
    CHECK(crash->libraryLoaded);
    CHECK(crash->leakedAfterUnload.entities == 1);
    CHECK(crash->leakedAfterUnload.componentBytes > 0);
    REQUIRE(crash->leakedAllocations.size() == 1);
    CHECK(crash->leakedAllocations[0].name == "LeakPod");
    CHECK(crash->leakedAllocations[0].count == 1);
    CHECK_FALSE(manager.requestReload("detach_crash"));
    CHECK_FALSE(manager.requestUnload("detach_crash"));
    CHECK_FALSE(manager.requestLoad(HBN_DETACH_CRASH_PLUGIN));
    manager.shutdown(false);
}
#endif
