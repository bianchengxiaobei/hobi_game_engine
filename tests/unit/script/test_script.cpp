#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <hbn/core/log.hpp>
#include <hbn/scene/ai_components.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/prefab.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/scene/vfx_components.hpp>
#include <hbn/scene/video_components.hpp>
#include <hbn/script_csharp/property_bag.hpp>
#include <hbn/script_csharp/script_component.hpp>
#include <hbn/script_csharp/script_file_watcher.hpp>
#include <hbn/script_csharp/script_hot_reload.hpp>
#include <hbn/script_csharp/script_service.hpp>
#include <hbn/script_csharp/script_system.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#include "script_host.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace {

std::vector<std::byte> readFile(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return {};
    }
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    if (size <= 0) {
        return {};
    }
    file.seekg(0, std::ios::beg);
    std::vector<char> bytes(static_cast<std::size_t>(size));
    file.read(bytes.data(), size);
    if (!file) {
        return {};
    }
    std::vector<std::byte> result(bytes.size());
    std::transform(bytes.begin(), bytes.end(), result.begin(),
                   [](const char value) { return static_cast<std::byte>(value); });
    return result;
}

hbn::script::ScriptServiceConfig config() {
    hbn::script::ScriptServiceConfig result;
    result.runtimeConfigPath =
        std::string(HBN_SCRIPTING_TEST_DIR) + "/Hobi.Scripting.runtimeconfig.json";
    result.bootstrapAssemblyPath = std::string(HBN_SCRIPTING_TEST_DIR) + "/Hobi.Scripting.dll";
    return result;
}

std::vector<std::byte> testAssembly() {
    return readFile(std::string(HBN_SCRIPTING_TEST_DIR) + "/Hobi.Scripting.TestScripts.dll");
}

hbn::Script makeScript(std::string className, const bool enabled = true) {
    hbn::Script script;
    script.className = std::move(className);
    script.enabled = enabled;
    return script;
}

} // namespace

TEST_CASE("script host ABI contract is v20 and rejects old managed versions") {
    using hbn::script::detail::HostApiV1;
    using hbn::script::detail::isManagedScriptHostAbiCompatible;
    using hbn::script::detail::ManagedFunctions;

    static_assert(hbn::script::detail::kScriptHostAbiVersion == 20);
    static_assert(sizeof(void*) == 8);
    static_assert(sizeof(HostApiV1) == 1120);
    static_assert(offsetof(HostApiV1, abiVersion) == 432);
    static_assert(offsetof(HostApiV1, navSamplePosition) == 408);
    static_assert(offsetof(HostApiV1, physics2DRaycast) == 440);
    static_assert(offsetof(HostApiV1, physics2DVehicle) == 592);
    static_assert(offsetof(HostApiV1, createEntity) == 600);
    static_assert(offsetof(HostApiV1, prefabInstantiate) == 712);
    static_assert(offsetof(HostApiV1, hasScript) == 720);
    static_assert(offsetof(HostApiV1, physics2DAngularVelocity) == 728);
    static_assert(offsetof(HostApiV1, physics2DApplyV2) == 736);
    static_assert(offsetof(HostApiV1, debugLine) == 744);
    static_assert(offsetof(HostApiV1, debugSphere) == 752);
    static_assert(offsetof(HostApiV1, physics2DOverlap) == 760);
    static_assert(offsetof(HostApiV1, inputQuery) == 768);
    static_assert(offsetof(HostApiV1, sceneRequest) == 776);
    static_assert(offsetof(HostApiV1, sceneStatus) == 784);
    static_assert(offsetof(HostApiV1, animatorParameter) == 792);
    static_assert(offsetof(HostApiV1, animatorLayerState) == 800);
    static_assert(offsetof(HostApiV1, uiLoadDocument) == 808);
    static_assert(offsetof(HostApiV1, uiSubscribe) == 920);
    static_assert(offsetof(HostApiV1, uiCaptureState) == 936);
    static_assert(offsetof(HostApiV1, uiDocumentSetVisible) == 968);
    static_assert(offsetof(HostApiV1, assetVariantSet) == 976);
    static_assert(offsetof(HostApiV1, assetVariantSetGroup) == 984);
    static_assert(offsetof(HostApiV1, assetVariantActive) == 992);
    static_assert(offsetof(HostApiV1, assetVariantStatus) == 1000);
    static_assert(offsetof(HostApiV1, animatorGetState) == 1008);
    static_assert(offsetof(HostApiV1, animatorClipDuration) == 1040);
    static_assert(offsetof(HostApiV1, animatorMorph) == 1048);
    static_assert(offsetof(HostApiV1, animatorIK) == 1056);
    static_assert(offsetof(HostApiV1, audioPlayEx) == 1064);
    static_assert(offsetof(HostApiV1, assetOp) == 1096);
    static_assert(offsetof(HostApiV1, l10nOp) == 1104);
    static_assert(offsetof(HostApiV1, sceneSave) == 1112);

    ManagedFunctions functions;
    CHECK_FALSE(isManagedScriptHostAbiCompatible(functions));
    functions.getAbiVersion = []() -> std::uint32_t { return 8; };
    CHECK_FALSE(isManagedScriptHostAbiCompatible(functions));
    functions.getAbiVersion = []() -> std::uint32_t { return 9; };
    CHECK_FALSE(isManagedScriptHostAbiCompatible(functions));
    functions.getAbiVersion = []() -> std::uint32_t { return 10; };
    CHECK_FALSE(isManagedScriptHostAbiCompatible(functions));
    functions.getAbiVersion = []() -> std::uint32_t { return 11; };
    CHECK_FALSE(isManagedScriptHostAbiCompatible(functions));
    functions.getAbiVersion = []() -> std::uint32_t { return 12; };
    CHECK_FALSE(isManagedScriptHostAbiCompatible(functions));
    functions.getAbiVersion = []() -> std::uint32_t { return 13; };
    CHECK_FALSE(isManagedScriptHostAbiCompatible(functions));
    functions.getAbiVersion = []() -> std::uint32_t { return 14; };
    CHECK_FALSE(isManagedScriptHostAbiCompatible(functions));
    functions.getAbiVersion = []() -> std::uint32_t { return 15; };
    CHECK_FALSE(isManagedScriptHostAbiCompatible(functions));
    functions.getAbiVersion = []() -> std::uint32_t { return 16; };
    CHECK_FALSE(isManagedScriptHostAbiCompatible(functions));
    functions.getAbiVersion = []() -> std::uint32_t { return 17; };
    CHECK_FALSE(isManagedScriptHostAbiCompatible(functions));
    functions.getAbiVersion = []() -> std::uint32_t { return 18; };
    CHECK_FALSE(isManagedScriptHostAbiCompatible(functions));
    functions.getAbiVersion = []() -> std::uint32_t { return 19; };
    CHECK_FALSE(isManagedScriptHostAbiCompatible(functions));
    functions.getAbiVersion = []() -> std::uint32_t { return 20; };
    CHECK(isManagedScriptHostAbiCompatible(functions));
}

TEST_CASE("script animation events dispatch before update") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));
    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.AnimationEventProbeScript", 77, &error);
    REQUIRE(handle > 0);

    hbn::script::ScriptAnimationEvent event;
    event.entity = 77;
    event.clip[0] = 1;
    event.nameHash = hbn::fnv1a64("Footstep");
    event.normalizedTime = 0.5F;
    event.time = 0.5F;
    event.kind = 0;
    service.enqueueAnimationEvent(event);
    REQUIRE(service.update(0.0F, 1, false, &error));

    int value = -1;
    REQUIRE(service.getStateInt(handle, "event_count", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "event_kind", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(handle, "event_hash_ok", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "event_entity_ok", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "event_normalized", value));
    CHECK(value == 50);
    REQUIRE(service.getStateInt(handle, "event_time", value));
    CHECK(value == 50);

    event.normalizedTime = 1.0F;
    event.time = 1.0F;
    event.kind = 1;
    service.enqueueAnimationEvent(event);
    REQUIRE(service.update(0.0F, 2, false, &error));
    REQUIRE(service.getStateInt(handle, "event_count", value));
    CHECK(value == 2);
    REQUIRE(service.getStateInt(handle, "event_kind", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "event_normalized", value));
    CHECK(value == 100);

    service.destroyInstance(handle);
    service.shutdown();
}

TEST_CASE("script ui api degrades without a ui service") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));

    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.UiDocumentProbeScript", 77, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.update(0.0F, 1, false, &error));
    int value = -1;
    REQUIRE(service.getStateInt(handle, "valid", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(handle, "count", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(handle, "loaded", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(handle, "unloaded", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "captures_pointer", value));
    CHECK(value == 0);
    service.destroyInstance(handle);
    service.shutdown();
}

TEST_CASE("script debug draw api forwards line and sphere callbacks") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));

    std::vector<hbn::script::ScriptDebugDrawRequest> requests;
    int lineCalls = 0;
    int sphereCalls = 0;
    service.setDebugDrawCallback([&](const hbn::script::ScriptDebugDrawRequest& request) {
        requests.push_back(request);
        if (request.shape == hbn::script::ScriptDebugDrawShape::Line) {
            ++lineCalls;
        } else {
            ++sphereCalls;
        }
        return true;
    });

    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.DebugDrawProbeScript", 42, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.update(1.0F / 60.0F, 1, false, &error));
    CHECK(lineCalls == 1);
    CHECK(sphereCalls == 1);
    REQUIRE(requests.size() == 2);

    const hbn::script::ScriptDebugDrawRequest& line = requests[0];
    CHECK(line.shape == hbn::script::ScriptDebugDrawShape::Line);
    CHECK(line.from.x == doctest::Approx(1.0F));
    CHECK(line.from.y == doctest::Approx(2.0F));
    CHECK(line.from.z == doctest::Approx(3.0F));
    CHECK(line.to.x == doctest::Approx(4.0F));
    CHECK(line.to.y == doctest::Approx(5.0F));
    CHECK(line.to.z == doctest::Approx(6.0F));
    CHECK(line.color.x == doctest::Approx(0.1F));
    CHECK(line.color.w == doctest::Approx(0.4F));
    CHECK_FALSE(line.depthTest);
    CHECK(line.duration == doctest::Approx(1.5F));

    const hbn::script::ScriptDebugDrawRequest& sphere = requests[1];
    CHECK(sphere.shape == hbn::script::ScriptDebugDrawShape::Sphere);
    CHECK(sphere.center.x == doctest::Approx(-1.0F));
    CHECK(sphere.center.y == doctest::Approx(-2.0F));
    CHECK(sphere.center.z == doctest::Approx(-3.0F));
    CHECK(sphere.radius == doctest::Approx(2.5F));
    CHECK(sphere.color.w == doctest::Approx(0.8F));
    CHECK_FALSE(sphere.depthTest);
    CHECK(sphere.segments == 12);
    CHECK(sphere.duration == doctest::Approx(2.5F));

    service.destroyInstance(handle);
    service.shutdown();
}

TEST_CASE("script host loads a managed project and runs lifecycle") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE_MESSAGE(service.initialize(config(), &error), error);
    REQUIRE(service.loadProject(assembly, &error));
    CHECK(service.typeCount() == 40);
    bool foundCounter = false;
    for (std::size_t index = 0; index < service.typeCount(); ++index) {
        foundCounter =
            foundCounter || service.typeName(index) == "Hobi.Scripting.TestScripts.CounterScript";
    }
    CHECK(foundCounter);
    const std::vector<hbn::script::ScriptTypeInfo> types = service.types();
    REQUIRE(types.size() == service.typeCount());
    for (std::size_t index = 0; index < types.size(); ++index) {
        CHECK(types[index].id == hbn::script::scriptTypeId(types[index].name));
        CHECK(service.typeId(index) == types[index].id);
        CHECK(service.typeNameForId(types[index].id) == types[index].name);
    }
    const hbn::script::ScriptTypeInfo* metadata = nullptr;
    for (const hbn::script::ScriptTypeInfo& type : types) {
        if (type.name == "Hobi.Scripting.TestScripts.MetadataScript") {
            metadata = &type;
            break;
        }
    }
    REQUIRE(metadata != nullptr);
    REQUIRE(metadata->fields.size() == 8);
    CHECK(metadata->fields[0].name == "Enabled");
    CHECK(metadata->fields[0].type == hbn::script::ScriptFieldType::Bool);
    CHECK(metadata->fields[1].name == "Label");
    CHECK(metadata->fields[1].type == hbn::script::ScriptFieldType::String);
    CHECK(metadata->fields[2].name == "Speed");
    CHECK(metadata->fields[2].type == hbn::script::ScriptFieldType::Int);
    CHECK(metadata->fields[3].name == "Target");
    CHECK(metadata->fields[3].type == hbn::script::ScriptFieldType::Vec3);
    CHECK(metadata->fields[4].name == "TargetEntity");
    CHECK(metadata->fields[4].type == hbn::script::ScriptFieldType::Entity);
    CHECK(metadata->fields[5].name == "Tint");
    CHECK(metadata->fields[5].type == hbn::script::ScriptFieldType::Vec4);
    CHECK(metadata->fields[6].name == "Uv");
    CHECK(metadata->fields[6].type == hbn::script::ScriptFieldType::Vec2);
    CHECK(metadata->fields[7].name == "Weight");
    CHECK(metadata->fields[7].type == hbn::script::ScriptFieldType::Float);

    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.CounterScript", 42, &error);
    REQUIRE(handle > 0);
    int value = -1;
    REQUIRE(service.getStateInt(handle, "counter", value));
    CHECK(value == 0);
    REQUIRE(service.update(1.0F / 60.0F, 1, false, &error));
    REQUIRE(service.getStateInt(handle, "counter", value));
    CHECK(value == 1);
    service.destroyInstance(handle);
    CHECK(service.stats().instanceCount == 0);
    service.shutdown();
}

TEST_CASE("script vfx api bridges the emitter component") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::World world;
    const hbn::PersistentId entityId = world.commands().createWithId(
        hbn::PersistentId(42), {}, [](entt::entity entity) { (void)entity; });
    world.endFrame(0.0F);

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));
    service.setWorld(&world);
    const int handle = service.createInstance("Hobi.Scripting.TestScripts.VfxDriverScript",
                                              entityId.value, &error);
    REQUIRE(handle > 0);

    REQUIRE(service.update(1.0F / 60.0F, 1, false, &error));
    world.endFrame(0.0F);
    REQUIRE(service.update(1.0F / 60.0F, 2, false, &error));

    int added = 0;
    int present = 0;
    int set = 0;
    int nameOk = 0;
    int sizeEnd = 0;
    int softDistance = 0;
    int sortingOrder = 0;
    int play = 0;
    int pause = 0;
    int restart = 0;
    int step = 0;
    int rate = 0;
    REQUIRE(service.getStateInt(handle, "vfx_added", added));
    REQUIRE(service.getStateInt(handle, "vfx_has", present));
    REQUIRE(service.getStateInt(handle, "vfx_set", set));
    REQUIRE(service.getStateInt(handle, "vfx_name", nameOk));
    REQUIRE(service.getStateInt(handle, "vfx_size_end", sizeEnd));
    REQUIRE(service.getStateInt(handle, "vfx_soft_distance", softDistance));
    REQUIRE(service.getStateInt(handle, "vfx_sorting_order", sortingOrder));
    REQUIRE(service.getStateInt(handle, "vfx_play", play));
    REQUIRE(service.getStateInt(handle, "vfx_pause", pause));
    REQUIRE(service.getStateInt(handle, "vfx_restart", restart));
    REQUIRE(service.getStateInt(handle, "vfx_step", step));
    REQUIRE(service.getStateInt(handle, "vfx_rate", rate));
    CHECK(added == 1);
    CHECK(present == 1);
    CHECK(set == 1);
    CHECK(nameOk == 1);
    CHECK(sizeEnd == 200);
    CHECK(softDistance == 35);
    CHECK(sortingOrder == -3);
    CHECK(play == 1);
    CHECK(pause == 1);
    CHECK(restart == 1);
    CHECK(step == 1);
    CHECK(rate == 1);

    const entt::entity entity = world.lookup(entityId);
    REQUIRE(world.registry().valid(entity));
    const auto* emitter = world.registry().try_get<hbn::vfx::VfxEmitter>(entity);
    REQUIRE(emitter != nullptr);
    CHECK(emitter->effect.name == "managed");
    CHECK(emitter->assetPath == "managed.vfxb");
    CHECK(emitter->effect.emissionRate == doctest::Approx(18.0F));
    CHECK(emitter->effect.sizeOverLife.keys[1].value == doctest::Approx(2.0F));
    CHECK(emitter->effect.softDistance == doctest::Approx(0.35F));
    CHECK(emitter->playing);
    CHECK(emitter->restartRequested);
    CHECK(emitter->stepRequested);
    CHECK(emitter->playRate == doctest::Approx(0.75F));
    CHECK(emitter->sortingOrder == -3);

    service.setWorld(nullptr);
    service.shutdown();
}

TEST_CASE("script video api bridges the player component") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::World world;
    const hbn::PersistentId entityId = world.commands().createWithId(
        hbn::PersistentId(42), {}, [](entt::entity entity) { (void)entity; });
    world.endFrame(0.0F);

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));
    service.setWorld(&world);
    service.setVideoStatusCallback([](hbn::PersistentId, hbn::script::ScriptVideoStatus& status) {
        status.time = 12.5;
        status.duration = 30.0;
        status.playing = true;
        return true;
    });
    const int handle = service.createInstance("Hobi.Scripting.TestScripts.VideoDriverScript",
                                              entityId.value, &error);
    REQUIRE(handle > 0);

    REQUIRE(service.update(1.0F / 60.0F, 1, false, &error));
    world.endFrame(0.0F);
    REQUIRE(service.update(1.0F / 60.0F, 2, false, &error));

    int added = 0;
    int present = 0;
    int set = 0;
    int pathOk = 0;
    int subtitleOk = 0;
    int speed = 0;
    int sortingOrder = 0;
    int time = 0;
    int duration = 0;
    int status = 0;
    int play = 0;
    int pause = 0;
    int seek = 0;
    int restart = 0;
    REQUIRE(service.getStateInt(handle, "video_added", added));
    REQUIRE(service.getStateInt(handle, "video_has", present));
    REQUIRE(service.getStateInt(handle, "video_set", set));
    REQUIRE(service.getStateInt(handle, "video_path", pathOk));
    REQUIRE(service.getStateInt(handle, "video_subtitle", subtitleOk));
    REQUIRE(service.getStateInt(handle, "video_speed", speed));
    REQUIRE(service.getStateInt(handle, "video_sorting_order", sortingOrder));
    REQUIRE(service.getStateInt(handle, "video_time", time));
    REQUIRE(service.getStateInt(handle, "video_duration", duration));
    REQUIRE(service.getStateInt(handle, "video_status", status));
    REQUIRE(service.getStateInt(handle, "video_play", play));
    REQUIRE(service.getStateInt(handle, "video_pause", pause));
    REQUIRE(service.getStateInt(handle, "video_seek", seek));
    REQUIRE(service.getStateInt(handle, "video_restart", restart));
    CHECK(added == 1);
    CHECK(present == 1);
    CHECK(set == 1);
    CHECK(pathOk == 1);
    CHECK(subtitleOk == 1);
    CHECK(speed == 125);
    CHECK(sortingOrder == -3);
    CHECK(time == 125);
    CHECK(duration == 300);
    CHECK(status == 1);
    CHECK(play == 1);
    CHECK(pause == 1);
    CHECK(seek == 1);
    CHECK(restart == 1);

    const entt::entity entity = world.lookup(entityId);
    REQUIRE(world.registry().valid(entity));
    const auto* player = world.registry().try_get<hbn::VideoPlayer>(entity);
    REQUIRE(player != nullptr);
    CHECK(player->assetPath == "video/managed.webm");
    CHECK(player->subtitlePath == "video/managed.vtt");
    CHECK_FALSE(player->playOnAwake);
    CHECK_FALSE(player->paused);
    CHECK(player->loop);
    CHECK(player->muted);
    CHECK(player->muteEmbeddedAudio);
    CHECK(player->volume == doctest::Approx(0.5F));
    CHECK(player->playbackSpeed == doctest::Approx(1.25F));
    CHECK(player->renderMode == hbn::VideoRenderMode::Fullscreen);
    CHECK(player->aspectMode == hbn::VideoAspectMode::Cover);
    CHECK(player->surfaceSize.x == doctest::Approx(16.0F));
    CHECK(player->surfaceSize.y == doctest::Approx(9.0F));
    CHECK(player->doubleSided);
    CHECK_FALSE(player->receiveScenePostProcess);
    CHECK_FALSE(player->subtitlesEnabled);
    CHECK(player->sortingLayer == 2);
    CHECK(player->sortingOrder == -3);
    CHECK(player->rendererPriority == 4);
    CHECK(player->restartRequested);
    CHECK(player->seekRequested);
    CHECK(player->seekTime == doctest::Approx(2.5));

    REQUIRE(service.update(1.0F / 60.0F, 3, false, &error));
    world.endFrame(0.0F);
    int removed = 0;
    REQUIRE(service.getStateInt(handle, "video_remove", removed));
    CHECK(removed == 1);
    CHECK(world.registry().try_get<hbn::VideoPlayer>(entity) == nullptr);

    service.setWorld(nullptr);
    service.shutdown();
}

TEST_CASE("script time api tracks delta frame and elapsed") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));
    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.TimeEchoScript", 5, &error);
    REQUIRE(handle > 0);

    REQUIRE(service.update(0.25F, 7, false, &error));
    int deltaMilliseconds = -1;
    int elapsedMilliseconds = -1;
    int frame = -1;
    REQUIRE(service.getStateInt(handle, "dt_ms", deltaMilliseconds));
    REQUIRE(service.getStateInt(handle, "elapsed_ms", elapsedMilliseconds));
    REQUIRE(service.getStateInt(handle, "frame", frame));
    CHECK(deltaMilliseconds == 250);
    CHECK(elapsedMilliseconds == 250);
    CHECK(frame == 7);

    REQUIRE(service.update(0.25F, 7, true, &error));
    REQUIRE(service.getStateInt(handle, "elapsed_ms", elapsedMilliseconds));
    CHECK(elapsedMilliseconds == 250);

    REQUIRE(service.update(0.5F, 8, false, &error));
    REQUIRE(service.getStateInt(handle, "dt_ms", deltaMilliseconds));
    REQUIRE(service.getStateInt(handle, "elapsed_ms", elapsedMilliseconds));
    REQUIRE(service.getStateInt(handle, "frame", frame));
    CHECK(deltaMilliseconds == 500);
    CHECK(elapsedMilliseconds == 750);
    CHECK(frame == 8);
    service.shutdown();
}

TEST_CASE("script time scale and pause affect delta time") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));
    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.TimeControlScript", 12, &error);
    REQUIRE(handle > 0);

    int deltaMilliseconds = -1;
    int unscaledMilliseconds = -1;
    int elapsedMilliseconds = -1;
    int scale = -1;
    int paused = -1;
    REQUIRE(service.update(0.25F, 2, false, &error));
    REQUIRE(service.getStateInt(handle, "dt_ms", deltaMilliseconds));
    REQUIRE(service.getStateInt(handle, "unscaled_ms", unscaledMilliseconds));
    REQUIRE(service.getStateInt(handle, "elapsed_ms", elapsedMilliseconds));
    REQUIRE(service.getStateInt(handle, "scale_x100", scale));
    REQUIRE(service.getStateInt(handle, "paused", paused));
    CHECK(deltaMilliseconds == 500);
    CHECK(unscaledMilliseconds == 250);
    CHECK(elapsedMilliseconds == 250);
    CHECK(scale == 200);
    CHECK(paused == 0);

    REQUIRE(service.update(0.10F, 3, false, &error));
    REQUIRE(service.getStateInt(handle, "dt_ms", deltaMilliseconds));
    REQUIRE(service.getStateInt(handle, "unscaled_ms", unscaledMilliseconds));
    REQUIRE(service.getStateInt(handle, "elapsed_ms", elapsedMilliseconds));
    REQUIRE(service.getStateInt(handle, "paused", paused));
    CHECK(deltaMilliseconds == 0);
    CHECK(unscaledMilliseconds == 100);
    CHECK(elapsedMilliseconds == 350);
    CHECK(paused == 1);

    REQUIRE(service.update(0.10F, 4, false, &error));
    REQUIRE(service.getStateInt(handle, "dt_ms", deltaMilliseconds));
    REQUIRE(service.getStateInt(handle, "unscaled_ms", unscaledMilliseconds));
    REQUIRE(service.getStateInt(handle, "elapsed_ms", elapsedMilliseconds));
    REQUIRE(service.getStateInt(handle, "paused", paused));
    CHECK(deltaMilliseconds == 0);
    CHECK(unscaledMilliseconds == 100);
    CHECK(elapsedMilliseconds == 450);
    CHECK(paused == 1);

    REQUIRE(service.update(0.10F, 5, false, &error));
    REQUIRE(service.getStateInt(handle, "elapsed_ms", elapsedMilliseconds));
    REQUIRE(service.getStateInt(handle, "scale_x100", scale));
    CHECK(elapsedMilliseconds == 550);
    CHECK(scale == 50);

    REQUIRE(service.update(0.10F, 6, false, &error));
    REQUIRE(service.getStateInt(handle, "dt_ms", deltaMilliseconds));
    REQUIRE(service.getStateInt(handle, "unscaled_ms", unscaledMilliseconds));
    REQUIRE(service.getStateInt(handle, "elapsed_ms", elapsedMilliseconds));
    REQUIRE(service.getStateInt(handle, "scale_x100", scale));
    REQUIRE(service.getStateInt(handle, "paused", paused));
    CHECK(deltaMilliseconds == 10000);
    CHECK(unscaledMilliseconds == 100);
    CHECK(elapsedMilliseconds == 650);
    CHECK(scale == 10000);
    CHECK(paused == 0);
    service.shutdown();
}

TEST_CASE("script input api exposes the native snapshot") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));
    hbn::script::ScriptInputState input;
    input.available = true;
    input.moveX = 1.0F;
    input.moveY = -1.0F;
    input.jumpPressed = true;
    input.jumpHeld = true;
    input.fireHeld = true;
    input.frame = 9;
    service.setInputState(input);

    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.InputEchoScript", 6, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.update(0.0F, 9, false, &error));
    int available = -1;
    int moveX = 0;
    int moveY = 0;
    int jump = 0;
    int fire = 0;
    int frame = -1;
    REQUIRE(service.getStateInt(handle, "input_available", available));
    REQUIRE(service.getStateInt(handle, "move_x", moveX));
    REQUIRE(service.getStateInt(handle, "move_y", moveY));
    REQUIRE(service.getStateInt(handle, "jump", jump));
    REQUIRE(service.getStateInt(handle, "fire", fire));
    REQUIRE(service.getStateInt(handle, "frame", frame));
    CHECK(available == 1);
    CHECK(moveX == 100);
    CHECK(moveY == -100);
    CHECK(jump == 1);
    CHECK(fire == 1);
    CHECK(frame == 9);
    service.shutdown();
}

TEST_CASE("script input query api exposes actions and raw devices") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));
    service.setInputQueryCallback([](const hbn::script::ScriptInputQueryOperation operation,
                                     const std::string_view name, const std::uint32_t index,
                                     hbn::script::ScriptInputQueryResult& result) {
        result = {};
        switch (operation) {
        case hbn::script::ScriptInputQueryOperation::Action:
            if (name != "Move") {
                return false;
            }
            result.available = true;
            result.pressed = true;
            result.held = true;
            result.value = 0.5F;
            result.axis = {-0.25F, 0.75F};
            return true;
        case hbn::script::ScriptInputQueryOperation::Mouse:
            result.available = true;
            result.position = {10.0F, 20.0F};
            result.delta = {1.0F, -2.0F};
            result.wheel = 3.5F;
            return true;
        case hbn::script::ScriptInputQueryOperation::MouseButton:
            result.available = index == 0;
            result.held = index == 0;
            result.pressed = index == 0;
            return true;
        case hbn::script::ScriptInputQueryOperation::Key:
            result.available = index == 60;
            result.held = index == 60;
            result.pressed = index == 60;
            return true;
        case hbn::script::ScriptInputQueryOperation::GamepadAxis:
            result.available = index == 0;
            result.value = index == 0 ? 0.75F : 0.0F;
            return true;
        case hbn::script::ScriptInputQueryOperation::GamepadButton:
            result.available = index == 0;
            result.held = index == 0;
            result.pressed = index == 0;
            return true;
        case hbn::script::ScriptInputQueryOperation::UiCapture:
            result.uiCapturesPointer = true;
            result.uiCapturesText = true;
            result.focused = true;
            result.pointerOverUi = true;
            return true;
        }
        return false;
    });

    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.InputProbeScript", 13, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.update(0.0F, 10, false, &error));

    int actionFound = -1;
    int actionAvailable = -1;
    int actionPressed = -1;
    int actionHeld = -1;
    int actionReleased = -1;
    int actionValue = 0;
    int actionAxisX = 0;
    int actionAxisY = 0;
    int unknownAction = -1;
    int axisX = 0;
    int axis2DX = 0;
    int button = -1;
    int buttonDown = -1;
    int buttonUp = -1;
    REQUIRE(service.getStateInt(handle, "action_found", actionFound));
    REQUIRE(service.getStateInt(handle, "action_available", actionAvailable));
    REQUIRE(service.getStateInt(handle, "action_pressed", actionPressed));
    REQUIRE(service.getStateInt(handle, "action_held", actionHeld));
    REQUIRE(service.getStateInt(handle, "action_released", actionReleased));
    REQUIRE(service.getStateInt(handle, "action_value_x100", actionValue));
    REQUIRE(service.getStateInt(handle, "action_axis_x100", actionAxisX));
    REQUIRE(service.getStateInt(handle, "action_axis_y100", actionAxisY));
    REQUIRE(service.getStateInt(handle, "unknown_action", unknownAction));
    REQUIRE(service.getStateInt(handle, "axis_x100", axisX));
    REQUIRE(service.getStateInt(handle, "axis2d_x100", axis2DX));
    REQUIRE(service.getStateInt(handle, "button", button));
    REQUIRE(service.getStateInt(handle, "button_down", buttonDown));
    REQUIRE(service.getStateInt(handle, "button_up", buttonUp));
    CHECK(actionFound == 1);
    CHECK(actionAvailable == 1);
    CHECK(actionPressed == 1);
    CHECK(actionHeld == 1);
    CHECK(actionReleased == 0);
    CHECK(actionValue == 50);
    CHECK(actionAxisX == -25);
    CHECK(actionAxisY == 75);
    CHECK(unknownAction == 0);
    CHECK(axisX == 50);
    CHECK(axis2DX == -25);
    CHECK(button == 1);
    CHECK(buttonDown == 1);
    CHECK(buttonUp == 0);

    int mouseX = 0;
    int mouseY = 0;
    int mouseDX = 0;
    int mouseDY = 0;
    int mouseWheel = 0;
    int mouseLeft = -1;
    int mouseLeftDown = -1;
    int keySpace = -1;
    int keySpaceDown = -1;
    int padAxis = 0;
    int padSouth = -1;
    int padSouthDown = -1;
    int uiPointer = -1;
    int uiKeyboard = -1;
    int uiText = -1;
    int focused = -1;
    int pointerOver = -1;
    REQUIRE(service.getStateInt(handle, "mouse_x", mouseX));
    REQUIRE(service.getStateInt(handle, "mouse_y", mouseY));
    REQUIRE(service.getStateInt(handle, "mouse_dx", mouseDX));
    REQUIRE(service.getStateInt(handle, "mouse_dy", mouseDY));
    REQUIRE(service.getStateInt(handle, "mouse_wheel_x100", mouseWheel));
    REQUIRE(service.getStateInt(handle, "mouse_left", mouseLeft));
    REQUIRE(service.getStateInt(handle, "mouse_left_down", mouseLeftDown));
    REQUIRE(service.getStateInt(handle, "key_space", keySpace));
    REQUIRE(service.getStateInt(handle, "key_space_down", keySpaceDown));
    REQUIRE(service.getStateInt(handle, "pad_axis_x100", padAxis));
    REQUIRE(service.getStateInt(handle, "pad_south", padSouth));
    REQUIRE(service.getStateInt(handle, "pad_south_down", padSouthDown));
    REQUIRE(service.getStateInt(handle, "ui_pointer", uiPointer));
    REQUIRE(service.getStateInt(handle, "ui_keyboard", uiKeyboard));
    REQUIRE(service.getStateInt(handle, "ui_text", uiText));
    REQUIRE(service.getStateInt(handle, "focused", focused));
    REQUIRE(service.getStateInt(handle, "pointer_over", pointerOver));
    CHECK(mouseX == 10);
    CHECK(mouseY == 20);
    CHECK(mouseDX == 1);
    CHECK(mouseDY == -2);
    CHECK(mouseWheel == 350);
    CHECK(mouseLeft == 1);
    CHECK(mouseLeftDown == 1);
    CHECK(keySpace == 1);
    CHECK(keySpaceDown == 1);
    CHECK(padAxis == 75);
    CHECK(padSouth == 1);
    CHECK(padSouthDown == 1);
    CHECK(uiPointer == 1);
    CHECK(uiKeyboard == 0);
    CHECK(uiText == 1);
    CHECK(focused == 1);
    CHECK(pointerOver == 1);
    service.shutdown();
}

TEST_CASE("script input query api degrades without input callbacks") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));
    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.InputProbeScript", 14, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.update(0.0F, 11, false, &error));

    int actionFound = -1;
    int mouseX = -1;
    int keySpace = -1;
    int padAxis = -1;
    int uiPointer = -1;
    REQUIRE(service.getStateInt(handle, "action_found", actionFound));
    REQUIRE(service.getStateInt(handle, "mouse_x", mouseX));
    REQUIRE(service.getStateInt(handle, "key_space", keySpace));
    REQUIRE(service.getStateInt(handle, "pad_axis_x100", padAxis));
    REQUIRE(service.getStateInt(handle, "ui_pointer", uiPointer));
    CHECK(actionFound == 0);
    CHECK(mouseX == 0);
    CHECK(keySpace == 0);
    CHECK(padAxis == 0);
    CHECK(uiPointer == 0);
    service.shutdown();
}
TEST_CASE("script scene api delegates scene loading") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));
    std::string requestedScene;
    bool loadSucceeded = true;
    service.setSceneLoadCallback(
        [&requestedScene, &loadSucceeded](const std::string_view path, std::string* loadError) {
            requestedScene = std::string(path);
            if (!loadSucceeded && loadError != nullptr) {
                *loadError = "scene load rejected";
            }
            return loadSucceeded;
        });

    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.SceneLoadScript", 8, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.update(0.0F, 1, false, &error));
    int loaded = -1;
    REQUIRE(service.getStateInt(handle, "scene_loaded", loaded));
    CHECK(loaded == 1);
    CHECK(requestedScene == "levels/test.scene");
    CHECK(service.lastError().empty());

    loadSucceeded = false;
    REQUIRE(service.update(0.0F, 2, false, &error));
    REQUIRE(service.getStateInt(handle, "scene_loaded", loaded));
    CHECK(loaded == 0);
    CHECK(service.lastError() == "scene load rejected");
    service.shutdown();
}

TEST_CASE("script scene request api forwards load reload unload and status") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));
    std::vector<hbn::script::ScriptSceneOperation> operations;
    std::vector<std::string> paths;
    service.setSceneRequestCallback(
        [&operations, &paths](const hbn::script::ScriptSceneOperation operation,
                              const std::string_view path, std::string*) {
            operations.push_back(operation);
            paths.emplace_back(path);
            return true;
        });
    service.setSceneStatusCallback([] {
        hbn::script::ScriptSceneStatus status;
        status.loaded = true;
        status.currentPath = "levels/next.hbnscene";
        return status;
    });

    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.SceneControlScript", 15, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.update(0.0F, 12, false, &error));

    int currentPath = -1;
    int loaded = -1;
    int loading = -1;
    int lastErrorEmpty = -1;
    int load = -1;
    int reload = -1;
    int unload = -1;
    REQUIRE(service.getStateInt(handle, "current_path", currentPath));
    REQUIRE(service.getStateInt(handle, "loaded", loaded));
    REQUIRE(service.getStateInt(handle, "loading", loading));
    REQUIRE(service.getStateInt(handle, "last_error_empty", lastErrorEmpty));
    REQUIRE(service.getStateInt(handle, "load", load));
    REQUIRE(service.getStateInt(handle, "reload", reload));
    REQUIRE(service.getStateInt(handle, "unload", unload));
    CHECK(currentPath == 1);
    CHECK(loaded == 1);
    CHECK(loading == 0);
    CHECK(lastErrorEmpty == 1);
    CHECK(load == 1);
    CHECK(reload == 1);
    CHECK(unload == 1);
    REQUIRE(operations.size() == 3);
    CHECK(operations[0] == hbn::script::ScriptSceneOperation::Load);
    CHECK(operations[1] == hbn::script::ScriptSceneOperation::Reload);
    CHECK(operations[2] == hbn::script::ScriptSceneOperation::Unload);
    CHECK(paths[0] == "levels/next.hbnscene");
    CHECK(paths[1] == "levels/next.hbnscene");
    CHECK(paths[2].empty());
    service.shutdown();
}

TEST_CASE("script assets api delegates existence checks") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));
    std::string requestedAddress;
    bool assetExists = true;
    service.setAssetExistsCallback(
        [&requestedAddress, &assetExists](const std::string_view address) {
            requestedAddress = std::string(address);
            return assetExists;
        });

    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.AssetEchoScript", 9, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.update(0.0F, 1, false, &error));
    int exists = -1;
    REQUIRE(service.getStateInt(handle, "asset_exists", exists));
    CHECK(exists == 1);
    CHECK(requestedAddress == "materials/checker");

    assetExists = false;
    REQUIRE(service.update(0.0F, 2, false, &error));
    REQUIRE(service.getStateInt(handle, "asset_exists", exists));
    CHECK(exists == 0);
    service.shutdown();
}

TEST_CASE("script asset variant api delegates selections and status") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));

    std::string selectedGuid;
    std::string selectedVariant;
    std::string selectedGroup;
    std::string selectedGroupVariant;
    std::string activeGuid;
    std::string statusGuid;
    bool setVariantResult = true;
    bool setGroupResult = true;
    bool activeResult = true;
    bool statusResult = true;
    hbn::script::ScriptAssetVariantCallbacks callbacks;
    callbacks.setVariant = [&](const std::string_view guid, const std::string_view variant,
                               std::string*) {
        selectedGuid = std::string(guid);
        selectedVariant = std::string(variant);
        return setVariantResult;
    };
    callbacks.setGroupVariant = [&](const std::string_view group, const std::string_view variant,
                                    std::string*) {
        selectedGroup = std::string(group);
        selectedGroupVariant = std::string(variant);
        return setGroupResult;
    };
    callbacks.activeVariant = [&](const std::string_view guid, std::string& variant) {
        activeGuid = std::string(guid);
        if (!activeResult) {
            return false;
        }
        variant = "low";
        return true;
    };
    callbacks.status = [&](const std::string_view guid,
                           hbn::script::ScriptAssetVariantStatus& status) {
        statusGuid = std::string(guid);
        if (!statusResult) {
            return false;
        }
        status.variant = "low";
        status.state = hbn::script::ScriptAssetVariantState::Ready;
        status.error = "ready";
        return true;
    };
    service.setAssetVariantCallbacks(std::move(callbacks));

    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.AssetVariantProbeScript", 18, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.update(0.0F, 1, false, &error));

    int value = -1;
    REQUIRE(service.getStateInt(handle, "variant_set", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "variant_group", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "variant_active", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "variant_status", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "variant_state", value));
    CHECK(value == static_cast<int>(hbn::script::ScriptAssetVariantState::Ready));
    REQUIRE(service.getStateInt(handle, "variant_status_variant", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "variant_status_error", value));
    CHECK(value == 1);
    CHECK(selectedGuid == "00112233445566778899aabbccddeeff");
    CHECK(selectedVariant == "low");
    CHECK(selectedGroup == "quality");
    CHECK(selectedGroupVariant == "high");
    CHECK(activeGuid == selectedGuid);
    CHECK(statusGuid == selectedGuid);

    setVariantResult = false;
    setGroupResult = false;
    activeResult = false;
    statusResult = false;
    REQUIRE(service.update(0.0F, 2, false, &error));
    REQUIRE(service.getStateInt(handle, "variant_set", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(handle, "variant_group", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(handle, "variant_active", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(handle, "variant_status", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(handle, "variant_state", value));
    CHECK(value == 0);
    service.shutdown();
}

TEST_CASE("script audio api delegates clip playback") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));
    std::string requestedClip;
    bool requestedLoop = false;
    bool playSucceeded = true;
    service.setAudioPlayCallback([&requestedClip, &requestedLoop,
                                  &playSucceeded](const std::string_view clip, const bool loop) {
        requestedClip = std::string(clip);
        requestedLoop = loop;
        return playSucceeded;
    });

    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.AudioEchoScript", 10, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.update(0.0F, 1, false, &error));
    int played = -1;
    REQUIRE(service.getStateInt(handle, "audio_played", played));
    CHECK(played == 1);
    CHECK(requestedClip == "footstep");
    CHECK(requestedLoop);

    playSucceeded = false;
    REQUIRE(service.update(0.0F, 2, false, &error));
    REQUIRE(service.getStateInt(handle, "audio_played", played));
    CHECK(played == 0);
    service.shutdown();
}
TEST_CASE("script ui api delegates text and visibility changes") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));
    std::string requestedElement;
    std::string requestedText;
    std::string visibleElement;
    bool requestedVisible = true;
    bool textSucceeded = true;
    bool visibleSucceeded = true;
    service.setUiSetTextCallback([&requestedElement, &requestedText, &textSucceeded](
                                     const std::string_view element, const std::string_view text) {
        requestedElement = std::string(element);
        requestedText = std::string(text);
        return textSucceeded;
    });
    service.setUiSetVisibleCallback([&visibleElement, &requestedVisible, &visibleSucceeded](
                                        const std::string_view element, const bool visible) {
        visibleElement = std::string(element);
        requestedVisible = visible;
        return visibleSucceeded;
    });

    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.UiEchoScript", 11, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.update(0.0F, 1, false, &error));
    int textResult = -1;
    int visibleResult = -1;
    REQUIRE(service.getStateInt(handle, "ui_text", textResult));
    REQUIRE(service.getStateInt(handle, "ui_visible", visibleResult));
    CHECK(textResult == 1);
    CHECK(visibleResult == 1);
    CHECK(requestedElement == "status");
    CHECK(requestedText == "ready");
    CHECK(visibleElement == "panel");
    CHECK_FALSE(requestedVisible);

    textSucceeded = false;
    visibleSucceeded = false;
    REQUIRE(service.update(0.0F, 2, false, &error));
    REQUIRE(service.getStateInt(handle, "ui_text", textResult));
    REQUIRE(service.getStateInt(handle, "ui_visible", visibleResult));
    CHECK(textResult == 0);
    CHECK(visibleResult == 0);
    service.shutdown();
}
TEST_CASE("script physics api delegates raycast and rigid body operations") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));

    bool raycastFound = true;
    hbn::Vec3 rayOrigin{};
    hbn::Vec3 rayDirection{};
    float rayDistance = 0.0F;
    std::uint32_t rayMask = 0;
    hbn::PersistentId rayIgnore;
    service.setPhysicsRaycastCallback(
        [&raycastFound, &rayOrigin, &rayDirection, &rayDistance, &rayMask,
         &rayIgnore](const hbn::Vec3 origin, const hbn::Vec3 direction, const float maxDistance,
                     const std::uint32_t layerMask, const hbn::PersistentId ignore,
                     hbn::script::ScriptPhysicsRaycastHit& hit) {
            rayOrigin = origin;
            rayDirection = direction;
            rayDistance = maxDistance;
            rayMask = layerMask;
            rayIgnore = ignore;
            if (!raycastFound) {
                return false;
            }
            hit.target = hbn::PersistentId(77);
            hit.point = {1.0F, 2.0F, 3.0F};
            hit.normal = {0.0F, 1.0F, 0.0F};
            hit.distance = 4.5F;
            return true;
        });

    struct ApplyCall {
        hbn::PersistentId target;
        hbn::script::ScriptPhysicsOperation operation;
        hbn::Vec3 value;
        bool hasPoint = false;
        hbn::Vec3 point;
    };
    std::vector<ApplyCall> applyCalls;
    service.setPhysicsApplyCallback(
        [&applyCalls](const hbn::PersistentId target,
                      const hbn::script::ScriptPhysicsOperation operation, const hbn::Vec3 value,
                      const bool hasPoint, const hbn::Vec3 point) {
            applyCalls.push_back({target, operation, value, hasPoint, point});
            return true;
        });

    struct ReadCall {
        hbn::PersistentId target;
        hbn::script::ScriptPhysicsRead operation;
    };
    std::vector<ReadCall> readCalls;
    service.setPhysicsVelocityCallback([&readCalls](const hbn::PersistentId target,
                                                    const hbn::script::ScriptPhysicsRead operation,
                                                    hbn::Vec3& velocity) {
        readCalls.push_back({target, operation});
        velocity = operation == hbn::script::ScriptPhysicsRead::LinearVelocity
                       ? hbn::Vec3{2.5F, 0.0F, 0.0F}
                       : hbn::Vec3{0.0F, 3.5F, 0.0F};
        return true;
    });

    struct JointCall {
        hbn::PersistentId joint;
        hbn::PersistentId first;
        hbn::PersistentId second;
        hbn::script::ScriptJointOperation operation;
        hbn::script::ScriptJointSettings settings;
    };
    std::vector<JointCall> jointCalls;
    service.setJointCallback([&jointCalls](const hbn::PersistentId joint,
                                           const hbn::PersistentId first,
                                           const hbn::PersistentId second,
                                           const hbn::script::ScriptJointOperation operation,
                                           const hbn::script::ScriptJointSettings& settings) {
        jointCalls.push_back({joint, first, second, operation, settings});
        return true;
    });

    struct RagdollCall {
        hbn::script::ScriptRagdollConfig config;
        bool destroy = false;
    };
    std::vector<RagdollCall> ragdollCalls;
    service.setRagdollCallback(
        [&ragdollCalls](const hbn::script::ScriptRagdollConfig& config, const bool destroy) {
            ragdollCalls.push_back({config, destroy});
            return true;
        });

    struct VehicleCall {
        hbn::PersistentId vehicle;
        hbn::PersistentId chassis;
        hbn::script::ScriptVehicleOperation operation;
        hbn::script::ScriptVehicleConfig config;
        float forward = 0.0F;
        float right = 0.0F;
        float brake = 0.0F;
        bool handbrake = false;
    };
    std::vector<VehicleCall> vehicleCalls;
    service.setVehicleCallback(
        [&vehicleCalls](const hbn::PersistentId vehicle, const hbn::PersistentId chassis,
                        const hbn::script::ScriptVehicleOperation operation,
                        const hbn::script::ScriptVehicleConfig& config, const float forward,
                        const float right, const float brake, const bool handbrake) {
            vehicleCalls.push_back(
                {vehicle, chassis, operation, config, forward, right, brake, handbrake});
            return true;
        });

    struct CharacterCall {
        hbn::PersistentId target;
        hbn::script::ScriptCharacterOperation operation;
        hbn::Vec3 value;
        hbn::Quat rotation;
        float deltaSeconds = 0.0F;
        hbn::script::ScriptCharacterSettings settings;
    };
    std::vector<CharacterCall> characterCalls;
    service.setCharacterCallback(
        [&characterCalls](const hbn::PersistentId target,
                          const hbn::script::ScriptCharacterOperation operation,
                          const hbn::Vec3 value, const hbn::Quat rotation, const float deltaSeconds,
                          const hbn::script::ScriptCharacterSettings& settings,
                          hbn::script::ScriptCharacterState& state) {
            characterCalls.push_back({target, operation, value, rotation, deltaSeconds, settings});
            if (operation == hbn::script::ScriptCharacterOperation::Move ||
                operation == hbn::script::ScriptCharacterOperation::State) {
                state.position = operation == hbn::script::ScriptCharacterOperation::Move
                                     ? hbn::Vec3{2.5F, 0.0F, 0.0F}
                                     : hbn::Vec3{3.5F, 0.0F, 0.0F};
                state.rotation = hbn::Quat{0.0F, 0.0F, 0.0F, 1.0F};
                state.velocity = {1.0F, 0.0F, 0.0F};
                state.groundNormal = {0.0F, 1.0F, 0.0F};
                state.groundVelocity = {};
                state.grounded = true;
                state.steepGround = false;
            }
            return true;
        });

    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.PhysicsEchoScript", 12, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.update(0.0F, 1, false, &error));

    int rayResult = -1;
    int target = -1;
    int pointY = 0;
    int normalY = 0;
    int distance = 0;
    int force = 0;
    int forcePoint = 0;
    int impulse = 0;
    int impulsePoint = 0;
    int torque = 0;
    int angularImpulse = 0;
    int setLinear = 0;
    int setAngular = 0;
    int linear = -1;
    int angular = -1;
    int jointCreated = 0;
    int jointHas = 0;
    int jointDestroyed = 0;
    int ragdollCreated = 0;
    int ragdollDestroyed = 0;
    int vehicleCreated = 0;
    int vehicleHas = 0;
    int vehicleInput = 0;
    int vehicleDestroyed = 0;
    REQUIRE(service.getStateInt(handle, "physics_ray", rayResult));
    REQUIRE(service.getStateInt(handle, "physics_target", target));
    REQUIRE(service.getStateInt(handle, "physics_point_y", pointY));
    REQUIRE(service.getStateInt(handle, "physics_normal_y", normalY));
    REQUIRE(service.getStateInt(handle, "physics_distance", distance));
    REQUIRE(service.getStateInt(handle, "physics_force", force));
    REQUIRE(service.getStateInt(handle, "physics_force_point", forcePoint));
    REQUIRE(service.getStateInt(handle, "physics_impulse", impulse));
    REQUIRE(service.getStateInt(handle, "physics_impulse_point", impulsePoint));
    REQUIRE(service.getStateInt(handle, "physics_torque", torque));
    REQUIRE(service.getStateInt(handle, "physics_angular_impulse", angularImpulse));
    REQUIRE(service.getStateInt(handle, "physics_set_linear", setLinear));
    REQUIRE(service.getStateInt(handle, "physics_set_angular", setAngular));
    REQUIRE(service.getStateInt(handle, "physics_linear", linear));
    REQUIRE(service.getStateInt(handle, "physics_angular", angular));
    CHECK(rayResult == 1);
    CHECK(target == 77);
    CHECK(pointY == 200);
    CHECK(normalY == 100);
    CHECK(distance == 450);
    CHECK(force == 1);
    CHECK(forcePoint == 1);
    CHECK(impulse == 1);
    CHECK(impulsePoint == 1);
    CHECK(torque == 1);
    CHECK(angularImpulse == 1);
    CHECK(setLinear == 1);
    CHECK(setAngular == 1);
    CHECK(linear == 250);
    CHECK(angular == 350);
    REQUIRE(service.getStateInt(handle, "joint_created", jointCreated));
    REQUIRE(service.getStateInt(handle, "joint_has", jointHas));
    REQUIRE(service.getStateInt(handle, "joint_destroyed", jointDestroyed));
    CHECK(jointCreated == 1);
    CHECK(jointHas == 1);
    CHECK(jointDestroyed == 1);
    REQUIRE(service.getStateInt(handle, "ragdoll_created", ragdollCreated));
    REQUIRE(service.getStateInt(handle, "ragdoll_destroyed", ragdollDestroyed));
    CHECK(ragdollCreated == 1);
    CHECK(ragdollDestroyed == 1);
    REQUIRE(service.getStateInt(handle, "vehicle_created", vehicleCreated));
    REQUIRE(service.getStateInt(handle, "vehicle_has", vehicleHas));
    REQUIRE(service.getStateInt(handle, "vehicle_input", vehicleInput));
    REQUIRE(service.getStateInt(handle, "vehicle_destroyed", vehicleDestroyed));
    CHECK(vehicleCreated == 1);
    CHECK(vehicleHas == 1);
    CHECK(vehicleInput == 1);
    CHECK(vehicleDestroyed == 1);
    CHECK(rayOrigin.x == doctest::Approx(1.0F));
    CHECK(rayOrigin.y == doctest::Approx(2.0F));
    CHECK(rayOrigin.z == doctest::Approx(3.0F));
    CHECK(rayDirection.y == doctest::Approx(-1.0F).epsilon(0.01));
    CHECK(rayDistance == doctest::Approx(10.0F));
    CHECK(rayMask == 4U);
    CHECK(rayIgnore == hbn::PersistentId(12));

    REQUIRE(applyCalls.size() == 8);
    CHECK(applyCalls[0].target == hbn::PersistentId(12));
    CHECK(applyCalls[0].operation == hbn::script::ScriptPhysicsOperation::AddForce);
    CHECK(applyCalls[0].value.x == doctest::Approx(1.0F));
    CHECK_FALSE(applyCalls[0].hasPoint);
    CHECK(applyCalls[1].operation == hbn::script::ScriptPhysicsOperation::AddForce);
    CHECK(applyCalls[1].hasPoint);
    CHECK(applyCalls[1].value.y == doctest::Approx(5.0F));
    CHECK(applyCalls[1].point.z == doctest::Approx(9.0F));
    CHECK(applyCalls[2].operation == hbn::script::ScriptPhysicsOperation::AddImpulse);
    CHECK(applyCalls[2].value.x == doctest::Approx(10.0F));
    CHECK(applyCalls[3].operation == hbn::script::ScriptPhysicsOperation::AddImpulse);
    CHECK(applyCalls[3].hasPoint);
    CHECK(applyCalls[3].point.y == doctest::Approx(1.0F));
    CHECK(applyCalls[4].operation == hbn::script::ScriptPhysicsOperation::AddTorque);
    CHECK(applyCalls[4].value.y == doctest::Approx(11.0F));
    CHECK(applyCalls[5].operation == hbn::script::ScriptPhysicsOperation::AddAngularImpulse);
    CHECK(applyCalls[5].value.y == doctest::Approx(12.0F));
    CHECK(applyCalls[6].operation == hbn::script::ScriptPhysicsOperation::SetLinearVelocity);
    CHECK(applyCalls[6].value.x == doctest::Approx(13.0F));
    CHECK(applyCalls[7].operation == hbn::script::ScriptPhysicsOperation::SetAngularVelocity);
    CHECK(applyCalls[7].value.y == doctest::Approx(14.0F));

    REQUIRE(readCalls.size() == 2);
    CHECK(readCalls[0].operation == hbn::script::ScriptPhysicsRead::LinearVelocity);
    CHECK(readCalls[1].operation == hbn::script::ScriptPhysicsRead::AngularVelocity);

    REQUIRE(jointCalls.size() == 3);
    CHECK(jointCalls[0].operation == hbn::script::ScriptJointOperation::Create);
    CHECK(jointCalls[0].joint == hbn::PersistentId(90));
    CHECK(jointCalls[0].first == hbn::PersistentId(12));
    CHECK(jointCalls[0].second == hbn::PersistentId(91));
    CHECK(jointCalls[0].settings.type == hbn::script::ScriptJointType::Hinge);
    CHECK(jointCalls[0].settings.anchorA.x == doctest::Approx(1.0F));
    CHECK(jointCalls[0].settings.anchorA.y == doctest::Approx(2.0F));
    CHECK(jointCalls[0].settings.anchorA.z == doctest::Approx(3.0F));
    CHECK(jointCalls[0].settings.anchorB.x == doctest::Approx(4.0F));
    CHECK(jointCalls[0].settings.anchorB.y == doctest::Approx(5.0F));
    CHECK(jointCalls[0].settings.anchorB.z == doctest::Approx(6.0F));
    CHECK(jointCalls[0].settings.axis.y == doctest::Approx(1.0F));
    CHECK(jointCalls[0].settings.minDistance == doctest::Approx(0.5F));
    CHECK(jointCalls[0].settings.maxDistance == doctest::Approx(2.0F));
    CHECK(jointCalls[0].settings.minAngle == doctest::Approx(-0.25F));
    CHECK(jointCalls[0].settings.maxAngle == doctest::Approx(0.75F));
    CHECK(jointCalls[1].operation == hbn::script::ScriptJointOperation::Has);
    CHECK(jointCalls[1].joint == hbn::PersistentId(90));
    CHECK(jointCalls[2].operation == hbn::script::ScriptJointOperation::Destroy);
    CHECK(jointCalls[2].joint == hbn::PersistentId(90));

    REQUIRE(ragdollCalls.size() == 2);
    CHECK_FALSE(ragdollCalls[0].destroy);
    REQUIRE(ragdollCalls[0].config.bones.size() == 2);
    CHECK(ragdollCalls[0].config.bones[0].entity == hbn::PersistentId(80));
    CHECK(ragdollCalls[0].config.bones[0].parent == hbn::PersistentId(81));
    CHECK(ragdollCalls[0].config.bones[0].anchor == (hbn::Vec3{1.0F, 2.0F, 3.0F}));
    CHECK(ragdollCalls[0].config.bones[0].radius == doctest::Approx(0.1F));
    CHECK(ragdollCalls[0].config.bones[0].halfHeight == doctest::Approx(0.3F));
    CHECK(ragdollCalls[0].config.bones[0].mass == doctest::Approx(2.0F));
    CHECK(ragdollCalls[0].config.bones[1].entity == hbn::PersistentId(82));
    CHECK(ragdollCalls[0].config.bones[1].parent == hbn::PersistentId(80));
    CHECK(ragdollCalls[1].destroy);

    REQUIRE(vehicleCalls.size() == 4);
    CHECK(vehicleCalls[0].operation == hbn::script::ScriptVehicleOperation::Create);
    CHECK(vehicleCalls[0].vehicle == hbn::PersistentId(110));
    CHECK(vehicleCalls[0].chassis == hbn::PersistentId(12));
    REQUIRE(vehicleCalls[0].config.wheels.size() == 2);
    CHECK(vehicleCalls[0].config.wheels[0].position == (hbn::Vec3{-0.8F, 0.0F, 1.0F}));
    CHECK(vehicleCalls[0].config.wheels[0].radius == doctest::Approx(0.3F));
    CHECK(vehicleCalls[0].config.wheels[0].width == doctest::Approx(0.2F));
    CHECK(vehicleCalls[0].config.wheels[0].steerable == 1U);
    CHECK(vehicleCalls[0].config.wheels[0].maxSteerAngle == doctest::Approx(28.0F));
    CHECK(vehicleCalls[0].config.wheels[0].brakeTorque == doctest::Approx(1200.0F));
    CHECK(vehicleCalls[0].config.wheels[0].handbrakeTorque == doctest::Approx(3000.0F));
    CHECK(vehicleCalls[0].config.wheels[0].suspensionFrequency == doctest::Approx(2.2F));
    CHECK(vehicleCalls[0].config.wheels[0].suspensionDamping == doctest::Approx(0.7F));
    CHECK(vehicleCalls[0].config.wheels[0].tireFriction == doctest::Approx(1.4F));
    CHECK(vehicleCalls[0].config.wheels[1].suspensionMaxLength == doctest::Approx(0.5F));
    CHECK(vehicleCalls[0].config.engineIdleRPM == doctest::Approx(900.0F));
    CHECK(vehicleCalls[0].config.engineMaxRPM == doctest::Approx(7200.0F));
    REQUIRE(vehicleCalls[0].config.engineTorqueCurve.size() == 3);
    CHECK(vehicleCalls[0].config.engineTorqueCurve[1].rpm == doctest::Approx(4200.0F));
    CHECK(vehicleCalls[0].config.engineTorqueCurve[1].torqueRatio == doctest::Approx(1.0F));
    CHECK(vehicleCalls[0].config.differentialTorqueSplit == doctest::Approx(0.45F));
    CHECK(vehicleCalls[0].config.antiRollBarStiffness == doctest::Approx(1800.0F));
    CHECK(vehicleCalls[0].config.up == (hbn::Vec3{0.0F, 1.0F, 0.0F}));
    CHECK(vehicleCalls[0].config.forward == (hbn::Vec3{0.0F, 0.0F, 1.0F}));
    CHECK(vehicleCalls[1].operation == hbn::script::ScriptVehicleOperation::Has);
    CHECK(vehicleCalls[2].operation == hbn::script::ScriptVehicleOperation::Input);
    CHECK(vehicleCalls[2].forward == doctest::Approx(0.5F));
    CHECK(vehicleCalls[2].right == doctest::Approx(0.25F));
    CHECK(vehicleCalls[2].brake == doctest::Approx(0.1F));
    CHECK(vehicleCalls[2].handbrake);
    CHECK(vehicleCalls[3].operation == hbn::script::ScriptVehicleOperation::Destroy);

    int characterCreated = 0;
    int characterMoved = 0;
    int characterPositionX = 0;
    int characterGrounded = 0;
    int characterStateRead = 0;
    int characterStateX = 0;
    int characterTeleported = 0;
    int characterDestroyed = 0;
    REQUIRE(service.getStateInt(handle, "character_created", characterCreated));
    REQUIRE(service.getStateInt(handle, "character_moved", characterMoved));
    REQUIRE(service.getStateInt(handle, "character_position_x", characterPositionX));
    REQUIRE(service.getStateInt(handle, "character_grounded", characterGrounded));
    REQUIRE(service.getStateInt(handle, "character_state", characterStateRead));
    REQUIRE(service.getStateInt(handle, "character_state_x", characterStateX));
    REQUIRE(service.getStateInt(handle, "character_teleported", characterTeleported));
    REQUIRE(service.getStateInt(handle, "character_destroyed", characterDestroyed));
    CHECK(characterCreated == 1);
    CHECK(characterMoved == 1);
    CHECK(characterPositionX == 250);
    CHECK(characterGrounded == 1);
    CHECK(characterStateRead == 1);
    CHECK(characterStateX == 350);
    CHECK(characterTeleported == 1);
    CHECK(characterDestroyed == 1);

    REQUIRE(characterCalls.size() == 5);
    CHECK(characterCalls[0].operation == hbn::script::ScriptCharacterOperation::Create);
    CHECK(characterCalls[0].target == hbn::PersistentId(12));
    CHECK(characterCalls[0].value.x == doctest::Approx(1.0F));
    CHECK(characterCalls[0].settings.radius == doctest::Approx(0.5F));
    CHECK(characterCalls[0].settings.height == doctest::Approx(2.0F));
    CHECK(characterCalls[0].settings.mass == doctest::Approx(80.0F));
    CHECK(characterCalls[0].settings.maxStrength == doctest::Approx(120.0F));
    CHECK(characterCalls[0].settings.maxSlopeAngle == doctest::Approx(45.0F));
    CHECK(characterCalls[0].settings.mask == 4U);
    CHECK(characterCalls[0].settings.useGravity);
    CHECK(characterCalls[1].operation == hbn::script::ScriptCharacterOperation::Move);
    CHECK(characterCalls[1].value.z == doctest::Approx(5.0F));
    CHECK(characterCalls[1].deltaSeconds == doctest::Approx(0.25F));
    CHECK(characterCalls[2].operation == hbn::script::ScriptCharacterOperation::State);
    CHECK(characterCalls[3].operation == hbn::script::ScriptCharacterOperation::Teleport);
    CHECK(characterCalls[3].value.y == doctest::Approx(7.0F));
    CHECK(characterCalls[4].operation == hbn::script::ScriptCharacterOperation::Destroy);

    raycastFound = false;
    REQUIRE(service.update(0.0F, 2, false, &error));
    REQUIRE(service.getStateInt(handle, "physics_ray", rayResult));
    REQUIRE(service.getStateInt(handle, "physics_target", target));
    CHECK(rayResult == 0);
    CHECK(target == -1);
    service.shutdown();
}
TEST_CASE("script physics2d api delegates raycast and body operations") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));

    bool raycastFound = true;
    hbn::Vec2 rayOrigin{};
    hbn::Vec2 rayDirection{};
    float rayDistance = 0.0F;
    std::uint32_t rayMask = 0;
    hbn::PersistentId rayIgnore;
    service.setPhysics2DRaycastCallback(
        [&raycastFound, &rayOrigin, &rayDirection, &rayDistance, &rayMask,
         &rayIgnore](const hbn::Vec2 origin, const hbn::Vec2 direction, const float maxDistance,
                     const std::uint32_t layerMask, const hbn::PersistentId ignore,
                     hbn::script::ScriptPhysics2DRaycastHit& hit) {
            rayOrigin = origin;
            rayDirection = direction;
            rayDistance = maxDistance;
            rayMask = layerMask;
            if (!rayIgnore.valid()) {
                rayIgnore = ignore;
            }
            if (!raycastFound || ignore == hbn::PersistentId(89)) {
                return false;
            }
            hit.target = hbn::PersistentId(ignore == hbn::PersistentId(88) ? 89 : 88);
            hit.point = {2.5F, -1.25F};
            hit.normal = {0.0F, 1.0F};
            hit.distance = 3.5F;
            return true;
        });

    hbn::Vec2 overlapCenter{};
    float overlapRadius = 0.0F;
    std::uint32_t overlapMask = 0;
    hbn::PersistentId overlapIgnore;
    int overlapCalls = 0;
    service.setPhysics2DOverlapCallback(
        [&overlapCenter, &overlapRadius, &overlapMask, &overlapIgnore,
         &overlapCalls](const hbn::Vec2 center, const float radius, const std::uint32_t layerMask,
                        const hbn::PersistentId ignore, std::vector<hbn::PersistentId>& targets,
                        const std::size_t maxResults) {
            ++overlapCalls;
            overlapCenter = center;
            overlapRadius = radius;
            overlapMask = layerMask;
            overlapIgnore = ignore;
            targets = {hbn::PersistentId(88), hbn::PersistentId(89)};
            if (targets.size() > maxResults) {
                targets.resize(maxResults);
            }
            return true;
        });

    struct ApplyCall {
        hbn::PersistentId target;
        hbn::script::ScriptPhysics2DOperation operation;
        hbn::Vec2 value;
    };
    bool continuousCollision = true;
    hbn::Vec2 gravity{0.0F, -9.81F};
    std::vector<ApplyCall> applyCalls;
    service.setPhysics2DApplyCallback(
        [&applyCalls, &continuousCollision,
         &gravity](const hbn::PersistentId target,
                   const hbn::script::ScriptPhysics2DOperation operation, const hbn::Vec2 value) {
            applyCalls.push_back({target, operation, value});
            if (operation == hbn::script::ScriptPhysics2DOperation::SetContinuousCollision) {
                continuousCollision = value.x != 0.0F;
                return true;
            }
            if (operation == hbn::script::ScriptPhysics2DOperation::GetContinuousCollision) {
                return continuousCollision;
            }
            if (operation == hbn::script::ScriptPhysics2DOperation::SetGravity) {
                gravity = value;
                return true;
            }
            return true;
        });

    struct ApplyV2Call {
        hbn::PersistentId target;
        hbn::script::ScriptPhysics2DOperation operation;
        hbn::Vec2 value;
        bool hasPoint = false;
        hbn::Vec2 point;
    };
    std::vector<ApplyV2Call> applyV2Calls;
    service.setPhysics2DApplyV2Callback(
        [&applyV2Calls](const hbn::PersistentId target,
                        const hbn::script::ScriptPhysics2DOperation operation,
                        const hbn::Vec2 value, const bool hasPoint, const hbn::Vec2 point) {
            applyV2Calls.push_back({target, operation, value, hasPoint, point});
            return true;
        });

    int readCalls = 0;
    service.setPhysics2DVelocityCallback(
        [&readCalls](const hbn::PersistentId target, hbn::Vec2& velocity) {
            ++readCalls;
            if (target != hbn::PersistentId(21)) {
                return false;
            }
            velocity = {7.5F, -2.5F};
            return true;
        });

    int angularReadCalls = 0;
    service.setPhysics2DAngularVelocityCallback(
        [&angularReadCalls](const hbn::PersistentId target, float& velocity) {
            ++angularReadCalls;
            if (target != hbn::PersistentId(21)) {
                return false;
            }
            velocity = 4.5F;
            return true;
        });

    bool layerCollisionOff = false;
    int layerSetCalls = 0;
    int layerQueryCalls = 0;
    service.setPhysics2DLayerCollisionCallback(
        [&layerCollisionOff, &layerSetCalls](const std::uint32_t layerA, const std::uint32_t layerB,
                                             const bool enabled) {
            ++layerSetCalls;
            if (layerA == 0U && layerB == 1U) {
                layerCollisionOff = !enabled;
            }
            return true;
        });
    service.setPhysics2DLayerCollisionQueryCallback(
        [&layerCollisionOff, &layerQueryCalls](const std::uint32_t layerA,
                                               const std::uint32_t layerB) {
            ++layerQueryCalls;
            if (layerA == 0U && layerB == 1U) {
                return !layerCollisionOff;
            }
            return true;
        });

    struct VehicleCall {
        hbn::PersistentId vehicle;
        hbn::PersistentId chassis;
        std::vector<hbn::script::ScriptPhysics2DVehicleWheel> wheels;
        float motorSpeed = 0.0F;
        float maxMotorTorque = 0.0F;
        hbn::script::ScriptPhysics2DVehicleOperation operation;
    };
    std::vector<VehicleCall> vehicleCalls;
    service.setPhysics2DVehicleCallback([&vehicleCalls](
                                            const hbn::PersistentId vehicle,
                                            const hbn::PersistentId chassis,
                                            const std::vector<
                                                hbn::script::ScriptPhysics2DVehicleWheel>& wheels,
                                            const float motorSpeed, const float maxMotorTorque,
                                            const hbn::script::ScriptPhysics2DVehicleOperation
                                                operation) {
        vehicleCalls.push_back({vehicle, chassis, wheels, motorSpeed, maxMotorTorque, operation});
        return true;
    });

    struct JointCall {
        hbn::PersistentId joint;
        hbn::PersistentId first;
        hbn::PersistentId second;
        hbn::script::ScriptPhysics2DJointOperation operation;
        hbn::script::ScriptPhysics2DJointSettings settings;
    };
    std::vector<JointCall> jointCalls;
    service.setPhysics2DJointCallback(
        [&jointCalls](const hbn::PersistentId joint, const hbn::PersistentId first,
                      const hbn::PersistentId second,
                      const hbn::script::ScriptPhysics2DJointOperation operation,
                      const hbn::script::ScriptPhysics2DJointSettings& settings) {
            jointCalls.push_back({joint, first, second, operation, settings});
            return true;
        });

    int contactCountCalls = 0;
    service.setPhysics2DContactCountCallback([&contactCountCalls]() {
        ++contactCountCalls;
        return std::size_t{1};
    });
    int contactCalls = 0;
    service.setPhysics2DContactCallback(
        [&contactCalls](const std::size_t index, hbn::script::ScriptPhysics2DContact& contact) {
            ++contactCalls;
            if (index != 0) {
                return false;
            }
            contact.first = hbn::PersistentId(55);
            contact.second = hbn::PersistentId(56);
            contact.point = {0.5F, -0.25F};
            contact.normal = {0.0F, 1.0F};
            contact.penetration = 0.125F;
            contact.normalImpulse = 0.75F;
            contact.sensor = true;
            return true;
        });
    int contactEventCountCalls = 0;
    service.setPhysics2DContactEventCountCallback([&contactEventCountCalls]() {
        ++contactEventCountCalls;
        return std::size_t{6};
    });
    int contactEventCalls = 0;
    service.setPhysics2DContactEventCallback(
        [&contactEventCalls](const std::size_t index,
                             hbn::script::ScriptPhysics2DContactEvent& event) {
            ++contactEventCalls;
            if (index >= 6) {
                return false;
            }
            event.contact.first = hbn::PersistentId(21);
            event.contact.second = hbn::PersistentId(56);
            event.contact.point = {0.25F, -0.5F};
            event.contact.normal = {0.0F, 1.0F};
            event.contact.penetration = 0.25F;
            event.contact.normalImpulse = 1.25F;
            event.contact.sensor = index < 3;
            event.phase = static_cast<hbn::script::ScriptPhysics2DContactPhase>(index % 3);
            return true;
        });

    struct CharacterCall {
        hbn::PersistentId target;
        hbn::script::ScriptPhysics2DCharacterOperation operation;
        hbn::Vec2 value;
        float deltaSeconds = 0.0F;
        hbn::script::ScriptPhysics2DCharacterSettings settings;
    };
    std::vector<CharacterCall> characterCalls;
    service.setPhysics2DCharacterCallback(
        [&characterCalls](const hbn::PersistentId target,
                          const hbn::script::ScriptPhysics2DCharacterOperation operation,
                          const hbn::Vec2 value, const float deltaSeconds,
                          const hbn::script::ScriptPhysics2DCharacterSettings& settings,
                          hbn::script::ScriptPhysics2DCharacterState& state) {
            characterCalls.push_back({target, operation, value, deltaSeconds, settings});
            if (operation == hbn::script::ScriptPhysics2DCharacterOperation::Teleport) {
                state.position = value;
                return true;
            }
            state.position = {1.5F, -2.0F};
            state.velocity = {3.0F, 4.0F};
            state.groundNormal = {0.0F, 1.0F};
            state.groundVelocity = {0.5F, 0.25F};
            state.grounded = true;
            state.steepGround = true;
            return true;
        });

    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.Physics2DProbeScript", 21, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.update(0.0F, 1, false, &error));

    int rayResult = -1;
    int target = -1;
    int pointX = 0;
    int pointY = 0;
    int normalY = 0;
    int distance = 0;
    int rayAll = 0;
    int rayAllFirst = -1;
    int rayAllSecond = -1;
    int overlap = 0;
    int overlapFirst = -1;
    int overlapSecond = -1;
    int force = 0;
    int impulse = 0;
    int forceAt = 0;
    int impulseAt = 0;
    int setLinear = 0;
    int linearX = -1;
    int linearY = -1;
    int torque = 0;
    int angularImpulse = 0;
    int setAngular = 0;
    int angular = -1;
    int continuousSetOff = 0;
    int continuousOff = 1;
    int continuousSetOn = 0;
    int continuousOn = 0;
    int gravitySet = 0;
    int gravityRestore = 0;
    int layerSet = 0;
    int layerOff = 1;
    int layerInvalid = 1;
    int layerSetOn = 0;
    int layerOn = 0;
    int vehicleCreated = 0;
    int vehicleHas = 0;
    int vehicleMotor = 0;
    int vehicleDestroyed = 0;
    int jointCreated = 0;
    int jointHas = 0;
    int jointMotor = 0;
    int jointLimits = 0;
    int jointDestroyed = 0;
    int jointWheelCreated = 0;
    int jointWheelDestroyed = 0;
    int contactCount = -1;
    int contactFound = 0;
    int contactFirst = -1;
    int contactSecond = -1;
    int contactPointX = 0;
    int contactNormalY = 0;
    int contactPenetration = 0;
    int contactImpulse = 0;
    int contactSensor = 0;
    REQUIRE(service.getStateInt(handle, "physics2d_ray", rayResult));
    REQUIRE(service.getStateInt(handle, "physics2d_target", target));
    REQUIRE(service.getStateInt(handle, "physics2d_point_x", pointX));
    REQUIRE(service.getStateInt(handle, "physics2d_point_y", pointY));
    REQUIRE(service.getStateInt(handle, "physics2d_normal_y", normalY));
    REQUIRE(service.getStateInt(handle, "physics2d_distance", distance));
    REQUIRE(service.getStateInt(handle, "physics2d_ray_all", rayAll));
    REQUIRE(service.getStateInt(handle, "physics2d_ray_all_first", rayAllFirst));
    REQUIRE(service.getStateInt(handle, "physics2d_ray_all_second", rayAllSecond));
    REQUIRE(service.getStateInt(handle, "physics2d_overlap", overlap));
    REQUIRE(service.getStateInt(handle, "physics2d_overlap_first", overlapFirst));
    REQUIRE(service.getStateInt(handle, "physics2d_overlap_second", overlapSecond));
    REQUIRE(service.getStateInt(handle, "physics2d_force", force));
    REQUIRE(service.getStateInt(handle, "physics2d_impulse", impulse));
    REQUIRE(service.getStateInt(handle, "physics2d_force_at", forceAt));
    REQUIRE(service.getStateInt(handle, "physics2d_impulse_at", impulseAt));
    REQUIRE(service.getStateInt(handle, "physics2d_set_linear", setLinear));
    REQUIRE(service.getStateInt(handle, "physics2d_linear_x", linearX));
    REQUIRE(service.getStateInt(handle, "physics2d_linear_y", linearY));
    REQUIRE(service.getStateInt(handle, "physics2d_torque", torque));
    REQUIRE(service.getStateInt(handle, "physics2d_angular_impulse", angularImpulse));
    REQUIRE(service.getStateInt(handle, "physics2d_set_angular", setAngular));
    REQUIRE(service.getStateInt(handle, "physics2d_angular", angular));
    REQUIRE(service.getStateInt(handle, "physics2d_continuous_set_off", continuousSetOff));
    REQUIRE(service.getStateInt(handle, "physics2d_continuous_off", continuousOff));
    REQUIRE(service.getStateInt(handle, "physics2d_continuous_set_on", continuousSetOn));
    REQUIRE(service.getStateInt(handle, "physics2d_continuous_on", continuousOn));
    REQUIRE(service.getStateInt(handle, "physics2d_gravity_set", gravitySet));
    REQUIRE(service.getStateInt(handle, "physics2d_gravity_restore", gravityRestore));
    REQUIRE(service.getStateInt(handle, "physics2d_layer_set", layerSet));
    REQUIRE(service.getStateInt(handle, "physics2d_layer_off", layerOff));
    REQUIRE(service.getStateInt(handle, "physics2d_layer_invalid", layerInvalid));
    REQUIRE(service.getStateInt(handle, "physics2d_layer_set_on", layerSetOn));
    REQUIRE(service.getStateInt(handle, "physics2d_layer_on", layerOn));
    REQUIRE(service.getStateInt(handle, "physics2d_vehicle_created", vehicleCreated));
    REQUIRE(service.getStateInt(handle, "physics2d_vehicle_has", vehicleHas));
    REQUIRE(service.getStateInt(handle, "physics2d_vehicle_motor", vehicleMotor));
    REQUIRE(service.getStateInt(handle, "physics2d_vehicle_destroyed", vehicleDestroyed));
    REQUIRE(service.getStateInt(handle, "physics2d_joint_created", jointCreated));
    REQUIRE(service.getStateInt(handle, "physics2d_joint_has", jointHas));
    REQUIRE(service.getStateInt(handle, "physics2d_joint_motor", jointMotor));
    REQUIRE(service.getStateInt(handle, "physics2d_joint_limits", jointLimits));
    REQUIRE(service.getStateInt(handle, "physics2d_joint_destroyed", jointDestroyed));
    REQUIRE(service.getStateInt(handle, "physics2d_joint_wheel_created", jointWheelCreated));
    REQUIRE(service.getStateInt(handle, "physics2d_joint_wheel_destroyed", jointWheelDestroyed));
    REQUIRE(service.getStateInt(handle, "physics2d_contact_count", contactCount));
    REQUIRE(service.getStateInt(handle, "physics2d_contact", contactFound));
    REQUIRE(service.getStateInt(handle, "physics2d_contact_first", contactFirst));
    REQUIRE(service.getStateInt(handle, "physics2d_contact_second", contactSecond));
    REQUIRE(service.getStateInt(handle, "physics2d_contact_point_x", contactPointX));
    REQUIRE(service.getStateInt(handle, "physics2d_contact_normal_y", contactNormalY));
    REQUIRE(service.getStateInt(handle, "physics2d_contact_penetration", contactPenetration));
    REQUIRE(service.getStateInt(handle, "physics2d_contact_impulse", contactImpulse));
    REQUIRE(service.getStateInt(handle, "physics2d_contact_sensor", contactSensor));
    CHECK(rayResult == 1);
    CHECK(target == 88);
    CHECK(pointX == 250);
    CHECK(pointY == -125);
    CHECK(normalY == 100);
    CHECK(distance == 350);
    CHECK(rayAll == 2);
    CHECK(rayAllFirst == 88);
    CHECK(rayAllSecond == 89);
    CHECK(overlap == 2);
    CHECK(overlapFirst == 88);
    CHECK(overlapSecond == 89);
    CHECK(force == 1);
    CHECK(impulse == 1);
    CHECK(forceAt == 1);
    CHECK(impulseAt == 1);
    CHECK(setLinear == 1);
    CHECK(linearX == 750);
    CHECK(linearY == -250);
    CHECK(torque == 1);
    CHECK(angularImpulse == 1);
    CHECK(setAngular == 1);
    CHECK(angular == 450);
    CHECK(continuousSetOff == 1);
    CHECK(continuousOff == 0);
    CHECK(continuousSetOn == 1);
    CHECK(continuousOn == 1);
    CHECK(gravitySet == 1);
    CHECK(gravityRestore == 1);
    CHECK(layerSet == 1);
    CHECK(layerOff == 0);
    CHECK(layerInvalid == 0);
    CHECK(layerSetOn == 1);
    CHECK(layerOn == 1);
    CHECK(layerSetCalls == 2);
    CHECK(layerQueryCalls == 2);
    CHECK(vehicleCreated == 1);
    CHECK(vehicleHas == 1);
    CHECK(vehicleMotor == 1);
    CHECK(vehicleDestroyed == 1);
    REQUIRE(vehicleCalls.size() == 4);
    CHECK(vehicleCalls[0].vehicle == hbn::PersistentId(93));
    CHECK(vehicleCalls[0].chassis == hbn::PersistentId(21));
    CHECK(vehicleCalls[0].operation == hbn::script::ScriptPhysics2DVehicleOperation::Create);
    REQUIRE(vehicleCalls[0].wheels.size() == 1);
    CHECK(vehicleCalls[0].wheels[0].wheel == hbn::PersistentId(94));
    CHECK(vehicleCalls[0].wheels[0].anchorA.x == doctest::Approx(1.0F));
    CHECK(vehicleCalls[0].wheels[0].anchorA.y == doctest::Approx(0.5F));
    CHECK(vehicleCalls[0].wheels[0].maxMotorTorque == doctest::Approx(100.0F));
    CHECK(vehicleCalls[0].motorSpeed == doctest::Approx(2.0F));
    CHECK(vehicleCalls[1].operation == hbn::script::ScriptPhysics2DVehicleOperation::Has);
    CHECK(vehicleCalls[2].operation == hbn::script::ScriptPhysics2DVehicleOperation::SetMotor);
    CHECK(vehicleCalls[2].motorSpeed == doctest::Approx(3.0F));
    CHECK(vehicleCalls[2].maxMotorTorque == doctest::Approx(150.0F));
    CHECK(vehicleCalls[3].operation == hbn::script::ScriptPhysics2DVehicleOperation::Destroy);
    CHECK(jointCreated == 1);
    CHECK(jointHas == 1);
    CHECK(jointMotor == 1);
    CHECK(jointLimits == 1);
    CHECK(jointDestroyed == 1);
    CHECK(jointWheelCreated == 1);
    CHECK(jointWheelDestroyed == 1);
    CHECK(contactCount == 1);
    CHECK(contactFound == 1);
    CHECK(contactFirst == 55);
    CHECK(contactSecond == 56);
    CHECK(contactPointX == 50);
    CHECK(contactNormalY == 100);
    CHECK(contactPenetration == 125);
    CHECK(contactImpulse == 750);
    CHECK(contactSensor == 1);
    int eventCount = -1;
    int eventFound = 0;
    int eventPhase = -1;
    int eventFirst = -1;
    int eventImpulse = -1;
    int triggerEnter = 0;
    int triggerStay = 0;
    int triggerExit = 0;
    int collisionEnter = 0;
    int collisionStay = 0;
    int collisionExit = 0;
    REQUIRE(service.getStateInt(handle, "physics2d_event_count", eventCount));
    REQUIRE(service.getStateInt(handle, "physics2d_event", eventFound));
    REQUIRE(service.getStateInt(handle, "physics2d_event_phase", eventPhase));
    REQUIRE(service.getStateInt(handle, "physics2d_event_first", eventFirst));
    REQUIRE(service.getStateInt(handle, "physics2d_event_impulse", eventImpulse));
    REQUIRE(service.getStateInt(handle, "physics2d_trigger_enter", triggerEnter));
    REQUIRE(service.getStateInt(handle, "physics2d_trigger_stay", triggerStay));
    REQUIRE(service.getStateInt(handle, "physics2d_trigger_exit", triggerExit));
    REQUIRE(service.getStateInt(handle, "physics2d_collision_enter", collisionEnter));
    REQUIRE(service.getStateInt(handle, "physics2d_collision_stay", collisionStay));
    REQUIRE(service.getStateInt(handle, "physics2d_collision_exit", collisionExit));
    CHECK(eventCount == 6);
    CHECK(eventFound == 1);
    CHECK(eventPhase == 0);
    CHECK(eventFirst == 21);
    CHECK(eventImpulse == 1250);
    CHECK(triggerEnter == 1);
    CHECK(triggerStay == 1);
    CHECK(triggerExit == 1);
    int characterFound = 0;
    int characterX = 0;
    int characterY = 0;
    int characterVelocityY = 0;
    int characterGroundVelocityX = 0;
    int characterGrounded = 0;
    int characterSteep = 0;
    int characterTeleport = 0;
    REQUIRE(service.getStateInt(handle, "physics2d_character", characterFound));
    REQUIRE(service.getStateInt(handle, "physics2d_character_x", characterX));
    REQUIRE(service.getStateInt(handle, "physics2d_character_y", characterY));
    REQUIRE(service.getStateInt(handle, "physics2d_character_velocity_y", characterVelocityY));
    REQUIRE(service.getStateInt(handle, "physics2d_character_ground_velocity_x",
                                characterGroundVelocityX));
    REQUIRE(service.getStateInt(handle, "physics2d_character_grounded", characterGrounded));
    REQUIRE(service.getStateInt(handle, "physics2d_character_steep", characterSteep));
    REQUIRE(service.getStateInt(handle, "physics2d_character_teleport", characterTeleport));
    CHECK(characterFound == 1);
    CHECK(characterX == 150);
    CHECK(characterY == -200);
    CHECK(characterVelocityY == 400);
    CHECK(characterGroundVelocityX == 50);
    CHECK(characterGrounded == 1);
    CHECK(characterSteep == 1);
    CHECK(characterTeleport == 1);
    REQUIRE(characterCalls.size() == 2);
    CHECK(characterCalls[0].target == hbn::PersistentId(21));
    CHECK(characterCalls[0].operation == hbn::script::ScriptPhysics2DCharacterOperation::Move);
    CHECK(characterCalls[0].value.x == doctest::Approx(1.0F));
    CHECK(characterCalls[0].value.y == doctest::Approx(2.0F));
    CHECK(characterCalls[0].deltaSeconds == doctest::Approx(0.5F));
    CHECK(characterCalls[0].settings.radius == doctest::Approx(0.5F));
    CHECK(characterCalls[0].settings.height == doctest::Approx(1.2F));
    CHECK(characterCalls[0].settings.maxSlopeAngle == doctest::Approx(45.0F));
    CHECK(characterCalls[0].settings.mask == 1U);
    CHECK_FALSE(characterCalls[0].settings.useGravity);
    CHECK(characterCalls[1].operation == hbn::script::ScriptPhysics2DCharacterOperation::Teleport);
    CHECK(characterCalls[1].value.x == doctest::Approx(-1.0F));
    CHECK(characterCalls[1].value.y == doctest::Approx(2.0F));
    CHECK(collisionEnter == 1);
    CHECK(collisionStay == 1);
    CHECK(collisionExit == 1);
    CHECK(contactEventCountCalls >= 2);
    CHECK(contactEventCalls >= 7);
    CHECK(rayOrigin.x == doctest::Approx(1.0F));
    CHECK(rayOrigin.y == doctest::Approx(2.0F));
    CHECK(rayDirection.y == doctest::Approx(-1.0F).epsilon(0.01));
    CHECK(rayDistance == doctest::Approx(10.0F));
    CHECK(rayMask == 4U);
    CHECK(rayIgnore == hbn::PersistentId(21));

    REQUIRE(applyCalls.size() == 12);
    CHECK(applyCalls[0].target == hbn::PersistentId(21));
    CHECK(applyCalls[0].operation == hbn::script::ScriptPhysics2DOperation::AddForce);
    CHECK(applyCalls[0].value.x == doctest::Approx(1.0F));
    CHECK(applyCalls[0].value.y == doctest::Approx(2.0F));
    CHECK(applyCalls[1].operation == hbn::script::ScriptPhysics2DOperation::AddImpulse);
    CHECK(applyCalls[1].value.x == doctest::Approx(3.0F));
    CHECK(applyCalls[1].value.y == doctest::Approx(4.0F));
    CHECK(applyCalls[2].operation == hbn::script::ScriptPhysics2DOperation::SetLinearVelocity);
    CHECK(applyCalls[2].value.x == doctest::Approx(5.0F));
    CHECK(applyCalls[2].value.y == doctest::Approx(6.0F));
    CHECK(applyCalls[3].operation == hbn::script::ScriptPhysics2DOperation::AddTorque);
    CHECK(applyCalls[3].value.x == doctest::Approx(7.5F));
    CHECK(applyCalls[4].operation == hbn::script::ScriptPhysics2DOperation::AddAngularImpulse);
    CHECK(applyCalls[4].value.x == doctest::Approx(8.5F));
    CHECK(applyCalls[5].operation == hbn::script::ScriptPhysics2DOperation::SetAngularVelocity);
    CHECK(applyCalls[5].value.x == doctest::Approx(9.5F));
    CHECK(applyCalls[6].operation == hbn::script::ScriptPhysics2DOperation::SetContinuousCollision);
    CHECK(applyCalls[6].value.x == doctest::Approx(0.0F));
    CHECK(applyCalls[7].operation == hbn::script::ScriptPhysics2DOperation::GetContinuousCollision);
    CHECK(applyCalls[8].operation == hbn::script::ScriptPhysics2DOperation::SetContinuousCollision);
    CHECK(applyCalls[8].value.x == doctest::Approx(1.0F));
    CHECK(applyCalls[9].operation == hbn::script::ScriptPhysics2DOperation::GetContinuousCollision);
    CHECK(applyCalls[10].operation == hbn::script::ScriptPhysics2DOperation::SetGravity);
    CHECK(applyCalls[10].value.x == doctest::Approx(0.0F));
    CHECK(applyCalls[10].value.y == doctest::Approx(-5.0F));
    CHECK(applyCalls[11].operation == hbn::script::ScriptPhysics2DOperation::SetGravity);
    CHECK(applyCalls[11].value.y == doctest::Approx(-9.81F));
    CHECK(readCalls == 1);
    CHECK(angularReadCalls == 1);

    REQUIRE(applyV2Calls.size() == 2);
    CHECK(applyV2Calls[0].operation == hbn::script::ScriptPhysics2DOperation::AddForce);
    CHECK(applyV2Calls[0].hasPoint);
    CHECK(applyV2Calls[0].value.x == doctest::Approx(10.0F));
    CHECK(applyV2Calls[0].value.y == doctest::Approx(20.0F));
    CHECK(applyV2Calls[0].point.x == doctest::Approx(0.5F));
    CHECK(applyV2Calls[0].point.y == doctest::Approx(1.5F));
    CHECK(applyV2Calls[1].operation == hbn::script::ScriptPhysics2DOperation::AddImpulse);
    CHECK(applyV2Calls[1].hasPoint);
    CHECK(applyV2Calls[1].value.x == doctest::Approx(30.0F));
    CHECK(applyV2Calls[1].value.y == doctest::Approx(40.0F));
    CHECK(applyV2Calls[1].point.x == doctest::Approx(2.5F));
    CHECK(applyV2Calls[1].point.y == doctest::Approx(3.5F));

    REQUIRE(jointCalls.size() == 7);
    CHECK(jointCalls[0].joint == hbn::PersistentId(90));
    CHECK(jointCalls[0].first == hbn::PersistentId(21));
    CHECK(jointCalls[0].second == hbn::PersistentId(91));
    CHECK(jointCalls[0].operation == hbn::script::ScriptPhysics2DJointOperation::Create);
    CHECK(jointCalls[0].settings.type == hbn::script::ScriptPhysics2DJointType::Revolute);
    CHECK(jointCalls[0].settings.anchorA.x == doctest::Approx(1.0F));
    CHECK(jointCalls[0].settings.anchorA.y == doctest::Approx(2.0F));
    CHECK(jointCalls[0].settings.anchorB.x == doctest::Approx(3.0F));
    CHECK(jointCalls[0].settings.anchorB.y == doctest::Approx(4.0F));
    CHECK(jointCalls[0].settings.axis.y == doctest::Approx(1.0F));
    CHECK(jointCalls[0].settings.length == doctest::Approx(2.5F));
    CHECK(jointCalls[0].settings.enableLimit);
    CHECK(jointCalls[0].settings.minLimit == doctest::Approx(-0.5F));
    CHECK(jointCalls[0].settings.maxLimit == doctest::Approx(0.75F));
    CHECK(jointCalls[0].settings.enableMotor);
    CHECK(jointCalls[0].settings.motorSpeed == doctest::Approx(3.5F));
    CHECK(jointCalls[0].settings.maxMotorForce == doctest::Approx(150.0F));
    CHECK(jointCalls[0].settings.frequency == doctest::Approx(2.0F));
    CHECK(jointCalls[0].settings.damping == doctest::Approx(0.25F));
    CHECK(jointCalls[0].settings.collideConnected);
    CHECK(jointCalls[1].operation == hbn::script::ScriptPhysics2DJointOperation::Has);
    CHECK(jointCalls[2].operation == hbn::script::ScriptPhysics2DJointOperation::SetMotor);
    CHECK(jointCalls[2].joint == hbn::PersistentId(90));
    CHECK(jointCalls[2].settings.enableMotor);
    CHECK(jointCalls[2].settings.motorSpeed == doctest::Approx(4.5F));
    CHECK(jointCalls[2].settings.maxMotorForce == doctest::Approx(250.0F));
    CHECK(jointCalls[3].operation == hbn::script::ScriptPhysics2DJointOperation::SetLimits);
    CHECK(jointCalls[3].joint == hbn::PersistentId(90));
    CHECK(jointCalls[3].settings.enableLimit);
    CHECK(jointCalls[3].settings.minLimit == doctest::Approx(-1.25F));
    CHECK(jointCalls[3].settings.maxLimit == doctest::Approx(2.5F));
    CHECK(jointCalls[4].operation == hbn::script::ScriptPhysics2DJointOperation::Destroy);
    CHECK(jointCalls[5].joint == hbn::PersistentId(92));
    CHECK(jointCalls[5].operation == hbn::script::ScriptPhysics2DJointOperation::Create);
    CHECK(jointCalls[5].settings.type == hbn::script::ScriptPhysics2DJointType::Wheel);
    CHECK(jointCalls[5].settings.axis.y == doctest::Approx(1.0F));
    CHECK(jointCalls[5].settings.enableMotor);
    CHECK(jointCalls[5].settings.motorSpeed == doctest::Approx(2.0F));
    CHECK(jointCalls[5].settings.maxMotorForce == doctest::Approx(100.0F));
    CHECK(jointCalls[5].settings.frequency == doctest::Approx(1.5F));
    CHECK(jointCalls[5].settings.damping == doctest::Approx(0.5F));
    CHECK(jointCalls[6].joint == hbn::PersistentId(92));
    CHECK(jointCalls[6].operation == hbn::script::ScriptPhysics2DJointOperation::Destroy);
    CHECK(contactCountCalls == 1);
    CHECK(contactCalls == 1);
    CHECK(overlapCalls == 1);
    CHECK(overlapCenter.x == doctest::Approx(1.0F));
    CHECK(overlapCenter.y == doctest::Approx(2.0F));
    CHECK(overlapRadius == doctest::Approx(2.5F));
    CHECK(overlapMask == 4U);
    CHECK(overlapIgnore == hbn::PersistentId(21));

    raycastFound = false;
    REQUIRE(service.update(0.0F, 2, false, &error));
    REQUIRE(service.getStateInt(handle, "physics2d_ray", rayResult));
    REQUIRE(service.getStateInt(handle, "physics2d_target", target));
    CHECK(rayResult == 0);
    CHECK(target == -1);
    service.shutdown();
}

TEST_CASE("script managed service APIs route through host callbacks") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));

    int assetState = 0;
    service.setAssetOpCallback([&assetState](const hbn::script::ScriptAssetOperation operation,
                                             const std::string_view, hbn::asset::AssetGuid& guid,
                                             int& state) {
        guid = {};
        guid.bytes[15] = 1;
        if (operation == hbn::script::ScriptAssetOperation::Preload) {
            assetState = 2;
        } else if (assetState == 0) {
            assetState = 1;
        }
        state = assetState;
        return true;
    });
    service.setAudioPlayExCallback([](const hbn::script::ScriptAudioPlayExRequest& request) {
        return request.clip == "assets/demo.wav" ? std::uint32_t{42} : std::uint32_t{0};
    });
    service.setAudioVoiceOpCallback(
        [](std::uint32_t voice, std::uint32_t, float, float, float) { return voice == 42; });
    service.setAudioBusGainCallback(
        [](std::uint32_t bus, float gain) { return bus == 2 && gain == 0.5F; });
    service.setL10nCallback([](const hbn::script::ScriptL10nOperation operation,
                               const std::string_view input, std::string& output) {
        if (operation == hbn::script::ScriptL10nOperation::Locale) {
            output = "zh-Hans";
        } else if (operation == hbn::script::ScriptL10nOperation::SetLocale) {
            output = input;
        } else {
            output = "HELLO";
        }
        return true;
    });
    bool saved = false;
    service.setSceneSaveCallback([&saved](const std::string_view) {
        saved = true;
        return true;
    });

    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.ServiceProbeScript", 9, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.update(0.0F, 1, false, &error));
    int value = -1;
    REQUIRE(service.getStateInt(handle, "asset_guid", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "asset_preload", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "asset_state", value));
    CHECK(value == 2);
    REQUIRE(service.getStateInt(handle, "audio_voice", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "set_locale", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "scene_save", value));
    CHECK(value == 1);
    CHECK(saved);
    service.shutdown();
}

TEST_CASE("script host isolates managed exceptions and disables repeated failures") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));
    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.ThrowingScript", 7, &error);
    REQUIRE(handle > 0);

    for (int frame = 0; frame < 6; ++frame) {
        REQUIRE(service.update(1.0F / 60.0F, static_cast<std::uint64_t>(frame), false, &error));
    }

    const hbn::script::ScriptServiceStats stats = service.stats();
    CHECK(stats.exceptionCount >= 5);
    CHECK(stats.disabledCount == 1);
    CHECK_FALSE(service.lastError().empty());
    service.shutdown();
}

TEST_CASE("script hot reload preserves instance state") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));
    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.CounterScript", 11, &error);
    REQUIRE(handle > 0);
    for (int frame = 0; frame < 3; ++frame) {
        REQUIRE(service.update(1.0F / 60.0F, static_cast<std::uint64_t>(frame), false, &error));
    }

    REQUIRE(service.reloadProject(assembly, &error));
    CHECK(service.typeCount() == 40);
    int value = -1;
    REQUIRE(service.getStateInt(handle, "counter", value));
    CHECK(value == 3);
    REQUIRE(service.update(1.0F / 60.0F, 4, false, &error));
    REQUIRE(service.getStateInt(handle, "counter", value));
    CHECK(value == 4);
    service.shutdown();
}

TEST_CASE("script hot reload keeps animation event dispatch working") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));
    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.AnimationEventProbeScript", 77, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.update(1.0F / 60.0F, 1, false, &error));

    hbn::script::ScriptAnimationEvent event;
    event.kind = 0;
    event.entity = 77;
    event.clip[0] = 3;
    event.nameHash = hbn::fnv1a64("Footstep");
    event.time = 0.25F;
    event.normalizedTime = 0.5F;
    service.enqueueAnimationEvent(event);
    REQUIRE(service.update(1.0F / 60.0F, 2, false, &error));
    int value = -1;
    REQUIRE(service.getStateInt(handle, "event_count", value));
    CHECK(value == 1);

    REQUIRE(service.reloadProject(assembly, &error));
    CHECK(service.typeCount() == 40);
    service.enqueueAnimationEvent(event);
    REQUIRE(service.update(1.0F / 60.0F, 3, false, &error));
    REQUIRE(service.getStateInt(handle, "event_count", value));
    CHECK(value == 2);
    REQUIRE(service.getStateInt(handle, "event_hash_ok", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "event_entity_ok", value));
    CHECK(value == 1);
    service.shutdown();
}

TEST_CASE("script reload failure keeps the previous assembly alive") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));
    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.CounterScript", 19, &error);
    REQUIRE(handle > 0);

    const std::vector<std::byte> invalid = {std::byte{0}, std::byte{1}, std::byte{2}};
    CHECK_FALSE(service.reloadProject(invalid, &error));
    CHECK(service.typeCount() == 40);
    REQUIRE(service.update(1.0F / 60.0F, 1, false, &error));
    int value = -1;
    REQUIRE(service.getStateInt(handle, "counter", value));
    CHECK(value == 1);
    service.shutdown();
}
TEST_CASE("script host updates 1000 instances within the M9 budget") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));

    std::vector<int> handles;
    handles.reserve(1000);
    for (std::uint64_t entity = 0; entity < 1000; ++entity) {
        const int handle =
            service.createInstance("Hobi.Scripting.TestScripts.CounterScript", entity + 1, &error);
        REQUIRE(handle > 0);
        handles.push_back(handle);
    }

    for (int warmup = 0; warmup < 10; ++warmup) {
        REQUIRE(service.update(1.0F / 60.0F, static_cast<std::uint64_t>(warmup), false, &error));
    }

    std::vector<double> samples;
    samples.reserve(60);
    for (int frame = 0; frame < 60; ++frame) {
        const auto begin = std::chrono::steady_clock::now();
        REQUIRE(
            service.update(1.0F / 60.0F, static_cast<std::uint64_t>(frame + 10), false, &error));
        const auto end = std::chrono::steady_clock::now();
        samples.push_back(std::chrono::duration<double, std::milli>(end - begin).count());
    }

    std::sort(samples.begin(), samples.end());
    const double median = samples[samples.size() / 2];
    MESSAGE("1000 script updates median " << median << "ms");
#if defined(NDEBUG)
    CHECK(median < 1.5);
#else
    CHECK(median < 8.0);
#endif

    for (const int handle : handles) {
        service.destroyInstance(handle);
    }
    service.shutdown();
}
TEST_CASE("script file watcher reports source changes") {
    std::error_code filesystemError;
    const auto unique = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const std::filesystem::path root =
        std::filesystem::temp_directory_path(filesystemError) / ("hbn_script_watch_" + unique);
    REQUIRE_FALSE(filesystemError);
    std::filesystem::create_directories(root, filesystemError);
    REQUIRE_FALSE(filesystemError);
    const std::filesystem::path source = root / "Probe.cs";
    {
        std::ofstream output(source);
        output << "public sealed class Probe { }\\n";
    }

    hbn::script::ScriptFileWatcher watcher;
    std::string error;
    REQUIRE(watcher.watch(root.string(), {".cs"}, &error));
    CHECK(watcher.watching());
    CHECK(watcher.fileCount() == 1);
    CHECK_FALSE(watcher.poll());

    std::filesystem::last_write_time(source, std::filesystem::last_write_time(source) +
                                                 std::chrono::seconds(1));
    CHECK(watcher.poll());
    CHECK_FALSE(watcher.poll());

    watcher.reset();
    std::filesystem::remove_all(root, filesystemError);
    CHECK_FALSE(watcher.watching());
}

TEST_CASE("script hot reload compiles changed source and reloads") {
    const std::vector<std::byte> initialAssembly = testAssembly();
    REQUIRE_FALSE(initialAssembly.empty());

    std::error_code filesystemError;
    const auto unique = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const std::filesystem::path root =
        std::filesystem::temp_directory_path(filesystemError) / ("hbn_script_reload_" + unique);
    REQUIRE_FALSE(filesystemError);
    std::filesystem::create_directories(root, filesystemError);
    REQUIRE_FALSE(filesystemError);
    const std::filesystem::path project = root / "Watcher.csproj";
    const std::filesystem::path source = root / "Watcher.cs";
    const std::filesystem::path reference =
        std::filesystem::path(HBN_SCRIPTING_TEST_DIR) / "Hobi.Scripting.dll";
    {
        std::ofstream projectOutput(project);
        projectOutput << R"(<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <TargetFramework>net8.0</TargetFramework>
    <ImplicitUsings>enable</ImplicitUsings>
    <Nullable>enable</Nullable>
    <AssemblyName>HbnWatcherScripts</AssemblyName>
  </PropertyGroup>
  <ItemGroup>
    <Reference Include="Hobi.Scripting">
      <HintPath>)" << reference.string()
                      << R"(</HintPath>
      <Private>false</Private>
    </Reference>
  </ItemGroup>
</Project>
)";
    }
    {
        std::ofstream sourceOutput(source);
        sourceOutput << R"(using Hobi.Scripting;
public sealed class WatcherScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
    }
}
)";
    }

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(initialAssembly, &error));
    CHECK(service.typeCount() == 40);

    hbn::script::ScriptHotReloadConfig reloadConfig;
    reloadConfig.compile.projectPath = project.string();
    reloadConfig.compile.outputDirectory = (root / "out").string();
    reloadConfig.compile.assemblyName = "HbnWatcherScripts";
    reloadConfig.pollInterval = std::chrono::milliseconds(0);
    hbn::script::ScriptHotReloadController controller(service);
    REQUIRE(controller.start(reloadConfig, &error));

    std::filesystem::last_write_time(source, std::filesystem::last_write_time(source) +
                                                 std::chrono::seconds(1));
    REQUIRE(controller.poll(&error));
    CHECK(controller.status().buildCount == 1);
    CHECK(controller.status().lastBuildSucceeded);
    CHECK(controller.status().error.empty());
    CHECK(controller.status().lastBuildMilliseconds >= 0.0);
    CHECK(controller.status().lastReloadMilliseconds >= 0.0);
    CHECK(controller.status().lastTotalMilliseconds >=
          controller.status().lastBuildMilliseconds + controller.status().lastReloadMilliseconds -
              1.0);
    MESSAGE("script hot reload total " << controller.status().lastTotalMilliseconds << "ms");
    CHECK(service.typeCount() == 1);
    CHECK(service.typeName(0) == "WatcherScript");

    controller.stop();
    service.shutdown();
    std::filesystem::remove_all(root, filesystemError);
}

TEST_CASE("script property bag roundtrips typed values through FlatBuffers") {
    hbn::script::PropertyBag bag;
    bag.setInt("health", 42);
    bag.setFloat("speed", 3.5);
    bag.setBool("enabled", true);
    bag.setString("name", "runner");
    bag.setVec2("uv", hbn::script::PropertyVec2{0.25F, 0.75F});
    bag.setVec3("target", hbn::script::PropertyVec3{1.0F, 2.0F, 3.0F});
    bag.setVec4("tint", hbn::script::PropertyVec4{0.1F, 0.2F, 0.3F, 0.4F});
    bag.setEntity("owner", hbn::PersistentId(99));
    bag.setAsset("mesh", "0123456789abcdef0123456789abcdef");

    const std::vector<std::byte> bytes = bag.serialize();
    REQUIRE_FALSE(bytes.empty());
    const auto decoded = hbn::script::PropertyBag::deserialize(bytes);
    REQUIRE(decoded.has_value());
    CHECK(decoded->size() == 9);

    std::int64_t health = 0;
    double speed = 0.0;
    bool enabled = false;
    std::string name;
    hbn::script::PropertyVec2 uv;
    hbn::script::PropertyVec3 target;
    hbn::script::PropertyVec4 tint;
    hbn::PersistentId owner;
    std::string mesh;
    REQUIRE(decoded->getInt("health", health));
    REQUIRE(decoded->getFloat("speed", speed));
    REQUIRE(decoded->getBool("enabled", enabled));
    REQUIRE(decoded->getString("name", name));
    REQUIRE(decoded->getVec2("uv", uv));
    REQUIRE(decoded->getVec3("target", target));
    REQUIRE(decoded->getVec4("tint", tint));
    REQUIRE(decoded->getEntity("owner", owner));
    REQUIRE(decoded->getAsset("mesh", mesh));
    CHECK(health == 42);
    CHECK(speed == doctest::Approx(3.5));
    CHECK(enabled);
    CHECK(name == "runner");
    CHECK(uv.x == doctest::Approx(0.25F));
    CHECK(uv.y == doctest::Approx(0.75F));
    CHECK(target.x == 1.0F);
    CHECK(target.y == 2.0F);
    CHECK(target.z == 3.0F);
    CHECK(tint.x == doctest::Approx(0.1F));
    CHECK(tint.y == doctest::Approx(0.2F));
    CHECK(tint.z == doctest::Approx(0.3F));
    CHECK(tint.w == doctest::Approx(0.4F));
    CHECK(owner == hbn::PersistentId(99));
    CHECK(mesh == "0123456789abcdef0123456789abcdef");
}

TEST_CASE("script state blob exports vec2 vec4 and entity values") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));

    hbn::World world;
    const hbn::PersistentId id = world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::Script>(
            entity, makeScript("Hobi.Scripting.TestScripts.TypedStateScript"));
    });
    world.endFrame(0.0F);

    hbn::script::ScriptUpdateSystem system(service);
    REQUIRE(system.update(world, 0.0F, 1, false, &error));
    const entt::entity entity = world.lookup(id);
    REQUIRE(world.registry().valid(entity));
    const auto& state = world.registry().get<hbn::script::ScriptState>(entity);
    const auto stateBag = hbn::script::PropertyBag::deserialize(state.blob);
    REQUIRE(stateBag.has_value());

    hbn::script::PropertyVec2 vec2;
    hbn::script::PropertyVec4 vec4;
    hbn::PersistentId reference;
    REQUIRE(stateBag->getVec2("vec2", vec2));
    REQUIRE(stateBag->getVec4("vec4", vec4));
    REQUIRE(stateBag->getEntity("entity", reference));
    CHECK(vec2.x == doctest::Approx(1.0F));
    CHECK(vec2.y == doctest::Approx(2.0F));
    CHECK(vec4.x == doctest::Approx(3.0F));
    CHECK(vec4.y == doctest::Approx(4.0F));
    CHECK(vec4.z == doctest::Approx(5.0F));
    CHECK(vec4.w == doctest::Approx(6.0F));
    CHECK(reference == id);
    service.shutdown();
}
TEST_CASE("script state restore exports vec2 vec4 and entity types") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));
    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.StateTypeEchoScript", 13, &error);
    REQUIRE(handle > 0);

    hbn::script::PropertyBag bag;
    bag.setVec2("vec2", hbn::script::PropertyVec2{1.0F, 2.0F});
    bag.setVec4("vec4", hbn::script::PropertyVec4{3.0F, 4.0F, 5.0F, 6.0F});
    bag.setEntity("entity", hbn::PersistentId(77));
    REQUIRE(service.restoreState(handle, bag));
    REQUIRE(service.update(0.0F, 1, false, &error));

    int vec2Type = -1;
    int vec4Type = -1;
    int entityType = -1;
    REQUIRE(service.getStateInt(handle, "vec2_type", vec2Type));
    REQUIRE(service.getStateInt(handle, "vec4_type", vec4Type));
    REQUIRE(service.getStateInt(handle, "entity_type", entityType));
    CHECK(vec2Type == 1);
    CHECK(vec4Type == 1);
    CHECK(entityType == 1);
    service.shutdown();
}
TEST_CASE("script property bag rejects malformed bytes") {
    const std::vector<std::byte> invalid = {std::byte{0}, std::byte{1}, std::byte{2}};
    CHECK_FALSE(hbn::script::PropertyBag::deserialize(invalid).has_value());
}

TEST_CASE("script ECS system uses scene Script components") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));

    hbn::World world;
    const hbn::PersistentId id = world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::Script>(entity, makeScript("CounterScript"));
    });
    world.endFrame(0.0F);

    hbn::script::ScriptUpdateSystem system(service);
    REQUIRE(system.update(world, 1.0F / 60.0F, 1, false, &error));
    REQUIRE(system.activeCount() == 1);

    const entt::entity entity = world.lookup(id);
    REQUIRE(world.registry().valid(entity));
    const int handle = system.instanceHandle(entity);
    REQUIRE(handle > 0);

    int value = -1;
    REQUIRE(service.getStateInt(handle, "counter", value));
    CHECK(value == 1);

    const auto& state = world.registry().get<hbn::script::ScriptState>(entity);
    const auto stateBag = hbn::script::PropertyBag::deserialize(state.blob);
    REQUIRE(stateBag.has_value());
    std::int64_t stateCounter = -1;
    REQUIRE(stateBag->getInt("counter", stateCounter));
    CHECK(stateCounter == 1);

    REQUIRE(system.update(world, 1.0F / 60.0F, 2, false, &error));
    REQUIRE(service.getStateInt(handle, "counter", value));
    CHECK(value == 2);

    auto& script = world.registry().get<hbn::Script>(entity);
    script.enabled = false;
    REQUIRE(system.update(world, 1.0F / 60.0F, 3, false, &error));
    REQUIRE(service.getStateInt(handle, "counter", value));
    CHECK(value == 2);

    world.commands().destroy(id);
    world.endFrame(0.0F);
    REQUIRE(system.update(world, 1.0F / 60.0F, 4, false, &error));
    CHECK(system.activeCount() == 0);
    CHECK(service.stats().instanceCount == 0);
}

TEST_CASE("script ECS system ignores synthetic and non-CSharp scripts") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));

    hbn::World world;
    world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::Script>(entity, makeScript("HBN.AudioMetadata"));
    });
    world.commands().create({}, [&world](const entt::entity entity) {
        hbn::Script script = makeScript("Hobi.Scripting.TestScripts.CounterScript");
        script.language = hbn::ScriptLanguage::Lua;
        world.registry().emplace<hbn::Script>(entity, script);
    });
    world.endFrame(0.0F);

    hbn::script::ScriptUpdateSystem system(service);
    REQUIRE(system.update(world, 1.0F / 60.0F, 1, false, &error));
    CHECK(system.activeCount() == 0);
    CHECK(service.stats().instanceCount == 0);
}

TEST_CASE("script entity create queues name and transform") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));

    hbn::World world;
    service.setWorld(&world);
    std::vector<std::string> warnings;
    hbn::log::setSink([&warnings](const hbn::LogRecord& record) {
        if (record.level == hbn::LogLevel::Warn) {
            warnings.emplace_back(record.message);
        }
    });
    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.EntityCreateProbeScript", 0, &error);
    hbn::log::setSink({});
    REQUIRE(handle > 0);
    const auto bridgeWarnings =
        std::count_if(warnings.begin(), warnings.end(), [](const std::string& message) {
            return message.find("Collider2D") != std::string::npos;
        });
    CHECK(bridgeWarnings == 1);
    CHECK(world.registry().view<hbn::Name>().size() == 0U);
    int flag = -1;
    REQUIRE(service.getStateInt(handle, "add_result", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(handle, "remove_result", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(handle, "bridge_add", flag));
    CHECK(flag == 0);
    REQUIRE(service.getStateInt(handle, "bridge_remove", flag));
    CHECK(flag == 0);
    REQUIRE(service.getStateInt(handle, "created_find_before", flag));
    CHECK(flag == 0);
    REQUIRE(service.getStateInt(handle, "registry_unknown_count", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(handle, "registry_unknown_has", flag));
    CHECK(flag == 1);

    const auto expectState = [&](const char* key, const int expected) {
        int value = -1;
        REQUIRE(service.getStateInt(handle, key, value));
        CHECK(value == expected);
    };
    expectState("invalid_exists", 0);
    expectState("invalid_name", 1);
    expectState("invalid_name_write", 1);
    expectState("invalid_parent", 0);
    expectState("invalid_parent_set", 0);
    expectState("invalid_children", 0);
    expectState("invalid_transform_get", 0);
    expectState("invalid_transform_set", 0);
    expectState("invalid_get", 1);
    expectState("invalid_try_get", 0);
    expectState("invalid_set", 0);
    expectState("invalid_add", 0);
    expectState("invalid_remove", 0);
    expectState("invalid_has", 0);
    expectState("invalid_destroy", 0);
    expectState("invalid_script_attach", 0);
    expectState("invalid_script_detach", 0);
    expectState("invalid_script_has", 0);
    expectState("invalid_find", 0);
    expectState("invalid_find_unknown", 0);

    world.endFrame(0.0F);
    const auto transformed = world.registry().view<hbn::Name, hbn::LocalTransform>();
    REQUIRE(transformed.size_hint() == 2U);
    bool foundCreated = false;
    bool foundAddTarget = false;
    bool foundRemoveTarget = false;
    for (const entt::entity entity : world.registry().view<hbn::Name>()) {
        const hbn::Name& name = world.registry().get<hbn::Name>(entity);
        const auto* transform = world.registry().try_get<hbn::LocalTransform>(entity);
        if (name.value == "Created") {
            REQUIRE(transform != nullptr);
            foundCreated = true;
            CHECK(transform->position.x == doctest::Approx(1.0F));
            CHECK(transform->position.y == doctest::Approx(2.0F));
            CHECK(transform->position.z == doctest::Approx(3.0F));
            CHECK(transform->rotation.x == doctest::Approx(0.0F));
            CHECK(transform->rotation.y == doctest::Approx(0.0F));
            CHECK(transform->rotation.z == doctest::Approx(0.0F));
            CHECK(transform->rotation.w == doctest::Approx(1.0F));
            CHECK(transform->scale.x == doctest::Approx(2.0F));
            CHECK(transform->scale.y == doctest::Approx(3.0F));
            CHECK(transform->scale.z == doctest::Approx(4.0F));
        } else if (name.value == "AddTarget") {
            REQUIRE(transform != nullptr);
            foundAddTarget = true;
            const auto* layer = world.registry().try_get<hbn::Layer>(entity);
            REQUIRE(layer != nullptr);
            CHECK(layer->value == 7U);
        } else if (name.value == "RemoveTarget") {
            foundRemoveTarget = true;
            CHECK(transform == nullptr);
        }
    }
    CHECK(foundCreated);
    CHECK(foundAddTarget);
    CHECK(foundRemoveTarget);

    REQUIRE(service.updateInstance(handle, 0.0F, 1, false, &error));
    expectState("created_find_after", 1);
    expectState("created_find_after_name", 1);

    service.destroyInstance(handle);
}

TEST_CASE("script entity query counts finds and reports totals") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));

    hbn::World world;
    service.setWorld(&world);
    const hbn::PersistentId alpha =
        world.commands().create({}, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::Name>(entity, hbn::Name{"QueryAlpha"});
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{1.0F, 0.0F, 0.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::Layer layer;
            layer.value = 5;
            world.registry().emplace<hbn::Layer>(entity, layer);
            world.registry().emplace<hbn::Collider2D>(entity, hbn::Collider2D{});
        });
    const hbn::PersistentId beta = world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::Name>(entity, hbn::Name{"QueryBeta"});
        hbn::LocalTransform transform;
        transform.position = hbn::Vec3{2.0F, 0.0F, 0.0F};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::Layer layer;
        layer.value = 6;
        world.registry().emplace<hbn::Layer>(entity, layer);
    });
    const hbn::PersistentId gamma =
        world.commands().create({}, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::Name>(entity, hbn::Name{"QueryGamma"});
            hbn::Layer layer;
            layer.value = 7;
            world.registry().emplace<hbn::Layer>(entity, layer);
        });
    world.endFrame(0.0F);

    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.EntityQueryProbeScript", 0, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.updateInstance(handle, 0.0F, 0, false, &error));

    int value = -1;
    REQUIRE(service.getStateInt(handle, "query_transform_count", value));
    CHECK(value == 2);
    REQUIRE(service.getStateInt(handle, "query_transform_total", value));
    CHECK(value == 2);
    REQUIRE(service.getStateInt(handle, "query_transform_valid", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "query_transform_zero_total", value));
    CHECK(value == 2);
    REQUIRE(service.getStateInt(handle, "query_transform_first", value));
    CHECK((value == static_cast<int>(alpha.value) || value == static_cast<int>(beta.value)));

    REQUIRE(service.getStateInt(handle, "query_layer_count", value));
    CHECK(value == 3);
    REQUIRE(service.getStateInt(handle, "query_layer_total", value));
    CHECK(value == 3);
    REQUIRE(service.getStateInt(handle, "query_layer_valid", value));
    CHECK(value == 1);

    REQUIRE(service.getStateInt(handle, "query_collider_count", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "query_collider_total", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "query_collider_valid", value));
    CHECK(value == 1);

    REQUIRE(service.getStateInt(handle, "query_name_found", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "query_name_missing", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(handle, "query_done", value));
    CHECK(value == 1);
    (void)gamma;

    service.destroyInstance(handle);
}

TEST_CASE("script entity hierarchy reparents children and preserves world position") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));

    hbn::World world;
    service.setWorld(&world);
    const hbn::PersistentId alpha =
        world.commands().create({}, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::Name>(entity, hbn::Name{"ParentA"});
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{5.0F, 0.0F, 0.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    const hbn::PersistentId childA =
        world.commands().create({}, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::Name>(entity, hbn::Name{"ChildA"});
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{10.0F, 0.0F, 0.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    const hbn::PersistentId childB =
        world.commands().create({}, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::Name>(entity, hbn::Name{"ChildB"});
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{20.0F, 0.0F, 0.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    world.endFrame(0.0F);

    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.EntityHierarchyProbeScript", 0, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.updateInstance(handle, 0.0F, 0, false, &error));

    int value = -1;
    REQUIRE(service.getStateInt(handle, "hierarchy_find_mask", value));
    CHECK(value == 7);
    REQUIRE(service.getStateInt(handle, "hierarchy_failed", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(handle, "parent_root", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(handle, "parent_set_a", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "parent_set_b", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "parent_self", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(handle, "name_read", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "name_write", value));
    CHECK(value == 1);

    world.endFrame(0.0F);
    const entt::entity alphaEntity = world.lookup(alpha);
    const entt::entity childAEntity = world.lookup(childA);
    const entt::entity childBEntity = world.lookup(childB);
    REQUIRE((alphaEntity != entt::null));
    REQUIRE((childAEntity != entt::null));
    REQUIRE((childBEntity != entt::null));
    REQUIRE(world.registry().try_get<hbn::Name>(alphaEntity) != nullptr);
    CHECK(world.registry().get<hbn::Name>(alphaEntity).value == "RenamedA");
    REQUIRE(world.registry().try_get<hbn::Parent>(childAEntity) != nullptr);
    CHECK(world.registry().get<hbn::Parent>(childAEntity).value == alphaEntity);
    REQUIRE(world.registry().try_get<hbn::Parent>(childBEntity) != nullptr);
    CHECK(world.registry().get<hbn::Parent>(childBEntity).value == alphaEntity);
    const auto* children = world.registry().try_get<hbn::Children>(alphaEntity);
    REQUIRE(children != nullptr);
    CHECK(children->value.size() == 2U);
    CHECK(std::find(children->value.begin(), children->value.end(), childAEntity) !=
          children->value.end());
    CHECK(std::find(children->value.begin(), children->value.end(), childBEntity) !=
          children->value.end());
    REQUIRE(world.registry().try_get<hbn::LocalTransform>(childAEntity) != nullptr);
    CHECK(world.registry().get<hbn::LocalTransform>(childAEntity).position.x ==
          doctest::Approx(5.0F));
    REQUIRE(world.registry().try_get<hbn::LocalTransform>(childBEntity) != nullptr);
    CHECK(world.registry().get<hbn::LocalTransform>(childBEntity).position.x ==
          doctest::Approx(20.0F));

    REQUIRE(service.updateInstance(handle, 0.0F, 0, false, &error));
    REQUIRE(service.getStateInt(handle, "parent_of_a", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "parent_of_b", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "children_total", value));
    CHECK(value == 2);
    REQUIRE(service.getStateInt(handle, "children_valid", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "parent_cycle", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(handle, "parent_root_after", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(handle, "hierarchy_done", value));
    CHECK(value == 1);

    service.destroyInstance(handle);
}

TEST_CASE("script scripts attach detach and report presence") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));

    hbn::World world;
    service.setWorld(&world);
    const hbn::PersistentId target =
        world.commands().create({}, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::Name>(entity, hbn::Name{"ScriptTarget"});
            world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    world.endFrame(0.0F);

    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.ScriptsProbeScript", 0, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.updateInstance(handle, 0.0F, 0, false, &error));

    int value = -1;
    REQUIRE(service.getStateInt(handle, "scripts_failed", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(handle, "scripts_attach", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "scripts_has_before", value));
    CHECK(value == 0);

    world.endFrame(0.0F);
    const entt::entity targetEntity = world.lookup(target);
    REQUIRE((targetEntity != entt::null));
    const auto* script = world.registry().try_get<hbn::Script>(targetEntity);
    REQUIRE(script != nullptr);
    CHECK(script->language == hbn::ScriptLanguage::CSharp);
    CHECK(script->className == "Hobi.Scripting.TestScripts.CounterScript");

    hbn::script::ScriptUpdateSystem system(service);
    REQUIRE(system.update(world, 0.0F, 0, false, &error));
    CHECK(system.activeCount() == 1);

    REQUIRE(service.updateInstance(handle, 0.0F, 0, false, &error));
    REQUIRE(service.getStateInt(handle, "scripts_has_after_attach", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "scripts_detach", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "scripts_has_before_detach", value));
    CHECK(value == 1);

    world.endFrame(0.0F);
    CHECK(world.registry().try_get<hbn::Script>(targetEntity) == nullptr);
    REQUIRE(system.update(world, 0.0F, 0, false, &error));
    CHECK(system.activeCount() == 0);

    REQUIRE(service.updateInstance(handle, 0.0F, 0, false, &error));
    REQUIRE(service.getStateInt(handle, "scripts_has_after_detach", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(handle, "scripts_done", value));
    CHECK(value == 1);

    service.destroyInstance(handle);
}

TEST_CASE("script prefab exists and instantiates from asset callbacks") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::World source;
    const hbn::PersistentId prefabRoot =
        source.commands().create({}, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"PrefabRoot"});
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{1.0F, 0.0F, 0.0F};
            source.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    const hbn::PersistentId prefabChild =
        source.commands().create(prefabRoot, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"PrefabChild"});
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{2.0F, 0.0F, 0.0F};
            source.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    source.endFrame(0.0F);
    auto& sourceChildren =
        source.registry().get_or_emplace<hbn::Children>(source.lookup(prefabRoot));
    sourceChildren.value.push_back(source.lookup(prefabChild));

    hbn::scene::SceneData document;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(source, {}, document, &error), error);
    hbn::scene::Prefab prefab;
    REQUIRE_MESSAGE(hbn::scene::Prefab::create(document, prefabRoot, {}, prefab, &error), error);
    std::vector<std::byte> prefabBytes;
    REQUIRE_MESSAGE(prefab.encode(prefabBytes, &error), error);
    REQUIRE_FALSE(prefabBytes.empty());

    hbn::script::ScriptService service;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));

    hbn::World world;
    service.setWorld(&world);
    service.setPrefabExistsCallback(
        [](const std::string_view address) { return address == "test/prefab"; });
    const auto prefabCache = std::make_shared<std::vector<std::shared_ptr<hbn::scene::Prefab>>>();
    service.setPrefabInstantiateCallback(
        [&world, &prefabBytes, &error,
         prefabCache](const std::string_view address, const hbn::PersistentId parent,
                      const hbn::Vec3 position, const hbn::Quat rotation, const hbn::Vec3 scale,
                      hbn::PersistentId& root) {
            if (address != "test/prefab") {
                return false;
            }
            auto loaded = std::make_shared<hbn::scene::Prefab>();
            if (!hbn::scene::Prefab::decode(prefabBytes, *loaded, &error)) {
                return false;
            }
            prefabCache->push_back(loaded);
            hbn::LocalTransform transform;
            transform.position = position;
            transform.rotation = rotation;
            transform.scale = scale;
            return loaded->instantiateDeferred(world, world.commands(), parent, transform, &error,
                                               nullptr, &root);
        });

    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.PrefabProbeScript", 0, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.updateInstance(handle, 0.0F, 0, false, &error));

    int value = -1;
    REQUIRE(service.getStateInt(handle, "prefab_exists", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "prefab_missing", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(handle, "prefab_valid", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "prefab_exists_before", value));
    CHECK(value == 0);
    REQUIRE(service.getStateInt(handle, "prefab_missing_instantiate", value));
    CHECK(value == 0);

    world.endFrame(0.0F);
    REQUIRE(service.getStateInt(handle, "prefab_id", value));
    const hbn::PersistentId instanceRoot(static_cast<std::uint64_t>(value));
    const entt::entity rootEntity = world.lookup(instanceRoot);
    REQUIRE((rootEntity != entt::null));
    REQUIRE(world.registry().try_get<hbn::Name>(rootEntity) != nullptr);
    CHECK(world.registry().get<hbn::Name>(rootEntity).value == "PrefabRoot");
    REQUIRE(world.registry().try_get<hbn::LocalTransform>(rootEntity) != nullptr);
    const hbn::LocalTransform& rootTransform =
        world.registry().get<hbn::LocalTransform>(rootEntity);
    CHECK(rootTransform.position.x == doctest::Approx(4.0F));
    CHECK(rootTransform.position.y == doctest::Approx(5.0F));
    CHECK(rootTransform.position.z == doctest::Approx(6.0F));
    CHECK(rootTransform.scale.x == doctest::Approx(2.0F));
    CHECK(rootTransform.scale.y == doctest::Approx(3.0F));
    CHECK(rootTransform.scale.z == doctest::Approx(4.0F));
    const auto* children = world.registry().try_get<hbn::Children>(rootEntity);
    REQUIRE(children != nullptr);
    REQUIRE(children->value.size() == 1U);
    const entt::entity childEntity = children->value.front();
    REQUIRE(world.registry().try_get<hbn::Name>(childEntity) != nullptr);
    CHECK(world.registry().get<hbn::Name>(childEntity).value == "PrefabChild");
    CHECK(world.registry().view<hbn::PrefabSource>().size() == 2U);

    REQUIRE(service.updateInstance(handle, 0.0F, 0, false, &error));
    REQUIRE(service.getStateInt(handle, "prefab_root_exists", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "prefab_root_name", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "prefab_children", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "prefab_child_exists", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "prefab_child_parent", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "prefab_child_name", value));
    CHECK(value == 1);
    REQUIRE(service.getStateInt(handle, "prefab_done", value));
    CHECK(value == 1);

    service.destroyInstance(handle);
}

TEST_CASE("script entity and prefab APIs degrade without world or asset callbacks") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));

    const int entityHandle =
        service.createInstance("Hobi.Scripting.TestScripts.EntityCreateProbeScript", 0, &error);
    const int prefabHandle =
        service.createInstance("Hobi.Scripting.TestScripts.PrefabProbeScript", 0, &error);
    REQUIRE(entityHandle > 0);
    REQUIRE(prefabHandle > 0);

    const auto expectEntityState = [&](const char* key, const int expected) {
        int value = -1;
        REQUIRE(service.getStateInt(entityHandle, key, value));
        const std::string label = std::string("key=") + key;
        INFO(label);
        CHECK(value == expected);
    };
    const auto expectPrefabState = [&](const char* key, const int expected) {
        int value = -1;
        REQUIRE(service.getStateInt(prefabHandle, key, value));
        const std::string label = std::string("key=") + key;
        INFO(label);
        CHECK(value == expected);
    };

    REQUIRE(service.updateInstance(entityHandle, 0.0F, 0, false, &error));
    REQUIRE(service.updateInstance(prefabHandle, 0.0F, 0, false, &error));
    expectEntityState("created_valid", 0);
    expectEntityState("created_exists", 0);
    expectEntityState("add_result", 0);
    expectEntityState("remove_result", 0);
    expectEntityState("bridge_add", 0);
    expectEntityState("bridge_remove", 0);
    expectEntityState("registry_unknown_count", 1);
    expectEntityState("registry_unknown_has", 1);
    expectEntityState("invalid_find", 0);
    expectPrefabState("prefab_exists", 0);
    expectPrefabState("prefab_missing", 0);
    expectPrefabState("prefab_valid", 0);
    expectPrefabState("prefab_missing_instantiate", 0);

    REQUIRE(service.updateInstance(entityHandle, 0.0F, 1, false, &error));
    REQUIRE(service.updateInstance(prefabHandle, 0.0F, 1, false, &error));
    expectEntityState("created_find_after", 0);
    expectEntityState("created_find_after_name", 0);
    expectPrefabState("prefab_root_exists", 0);
    expectPrefabState("prefab_root_name", 0);
    expectPrefabState("prefab_children", 0);
    expectPrefabState("prefab_child_exists", 0);
    expectPrefabState("prefab_child_parent", 0);
    expectPrefabState("prefab_child_name", 0);
    expectPrefabState("prefab_done", 1);

    service.destroyInstance(entityHandle);
    service.destroyInstance(prefabHandle);
}

TEST_CASE("scene scripts create and remove entities without asset service") {
    hbn::World source;
    source.commands().create({}, [&source](const entt::entity entity) {
        source.registry().emplace<hbn::Name>(entity, hbn::Name{"EntityApiScript"});
        source.registry().emplace<hbn::Script>(
            entity, makeScript("Hobi.Scripting.TestScripts.EntityCreateProbeScript"));
    });
    source.commands().create({}, [&source](const entt::entity entity) {
        source.registry().emplace<hbn::Name>(entity, hbn::Name{"PrefabApiScript"});
        source.registry().emplace<hbn::Script>(
            entity, makeScript("Hobi.Scripting.TestScripts.PrefabProbeScript"));
    });
    source.endFrame();

    hbn::scene::SceneData document;
    std::string error;
    REQUIRE(hbn::scene::SceneWriter::write(source, {}, document, &error));
    std::vector<std::byte> bytes;
    REQUIRE(hbn::scene::SceneWriter::encode(document, bytes, &error));
    hbn::scene::SceneData loaded;
    REQUIRE(hbn::scene::SceneLoader::decode(bytes, loaded, &error));

    hbn::World world;
    hbn::scene::SceneLoader loader;
    REQUIRE(loader.instantiate(loaded, world, &error));
    world.endFrame(0.0F);
    REQUIRE(world.registry().view<const hbn::Script>().size() == 2U);

    hbn::script::ScriptService service;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(testAssembly(), &error));
    service.setWorld(&world);
    hbn::script::ScriptUpdateSystem system(service);
    REQUIRE(system.update(world, 0.0F, 0, false, &error));
    CHECK(system.activeCount() == 2);
    world.endFrame(0.0F);
    REQUIRE(system.update(world, 0.0F, 1, false, &error));
    world.endFrame(0.0F);
    CHECK(system.activeCount() == 2);
    CHECK(service.lastError().empty());

    bool foundCreated = false;
    bool foundAddTarget = false;
    bool foundRemoveTarget = false;
    bool foundPrefab = false;
    for (const entt::entity entity : world.registry().view<const hbn::Name>()) {
        const std::string& name = world.registry().get<hbn::Name>(entity).value;
        if (name == "Created") {
            foundCreated = true;
            const auto* transform = world.registry().try_get<hbn::LocalTransform>(entity);
            REQUIRE(transform != nullptr);
            CHECK(transform->position.x == doctest::Approx(1.0F));
        } else if (name == "AddTarget") {
            foundAddTarget = true;
            const auto* layer = world.registry().try_get<hbn::Layer>(entity);
            REQUIRE(layer != nullptr);
            CHECK(layer->value == 7U);
        } else if (name == "RemoveTarget") {
            foundRemoveTarget = true;
            CHECK(world.registry().try_get<hbn::LocalTransform>(entity) == nullptr);
        } else if (name == "PrefabRoot") {
            foundPrefab = true;
        }
    }
    CHECK(foundCreated);
    CHECK(foundAddTarget);
    CHECK(foundRemoveTarget);
    CHECK_FALSE(foundPrefab);
    CHECK(world.registry().view<const hbn::PrefabSource>().size() == 0U);

    service.shutdown();
}

TEST_CASE("managed entity APIs read/write transforms and queue destruction") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));

    hbn::World world;
    const hbn::PersistentId transformId =
        world.commands().create({}, [&world](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{1.0F, 2.0F, 3.0F};
            transform.scale = hbn::Vec3{1.0F, 1.0F, 1.0F};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::Camera camera;
            camera.yfov = 1.0F;
            world.registry().emplace<hbn::Camera>(entity, camera);
            hbn::Layer layer;
            layer.value = 1;
            world.registry().emplace<hbn::Layer>(entity, layer);
            hbn::RigidBody2D body2d;
            body2d.motionType = hbn::MotionType::Dynamic;
            body2d.mass = 2.5F;
            body2d.gravityScale = 0.75F;
            body2d.fixedRotation = false;
            body2d.continuous = true;
            world.registry().emplace<hbn::RigidBody2D>(entity, body2d);
            hbn::Collider2D collider2d;
            collider2d.shape = hbn::Collider2DShape::Polygon;
            collider2d.points = {{0.0F, 0.0F}, {1.0F, 0.0F}, {0.0F, 1.0F}};
            collider2d.trigger = false;
            collider2d.friction = 0.4F;
            world.registry().emplace<hbn::Collider2D>(entity, collider2d);
            hbn::Joint2D joint2d;
            joint2d.kind = hbn::Joint2DKind::Distance;
            joint2d.length = 2.0F;
            joint2d.motorSpeed = 1.0F;
            world.registry().emplace<hbn::Joint2D>(entity, joint2d);
            hbn::WheeledVehicle2D vehicle2d;
            vehicle2d.motorSpeed = 1.25F;
            vehicle2d.enabled = true;
            hbn::WheeledVehicle2DWheel vehicle2dWheel;
            vehicle2dWheel.wheel = hbn::PersistentId(101);
            vehicle2dWheel.anchorA = {1.0F, -0.5F};
            vehicle2dWheel.anchorB = {0.0F, 0.0F};
            vehicle2dWheel.axis = {0.0F, 1.0F};
            vehicle2dWheel.frequency = 4.0F;
            vehicle2dWheel.damping = 0.7F;
            vehicle2dWheel.enableLimit = false;
            vehicle2dWheel.enableMotor = true;
            vehicle2dWheel.maxMotorTorque = 100.0F;
            vehicle2dWheel.drive = true;
            vehicle2d.wheels.push_back(vehicle2dWheel);
            world.registry().emplace<hbn::WheeledVehicle2D>(entity, vehicle2d);
            world.registry().emplace<hbn::Script>(
                entity, makeScript("Hobi.Scripting.TestScripts.TransformDriverScript"));
        });
    const hbn::PersistentId destroyId =
        world.commands().create({}, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::Script>(
                entity, makeScript("Hobi.Scripting.TestScripts.DestroySelfScript"));
        });
    world.endFrame(0.0F);

    hbn::script::ScriptUpdateSystem system(service);
    REQUIRE(system.update(world, 1.0F / 60.0F, 1, false, &error));
    REQUIRE(system.activeCount() == 2);

    const entt::entity transformEntity = world.lookup(transformId);
    REQUIRE(world.registry().valid(transformEntity));
    const auto& transform = world.registry().get<hbn::LocalTransform>(transformEntity);
    CHECK(transform.position.x == doctest::Approx(2.0F));
    CHECK(transform.position.y == doctest::Approx(4.0F));
    CHECK(transform.position.z == doctest::Approx(6.0F));
    CHECK(transform.rotation.y == doctest::Approx(0.70710678F));
    CHECK(transform.rotation.w == doctest::Approx(0.70710678F));
    CHECK(transform.scale.x == doctest::Approx(2.0F));

    const int transformHandle = system.instanceHandle(transformEntity);
    REQUIRE(transformHandle > 0);
    int flag = -1;
    REQUIRE(service.getStateInt(transformHandle, "transform", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(transformHandle, "alive", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(transformHandle, "transform_set", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(transformHandle, "component", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(transformHandle, "component_set", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(transformHandle, "camera", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(transformHandle, "camera_set", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(transformHandle, "layer_set", flag));
    CHECK(flag == 1);
    const hbn::Camera& updatedCamera = world.registry().get<hbn::Camera>(transformEntity);
    CHECK(updatedCamera.yfov == doctest::Approx(2.0F));
    CHECK(updatedCamera.projection == hbn::CameraProjection::Orthographic);
    CHECK(updatedCamera.clearColor.x == doctest::Approx(0.25F));
    CHECK(updatedCamera.cullingMask == 123);
    CHECK(updatedCamera.priority == 5);
    CHECK(world.registry().get<hbn::Layer>(transformEntity).value == 7);
    REQUIRE(service.getStateInt(transformHandle, "rigidbody2d", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(transformHandle, "rigidbody2d_mass", flag));
    CHECK(flag == 25);
    REQUIRE(service.getStateInt(transformHandle, "rigidbody2d_continuous", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(transformHandle, "rigidbody2d_set", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(transformHandle, "collider2d", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(transformHandle, "collider2d_points", flag));
    CHECK(flag == 3);
    REQUIRE(service.getStateInt(transformHandle, "collider2d_point1_x", flag));
    CHECK(flag == 100);
    REQUIRE(service.getStateInt(transformHandle, "collider2d_one_way", flag));
    CHECK(flag == 0);
    REQUIRE(service.getStateInt(transformHandle, "collider2d_set", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(transformHandle, "joint2d", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(transformHandle, "joint2d_kind", flag));
    CHECK(flag == 0);
    REQUIRE(service.getStateInt(transformHandle, "joint2d_set", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(transformHandle, "wheeledvehicle2d", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(transformHandle, "wheeledvehicle2d_count", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(transformHandle, "wheeledvehicle2d_motor", flag));
    CHECK(flag == 125);
    REQUIRE(service.getStateInt(transformHandle, "wheeledvehicle2d_wheel", flag));
    CHECK(flag == 101);
    REQUIRE(service.getStateInt(transformHandle, "wheeledvehicle2d_anchor_x", flag));
    CHECK(flag == 100);
    REQUIRE(service.getStateInt(transformHandle, "wheeledvehicle2d_drive", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(transformHandle, "wheeledvehicle2d_set", flag));
    CHECK(flag == 1);
    const hbn::RigidBody2D& updatedBody2d = world.registry().get<hbn::RigidBody2D>(transformEntity);
    CHECK(updatedBody2d.motionType == hbn::MotionType::Kinematic);
    CHECK(updatedBody2d.mass == doctest::Approx(4.5F));
    CHECK(updatedBody2d.gravityScale == doctest::Approx(0.5F));
    CHECK(updatedBody2d.fixedRotation);
    CHECK_FALSE(updatedBody2d.enabled);
    CHECK_FALSE(updatedBody2d.continuous);
    const hbn::Collider2D& updatedCollider2d =
        world.registry().get<hbn::Collider2D>(transformEntity);
    CHECK(updatedCollider2d.shape == hbn::Collider2DShape::Box);
    REQUIRE(updatedCollider2d.points.size() == 4);
    CHECK(updatedCollider2d.points[0].x == doctest::Approx(-1.0F));
    CHECK(updatedCollider2d.points[1].y == doctest::Approx(-1.0F));
    CHECK(updatedCollider2d.points[3].x == doctest::Approx(-1.0F));
    CHECK(updatedCollider2d.points[3].y == doctest::Approx(1.0F));
    CHECK(updatedCollider2d.trigger);
    CHECK_FALSE(updatedCollider2d.enabled);
    CHECK(updatedCollider2d.friction == doctest::Approx(0.9F));
    CHECK(updatedCollider2d.restitution == doctest::Approx(0.2F));
    CHECK(updatedCollider2d.layer == 3);
    CHECK(updatedCollider2d.mask == 0xff00U);
    CHECK(updatedCollider2d.oneWay);
    const hbn::Joint2D& updatedJoint2d = world.registry().get<hbn::Joint2D>(transformEntity);
    CHECK(updatedJoint2d.kind == hbn::Joint2DKind::Revolute);
    CHECK(updatedJoint2d.enableLimit);
    CHECK_FALSE(updatedJoint2d.enabled);
    CHECK(updatedJoint2d.motorSpeed == doctest::Approx(3.5F));
    const hbn::WheeledVehicle2D& updatedVehicle2d =
        world.registry().get<hbn::WheeledVehicle2D>(transformEntity);
    CHECK_FALSE(updatedVehicle2d.enabled);
    CHECK(updatedVehicle2d.motorSpeed == doctest::Approx(3.25F));
    REQUIRE(updatedVehicle2d.wheels.size() == 2U);
    CHECK(updatedVehicle2d.wheels[0].wheel.value == 201U);
    CHECK(updatedVehicle2d.wheels[0].anchorA == (hbn::Vec2{-1.0F, -0.5F}));
    CHECK(updatedVehicle2d.wheels[0].frequency == doctest::Approx(3.0F));
    CHECK(updatedVehicle2d.wheels[0].enableLimit);
    CHECK(updatedVehicle2d.wheels[0].minLimit == doctest::Approx(-0.25F));
    CHECK(updatedVehicle2d.wheels[0].maxMotorTorque == doctest::Approx(222.0F));
    CHECK(updatedVehicle2d.wheels[0].drive);
    CHECK(updatedVehicle2d.wheels[1].wheel.value == 202U);
    CHECK(updatedVehicle2d.wheels[1].maxMotorTorque == doctest::Approx(111.0F));
    CHECK_FALSE(updatedVehicle2d.wheels[1].drive);

    const entt::entity destroyEntity = world.lookup(destroyId);
    REQUIRE(world.registry().valid(destroyEntity));
    const int destroyHandle = system.instanceHandle(destroyEntity);
    REQUIRE(destroyHandle > 0);
    REQUIRE(service.getStateInt(destroyHandle, "layer_absent", flag));
    CHECK(flag == 0);
    REQUIRE(service.getStateInt(destroyHandle, "layer_set_absent", flag));
    CHECK(flag == 0);
    REQUIRE(service.getStateInt(destroyHandle, "destroy_requested", flag));
    CHECK(flag == 1);

    world.endFrame(0.0F);
    CHECK_FALSE(world.registry().valid(world.lookup(destroyId)));
    REQUIRE(system.update(world, 1.0F / 60.0F, 2, false, &error));
    CHECK(system.activeCount() == 1);
    CHECK(service.stats().instanceCount == 1);
}

TEST_CASE("managed entity APIs read and write planar light components") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));

    hbn::World world;
    const hbn::PersistentId id = world.commands().create({}, [&world](const entt::entity entity) {
        hbn::PlanarLight light;
        light.shape = hbn::PlanarLightShape::Point;
        light.color = hbn::Vec4{0.1F, 0.2F, 0.3F, 1.0F};
        light.intensity = 1.5F;
        light.shapePath = {{-1.0F, -1.0F}, {0.0F, 1.0F}};
        for (std::uint8_t index = 0; index < 16; ++index) {
            light.cookie.bytes[index] = static_cast<std::uint8_t>(0xa0 + index);
        }
        light.targetSortingLayerCount = 1;
        light.targetSortingLayers[0] = 7;
        light.useNormalMap = true;
        light.shadowsEnabled = true;
        light.volumetricShadows = false;
        light.lightLayerMask = 0x00ffU;
        light.enabled = true;
        world.registry().emplace<hbn::PlanarLight>(entity, light);

        hbn::PlanarShadowCaster caster;
        for (std::uint8_t index = 0; index < 16; ++index) {
            caster.sprite.bytes[index] = static_cast<std::uint8_t>(index + 1);
        }
        caster.shapePath = {{0.0F, 0.0F}, {2.0F, 0.0F}};
        caster.castsShadows = true;
        caster.selfShadows = false;
        caster.targetSortingLayerCount = 1;
        caster.targetSortingLayers[0] = 3;
        caster.lightLayerMask = 0x00ffU;
        caster.enabled = true;
        world.registry().emplace<hbn::PlanarShadowCaster>(entity, caster);

        hbn::PlanarLightSettings settings;
        settings.styles[0] = {true, hbn::PlanarLightBlendMode::Additive,
                              hbn::PlanarLightMaskChannel::None};
        world.registry().emplace<hbn::PlanarLightSettings>(entity, settings);
        world.registry().emplace<hbn::Script>(
            entity, makeScript("Hobi.Scripting.TestScripts.PlanarDriverScript"));
    });
    world.endFrame(0.0F);

    hbn::script::ScriptUpdateSystem system(service);
    REQUIRE(system.update(world, 1.0F / 60.0F, 1, false, &error));

    const entt::entity entity = world.lookup(id);
    REQUIRE(world.registry().valid(entity));
    const int handle = system.instanceHandle(entity);
    REQUIRE(handle > 0);
    int flag = -1;
    REQUIRE(service.getStateInt(handle, "planar_light", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(handle, "planar_light_shape", flag));
    CHECK(flag == 3);
    REQUIRE(service.getStateInt(handle, "planar_light_color_x", flag));
    CHECK(flag == 10);
    REQUIRE(service.getStateInt(handle, "planar_light_intensity", flag));
    CHECK(flag == 150);
    REQUIRE(service.getStateInt(handle, "planar_light_path_count", flag));
    CHECK(flag == 2);
    REQUIRE(service.getStateInt(handle, "planar_light_path1_x", flag));
    CHECK(flag == 0);
    REQUIRE(service.getStateInt(handle, "planar_light_layer_count", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(handle, "planar_light_layer0", flag));
    CHECK(flag == 7);
    REQUIRE(service.getStateInt(handle, "planar_light_normal", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(handle, "planar_light_shadows", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(handle, "planar_light_volumetric", flag));
    CHECK(flag == 0);
    REQUIRE(service.getStateInt(handle, "planar_light_mask", flag));
    CHECK(flag == 0x00ff);
    REQUIRE(service.getStateInt(handle, "planar_light_enabled", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(handle, "planar_light_set", flag));
    CHECK(flag == 1);

    REQUIRE(service.getStateInt(handle, "planar_caster", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(handle, "planar_caster_path_count", flag));
    CHECK(flag == 2);
    REQUIRE(service.getStateInt(handle, "planar_caster_layer0", flag));
    CHECK(flag == 3);
    REQUIRE(service.getStateInt(handle, "planar_caster_set", flag));
    CHECK(flag == 1);

    REQUIRE(service.getStateInt(handle, "planar_settings", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(handle, "planar_settings_style0_blend", flag));
    CHECK(flag == 0);
    REQUIRE(service.getStateInt(handle, "planar_settings_set", flag));
    CHECK(flag == 1);

    const hbn::PlanarLight& updatedLight = world.registry().get<hbn::PlanarLight>(entity);
    CHECK(updatedLight.shape == hbn::PlanarLightShape::Sprite);
    CHECK(updatedLight.color.x == doctest::Approx(0.25F));
    CHECK(updatedLight.color.y == doctest::Approx(0.5F));
    CHECK(updatedLight.color.z == doctest::Approx(0.75F));
    CHECK(updatedLight.intensity == doctest::Approx(2.5F));
    CHECK(updatedLight.falloffIntensity == doctest::Approx(0.25F));
    CHECK(updatedLight.falloffDistance == doctest::Approx(0.75F));
    REQUIRE(updatedLight.shapePath.size() == 3);
    CHECK(updatedLight.shapePath[0] == (hbn::Vec2{-1.0F, -1.0F}));
    CHECK(updatedLight.shapePath[1] == (hbn::Vec2{2.0F, -1.0F}));
    CHECK(updatedLight.shapePath[2] == (hbn::Vec2{2.0F, 3.0F}));
    CHECK(updatedLight.targetSortingLayerCount == 2);
    CHECK(updatedLight.targetSortingLayers[0] == 9);
    CHECK(updatedLight.targetSortingLayers[1] == 11);
    CHECK(updatedLight.targetSortingLayers[2] == 0);
    CHECK(updatedLight.blendStyle == 2);
    CHECK(updatedLight.lightOrder == -4);
    CHECK(updatedLight.overlapOperation == hbn::PlanarLightOverlapOperation::AlphaBlend);
    CHECK(updatedLight.useNormalMap);
    CHECK_FALSE(updatedLight.shadowsEnabled);
    CHECK(updatedLight.shadowIntensity == doctest::Approx(0.5F));
    CHECK(updatedLight.shadowSoftness == doctest::Approx(0.25F));
    CHECK(updatedLight.shadowSoftnessFalloff == doctest::Approx(0.75F));
    CHECK(updatedLight.volumetricEnabled);
    CHECK(updatedLight.volumeIntensity == doctest::Approx(2.0F));
    CHECK(updatedLight.volumetricShadows);
    CHECK(updatedLight.shadowVolumeIntensity == doctest::Approx(0.5F));
    CHECK(updatedLight.lightLayerMask == 0x1234U);
    CHECK_FALSE(updatedLight.enabled);
    const std::array<std::uint8_t, 16> expectedCookie{0xff, 0xee, 0xdd, 0xcc, 0xbb, 0xaa,
                                                      0x99, 0x88, 0x77, 0x66, 0x55, 0x44,
                                                      0x33, 0x22, 0x11, 0x00};
    CHECK(std::equal(expectedCookie.begin(), expectedCookie.end(),
                     updatedLight.cookie.bytes.begin()));

    const hbn::PlanarShadowCaster& updatedCaster =
        world.registry().get<hbn::PlanarShadowCaster>(entity);
    CHECK(updatedCaster.shapePath.size() == 2);
    CHECK(updatedCaster.shapePath[0] == (hbn::Vec2{0.0F, 0.0F}));
    CHECK(updatedCaster.shapePath[1] == (hbn::Vec2{1.0F, 2.0F}));
    CHECK_FALSE(updatedCaster.castsShadows);
    CHECK(updatedCaster.selfShadows);
    CHECK(updatedCaster.targetSortingLayerCount == 1);
    CHECK(updatedCaster.targetSortingLayers[0] == 5);
    CHECK(updatedCaster.lightLayerMask == 0x00ffU);
    CHECK(updatedCaster.enabled);

    const hbn::PlanarLightSettings& updatedSettings =
        world.registry().get<hbn::PlanarLightSettings>(entity);
    CHECK_FALSE(updatedSettings.styles[0].enabled);
    CHECK(updatedSettings.styles[0].blendMode == hbn::PlanarLightBlendMode::Multiply);
    CHECK(updatedSettings.styles[0].maskChannel == hbn::PlanarLightMaskChannel::G);
    CHECK_FALSE(updatedSettings.styles[2].enabled);
    CHECK(updatedSettings.styles[2].blendMode == hbn::PlanarLightBlendMode::Subtractive);
    CHECK(updatedSettings.styles[2].maskChannel == hbn::PlanarLightMaskChannel::OneMinusA);
}

TEST_CASE("managed entity APIs read and write sprite renderers") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));

    hbn::World world;
    const hbn::PersistentId spriteId =
        world.commands().create({}, [&world](const entt::entity entity) {
            hbn::SpriteRenderer sprite;
            for (std::uint8_t index = 0; index < 16; ++index) {
                sprite.sprite.bytes[index] = static_cast<std::uint8_t>(index + 1);
            }
            sprite.color = hbn::Vec4{0.1F, 0.2F, 0.3F, 1.0F};
            sprite.sortingOrder = -2;
            sprite.lightLayerMask = 0x00ffU;
            world.registry().emplace<hbn::SpriteRenderer>(entity, sprite);
            world.registry().emplace<hbn::Script>(
                entity, makeScript("Hobi.Scripting.TestScripts.SpriteDriverScript"));
        });
    world.endFrame(0.0F);

    hbn::script::ScriptUpdateSystem system(service);
    REQUIRE(system.update(world, 1.0F / 60.0F, 1, false, &error));

    const entt::entity spriteEntity = world.lookup(spriteId);
    REQUIRE(world.registry().valid(spriteEntity));
    const int handle = system.instanceHandle(spriteEntity);
    REQUIRE(handle > 0);
    int flag = -1;
    REQUIRE(service.getStateInt(handle, "sprite", flag));
    CHECK(flag == 1);
    REQUIRE(service.getStateInt(handle, "sprite_color_x", flag));
    CHECK(flag == 10);
    REQUIRE(service.getStateInt(handle, "sprite_flip_x", flag));
    CHECK(flag == 0);
    REQUIRE(service.getStateInt(handle, "sprite_sorting_order", flag));
    CHECK(flag == -2);
    REQUIRE(service.getStateInt(handle, "sprite_layer_mask", flag));
    CHECK(flag == 0x00ff);
    REQUIRE(service.getStateInt(handle, "sprite_size_x", flag));
    CHECK(flag == 0);
    REQUIRE(service.getStateInt(handle, "sprite_draw_mode", flag));
    CHECK(flag == 0);
    REQUIRE(service.getStateInt(handle, "sprite_set", flag));
    CHECK(flag == 1);

    const hbn::SpriteRenderer& updated = world.registry().get<hbn::SpriteRenderer>(spriteEntity);
    const std::array<std::uint8_t, 16> expectedGuid{0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
                                                    0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff};
    CHECK(std::equal(expectedGuid.begin(), expectedGuid.end(), updated.sprite.bytes.begin()));
    CHECK(updated.color.x == doctest::Approx(0.25F));
    CHECK(updated.color.y == doctest::Approx(0.5F));
    CHECK(updated.color.z == doctest::Approx(0.75F));
    CHECK(updated.color.w == doctest::Approx(1.0F));
    CHECK(updated.flipX);
    CHECK(updated.flipY);
    CHECK(updated.alphaClip);
    CHECK(updated.alphaCutoff == doctest::Approx(0.25F));
    CHECK(updated.sortingLayer == 2);
    CHECK(updated.sortingOrder == -3);
    CHECK(updated.rendererPriority == 4);
    CHECK(updated.lightLayerMask == 1234);
    CHECK(updated.size == (hbn::Vec2{3.5F, 2.0F}));
    CHECK(updated.drawMode == hbn::SpriteDrawMode::Sliced);
    CHECK(updated.tileMode == hbn::SpriteTileMode::Adaptive);
    CHECK(updated.sortPoint == hbn::SpriteSortPoint::Pivot);
    CHECK(updated.castShadows);
    CHECK(updated.receiveShadows);
}

TEST_CASE("script systems attach to the world scheduler") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));

    hbn::World world;
    const hbn::PersistentId id = world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::Script>(
            entity, makeScript("Hobi.Scripting.TestScripts.CounterScript"));
    });
    world.endFrame(0.0F);

    hbn::script::ScriptUpdateSystem system(service);
    const hbn::script::ScriptSystemHandles handles =
        hbn::script::attachScriptSystems(world, system);
    REQUIRE(handles.update != 0);
    REQUIRE(handles.lateUpdate != 0);

    world.runFrame(1.0F / 60.0F);

    const entt::entity entity = world.lookup(id);
    REQUIRE(world.registry().valid(entity));
    const int handle = system.instanceHandle(entity);
    REQUIRE(handle > 0);
    int value = -1;
    REQUIRE(service.getStateInt(handle, "counter", value));
    CHECK(value == 1);

    hbn::script::detachScriptSystems(world, handles);
}

TEST_CASE("script ECS system marks missing script classes as failed") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));

    hbn::World world;
    const hbn::PersistentId id = world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::Script>(entity, makeScript("Missing.Script"));
    });
    world.endFrame(0.0F);

    hbn::script::ScriptUpdateSystem system(service);
    CHECK_FALSE(system.update(world, 1.0F / 60.0F, 1, false, &error));
    const entt::entity entity = world.lookup(id);
    REQUIRE(world.registry().valid(entity));
    CHECK(system.activeCount() == 0);
    CHECK_FALSE(system.lastError().empty());
}
TEST_CASE("script systems retry missing classes after a project load") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));

    hbn::World world;
    const hbn::PersistentId id = world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::Script>(entity, makeScript("CounterScript"));
    });
    world.endFrame(0.0F);

    hbn::script::ScriptUpdateSystem system(service);
    CHECK_FALSE(system.update(world, 1.0F / 60.0F, 1, false, &error));
    CHECK(system.activeCount() == 0);

    REQUIRE(service.loadProject(assembly, &error));
    REQUIRE(system.update(world, 1.0F / 60.0F, 2, false, &error));
    REQUIRE(system.activeCount() == 1);
    const entt::entity entity = world.lookup(id);
    REQUIRE(world.registry().valid(entity));
    int counter = -1;
    REQUIRE(service.getStateInt(system.instanceHandle(entity), "counter", counter));
    CHECK(counter == 1);
}
TEST_CASE("scene script properties seed managed State") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));

    hbn::World world;
    const hbn::PersistentId id = world.commands().create({}, [&world](const entt::entity entity) {
        hbn::Script script = makeScript("PropertyEchoScript");
        hbn::ScriptProperty speed;
        speed.name = "speed";
        speed.type = hbn::ScriptPropertyType::Float;
        speed.floatValue = 3.5F;
        script.properties.push_back(speed);

        hbn::ScriptProperty flag;
        flag.name = "flag";
        flag.type = hbn::ScriptPropertyType::Bool;
        flag.boolValue = true;
        script.properties.push_back(flag);

        hbn::ScriptProperty count;
        count.name = "count";
        count.type = hbn::ScriptPropertyType::Int;
        count.intValue = 4;
        script.properties.push_back(count);

        hbn::ScriptProperty tag;
        tag.name = "tag";
        tag.type = hbn::ScriptPropertyType::String;
        tag.stringValue = "ok";
        script.properties.push_back(tag);

        hbn::ScriptProperty vec;
        vec.name = "vec";
        vec.type = hbn::ScriptPropertyType::Vec3;
        vec.vec3Value = hbn::Vec3{1.0F, 2.0F, 3.0F};
        script.properties.push_back(vec);

        hbn::ScriptProperty asset;
        asset.name = "asset";
        asset.type = hbn::ScriptPropertyType::Guid;
        asset.guidValue.bytes = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
        script.properties.push_back(asset);

        world.registry().emplace<hbn::Script>(entity, script);
    });
    world.endFrame(0.0F);

    hbn::script::ScriptUpdateSystem system(service);
    REQUIRE(system.update(world, 1.0F / 60.0F, 1, false, &error));
    const entt::entity entity = world.lookup(id);
    REQUIRE(world.registry().valid(entity));
    const int handle = system.instanceHandle(entity);
    REQUIRE(handle > 0);

    int seen = -1;
    int scaled = -1;
    REQUIRE(service.getStateInt(handle, "speed_seen", seen));
    REQUIRE(service.getStateInt(handle, "speed_scaled", scaled));
    CHECK(seen == 1);
    CHECK(scaled == 7);
    for (const char* key : {"flag_ok", "count_ok", "tag_ok", "vec_ok", "guid_ok"}) {
        int value = -1;
        REQUIRE(service.getStateInt(handle, key, value));
        CHECK(value == 1);
    }

    const auto& stateComponent = world.registry().get<hbn::script::ScriptState>(entity);
    const auto stateBag = hbn::script::PropertyBag::deserialize(stateComponent.blob);
    REQUIRE(stateBag.has_value());
    double capturedSpeed = 0.0;
    bool capturedFlag = false;
    std::string capturedTag;
    hbn::script::PropertyVec3 capturedVec;
    std::string capturedAsset;
    REQUIRE(stateBag->getFloat("speed", capturedSpeed));
    REQUIRE(stateBag->getBool("flag", capturedFlag));
    REQUIRE(stateBag->getString("tag", capturedTag));
    REQUIRE(stateBag->getVec3("vec", capturedVec));
    REQUIRE(stateBag->getString("asset", capturedAsset));
    CHECK(capturedSpeed == doctest::Approx(3.5));
    CHECK(capturedFlag);
    CHECK(capturedTag == "ok");
    CHECK(capturedVec.x == 1.0F);
    CHECK(capturedVec.y == 2.0F);
    CHECK(capturedVec.z == 3.0F);
    CHECK(capturedAsset.size() == 32);
}
TEST_CASE("script state blob restores after system recreation") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));

    hbn::World world;
    const hbn::PersistentId id = world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::Script>(entity, makeScript("CounterScript"));
    });
    world.endFrame(0.0F);

    {
        hbn::script::ScriptUpdateSystem first(service);
        REQUIRE(first.update(world, 1.0F / 60.0F, 1, false, &error));
        const entt::entity entity = world.lookup(id);
        REQUIRE(world.registry().valid(entity));
        int counter = -1;
        REQUIRE(service.getStateInt(first.instanceHandle(entity), "counter", counter));
        CHECK(counter == 1);
        const auto& state = world.registry().get<hbn::script::ScriptState>(entity);
        REQUIRE_FALSE(state.blob.empty());
        const auto saved = hbn::script::PropertyBag::deserialize(state.blob);
        REQUIRE(saved.has_value());
        std::int64_t savedCounter = -1;
        REQUIRE(saved->getInt("counter", savedCounter));
        CHECK(savedCounter == 1);
    }

    hbn::script::ScriptUpdateSystem second(service);
    REQUIRE(second.update(world, 1.0F / 60.0F, 2, false, &error));
    const entt::entity entity = world.lookup(id);
    REQUIRE(world.registry().valid(entity));
    int counter = -1;
    REQUIRE(service.getStateInt(second.instanceHandle(entity), "counter", counter));
    MESSAGE("counter after restore+update " << counter);
    CHECK(counter == 2);
}
TEST_CASE("script behavior tree blackboard bridges the component") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::World world;
    const hbn::PersistentId entityId =
        world.commands().createWithId(hbn::PersistentId(77), {}, [](entt::entity) {});
    world.endFrame(0.0F);
    const entt::entity native = world.lookup(entityId);
    REQUIRE(world.registry().valid(native));
    world.registry().emplace<hbn::BehaviorTreeAgent>(native, hbn::BehaviorTreeAgent{});

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));
    service.setWorld(&world);
    const int handle = service.createInstance("Hobi.Scripting.TestScripts.BehaviorTreeProbeScript",
                                              entityId.value, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.update(1.0F / 60.0F, 1, false, &error));

    int set = 0;
    int get = 0;
    int status = -1;
    int enabled = 0;
    int disable = 0;
    int enabledAfter = 1;
    REQUIRE(service.getStateInt(handle, "bt_set", set));
    REQUIRE(service.getStateInt(handle, "bt_get", get));
    REQUIRE(service.getStateInt(handle, "bt_status", status));
    REQUIRE(service.getStateInt(handle, "bt_enabled", enabled));
    REQUIRE(service.getStateInt(handle, "bt_disable", disable));
    REQUIRE(service.getStateInt(handle, "bt_enabled_after", enabledAfter));
    CHECK(set == 1);
    CHECK(get == 1);
    CHECK(status == 0);
    CHECK(enabled == 1);
    CHECK(disable == 1);
    CHECK(enabledAfter == 0);

    const auto* agent = world.registry().try_get<hbn::BehaviorTreeAgent>(native);
    REQUIRE(agent != nullptr);
    CHECK_FALSE(agent->enabled);
    bool found = false;
    for (const hbn::BlackboardValue& value : agent->blackboard) {
        if (value.name == "probe") {
            found = value.type == hbn::BlackboardValueType::String && value.stringValue == "ok";
        }
    }
    CHECK(found);

    service.destroyInstance(handle);
    service.setWorld(nullptr);
    service.shutdown();
}

TEST_CASE("script behavior tree callbacks override component fallback") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::World world;
    const hbn::PersistentId entityId =
        world.commands().createWithId(hbn::PersistentId(78), {}, [](entt::entity) {});
    world.endFrame(0.0F);
    const entt::entity native = world.lookup(entityId);
    REQUIRE(world.registry().valid(native));
    world.registry().emplace<hbn::BehaviorTreeAgent>(native, hbn::BehaviorTreeAgent{});

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));
    service.setWorld(&world);

    bool setCalled = false;
    bool getCalled = false;
    bool enabled = true;
    hbn::script::ScriptBlackboardValue stored;
    service.setBehaviorTreeCallbacks(hbn::script::ScriptBehaviorTreeCallbacks{
        [&](hbn::PersistentId, std::string_view, const hbn::script::ScriptBlackboardValue& value) {
            setCalled = true;
            stored = value;
            return true;
        },
        [&](hbn::PersistentId, std::string_view, hbn::script::ScriptBlackboardValue& value) {
            getCalled = true;
            value = stored;
            return true;
        },
        [](hbn::PersistentId) { return true; }, [](hbn::PersistentId) { return true; },
        [&](hbn::PersistentId, bool value) {
            enabled = value;
            return true;
        },
        [&](hbn::PersistentId, bool& value) {
            value = enabled;
            return true;
        },
        [](hbn::PersistentId) { return 2; }});

    const int handle = service.createInstance("Hobi.Scripting.TestScripts.BehaviorTreeProbeScript",
                                              entityId.value, &error);
    REQUIRE(handle > 0);
    REQUIRE(service.update(1.0F / 60.0F, 1, false, &error));

    int set = 0;
    int get = 0;
    int status = -1;
    int enabledBefore = 0;
    int disable = 0;
    int enabledAfter = 1;
    REQUIRE(service.getStateInt(handle, "bt_set", set));
    REQUIRE(service.getStateInt(handle, "bt_get", get));
    REQUIRE(service.getStateInt(handle, "bt_status", status));
    REQUIRE(service.getStateInt(handle, "bt_enabled", enabledBefore));
    REQUIRE(service.getStateInt(handle, "bt_disable", disable));
    REQUIRE(service.getStateInt(handle, "bt_enabled_after", enabledAfter));
    CHECK(set == 1);
    CHECK(get == 1);
    CHECK(status == 2);
    CHECK(enabledBefore == 1);
    CHECK(disable == 1);
    CHECK(enabledAfter == 0);
    CHECK(setCalled);
    CHECK(getCalled);
    CHECK_FALSE(enabled);
    CHECK(stored.type == hbn::script::ScriptBlackboardType::String);
    CHECK(stored.stringValue == "ok");

    service.destroyInstance(handle);
    service.setWorld(nullptr);
    service.shutdown();
}

TEST_CASE("script nav advanced api bridges callbacks and fallback") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::World world;
    const hbn::PersistentId entityId =
        world.commands().createWithId(hbn::PersistentId(79), {}, [](entt::entity) {});
    world.endFrame(0.0F);
    const entt::entity native = world.lookup(entityId);
    REQUIRE(world.registry().valid(native));
    world.registry().emplace<hbn::LocalTransform>(native, hbn::LocalTransform{});

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));
    service.setWorld(&world);
    service.setNavCallbacks(hbn::script::ScriptNavCallbacks{
        [](hbn::Vec3, float, hbn::Vec3& sampled) {
            sampled = {7.0F, 8.0F, 9.0F};
            return true;
        },
        [](hbn::PersistentId) { return true; }, [](hbn::PersistentId, hbn::Vec3) { return true; }});
    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.NavProbeScript", entityId.value, &error);
    REQUIRE(handle > 0);
    int sample = 0;
    int sampleX = 0;
    int pending = 0;
    int warp = 0;
    REQUIRE(service.getStateInt(handle, "nav_sample", sample));
    REQUIRE(service.getStateInt(handle, "nav_sample_x", sampleX));
    REQUIRE(service.getStateInt(handle, "nav_pending", pending));
    REQUIRE(service.getStateInt(handle, "nav_warp", warp));
    CHECK(sample == 1);
    CHECK(sampleX == 700);
    CHECK(pending == 1);
    CHECK(warp == 1);
    service.destroyInstance(handle);

    service.setNavCallbacks({});
    const hbn::PersistentId fallbackId =
        world.commands().createWithId(hbn::PersistentId(80), {}, [](entt::entity) {});
    world.endFrame(0.0F);
    const entt::entity fallbackEntity = world.lookup(fallbackId);
    REQUIRE(world.registry().valid(fallbackEntity));
    world.registry().emplace<hbn::LocalTransform>(fallbackEntity, hbn::LocalTransform{});
    const int fallbackHandle = service.createInstance("Hobi.Scripting.TestScripts.NavProbeScript",
                                                      fallbackId.value, &error);
    REQUIRE(fallbackHandle > 0);
    REQUIRE(service.getStateInt(fallbackHandle, "nav_sample", sample));
    REQUIRE(service.getStateInt(fallbackHandle, "nav_pending", pending));
    REQUIRE(service.getStateInt(fallbackHandle, "nav_warp", warp));
    CHECK(sample == 0);
    CHECK(pending == 0);
    CHECK(warp == 1);
    const hbn::LocalTransform& transform =
        world.registry().get<hbn::LocalTransform>(fallbackEntity);
    CHECK(transform.position.x == 4.0F);
    CHECK(transform.position.y == 5.0F);
    CHECK(transform.position.z == 6.0F);

    service.destroyInstance(fallbackHandle);
    service.setWorld(nullptr);
    service.shutdown();
}

TEST_CASE("script custom behavior tree node dispatches to the script behaviour") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::World world;
    const hbn::PersistentId entityId =
        world.commands().createWithId(hbn::PersistentId(81), {}, [](entt::entity) {});
    world.endFrame(0.0F);

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));
    service.setWorld(&world);
    const int handle = service.createInstance("Hobi.Scripting.TestScripts.CustomNodeScript",
                                              entityId.value, &error);
    REQUIRE(handle > 0);
    CHECK(service.invokeBehaviorTreeNode(entityId, "CustomNode") == 2);
    CHECK(service.invokeBehaviorTreeNode(entityId, "OtherNode") == 3);
    CHECK(service.invokeBehaviorTreeNode(hbn::PersistentId(9999), "CustomNode") == 3);

    service.destroyInstance(handle);
    service.setWorld(nullptr);
    service.shutdown();
}
