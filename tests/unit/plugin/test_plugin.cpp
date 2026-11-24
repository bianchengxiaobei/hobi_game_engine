#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN

#include <cstdint>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include <hbn/plugin/foreign_component_store.hpp>
#include <hbn/plugin/plugin_host.hpp>
#include <hbn/world/world.hpp>

#include "hello_component.h"

namespace {

struct TestPod {
    int value = 0;
    float scale = 0.0f;
};

bool isNull(entt::entity entity) { return entity == entt::null; }

} // namespace

TEST_CASE("foreign component store registers, overwrites, and releases POD values") {
    hbn::plugin::ForeignComponentStore store;
    const hbn::plugin::ForeignComponentType type{42, "TestPod", sizeof(TestPod), alignof(TestPod),
                                                 1,  0};
    REQUIRE(store.registerType(type));
    CHECK_FALSE(store.registerType(type));
    CHECK(store.hasType(42));
    CHECK(store.typeCount() == 1);

    TestPod first{7, 1.5f};
    REQUIRE(store.add(10, 42, &first));
    auto* value = static_cast<TestPod*>(store.get(10, 42));
    REQUIRE(value != nullptr);
    CHECK(value->value == 7);
    value->value = 9;

    const TestPod second{11, 2.5f};
    REQUIRE(store.add(10, 42, &second));
    value = static_cast<TestPod*>(store.get(10, 42));
    REQUIRE(value != nullptr);
    CHECK(value->value == 11);
    CHECK(store.entityCount() == 1);

    CHECK(store.remove(10, 42));
    CHECK_FALSE(store.remove(10, 42));
    CHECK(store.get(10, 42) == nullptr);
    CHECK(store.entityCount() == 0);

    REQUIRE(store.add(11, 42, &first));
    CHECK(store.unregisterType(42));
    CHECK_FALSE(store.unregisterType(42));
    CHECK(store.typeCount() == 0);
    CHECK(store.entityCount() == 0);
}

TEST_CASE("foreign component store rejects invalid type descriptions") {
    hbn::plugin::ForeignComponentStore store;

    hbn::plugin::ForeignComponentType noId{0, "NoId", 4, 4, 1, 0};
    hbn::plugin::ForeignComponentType noSize{1, "NoSize", 0, 4, 1, 0};
    hbn::plugin::ForeignComponentType badAlignment{2, "BadAlignment", 4, 3, 1, 0};

    CHECK_FALSE(store.registerType(noId));
    CHECK_FALSE(store.registerType(noSize));
    CHECK_FALSE(store.registerType(badAlignment));
    CHECK(store.typeCount() == 0);
}

#if defined(_WIN32)
TEST_CASE("plugin loads, runs its system, and unloads cleanly") {
    hbn::World world;
    hbn::plugin::PluginHost host(world);

    const auto loadResult = host.load(HBN_HELLO_PLUGIN);
    REQUIRE(loadResult.hasValue());
    CHECK(host.loaded());
    CHECK(host.components().typeCount() == 1);
    CHECK(host.assetTypeCount() == 1);
    REQUIRE(host.createdEntities().size() == 1);

    const HbnEntity entity = host.createdEntities()[0];
    CHECK(isNull(world.lookup(hbn::PersistentId{entity})));
    world.endFrame();
    CHECK_FALSE(isNull(world.lookup(hbn::PersistentId{entity})));

    auto* spin = static_cast<HelloSpin*>(host.components().get(entity, hello_spin_type_id()));
    REQUIRE(spin != nullptr);
    CHECK(spin->angle == 0.0f);

    world.runFrame(0.5f);
    spin = static_cast<HelloSpin*>(host.components().get(entity, hello_spin_type_id()));
    REQUIRE(spin != nullptr);
    CHECK(spin->angle > 0.0f);

    host.unload();
    CHECK_FALSE(host.loaded());
    CHECK(host.createdEntities().empty());
    CHECK(host.components().typeCount() == 0);
    CHECK(host.assetTypeCount() == 0);
    CHECK(world.scheduler().size() == 0);

    world.endFrame();
    CHECK(isNull(world.lookup(hbn::PersistentId{entity})));

    REQUIRE(host.load(HBN_HELLO_PLUGIN).hasValue());
    CHECK(host.loaded());
    host.unload();
}

TEST_CASE("plugin with an incompatible API version is rejected") {
    hbn::World world;
    hbn::plugin::PluginHost host(world);

    const auto result = host.load(HBN_BAD_API_PLUGIN);
    CHECK_FALSE(result.hasValue());
    CHECK(result.error().find("API version") != std::string::npos);
    CHECK_FALSE(host.loaded());
    CHECK(world.scheduler().size() == 0);
}

TEST_CASE("plugin load/unload cycles release all registrations") {
    hbn::World world;
    hbn::plugin::PluginHost host(world);

    for (int cycle = 0; cycle < 10; ++cycle) {
        REQUIRE(host.load(HBN_HELLO_PLUGIN).hasValue());
        world.endFrame();
        REQUIRE(host.createdEntities().size() == 1);
        const HbnEntity entityId = host.createdEntities()[0];
        const entt::entity entity = world.lookup(hbn::PersistentId{entityId});
        REQUIRE_FALSE(isNull(entity));
        CHECK(world.registry().valid(entity));

        host.unload();
        world.endFrame();

        CHECK_FALSE(host.loaded());
        CHECK(host.createdEntities().empty());
        CHECK(host.components().typeCount() == 0);
        CHECK(host.components().entityCount() == 0);
        CHECK(host.assetTypeCount() == 0);
        CHECK(world.scheduler().size() == 0);
        CHECK(isNull(world.lookup(hbn::PersistentId{entityId})));
        CHECK_FALSE(world.registry().valid(entity));
    }
}
#endif
