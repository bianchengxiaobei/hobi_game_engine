#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <hbn/asset/asset.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/planar_light_resolve.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/script_csharp/script_service.hpp>
#include <hbn/session/runtime.hpp>
#include <hbn/session/script_runtime_bindings.hpp>
#include <hbn/world/world.hpp>
#if defined(HBN_SESSION_TEST_AI)
#include <hbn/ai/ai.hpp>
#endif
#if defined(HBN_SESSION_TEST_NAV)
#include <hbn/nav/nav.hpp>
#endif
#if defined(HBN_SESSION_TEST_UI)
#include <hbn/ui/ui_service.hpp>
#endif

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

TEST_CASE("runtime config defaults to a headless fixed-step session") {
    const hbn::session::RuntimeConfig config;
    CHECK(config.headless);
    CHECK_FALSE(config.realtime);
    CHECK(config.enablePhysics);
    CHECK_FALSE(config.enablePhysics2D);
    CHECK(config.enableScripts);
    CHECK(config.enableRender);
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

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
TEST_CASE("runtime systems resolve planar lights into the render scene") {
    hbn::World world;
    hbn::asset::AssetService assets;
    hbn::session::RuntimeSystems systems;
    hbn::session::RuntimeConfig config;
    config.headless = true;
    config.enablePhysics = false;
    config.enablePhysics2D = false;
    config.enableAnimation = false;
    config.enableAudio = false;
    config.enableTimeline = false;
    config.enableUi = false;
    config.enableVfx = false;
    config.enableScripts = false;
    config.enablePlugins = false;
    config.enableStreaming = false;
    config.enableNav = false;
    config.enableAi = false;
    config.enableRender = true;
    std::string error;

    REQUIRE(systems.attach(world, config, &assets, nullptr, &error));
    const hbn::PersistentId lightId =
        world.commands().create({}, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            hbn::PlanarLight light;
            light.shape = hbn::PlanarLightShape::Global;
            light.color = hbn::Vec4{0.25F, 0.5F, 0.75F, 1.0F};
            world.registry().emplace<hbn::PlanarLight>(entity, light);
        });
    REQUIRE(lightId.valid());
    world.endFrame(0.0F);
    world.runFrame(0.0F);

    const hbn::session::RuntimeStats stats = systems.stats(world);
    CHECK(stats.planarLights == 1);
    CHECK(stats.planarShadowCasters == 0);
    CHECK(stats.spritesResolved == 0);
    CHECK_MESSAGE(stats.lastError.empty(), stats.lastError);

    systems.detach(world);
    const auto* planarRuntime =
        world.registry().ctx().find<hbn::scene::PlanarLightRuntime>();
    REQUIRE(planarRuntime != nullptr);
    CHECK(planarRuntime->cache.empty());
}
#endif

TEST_CASE("runtime systems attach an existing script service") {
    hbn::World world;
    hbn::script::ScriptService scripts;
    hbn::session::RuntimeSystems systems;
    hbn::session::RuntimeConfig config;
    config.enablePhysics = false;
    config.enableAnimation = false;
    config.enableRender = false;
    config.enableScripts = true;
    std::string error;

    REQUIRE(systems.attachWithScripts(world, config, nullptr, nullptr, scripts, &error));
    CHECK(systems.scriptService() == &scripts);
    CHECK(systems.scriptSystem() != nullptr);

    systems.detach(world);
    CHECK(systems.scriptService() == nullptr);
    CHECK(systems.scriptSystem() == nullptr);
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
TEST_CASE("runtime session initializes scripts loaded from a scene") {
    hbn::World source;
    source.commands().create({}, [&source](const entt::entity entity) {
        source.registry().emplace<hbn::Name>(entity, hbn::Name{"Player"});
        hbn::Script script;
        script.className = "Hobi.Scripting.TestScripts.CounterScript";
        source.registry().emplace<hbn::Script>(entity, script);
    });
    source.endFrame();

    hbn::scene::SceneData sceneData;
    std::string error;
    REQUIRE(hbn::scene::SceneWriter::write(source, {}, sceneData, &error));
    std::vector<std::byte> bytes;
    REQUIRE(hbn::scene::SceneWriter::encode(sceneData, bytes, &error));

    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "hbn_session_script_scene_test.hbnscene";
    {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        REQUIRE(file.good());
        file.write(reinterpret_cast<const char*>(bytes.data()),
                   static_cast<std::streamsize>(bytes.size()));
        REQUIRE(file.good());
    }

    hbn::session::RuntimeSession session;
    hbn::session::RuntimeConfig config;
    config.enablePhysics = false;
    config.enableAnimation = false;
    config.scriptAssembly = std::string(HBN_SCRIPTING_TEST_DIR) + "/Hobi.Scripting.TestScripts.dll";
    config.scriptRuntimeConfig =
        std::string(HBN_SCRIPTING_TEST_DIR) + "/Hobi.Scripting.runtimeconfig.json";
    config.scriptBootstrap = std::string(HBN_SCRIPTING_TEST_DIR) + "/Hobi.Scripting.dll";

    REQUIRE(session.initialize(config, &error));
    REQUIRE(session.loadScene(path.string(), &error));
    CHECK(session.world().registry().view<const hbn::Script>().size() == 1);

    REQUIRE(session.runFrames(1, &error));
    CHECK(session.stats().scriptsActive == 1);
    CHECK(session.stats().scriptsFailed == 0);
    CHECK_MESSAGE(session.stats().lastError.empty(), session.stats().lastError);

    session.shutdown();
    std::error_code removeError;
    std::filesystem::remove(path, removeError);
}

TEST_CASE("script runtime bindings install and clear callback table") {
    const std::filesystem::path assemblyPath =
        std::filesystem::path(HBN_SCRIPTING_TEST_DIR) / "Hobi.Scripting.TestScripts.dll";
    std::ifstream assemblyFile(assemblyPath, std::ios::binary | std::ios::ate);
    REQUIRE(assemblyFile.good());
    const std::streamoff assemblySize = assemblyFile.tellg();
    REQUIRE(assemblySize > 0);
    std::vector<std::byte> assembly(static_cast<std::size_t>(assemblySize));
    assemblyFile.seekg(0, std::ios::beg);
    assemblyFile.read(reinterpret_cast<char*>(assembly.data()),
                      static_cast<std::streamsize>(assembly.size()));
    REQUIRE(assemblyFile.good());

    hbn::script::ScriptServiceConfig serviceConfig;
    serviceConfig.runtimeConfigPath =
        std::string(HBN_SCRIPTING_TEST_DIR) + "/Hobi.Scripting.runtimeconfig.json";
    serviceConfig.bootstrapAssemblyPath =
        std::string(HBN_SCRIPTING_TEST_DIR) + "/Hobi.Scripting.dll";

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(serviceConfig, &error));
    REQUIRE(service.loadProject(assembly, &error));

    std::string requestedScene;
    std::string requestedElement;
    std::string requestedText;
    bool requestedVisible = true;
    bool sceneLoadSucceeded = true;
    hbn::session::ScriptRuntimeServices services;
    services.loadScene = [&requestedScene, &sceneLoadSucceeded](const std::string_view path,
                                                                std::string* loadError) {
        requestedScene = std::string(path);
        if (!sceneLoadSucceeded && loadError != nullptr) {
            *loadError = "script scene load rejected";
        }
        return sceneLoadSucceeded;
    };
    hbn::session::ScriptRuntimeBindings bindings =
        hbn::session::makeScriptRuntimeBindings(services);
    bindings.uiSetText = [&requestedElement, &requestedText](const std::string_view element,
                                                             const std::string_view text) {
        requestedElement = std::string(element);
        requestedText = std::string(text);
        return true;
    };
    bindings.uiSetVisible = [&requestedElement, &requestedVisible](const std::string_view element,
                                                                   const bool visible) {
        requestedElement = std::string(element);
        requestedVisible = visible;
        return true;
    };
    bindings.apply(service);

    const int sceneHandle =
        service.createInstance("Hobi.Scripting.TestScripts.SceneLoadScript", 200, &error);
    const int uiHandle =
        service.createInstance("Hobi.Scripting.TestScripts.UiEchoScript", 201, &error);
    REQUIRE(sceneHandle > 0);
    REQUIRE(uiHandle > 0);
    REQUIRE(service.update(0.0F, 1, false, &error));

    int value = -1;
    REQUIRE(service.getStateInt(sceneHandle, "scene_loaded", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(uiHandle, "ui_text", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(uiHandle, "ui_visible", value));
    CHECK(value == 1);
    CHECK(requestedScene == "levels/test.scene");
    CHECK(requestedText == "ready");
    CHECK_FALSE(requestedVisible);
    CHECK(service.lastError().empty());

    sceneLoadSucceeded = false;
    REQUIRE(service.update(0.0F, 2, false, &error));
    REQUIRE(service.getStateInt(sceneHandle, "scene_loaded", value));
    CHECK(value == 0);
    CHECK(service.lastError() == "script scene load rejected");

    bindings = {};
    bindings.apply(service);
    REQUIRE(service.update(0.0F, 3, false, &error));
    REQUIRE(service.getStateInt(sceneHandle, "scene_loaded", value));
    CHECK(value == 0);
    CHECK(service.lastError().empty());
    REQUIRE(service.getStateInt(uiHandle, "ui_text", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(uiHandle, "ui_visible", value));
    CHECK(value == 0);

    service.destroyInstance(sceneHandle);
    service.destroyInstance(uiHandle);
    service.shutdown();
}

TEST_CASE("runtime session forwards script scene load rejection") {
    hbn::World source;
    source.commands().create({}, [&source](const entt::entity entity) {
        source.registry().emplace<hbn::Name>(entity, hbn::Name{"SceneLoader"});
        hbn::Script script;
        script.className = "Hobi.Scripting.TestScripts.SceneLoadScript";
        source.registry().emplace<hbn::Script>(entity, script);
    });
    source.endFrame();

    hbn::scene::SceneData sceneData;
    std::string error;
    REQUIRE(hbn::scene::SceneWriter::write(source, {}, sceneData, &error));
    std::vector<std::byte> bytes;
    REQUIRE(hbn::scene::SceneWriter::encode(sceneData, bytes, &error));

    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "hbn_session_scene_load_rejection.hbnscene";
    {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        REQUIRE(file.good());
        file.write(reinterpret_cast<const char*>(bytes.data()),
                   static_cast<std::streamsize>(bytes.size()));
        REQUIRE(file.good());
    }

    hbn::session::RuntimeSession session;
    hbn::session::RuntimeConfig config;
    config.enablePhysics = false;
    config.enableAnimation = false;
    config.scriptAssembly = std::string(HBN_SCRIPTING_TEST_DIR) + "/Hobi.Scripting.TestScripts.dll";
    config.scriptRuntimeConfig =
        std::string(HBN_SCRIPTING_TEST_DIR) + "/Hobi.Scripting.runtimeconfig.json";
    config.scriptBootstrap = std::string(HBN_SCRIPTING_TEST_DIR) + "/Hobi.Scripting.dll";

    REQUIRE(session.initialize(config, &error));
    REQUIRE(session.loadScene(path.string(), &error));
    REQUIRE(session.runFrames(1, &error));

    const hbn::session::RuntimeStats stats = session.stats();
    CHECK(stats.scriptsActive == 1);
    CHECK(stats.scriptsFailed == 0);
    CHECK_MESSAGE(stats.lastError.find("already loaded a scene") != std::string::npos,
                  stats.lastError);

    session.shutdown();
    std::error_code removeError;
    std::filesystem::remove(path, removeError);
}

TEST_CASE("runtime session reports missing script scene path") {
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
        script.className = "Hobi.Scripting.TestScripts.SceneLoadScript";
        session.world().registry().emplace<hbn::Script>(entity, script);
    });
    session.world().endFrame(0.0F);

    REQUIRE(session.runFrames(1, &error));
    const hbn::session::RuntimeStats stats = session.stats();
    CHECK(stats.scriptsActive == 1);
    CHECK(stats.scriptsFailed == 0);
    CHECK_FALSE(stats.lastError.empty());

    session.shutdown();
}
#endif

#if defined(HBN_SESSION_TEST_SCRIPTING) && defined(HBN_SESSION_TEST_UI)
TEST_CASE("script runtime UI bindings target the latest document") {
    const std::filesystem::path assemblyPath =
        std::filesystem::path(HBN_SCRIPTING_TEST_DIR) / "Hobi.Scripting.TestScripts.dll";
    std::ifstream assemblyFile(assemblyPath, std::ios::binary | std::ios::ate);
    REQUIRE(assemblyFile.good());
    const std::streamoff assemblySize = assemblyFile.tellg();
    REQUIRE(assemblySize > 0);
    std::vector<std::byte> assembly(static_cast<std::size_t>(assemblySize));
    assemblyFile.seekg(0, std::ios::beg);
    assemblyFile.read(reinterpret_cast<char*>(assembly.data()),
                      static_cast<std::streamsize>(assembly.size()));
    REQUIRE(assemblyFile.good());

    hbn::script::ScriptServiceConfig serviceConfig;
    serviceConfig.runtimeConfigPath =
        std::string(HBN_SCRIPTING_TEST_DIR) + "/Hobi.Scripting.runtimeconfig.json";
    serviceConfig.bootstrapAssemblyPath =
        std::string(HBN_SCRIPTING_TEST_DIR) + "/Hobi.Scripting.dll";

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(serviceConfig, &error));
    REQUIRE(service.loadProject(assembly, &error));

    hbn::ui::UiService ui;
    hbn::ui::UiConfig uiConfig;
    uiConfig.root = std::filesystem::temp_directory_path().string();
    uiConfig.width = 320;
    uiConfig.height = 200;
    for (const char* font : {"C:/Windows/Fonts/segoeui.ttf", "C:/Windows/Fonts/arial.ttf"}) {
        if (std::filesystem::exists(font)) {
            uiConfig.font = font;
            break;
        }
    }
    REQUIRE(ui.initialize(uiConfig, &error));

    constexpr std::string_view kFirstDocument = R"(
<rml>
<head><style>body { font-family: SegoeUI; font-size: 18px; }</style></head>
<body>
    <div id="status">first</div>
    <div id="panel">panel</div>
</body>
</rml>)";
    constexpr std::string_view kSecondDocument = R"(
<rml>
<head><style>body { font-family: SegoeUI; font-size: 18px; }</style></head>
<body>
    <div id="status">second</div>
    <div id="panel">panel</div>
</body>
</rml>)";

    const hbn::ui::UiDocumentHandle first =
        ui.loadDocumentFromMemory(kFirstDocument, "first.rml", true, &error);
    const hbn::ui::UiDocumentHandle second =
        ui.loadDocumentFromMemory(kSecondDocument, "second.rml", true, &error);
    REQUIRE_MESSAGE(first != 0, error);
    REQUIRE_MESSAGE(second != 0, error);

    hbn::session::ScriptRuntimeServices services;
    services.ui = &ui;
    hbn::session::makeScriptRuntimeBindings(services).apply(service);

    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.UiEchoScript", 300, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.update(0.0F, 1, false, &error));
    CHECK(ui.text(second, "status") == "ready");
    CHECK(ui.text(first, "status") == "first");

    ui.unloadDocument(second);
    REQUIRE(service.update(0.0F, 2, false, &error));
    CHECK(ui.text(first, "status") == "ready");

    ui.unloadDocument(first);
    REQUIRE(service.update(0.0F, 3, false, &error));
    int value = -1;
    REQUIRE(service.getStateInt(handle, "ui_text", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(handle, "ui_visible", value));
    CHECK(value == 0);

    service.destroyInstance(handle);
    service.shutdown();
    ui.shutdown();
}
#endif

TEST_CASE("runtime session disables optional systems from config") {
    hbn::session::RuntimeConfig config;
    config.headless = true;
    config.enablePhysics = false;
    config.enableScripts = false;
    config.enableAnimation = false;
    config.enableAudio = false;
    config.enableTimeline = false;
    config.enableUi = false;
    config.enableVfx = false;
    config.enableNav = false;
    config.enableAi = false;
    config.enableStreaming = false;

    hbn::session::RuntimeSession session;
    std::string error;
    REQUIRE(session.initialize(config, &error));

    const hbn::session::RuntimeStats stats = session.stats();
    CHECK_FALSE(stats.features.audio);
    CHECK_FALSE(stats.features.timeline);
    CHECK_FALSE(stats.features.ui);
    CHECK_FALSE(stats.features.vfx);
    CHECK_FALSE(stats.features.nav);
    CHECK_FALSE(stats.features.ai);
    CHECK_FALSE(stats.features.streaming);
    CHECK(stats.audioVoices == 0);
    CHECK(stats.vfxParticles == 0);
    CHECK(stats.behaviorTrees == 0);
    CHECK(stats.streamingCells == 0);
    CHECK(stats.lastError.empty());

    session.shutdown();
}
#if defined(HBN_SESSION_TEST_NAV)
TEST_CASE("script runtime nav bindings use nav services") {
    hbn::World world;
    const hbn::PersistentId agent =
        world.commands().createWithId(hbn::PersistentId(700), {}, [](entt::entity) {});
    world.endFrame(0.0F);
    const entt::entity entity = world.lookup(agent);
    REQUIRE(world.registry().valid(entity));
    world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});

    hbn::nav::NavMeshService navMesh;
    hbn::nav::NavAgentSystem navAgents(navMesh);
    hbn::session::ScriptRuntimeServices services;
    services.world = &world;
    services.navMesh = &navMesh;
    services.navAgents = &navAgents;
    const hbn::session::ScriptRuntimeBindings bindings =
        hbn::session::makeScriptRuntimeBindings(services);

    hbn::Vec3 sampled{};
    CHECK_FALSE(bindings.nav.samplePosition({0.0F, 0.0F, 0.0F}, 1.0F, sampled));
    CHECK_FALSE(bindings.nav.isPathPending(agent));
    REQUIRE(bindings.nav.warp);
    REQUIRE(bindings.nav.warp(agent, hbn::Vec3{1.0F, 2.0F, 3.0F}));

    const hbn::LocalTransform& transform = world.registry().get<hbn::LocalTransform>(entity);
    CHECK(transform.position.x == 1.0F);
    CHECK(transform.position.y == 2.0F);
    CHECK(transform.position.z == 3.0F);
}
#endif

#if defined(HBN_SESSION_TEST_AI)
TEST_CASE("script runtime behavior tree bindings use ai service") {
    hbn::World world;
    const hbn::PersistentId id =
        world.commands().createWithId(hbn::PersistentId(701), {}, [](entt::entity) {});
    world.endFrame(0.0F);
    const entt::entity entity = world.lookup(id);
    REQUIRE(world.registry().valid(entity));
    world.registry().emplace<hbn::BehaviorTreeAgent>(entity, hbn::BehaviorTreeAgent{});

    hbn::ai::BehaviorTreeService behaviorTrees;
    std::string error;
    REQUIRE(behaviorTrees.initialize(world, nullptr, &error));

    hbn::session::ScriptRuntimeServices services;
    services.world = &world;
    services.behaviorTrees = &behaviorTrees;
    const hbn::session::ScriptRuntimeBindings bindings =
        hbn::session::makeScriptRuntimeBindings(services);

    hbn::script::ScriptBlackboardValue target;
    target.type = hbn::script::ScriptBlackboardType::Vec3;
    target.vec3Value = {3.0F, 0.0F, 4.0F};
    CHECK_FALSE(bindings.behaviorTree.setBlackboard(id, "target", target));

    const std::string xml = R"(<root BTCPP_format="4">
  <BehaviorTree ID="Test">
    <Wait seconds="0.1"/>
  </BehaviorTree>
</root>)";
    REQUIRE(behaviorTrees.loadTreeFromText(id, xml, &error));
    REQUIRE(bindings.behaviorTree.setBlackboard(id, "target", target));

    hbn::script::ScriptBlackboardValue stored;
    REQUIRE(bindings.behaviorTree.getBlackboard(id, "target", stored));
    CHECK(stored.type == hbn::script::ScriptBlackboardType::Vec3);
    CHECK(stored.vec3Value.x == 3.0F);
    CHECK(stored.vec3Value.y == 0.0F);
    CHECK(stored.vec3Value.z == 4.0F);
    CHECK(bindings.behaviorTree.restart(id));
    CHECK(bindings.behaviorTree.status(id) == static_cast<int>(hbn::ai::BehaviorTreeStatus::Idle));
    CHECK(bindings.behaviorTree.halt(id));
    CHECK_FALSE(bindings.behaviorTree.getBlackboard(id, "target", stored));

    behaviorTrees.shutdown();
}
#endif
