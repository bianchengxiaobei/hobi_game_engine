#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <hbn/asset/asset.hpp>
#include <hbn/input/input.hpp>
#include <hbn/scene/animator.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/planar_light_resolve.hpp>
#include <hbn/scene/scene_writer.hpp>
#if defined(HBN_SESSION_TEST_TIMELINE)
#include <hbn/scene/timeline_config.hpp>
#include <hbn/timeline/timeline.hpp>
#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/raw_file_asset.hpp>
#include <parcel/assets/serializers.hpp>
#include <parcel/pack/pack.hpp>
#endif
#include <hbn/script_csharp/script_service.hpp>
#include <hbn/session/runtime.hpp>
#include <hbn/session/script_runtime_bindings.hpp>
#include <hbn/world/world.hpp>

#include "../../support/unique_temp_path.hpp"
#if defined(HBN_SESSION_TEST_AI)
#include <hbn/ai/ai.hpp>
#endif
#if defined(HBN_SESSION_TEST_NAV)
#include <hbn/nav/nav.hpp>
#endif
#if defined(HBN_SESSION_TEST_UI)
#include <RmlUi/Core.h>
#include <hbn/ui/ui_service.hpp>
#endif

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(HBN_SESSION_TEST_TIMELINE)
namespace {

constexpr std::string_view kSessionTimelineJson = R"json({
  "version": 1,
  "name": "SessionAutoPlay",
  "duration": 2.0,
  "bindings": [],
  "tracks": [],
  "clips": [],
  "markers": []
})json";

struct PackedSessionTimeline {
    std::filesystem::path root;
    hbn::asset::AssetGuid guid;
};

PackedSessionTimeline packSessionTimeline(const std::filesystem::path& root,
                                          const std::string_view packageName,
                                          const std::uint8_t guidSeed,
                                          const std::string_view address) {
    const std::filesystem::path project = root / "project";
    const std::filesystem::path cooked = root / "cooked";
    const std::filesystem::path output = root / "build";
    std::filesystem::create_directories(project);
    std::filesystem::create_directories(cooked);

    parcel::assets::TypeRegistry registry;
    REQUIRE(parcel::assets::RegisterStandardAssetSerializers(registry));
    parcel::assets::RawFileAsset raw;
    raw.name = "timeline.json";
    raw.data.resize(kSessionTimelineJson.size());
    for (std::size_t index = 0; index < kSessionTimelineJson.size(); ++index) {
        raw.data[index] = static_cast<std::byte>(kSessionTimelineJson[index]);
    }
    const auto encoded = parcel::assets::EncodeAssetBytes(raw, registry);
    REQUIRE(encoded);

    hbn::asset::AssetGuid guid;
    guid.bytes[0] = guidSeed;
    guid.bytes[15] = 0x4d;
    parcel::core::AssetGuid parcelGuid;
    parcelGuid.bytes = guid.bytes;
    {
        std::ofstream file(cooked / (parcelGuid.ToHex() + ".prca"), std::ios::binary);
        REQUIRE(file);
        const std::vector<std::byte>& bytes = encoded.Value();
        file.write(reinterpret_cast<const char*>(bytes.data()),
                   static_cast<std::streamsize>(bytes.size()));
        REQUIRE(file);
    }

    parcel::pack::PackConfig pack;
    pack.project_root = project.string();
    pack.cooked_root = cooked.string();
    pack.output_root = output.string();
    pack.package_name = std::string(packageName);
    pack.package_version = "1.0.0";
    pack.target = "windows";
    pack.jobs = 1;
    pack.use_source_path = false;
    pack.auto_collect_shaders = false;
    pack.clean_output = true;
    parcel::pack::CollectorConfig collector;
    collector.name = "timeline";
    collector.type = parcel::pack::CollectorType::Main;
    collector.files = {parcelGuid.ToHex() + ".prca"};
    collector.address_rule = parcel::pack::AddressRule::Address;
    collector.address = std::string(address);
    collector.bundle = "timeline";
    collector.share = false;
    pack.collectors.push_back(std::move(collector));

    const auto packed = parcel::pack::RunPack(pack);
    if (!packed) {
        MESSAGE("session timeline pack failed: " << packed.GetError().ToString());
    }
    REQUIRE(packed);
    return PackedSessionTimeline{std::filesystem::path(packed.Value().output_directory), guid};
}

} // namespace
#endif

TEST_CASE("runtime config defaults to a headless fixed-step session") {
    const hbn::session::RuntimeConfig config;
    CHECK(config.headless);
    CHECK_FALSE(config.realtime);
    CHECK(config.enablePhysics);
    CHECK_FALSE(config.enablePhysics2D);
    CHECK(config.enableScripts);
    CHECK(config.enableInput);
    CHECK(config.enableRender);
    CHECK(config.enableAnimation);
    CHECK(config.enableSecondary);
    CHECK(config.enableAudio);
    CHECK(config.enableTimeline);
    CHECK(config.autoPlayTimelines);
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

#if defined(HBN_SESSION_TEST_TIMELINE)
TEST_CASE("runtime session auto-plays a timeline config loaded from a scene") {
    if (!hbn::timeline::timelineRuntimeAvailable()) {
        return;
    }

    std::error_code fsError;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "hbn_session_timeline_autoplay";
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root);
    const PackedSessionTimeline packed = packSessionTimeline(
        root / "pack", "hbn_session_timeline_autoplay", 0x6a, "timeline/autoplay");

    hbn::World source;
    source.commands().create({}, [&source, &packed](const entt::entity entity) {
        hbn::TimelinePlayerConfig component;
        component.asset = packed.guid;
        component.loop = true;
        component.speed = 1.0F;
        source.registry().emplace<hbn::TimelinePlayerConfig>(entity, std::move(component));
    });
    source.endFrame();

    hbn::scene::SceneData scene;
    std::string error;
    REQUIRE(hbn::scene::SceneWriter::write(source, {}, scene, &error));
    std::vector<std::byte> bytes;
    REQUIRE(hbn::scene::SceneWriter::encode(scene, bytes, &error));
    const std::filesystem::path scenePath = root / "scene.hbnscene";
    {
        std::ofstream file(scenePath, std::ios::binary | std::ios::trunc);
        REQUIRE(file);
        file.write(reinterpret_cast<const char*>(bytes.data()),
                   static_cast<std::streamsize>(bytes.size()));
        REQUIRE(file);
    }

    hbn::session::RuntimeSession session;
    hbn::session::RuntimeConfig config;
    config.assetsRoot = packed.root.string();
    config.package = "hbn_session_timeline_autoplay";
    config.enablePhysics = false;
    config.enablePhysics2D = false;
    config.enableScripts = false;
    config.enableInput = false;
    config.enableRender = false;
    config.enableAnimation = false;
    config.enableAudio = false;
    config.enableUi = false;
    config.enableVfx = false;
    config.enablePlugins = false;
    config.enableNav = false;
    config.enableAi = false;
    config.enableStreaming = false;
    config.enableVegetation = false;
    config.enableTimeline = true;
    config.autoPlayTimelines = true;

    REQUIRE(session.initialize(config, &error));
    REQUIRE(session.loadScene(scenePath.string(), &error));

    const entt::registry& registry = session.world().registry();
    const auto players = registry.view<const hbn::timeline::TimelinePlayer>();
    REQUIRE(players.size() == 1);
    const entt::entity playerEntity = *players.begin();
    CHECK(registry.get<hbn::timeline::TimelinePlayer>(playerEntity).state ==
          hbn::timeline::TimelinePlaybackState::Playing);

    REQUIRE(session.runFrames(5, &error));
    const hbn::timeline::TimelinePlayer& player =
        registry.get<hbn::timeline::TimelinePlayer>(playerEntity);
    CHECK(player.state == hbn::timeline::TimelinePlaybackState::Playing);
    CHECK(player.time > 0.0);
    CHECK(session.stats().timelinePlayers == 1);
    CHECK(session.stats().timelinePlaying == 1);

    session.shutdown();
    std::filesystem::remove_all(root, fsError);
}
#endif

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
    const auto* planarRuntime = world.registry().ctx().find<hbn::scene::PlanarLightRuntime>();
    REQUIRE(planarRuntime != nullptr);
    CHECK(planarRuntime->cache.empty());
}
#endif

#if defined(HBN_SESSION_TEST_SECONDARY)
TEST_CASE("runtime systems attach the secondary soft body system") {
    hbn::World world;
    hbn::session::RuntimeSystems systems;
    hbn::session::RuntimeConfig config;
    config.headless = true;
    config.enableRender = false;
    config.enableAnimation = false;
    config.enableAudio = false;
    config.enableTimeline = false;
    config.enableUi = false;
    config.enableVfx = false;
    config.enableScripts = false;
    config.enableLocalization = false;
    config.enableSecondary = true;
    std::string error;

    REQUIRE(systems.attach(world, config, nullptr, nullptr, &error));
    hbn::session::RuntimeStats stats = systems.stats(world);
    CHECK(stats.features.secondary);
    CHECK(stats.softBodyInstances == 0);
    CHECK(stats.softBodyActive == 0);

    const hbn::PersistentId owner =
        world.commands().create({}, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            world.registry().emplace<hbn::SoftBody>(entity, hbn::SoftBody{});
        });
    REQUIRE(owner.valid());
    world.endFrame(0.0F);
    world.runPhase(hbn::FramePhase::FixedUpdate, 1.0F / 60.0F);

    stats = systems.stats(world);
    CHECK(stats.softBodyInstances == 1);
    CHECK(stats.softBodyActive == 0);

    systems.detach(world);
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

TEST_CASE("runtime session owns headless input and reports input stats") {
    hbn::session::RuntimeSession session;
    hbn::session::RuntimeConfig config;
    config.enablePhysics = false;
    config.enableAnimation = false;
    config.enableRender = false;
    std::string error;

    REQUIRE(session.initialize(config, &error));
    hbn::InputService* input = session.input();
    if (input == nullptr || !input->initialized()) {
        session.shutdown();
        return;
    }

    hbn::InputInjection jump;
    jump.action = "Jump";
    jump.hasButton = true;
    jump.button = true;
    input->queueInjection(jump);
    REQUIRE(session.step(1.0f / 60.0f, &error));
    CHECK(input->action("Jump").pressed);
    CHECK(input->action("Jump").held);

    const hbn::session::RuntimeStats stats = session.stats();
    CHECK(stats.inputAvailable);
    CHECK(stats.inputActions >= 3);
    CHECK_FALSE(stats.inputRebindActive);

    session.shutdown();
    CHECK(session.input() == nullptr);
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

TEST_CASE("script runtime bindings install input and scene request callbacks") {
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

    hbn::InputService input;
    hbn::InputConfig inputConfig;
    inputConfig.enableInHeadless = true;
    inputConfig.backends.rawInput = false;
    inputConfig.backends.xinput = false;
    inputConfig.backends.hid = false;
    REQUIRE_MESSAGE(input.initialize(inputConfig, nullptr, &error), error);
    REQUIRE(input.injectKey('w', true));
    input.update(1.0 / 60.0);

    std::vector<hbn::script::ScriptSceneOperation> operations;
    std::vector<std::string> paths;
    int debugLines = 0;
    int debugSpheres = 0;
    hbn::session::ScriptRuntimeServices services;
    services.input = &input;
    services.sceneRequest = [&operations, &paths](const hbn::script::ScriptSceneOperation operation,
                                                  const std::string_view path, std::string*) {
        operations.push_back(operation);
        paths.emplace_back(path);
        return true;
    };
    services.sceneStatus = [] {
        hbn::script::ScriptSceneStatus status;
        status.loaded = true;
        status.currentPath = "levels/next.hbnscene";
        return status;
    };
    hbn::session::ScriptRuntimeBindings bindings =
        hbn::session::makeScriptRuntimeBindings(services);
    bindings.debugDraw = [&debugLines,
                          &debugSpheres](const hbn::script::ScriptDebugDrawRequest& request) {
        if (request.shape == hbn::script::ScriptDebugDrawShape::Line) {
            ++debugLines;
        } else {
            ++debugSpheres;
        }
        return true;
    };
    bindings.apply(service);

    const int inputHandle =
        service.createInstance("Hobi.Scripting.TestScripts.InputProbeScript", 210, &error);
    const int sceneHandle =
        service.createInstance("Hobi.Scripting.TestScripts.SceneControlScript", 211, &error);
    const int debugHandle =
        service.createInstance("Hobi.Scripting.TestScripts.DebugDrawProbeScript", 213, &error);
    REQUIRE(inputHandle > 0);
    REQUIRE(sceneHandle > 0);
    REQUIRE(debugHandle > 0);
    REQUIRE(service.update(0.0F, 1, false, &error));

    int value = -1;
    REQUIRE(service.getStateInt(inputHandle, "action_found", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(inputHandle, "action_held", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(sceneHandle, "current_path", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(sceneHandle, "loaded", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(sceneHandle, "loading", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(sceneHandle, "last_error_empty", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(sceneHandle, "load", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(sceneHandle, "reload", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(sceneHandle, "unload", value));
    CHECK(value == 1);
    REQUIRE(operations.size() == 3);
    CHECK(operations[0] == hbn::script::ScriptSceneOperation::Load);
    CHECK(operations[1] == hbn::script::ScriptSceneOperation::Reload);
    CHECK(operations[2] == hbn::script::ScriptSceneOperation::Unload);
    CHECK(paths[0] == "levels/next.hbnscene");
    CHECK(paths[2].empty());
    REQUIRE(service.getStateInt(debugHandle, "debug_draw_done", value));
    CHECK(value == 1);
    CHECK(debugLines == 1);
    CHECK(debugSpheres == 1);

    bool uiTextCalled = false;
    service.setUiSetTextCallback([&uiTextCalled](std::string_view, std::string_view) {
        uiTextCalled = true;
        return true;
    });
    const int uiHandle =
        service.createInstance("Hobi.Scripting.TestScripts.UiEchoScript", 212, &error);
    REQUIRE(uiHandle > 0);

    hbn::session::ScriptRuntimeBindings{}.applyInputAndScene(service);
    REQUIRE(service.update(0.0F, 2, false, &error));
    REQUIRE(service.getStateInt(inputHandle, "action_found", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(sceneHandle, "load", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(uiHandle, "ui_text", value));
    CHECK(value == 1);
    CHECK(uiTextCalled);
    CHECK(debugLines == 2);
    CHECK(debugSpheres == 2);

    service.destroyInstance(inputHandle);
    service.destroyInstance(sceneHandle);
    service.destroyInstance(debugHandle);
    service.destroyInstance(uiHandle);
    service.shutdown();
    input.shutdown();
}

TEST_CASE("runtime session processes script scene load requests and preserves the old scene") {
    hbn::World source;
    const hbn::PersistentId sourceEntity =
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
    CHECK((session.world().lookup(sourceEntity) != entt::null));
    CHECK_MESSAGE(stats.lastError.find("levels/test.scene") != std::string::npos, stats.lastError);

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

TEST_CASE("script runtime animator bindings control existing clips") {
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

    hbn::World world;
    const hbn::PersistentId id =
        world.commands().createWithId(hbn::PersistentId(710), {}, [](entt::entity) {});
    world.endFrame(0.0F);
    const entt::entity entity = world.lookup(id);
    REQUIRE(world.registry().valid(entity));
    hbn::AnimationPlayer player;
    hbn::asset::AssetGuid first{};
    hbn::asset::AssetGuid second{};
    first.bytes[0] = 1;
    second.bytes[0] = 2;
    player.clips = {first, second};
    player.clipIndex = 0;
    player.time = 0.0F;
    player.speed = 1.0F;
    player.layers.resize(1);
    player.layers[0].clipIndex = 0;
    world.registry().emplace<hbn::AnimationPlayer>(entity, player);
    hbn::AnimationStateMachine machine;
    machine.state = 0;
    machine.transitions.push_back(
        hbn::AnimationStateTransition{0, 1, hbn::AnimationStateTrigger::End, 0, 0.0F});
    world.registry().emplace<hbn::AnimationStateMachine>(entity, machine);
    hbn::AnimationBlendTree tree;
    tree.enabled = true;
    tree.parameterX = 1.0F;
    tree.parameterY = 2.0F;
    world.registry().emplace<hbn::AnimationBlendTree>(entity, tree);
    hbn::MorphWeights morph;
    morph.weights = {0.25F, 0.5F};
    morph.targetNames = {"blink", "smile"};
    world.registry().emplace<hbn::MorphWeights>(entity, morph);
    hbn::AnimationFootIK foot;
    foot.enabled = true;
    world.registry().emplace<hbn::AnimationFootIK>(entity, foot);
    hbn::AnimationLookAtIK lookAt;
    lookAt.enabled = true;
    world.registry().emplace<hbn::AnimationLookAtIK>(entity, lookAt);
    hbn::CharacterController controller;
    controller.rootMotionTranslation = hbn::Vec3{1.5F, 0.0F, 0.0F};
    controller.hasRootMotion = true;
    world.registry().emplace<hbn::CharacterController>(entity, controller);

    hbn::scene::AnimatorSystem animators;
    hbn::session::ScriptRuntimeServices services;
    services.world = &world;
    services.animators = &animators;
    hbn::session::makeScriptRuntimeBindings(services).applyServices(service);
    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.AnimatorProbeScript", 710, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.update(0.0F, 1, false, &error));

    int value = -1;
    REQUIRE(service.getStateInt(handle, "has", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "count", value));
    CHECK(value == 2);
    REQUIRE(service.getStateInt(handle, "play", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "clip", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "playing", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "layers", value));
    CHECK(value == 2);
    REQUIRE(service.getStateInt(handle, "time", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "speed", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "root", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "pause", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "resume", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "layer_speed", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "layer_weight", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "layer_clip", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "layer_read", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "layer_read_speed", value));
    CHECK(value == 300);
    REQUIRE(service.getStateInt(handle, "layer_read_weight", value));
    CHECK(value == 50);
    REQUIRE(service.getStateInt(handle, "layer_read_clip", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(handle, "clip0", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "clip_index", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(handle, "stop", value));
    CHECK(value == 1);

    const auto& current = world.registry().get<hbn::AnimationPlayer>(entity);
    CHECK(current.clipIndex == 1);
    CHECK_FALSE(current.playing);
    CHECK(current.time == 0.0F);
    CHECK(current.speed == 2.0F);
    CHECK(current.applyRootMotion);
    REQUIRE(current.layers.size() == 1);
    CHECK(current.layers[0].speed == 3.0F);
    CHECK(current.layers[0].weight == 0.5F);
    CHECK(current.layers[0].clipIndex == 0);

    const int p42Handle =
        service.createInstance("Hobi.Scripting.TestScripts.AnimatorP42ProbeScript", 710, &error);
    REQUIRE(p42Handle > 0);
    REQUIRE(service.update(0.0F, 2, false, &error));
    REQUIRE(service.getStateInt(p42Handle, "morph_count", value));
    CHECK(value == 2);
    REQUIRE(service.getStateInt(p42Handle, "morph_get", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(p42Handle, "morph_value", value));
    CHECK(value == 25);
    REQUIRE(service.getStateInt(p42Handle, "morph_set", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(p42Handle, "state_set", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(p42Handle, "state_disabled", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(p42Handle, "blend_x", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(p42Handle, "blend_y", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(p42Handle, "blend_disabled", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(p42Handle, "ik_foot", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(p42Handle, "ik_look", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(p42Handle, "root_valid", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(p42Handle, "root_x", value));
    CHECK(value == 150);

    const auto& updatedMachine = world.registry().get<hbn::AnimationStateMachine>(entity);
    CHECK(updatedMachine.state == 1);
    CHECK_FALSE(updatedMachine.enabled);
    const auto& updatedTree = world.registry().get<hbn::AnimationBlendTree>(entity);
    CHECK_FALSE(updatedTree.enabled);
    CHECK(updatedTree.parameterX == 3.5F);
    CHECK(updatedTree.parameterY == 4.5F);
    const auto& updatedMorph = world.registry().get<hbn::MorphWeights>(entity);
    REQUIRE(updatedMorph.weights.size() == 2);
    CHECK(updatedMorph.weights[1] == 0.75F);
    const auto& updatedFoot = world.registry().get<hbn::AnimationFootIK>(entity);
    CHECK(updatedFoot.weight == 0.75F);
    CHECK(updatedFoot.left.position.x == 1.0F);
    CHECK(updatedFoot.right.position.z == 6.0F);
    const auto& updatedLookAt = world.registry().get<hbn::AnimationLookAtIK>(entity);
    CHECK(updatedLookAt.target.position.y == 2.0F);

    service.destroyInstance(p42Handle);
    service.destroyInstance(handle);
    service.shutdown();
}

#if defined(HBN_SESSION_TEST_SCRIPTING) && defined(HBN_SESSION_TEST_UI)

TEST_CASE("script runtime UI document bindings expose handles and operations") {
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
    <input id="field" type="text" value="initial"/>
</body>
</rml>)";
    constexpr std::string_view kSecondDocument = R"(
<rml>
<head><style>body { font-family: SegoeUI; font-size: 18px; }</style></head>
<body><div id="status">second</div></body>
</rml>)";
    const hbn::ui::UiDocumentHandle first =
        ui.loadDocumentFromMemory(kFirstDocument, "first.rml", true, &error);
    const hbn::ui::UiDocumentHandle second =
        ui.loadDocumentFromMemory(kSecondDocument, "second.rml", true, &error);
    REQUIRE_MESSAGE(first != 0, error);
    REQUIRE_MESSAGE(second != 0, error);
    CHECK(ui.findDocument("first.rml") == first);
    CHECK(ui.findDocument("second.rml") == second);
    CHECK(ui.findDocument("missing.rml") == 0);
    CHECK(ui.documentExists(first));
    bool visible = false;
    REQUIRE(ui.documentVisible(first, visible));
    CHECK(visible);

    hbn::session::ScriptRuntimeServices services;
    services.ui = &ui;
    hbn::session::makeScriptRuntimeBindings(services).applyServices(service);

    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.UiDocumentProbeScript", 301, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.update(0.0F, 1, false, &error));

    int value = -1;
    REQUIRE(service.getStateInt(handle, "valid", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "count", value));
    CHECK(value == 2);
    REQUIRE(service.getStateInt(handle, "at0", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "exists", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "text_ok", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "set_text", value));
    CHECK(value == 1);
    CHECK(ui.text(first, "status") == "document");
    REQUIRE(service.getStateInt(handle, "visible", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "set_visible", value));
    CHECK(value == 1);
    REQUIRE(ui.documentVisible(first, visible));
    CHECK_FALSE(visible);
    REQUIRE(service.getStateInt(handle, "value_ok", value));
    CHECK(value == 1);
    CHECK(ui.value(first, "field") == "42");
    REQUIRE(service.getStateInt(handle, "style", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "loaded", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "loaded_exists", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "unloaded", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "captures_pointer", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(handle, "pointer_over_ui", value));
    CHECK(value == 0);
    CHECK(ui.documentCount() == 2);
    CHECK(ui.documentAt(0) == first);
    CHECK(ui.documentAt(1) == second);

    service.destroyInstance(handle);
    service.shutdown();
    ui.shutdown();
}

TEST_CASE("script runtime UI events dispatch click delegated and value changes") {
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

    constexpr std::string_view kDocument = R"(
<rml>
<head><style>body { font-family: SegoeUI; font-size: 18px; }
#container { display: block; width: 200px; height: 80px; }
#row { display: block; width: 120px; height: 30px; }
#apply { display: block; width: 120px; height: 30px; }
#field { display: block; width: 200px; height: 30px; }</style></head>
<body>
    <div id="container"><div id="row">Row</div></div>
    <button id="apply">Apply</button>
    <input id="field" type="text" value="initial"/>
</body>
</rml>)";
    const hbn::ui::UiDocumentHandle document =
        ui.loadDocumentFromMemory(kDocument, "first.rml", true, &error);
    REQUIRE_MESSAGE(document != 0, error);

    hbn::session::ScriptRuntimeServices services;
    services.ui = &ui;
    hbn::session::makeScriptRuntimeBindings(services).applyServices(service);

    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.UiEventProbeScript", 302, &error);
    REQUIRE(handle > 0);
    int value = -1;
    REQUIRE(service.getStateInt(handle, "click_sub", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "delegated_sub", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "change_sub", value));
    CHECK(value == 1);

    auto* context = Rml::GetContext("hbn.ui");
    REQUIRE(context != nullptr);
    auto* root = context->GetDocument(0);
    REQUIRE(root != nullptr);
    auto* apply = root->GetElementById("apply");
    auto* row = root->GetElementById("row");
    auto* field = root->GetElementById("field");
    REQUIRE(apply != nullptr);
    REQUIRE(row != nullptr);
    REQUIRE(field != nullptr);
    Rml::Dictionary parameters;
    REQUIRE(apply->DispatchEvent("click", parameters));
    REQUIRE(row->DispatchEvent("click", parameters));
    REQUIRE(ui.setValue(document, "field", "42"));
    REQUIRE(field->DispatchEvent("change", parameters));

    REQUIRE(service.update(0.0F, 1, false, &error));
    REQUIRE(service.getStateInt(handle, "clicks", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "delegated_clicks", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "value_changes", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "value_ok", value));
    CHECK(value == 1);

    service.destroyInstance(handle);
    REQUIRE(apply->DispatchEvent("click", parameters));
    REQUIRE(service.update(0.0F, 2, false, &error));

    const int rebindHandle =
        service.createInstance("Hobi.Scripting.TestScripts.UiRebindProbeScript", 303, &error);
    REQUIRE(rebindHandle > 0);
    REQUIRE(service.getStateInt(rebindHandle, "sub", value));
    CHECK(value == 1);
    REQUIRE(ui.reloadDocuments(&error));
    REQUIRE(service.update(0.0F, 3, false, &error));
    REQUIRE(service.getStateInt(rebindHandle, "rebind", value));
    CHECK(value == 1);
    auto* reloadedRoot = context->GetDocument(0);
    REQUIRE(reloadedRoot != nullptr);
    auto* reloadedApply = reloadedRoot->GetElementById("apply");
    REQUIRE(reloadedApply != nullptr);
    REQUIRE(reloadedApply->DispatchEvent("click", parameters));
    REQUIRE(service.update(0.0F, 4, false, &error));
    REQUIRE(service.getStateInt(rebindHandle, "clicks", value));
    CHECK(value == 1);
    service.destroyInstance(rebindHandle);
    service.shutdown();
    ui.shutdown();
}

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
    hbn::session::makeScriptRuntimeBindings(services).applyServices(service);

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

#if defined(HBN_SESSION_TEST_LOCALIZATION)
TEST_CASE("runtime session loads localization and persists locale") {
    std::error_code fsError;
    const std::filesystem::path root = hbn::test::uniqueTempPath("hbn_session_localization");
    std::filesystem::remove_all(root, fsError);
    std::filesystem::create_directories(root);
    {
        std::ofstream table(root / "l10n.json", std::ios::binary);
        REQUIRE(table);
        table << R"({"hello":"Hello"})";
        REQUIRE(table);
    }
    {
        std::ofstream settings(root / "language-settings.ini", std::ios::binary);
        REQUIRE(settings);
        settings << "language=en\n";
        REQUIRE(settings);
    }
    {
        std::ofstream manifest(root / "package.json", std::ios::binary);
        REQUIRE(manifest);
        manifest << R"({"locale":{"default":"en","available":["en"]}})";
        REQUIRE(manifest);
    }

    hbn::session::RuntimeConfig config;
    config.projectRoot = root.string();
    config.languageSettings = "language-settings.ini";
    config.headless = true;
    config.enablePhysics = false;
    config.enableScripts = false;
    config.enableInput = false;
    config.enableRender = false;
    config.enableAnimation = false;
    config.enableAudio = false;
    config.enableTimeline = false;
    config.enableUi = false;
    config.enableVfx = false;
    config.enableVegetation = false;

    hbn::session::RuntimeSession session;
    std::string error;
    REQUIRE_MESSAGE(session.initialize(config, &error), error);
    CHECK(session.locale() == "en");
    CHECK(session.localize("hello") == "Hello");
    CHECK(session.stats().features.localization);
    CHECK(session.stats().locale == "en");

    REQUIRE(session.setLocale("en", &error));
    {
        std::ifstream settings(root / "language-settings.ini");
        REQUIRE(settings);
        std::string contents{std::istreambuf_iterator<char>(settings),
                             std::istreambuf_iterator<char>()};
        CHECK(contents.find("language=en") != std::string::npos);
    }
    CHECK_FALSE(session.setLocale("fr", &error));
    CHECK_FALSE(error.empty());
    CHECK(session.locale() == "en");

    session.shutdown();
    std::filesystem::remove_all(root, fsError);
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
    config.enableLocalization = false;

    hbn::session::RuntimeSession session;
    std::string error;
    REQUIRE(session.initialize(config, &error));

    const hbn::session::RuntimeStats stats = session.stats();
    CHECK_FALSE(stats.features.secondary);
    CHECK_FALSE(stats.features.audio);
    CHECK_FALSE(stats.features.timeline);
    CHECK_FALSE(stats.features.ui);
    CHECK_FALSE(stats.features.vfx);
    CHECK_FALSE(stats.features.nav);
    CHECK_FALSE(stats.features.ai);
    CHECK_FALSE(stats.features.streaming);
    CHECK_FALSE(stats.features.localization);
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
