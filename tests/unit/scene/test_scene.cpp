#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include <doctest/doctest.h>

#include <hbn/core/ids.hpp>
#include <hbn/platform/platform.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/prefab.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/world/persistent_id_index.hpp>
#include <hbn/world/world.hpp>

#include <parcel/scene/component_codec.hpp>
#include <parcel/scene/scene_data.hpp>

namespace {

bool isNull(entt::entity entity) { return entity == entt::null; }

class ReplaceFailingFileSystem final : public hbn::platform::IFileSystem {
  public:
    explicit ReplaceFailingFileSystem(hbn::platform::IFileSystem& inner) : inner_(inner) {}

    bool exists(std::string_view path) const override { return inner_.exists(path); }
    hbn::Result<std::vector<std::byte>> readFile(std::string_view path) const override {
        return inner_.readFile(path);
    }
    hbn::Result<void> writeFile(std::string_view path, hbn::ByteSpan data) override {
        return inner_.writeFile(path, data);
    }
    hbn::Result<void> replaceFile(std::string_view, std::string_view) override {
        return hbn::Result<void>::failure("replace denied");
    }
    hbn::Result<void> removeFile(std::string_view path) override { return inner_.removeFile(path); }
    hbn::Result<void> createDirectories(std::string_view path) override {
        return inner_.createDirectories(path);
    }
    hbn::Result<std::vector<hbn::platform::FileEntry>>
    list(std::string_view directory) const override {
        return inner_.list(directory);
    }

  private:
    hbn::platform::IFileSystem& inner_;
};

parcel::scene::SceneEntityId entityId(std::uint64_t value) { return {value}; }

parcel::core::AssetGuid guid(std::uint8_t value) {
    parcel::core::AssetGuid result;
    result.bytes[0] = value;
    result.bytes[15] = 0x5a;
    return result;
}

template <typename T>
void addComponent(parcel::scene::SceneData& scene, parcel::scene::SceneEntityId owner,
                  const T& value) {
    auto encoded = parcel::scene::EncodeComponent(value);
    REQUIRE(encoded);

    parcel::scene::ComponentChunk chunk;
    chunk.type = parcel::scene::ComponentCodec<T>::type_id;
    chunk.schema_version = parcel::scene::ComponentCodec<T>::schema_version;
    chunk.owners.push_back(owner);
    chunk.payloads.push_back(encoded.Value());
    scene.components.push_back(std::move(chunk));
}

parcel::scene::SceneEntityRecord record(std::uint64_t id, std::uint64_t parent, std::string name,
                                        parcel::scene::TransformData transform = {}) {
    parcel::scene::SceneEntityRecord result;
    result.id = entityId(id);
    result.parent = entityId(parent);
    result.name = std::move(name);
    result.transform = transform;
    return result;
}

parcel::scene::SceneData completeScene() {
    parcel::scene::SceneData scene;
    scene.entities.push_back(record(10, 0, "Root"));
    scene.entities.push_back(record(20, 10, "Child"));
    scene.entities.push_back(record(30, 20, "Grand"));
    scene.entities[0].layer = 4;
    scene.entities[1].flags = 2;

    parcel::scene::TransformComponent childTransform;
    childTransform.position = {4.0f, 5.0f, 6.0f};
    childTransform.scale = {2.0f, 2.0f, 2.0f};
    childTransform.parent = entityId(10);
    addComponent(scene, entityId(20), childTransform);

    parcel::scene::CameraComponent camera;
    camera.projection = parcel::scene::CameraComponent::Projection::Orthographic;
    camera.yfov = 0.75f;
    camera.aspect = 1.5f;
    camera.near_clip = 0.2f;
    camera.far_clip = 200.0f;
    camera.clear_color = {0.1f, 0.2f, 0.3f, 1.0f};
    camera.culling_mask = 0x0f0fU;
    camera.priority = 3;
    addComponent(scene, entityId(10), camera);

    parcel::scene::LightComponent light;
    light.type = parcel::scene::LightType::Spot;
    light.color = {0.8f, 0.9f, 1.0f};
    light.intensity = 4.0f;
    light.outer_cone_angle = 0.5f;
    light.cast_shadows = true;
    light.shadow.blocker_samples = 32;
    addComponent(scene, entityId(20), light);

    parcel::scene::MeshRendererComponent mesh;
    mesh.mesh = guid(7);
    mesh.materials = {guid(8), guid(9)};
    mesh.submesh_materials = {1};
    mesh.cast_shadows = false;
    mesh.light_layer_mask = 0x00ffU;
    addComponent(scene, entityId(20), mesh);

    parcel::scene::DecalComponent decal;
    decal.albedo = guid(11);
    decal.position = {1.0f, 2.0f, 3.0f};
    decal.base_color = {0.5f, 0.6f, 0.7f, 0.8f};
    decal.layer_mask = 0x03U;
    addComponent(scene, entityId(30), decal);

    parcel::scene::ReflectionProbeComponent probe;
    probe.image = guid(12);
    probe.box_extents = {2.0f, 3.0f, 4.0f};
    probe.blend_distance = 0.25f;
    addComponent(scene, entityId(30), probe);

    parcel::scene::LocalFogVolumeComponent fog;
    fog.shape = parcel::scene::LocalFogShape::Sphere;
    fog.falloff = parcel::scene::LocalFogFalloff::Exponential;
    fog.size = {5.0f, 6.0f, 7.0f};
    fog.mask_plane = parcel::scene::LocalFogMaskPlane::YZ;
    addComponent(scene, entityId(30), fog);

    parcel::scene::AudioSourceComponent audioSource;
    audioSource.clip = guid(13);
    audioSource.volume = 0.4f;
    audioSource.loop = true;
    audioSource.rolloff = parcel::scene::AudioRolloffMode::Linear;
    addComponent(scene, entityId(30), audioSource);

    parcel::scene::AudioListenerComponent listener;
    listener.enabled = false;
    addComponent(scene, entityId(10), listener);

    parcel::scene::RigidBodyComponent body;
    body.motion_type = parcel::scene::MotionType::Kinematic;
    body.mass = 2.5f;
    body.interpolation = parcel::scene::RigidBodyInterpolation::Interpolate;
    addComponent(scene, entityId(20), body);

    parcel::scene::ColliderComponent collider;
    collider.shape = parcel::scene::ColliderShape::Capsule;
    collider.size = {1.0f, 2.0f, 3.0f};
    collider.trigger = true;
    addComponent(scene, entityId(20), collider);

    parcel::scene::ScriptProperty property;
    property.name = "speed";
    property.type = parcel::scene::PropertyType::Float;
    property.float_value = 3.5f;
    parcel::scene::ScriptComponent script;
    script.script = guid(14);
    script.class_name = "PlayerController";
    script.properties.properties.push_back(property);
    addComponent(scene, entityId(10), script);

    parcel::scene::AnimationPlayerComponent animation;
    animation.clips = {guid(15)};
    addComponent(scene, entityId(20), animation);

    parcel::scene::SkinComponent skin;
    skin.joints = {entityId(20), entityId(30)};
    skin.inverse_bind_matrices = {parcel::Mat4{}, parcel::Mat4{}};
    addComponent(scene, entityId(20), skin);

    parcel::scene::MorphComponent morph;
    morph.weights = {0.25f, 0.5f};
    addComponent(scene, entityId(20), morph);
    return scene;
}

} // namespace

TEST_CASE("scene loader maps records, components, and hierarchy") {
    const parcel::scene::SceneData scene = completeScene();
    const auto encoded =
        parcel::scene::EncodeScene(scene, parcel::scene::StandardComponentRegistry());
    REQUIRE(encoded);

    hbn::scene::SceneData document;
    hbn::World world;
    hbn::scene::SceneLoader loader;
    hbn::scene::SceneLoadStats stats;
    std::string error;
    REQUIRE(hbn::scene::SceneLoader::decode(encoded.Value(), document, &error));
    REQUIRE(loader.instantiate(document, world, &error, &stats));

    CHECK(error.empty());
    CHECK(stats.entities == 3);
    CHECK(stats.components == 15);
    CHECK(stats.skippedComponents == 0);

    const entt::entity root = world.lookup(hbn::PersistentId(10));
    const entt::entity child = world.lookup(hbn::PersistentId(20));
    const entt::entity grand = world.lookup(hbn::PersistentId(30));
    REQUIRE_FALSE(isNull(root));
    REQUIRE_FALSE(isNull(child));
    REQUIRE_FALSE(isNull(grand));

    auto& registry = world.registry();
    CHECK(registry.get<hbn::Name>(root).value == "Root");
    CHECK(registry.get<hbn::Name>(child).value == "Child");
    CHECK(registry.get<hbn::Layer>(root).value == 4);
    CHECK(registry.get<hbn::Disabled>(child).flags == 2);
    CHECK(registry.get<hbn::Disabled>(child).disabled());

    const auto& rootTransform = registry.get<hbn::LocalTransform>(root);
    CHECK(rootTransform.scale == (hbn::Vec3{1.0f, 1.0f, 1.0f}));
    const auto& childTransform = registry.get<hbn::LocalTransform>(child);
    CHECK(childTransform.position == (hbn::Vec3{4.0f, 5.0f, 6.0f}));
    CHECK(childTransform.scale == (hbn::Vec3{2.0f, 2.0f, 2.0f}));

    REQUIRE(registry.all_of<hbn::Parent>(child));
    REQUIRE(registry.all_of<hbn::Parent>(grand));
    CHECK(registry.get<hbn::Parent>(child).value == root);
    CHECK(registry.get<hbn::Parent>(grand).value == child);
    const auto& rootChildren = registry.get<hbn::Children>(root).value;
    const auto& childChildren = registry.get<hbn::Children>(child).value;
    CHECK(rootChildren.size() == 1);
    CHECK(childChildren.size() == 1);
    CHECK(rootChildren.front() == child);
    CHECK(childChildren.front() == grand);

    const auto& camera = registry.get<hbn::Camera>(root);
    CHECK(camera.projection == hbn::CameraProjection::Orthographic);
    CHECK(camera.yfov == doctest::Approx(0.75f));
    CHECK(camera.nearClip == doctest::Approx(0.2f));
    CHECK(camera.priority == 3);

    const auto& light = registry.get<hbn::Light>(child);
    CHECK(light.type == hbn::LightType::Spot);
    CHECK(light.intensity == doctest::Approx(4.0f));
    CHECK(light.castShadows);
    CHECK(light.shadow.blockerSamples == 32);

    const auto& mesh = registry.get<hbn::MeshRenderer>(child);
    CHECK(mesh.mesh.bytes[0] == 7);
    REQUIRE(mesh.materials.size() == 2);
    CHECK(mesh.materials[1].bytes[0] == 9);
    CHECK(mesh.lightLayerMask == 0x00ffU);
    CHECK_FALSE(mesh.castShadows);

    const auto& decal = registry.get<hbn::Decal>(grand);
    CHECK(decal.albedo.bytes[0] == 11);
    CHECK(decal.layerMask == 0x03U);
    const auto& probe = registry.get<hbn::ReflectionProbe>(grand);
    CHECK(probe.boxExtents == (hbn::Vec3{2.0f, 3.0f, 4.0f}));
    const auto& fog = registry.get<hbn::LocalFogVolume>(grand);
    CHECK(fog.shape == hbn::LocalFogShape::Sphere);
    CHECK(fog.falloff == hbn::LocalFogFalloff::Exponential);
    CHECK(fog.maskPlane == hbn::LocalFogMaskPlane::YZ);

    const auto& source = registry.get<hbn::AudioSource>(grand);
    CHECK(source.clip.bytes[0] == 13);
    CHECK(source.rolloff == hbn::AudioRolloffMode::Linear);
    CHECK_FALSE(registry.get<hbn::AudioListener>(root).enabled);

    const auto& body = registry.get<hbn::RigidBody>(child);
    CHECK(body.motionType == hbn::MotionType::Kinematic);
    CHECK(body.interpolation == hbn::RigidBodyInterpolation::Interpolate);
    const auto& collider = registry.get<hbn::Collider>(child);
    CHECK(collider.shape == hbn::ColliderShape::Capsule);
    CHECK(collider.trigger);

    const auto& script = registry.get<hbn::Script>(root);
    CHECK(script.className == "PlayerController");
    REQUIRE(script.properties.size() == 1);
    CHECK(script.properties.front().type == hbn::ScriptPropertyType::Float);
    CHECK(script.properties.front().floatValue == doctest::Approx(3.5f));

    CHECK(registry.get<hbn::AnimationPlayer>(child).clips.front().bytes[0] == 15);
    const auto& skin = registry.get<hbn::SkinBinding>(child);
    REQUIRE(skin.joints.size() == 2);
    CHECK(skin.joints[0] == hbn::PersistentId(20));
    CHECK(skin.inverseBindMatrices.size() == 2);
    CHECK(registry.get<hbn::MorphWeights>(child).weights[1] == doctest::Approx(0.5f));

    CHECK(world.allocateId() == hbn::PersistentId(31));
}

TEST_CASE("scene writer round trips a world") {
    const parcel::scene::SceneData source = completeScene();
    const auto encoded =
        parcel::scene::EncodeScene(source, parcel::scene::StandardComponentRegistry());
    REQUIRE(encoded);

    hbn::scene::SceneData document;
    REQUIRE(hbn::scene::SceneLoader::decode(encoded.Value(), document));
    hbn::World first;
    hbn::scene::SceneLoader loader;
    REQUIRE(loader.instantiate(document, first));

    hbn::scene::SceneData saved;
    hbn::scene::SceneSaveStats saveStats;
    std::string error;
    hbn::scene::SceneSettingsReferences references;
    references.shadowSettings.bytes[0] = 0x33;
    references.shadowSettings.bytes[15] = 0x44;
    REQUIRE(hbn::scene::SceneWriter::write(first, references, saved, &error, &saveStats));
    CHECK(saveStats.entities == 3);
    CHECK(saveStats.components == 14);
    CHECK(saved.settings().shadowSettings.bytes[0] == 0x33);
    CHECK(saved.settings().shadowSettings.bytes[15] == 0x44);

    std::vector<std::byte> savedBytes;
    REQUIRE(hbn::scene::SceneWriter::encode(saved, savedBytes, &error));
    REQUIRE(savedBytes.size() > 128);

    hbn::scene::SceneData reloaded;
    REQUIRE(hbn::scene::SceneLoader::decode(savedBytes, reloaded, &error));
    hbn::World second;
    hbn::scene::SceneLoadStats reloadStats;
    REQUIRE(loader.instantiate(reloaded, second, &error, &reloadStats));
    CHECK(reloadStats.entities == 3);
    CHECK(reloadStats.components == 14);
    CHECK(reloaded.settings().shadowSettings.bytes[0] == 0x33);

    const entt::entity firstRoot = second.lookup(hbn::PersistentId(10));
    const entt::entity firstChild = second.lookup(hbn::PersistentId(20));
    const entt::entity firstGrand = second.lookup(hbn::PersistentId(30));
    REQUIRE_FALSE(isNull(firstRoot));
    REQUIRE_FALSE(isNull(firstChild));
    REQUIRE_FALSE(isNull(firstGrand));

    auto& registry = second.registry();
    CHECK(registry.get<hbn::Name>(firstRoot).value == "Root");
    CHECK(registry.get<hbn::Name>(firstChild).value == "Child");
    CHECK(registry.get<hbn::Layer>(firstRoot).value == 4);
    CHECK(registry.get<hbn::Disabled>(firstChild).flags == 2);
    CHECK(registry.get<hbn::Parent>(firstChild).value == firstRoot);
    CHECK(registry.get<hbn::Parent>(firstGrand).value == firstChild);
    CHECK(registry.get<hbn::LocalTransform>(firstChild).position == (hbn::Vec3{4.0f, 5.0f, 6.0f}));
    CHECK(registry.get<hbn::Camera>(firstRoot).nearClip == doctest::Approx(0.2f));
    const auto& light = registry.get<hbn::Light>(firstChild);
    CHECK(light.type == hbn::LightType::Spot);
    CHECK(light.shadow.blockerSamples == 32);
    CHECK(registry.get<hbn::MeshRenderer>(firstChild).materials.size() == 2);
    CHECK(registry.get<hbn::Decal>(firstGrand).albedo.bytes[0] == 11);
    CHECK(registry.get<hbn::ReflectionProbe>(firstGrand).boxExtents ==
          (hbn::Vec3{2.0f, 3.0f, 4.0f}));
    CHECK(registry.get<hbn::LocalFogVolume>(firstGrand).maskPlane == hbn::LocalFogMaskPlane::YZ);
    CHECK(registry.get<hbn::AudioSource>(firstGrand).volume == doctest::Approx(0.4f));
    CHECK_FALSE(registry.get<hbn::AudioListener>(firstRoot).enabled);
    CHECK(registry.get<hbn::RigidBody>(firstChild).mass == doctest::Approx(2.5f));
    CHECK(registry.get<hbn::Collider>(firstChild).shape == hbn::ColliderShape::Capsule);
    const auto& script = registry.get<hbn::Script>(firstRoot);
    CHECK(script.className == "PlayerController");
    REQUIRE(script.properties.size() == 1);
    CHECK(script.properties.front().floatValue == doctest::Approx(3.5f));
    const auto& skin = registry.get<hbn::SkinBinding>(firstChild);
    REQUIRE(skin.joints.size() == 2);
    CHECK(skin.joints[0] == hbn::PersistentId(20));
    CHECK(registry.get<hbn::MorphWeights>(firstChild).weights[1] == doctest::Approx(0.5f));
    CHECK(second.allocateId() == hbn::PersistentId(31));
}

TEST_CASE("scene writer saves atomically and preserves the previous file") {
    const parcel::scene::SceneData source = completeScene();
    const auto encoded =
        parcel::scene::EncodeScene(source, parcel::scene::StandardComponentRegistry());
    REQUIRE(encoded);

    hbn::scene::SceneData document;
    REQUIRE(hbn::scene::SceneLoader::decode(encoded.Value(), document));
    hbn::World world;
    hbn::scene::SceneLoader loader;
    REQUIRE(loader.instantiate(document, world));

    const auto files = hbn::platform::createFileSystem();
    REQUIRE(files != nullptr);
    std::error_code fsError;
    const std::filesystem::path directory =
        std::filesystem::temp_directory_path(fsError) / "hbn_scene_save_test";
    REQUIRE_FALSE(fsError);
    std::filesystem::remove_all(directory, fsError);
    fsError.clear();
    REQUIRE(files->createDirectories(directory.string()).hasValue());
    const std::string path = (directory / "scene.hbns").string();

    std::string error;
    hbn::scene::SceneSaveStats stats;
    REQUIRE(
        hbn::scene::SceneWriter::save(world, document.settings(), path, *files, &error, &stats));
    CHECK(stats.entities == 3);
    CHECK(stats.components == 14);
    const auto firstBytes = files->readFile(path);
    REQUIRE(firstBytes.hasValue());
    REQUIRE(firstBytes.value().size() > 128);

    hbn::scene::SceneData firstReloaded;
    REQUIRE(hbn::scene::SceneLoader::decode(firstBytes.value(), firstReloaded, &error));
    hbn::World firstWorld;
    REQUIRE(loader.instantiate(firstReloaded, firstWorld, &error));
    const entt::entity firstRoot = firstWorld.lookup(hbn::PersistentId(10));
    REQUIRE_FALSE(isNull(firstRoot));
    CHECK(firstWorld.registry().get<hbn::Name>(firstRoot).value == "Root");

    const auto entries = files->list(directory.string());
    REQUIRE(entries.hasValue());
    REQUIRE(entries.value().size() == 1);
    CHECK(entries.value()[0].name == "scene.hbns");

    world.registry().get<hbn::Name>(world.lookup(hbn::PersistentId(10))).value = "Renamed";
    REQUIRE(hbn::scene::SceneWriter::save(world, document.settings(), path, *files, &error));
    const auto secondBytes = files->readFile(path);
    REQUIRE(secondBytes.hasValue());
    CHECK(secondBytes.value() != firstBytes.value());

    hbn::scene::SceneData secondReloaded;
    REQUIRE(hbn::scene::SceneLoader::decode(secondBytes.value(), secondReloaded, &error));
    hbn::World secondWorld;
    REQUIRE(loader.instantiate(secondReloaded, secondWorld, &error));
    CHECK(secondWorld.registry().get<hbn::Name>(secondWorld.lookup(hbn::PersistentId(10))).value ==
          "Renamed");

    ReplaceFailingFileSystem replaceFailing(*files);
    CHECK_FALSE(
        hbn::scene::SceneWriter::save(world, document.settings(), path, replaceFailing, &error));
    CHECK_FALSE(error.empty());
    const auto afterReplaceFailure = files->readFile(path);
    REQUIRE(afterReplaceFailure.hasValue());
    CHECK(afterReplaceFailure.value() == secondBytes.value());
    const auto entriesAfterReplaceFailure = files->list(directory.string());
    REQUIRE(entriesAfterReplaceFailure.hasValue());
    CHECK(entriesAfterReplaceFailure.value().size() == 1);

    hbn::World broken;
    (void)broken.registry().create();
    CHECK_FALSE(hbn::scene::SceneWriter::save(broken, document.settings(), path, *files, &error));
    CHECK_FALSE(error.empty());
    const auto unchanged = files->readFile(path);
    REQUIRE(unchanged.hasValue());
    CHECK(unchanged.value() == secondBytes.value());
    const auto entriesAfterFailure = files->list(directory.string());
    REQUIRE(entriesAfterFailure.hasValue());
    CHECK(entriesAfterFailure.value().size() == 1);

    std::filesystem::remove_all(directory, fsError);
}

namespace {

bool copyScenePayload(std::span<const std::byte> input, std::vector<std::byte>& output,
                      std::string* error) {
    (void)error;
    output.assign(input.begin(), input.end());
    return true;
}

} // namespace

TEST_CASE("scene envelope migrates older format versions") {
    const parcel::scene::SceneData source = completeScene();
    const auto encoded =
        parcel::scene::EncodeScene(source, parcel::scene::StandardComponentRegistry());
    REQUIRE(encoded);

    hbn::scene::SceneData document;
    REQUIRE(hbn::scene::SceneLoader::decode(encoded.Value(), document));
    hbn::World world;
    hbn::scene::SceneLoader loader;
    REQUIRE(loader.instantiate(document, world));

    hbn::scene::SceneData saved;
    hbn::scene::SceneSaveStats stats;
    std::string error;
    REQUIRE(hbn::scene::SceneWriter::write(world, document.settings(), saved, &error, &stats));
    std::vector<std::byte> envelope;
    REQUIRE(hbn::scene::SceneWriter::encode(saved, envelope, &error));
    REQUIRE(envelope.size() > 24);
    envelope[4] = std::byte{0};
    envelope[5] = std::byte{0};
    REQUIRE(hbn::scene::registerSceneMigration(0, 1, copyScenePayload));

    hbn::scene::SceneData migrated;
    REQUIRE(hbn::scene::SceneLoader::decode(envelope, migrated, &error));
    CHECK(migrated.settings().pipelineSettings.valid() == false);

    envelope[4] = std::byte{2};
    envelope[5] = std::byte{0};
    CHECK_FALSE(hbn::scene::SceneLoader::decode(envelope, migrated, &error));
    CHECK_FALSE(error.empty());
}
TEST_CASE("prefab instantiates a template world repeatedly") {
    const parcel::scene::SceneData source = completeScene();
    const auto encoded =
        parcel::scene::EncodeScene(source, parcel::scene::StandardComponentRegistry());
    REQUIRE(encoded);

    hbn::scene::SceneData document;
    REQUIRE(hbn::scene::SceneLoader::decode(encoded.Value(), document));

    hbn::asset::AssetGuid guid;
    guid.bytes[0] = 0x51;
    hbn::scene::Prefab prefab;
    std::string error;
    REQUIRE(hbn::scene::Prefab::create(document, hbn::PersistentId(10), guid, prefab, &error));
    CHECK(prefab.valid());
    CHECK(prefab.entityCount() == 3);
    CHECK(prefab.rootSourceId() == hbn::PersistentId(10));
    CHECK(prefab.sourceGuid() == guid);

    hbn::World target;
    hbn::LocalTransform rootTransform;
    rootTransform.position = {7.0f, 8.0f, 9.0f};
    hbn::scene::PrefabInstanceStats stats;
    REQUIRE(prefab.instantiate(target, {}, rootTransform, &error, &stats));
    CHECK(stats.entities == 3);
    CHECK(stats.components >= 14);
    CHECK(target.registry().view<hbn::Name>().size() == 3);
    CHECK(target.registry().view<hbn::PrefabSource>().size() == 3);

    entt::entity rootEntity = entt::null;
    int rootCount = 0;
    for (const auto [entity, prefabSource] :
         target.registry().view<const hbn::PrefabSource>().each()) {
        if (prefabSource.root) {
            ++rootCount;
            rootEntity = entity;
        }
    }
    REQUIRE(rootCount == 1);
    REQUIRE_FALSE(isNull(rootEntity));
    CHECK(target.registry().get<hbn::Name>(rootEntity).value == "Root");
    CHECK(target.registry().get<hbn::LocalTransform>(rootEntity).position ==
          (hbn::Vec3{7.0f, 8.0f, 9.0f}));
    CHECK(target.registry().get<hbn::PrefabSource>(rootEntity).sourceId == hbn::PersistentId(10));

    entt::entity childEntity = entt::null;
    for (const auto [entity, name] : target.registry().view<const hbn::Name>().each()) {
        if (name.value == "Child") {
            childEntity = entity;
        }
    }
    REQUIRE_FALSE(isNull(childEntity));
    CHECK(target.registry().get<hbn::Parent>(childEntity).value == rootEntity);
    CHECK(target.registry().get<hbn::LocalTransform>(childEntity).position ==
          (hbn::Vec3{4.0f, 5.0f, 6.0f}));
    CHECK(target.registry().get<hbn::Children>(rootEntity).value.front() == childEntity);
    const auto& skin = target.registry().get<hbn::SkinBinding>(childEntity);
    REQUIRE(skin.joints.size() == 2);
    CHECK(skin.joints[0] != hbn::PersistentId(20));
    CHECK_FALSE(isNull(target.lookup(skin.joints[0])));
    CHECK_FALSE(isNull(target.lookup(skin.joints[1])));
    CHECK(target.registry().get<hbn::PrefabSource>(childEntity).guid == guid);

    for (int index = 1; index < 100; ++index) {
        rootTransform.position = {static_cast<float>(index), 0.0f, 0.0f};
        REQUIRE(prefab.instantiate(target, {}, rootTransform, &error));
    }
    CHECK(target.registry().view<hbn::Name>().size() == 300);
    CHECK(target.registry().view<hbn::PrefabSource>().size() == 300);
    rootCount = 0;
    for (const auto [entity, prefabSource] :
         target.registry().view<const hbn::PrefabSource>().each()) {
        (void)entity;
        if (prefabSource.root) {
            ++rootCount;
        }
    }
    CHECK(rootCount == 100);
    CHECK(target.allocateId() == hbn::PersistentId(301));
}

TEST_CASE("prefab extracts a subtree and rejects invalid parents") {
    const parcel::scene::SceneData source = completeScene();
    const auto encoded =
        parcel::scene::EncodeScene(source, parcel::scene::StandardComponentRegistry());
    REQUIRE(encoded);

    hbn::scene::SceneData document;
    REQUIRE(hbn::scene::SceneLoader::decode(encoded.Value(), document));

    hbn::scene::Prefab prefab;
    std::string error;
    REQUIRE(hbn::scene::Prefab::create(document, hbn::PersistentId(20), {}, prefab, &error));
    CHECK(prefab.entityCount() == 2);

    hbn::World target;
    REQUIRE_FALSE(prefab.instantiate(target, hbn::PersistentId(999), {}, &error));
    CHECK_FALSE(error.empty());
    CHECK(target.registry().view<hbn::Name>().size() == 0);

    hbn::World parentWorld;
    const hbn::PersistentId parent = parentWorld.commands().create();
    parentWorld.endFrame();
    REQUIRE(prefab.instantiate(parentWorld, parent, {}, &error));
    CHECK(parentWorld.registry().view<hbn::Name>().size() == 2);
    const auto& children = parentWorld.registry().get<hbn::Children>(parentWorld.lookup(parent));
    CHECK(children.value.size() == 1);
    const entt::entity instanceRoot = children.value.front();
    CHECK(parentWorld.registry().get<hbn::Name>(instanceRoot).value == "Child");
    CHECK(parentWorld.registry().get<hbn::Parent>(instanceRoot).value ==
          parentWorld.lookup(parent));
}
TEST_CASE("scene loader rolls back partially created entities") {
    parcel::scene::SceneData scene;
    scene.entities.push_back(record(1, 0, "Root"));

    parcel::scene::ComponentChunk light;
    const auto encodedLight = parcel::scene::EncodeComponent(parcel::scene::LightComponent{});
    REQUIRE(encodedLight);
    light.type = parcel::scene::kLightComponentType;
    light.owners.push_back(entityId(1));
    light.payloads.push_back(encodedLight.Value());
    scene.components.push_back(std::move(light));

    parcel::scene::ComponentChunk malformedCamera;
    malformedCamera.type = parcel::scene::kCameraComponentType;
    malformedCamera.owners.push_back(entityId(1));
    malformedCamera.payloads.push_back({std::byte{0x01}});
    scene.components.push_back(std::move(malformedCamera));

    const auto encoded =
        parcel::scene::EncodeScene(scene, parcel::scene::StandardComponentRegistry());
    REQUIRE(encoded);

    hbn::scene::SceneData document;
    hbn::World world;
    hbn::scene::SceneLoader loader;
    std::string error;
    REQUIRE(hbn::scene::SceneLoader::decode(encoded.Value(), document));
    CHECK_FALSE(loader.instantiate(document, world, &error));
    CHECK_FALSE(error.empty());
    CHECK(world.registry().view<hbn::Name>().size() == 0);
    CHECK(isNull(world.lookup(hbn::PersistentId(1))));
}

TEST_CASE("scene loader rejects malformed scene bytes") {
    const std::array<std::byte, 4> bytes{std::byte{0x00}, std::byte{0x01}, std::byte{0x02},
                                         std::byte{0x03}};
    hbn::scene::SceneData document;
    std::string error;
    CHECK_FALSE(hbn::scene::SceneLoader::decode(bytes, document, &error));
    CHECK_FALSE(error.empty());
}