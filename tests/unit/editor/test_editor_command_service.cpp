#include <hbn/editor/editor_command_service.hpp>
#include <hbn/editor/editor_scene_document.hpp>

#include <hbn/scene/components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#include <doctest/doctest.h>

#include <string>
#include <string_view>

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

std::string idArgs(const hbn::PersistentId id) { return "\"" + std::to_string(id.value) + "\""; }

bool contains(const std::string& text, const std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

struct Callbacks {
    int before = 0;
    int after = 0;
};

hbn::editor::CommandContext makeContext(hbn::editor::SceneDocument& document,
                                        Callbacks& callbacks) {
    hbn::editor::CommandContext context;
    context.world = &document.world();
    context.settings = &document.settings();
    context.beforeMutation = [&callbacks] { ++callbacks.before; };
    context.afterMutation = [&callbacks] { ++callbacks.after; };
    return context;
}

} // namespace

TEST_CASE("editor command service exposes schema") {
    hbn::editor::EditorCommandService service;
    const std::string schema = service.schemaJson();
    CHECK(contains(schema, "\"entity.create\""));
    CHECK(contains(schema, "\"component.set\""));
    CHECK(contains(schema, "\"LocalTransform\""));
    CHECK(contains(schema, "\"writes\":true"));

    const hbn::editor::CommandResult commandSchema = service.execute("schema", "", {});
    CHECK(commandSchema.ok);
    CHECK(commandSchema.json == schema);

    const hbn::editor::CommandResult componentSchema =
        service.execute("component.schema", R"({"type":"LocalTransform"})", {});
    CHECK(componentSchema.ok);
    CHECK(contains(componentSchema.json, "\"position\""));
    CHECK(contains(componentSchema.json, "\"supported\":true"));

    const hbn::editor::CommandResult unknown =
        service.execute("component.schema", R"({"type":"Nope"})", {});
    CHECK_FALSE(unknown.ok);
    CHECK(unknown.errorCode == "unknown_component");
}

TEST_CASE("editor command service creates and edits entities") {
    hbn::editor::SceneDocument document;
    document.createNew();
    Callbacks callbacks;
    const hbn::editor::CommandContext context = makeContext(document, callbacks);
    hbn::editor::EditorCommandService service;

    const hbn::PersistentId scene = findEntityId(document.world(), "Scene");
    const hbn::PersistentId player = findEntityId(document.world(), "Player");
    REQUIRE(scene.valid());
    REQUIRE(player.valid());

    const std::string createArgs = "{\"name\":\"Cube\",\"parent\":" + idArgs(scene) +
                                   ",\"position\":[1,2,3],\"components\":{\"Camera\":{},"
                                   "\"LocalTransform\":{\"scale\":[2,2,2]}}}";
    const hbn::editor::CommandResult created =
        service.execute("entity.create", createArgs, context);
    REQUIRE_MESSAGE(created.ok, created.error);
    CHECK(callbacks.before == 1);
    CHECK(callbacks.after == 1);

    const hbn::PersistentId cube = findEntityId(document.world(), "Cube");
    REQUIRE(cube.valid());
    const entt::entity cubeEntity = document.world().lookup(cube);
    REQUIRE((cubeEntity != entt::null));

    const auto* parent = document.world().registry().try_get<hbn::Parent>(cubeEntity);
    REQUIRE(parent != nullptr);
    CHECK(parent->value == document.world().lookup(scene));
    CHECK((document.world().registry().try_get<hbn::Camera>(cubeEntity) != nullptr));

    const auto* transform = document.world().registry().try_get<hbn::LocalTransform>(cubeEntity);
    REQUIRE(transform != nullptr);
    CHECK(transform->position == (hbn::Vec3{1.0F, 2.0F, 3.0F}));
    CHECK(transform->scale == (hbn::Vec3{2.0F, 2.0F, 2.0F}));

    const hbn::editor::CommandResult described =
        service.execute("entity.get", "{\"id\":" + idArgs(cube) + "}", context);
    REQUIRE_MESSAGE(described.ok, described.error);
    CHECK(contains(described.json, "\"Cube\""));
    CHECK(contains(described.json, "\"LocalTransform\""));
    CHECK(contains(described.json, "\"Camera\""));
    CHECK(callbacks.before == 1);
    CHECK(callbacks.after == 1);

    const hbn::editor::CommandResult listed =
        service.execute("entity.list", R"({"filter":"cub"})", context);
    REQUIRE_MESSAGE(listed.ok, listed.error);
    CHECK(contains(listed.json, "Cube"));
    CHECK_FALSE(contains(listed.json, "Player"));

    const hbn::editor::CommandResult renamed = service.execute(
        "entity.rename", "{\"id\":" + idArgs(cube) + ",\"name\":\"Crate\"}", context);
    REQUIRE_MESSAGE(renamed.ok, renamed.error);
    CHECK(findEntityId(document.world(), "Crate") == cube);

    const hbn::editor::CommandResult moved = service.execute(
        "entity.transform", "{\"id\":" + idArgs(cube) + ",\"position\":[4,5,6],\"scale\":[3,3,3]}",
        context);
    REQUIRE_MESSAGE(moved.ok, moved.error);
    transform = document.world().registry().try_get<hbn::LocalTransform>(cubeEntity);
    REQUIRE(transform != nullptr);
    CHECK(transform->position == (hbn::Vec3{4.0F, 5.0F, 6.0F}));
    CHECK(transform->scale == (hbn::Vec3{3.0F, 3.0F, 3.0F}));

    const hbn::editor::CommandResult disabled = service.execute(
        "entity.enable", "{\"id\":" + idArgs(cube) + ",\"enabled\":false}", context);
    REQUIRE_MESSAGE(disabled.ok, disabled.error);
    CHECK((document.world().registry().try_get<hbn::Disabled>(cubeEntity) != nullptr));

    const hbn::editor::CommandResult enabled =
        service.execute("entity.enable", "{\"id\":" + idArgs(cube) + ",\"enabled\":true}", context);
    REQUIRE_MESSAGE(enabled.ok, enabled.error);
    CHECK((document.world().registry().try_get<hbn::Disabled>(cubeEntity) == nullptr));

    CHECK(callbacks.before == 5);
    CHECK(callbacks.after == 5);
}

TEST_CASE("editor command service handles component commands") {
    hbn::editor::SceneDocument document;
    document.createNew();
    Callbacks callbacks;
    const hbn::editor::CommandContext context = makeContext(document, callbacks);
    hbn::editor::EditorCommandService service;

    const hbn::PersistentId player = findEntityId(document.world(), "Player");
    REQUIRE(player.valid());
    const entt::entity playerEntity = document.world().lookup(player);
    REQUIRE((playerEntity != entt::null));

    const hbn::editor::CommandResult added = service.execute(
        "component.add",
        "{\"entity\":" + idArgs(player) + ",\"type\":\"Layer\",\"values\":{\"layer\":7}}", context);
    REQUIRE_MESSAGE(added.ok, added.error);
    const auto* layer = document.world().registry().try_get<hbn::Layer>(playerEntity);
    REQUIRE(layer != nullptr);
    CHECK(layer->value == 7U);

    const hbn::editor::CommandResult got = service.execute(
        "component.get", "{\"entity\":" + idArgs(player) + ",\"type\":\"Layer\"}", context);
    REQUIRE_MESSAGE(got.ok, got.error);
    CHECK(contains(got.json, "\"layer\":7"));

    const hbn::editor::CommandResult listed =
        service.execute("component.list", "{\"entity\":" + idArgs(player) + "}", context);
    REQUIRE_MESSAGE(listed.ok, listed.error);
    CHECK(contains(listed.json, "\"Name\""));
    CHECK(contains(listed.json, "\"Layer\""));
    CHECK(contains(listed.json, "\"LocalTransform\""));

    const hbn::editor::CommandResult existing = service.execute(
        "component.add", "{\"entity\":" + idArgs(player) + ",\"type\":\"Layer\"}", context);
    CHECK_FALSE(existing.ok);
    CHECK(existing.errorCode == "component_exists");

    const hbn::editor::CommandResult cameraAdded = service.execute(
        "component.add", "{\"entity\":" + idArgs(player) + ",\"type\":\"Camera\"}", context);
    REQUIRE_MESSAGE(cameraAdded.ok, cameraAdded.error);
    CHECK((document.world().registry().try_get<hbn::Camera>(playerEntity) != nullptr));

    const hbn::editor::CommandResult cameraGet = service.execute(
        "component.get", "{\"entity\":" + idArgs(player) + ",\"type\":\"Camera\"}", context);
    REQUIRE_MESSAGE(cameraGet.ok, cameraGet.error);
    CHECK(contains(cameraGet.json, "\"projection\""));

    const hbn::editor::CommandResult cameraSet = service.execute(
        "component.set",
        "{\"entity\":" + idArgs(player) + ",\"type\":\"Camera\",\"values\":{\"priority\":5}}",
        context);
    REQUIRE_MESSAGE(cameraSet.ok, cameraSet.error);
    const auto* camera = document.world().registry().try_get<hbn::Camera>(playerEntity);
    REQUIRE(camera != nullptr);
    CHECK(camera->priority == 5);

    const hbn::editor::CommandResult setTransform =
        service.execute("component.set",
                        "{\"entity\":" + idArgs(player) +
                            ",\"type\":\"LocalTransform\",\"values\":{\"position\":[9,8,7]}}",
                        context);
    REQUIRE_MESSAGE(setTransform.ok, setTransform.error);
    const auto* transform = document.world().registry().try_get<hbn::LocalTransform>(playerEntity);
    REQUIRE(transform != nullptr);
    CHECK(transform->position == (hbn::Vec3{9.0F, 8.0F, 7.0F}));
    CHECK(transform->scale == (hbn::Vec3{1.0F, 1.0F, 1.0F}));

    const hbn::editor::CommandResult unknownField = service.execute(
        "component.set",
        "{\"entity\":" + idArgs(player) + ",\"type\":\"LocalTransform\",\"values\":{\"bogus\":1}}",
        context);
    CHECK_FALSE(unknownField.ok);
    CHECK(unknownField.errorCode == "unknown_field");
    CHECK(transform->position == (hbn::Vec3{9.0F, 8.0F, 7.0F}));

    const hbn::editor::CommandResult removed = service.execute(
        "component.remove", "{\"entity\":" + idArgs(player) + ",\"type\":\"Camera\"}", context);
    REQUIRE_MESSAGE(removed.ok, removed.error);
    CHECK((document.world().registry().try_get<hbn::Camera>(playerEntity) == nullptr));

    const hbn::editor::CommandResult removedAgain = service.execute(
        "component.remove", "{\"entity\":" + idArgs(player) + ",\"type\":\"Camera\"}", context);
    CHECK_FALSE(removedAgain.ok);
    CHECK(removedAgain.errorCode == "not_found");

    CHECK(callbacks.before == 5);
    CHECK(callbacks.after == 5);
}

TEST_CASE("editor command service round-trips first batch component codecs") {
    hbn::editor::SceneDocument document;
    document.createNew();
    Callbacks callbacks;
    const hbn::editor::CommandContext context = makeContext(document, callbacks);
    hbn::editor::EditorCommandService service;

    const hbn::PersistentId player = findEntityId(document.world(), "Player");
    REQUIRE(player.valid());
    const std::string assetGuid = "00112233445566778899aabbccddeeff";
    const auto args = [player](const std::string_view type, const std::string_view values) {
        return "{\"entity\":" + idArgs(player) + ",\"type\":\"" + std::string(type) +
               "\",\"values\":" + std::string(values) + "}";
    };

    const auto add = [&](const std::string_view type, const std::string_view values) {
        return service.execute("component.add", args(type, values), context);
    };
    const auto get = [&](const std::string_view type) {
        return service.execute(
            "component.get",
            "{\"entity\":" + idArgs(player) + ",\"type\":\"" + std::string(type) + "\"}", context);
    };

    const hbn::editor::CommandResult camera = add(
        "Camera",
        R"({"projection":"orthographic","yfovDegrees":45,"nearClip":0.2,"farClip":500,"clearColor":[0.1,0.2,0.3,1],"cullingMask":7,"priority":2})");
    REQUIRE_MESSAGE(camera.ok, camera.error);
    const hbn::editor::CommandResult cameraGet = get("Camera");
    REQUIRE_MESSAGE(cameraGet.ok, cameraGet.error);
    CHECK(contains(cameraGet.json, "\"orthographic\""));

    const hbn::editor::CommandResult light = add(
        "Light",
        R"({"type":"spot","color":[1,0.5,0.25],"intensity":3,"range":20,"innerConeDegrees":10,"outerConeDegrees":30,"castShadows":true,"lightLayerMask":255})");
    REQUIRE_MESSAGE(light.ok, light.error);
    CHECK(contains(get("Light").json, "\"spot\""));

    const hbn::editor::CommandResult mesh =
        add("MeshRenderer", "{\"mesh\":\"" + assetGuid + "\",\"materials\":[\"" + assetGuid +
                                "\"],\"submeshMaterials\":[0,1],\"castShadows\":false,"
                                "\"sortingLayer\":2,\"sortingOrder\":3,\"lightLayerMask\":15}");
    REQUIRE_MESSAGE(mesh.ok, mesh.error);
    const hbn::editor::CommandResult meshGet = get("MeshRenderer");
    REQUIRE_MESSAGE(meshGet.ok, meshGet.error);
    CHECK(contains(meshGet.json, assetGuid));

    const hbn::editor::CommandResult sprite = add(
        "SpriteRenderer",
        R"({"sprite":"00112233445566778899aabbccddeeff","color":[1,1,1,1],"flipX":true,"alphaClip":true,"alphaCutoff":0.25,"size":[2,3],"drawMode":"sliced","tileMode":"adaptive","sortPoint":"pivot"})");
    REQUIRE_MESSAGE(sprite.ok, sprite.error);
    CHECK(contains(get("SpriteRenderer").json, "\"sliced\""));

    const hbn::editor::CommandResult body =
        add("RigidBody", R"({"type":"kinematic","mass":2,"useGravity":false})");
    REQUIRE_MESSAGE(body.ok, body.error);
    CHECK(contains(get("RigidBody").json, "\"kinematic\""));

    const hbn::editor::CommandResult collider =
        add("Collider", R"({"shape":"sphere","size":[1,1,1],"friction":0.5,"restitution":0.2})");
    REQUIRE_MESSAGE(collider.ok, collider.error);
    CHECK(contains(get("Collider").json, "\"sphere\""));

    const hbn::editor::CommandResult controller = add(
        "CharacterController",
        R"({"radius":0.5,"height":2,"mass":80,"maxStrength":100,"maxSlopeAngle":45,"mask":1,"useGravity":true})");
    REQUIRE_MESSAGE(controller.ok, controller.error);
    CHECK(contains(get("CharacterController").json, "\"maxSlopeAngle\""));

    const std::string scriptValues = "{\"className\":\"Spin\",\"enabled\":true,\"properties\":["
                                     "{\"name\":\"speed\",\"type\":\"float\",\"value\":2.5},"
                                     "{\"name\":\"axis\",\"type\":\"vec3\",\"value\":[0,1,0]},"
                                     "{\"name\":\"target\",\"type\":\"guid\",\"value\":\"" +
                                     assetGuid + "\"}]}";
    const hbn::editor::CommandResult script = add("Script", scriptValues);
    REQUIRE_MESSAGE(script.ok, script.error);
    const hbn::editor::CommandResult scriptGet = get("Script");
    REQUIRE_MESSAGE(scriptGet.ok, scriptGet.error);
    CHECK(contains(scriptGet.json, "\"Spin\""));
    CHECK(contains(scriptGet.json, "\"properties\""));

    const hbn::editor::CommandResult audio =
        add("AudioSource",
            "{\"clip\":\"" + assetGuid +
                "\",\"bus\":\"music\",\"volume\":0.5,\"pitch\":1.2,\"loop\":true,\"playOnAwake\":"
                "false,\"spatial\":true,\"minDistance\":2,\"maxDistance\":100}");
    REQUIRE_MESSAGE(audio.ok, audio.error);
    CHECK(contains(get("AudioSource").json, "\"music\""));

    const hbn::editor::CommandResult animation =
        add("AnimationPlayer", "{\"clips\":[\"" + assetGuid +
                                   "\"],\"clipIndex\":0,\"speed\":2,\"time\":0.5,\"playing\":true,"
                                   "\"loop\":true,\"applyRootMotion\":true}");
    REQUIRE_MESSAGE(animation.ok, animation.error);
    const hbn::editor::CommandResult animationGet = get("AnimationPlayer");
    REQUIRE_MESSAGE(animationGet.ok, animationGet.error);
    CHECK(contains(animationGet.json, "\"loop\":true"));

#if defined(HBN_EDITOR_HAS_VFX)
    const hbn::editor::CommandResult vfx = add(
        "VfxEmitter",
        R"({"assetPath":"Assets/fx.vfx","emissionRate":12,"lifetime":2,"startSpeed":3,"size":0.2,"color":[1,0.5,0.25,1],"playing":true})");
    REQUIRE_MESSAGE(vfx.ok, vfx.error);
    CHECK(contains(get("VfxEmitter").json, "\"Assets/fx.vfx\""));
#endif

    const hbn::editor::CommandResult missingAsset = service.execute(
        "component.set", args("MeshRenderer", R"({"mesh":"Assets/missing.gltf#mesh"})"), context);
    CHECK_FALSE(missingAsset.ok);
    CHECK(missingAsset.errorCode == "asset_service_unavailable");

    const hbn::editor::CommandResult invalidEnum =
        service.execute("component.set", args("Camera", R"({"projection":"wat"})"), context);
    CHECK_FALSE(invalidEnum.ok);
    CHECK(invalidEnum.errorCode == "invalid_argument");

    const hbn::editor::CommandResult invalidRange =
        service.execute("component.set", args("AudioSource", R"({"volume":-1})"), context);
    CHECK_FALSE(invalidRange.ok);
    CHECK(invalidRange.errorCode == "invalid_argument");
}

TEST_CASE("editor command service round-trips extended component codecs") {
    hbn::editor::SceneDocument document;
    document.createNew();
    Callbacks callbacks;
    const hbn::editor::CommandContext context = makeContext(document, callbacks);
    hbn::editor::EditorCommandService service;

    const hbn::PersistentId player = findEntityId(document.world(), "Player");
    REQUIRE(player.valid());
    const auto schema =
        service.execute("component.schema", R"({"type":"TimelinePlayerConfig"})", context);
    REQUIRE_MESSAGE(schema.ok, schema.error);
    CHECK(contains(schema.json, "\"bindings\""));
    CHECK(contains(schema.json, "\"startTime\""));
    const std::string assetGuid = "00112233445566778899aabbccddeeff";
    const auto args = [player](const std::string_view type, const std::string_view values) {
        return "{\"entity\":" + idArgs(player) + ",\"type\":\"" + std::string(type) +
               "\",\"values\":" + std::string(values) + "}";
    };
    const auto add = [&](const std::string_view type, const std::string_view values) {
        return service.execute("component.add", args(type, values), context);
    };
    const auto get = [&](const std::string_view type) {
        return service.execute(
            "component.get",
            "{\"entity\":" + idArgs(player) + ",\"type\":\"" + std::string(type) + "\"}", context);
    };

    const hbn::editor::CommandResult prefab =
        add("PrefabSource", "{\"guid\":\"" + assetGuid + "\",\"sourceId\":\"" +
                                std::to_string(player.value) + "\",\"root\":true}");
    REQUIRE_MESSAGE(prefab.ok, prefab.error);
    CHECK(contains(get("PrefabSource").json, "\"root\":true"));

    const hbn::editor::CommandResult listener = add("AudioListener", R"({"enabled":false})");
    REQUIRE_MESSAGE(listener.ok, listener.error);
    CHECK(contains(get("AudioListener").json, "\"enabled\":false"));

    const hbn::editor::CommandResult reverb = add(
        "AudioReverbZone",
        R"({"halfExtents":[2,3,4],"preset":"hall","priority":2,"transitionSeconds":0.2,"enabled":true})");
    REQUIRE_MESSAGE(reverb.ok, reverb.error);
    CHECK(contains(get("AudioReverbZone").json, "\"hall\""));

    const hbn::editor::CommandResult audio = add(
        "AudioSource",
        R"({"clip":"00112233445566778899aabbccddeeff","priority":3,"rolloff":"linear","occlusionEnabled":true,"occlusionGain":0.25,"occlusionLowPassGain":0.5,"occlusionLowPassGainHighFrequency":0.75})");
    REQUIRE_MESSAGE(audio.ok, audio.error);
    CHECK(contains(get("AudioSource").json, "\"linear\""));

    const hbn::editor::CommandResult animation =
        add("AnimationPlayer",
            "{\"clips\":[\"" + assetGuid +
                "\"],\"layers\":[{\"clipIndex\":0,\"weight\":0.5,\"boneMask\":[1,0]}],"
                "\"fadeDuration\":0.2,\"fadeMode\":\"fixedDuration\","
                "\"sequenceMode\":\"once\",\"applyRootMotion\":true}");
    REQUIRE_MESSAGE(animation.ok, animation.error);
    const hbn::editor::CommandResult animationGet = get("AnimationPlayer");
    REQUIRE_MESSAGE(animationGet.ok, animationGet.error);
    CHECK(contains(animationGet.json, "\"fixedDuration\""));
    CHECK(contains(animationGet.json, "\"once\""));
    CHECK(contains(animationGet.json, "\"boneMask\""));

    const hbn::editor::CommandResult blend = add(
        "AnimationBlendTree",
        R"({"enabled":true,"mode":"directional2D","parameterX":0.5,"parameterY":0.25,"samples":[{"clipIndex":0,"x":0,"y":1}]})");
    REQUIRE_MESSAGE(blend.ok, blend.error);
    CHECK(contains(get("AnimationBlendTree").json, "\"directional2D\""));

    const hbn::editor::CommandResult lod = add(
        "AnimationLOD",
        R"({"enabled":true,"fullRateDistance":10,"halfRateDistance":20,"lowRateDistance":40,"cullDistance":80,"maxUpdateStride":3})");
    REQUIRE_MESSAGE(lod.ok, lod.error);
    CHECK(contains(get("AnimationLOD").json, "\"maxUpdateStride\":3"));

    const hbn::editor::CommandResult rig =
        add("AnimationRig",
            R"({"bones":[{"role":"hips","bone":"Hips"},{"role":"head","bone":"Head"}]})");
    REQUIRE_MESSAGE(rig.ok, rig.error);
    CHECK(contains(get("AnimationRig").json, "\"head\""));

    const hbn::editor::CommandResult foot =
        add("AnimationFootIK",
            "{\"enabled\":true,\"left\":{\"space\":\"entity\",\"entity\":\"" +
                std::to_string(player.value) +
                "\",\"position\":[0,0,0],\"positionWeight\":0.5},\"right\":{\"space\":\"world\","
                "\"position\":[1,0,0]},\"useGroundQuery\":false,\"groundLayerMask\":3,"
                "\"maxStepHeight\":0.4,\"footOffset\":0.1,\"hipOffset\":0.2,\"weight\":0.75}");
    REQUIRE_MESSAGE(foot.ok, foot.error);
    CHECK(contains(get("AnimationFootIK").json, "\"maxStepHeight\""));

    const hbn::editor::CommandResult hand =
        add("AnimationHandIK", "{\"enabled\":true,\"left\":{\"space\":\"entity\",\"entity\":\"" +
                                   std::to_string(player.value) + "\"},\"weight\":0.5}");
    REQUIRE_MESSAGE(hand.ok, hand.error);
    CHECK(contains(get("AnimationHandIK").json, "\"left\""));

    const hbn::editor::CommandResult lookAt = add(
        "AnimationLookAtIK",
        R"({"enabled":true,"target":{"space":"world","position":[1,2,3]},"bodyWeight":0.2,"headWeight":0.8,"eyesWeight":0.1,"clampWeight":0.5,"maxYawDegrees":90,"maxPitchDegrees":60})");
    REQUIRE_MESSAGE(lookAt.ok, lookAt.error);
    CHECK(contains(get("AnimationLookAtIK").json, "\"headWeight\""));

    const hbn::editor::CommandResult morph =
        add("MorphWeights", R"({"weights":[0.25,0.75],"targetNames":["Smile","Blink"]})");
    REQUIRE_MESSAGE(morph.ok, morph.error);
    CHECK(contains(get("MorphWeights").json, "\"Blink\""));

    const hbn::editor::CommandResult nav = add(
        "NavAgent",
        R"({"agentType":2,"radius":0.5,"height":2,"speed":4,"acceleration":9,"angularSpeed":180,"stoppingDistance":0.25,"areaMask":7,"avoidance":"crowd","destination":[1,2,3],"destinationSet":true})");
    REQUIRE_MESSAGE(nav.ok, nav.error);
    CHECK(contains(get("NavAgent").json, "\"crowd\""));

    const hbn::editor::CommandResult volume = add(
        "NavMeshVolume",
        R"({"center":[0,1,0],"extents":[8,4,8],"agentType":1,"area":2,"includeLayers":3,"excludeLayers":4,"source":"render","enabled":true})");
    REQUIRE_MESSAGE(volume.ok, volume.error);
    CHECK(contains(get("NavMeshVolume").json, "\"render\""));

    const hbn::editor::CommandResult behavior =
        add("BehaviorTreeAgent",
            "{\"asset\":\"" + assetGuid +
                "\",\"tickInterval\":0.2,\"enabled\":true,\"blackboard\":[{\"name\":\"state\","
                "\"type\":\"int\",\"value\":3}]}");
    REQUIRE_MESSAGE(behavior.ok, behavior.error);
    CHECK(contains(get("BehaviorTreeAgent").json, "\"state\""));

    const hbn::editor::CommandResult timeline =
        add("TimelinePlayerConfig", "{\"asset\":\"" + assetGuid +
                                        "\",\"loop\":true,\"speed\":2,\"bindings\":[\"" +
                                        std::to_string(player.value) + "\"],\"startTime\":1.5}");
    REQUIRE_MESSAGE(timeline.ok, timeline.error);
    const hbn::editor::CommandResult timelineGet = get("TimelinePlayerConfig");
    REQUIRE_MESSAGE(timelineGet.ok, timelineGet.error);
    CHECK(contains(timelineGet.json, "\"bindings\""));
    CHECK(contains(timelineGet.json, "\"startTime\":1.5"));

    const hbn::editor::CommandResult video = add(
        "VideoPlayer",
        R"({"assetPath":"video/intro.webm","playOnAwake":false,"paused":true,"loop":true,"muted":true,"muteEmbeddedAudio":true,"volume":0.5,"playbackSpeed":1.5,"renderMode":"fullscreen","aspectMode":"cover","surfaceSize":[2,1],"doubleSided":true,"receiveScenePostProcess":false,"subtitlePath":"video/intro.vtt","subtitlesEnabled":false,"sortingLayer":1,"sortingOrder":2,"rendererPriority":3})");
    REQUIRE_MESSAGE(video.ok, video.error);
    CHECK(contains(get("VideoPlayer").json, "\"fullscreen\""));
    CHECK(contains(get("VideoPlayer").json, "\"cover\""));

#if defined(HBN_EDITOR_HAS_VFX)
    const hbn::editor::CommandResult vfx = add(
        "VfxEmitter",
        R"({"name":"spark","assetPath":"Assets/fx.vfx","emissionRate":12,"lifetime":2,"startSpeed":3,"gravity":[0,-5,0],"size":0.2,"duration":4,"looping":false,"maxParticles":64,"seed":7,"color":[1,0.5,0.25,1],"softParticles":false,"softDistance":0.2,"unlit":true,"playing":true,"playOnAwake":false,"playRate":0.5,"gpuUseEffectDesc":true,"sortingLayer":2,"sortingOrder":3,"rendererPriority":4})");
    REQUIRE_MESSAGE(vfx.ok, vfx.error);
    const hbn::editor::CommandResult vfxGet = get("VfxEmitter");
    REQUIRE_MESSAGE(vfxGet.ok, vfxGet.error);
    CHECK(contains(vfxGet.json, "\"spark\""));
    CHECK(contains(vfxGet.json, "\"maxParticles\":64"));
#endif

    const hbn::editor::CommandResult badLod = service.execute(
        "component.set", args("AnimationLOD", R"({"fullRateDistance":50,"halfRateDistance":10})"),
        context);
    CHECK_FALSE(badLod.ok);
    CHECK(badLod.errorCode == "invalid_argument");

    const hbn::editor::CommandResult badTimeline =
        service.execute("component.set", args("TimelinePlayerConfig", R"({"speed":-1})"), context);
    CHECK_FALSE(badTimeline.ok);
    CHECK(badTimeline.errorCode == "invalid_argument");
}

TEST_CASE("editor command service edits planar light components") {
    hbn::editor::SceneDocument document;
    document.createNew();
    Callbacks callbacks;
    const hbn::editor::CommandContext context = makeContext(document, callbacks);
    hbn::editor::EditorCommandService service;

    const hbn::PersistentId player = findEntityId(document.world(), "Player");
    REQUIRE(player.valid());
    const auto args = [player](const std::string_view type, const std::string_view values) {
        return "{\"entity\":" + idArgs(player) + ",\"type\":\"" + std::string(type) +
               "\",\"values\":" + std::string(values) + "}";
    };
    const auto add = [&](const std::string_view type, const std::string_view values) {
        return service.execute("component.add", args(type, values), context);
    };
    const auto get = [&](const std::string_view type) {
        return service.execute(
            "component.get",
            "{\"entity\":" + idArgs(player) + ",\"type\":\"" + std::string(type) + "\"}", context);
    };

    const hbn::editor::CommandResult light = add(
        "PlanarLight",
        R"({"shape":"freeform","color":[1,0.5,0.25,1],"intensity":2,"falloffIntensity":0.4,"falloffDistance":0.6,"pointInnerRadius":0.25,"pointOuterRadius":3,"pointInnerAngle":15,"pointOuterAngle":45,"shapePath":[[-1,0],[0,1],[1,0]],"cookie":"00112233445566778899aabbccddeeff","blendStyle":2,"lightOrder":-1,"overlapOperation":"alphaBlend","useNormalMap":true,"normalMapDistance":2,"shadowsEnabled":true,"shadowIntensity":0.8,"shadowSoftness":0.35,"shadowSoftnessFalloff":0.4,"volumetricEnabled":true,"volumeIntensity":1.5,"volumetricShadows":true,"shadowVolumeIntensity":0.7,"targetSortingLayers":[3,5],"lightLayerMask":255,"enabled":false})");
    REQUIRE_MESSAGE(light.ok, light.error);
    const entt::entity entity = document.world().lookup(player);
    REQUIRE((entity != entt::null));
    const auto* lightComponent = document.world().registry().try_get<hbn::PlanarLight>(entity);
    REQUIRE(lightComponent != nullptr);
    CHECK(lightComponent->shape == hbn::PlanarLightShape::Freeform);
    CHECK(lightComponent->shapePath.size() == 3);
    CHECK(lightComponent->targetSortingLayerCount == 2);
    CHECK(lightComponent->targetSortingLayers[1] == 5);
    CHECK(lightComponent->overlapOperation == hbn::PlanarLightOverlapOperation::AlphaBlend);
    const hbn::editor::CommandResult lightGet = get("PlanarLight");
    REQUIRE_MESSAGE(lightGet.ok, lightGet.error);
    CHECK(contains(lightGet.json, "\"freeform\""));
    CHECK(contains(lightGet.json, "\"alphaBlend\""));
    CHECK(contains(lightGet.json, "\"shapePath\""));

    const hbn::editor::CommandResult caster = add(
        "PlanarShadowCaster",
        R"({"sprite":"00112233445566778899aabbccddeeff","shapePath":[[0,0],[1,0]],"alphaCutoff":0.2,"castsShadows":false,"selfShadows":true,"targetSortingLayers":[4],"lightLayerMask":15,"enabled":false})");
    REQUIRE_MESSAGE(caster.ok, caster.error);
    const auto* casterComponent =
        document.world().registry().try_get<hbn::PlanarShadowCaster>(entity);
    REQUIRE(casterComponent != nullptr);
    CHECK(casterComponent->shapePath.size() == 2);
    CHECK_FALSE(casterComponent->castsShadows);
    CHECK(casterComponent->targetSortingLayers[0] == 4);
    const hbn::editor::CommandResult casterGet = get("PlanarShadowCaster");
    REQUIRE_MESSAGE(casterGet.ok, casterGet.error);
    CHECK(contains(casterGet.json, "\"selfShadows\":true"));

    const hbn::editor::CommandResult styles = add(
        "PlanarLightSettings",
        R"({"styles":[{"enabled":true,"blendMode":"multiply","maskChannel":"g"},{"enabled":false,"blendMode":"subtractive","maskChannel":"oneMinusA"},{"enabled":true,"blendMode":"additive","maskChannel":"none"},{"enabled":true,"blendMode":"additive","maskChannel":"r"}]})");
    REQUIRE_MESSAGE(styles.ok, styles.error);
    const auto* settingsComponent =
        document.world().registry().try_get<hbn::PlanarLightSettings>(entity);
    REQUIRE(settingsComponent != nullptr);
    CHECK(settingsComponent->styles[0].maskChannel == hbn::PlanarLightMaskChannel::G);
    CHECK(settingsComponent->styles[1].blendMode == hbn::PlanarLightBlendMode::Subtractive);
    const hbn::editor::CommandResult stylesGet = get("PlanarLightSettings");
    REQUIRE_MESSAGE(stylesGet.ok, stylesGet.error);
    CHECK(contains(stylesGet.json, "\"styles\""));

    std::string tooManyPoints = "{\"shapePath\":[";
    for (int index = 0; index < 257; ++index) {
        if (index != 0) {
            tooManyPoints += ',';
        }
        tooManyPoints += "[0,0]";
    }
    tooManyPoints += "]}";
    const hbn::editor::CommandResult invalidPath =
        service.execute("component.set", args("PlanarLight", tooManyPoints), context);
    CHECK_FALSE(invalidPath.ok);
    CHECK(invalidPath.errorCode == "invalid_argument");

    const hbn::editor::CommandResult invalidLayers = service.execute(
        "component.set",
        args("PlanarShadowCaster",
             R"({"targetSortingLayers":[0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16]})"),
        context);
    CHECK_FALSE(invalidLayers.ok);
    CHECK(invalidLayers.errorCode == "invalid_argument");

    const hbn::editor::CommandResult invalidShape =
        service.execute("component.set", args("PlanarLight", R"({"shape":"wat"})"), context);
    CHECK_FALSE(invalidShape.ok);
    CHECK(invalidShape.errorCode == "invalid_argument");
}

TEST_CASE("editor command service reparents duplicates and destroys subtrees") {
    hbn::editor::SceneDocument document;
    document.createNew();
    Callbacks callbacks;
    const hbn::editor::CommandContext context = makeContext(document, callbacks);
    hbn::editor::EditorCommandService service;

    const hbn::PersistentId root = findEntityId(document.world(), "Scene");
    REQUIRE(root.valid());

    const hbn::editor::CommandResult parentCreated = service.execute(
        "entity.create", "{\"name\":\"Parent\",\"parent\":" + idArgs(root) + "}", context);
    REQUIRE_MESSAGE(parentCreated.ok, parentCreated.error);
    const hbn::PersistentId parent = findEntityId(document.world(), "Parent");
    REQUIRE(parent.valid());

    const hbn::editor::CommandResult childCreated = service.execute(
        "entity.create", "{\"name\":\"Child\",\"parent\":" + idArgs(parent) + "}", context);
    REQUIRE_MESSAGE(childCreated.ok, childCreated.error);
    const hbn::PersistentId child = findEntityId(document.world(), "Child");
    REQUIRE(child.valid());

    const hbn::editor::CommandResult targetCreated = service.execute(
        "entity.create", "{\"name\":\"Target\",\"parent\":" + idArgs(root) + "}", context);
    REQUIRE_MESSAGE(targetCreated.ok, targetCreated.error);
    const hbn::PersistentId target = findEntityId(document.world(), "Target");
    REQUIRE(target.valid());

    const hbn::editor::CommandResult reparented = service.execute(
        "entity.reparent", "{\"id\":" + idArgs(child) + ",\"parent\":" + idArgs(target) + "}",
        context);
    REQUIRE_MESSAGE(reparented.ok, reparented.error);
    const auto* childParent =
        document.world().registry().try_get<hbn::Parent>(document.world().lookup(child));
    REQUIRE(childParent != nullptr);
    CHECK(childParent->value == document.world().lookup(target));

    const hbn::editor::CommandResult cycle = service.execute(
        "entity.reparent", "{\"id\":" + idArgs(target) + ",\"parent\":" + idArgs(child) + "}",
        context);
    CHECK_FALSE(cycle.ok);
    CHECK(cycle.errorCode == "invalid_argument");
    const auto* targetParent =
        document.world().registry().try_get<hbn::Parent>(document.world().lookup(target));
    REQUIRE(targetParent != nullptr);
    CHECK(targetParent->value == document.world().lookup(root));

    const hbn::editor::CommandResult extraCreated = service.execute(
        "entity.create", "{\"name\":\"Extra\",\"parent\":" + idArgs(parent) + "}", context);
    REQUIRE_MESSAGE(extraCreated.ok, extraCreated.error);

    const hbn::editor::CommandResult duplicated =
        service.execute("entity.duplicate",
                        "{\"id\":" + idArgs(parent) + ",\"parent\":" + idArgs(root) + "}", context);
    REQUIRE_MESSAGE(duplicated.ok, duplicated.error);
    const hbn::PersistentId parentCopy = findEntityId(document.world(), "Parent Copy");
    REQUIRE(parentCopy.valid());
    const hbn::PersistentId extraCopy = findEntityId(document.world(), "Extra Copy");
    REQUIRE(extraCopy.valid());
    const auto* copyParent =
        document.world().registry().try_get<hbn::Parent>(document.world().lookup(parentCopy));
    REQUIRE(copyParent != nullptr);
    CHECK(copyParent->value == document.world().lookup(root));
    const auto* extraCopyParent =
        document.world().registry().try_get<hbn::Parent>(document.world().lookup(extraCopy));
    REQUIRE(extraCopyParent != nullptr);
    CHECK(extraCopyParent->value == document.world().lookup(parentCopy));

    const hbn::editor::CommandResult destroyed =
        service.execute("entity.destroy", "{\"id\":" + idArgs(parent) + "}", context);
    REQUIRE_MESSAGE(destroyed.ok, destroyed.error);
    CHECK_FALSE(findEntityId(document.world(), "Parent").valid());
    CHECK_FALSE(findEntityId(document.world(), "Extra").valid());
    CHECK(findEntityId(document.world(), "Parent Copy").valid());
    CHECK(findEntityId(document.world(), "Extra Copy").valid());
    CHECK(findEntityId(document.world(), "Child").valid());
    CHECK(findEntityId(document.world(), "Target").valid());
}

TEST_CASE("editor command service reports command and field errors") {
    hbn::editor::SceneDocument document;
    document.createNew();
    Callbacks callbacks;
    const hbn::editor::CommandContext context = makeContext(document, callbacks);
    hbn::editor::EditorCommandService service;

    const hbn::editor::CommandResult unknown = service.execute("nope", "{}", context);
    CHECK_FALSE(unknown.ok);
    CHECK(unknown.errorCode == "unknown_command");

    const hbn::editor::CommandResult invalidJson = service.execute("entity.list", "{", context);
    CHECK_FALSE(invalidJson.ok);
    CHECK(invalidJson.errorCode == "invalid_json");

    const hbn::editor::CommandResult missingId =
        service.execute("entity.rename", R"({"name":"X"})", context);
    CHECK_FALSE(missingId.ok);
    CHECK(missingId.errorCode == "invalid_argument");

    const hbn::editor::CommandResult missingEntity =
        service.execute("entity.rename", R"({"id":"999","name":"X"})", context);
    CHECK_FALSE(missingEntity.ok);
    CHECK(missingEntity.errorCode == "not_found");

    const hbn::PersistentId player = findEntityId(document.world(), "Player");
    REQUIRE(player.valid());

    const hbn::editor::CommandResult unknownField = service.execute(
        "entity.rename", "{\"id\":" + idArgs(player) + ",\"name\":\"X\",\"bogus\":true}", context);
    CHECK_FALSE(unknownField.ok);
    CHECK(unknownField.errorCode == "unknown_field");

    const hbn::editor::CommandResult missingName =
        service.execute("entity.create", "{\"name\":\"\"}", context);
    CHECK_FALSE(missingName.ok);
    CHECK(missingName.errorCode == "invalid_argument");

    const hbn::editor::CommandResult unknownComponent =
        service.execute("entity.create", R"({"name":"Bad","components":{"Nope":{}}})", context);
    CHECK_FALSE(unknownComponent.ok);
    CHECK(unknownComponent.errorCode == "unknown_component");

    const hbn::editor::CommandResult unknownFieldComponent = service.execute(
        "entity.create", R"({"name":"Bad","components":{"Camera":{"bogus":1}}})", context);
    CHECK_FALSE(unknownFieldComponent.ok);
    CHECK(unknownFieldComponent.errorCode == "unknown_field");

    const hbn::editor::CommandResult noTransform =
        service.execute("entity.transform", "{\"id\":" + idArgs(player) + "}", context);
    CHECK_FALSE(noTransform.ok);
    CHECK(noTransform.errorCode == "invalid_argument");

    const hbn::editor::CommandResult renamed = service.execute(
        "entity.rename", "{\"id\":" + idArgs(player) + ",\"name\":\"Hero\"}", context);
    REQUIRE_MESSAGE(renamed.ok, renamed.error);
    CHECK(callbacks.before == 1);
    CHECK(callbacks.after == 1);
}
