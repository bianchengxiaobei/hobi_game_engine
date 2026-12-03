#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <hbn/scene/ai_components.hpp>
#include <hbn/scene/components.hpp>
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

TEST_CASE("script host ABI contract is v8 and rejects old managed versions") {
    using hbn::script::detail::HostApiV1;
    using hbn::script::detail::isManagedScriptHostAbiCompatible;
    using hbn::script::detail::ManagedFunctions;

    static_assert(hbn::script::detail::kScriptHostAbiVersion == 8);
    static_assert(sizeof(void*) == 8);
    static_assert(sizeof(HostApiV1) == 720);
    static_assert(offsetof(HostApiV1, abiVersion) == 432);
    static_assert(offsetof(HostApiV1, navSamplePosition) == 408);
    static_assert(offsetof(HostApiV1, physics2DRaycast) == 440);
    static_assert(offsetof(HostApiV1, physics2DVehicle) == 592);
    static_assert(offsetof(HostApiV1, createEntity) == 600);
    static_assert(offsetof(HostApiV1, prefabInstantiate) == 712);

    ManagedFunctions functions;
    CHECK_FALSE(isManagedScriptHostAbiCompatible(functions));
    functions.getAbiVersion = []() -> std::uint32_t { return 7; };
    CHECK_FALSE(isManagedScriptHostAbiCompatible(functions));
    functions.getAbiVersion = []() -> std::uint32_t { return 8; };
    CHECK(isManagedScriptHostAbiCompatible(functions));
}

TEST_CASE("script host loads a managed project and runs lifecycle") {
    const std::vector<std::byte> assembly = testAssembly();
    REQUIRE_FALSE(assembly.empty());

    hbn::script::ScriptService service;
    std::string error;
    REQUIRE(service.initialize(config(), &error));
    REQUIRE(service.loadProject(assembly, &error));
    CHECK(service.typeCount() == 25);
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
            rayIgnore = ignore;
            if (!raycastFound) {
                return false;
            }
            hit.target = hbn::PersistentId(88);
            hit.point = {2.5F, -1.25F};
            hit.normal = {0.0F, 1.0F};
            hit.distance = 3.5F;
            return true;
        });

    struct ApplyCall {
        hbn::PersistentId target;
        hbn::script::ScriptPhysics2DOperation operation;
        hbn::Vec2 value;
    };
    std::vector<ApplyCall> applyCalls;
    service.setPhysics2DApplyCallback(
        [&applyCalls](const hbn::PersistentId target,
                      const hbn::script::ScriptPhysics2DOperation operation,
                      const hbn::Vec2 value) {
            applyCalls.push_back({target, operation, value});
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
    int force = 0;
    int impulse = 0;
    int setLinear = 0;
    int linearX = -1;
    int linearY = -1;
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
    REQUIRE(service.getStateInt(handle, "physics2d_force", force));
    REQUIRE(service.getStateInt(handle, "physics2d_impulse", impulse));
    REQUIRE(service.getStateInt(handle, "physics2d_set_linear", setLinear));
    REQUIRE(service.getStateInt(handle, "physics2d_linear_x", linearX));
    REQUIRE(service.getStateInt(handle, "physics2d_linear_y", linearY));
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
    CHECK(force == 1);
    CHECK(impulse == 1);
    CHECK(setLinear == 1);
    CHECK(linearX == 750);
    CHECK(linearY == -250);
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

    REQUIRE(applyCalls.size() == 3);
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
    CHECK(readCalls == 1);

    REQUIRE(jointCalls.size() == 5);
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
    CHECK(jointCalls[2].operation == hbn::script::ScriptPhysics2DJointOperation::Destroy);
    CHECK(jointCalls[3].joint == hbn::PersistentId(92));
    CHECK(jointCalls[3].operation == hbn::script::ScriptPhysics2DJointOperation::Create);
    CHECK(jointCalls[3].settings.type == hbn::script::ScriptPhysics2DJointType::Wheel);
    CHECK(jointCalls[3].settings.axis.y == doctest::Approx(1.0F));
    CHECK(jointCalls[3].settings.enableMotor);
    CHECK(jointCalls[3].settings.motorSpeed == doctest::Approx(2.0F));
    CHECK(jointCalls[3].settings.maxMotorForce == doctest::Approx(100.0F));
    CHECK(jointCalls[3].settings.frequency == doctest::Approx(1.5F));
    CHECK(jointCalls[3].settings.damping == doctest::Approx(0.5F));
    CHECK(jointCalls[4].joint == hbn::PersistentId(92));
    CHECK(jointCalls[4].operation == hbn::script::ScriptPhysics2DJointOperation::Destroy);
    CHECK(contactCountCalls == 1);
    CHECK(contactCalls == 1);

    raycastFound = false;
    REQUIRE(service.update(0.0F, 2, false, &error));
    REQUIRE(service.getStateInt(handle, "physics2d_ray", rayResult));
    REQUIRE(service.getStateInt(handle, "physics2d_target", target));
    CHECK(rayResult == 0);
    CHECK(target == -1);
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
    CHECK(service.typeCount() == 25);
    int value = -1;
    REQUIRE(service.getStateInt(handle, "counter", value));
    CHECK(value == 3);
    REQUIRE(service.update(1.0F / 60.0F, 4, false, &error));
    REQUIRE(service.getStateInt(handle, "counter", value));
    CHECK(value == 4);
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
    CHECK(service.typeCount() == 25);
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
    CHECK(service.typeCount() == 25);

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
    const int handle =
        service.createInstance("Hobi.Scripting.TestScripts.EntityCreateProbeScript", 0, &error);
    REQUIRE(handle > 0);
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
