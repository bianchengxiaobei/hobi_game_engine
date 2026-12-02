#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <hbn/scene/components.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/session/runtime.hpp>
#include <hbn/world/world.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

TEST_CASE("runtime config defaults to a headless fixed-step session") {
    const hbn::session::RuntimeConfig config;
    CHECK(config.headless);
    CHECK_FALSE(config.realtime);
    CHECK(config.enablePhysics);
    CHECK(config.enableScripts);
    CHECK(config.enableAnimation);
    CHECK(config.enableAudio);
    CHECK(config.enableTimeline);
    CHECK(config.enableUi);
    CHECK(config.enableVfx);
    CHECK_FALSE(config.enableNav);
    CHECK_FALSE(config.enableAi);
    CHECK_FALSE(config.enableStreaming);
    CHECK(config.enablePlugins);
    CHECK(config.width == 640);
    CHECK(config.height == 360);
    CHECK(config.fixedDelta == doctest::Approx(1.0 / 60.0));
}

TEST_CASE("runtime systems attach and detach without owning a world") {
    hbn::World world;
    hbn::session::RuntimeSystems systems;
    hbn::session::RuntimeConfig config;
    config.enablePhysics = false;
    config.enableAnimation = false;
    std::string error;

    REQUIRE(systems.attach(world, config, nullptr, nullptr, &error));
    CHECK(error.empty());

    CHECK_FALSE(systems.attach(world, config, nullptr, nullptr, &error));
    CHECK(error.find("already attached") != std::string::npos);

    systems.detach(world);
    CHECK_FALSE(systems.loadScene(world, "scene.hbnscene", &error));
    CHECK(error.find("not attached") != std::string::npos);
    CHECK(systems.stats(world).frame == 0);
}

TEST_CASE("runtime session owns a world and advances fixed frames") {
    hbn::session::RuntimeSession session;
    hbn::session::RuntimeConfig config;
    config.fixedDelta = 1.0 / 30.0;
    config.enablePhysics = false;
    config.enableAnimation = false;
    std::string error;

    CHECK_FALSE(session.step(0.0f, &error));
    CHECK(error.find("not initialized") != std::string::npos);

    REQUIRE(session.initialize(config, &error));
    CHECK(error.empty());
    CHECK(session.stats().frame == 0);
    CHECK(session.world().commands().create().valid());

    REQUIRE(session.step(0.0f, &error));
    CHECK(session.stats().frame == 1);

    REQUIRE(session.runFrames(3, &error));
    CHECK(session.stats().frame == 4);

    session.shutdown();
    CHECK(session.stats().frame == 0);
    CHECK_FALSE(session.step(0.0f, &error));
}

TEST_CASE("runtime session reports missing scenes and headless screenshots") {
    hbn::session::RuntimeSession session;
    hbn::session::RuntimeConfig config;
    config.enablePhysics = false;
    config.enableAnimation = false;
    std::string error;

    CHECK_FALSE(session.loadScene("scene.hbnscene", &error));
    CHECK(error.find("not initialized") != std::string::npos);

    REQUIRE(session.initialize(config, &error));
    CHECK_FALSE(session.loadScene("missing-scene.hbnscene", &error));
    CHECK(error.find("failed to open file") != std::string::npos);

    CHECK_FALSE(session.screenshot("frame.png", &error));
    CHECK(error.find("render device") != std::string::npos);
}

TEST_CASE("runtime session loads a scene and steps physics") {
    hbn::World source;
    source.commands().create({}, [&source](const entt::entity entity) {
        source.registry().emplace<hbn::Name>(entity, hbn::Name{"Ground"});
        hbn::LocalTransform transform;
        transform.position = {0.0F, -0.5F, 0.0F};
        source.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::Collider collider;
        collider.size = {20.0F, 1.0F, 20.0F};
        source.registry().emplace<hbn::Collider>(entity, collider);
    });
    source.commands().create({}, [&source](const entt::entity entity) {
        source.registry().emplace<hbn::Name>(entity, hbn::Name{"Body"});
        hbn::LocalTransform transform;
        transform.position = {0.0F, 3.0F, 0.0F};
        source.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::Collider collider;
        collider.size = {1.0F, 1.0F, 1.0F};
        source.registry().emplace<hbn::Collider>(entity, collider);
        hbn::RigidBody body;
        body.motionType = hbn::MotionType::Dynamic;
        body.mass = 1.0F;
        source.registry().emplace<hbn::RigidBody>(entity, body);
    });
    source.endFrame();

    hbn::scene::SceneData sceneData;
    std::string error;
    REQUIRE(hbn::scene::SceneWriter::write(source, {}, sceneData, &error));
    std::vector<std::byte> bytes;
    REQUIRE(hbn::scene::SceneWriter::encode(sceneData, bytes, &error));

    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "hbn_session_scene_test.hbnscene";
    {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        REQUIRE(file.good());
        file.write(reinterpret_cast<const char*>(bytes.data()),
                   static_cast<std::streamsize>(bytes.size()));
        REQUIRE(file.good());
    }

    hbn::session::RuntimeSession session;
    hbn::session::RuntimeConfig config;
    config.enableAnimation = false;
    config.enableScripts = false;
    REQUIRE(session.initialize(config, &error));
    REQUIRE(session.loadScene(path.string(), &error));
    CHECK(session.stats().entities >= 2);

    REQUIRE(session.runFrames(120, &error));
    CHECK(session.stats().physicsBodies >= 2);

    entt::entity body = entt::null;
    for (const auto [entity, name] : session.world().registry().view<const hbn::Name>().each()) {
        if (name.value == "Body") {
            body = entity;
            break;
        }
    }
    REQUIRE(session.world().registry().valid(body));
    const hbn::LocalTransform* transform =
        session.world().registry().try_get<hbn::LocalTransform>(body);
    REQUIRE(transform != nullptr);
    CHECK(transform->position.y < 3.0F);
    CHECK(transform->position.y > 0.2F);

    std::error_code removeError;
    std::filesystem::remove(path, removeError);
}

#if defined(HBN_SESSION_TEST_SCRIPTING)
TEST_CASE("runtime session loads managed scripts from scene entities") {
    hbn::session::RuntimeSession session;
    hbn::session::RuntimeConfig config;
    config.enablePhysics = false;
    config.enableAnimation = false;
    config.scriptAssembly = std::string(HBN_SCRIPTING_TEST_DIR) + "/Hobi.Scripting.TestScripts.dll";
    config.scriptRuntimeConfig =
        std::string(HBN_SCRIPTING_TEST_DIR) + "/Hobi.Scripting.runtimeconfig.json";
    config.scriptBootstrap = std::string(HBN_SCRIPTING_TEST_DIR) + "/Hobi.Scripting.dll";
    std::string error;

    REQUIRE(session.initialize(config, &error));
    session.world().commands().create({}, [&session](const entt::entity entity) {
        hbn::Script script;
        script.className = "Hobi.Scripting.TestScripts.CounterScript";
        session.world().registry().emplace<hbn::Script>(entity, script);
    });
    session.world().endFrame(0.0F);

    REQUIRE(session.step(1.0F / 60.0F, &error));
    CHECK(session.stats().scriptsActive >= 1);
    CHECK(session.stats().scriptsFailed == 0);
    session.shutdown();
}
#endif
