#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include <doctest/doctest.h>

#include <hbn/core/cell_id.hpp>
#include <hbn/core/ids.hpp>
#include <hbn/core/jobs.hpp>
#include <hbn/platform/platform.hpp>
#include <hbn/scene/avatar_asset.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/occlusion_query.hpp>
#include <hbn/scene/prefab.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/scene/sprite_collision.hpp>
#include <hbn/scene/sprite_geometry.hpp>
#include <hbn/scene/sprite_mask.hpp>
#include <hbn/scene/sprite_skin.hpp>
#include <hbn/scene/vfx_simulation.hpp>
#include <hbn/world/persistent_id_index.hpp>
#include <hbn/world/world.hpp>

#include <parcel/scene/component_codec.hpp>
#include <parcel/scene/scene_data.hpp>

static_assert(sizeof(hbn::SpriteRenderer) == 76);
static_assert(offsetof(hbn::SpriteRenderer, color) == 16);
static_assert(offsetof(hbn::SpriteRenderer, alphaCutoff) == 36);
static_assert(offsetof(hbn::SpriteRenderer, sortingLayer) == 40);
static_assert(offsetof(hbn::SpriteRenderer, lightLayerMask) == 52);
static_assert(offsetof(hbn::SpriteRenderer, castShadows) == 54);
static_assert(offsetof(hbn::SpriteRenderer, receiveShadows) == 55);
static_assert(offsetof(hbn::SpriteRenderer, size) == 56);
static_assert(offsetof(hbn::SpriteRenderer, drawMode) == 64);
static_assert(offsetof(hbn::SpriteRenderer, tileMode) == 65);
static_assert(offsetof(hbn::SpriteRenderer, sortPoint) == 66);
static_assert(offsetof(hbn::SpriteRenderer, maskInteraction) == 67);
static_assert(offsetof(hbn::SpriteRenderer, lit) == 68);
static_assert(offsetof(hbn::SpriteRenderer, normalMapStrength) == 72);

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

    parcel::scene::CompoundColliderComponent compound;
    compound.parts.resize(3);
    compound.parts[0].shape = parcel::scene::CompoundPartShape::Box;
    compound.parts[0].center = {0.5f, 1.0f, 0.0f};
    compound.parts[0].rotation = {0.0f, 0.3826834f, 0.0f, 0.9238795f};
    compound.parts[0].size = {1.0f, 2.0f, 0.5f};
    compound.parts[1].shape = parcel::scene::CompoundPartShape::Capsule;
    compound.parts[1].center = {-0.5f, 0.0f, 0.0f};
    compound.parts[1].size = {0.3f, 1.2f, 0.3f};
    compound.parts[2].shape = parcel::scene::CompoundPartShape::ConvexHull;
    compound.parts[2].center = {2.0f, 0.0f, 0.0f};
    compound.parts[2].size = {1.0f, 1.0f, 1.0f};
    compound.parts[2].vertices = {
        {-0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, -0.5f}, {0.0f, 0.5f, -0.5f}, {0.0f, 0.0f, 0.5f}};
    compound.revision = 4;
    compound.trigger = true;
    compound.friction = 0.35f;
    compound.restitution = 0.2f;
    compound.layer = 3;
    compound.mask = 0x00ffU;
    addComponent(scene, entityId(30), compound);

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

    parcel::scene::CharacterControllerComponent character;
    character.radius = 0.45f;
    character.height = 1.9f;
    character.mass = 80.0f;
    character.max_strength = 120.0f;
    character.max_slope_angle = 55.0f;
    character.mask = 0x00ffU;
    character.use_gravity = false;
    addComponent(scene, entityId(20), character);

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

    parcel::scene::JointComponent joint;
    joint.connected = entityId(30);
    joint.kind = parcel::scene::JointKind::Hinge;
    joint.anchor_a = {1.0f, 2.0f, 3.0f};
    joint.anchor_b = {4.0f, 5.0f, 6.0f};
    joint.axis = {0.0f, 1.0f, 0.0f};
    joint.min_distance = 0.5f;
    joint.max_distance = 2.0f;
    joint.min_angle = -0.25f;
    joint.max_angle = 0.75f;
    addComponent(scene, entityId(20), joint);

    parcel::scene::WheeledVehicleComponent vehicle;
    vehicle.chassis = entityId(30);
    vehicle.wheels.resize(2);
    vehicle.wheels[0].position = {-0.8f, 0.0f, 1.0f};
    vehicle.wheels[0].radius = 0.3f;
    vehicle.wheels[0].width = 0.2f;
    vehicle.wheels[0].suspension_min_length = 0.15f;
    vehicle.wheels[0].suspension_max_length = 0.45f;
    vehicle.wheels[0].steerable = true;
    vehicle.wheels[0].max_steer_angle = 28.0f;
    vehicle.wheels[0].brake_torque = 1200.0f;
    vehicle.wheels[0].handbrake_torque = 6000.0f;
    vehicle.wheels[0].suspension_frequency = 2.2f;
    vehicle.wheels[0].suspension_damping = 0.7f;
    vehicle.wheels[0].tire_friction = 1.4f;
    vehicle.wheels[1].position = {0.8f, 0.0f, 1.0f};
    vehicle.max_pitch_roll_angle = 0.5f;
    vehicle.max_engine_torque = 400.0f;
    vehicle.engine_idle_rpm = 900.0f;
    vehicle.engine_max_rpm = 7000.0f;
    vehicle.engine_torque_curve = {{900.0f, 0.7f}, {4200.0f, 1.0f}};
    vehicle.differential_torque_split = 0.45f;
    vehicle.anti_roll_bar_stiffness = 1800.0f;
    addComponent(scene, entityId(20), vehicle);

    parcel::scene::RagdollComponent ragdoll;
    ragdoll.bones.resize(2);
    ragdoll.bones[0].entity = entityId(20);
    ragdoll.bones[0].anchor = {1.0f, 2.0f, 3.0f};
    ragdoll.bones[0].radius = 0.1f;
    ragdoll.bones[0].half_height = 0.25f;
    ragdoll.bones[0].mass = 2.0f;
    ragdoll.bones[1].entity = entityId(30);
    ragdoll.bones[1].parent = entityId(20);
    ragdoll.bones[1].anchor = {4.0f, 5.0f, 6.0f};
    ragdoll.bones[1].radius = 0.12f;
    ragdoll.bones[1].half_height = 0.3f;
    ragdoll.bones[1].mass = 3.0f;
    ragdoll.layer = 2;
    ragdoll.mask = 0x00ffU;
    ragdoll.use_gravity = false;
    addComponent(scene, entityId(10), ragdoll);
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
    CHECK(stats.components == 20);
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
    const auto& compound = registry.get<hbn::CompoundCollider>(grand);
    REQUIRE(compound.parts.size() == 3);
    CHECK(compound.revision == 4);
    CHECK(compound.parts[0].shape == hbn::CompoundPartShape::Box);
    CHECK(compound.parts[0].center == (hbn::Vec3{0.5f, 1.0f, 0.0f}));
    CHECK(compound.parts[0].rotation.y == doctest::Approx(0.3826834f));
    CHECK(compound.parts[0].size == (hbn::Vec3{1.0f, 2.0f, 0.5f}));
    CHECK(compound.parts[1].shape == hbn::CompoundPartShape::Capsule);
    CHECK(compound.parts[2].shape == hbn::CompoundPartShape::ConvexHull);
    REQUIRE(compound.parts[2].vertices.size() == 4);
    CHECK(compound.parts[2].vertices[3] == (hbn::Vec3{0.0f, 0.0f, 0.5f}));
    CHECK(compound.trigger);
    CHECK(compound.friction == doctest::Approx(0.35f));
    CHECK(compound.restitution == doctest::Approx(0.2f));
    CHECK(compound.layer == 3);
    CHECK(compound.mask == 0x00ffU);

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
    const auto& character = registry.get<hbn::CharacterController>(child);
    CHECK(character.radius == doctest::Approx(0.45f));
    CHECK(character.height == doctest::Approx(1.9f));
    CHECK(character.mass == doctest::Approx(80.0f));
    CHECK(character.maxStrength == doctest::Approx(120.0f));
    CHECK(character.maxSlopeAngle == doctest::Approx(55.0f));
    CHECK(character.mask == 0x00ffU);
    CHECK_FALSE(character.useGravity);
    const auto& joint = registry.get<hbn::Joint>(child);
    CHECK(joint.connected == hbn::PersistentId(30));
    CHECK(joint.kind == hbn::JointKind::Hinge);
    CHECK(joint.anchorA == (hbn::Vec3{1.0f, 2.0f, 3.0f}));
    CHECK(joint.anchorB == (hbn::Vec3{4.0f, 5.0f, 6.0f}));
    CHECK(joint.axis == (hbn::Vec3{0.0f, 1.0f, 0.0f}));
    CHECK(joint.minDistance == doctest::Approx(0.5f));
    CHECK(joint.maxDistance == doctest::Approx(2.0f));
    CHECK(joint.minAngle == doctest::Approx(-0.25f));
    CHECK(joint.maxAngle == doctest::Approx(0.75f));
    const auto& vehicle = registry.get<hbn::WheeledVehicle>(child);
    CHECK(vehicle.chassis == hbn::PersistentId(30));
    REQUIRE(vehicle.wheels.size() == 2);
    CHECK(vehicle.wheels[0].position == (hbn::Vec3{-0.8f, 0.0f, 1.0f}));
    CHECK(vehicle.wheels[0].radius == doctest::Approx(0.3f));
    CHECK(vehicle.wheels[0].width == doctest::Approx(0.2f));
    CHECK(vehicle.wheels[0].steerable);
    CHECK(vehicle.wheels[0].maxSteerAngle == doctest::Approx(28.0f));
    CHECK(vehicle.wheels[0].brakeTorque == doctest::Approx(1200.0f));
    CHECK(vehicle.wheels[0].handbrakeTorque == doctest::Approx(6000.0f));
    CHECK(vehicle.wheels[0].suspensionFrequency == doctest::Approx(2.2f));
    CHECK(vehicle.wheels[0].suspensionDamping == doctest::Approx(0.7f));
    CHECK(vehicle.wheels[0].tireFriction == doctest::Approx(1.4f));
    CHECK(vehicle.wheels[1].suspensionMaxLength == doctest::Approx(0.5f));
    CHECK(vehicle.maxPitchRollAngle == doctest::Approx(0.5f));
    CHECK(vehicle.maxEngineTorque == doctest::Approx(400.0f));
    CHECK(vehicle.engineIdleRPM == doctest::Approx(900.0f));
    CHECK(vehicle.engineMaxRPM == doctest::Approx(7000.0f));
    REQUIRE(vehicle.engineTorqueCurve.size() == 2);
    CHECK(vehicle.engineTorqueCurve[1].rpm == doctest::Approx(4200.0f));
    CHECK(vehicle.differentialTorqueSplit == doctest::Approx(0.45f));
    CHECK(vehicle.antiRollBarStiffness == doctest::Approx(1800.0f));
    const auto& ragdoll = registry.get<hbn::Ragdoll>(root);
    CHECK(ragdoll.layer == 2);
    CHECK(ragdoll.mask == 0x00ffU);
    CHECK_FALSE(ragdoll.useGravity);
    CHECK(ragdoll.active);
    REQUIRE(ragdoll.bones.size() == 2);
    CHECK(ragdoll.bones[0].entity == hbn::PersistentId(20));
    CHECK(ragdoll.bones[0].anchor == (hbn::Vec3{1.0f, 2.0f, 3.0f}));
    CHECK(ragdoll.bones[0].radius == doctest::Approx(0.1f));
    CHECK(ragdoll.bones[1].entity == hbn::PersistentId(30));
    CHECK(ragdoll.bones[1].parent == hbn::PersistentId(20));
    CHECK(ragdoll.bones[1].mass == doctest::Approx(3.0f));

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

TEST_CASE("scene loader namespaces entity ids per cell slot") {
    const parcel::scene::SceneData scene = completeScene();
    const auto encoded =
        parcel::scene::EncodeScene(scene, parcel::scene::StandardComponentRegistry());
    REQUIRE(encoded);

    hbn::scene::SceneData document;
    REQUIRE(hbn::scene::SceneLoader::decode(encoded.Value(), document));

    hbn::World world;
    hbn::scene::SceneLoader loader;
    std::string error;
    hbn::scene::SceneLoadOptions first;
    first.cellSlot = 3;
    hbn::scene::SceneLoadOptions second;
    second.cellSlot = 4;
    hbn::scene::SceneLoadStats firstStats;
    hbn::scene::SceneLoadStats secondStats;

    REQUIRE_MESSAGE(loader.instantiate(document, world, first, &error, &firstStats), error);
    REQUIRE_MESSAGE(loader.instantiate(document, world, second, &error, &secondStats), error);
    CHECK(firstStats.entities == 3);
    CHECK(secondStats.entities == 3);
    CHECK(isNull(world.lookup(hbn::PersistentId(10))));

    const entt::entity firstRoot = world.lookup(hbn::makeCellEntityId(3, 10));
    const entt::entity firstChild = world.lookup(hbn::makeCellEntityId(3, 20));
    const entt::entity secondRoot = world.lookup(hbn::makeCellEntityId(4, 10));
    const entt::entity secondChild = world.lookup(hbn::makeCellEntityId(4, 20));
    REQUIRE_FALSE(isNull(firstRoot));
    REQUIRE_FALSE(isNull(firstChild));
    REQUIRE_FALSE(isNull(secondRoot));
    REQUIRE_FALSE(isNull(secondChild));

    auto& registry = world.registry();
    CHECK(registry.get<hbn::Parent>(firstChild).value == firstRoot);
    CHECK(registry.get<hbn::Parent>(secondChild).value == secondRoot);

    const auto& firstJoint = registry.get<hbn::Joint>(firstChild);
    CHECK(firstJoint.connected == hbn::makeCellEntityId(3, 30));
    const auto& secondJoint = registry.get<hbn::Joint>(secondChild);
    CHECK(secondJoint.connected == hbn::makeCellEntityId(4, 30));

    const auto& firstVehicle = registry.get<hbn::WheeledVehicle>(firstChild);
    CHECK(firstVehicle.chassis == hbn::makeCellEntityId(3, 30));
    const auto& secondVehicle = registry.get<hbn::WheeledVehicle>(secondChild);
    CHECK(secondVehicle.chassis == hbn::makeCellEntityId(4, 30));

    const auto& firstRagdoll = registry.get<hbn::Ragdoll>(firstRoot);
    REQUIRE(firstRagdoll.bones.size() == 2);
    CHECK(firstRagdoll.bones[0].entity == hbn::makeCellEntityId(3, 20));
    CHECK(firstRagdoll.bones[1].entity == hbn::makeCellEntityId(3, 30));
    CHECK(firstRagdoll.bones[1].parent == hbn::makeCellEntityId(3, 20));

    const auto& firstSkin = registry.get<hbn::SkinBinding>(firstChild);
    REQUIRE(firstSkin.joints.size() == 2);
    CHECK(firstSkin.joints[0] == hbn::makeCellEntityId(3, 20));
    CHECK(firstSkin.joints[1] == hbn::makeCellEntityId(3, 30));

    CHECK_FALSE(loader.instantiate(document, world, first, &error));
    CHECK(error.find("already exists") != std::string::npos);
    CHECK(registry.ctx().get<hbn::PersistentIdIndex>().size() == 6);
}

TEST_CASE("scene loader queues deferred instantiation") {
    const parcel::scene::SceneData scene = completeScene();
    const auto encoded =
        parcel::scene::EncodeScene(scene, parcel::scene::StandardComponentRegistry());
    REQUIRE(encoded);

    hbn::scene::SceneData document;
    REQUIRE(hbn::scene::SceneLoader::decode(encoded.Value(), document));

    hbn::World world;
    hbn::scene::SceneLoader loader;
    hbn::scene::SceneLoadOptions options;
    options.cellSlot = 5;
    hbn::scene::SceneLoadStats stats;
    std::vector<hbn::PersistentId> created;
    std::string error;
    REQUIRE(loader.instantiateDeferred(document, world, world.commands(), options, &error, &stats,
                                       &created));
    REQUIRE(created.size() == 3);
    CHECK(created.front() == hbn::makeCellEntityId(5, 10));
    CHECK(world.commands().pending() > 0);
    CHECK(isNull(world.lookup(hbn::makeCellEntityId(5, 10))));
    CHECK(world.registry().view<hbn::Name>().size() == 0);

    world.endFrame();
    CHECK(world.commands().pending() == 0);
    CHECK(stats.entities == 3);
    CHECK(stats.components == 20);

    const entt::entity root = world.lookup(hbn::makeCellEntityId(5, 10));
    const entt::entity child = world.lookup(hbn::makeCellEntityId(5, 20));
    const entt::entity grand = world.lookup(hbn::makeCellEntityId(5, 30));
    REQUIRE_FALSE(isNull(root));
    REQUIRE_FALSE(isNull(child));
    REQUIRE_FALSE(isNull(grand));
    CHECK(world.registry().get<hbn::Name>(root).value == "Root");
    CHECK(world.registry().get<hbn::Parent>(child).value == root);
    CHECK(world.registry().get<hbn::Parent>(grand).value == child);
    CHECK(world.registry().get<hbn::Children>(root).value.front() == child);
    CHECK(world.registry().get<hbn::Children>(child).value.front() == grand);
    CHECK(world.registry().get<hbn::Joint>(child).connected == hbn::makeCellEntityId(5, 30));
    CHECK(world.registry().get<hbn::WheeledVehicle>(child).chassis == hbn::makeCellEntityId(5, 30));
    CHECK(world.registry().get<hbn::Ragdoll>(root).bones[0].entity == hbn::makeCellEntityId(5, 20));
    CHECK(world.registry().get<hbn::SkinBinding>(child).joints[1] == hbn::makeCellEntityId(5, 30));
    REQUIRE(world.registry().all_of<hbn::MorphWeights>(child));
    CHECK(world.registry().get<hbn::MorphWeights>(child).weights[1] == doctest::Approx(0.5f));
    CHECK(world.allocateId() == hbn::PersistentId(31));
}

TEST_CASE("deferred instantiation preserves sprite masks") {
    parcel::scene::SceneData scene;
    parcel::scene::SceneEntityRecord record;
    record.id = entityId(10);
    record.name = "Mask";
    scene.entities.push_back(record);

    parcel::scene::SpriteMaskComponent mask;
    mask.sprite = guid(41);
    mask.alpha_cutoff = 0.25f;
    mask.front_range = 3;
    mask.back_range = 2;
    mask.enabled = false;
    addComponent(scene, entityId(10), mask);

    const auto encoded =
        parcel::scene::EncodeScene(scene, parcel::scene::StandardComponentRegistry());
    REQUIRE_MESSAGE(encoded, encoded.GetError());
    hbn::scene::SceneData document;
    std::string error;
    REQUIRE(hbn::scene::SceneLoader::decode(encoded.Value(), document, &error));

    hbn::World world;
    hbn::scene::SceneLoader loader;
    REQUIRE_MESSAGE(loader.instantiateDeferred(document, world, world.commands(), &error), error);
    world.endFrame();

    const entt::entity entity = world.lookup(hbn::PersistentId(10));
    REQUIRE_FALSE(isNull(entity));
    REQUIRE(world.registry().all_of<hbn::SpriteMask>(entity));
    const hbn::SpriteMask& loaded = world.registry().get<hbn::SpriteMask>(entity);
    CHECK(loaded.sprite.bytes[0] == 41);
    CHECK(loaded.sprite.bytes[15] == 0x5a);
    CHECK(loaded.alphaCutoff == doctest::Approx(0.25f));
    CHECK(loaded.frontRange == 3);
    CHECK(loaded.backRange == 2);
    CHECK_FALSE(loaded.enabled);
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

    const entt::entity firstAudio = first.lookup(hbn::PersistentId(30));
    REQUIRE_FALSE(isNull(firstAudio));
    auto& firstSource = first.registry().get<hbn::AudioSource>(firstAudio);
    firstSource.bus = hbn::AudioBus::Music;
    firstSource.priority = 7;
    firstSource.occlusionEnabled = true;
    firstSource.occlusionGain = 0.35f;
    firstSource.occlusionLowPassGain = 0.6f;
    firstSource.occlusionLowPassGainHighFrequency = 0.2f;
    hbn::AudioReverbZone firstZone;
    firstZone.halfExtents = {2.0f, 3.0f, 4.0f};
    firstZone.preset = hbn::AudioReverbPreset::Room;
    firstZone.priority = 3;
    firstZone.transitionSeconds = 0.25f;
    first.registry().emplace<hbn::AudioReverbZone>(firstAudio, firstZone);

    hbn::scene::SceneData saved;
    hbn::scene::SceneSaveStats saveStats;
    std::string error;
    hbn::scene::SceneSettingsReferences references;
    references.shadowSettings.bytes[0] = 0x33;
    references.shadowSettings.bytes[15] = 0x44;
    REQUIRE(hbn::scene::SceneWriter::write(first, references, saved, &error, &saveStats));
    CHECK(saveStats.entities == 3);
    CHECK(saveStats.components == 21);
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
    CHECK(reloadStats.components == 21);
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
    const auto& reloadedSource = registry.get<hbn::AudioSource>(firstGrand);
    CHECK(reloadedSource.bus == hbn::AudioBus::Music);
    CHECK(reloadedSource.priority == 7);
    CHECK(reloadedSource.occlusionEnabled);
    CHECK(reloadedSource.occlusionGain == doctest::Approx(0.35f));
    CHECK(reloadedSource.occlusionLowPassGain == doctest::Approx(0.6f));
    CHECK(reloadedSource.occlusionLowPassGainHighFrequency == doctest::Approx(0.2f));
    const auto& reloadedZone = registry.get<hbn::AudioReverbZone>(firstGrand);
    CHECK(reloadedZone.halfExtents == (hbn::Vec3{2.0f, 3.0f, 4.0f}));
    CHECK(reloadedZone.preset == hbn::AudioReverbPreset::Room);
    CHECK(reloadedZone.priority == 3);
    CHECK(reloadedZone.transitionSeconds == doctest::Approx(0.25f));
    CHECK_FALSE(registry.all_of<hbn::Script>(firstGrand));
    CHECK_FALSE(registry.get<hbn::AudioListener>(firstRoot).enabled);
    CHECK(registry.get<hbn::RigidBody>(firstChild).mass == doctest::Approx(2.5f));
    CHECK(registry.get<hbn::Collider>(firstChild).shape == hbn::ColliderShape::Capsule);
    const auto& reloadedCharacter = registry.get<hbn::CharacterController>(firstChild);
    CHECK(reloadedCharacter.radius == doctest::Approx(0.45f));
    CHECK(reloadedCharacter.height == doctest::Approx(1.9f));
    CHECK(reloadedCharacter.mass == doctest::Approx(80.0f));
    CHECK(reloadedCharacter.maxStrength == doctest::Approx(120.0f));
    CHECK(reloadedCharacter.maxSlopeAngle == doctest::Approx(55.0f));
    CHECK(reloadedCharacter.mask == 0x00ffU);
    CHECK_FALSE(reloadedCharacter.useGravity);
    const auto& reloadedJoint = registry.get<hbn::Joint>(firstChild);
    CHECK(reloadedJoint.connected == hbn::PersistentId(30));
    CHECK(reloadedJoint.kind == hbn::JointKind::Hinge);
    CHECK(reloadedJoint.anchorA == (hbn::Vec3{1.0f, 2.0f, 3.0f}));
    CHECK(reloadedJoint.anchorB == (hbn::Vec3{4.0f, 5.0f, 6.0f}));
    CHECK(reloadedJoint.axis == (hbn::Vec3{0.0f, 1.0f, 0.0f}));
    CHECK(reloadedJoint.minDistance == doctest::Approx(0.5f));
    CHECK(reloadedJoint.maxDistance == doctest::Approx(2.0f));
    CHECK(reloadedJoint.minAngle == doctest::Approx(-0.25f));
    CHECK(reloadedJoint.maxAngle == doctest::Approx(0.75f));
    const auto& reloadedVehicle = registry.get<hbn::WheeledVehicle>(firstChild);
    CHECK(reloadedVehicle.chassis == hbn::PersistentId(30));
    REQUIRE(reloadedVehicle.wheels.size() == 2);
    CHECK(reloadedVehicle.wheels[0].steerable);
    CHECK(reloadedVehicle.wheels[0].maxSteerAngle == doctest::Approx(28.0f));
    CHECK(reloadedVehicle.wheels[0].tireFriction == doctest::Approx(1.4f));
    CHECK(reloadedVehicle.maxEngineTorque == doctest::Approx(400.0f));
    CHECK(reloadedVehicle.engineMaxRPM == doctest::Approx(7000.0f));
    REQUIRE(reloadedVehicle.engineTorqueCurve.size() == 2);
    CHECK(reloadedVehicle.engineTorqueCurve[0].torqueRatio == doctest::Approx(0.7f));
    CHECK(reloadedVehicle.differentialTorqueSplit == doctest::Approx(0.45f));
    CHECK(reloadedVehicle.antiRollBarStiffness == doctest::Approx(1800.0f));
    const auto& reloadedRagdoll = registry.get<hbn::Ragdoll>(firstRoot);
    REQUIRE(reloadedRagdoll.bones.size() == 2);
    CHECK(reloadedRagdoll.bones[0].entity == hbn::PersistentId(20));
    CHECK(reloadedRagdoll.bones[1].parent == hbn::PersistentId(20));
    CHECK(reloadedRagdoll.bones[1].anchor == (hbn::Vec3{4.0f, 5.0f, 6.0f}));
    CHECK_FALSE(reloadedRagdoll.useGravity);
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

TEST_CASE("scene round trips double-sided mesh collision settings") {
    hbn::World source;
    const hbn::PersistentId entityId = source.commands().create();
    source.endFrame();
    const entt::entity entity = source.lookup(entityId);
    source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
    hbn::Collider collider;
    collider.shape = hbn::ColliderShape::Mesh;
    source.registry().emplace<hbn::Collider>(entity, collider);
    hbn::MeshCollisionSettings settings;
    settings.doubleSided = true;
    settings.convex = true;
    settings.walkable = true;
    source.registry().emplace<hbn::MeshCollisionSettings>(entity, settings);

    hbn::scene::SceneData saved;
    std::string error;
    REQUIRE(hbn::scene::SceneWriter::write(source, {}, saved, &error));
    std::vector<std::byte> bytes;
    REQUIRE(hbn::scene::SceneWriter::encode(saved, bytes, &error));
    hbn::scene::SceneData reloaded;
    REQUIRE(hbn::scene::SceneLoader::decode(bytes, reloaded, &error));
    hbn::World target;
    hbn::scene::SceneLoader loader;
    REQUIRE(loader.instantiate(reloaded, target, &error));

    const entt::entity targetEntity = target.lookup(entityId);
    REQUIRE_FALSE(isNull(targetEntity));
    REQUIRE(target.registry().all_of<hbn::MeshCollisionSettings>(targetEntity));
    const auto& read = target.registry().get<hbn::MeshCollisionSettings>(targetEntity);
    CHECK(read.doubleSided);
    CHECK(read.convex);
    CHECK(read.walkable);
}

TEST_CASE("scene round trips a convex hull collider") {
    hbn::World source;
    const hbn::PersistentId entityId =
        source.commands().create({}, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            hbn::Collider collider;
            collider.shape = hbn::ColliderShape::ConvexHull;
            collider.size = {1.0f, 2.0f, 3.0f};
            source.registry().emplace<hbn::Collider>(entity, collider);
        });
    source.endFrame();

    hbn::scene::SceneData saved;
    std::string error;
    REQUIRE(hbn::scene::SceneWriter::write(source, {}, saved, &error));
    std::vector<std::byte> bytes;
    REQUIRE(hbn::scene::SceneWriter::encode(saved, bytes, &error));
    hbn::scene::SceneData reloaded;
    REQUIRE(hbn::scene::SceneLoader::decode(bytes, reloaded, &error));
    hbn::World target;
    hbn::scene::SceneLoader loader;
    REQUIRE(loader.instantiate(reloaded, target, &error));

    const entt::entity targetEntity = target.lookup(entityId);
    REQUIRE_FALSE(isNull(targetEntity));
    const auto& collider = target.registry().get<hbn::Collider>(targetEntity);
    CHECK(collider.shape == hbn::ColliderShape::ConvexHull);
    CHECK(collider.size == (hbn::Vec3{1.0f, 2.0f, 3.0f}));
}

TEST_CASE("scene writer preserves sibling order") {
    hbn::World source;
    const hbn::PersistentId root =
        source.commands().create({}, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Root"});
        });
    source.endFrame();
    const hbn::PersistentId first =
        source.commands().create(root, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"First"});
        });
    const hbn::PersistentId second =
        source.commands().create(root, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Second"});
        });
    source.endFrame();
    const entt::entity sourceRoot = source.lookup(root);
    REQUIRE_FALSE(isNull(sourceRoot));
    auto& sourceChildren = source.registry().get_or_emplace<hbn::Children>(sourceRoot);
    sourceChildren.value = {source.lookup(second), source.lookup(first)};

    hbn::scene::SceneData saved;
    std::string error;
    REQUIRE(hbn::scene::SceneWriter::write(source, {}, saved, &error));
    std::vector<std::byte> bytes;
    REQUIRE(hbn::scene::SceneWriter::encode(saved, bytes, &error));
    hbn::scene::SceneData reloaded;
    REQUIRE(hbn::scene::SceneLoader::decode(bytes, reloaded, &error));
    hbn::World target;
    hbn::scene::SceneLoader loader;
    REQUIRE(loader.instantiate(reloaded, target, &error));

    const entt::entity targetRoot = target.lookup(root);
    const entt::entity targetFirst = target.lookup(first);
    const entt::entity targetSecond = target.lookup(second);
    REQUIRE_FALSE(isNull(targetRoot));
    REQUIRE_FALSE(isNull(targetFirst));
    REQUIRE_FALSE(isNull(targetSecond));
    const auto& targetChildren = target.registry().get<hbn::Children>(targetRoot);
    REQUIRE(targetChildren.value.size() == 2);
    CHECK(targetChildren.value[0] == targetSecond);
    CHECK(targetChildren.value[1] == targetFirst);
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
    CHECK(stats.components == 19);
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
TEST_CASE("scene writer saves one cell with local ids") {
    hbn::World world;
    const hbn::PersistentId rootId = hbn::makeCellEntityId(1, 10);
    const hbn::PersistentId childId = hbn::makeCellEntityId(1, 20);
    const hbn::PersistentId otherCellId = hbn::makeCellEntityId(2, 10);
    const hbn::PersistentId globalId(99);
    world.commands().createWithId(rootId);
    world.commands().createWithId(childId, rootId);
    world.commands().createWithId(otherCellId);
    world.commands().createWithId(globalId);
    world.endFrame();

    const entt::entity root = world.lookup(rootId);
    const entt::entity child = world.lookup(childId);
    REQUIRE_FALSE(isNull(root));
    REQUIRE_FALSE(isNull(child));
    world.registry().emplace<hbn::Name>(root, hbn::Name{"CellRoot"});
    world.registry().emplace<hbn::LocalTransform>(root, hbn::LocalTransform{});
    hbn::Joint joint;
    joint.connected = childId;
    world.registry().emplace<hbn::Joint>(root, joint);
    world.registry().emplace<hbn::Name>(child, hbn::Name{"CellChild"});
    hbn::NavMeshVolume cellVolume;
    cellVolume.extents = hbn::Vec3{16.0f, 4.0f, 16.0f};
    world.registry().emplace<hbn::NavMeshVolume>(root, cellVolume);
    hbn::NavAgent cellAgent;
    cellAgent.speed = 4.25f;
    world.registry().emplace<hbn::NavAgent>(child, cellAgent);
    hbn::BehaviorTreeAgent cellBehavior;
    cellBehavior.asset.bytes[0] = 0x77;
    world.registry().emplace<hbn::BehaviorTreeAgent>(child, cellBehavior);
    hbn::AnimationGraph cellGraph;
    cellGraph.enabled = true;
    cellGraph.parameters = {{"speed", hbn::AnimationParameterType::Float, 2.0F, false}};
    hbn::AnimationGraphLayer cellLayer;
    cellLayer.name = "CellBase";
    hbn::AnimationGraphState cellState;
    cellState.name = "idle";
    cellState.clipIndex = 2;
    cellLayer.states.push_back(cellState);
    cellGraph.layers.push_back(cellLayer);
    world.registry().emplace<hbn::AnimationGraph>(child, std::move(cellGraph));
    hbn::AnimatorController cellController;
    cellController.controller.bytes[0] = 0x78;
    cellController.enabled = false;
    world.registry().emplace<hbn::AnimatorController>(child, cellController);

    hbn::scene::SceneData saved;
    hbn::scene::SceneSaveStats saveStats;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::writeCell(world, 1, {}, saved, &error, &saveStats),
                    error);
    CHECK(saveStats.entities == 2);

    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(saved, bytes, &error), error);
    hbn::scene::SceneData decoded;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader::decode(bytes, decoded, &error), error);
    hbn::World target;
    hbn::scene::SceneLoader loader;
    hbn::scene::SceneLoadOptions options;
    options.cellSlot = 1;
    hbn::scene::SceneLoadStats loadStats;
    REQUIRE_MESSAGE(loader.instantiate(decoded, target, options, &error, &loadStats), error);
    CHECK(loadStats.entities == 2);

    const entt::entity targetRoot = target.lookup(rootId);
    const entt::entity targetChild = target.lookup(childId);
    REQUIRE_FALSE(isNull(targetRoot));
    REQUIRE_FALSE(isNull(targetChild));
    CHECK(isNull(target.lookup(otherCellId)));
    CHECK(isNull(target.lookup(globalId)));
    REQUIRE(target.registry().all_of<hbn::Parent>(targetChild));
    CHECK(target.registry().get<hbn::Parent>(targetChild).value == targetRoot);
    REQUIRE(target.registry().all_of<hbn::Joint>(targetRoot));
    CHECK(target.registry().get<hbn::Joint>(targetRoot).connected ==
          target.persistentId(targetChild));
    REQUIRE(target.registry().all_of<hbn::NavMeshVolume>(targetRoot));
    CHECK(target.registry().get<hbn::NavMeshVolume>(targetRoot).extents == cellVolume.extents);
    REQUIRE(target.registry().all_of<hbn::NavAgent>(targetChild));
    CHECK(target.registry().get<hbn::NavAgent>(targetChild).speed == cellAgent.speed);
    REQUIRE(target.registry().all_of<hbn::BehaviorTreeAgent>(targetChild));
    CHECK(target.registry().get<hbn::BehaviorTreeAgent>(targetChild).asset == cellBehavior.asset);
    REQUIRE(target.registry().all_of<hbn::AnimationGraph>(targetChild));
    const hbn::AnimationGraph& targetGraph =
        target.registry().get<hbn::AnimationGraph>(targetChild);
    REQUIRE(targetGraph.layers.size() == 1);
    CHECK(targetGraph.layers[0].name == "CellBase");
    CHECK(targetGraph.layers[0].states[0].clipIndex == 2);
    REQUIRE(target.registry().all_of<hbn::AnimatorController>(targetChild));
    CHECK_FALSE(target.registry().get<hbn::AnimatorController>(targetChild).enabled);

    const auto files = hbn::platform::createFileSystem();
    REQUIRE(files != nullptr);
    std::error_code fsError;
    const std::filesystem::path directory =
        std::filesystem::temp_directory_path(fsError) / "hbn_scene_save_cell_test";
    REQUIRE_FALSE(fsError);
    std::filesystem::remove_all(directory, fsError);
    fsError.clear();
    REQUIRE(files->createDirectories(directory.string()).hasValue());
    const std::string cellPath = (directory / "cell.hbns").string();
    hbn::scene::SceneSaveStats cellSaveStats;
    REQUIRE_MESSAGE(
        hbn::scene::SceneWriter::saveCell(world, 1, {}, cellPath, *files, &error, &cellSaveStats),
        error);
    CHECK(cellSaveStats.entities == 2);
    const auto cellBytes = files->readFile(cellPath);
    REQUIRE(cellBytes.hasValue());
    hbn::scene::SceneData reloadedCell;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader::decode(cellBytes.value(), reloadedCell, &error),
                    error);
    hbn::World reloadedWorld;
    REQUIRE_MESSAGE(loader.instantiate(reloadedCell, reloadedWorld, options, &error), error);
    CHECK_FALSE(isNull(reloadedWorld.lookup(rootId)));
    CHECK_FALSE(isNull(reloadedWorld.lookup(childId)));
    std::filesystem::remove_all(directory, fsError);

    hbn::scene::SceneData globalScene;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::writeCell(world, 0, {}, globalScene, &error), error);
    std::vector<std::byte> globalBytes;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(globalScene, globalBytes, &error), error);
    hbn::scene::SceneData globalDecoded;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader::decode(globalBytes, globalDecoded, &error), error);
    hbn::World globalTarget;
    REQUIRE_MESSAGE(loader.instantiate(globalDecoded, globalTarget, &error), error);
    CHECK_FALSE(isNull(globalTarget.lookup(globalId)));
    CHECK(isNull(globalTarget.lookup(rootId)));

    hbn::Joint crossCellJoint;
    crossCellJoint.connected = otherCellId;
    world.registry().emplace_or_replace<hbn::Joint>(child, crossCellJoint);
    hbn::scene::SceneData crossCellScene;
    std::string crossCellError;
    CHECK_FALSE(hbn::scene::SceneWriter::writeCell(world, 1, {}, crossCellScene, &crossCellError));
    CHECK(crossCellError.find("outside the cell") != std::string::npos);
}

TEST_CASE("sprite geometry builds simple and sliced quads") {
    hbn::scene::SpriteGeometryDesc desc;
    desc.sourceRectPixels = hbn::Vec4{0.0F, 0.0F, 32.0F, 32.0F};
    desc.pixelsPerUnit = 16.0F;
    desc.targetSize = hbn::Vec2{4.0F, 4.0F};
    desc.pivot = hbn::Vec2{0.5F, 0.5F};

    hbn::scene::SpriteGeometry simple = hbn::scene::buildSpriteGeometry(desc);
    CHECK(simple.quads.size() == 1);
    CHECK(simple.vertices.size() == 4);
    CHECK(simple.indices.size() == 6);
    CHECK(simple.quads.front().rect == (hbn::Vec4{-2.0F, -2.0F, 4.0F, 4.0F}));

    desc.drawMode = hbn::SpriteDrawMode::Sliced;
    desc.borderPixels = hbn::Vec4{8.0F, 8.0F, 8.0F, 8.0F};
    const hbn::scene::SpriteGeometry sliced = hbn::scene::buildSpriteGeometry(desc);
    CHECK(sliced.quads.size() == 9);
    CHECK(sliced.vertices.size() == 36);
    CHECK(sliced.indices.size() == 54);
    CHECK(sliced.quads.front().rect == (hbn::Vec4{-2.0F, -2.0F, 0.5F, 0.5F}));
    CHECK(sliced.quads.front().uvRect == (hbn::Vec4{0.015625F, 0.765625F, 0.234375F, 0.984375F}));
}

TEST_CASE("sprite skin deforms control lattice with two and four bones") {
    hbn::asset::SpriteView view;
    view.rect = hbn::Vec4{0.0F, 0.0F, 16.0F, 16.0F};
    view.pivot = hbn::Vec2{0.5F, 0.5F};
    view.pixelsPerUnit = 16.0F;
    view.textureWidth = 16;
    view.textureHeight = 16;
    view.valid = true;
    view.bones = {{"left", "Left", "", {0.0F, 8.0F}, 0.0F, 1.0F},
                  {"right", "Right", "", {16.0F, 8.0F}, 0.0F, 1.0F}};
    view.skin.columns = 1;
    view.skin.rows = 1;
    view.skin.vertices.resize(4);
    for (std::size_t index = 0; index < view.skin.vertices.size(); ++index) {
        view.skin.vertices[index].count = 1;
        view.skin.vertices[index].influences[0] =
            hbn::asset::SpriteSkinWeightView{static_cast<std::uint16_t>(index % 2U), 1.0F};
    }
    hbn::SpriteRenderer renderer;
    renderer.size = hbn::Vec2{1.0F, 1.0F};
    const hbn::scene::SpriteGeometry geometry = hbn::scene::buildSpriteGeometry(view, renderer);
    REQUIRE(geometry.quads.size() == 1);
    std::vector<hbn::Mat4> bind;
    REQUIRE(hbn::scene::buildSpriteBoneBindMatrices(view, hbn::Mat4::identity(),
                                                    geometry.targetSize, bind));
    std::vector<hbn::scene::SpriteSkinQuad> rest;
    REQUIRE(hbn::scene::buildSpriteSkinGeometry(view, geometry, hbn::Mat4::identity(), false, false,
                                                bind, rest));
    REQUIRE(rest.size() == 1);
    CHECK(rest[0][0].x == doctest::Approx(-0.5F));
    CHECK(rest[0][1].x == doctest::Approx(0.5F));

    std::vector<hbn::Mat4> posed = bind;
    posed[1].values[12] += 0.25F;
    std::vector<hbn::scene::SpriteSkinQuad> deformed;
    REQUIRE(hbn::scene::buildSpriteSkinGeometry(view, geometry, hbn::Mat4::identity(), false, false,
                                                posed, deformed));
    CHECK(deformed[0][0].x == doctest::Approx(-0.5F));
    CHECK(deformed[0][1].x == doctest::Approx(0.75F));
    CHECK(deformed[0][2].x == doctest::Approx(0.75F));
    CHECK(deformed[0][3].x == doctest::Approx(-0.5F));

    view.bones = {{"tl", "TL", "", {0.0F, 0.0F}, 0.0F, 1.0F},
                  {"tr", "TR", "", {16.0F, 0.0F}, 0.0F, 1.0F},
                  {"bl", "BL", "", {0.0F, 16.0F}, 0.0F, 1.0F},
                  {"br", "BR", "", {16.0F, 16.0F}, 0.0F, 1.0F}};
    view.skin.vertices.resize(4);
    for (std::size_t index = 0; index < 4; ++index) {
        view.skin.vertices[index].count = 1;
        view.skin.vertices[index].influences[0] =
            hbn::asset::SpriteSkinWeightView{static_cast<std::uint16_t>(index), 1.0F};
    }
    std::vector<hbn::Mat4> fourBind;
    REQUIRE(hbn::scene::buildSpriteBoneBindMatrices(view, hbn::Mat4::identity(),
                                                    geometry.targetSize, fourBind));
    std::vector<hbn::Mat4> fourPosed = fourBind;
    fourPosed[1].values[13] += 0.5F;
    std::vector<hbn::scene::SpriteSkinQuad> fourDeformed;
    REQUIRE(hbn::scene::buildSpriteSkinGeometry(view, geometry, hbn::Mat4::identity(), false, false,
                                                fourPosed, fourDeformed));
    CHECK(fourDeformed[0][0].y == doctest::Approx(-0.5F));
    CHECK(fourDeformed[0][1].y == doctest::Approx(-0.5F));
    CHECK(fourDeformed[0][2].y == doctest::Approx(1.0F));
    CHECK(fourDeformed[0][3].y == doctest::Approx(0.5F));

    hbn::asset::SpriteView staticView = view;
    staticView.skin = {};
    std::vector<hbn::scene::SpriteSkinQuad> unused;
    std::string error;
    CHECK_FALSE(hbn::scene::buildSpriteSkinGeometry(staticView, geometry, hbn::Mat4::identity(),
                                                    false, false, fourBind, unused, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("sprite skin collision follows the deformed pose") {
    hbn::asset::SpriteView view;
    view.rect = hbn::Vec4{0.0F, 0.0F, 16.0F, 16.0F};
    view.pivot = hbn::Vec2{0.5F, 0.5F};
    view.pixelsPerUnit = 16.0F;
    view.textureWidth = 16;
    view.textureHeight = 16;
    view.valid = true;
    view.bones = {{"left", "Left", "", {0.0F, 8.0F}, 0.0F, 1.0F},
                  {"right", "Right", "", {16.0F, 8.0F}, 0.0F, 1.0F}};
    view.skin.columns = 1;
    view.skin.rows = 1;
    view.skin.vertices.resize(4);
    for (std::size_t index = 0; index < view.skin.vertices.size(); ++index) {
        view.skin.vertices[index].count = 1;
        view.skin.vertices[index].influences[0] =
            hbn::asset::SpriteSkinWeightView{static_cast<std::uint16_t>(index % 2U), 1.0F};
    }
    hbn::SpriteRenderer renderer;
    renderer.size = hbn::Vec2{1.0F, 1.0F};
    const hbn::scene::SpriteGeometry geometry = hbn::scene::buildSpriteGeometry(view, renderer);

    hbn::MeshCollision restCollision;
    REQUIRE(hbn::scene::buildSpriteCollisionMesh(view, renderer, 7, restCollision));
    REQUIRE(restCollision.vertices.size() == 4);

    std::vector<hbn::Mat4> bind;
    REQUIRE(hbn::scene::buildSpriteBoneBindMatrices(view, hbn::Mat4::identity(),
                                                    geometry.targetSize, bind));
    hbn::MeshCollision restPoseCollision;
    REQUIRE(hbn::scene::buildSpriteSkinnedCollisionMesh(view, geometry, hbn::Mat4::identity(),
                                                        false, false, bind, restCollision,
                                                        restPoseCollision));
    CHECK(restPoseCollision.indices == restCollision.indices);
    REQUIRE(restPoseCollision.vertices.size() == restCollision.vertices.size());

    hbn::Mat4 translatedWorld = hbn::Mat4::identity();
    translatedWorld.values[12] = 4.0F;
    translatedWorld.values[13] = -3.0F;
    std::vector<hbn::Mat4> translatedBind;
    REQUIRE(hbn::scene::buildSpriteBoneBindMatrices(view, translatedWorld, geometry.targetSize,
                                                    translatedBind));
    hbn::MeshCollision translatedCollision;
    REQUIRE(hbn::scene::buildSpriteSkinnedCollisionMesh(view, geometry, translatedWorld, false,
                                                        false, translatedBind, restCollision,
                                                        translatedCollision));
    REQUIRE(translatedCollision.vertices.size() == restPoseCollision.vertices.size());
    for (std::size_t index = 0; index < translatedCollision.vertices.size(); ++index) {
        CHECK(translatedCollision.vertices[index].x ==
              doctest::Approx(restPoseCollision.vertices[index].x));
        CHECK(translatedCollision.vertices[index].y ==
              doctest::Approx(restPoseCollision.vertices[index].y));
    }

    hbn::SpriteRenderer flippedRenderer = renderer;
    flippedRenderer.flipX = true;
    const hbn::scene::SpriteGeometry flippedGeometry =
        hbn::scene::buildSpriteGeometry(view, flippedRenderer);
    hbn::MeshCollision flippedRest;
    REQUIRE(hbn::scene::buildSpriteCollisionMesh(view, flippedRenderer, 7, flippedRest));
    std::vector<hbn::Mat4> flippedBind;
    REQUIRE(hbn::scene::buildSpriteBoneBindMatrices(view, hbn::Mat4::identity(),
                                                    flippedGeometry.targetSize, flippedBind,
                                                    nullptr, true, false));
    hbn::MeshCollision flippedCollision;
    REQUIRE(hbn::scene::buildSpriteSkinnedCollisionMesh(
        view, flippedGeometry, hbn::Mat4::identity(), true, false, flippedBind, flippedRest,
        flippedCollision));
    REQUIRE(flippedCollision.vertices.size() == flippedRest.vertices.size());
    for (std::size_t index = 0; index < flippedCollision.vertices.size(); ++index) {
        CHECK(flippedCollision.vertices[index].x == doctest::Approx(flippedRest.vertices[index].x));
        CHECK(flippedCollision.vertices[index].y == doctest::Approx(flippedRest.vertices[index].y));
    }

    std::vector<hbn::Mat4> posed = bind;
    posed[1].values[12] += 0.25F;
    hbn::MeshCollision skinnedCollision;
    REQUIRE(hbn::scene::buildSpriteSkinnedCollisionMesh(view, geometry, hbn::Mat4::identity(),
                                                        false, false, posed, restCollision,
                                                        skinnedCollision));
    float minimumX = 1.0e9F;
    float maximumX = -1.0e9F;
    for (const hbn::Vec3& vertex : skinnedCollision.vertices) {
        minimumX = std::min(minimumX, vertex.x);
        maximumX = std::max(maximumX, vertex.x);
        CHECK(vertex.z == doctest::Approx(0.0F));
    }
    CHECK(minimumX == doctest::Approx(-0.5F));
    CHECK(maximumX == doctest::Approx(0.75F));
    CHECK(skinnedCollision.revision != restPoseCollision.revision);

    hbn::asset::SpriteView staticView = view;
    staticView.skin = {};
    hbn::MeshCollision unused;
    std::string error;
    CHECK_FALSE(hbn::scene::buildSpriteSkinnedCollisionMesh(staticView, geometry,
                                                            hbn::Mat4::identity(), false, false,
                                                            posed, restCollision, unused, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("sprite geometry derives UVs from an atlas page rect") {
    hbn::asset::SpriteView view;
    view.rect = hbn::Vec4{8.0F, 4.0F, 16.0F, 8.0F};
    view.pixelsPerUnit = 16.0F;
    view.pivot = hbn::Vec2{0.5F, 0.5F};
    view.textureWidth = 64;
    view.textureHeight = 32;
    view.valid = true;
    hbn::SpriteRenderer renderer;
    renderer.size = hbn::Vec2{1.0F, 0.5F};

    const hbn::scene::SpriteGeometry geometry = hbn::scene::buildSpriteGeometry(view, renderer);
    REQUIRE(geometry.quads.size() == 1);
    CHECK(geometry.quads.front().uvRect.x == doctest::Approx(0.125F));
    CHECK(geometry.quads.front().uvRect.y == doctest::Approx(0.125F));
    CHECK(geometry.quads.front().uvRect.z == doctest::Approx(0.375F));
    CHECK(geometry.quads.front().uvRect.w == doctest::Approx(0.375F));
}

TEST_CASE("sprite geometry clamps oversized source borders") {
    hbn::scene::SpriteGeometryDesc desc;
    desc.sourceRectPixels = hbn::Vec4{0.0F, 0.0F, 32.0F, 32.0F};
    desc.pixelsPerUnit = 16.0F;
    desc.targetSize = hbn::Vec2{4.0F, 4.0F};
    desc.pivot = hbn::Vec2{0.5F, 0.5F};
    desc.drawMode = hbn::SpriteDrawMode::Sliced;
    desc.borderPixels = hbn::Vec4{24.0F, 24.0F, 24.0F, 24.0F};

    const hbn::scene::SpriteGeometry geometry = hbn::scene::buildSpriteGeometry(desc);
    CHECK(geometry.quads.size() == 4);
    CHECK(geometry.vertices.size() == 16);
    CHECK(geometry.indices.size() == 24);
    CHECK(geometry.quads.front().rect == (hbn::Vec4{-2.0F, -2.0F, 1.0F, 1.0F}));
    CHECK(geometry.quads.back().rect.x == doctest::Approx(1.0F));
    CHECK(geometry.quads.back().rect.y == doctest::Approx(1.0F));
}

TEST_CASE("sprite geometry tiles sliced edge and center regions") {
    hbn::scene::SpriteGeometryDesc desc;
    desc.sourceRectPixels = hbn::Vec4{0.0F, 0.0F, 32.0F, 32.0F};
    desc.pixelsPerUnit = 16.0F;
    desc.targetSize = hbn::Vec2{4.0F, 4.0F};
    desc.pivot = hbn::Vec2{0.5F, 0.5F};
    desc.drawMode = hbn::SpriteDrawMode::Tiled;
    desc.borderPixels = hbn::Vec4{8.0F, 8.0F, 8.0F, 8.0F};

    const hbn::scene::SpriteGeometry geometry = hbn::scene::buildSpriteGeometry(desc);
    CHECK(geometry.quads.size() == 25);
    CHECK(geometry.vertices.size() == 100);
    CHECK(geometry.indices.size() == 150);
    CHECK(geometry.quads[8].rect == (hbn::Vec4{-1.5F, -1.5F, 1.0F, 1.0F}));

    desc.targetSize = hbn::Vec2{4.2F, 4.2F};
    desc.tileMode = hbn::SpriteTileMode::Adaptive;
    const hbn::scene::SpriteGeometry adaptive = hbn::scene::buildSpriteGeometry(desc);
    CHECK(adaptive.quads.size() == 36);
    CHECK(adaptive.quads[10].rect.z == doctest::Approx(0.8F));
    CHECK(adaptive.quads[10].rect.w == doctest::Approx(0.8F));
}

TEST_CASE("sprite geometry swaps asymmetric borders when flipped") {
    hbn::asset::SpriteView view;
    view.rect = hbn::Vec4{0.0F, 0.0F, 16.0F, 16.0F};
    view.border = hbn::Vec4{2.0F, 4.0F, 6.0F, 8.0F};
    view.pixelsPerUnit = 16.0F;
    view.pivot = hbn::Vec2{0.5F, 0.5F};
    view.textureWidth = 16;
    view.textureHeight = 16;
    view.valid = true;
    hbn::SpriteRenderer renderer;
    renderer.drawMode = hbn::SpriteDrawMode::Sliced;
    renderer.size = hbn::Vec2{3.0F, 1.0F};

    const hbn::scene::SpriteGeometry normal = hbn::scene::buildSpriteGeometry(view, renderer);
    CHECK(normal.quads.front().rect.z == doctest::Approx(0.125F));
    CHECK(normal.quads.front().rect.w == doctest::Approx(0.25F));

    renderer.flipX = true;
    renderer.flipY = true;
    const hbn::scene::SpriteGeometry flipped = hbn::scene::buildSpriteGeometry(view, renderer);
    CHECK(flipped.quads.front().rect.z == doctest::Approx(0.375F));
    CHECK(flipped.quads.front().rect.w == doctest::Approx(0.5F));
}

TEST_CASE("sprite geometry applies the selected sort point") {
    hbn::scene::SpriteGeometryDesc desc;
    desc.sourceRectPixels = hbn::Vec4{0.0F, 0.0F, 32.0F, 16.0F};
    desc.pixelsPerUnit = 16.0F;
    desc.targetSize = hbn::Vec2{4.0F, 2.0F};
    desc.pivot = hbn::Vec2{0.25F, 0.5F};

    const hbn::scene::SpriteGeometry centered = hbn::scene::buildSpriteGeometry(desc);
    CHECK(centered.sortOffset == (hbn::Vec2{1.0F, 0.0F}));
    desc.sortPoint = hbn::SpriteSortPoint::Pivot;
    const hbn::scene::SpriteGeometry pivoted = hbn::scene::buildSpriteGeometry(desc);
    CHECK(pivoted.sortOffset == (hbn::Vec2{0.0F, 0.0F}));
}

TEST_CASE("sprite mask ranges and nesting depth are deterministic") {
    const hbn::scene::SpriteMaskRange range{4, -2, 3, 2, true};
    CHECK(hbn::scene::spriteMaskRangeContains(range, 4, -4));
    CHECK(hbn::scene::spriteMaskRangeContains(range, 4, 1));
    CHECK_FALSE(hbn::scene::spriteMaskRangeContains(range, 5, 0));
    CHECK_FALSE(hbn::scene::spriteMaskRangeContains(range, 4, -5));
    CHECK_FALSE(hbn::scene::spriteMaskRangeContains(range, 4, 2));

    const hbn::scene::SpriteMaskRange masks[] = {
        range,
        hbn::scene::SpriteMaskRange{4, 0, 0, 0, true},
        hbn::scene::SpriteMaskRange{4, 0, 0, 0, false},
        range,
        range,
        range,
    };
    CHECK(hbn::scene::spriteMaskDepthFor(masks, 4, 0) == 4);
    CHECK(hbn::scene::spriteMaskDepthFor(masks, 4, 8) == 0);
    CHECK(hbn::scene::spriteMaskDepthFor(masks, 3, 0) == 0);
}

TEST_CASE("sprite mask source quads use skinned vertices and world bounds") {
    hbn::scene::SpriteGeometryDesc desc;
    desc.sourceRectPixels = hbn::Vec4{0.0F, 0.0F, 32.0F, 32.0F};
    desc.pixelsPerUnit = 16.0F;
    desc.targetSize = hbn::Vec2{2.0F, 2.0F};
    const hbn::scene::SpriteGeometry geometry = hbn::scene::buildSpriteGeometry(desc);
    REQUIRE(geometry.quads.size() == 1U);
    hbn::Mat4 world = hbn::Mat4::identity();
    world.values[12] = 10.0F;
    world.values[13] = 20.0F;

    const hbn::scene::SpriteSkinQuad skinned = {
        hbn::Vec3{10.0F, 20.0F, 0.0F},
        hbn::Vec3{12.0F, 20.0F, 0.0F},
        hbn::Vec3{12.0F, 22.0F, 0.0F},
        hbn::Vec3{10.0F, 22.0F, 0.0F},
    };
    const std::array<hbn::scene::SpriteSkinQuad, 1> skinnedQuads{skinned};
    std::vector<hbn::scene::SpriteMaskSourceQuad> sources;
    std::string error;
    REQUIRE(hbn::scene::buildSpriteMaskSourceQuads(geometry, world, skinnedQuads, sources, &error));
    REQUIRE(sources.size() == 1U);
    CHECK(sources[0].skinned);
    CHECK(sources[0].boundsMin == (hbn::Vec3{10.0F, 20.0F, 0.0F}));
    CHECK(sources[0].boundsMax == (hbn::Vec3{12.0F, 22.0F, 0.0F}));
    CHECK(sources[0].vertices == skinned);

    REQUIRE(hbn::scene::buildSpriteMaskSourceQuads(geometry, world, {}, sources, &error));
    REQUIRE(sources.size() == 1U);
    CHECK_FALSE(sources[0].skinned);
    CHECK(sources[0].boundsMin == (hbn::Vec3{9.0F, 19.0F, 0.0F}));
    CHECK(sources[0].boundsMax == (hbn::Vec3{11.0F, 21.0F, 0.0F}));
}

TEST_CASE("scene round-trips sprite renderers") {
    hbn::World world;
    hbn::SpriteRenderer source;
    source.sprite.bytes[0] = 0x5a;
    source.sprite.bytes[15] = 0xa5;
    source.color = hbn::Vec4{0.25f, 0.5f, 0.75f, 1.0f};
    source.flipX = true;
    source.flipY = true;
    source.alphaClip = true;
    source.alphaCutoff = 0.25f;
    source.sortingLayer = 4;
    source.sortingOrder = -3;
    source.rendererPriority = 9;
    source.lightLayerMask = 0x00ffU;
    source.castShadows = true;
    source.receiveShadows = true;
    source.size = hbn::Vec2{3.5f, 2.0f};
    source.drawMode = hbn::SpriteDrawMode::Tiled;
    source.tileMode = hbn::SpriteTileMode::Adaptive;
    source.sortPoint = hbn::SpriteSortPoint::Pivot;
    source.maskInteraction = hbn::SpriteMaskInteraction::VisibleInside;
    const hbn::PersistentId id =
        world.commands().create({}, [&world, &source](const entt::entity entity) {
            world.registry().emplace<hbn::Name>(entity, hbn::Name{"Sprite"});
            world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            world.registry().emplace<hbn::SpriteRenderer>(entity, source);
            hbn::SpriteMask mask;
            mask.sprite = source.sprite;
            mask.alphaCutoff = 0.375F;
            mask.frontRange = 2;
            mask.backRange = 1;
            mask.enabled = false;
            world.registry().emplace<hbn::SpriteMask>(entity, mask);
        });
    world.endFrame();

    hbn::scene::SceneData saved;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(world, {}, saved, &error), error);
    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(saved, bytes, &error), error);

    hbn::scene::SceneData decoded;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader::decode(bytes, decoded, &error), error);
    hbn::World target;
    hbn::scene::SceneLoader loader;
    hbn::scene::SceneLoadStats stats;
    REQUIRE_MESSAGE(loader.instantiate(decoded, target, &error, &stats), error);
    const entt::entity loaded = target.lookup(id);
    REQUIRE_FALSE(isNull(loaded));
    REQUIRE(target.registry().all_of<hbn::SpriteRenderer>(loaded));
    const hbn::SpriteRenderer& sprite = target.registry().get<hbn::SpriteRenderer>(loaded);
    CHECK(sprite.sprite.bytes[0] == 0x5a);
    CHECK(sprite.sprite.bytes[15] == 0xa5);
    CHECK(sprite.color == source.color);
    CHECK(sprite.flipX);
    CHECK(sprite.flipY);
    CHECK(sprite.alphaClip);
    CHECK(sprite.alphaCutoff == doctest::Approx(0.25f));
    CHECK(sprite.sortingLayer == 4);
    CHECK(sprite.sortingOrder == -3);
    CHECK(sprite.rendererPriority == 9);
    CHECK(sprite.lightLayerMask == 0x00ffU);
    CHECK(sprite.castShadows);
    CHECK(sprite.receiveShadows);
    CHECK(sprite.size == (hbn::Vec2{3.5f, 2.0f}));
    CHECK(sprite.drawMode == hbn::SpriteDrawMode::Tiled);
    CHECK(sprite.tileMode == hbn::SpriteTileMode::Adaptive);
    CHECK(sprite.sortPoint == hbn::SpriteSortPoint::Pivot);
    CHECK(sprite.maskInteraction == hbn::SpriteMaskInteraction::VisibleInside);
    REQUIRE(target.registry().all_of<hbn::SpriteMask>(loaded));
    const hbn::SpriteMask& mask = target.registry().get<hbn::SpriteMask>(loaded);
    CHECK(mask.sprite == source.sprite);
    CHECK(mask.alphaCutoff == doctest::Approx(0.375F));
    CHECK(mask.frontRange == 2);
    CHECK(mask.backRange == 1);
    CHECK_FALSE(mask.enabled);
}

TEST_CASE("prefab round-trips sprite renderers") {
    hbn::World source;
    hbn::SpriteRenderer renderer;
    renderer.sprite.bytes[3] = 0x77;
    renderer.color = hbn::Vec4{0.1f, 0.2f, 0.3f, 1.0f};
    renderer.flipX = true;
    renderer.alphaClip = true;
    renderer.alphaCutoff = 0.75f;
    renderer.sortingLayer = 6;
    renderer.sortingOrder = -5;
    renderer.rendererPriority = 3;
    renderer.lightLayerMask = 0x00ffU;
    renderer.size = hbn::Vec2{2.5f, 1.5f};
    renderer.drawMode = hbn::SpriteDrawMode::Sliced;
    renderer.sortPoint = hbn::SpriteSortPoint::Pivot;
    renderer.maskInteraction = hbn::SpriteMaskInteraction::VisibleOutside;
    const hbn::PersistentId id =
        source.commands().create({}, [&source, &renderer](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Sprite"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            source.registry().emplace<hbn::SpriteRenderer>(entity, renderer);
            hbn::SpriteMask mask;
            mask.sprite = renderer.sprite;
            mask.alphaCutoff = 0.625F;
            mask.frontRange = 4;
            mask.backRange = 3;
            source.registry().emplace<hbn::SpriteMask>(entity, mask);
        });
    source.endFrame();

    hbn::scene::SceneData document;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(source, {}, document, &error), error);
    hbn::asset::AssetGuid guid;
    guid.bytes[0] = 0x66;
    hbn::scene::Prefab prefab;
    REQUIRE_MESSAGE(hbn::scene::Prefab::create(document, id, guid, prefab, &error), error);
    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(prefab.encode(bytes, &error), error);

    hbn::scene::Prefab loaded;
    REQUIRE_MESSAGE(hbn::scene::Prefab::decode(bytes, loaded, &error), error);
    hbn::World target;
    REQUIRE_MESSAGE(loaded.instantiate(target, {}, {}, &error), error);
    const auto sprites = target.registry().view<const hbn::SpriteRenderer>();
    REQUIRE(sprites.size() == 1);
    const hbn::SpriteRenderer& saved = target.registry().get<hbn::SpriteRenderer>(sprites.front());
    CHECK(saved.sprite.bytes[3] == 0x77);
    CHECK(saved.color == renderer.color);
    CHECK(saved.flipX);
    CHECK(saved.alphaClip);
    CHECK(saved.alphaCutoff == doctest::Approx(0.75f));
    CHECK(saved.sortingLayer == 6);
    CHECK(saved.sortingOrder == -5);
    CHECK(saved.rendererPriority == 3);
    CHECK(saved.lightLayerMask == 0x00ffU);
    CHECK(saved.size == (hbn::Vec2{2.5f, 1.5f}));
    CHECK(saved.drawMode == hbn::SpriteDrawMode::Sliced);
    CHECK(saved.sortPoint == hbn::SpriteSortPoint::Pivot);
    CHECK(saved.maskInteraction == hbn::SpriteMaskInteraction::VisibleOutside);
    const auto masks = target.registry().view<const hbn::SpriteMask>();
    REQUIRE(masks.size() == 1);
    const hbn::SpriteMask& savedMask = target.registry().get<hbn::SpriteMask>(masks.front());
    CHECK(savedMask.sprite == renderer.sprite);
    CHECK(savedMask.alphaCutoff == doctest::Approx(0.625F));
    CHECK(savedMask.frontRange == 4);
    CHECK(savedMask.backRange == 3);
    CHECK(savedMask.enabled);
}

TEST_CASE("scene round-trips planar light components") {
    hbn::World world;
    hbn::PlanarLight light;
    light.shape = hbn::PlanarLightShape::Freeform;
    light.color = hbn::Vec4{0.2f, 0.4f, 0.6f, 0.8f};
    light.intensity = 2.5f;
    light.falloffIntensity = 0.25f;
    light.falloffDistance = 1.75f;
    light.pointInnerRadius = 0.5f;
    light.pointOuterRadius = 3.5f;
    light.pointInnerAngle = 30.0f;
    light.pointOuterAngle = 120.0f;
    light.shapePath = {{-1.0f, 0.0f}, {0.0f, 2.0f}, {3.0f, 1.0f}};
    light.cookie.bytes[0] = 0x44;
    light.cookie.bytes[15] = 0xaa;
    light.blendStyle = 2;
    light.lightOrder = -4;
    light.overlapOperation = hbn::PlanarLightOverlapOperation::AlphaBlend;
    light.useNormalMap = true;
    light.normalMapDistance = 4.5f;
    light.shadowsEnabled = false;
    light.shadowIntensity = 0.4f;
    light.shadowSoftness = 0.2f;
    light.shadowSoftnessFalloff = 0.6f;
    light.volumetricEnabled = true;
    light.volumeIntensity = 1.5f;
    light.volumetricShadows = true;
    light.shadowVolumeIntensity = 0.9f;
    light.targetSortingLayers[0] = 7;
    light.targetSortingLayers[1] = -3;
    light.targetSortingLayerCount = 2;
    light.lightLayerMask = 0x00ffU;
    light.enabled = false;

    hbn::PlanarShadowCaster caster;
    caster.sprite.bytes[0] = 0x55;
    caster.sprite.bytes[15] = 0xbb;
    caster.shapePath = {{0.0f, 0.0f}, {2.0f, 0.0f}};
    caster.alphaCutoff = 0.25f;
    caster.castsShadows = false;
    caster.selfShadows = true;
    caster.targetSortingLayers[0] = 2;
    caster.targetSortingLayers[1] = 9;
    caster.targetSortingLayers[2] = 4;
    caster.targetSortingLayerCount = 3;
    caster.lightLayerMask = 0x0f0fU;
    caster.enabled = false;

    hbn::PlanarLightSettings settings;
    settings.styles[0].enabled = false;
    settings.styles[1].blendMode = hbn::PlanarLightBlendMode::Subtractive;
    settings.styles[2].maskChannel = hbn::PlanarLightMaskChannel::G;
    settings.styles[3].blendMode = hbn::PlanarLightBlendMode::Multiply;
    settings.styles[3].maskChannel = hbn::PlanarLightMaskChannel::OneMinusA;

    const auto createEntity = [&world](const char* name, const auto& component) {
        return world.commands().create({}, [&world, name, &component](const entt::entity entity) {
            world.registry().emplace<hbn::Name>(entity, hbn::Name{name});
            world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            world.registry().emplace<std::decay_t<decltype(component)>>(entity, component);
        });
    };
    const hbn::PersistentId lightId = createEntity("Light", light);
    const hbn::PersistentId casterId = createEntity("Caster", caster);
    const hbn::PersistentId settingsId = createEntity("Settings", settings);
    world.endFrame();

    hbn::scene::SceneData saved;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(world, {}, saved, &error), error);
    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(saved, bytes, &error), error);

    hbn::scene::SceneData decoded;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader::decode(bytes, decoded, &error), error);
    hbn::World target;
    hbn::scene::SceneLoader loader;
    REQUIRE_MESSAGE(loader.instantiate(decoded, target, &error), error);

    const entt::entity loadedLight = target.lookup(lightId);
    const entt::entity loadedCaster = target.lookup(casterId);
    const entt::entity loadedSettings = target.lookup(settingsId);
    REQUIRE_FALSE(isNull(loadedLight));
    REQUIRE_FALSE(isNull(loadedCaster));
    REQUIRE_FALSE(isNull(loadedSettings));
    REQUIRE(target.registry().all_of<hbn::PlanarLight>(loadedLight));
    REQUIRE(target.registry().all_of<hbn::PlanarShadowCaster>(loadedCaster));
    REQUIRE(target.registry().all_of<hbn::PlanarLightSettings>(loadedSettings));

    const hbn::PlanarLight& savedLight = target.registry().get<hbn::PlanarLight>(loadedLight);
    CHECK(savedLight.shape == hbn::PlanarLightShape::Freeform);
    CHECK(savedLight.color == light.color);
    CHECK(savedLight.intensity == doctest::Approx(2.5f));
    CHECK(savedLight.falloffIntensity == doctest::Approx(0.25f));
    CHECK(savedLight.falloffDistance == doctest::Approx(1.75f));
    CHECK(savedLight.pointInnerRadius == doctest::Approx(0.5f));
    CHECK(savedLight.pointOuterRadius == doctest::Approx(3.5f));
    CHECK(savedLight.pointInnerAngle == doctest::Approx(30.0f));
    CHECK(savedLight.pointOuterAngle == doctest::Approx(120.0f));
    REQUIRE(savedLight.shapePath.size() == 3);
    CHECK(savedLight.shapePath[1] == (hbn::Vec2{0.0f, 2.0f}));
    CHECK(savedLight.cookie.bytes[0] == 0x44);
    CHECK(savedLight.cookie.bytes[15] == 0xaa);
    CHECK(savedLight.blendStyle == 2);
    CHECK(savedLight.lightOrder == -4);
    CHECK(savedLight.overlapOperation == hbn::PlanarLightOverlapOperation::AlphaBlend);
    CHECK(savedLight.useNormalMap);
    CHECK(savedLight.normalMapDistance == doctest::Approx(4.5f));
    CHECK_FALSE(savedLight.shadowsEnabled);
    CHECK(savedLight.shadowIntensity == doctest::Approx(0.4f));
    CHECK(savedLight.shadowSoftness == doctest::Approx(0.2f));
    CHECK(savedLight.shadowSoftnessFalloff == doctest::Approx(0.6f));
    CHECK(savedLight.volumetricEnabled);
    CHECK(savedLight.volumeIntensity == doctest::Approx(1.5f));
    CHECK(savedLight.volumetricShadows);
    CHECK(savedLight.shadowVolumeIntensity == doctest::Approx(0.9f));
    CHECK(savedLight.targetSortingLayerCount == 2);
    CHECK(savedLight.targetSortingLayers[0] == 7);
    CHECK(savedLight.targetSortingLayers[1] == -3);
    CHECK(savedLight.lightLayerMask == 0x00ffU);
    CHECK_FALSE(savedLight.enabled);

    const hbn::PlanarShadowCaster& savedCaster =
        target.registry().get<hbn::PlanarShadowCaster>(loadedCaster);
    CHECK(savedCaster.sprite.bytes[0] == 0x55);
    CHECK(savedCaster.sprite.bytes[15] == 0xbb);
    REQUIRE(savedCaster.shapePath.size() == 2);
    CHECK(savedCaster.shapePath[1] == (hbn::Vec2{2.0f, 0.0f}));
    CHECK(savedCaster.alphaCutoff == doctest::Approx(0.25f));
    CHECK_FALSE(savedCaster.castsShadows);
    CHECK(savedCaster.selfShadows);
    CHECK(savedCaster.targetSortingLayerCount == 3);
    CHECK(savedCaster.targetSortingLayers[2] == 4);
    CHECK(savedCaster.lightLayerMask == 0x0f0fU);
    CHECK_FALSE(savedCaster.enabled);

    const hbn::PlanarLightSettings& savedSettings =
        target.registry().get<hbn::PlanarLightSettings>(loadedSettings);
    CHECK_FALSE(savedSettings.styles[0].enabled);
    CHECK(savedSettings.styles[1].blendMode == hbn::PlanarLightBlendMode::Subtractive);
    CHECK(savedSettings.styles[2].maskChannel == hbn::PlanarLightMaskChannel::G);
    CHECK(savedSettings.styles[3].blendMode == hbn::PlanarLightBlendMode::Multiply);
    CHECK(savedSettings.styles[3].maskChannel == hbn::PlanarLightMaskChannel::OneMinusA);
}

TEST_CASE("prefab round-trips planar light components") {
    hbn::World source;
    hbn::PlanarLight light;
    light.shape = hbn::PlanarLightShape::Freeform;
    light.intensity = 3.0f;
    light.shapePath = {{-1.0f, 0.0f}, {0.0f, 1.0f}};
    light.cookie.bytes[0] = 0x44;
    light.targetSortingLayers[0] = 5;
    light.targetSortingLayerCount = 1;
    hbn::PlanarShadowCaster caster;
    caster.shapePath = {{0.0f, 0.0f}};
    caster.alphaCutoff = 0.3f;
    caster.targetSortingLayerCount = 1;
    hbn::PlanarLightSettings settings;
    settings.styles[1].enabled = false;
    const hbn::PersistentId id = source.commands().create({}, [&](const entt::entity entity) {
        source.registry().emplace<hbn::Name>(entity, hbn::Name{"PlanarRoot"});
        source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        source.registry().emplace<hbn::PlanarLight>(entity, light);
        source.registry().emplace<hbn::PlanarShadowCaster>(entity, caster);
        source.registry().emplace<hbn::PlanarLightSettings>(entity, settings);
    });
    source.endFrame();

    hbn::scene::SceneData document;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(source, {}, document, &error), error);
    hbn::asset::AssetGuid guid;
    guid.bytes[0] = 0x66;
    hbn::scene::Prefab prefab;
    REQUIRE_MESSAGE(hbn::scene::Prefab::create(document, id, guid, prefab, &error), error);
    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(prefab.encode(bytes, &error), error);

    hbn::scene::Prefab loaded;
    REQUIRE_MESSAGE(hbn::scene::Prefab::decode(bytes, loaded, &error), error);
    hbn::World target;
    REQUIRE_MESSAGE(loaded.instantiate(target, {}, {}, &error), error);

    const auto lights = target.registry().view<const hbn::PlanarLight>();
    REQUIRE(lights.size() == 1);
    const hbn::PlanarLight& savedLight = target.registry().get<hbn::PlanarLight>(lights.front());
    CHECK(savedLight.shape == hbn::PlanarLightShape::Freeform);
    CHECK(savedLight.intensity == doctest::Approx(3.0f));
    REQUIRE(savedLight.shapePath.size() == 2);
    CHECK(savedLight.cookie.bytes[0] == 0x44);
    CHECK(savedLight.targetSortingLayerCount == 1);
    CHECK(savedLight.targetSortingLayers[0] == 5);

    const auto casters = target.registry().view<const hbn::PlanarShadowCaster>();
    REQUIRE(casters.size() == 1);
    const hbn::PlanarShadowCaster& savedCaster =
        target.registry().get<hbn::PlanarShadowCaster>(casters.front());
    REQUIRE(savedCaster.shapePath.size() == 1);
    CHECK(savedCaster.alphaCutoff == doctest::Approx(0.3f));

    const auto savedSettings = target.registry().view<const hbn::PlanarLightSettings>();
    REQUIRE(savedSettings.size() == 1);
    CHECK_FALSE(
        target.registry().get<hbn::PlanarLightSettings>(savedSettings.front()).styles[1].enabled);
}

TEST_CASE("scene writer rejects planar component limits") {
    {
        hbn::World world;
        world.commands().create({}, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            hbn::PlanarLight light;
            light.shapePath.assign(hbn::kMaxPlanarShapePoints + 1, hbn::Vec2{});
            world.registry().emplace<hbn::PlanarLight>(entity, light);
        });
        world.endFrame();
        hbn::scene::SceneData saved;
        std::string error;
        CHECK_FALSE(hbn::scene::SceneWriter::write(world, {}, saved, &error));
        CHECK(error.find("shape path") != std::string::npos);
    }
    {
        hbn::World world;
        world.commands().create({}, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            hbn::PlanarShadowCaster caster;
            caster.targetSortingLayerCount =
                static_cast<std::uint8_t>(hbn::kMaxPlanarTargetSortingLayers + 1);
            world.registry().emplace<hbn::PlanarShadowCaster>(entity, caster);
        });
        world.endFrame();
        hbn::scene::SceneData saved;
        std::string error;
        CHECK_FALSE(hbn::scene::SceneWriter::write(world, {}, saved, &error));
        CHECK(error.find("target sorting layer") != std::string::npos);
    }
}

TEST_CASE("scene save preserves prefab sources") {
    hbn::World world;
    const hbn::PersistentId root = world.commands().create({}, [&world](const entt::entity entity) {
        world.registry().emplace<hbn::Name>(entity, hbn::Name{"PrefabInstance"});
        world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
    });
    world.endFrame();
    hbn::PrefabSource source;
    source.guid.bytes[0] = 0x44;
    source.sourceId = hbn::PersistentId(77);
    source.root = true;
    world.registry().emplace<hbn::PrefabSource>(world.lookup(root), source);

    hbn::scene::SceneData saved;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(world, {}, saved, &error), error);
    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(saved, bytes, &error), error);
    REQUIRE(bytes.size() > 24);

    hbn::scene::SceneData decoded;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader::decode(bytes, decoded, &error), error);
    hbn::World target;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader{}.instantiate(decoded, target, &error), error);
    const auto sources = target.registry().view<const hbn::PrefabSource>();
    REQUIRE(sources.size() == 1);
    const hbn::PrefabSource& reloaded = target.registry().get<hbn::PrefabSource>(sources.front());
    CHECK(reloaded.guid == source.guid);
    CHECK(reloaded.sourceId == source.sourceId);
    CHECK(reloaded.root);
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
    entt::entity grandEntity = entt::null;
    for (const auto [entity, name] : target.registry().view<const hbn::Name>().each()) {
        if (name.value == "Grand") {
            grandEntity = entity;
        }
    }
    REQUIRE_FALSE(isNull(grandEntity));
    const auto& prefabCompound = target.registry().get<hbn::CompoundCollider>(grandEntity);
    REQUIRE(prefabCompound.parts.size() == 3);
    CHECK(prefabCompound.revision == 4);
    CHECK(prefabCompound.parts[0].shape == hbn::CompoundPartShape::Box);
    CHECK(prefabCompound.parts[0].center == (hbn::Vec3{0.5f, 1.0f, 0.0f}));
    CHECK(prefabCompound.parts[1].shape == hbn::CompoundPartShape::Capsule);
    CHECK(prefabCompound.parts[2].shape == hbn::CompoundPartShape::ConvexHull);
    REQUIRE(prefabCompound.parts[2].vertices.size() == 4);
    CHECK(prefabCompound.trigger);
    CHECK(prefabCompound.layer == 3);
    CHECK(prefabCompound.mask == 0x00ffU);
    CHECK(target.registry().get<hbn::Parent>(childEntity).value == rootEntity);
    CHECK(target.registry().get<hbn::LocalTransform>(childEntity).position ==
          (hbn::Vec3{4.0f, 5.0f, 6.0f}));
    const auto& prefabCharacter = target.registry().get<hbn::CharacterController>(childEntity);
    CHECK(prefabCharacter.radius == doctest::Approx(0.45F));
    CHECK(prefabCharacter.height == doctest::Approx(1.9F));
    CHECK(prefabCharacter.mass == doctest::Approx(80.0F));
    CHECK_FALSE(prefabCharacter.useGravity);
    const auto& prefabJoint = target.registry().get<hbn::Joint>(childEntity);
    CHECK(prefabJoint.connected != hbn::PersistentId(30));
    CHECK_FALSE(isNull(target.lookup(prefabJoint.connected)));
    CHECK(prefabJoint.kind == hbn::JointKind::Hinge);
    const auto& prefabVehicle = target.registry().get<hbn::WheeledVehicle>(childEntity);
    REQUIRE(prefabVehicle.wheels.size() == 2);
    CHECK(prefabVehicle.chassis != hbn::PersistentId(30));
    CHECK_FALSE(isNull(target.lookup(prefabVehicle.chassis)));
    CHECK(prefabVehicle.wheels[0].steerable);
    CHECK(prefabVehicle.maxEngineTorque == doctest::Approx(400.0F));
    const auto& prefabRagdoll = target.registry().get<hbn::Ragdoll>(rootEntity);
    REQUIRE(prefabRagdoll.bones.size() == 2);
    CHECK(prefabRagdoll.bones[0].entity != hbn::PersistentId(20));
    CHECK_FALSE(isNull(target.lookup(prefabRagdoll.bones[0].entity)));
    CHECK(prefabRagdoll.bones[1].entity != hbn::PersistentId(30));
    CHECK(prefabRagdoll.bones[1].parent == prefabRagdoll.bones[0].entity);
    CHECK(prefabRagdoll.bones[1].radius == doctest::Approx(0.12F));
    CHECK_FALSE(prefabRagdoll.useGravity);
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

TEST_CASE("prefab encodes and decodes a template") {
    const parcel::scene::SceneData source = completeScene();
    const auto encoded =
        parcel::scene::EncodeScene(source, parcel::scene::StandardComponentRegistry());
    REQUIRE(encoded);

    hbn::scene::SceneData document;
    REQUIRE(hbn::scene::SceneLoader::decode(encoded.Value(), document));

    hbn::asset::AssetGuid guid;
    guid.bytes[2] = 0x33;
    hbn::scene::Prefab prefab;
    std::string error;
    REQUIRE(hbn::scene::Prefab::create(document, hbn::PersistentId(10), guid, prefab, &error));
    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(prefab.encode(bytes, &error), error);
    REQUIRE(bytes.size() > 32);

    hbn::scene::Prefab loaded;
    REQUIRE_MESSAGE(hbn::scene::Prefab::decode(bytes, loaded, &error), error);
    CHECK(loaded.valid());
    CHECK(loaded.entityCount() == prefab.entityCount());
    CHECK(loaded.rootSourceId() == prefab.rootSourceId());
    CHECK(loaded.sourceGuid() == prefab.sourceGuid());

    hbn::World target;
    hbn::scene::PrefabInstanceStats stats;
    REQUIRE(loaded.instantiate(target, {}, {}, &error, &stats));
    CHECK(stats.entities == 3);
    CHECK(target.registry().view<hbn::PrefabSource>().size() == 3);
}

TEST_CASE("prefab preserves nested prefab sources through encode and decode") {
    const parcel::scene::SceneData innerSource = completeScene();
    const auto innerEncoded =
        parcel::scene::EncodeScene(innerSource, parcel::scene::StandardComponentRegistry());
    REQUIRE(innerEncoded);
    hbn::scene::SceneData innerDocument;
    REQUIRE(hbn::scene::SceneLoader::decode(innerEncoded.Value(), innerDocument));

    hbn::asset::AssetGuid innerGuid;
    innerGuid.bytes[0] = 0x31;
    hbn::scene::Prefab inner;
    std::string error;
    REQUIRE_MESSAGE(
        hbn::scene::Prefab::create(innerDocument, hbn::PersistentId(10), innerGuid, inner, &error),
        error);

    const parcel::scene::SceneData outerSource = completeScene();
    const auto outerEncoded =
        parcel::scene::EncodeScene(outerSource, parcel::scene::StandardComponentRegistry());
    REQUIRE(outerEncoded);
    hbn::scene::SceneData outerDocument;
    REQUIRE(hbn::scene::SceneLoader::decode(outerEncoded.Value(), outerDocument));

    hbn::asset::AssetGuid outerGuid;
    outerGuid.bytes[0] = 0x32;
    hbn::scene::Prefab outer;
    REQUIRE_MESSAGE(
        hbn::scene::Prefab::create(outerDocument, hbn::PersistentId(10), outerGuid, outer, &error),
        error);
    hbn::World* outerWorld = outer.world();
    REQUIRE(outerWorld != nullptr);
    hbn::PersistentId nestedRoot;
    REQUIRE_MESSAGE(
        inner.instantiate(*outerWorld, outer.rootSourceId(), {}, &error, nullptr, &nestedRoot),
        error);
    CHECK(nestedRoot.valid());
    CHECK(outerWorld->registry().view<hbn::PrefabSource>().size() == 3);

    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(outer.encode(bytes, &error), error);
    hbn::scene::Prefab loaded;
    REQUIRE_MESSAGE(hbn::scene::Prefab::decode(bytes, loaded, &error), error);
    REQUIRE(loaded.world() != nullptr);
    CHECK(loaded.world()->registry().view<hbn::PrefabSource>().size() == 3);
    for (const auto [entity, source] :
         loaded.world()->registry().view<const hbn::PrefabSource>().each()) {
        (void)entity;
        CHECK(source.guid == innerGuid);
    }

    hbn::World target;
    REQUIRE_MESSAGE(loaded.instantiate(target, {}, {}, &error), error);
    CHECK(target.registry().view<hbn::PrefabSource>().size() == 6);
    std::size_t outerSources = 0;
    std::size_t innerSources = 0;
    for (const auto [entity, source] : target.registry().view<const hbn::PrefabSource>().each()) {
        (void)entity;
        outerSources += source.guid == outerGuid ? 1 : 0;
        innerSources += source.guid == innerGuid ? 1 : 0;
    }
    CHECK(outerSources == 3);
    CHECK(innerSources == 3);

    hbn::World deferredTarget;
    REQUIRE_MESSAGE(
        loaded.instantiateDeferred(deferredTarget, deferredTarget.commands(), {}, {}, &error),
        error);
    deferredTarget.endFrame(0.0F);
    CHECK(deferredTarget.registry().view<hbn::PrefabSource>().size() == 6);
}

TEST_CASE("prefab applies and reverts nested instance overrides") {
    const parcel::scene::SceneData innerSource = completeScene();
    const auto innerEncoded =
        parcel::scene::EncodeScene(innerSource, parcel::scene::StandardComponentRegistry());
    REQUIRE(innerEncoded);
    hbn::scene::SceneData innerDocument;
    REQUIRE(hbn::scene::SceneLoader::decode(innerEncoded.Value(), innerDocument));

    hbn::asset::AssetGuid innerGuid;
    innerGuid.bytes[0] = 0x41;
    hbn::scene::Prefab inner;
    std::string error;
    REQUIRE_MESSAGE(
        hbn::scene::Prefab::create(innerDocument, hbn::PersistentId(10), innerGuid, inner, &error),
        error);

    const parcel::scene::SceneData outerSource = completeScene();
    const auto outerEncoded =
        parcel::scene::EncodeScene(outerSource, parcel::scene::StandardComponentRegistry());
    REQUIRE(outerEncoded);
    hbn::scene::SceneData outerDocument;
    REQUIRE(hbn::scene::SceneLoader::decode(outerEncoded.Value(), outerDocument));

    hbn::asset::AssetGuid outerGuid;
    outerGuid.bytes[0] = 0x42;
    hbn::scene::Prefab outer;
    REQUIRE_MESSAGE(
        hbn::scene::Prefab::create(outerDocument, hbn::PersistentId(10), outerGuid, outer, &error),
        error);
    REQUIRE(outer.world() != nullptr);
    hbn::PersistentId nestedRoot;
    REQUIRE_MESSAGE(
        inner.instantiate(*outer.world(), outer.rootSourceId(), {}, &error, nullptr, &nestedRoot),
        error);
    const auto findSource = [](hbn::World& world, const hbn::asset::AssetGuid guid,
                               const hbn::PersistentId sourceId) {
        for (const auto [entity, source] :
             world.registry().view<const hbn::PrefabSource>().each()) {
            if (source.guid == guid && source.sourceId == sourceId) {
                return entity;
            }
        }
        return static_cast<entt::entity>(entt::null);
    };
    const entt::entity stagedNestedChild =
        findSource(*outer.world(), innerGuid, hbn::PersistentId(20));
    REQUIRE((stagedNestedChild != entt::null));

    hbn::World world;
    hbn::PersistentId outerInstance;
    REQUIRE_MESSAGE(outer.instantiate(world, {}, {}, &error, nullptr, &outerInstance), error);
    const entt::entity sceneNestedChild = findSource(world, innerGuid, hbn::PersistentId(20));
    REQUIRE((sceneNestedChild != entt::null));
    const entt::entity sceneChild = findSource(world, outerGuid, hbn::PersistentId(20));
    REQUIRE((sceneChild != entt::null));
    const entt::entity sceneOuterRoot = findSource(world, outerGuid, hbn::PersistentId(10));
    REQUIRE((sceneOuterRoot != entt::null));
    REQUIRE_FALSE(isNull(world.lookup(world.registry().get<hbn::Joint>(sceneChild).connected)));
    world.registry().get<hbn::Name>(sceneNestedChild).value = "NestedApplied";
    world.registry().get<hbn::LocalTransform>(sceneNestedChild).position.x = 42.0f;
    hbn::Ragdoll& sceneRagdoll = world.registry().get<hbn::Ragdoll>(sceneOuterRoot);
    REQUIRE(sceneRagdoll.bones.size() == 2);
    sceneRagdoll.bones[1].radius = 0.77f;

    hbn::scene::PrefabOverrideStats stats;
    REQUIRE_MESSAGE(outer.applyInstanceOverrides(world, outerInstance, &stats, &error), error);
    CHECK(stats.nestedEntities == 3);
    CHECK(stats.nestedComponents > 0);
    CHECK(stats.components > stats.nestedComponents);
    const hbn::Ragdoll& stagedRagdoll =
        outer.world()->registry().get<hbn::Ragdoll>(outer.world()->lookup(outer.rootSourceId()));
    CHECK(stagedRagdoll.bones[1].radius == doctest::Approx(0.77f));
    CHECK(outer.world()->registry().get<hbn::Name>(stagedNestedChild).value == "NestedApplied");
    CHECK(outer.world()->registry().get<hbn::LocalTransform>(stagedNestedChild).position.x ==
          doctest::Approx(42.0f));

    world.registry().get<hbn::Name>(sceneNestedChild).value = "NestedReverted";
    world.registry().get<hbn::LocalTransform>(sceneNestedChild).position.x = -1.0f;
    sceneRagdoll.bones[1].radius = 0.5f;
    REQUIRE_MESSAGE(outer.revertInstanceOverrides(world, outerInstance, &stats, &error), error);
    CHECK(stats.nestedEntities == 3);
    CHECK(world.registry().get<hbn::Name>(sceneNestedChild).value == "NestedApplied");
    CHECK(world.registry().get<hbn::LocalTransform>(sceneNestedChild).position.x ==
          doctest::Approx(42.0f));
    CHECK(world.registry().get<hbn::Ragdoll>(sceneOuterRoot).bones[1].radius ==
          doctest::Approx(0.77f));
    CHECK(world.registry().get<hbn::PrefabSource>(sceneNestedChild).guid == innerGuid);
    CHECK_FALSE(isNull(world.lookup(world.registry().get<hbn::Joint>(sceneChild).connected)));
}

TEST_CASE("prefab queues command-buffer instantiation") {
    const parcel::scene::SceneData source = completeScene();
    const auto encoded =
        parcel::scene::EncodeScene(source, parcel::scene::StandardComponentRegistry());
    REQUIRE(encoded);

    hbn::scene::SceneData document;
    REQUIRE(hbn::scene::SceneLoader::decode(encoded.Value(), document));

    hbn::scene::Prefab prefab;
    std::string error;
    REQUIRE(hbn::scene::Prefab::create(document, hbn::PersistentId(10), {}, prefab, &error));

    hbn::World target;
    hbn::LocalTransform rootTransform;
    rootTransform.position = {1.0f, 2.0f, 3.0f};
    hbn::scene::PrefabInstanceStats stats;
    hbn::PersistentId root;
    REQUIRE(prefab.instantiateDeferred(target, target.commands(), {}, rootTransform, &error, &stats,
                                       &root));
    CHECK(stats.entities == 3);
    CHECK(stats.components >= 14);
    CHECK(root.valid());
    CHECK(target.registry().view<hbn::Name>().size() == 0);
    target.endFrame();
    CHECK(target.registry().view<hbn::Name>().size() == 3);
    CHECK(target.registry().view<hbn::PrefabSource>().size() == 3);
    const entt::entity rootEntity = target.lookup(root);
    REQUIRE((rootEntity != entt::null));
    CHECK(target.registry().get<hbn::LocalTransform>(rootEntity).position ==
          (hbn::Vec3{1.0f, 2.0f, 3.0f}));
    CHECK(target.registry().get<hbn::Children>(rootEntity).value.size() == 1);
    const entt::entity childEntity = target.registry().get<hbn::Children>(rootEntity).value.front();
    REQUIRE_FALSE(isNull(target.lookup(target.registry().get<hbn::Joint>(childEntity).connected)));
    const auto& ragdoll = target.registry().get<hbn::Ragdoll>(rootEntity);
    REQUIRE(ragdoll.bones.size() == 2);
    CHECK_FALSE(isNull(target.lookup(ragdoll.bones[0].entity)));
    CHECK(ragdoll.bones[1].parent == ragdoll.bones[0].entity);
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

TEST_CASE("scene loader rolls back corrupted AI component payloads") {
    const std::array<parcel::scene::ComponentTypeId, 3> aiTypes = {
        parcel::scene::kNavAgentComponentType, parcel::scene::kNavMeshVolumeComponentType,
        parcel::scene::kBehaviorTreeComponentType};
    for (const parcel::scene::ComponentTypeId type : aiTypes) {
        parcel::scene::SceneData scene;
        scene.entities.push_back(record(1, 0, "AI"));

        parcel::scene::ComponentChunk malformed;
        malformed.type = type;
        malformed.owners.push_back(entityId(1));
        malformed.payloads.push_back({std::byte{0xff}, std::byte{0x00}, std::byte{0x7f}});
        scene.components.push_back(std::move(malformed));

        const auto encoded =
            parcel::scene::EncodeScene(scene, parcel::scene::StandardComponentRegistry());
        REQUIRE(encoded);

        hbn::scene::SceneData document;
        REQUIRE(hbn::scene::SceneLoader::decode(encoded.Value(), document));
        hbn::World world;
        std::string error;
        CHECK_FALSE(hbn::scene::SceneLoader{}.instantiate(document, world, &error));
        CHECK_FALSE(error.empty());
        CHECK(world.registry().view<hbn::Name>().size() == 0);
        CHECK(isNull(world.lookup(hbn::PersistentId(1))));
    }
}

TEST_CASE("scene loader rejects malformed scene bytes") {
    const std::array<std::byte, 4> bytes{std::byte{0x00}, std::byte{0x01}, std::byte{0x02},
                                         std::byte{0x03}};
    hbn::scene::SceneData document;
    std::string error;
    CHECK_FALSE(hbn::scene::SceneLoader::decode(bytes, document, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("scene occlusion query casts against collider bounds") {
    hbn::World world;
    const hbn::PersistentId parent =
        world.commands().create({}, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::LocalTransform>(entity,
                                                          hbn::LocalTransform{{5.0f, 0.0f, 0.0f}});
        });
    const hbn::PersistentId target =
        world.commands().create(parent, [&world](const entt::entity entity) {
            world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            hbn::Collider collider;
            collider.shape = hbn::ColliderShape::Box;
            collider.size = {2.0f, 2.0f, 2.0f};
            collider.layer = 2;
            world.registry().emplace<hbn::Collider>(entity, collider);
        });
    world.commands().flush(world.registry());

    hbn::scene::SceneOcclusionQuery query(world);
    hbn::camera::CameraOcclusionHit hit;
    REQUIRE(query.raycast({5.0f, 0.0f, 10.0f}, {0.0f, 0.0f, -1.0f}, 20.0f, 1U << 2, {}, &hit));
    CHECK(hit.target == target);
    CHECK(hit.distance == doctest::Approx(9.0f));
    CHECK(hit.point.z == doctest::Approx(1.0f));
    CHECK(hit.normal.z == doctest::Approx(1.0f));

    CHECK_FALSE(query.raycast({5.0f, 0.0f, 10.0f}, {0.0f, 0.0f, -1.0f}, 20.0f, 1U << 1, {}, &hit));
    CHECK_FALSE(
        query.raycast({5.0f, 0.0f, 10.0f}, {0.0f, 0.0f, -1.0f}, 20.0f, 1U << 2, target, &hit));
    CHECK(
        query.sphereCast({5.0f, 0.0f, 10.0f}, {0.0f, 0.0f, -1.0f}, 0.5f, 20.0f, 1U << 2, {}, &hit));
    CHECK(hit.distance == doctest::Approx(8.5f));

    hbn::Vec3 min{};
    hbn::Vec3 max{};
    REQUIRE(query.bounds(target, &min, &max));
    CHECK(min.x == doctest::Approx(4.0f));
    CHECK(max.x == doctest::Approx(6.0f));
    CHECK(min.z == doctest::Approx(-1.0f));
    CHECK(max.z == doctest::Approx(1.0f));

    CHECK_FALSE(query.raycast({0.0f, 0.0f, 10.0f}, {0.0f, 0.0f, -1.0f}, 20.0f, 1U << 2, {}, &hit));
}

TEST_CASE("scene and prefab round-trip animation blend trees") {
    hbn::World source;
    const hbn::PersistentId root =
        source.commands().create({}, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Root"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    const hbn::PersistentId animated =
        source.commands().create(root, [&source, root](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Animated"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            hbn::AnimationPlayer player;
            player.clips = {hbn::asset::AssetGuid{}, hbn::asset::AssetGuid{}};
            source.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
            hbn::AnimationBlendTree tree;
            tree.enabled = true;
            tree.mode = hbn::AnimationBlendMode::Directional2D;
            tree.parameterX = 0.75F;
            tree.parameterY = -0.25F;
            tree.synchronizePhase = false;
            tree.samples = {{0, -1.0F, 0.0F}, {1, 2.5F, 0.0F}};
            source.registry().emplace<hbn::AnimationBlendTree>(entity, std::move(tree));
            hbn::AnimationRig rig;
            rig.bones = {{hbn::AnimationBoneRole::Head, "Head"},
                         {hbn::AnimationBoneRole::LeftEye, "LeftEye"}};
            source.registry().emplace<hbn::AnimationRig>(entity, std::move(rig));
            hbn::AnimationFootIK foot;
            foot.left.space = hbn::AnimationIKSpace::Entity;
            foot.left.entity = root;
            foot.right.space = hbn::AnimationIKSpace::World;
            foot.right.position = hbn::Vec3{1.0F, 2.0F, 3.0F};
            foot.maxStepHeight = 0.25F;
            source.registry().emplace<hbn::AnimationFootIK>(entity, std::move(foot));
            hbn::AnimationHandIK hand;
            hand.left.space = hbn::AnimationIKSpace::World;
            hand.left.position = hbn::Vec3{4.0F, 5.0F, 6.0F};
            source.registry().emplace<hbn::AnimationHandIK>(entity, std::move(hand));
            hbn::AnimationLookAtIK lookAt;
            lookAt.target.space = hbn::AnimationIKSpace::Entity;
            lookAt.target.entity = root;
            lookAt.maxYawDegrees = 30.0F;
            source.registry().emplace<hbn::AnimationLookAtIK>(entity, std::move(lookAt));
            hbn::AnimationLOD lod;
            lod.enabled = true;
            lod.fullRateDistance = 12.0F;
            lod.halfRateDistance = 24.0F;
            lod.lowRateDistance = 48.0F;
            lod.cullDistance = 96.0F;
            lod.maxUpdateStride = 3;
            source.registry().emplace<hbn::AnimationLOD>(entity, lod);
        });
    source.endFrame();

    hbn::scene::SceneData document;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(source, {}, document, &error), error);
    REQUIRE(document.animationBlendTrees().size() == 1);
    CHECK(document.animationBlendTrees().front().entity == animated);
    REQUIRE(document.animationLODs().size() == 1);
    CHECK(document.animationLODs().front().entity == animated);

    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(document, bytes, &error), error);
    hbn::scene::SceneData decoded;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader::decode(bytes, decoded, &error), error);
    REQUIRE(decoded.animationBlendTrees().size() == 1);
    const hbn::AnimationBlendTree& decodedTree = decoded.animationBlendTrees().front().blendTree;
    CHECK(decoded.animationBlendTrees().front().entity == animated);
    CHECK(decodedTree.enabled);
    CHECK(decodedTree.mode == hbn::AnimationBlendMode::Directional2D);
    CHECK(decodedTree.parameterX == doctest::Approx(0.75F));
    CHECK(decodedTree.parameterY == doctest::Approx(-0.25F));
    CHECK_FALSE(decodedTree.synchronizePhase);
    REQUIRE(decodedTree.samples.size() == 2);
    CHECK(decodedTree.samples[0].clipIndex == 0);
    CHECK(decodedTree.samples[0].x == doctest::Approx(-1.0F));
    CHECK(decodedTree.samples[1].clipIndex == 1);
    CHECK(decodedTree.samples[1].x == doctest::Approx(2.5F));

    REQUIRE(document.animationIKs().size() == 1);
    REQUIRE(decoded.animationIKs().size() == 1);
    const hbn::scene::SceneAnimationIKRecord& decodedIK = decoded.animationIKs().front();
    CHECK(decodedIK.entity == animated);
    CHECK(decodedIK.hasRig);
    CHECK(decodedIK.hasFoot);
    CHECK(decodedIK.hasHand);
    CHECK(decodedIK.hasLookAt);
    REQUIRE(decodedIK.rig.bones.size() == 2);
    CHECK(decodedIK.rig.bones[0].role == hbn::AnimationBoneRole::Head);
    CHECK(decodedIK.rig.bones[0].bone == "Head");
    CHECK(decodedIK.rig.bones[1].role == hbn::AnimationBoneRole::LeftEye);
    CHECK(decodedIK.rig.bones[1].bone == "LeftEye");
    CHECK(decodedIK.foot.left.entity == root);
    CHECK(decodedIK.foot.right.space == hbn::AnimationIKSpace::World);
    CHECK(decodedIK.foot.right.position.x == doctest::Approx(1.0F));
    CHECK(decodedIK.hand.left.position.z == doctest::Approx(6.0F));
    CHECK(decodedIK.lookAt.target.entity == root);
    CHECK(decodedIK.lookAt.maxYawDegrees == doctest::Approx(30.0F));
    REQUIRE(decoded.animationLODs().size() == 1);
    const hbn::AnimationLOD& decodedLOD = decoded.animationLODs().front().lod;
    CHECK(decoded.animationLODs().front().entity == animated);
    CHECK(decodedLOD.enabled);
    CHECK(decodedLOD.fullRateDistance == doctest::Approx(12.0F));
    CHECK(decodedLOD.halfRateDistance == doctest::Approx(24.0F));
    CHECK(decodedLOD.lowRateDistance == doctest::Approx(48.0F));
    CHECK(decodedLOD.cullDistance == doctest::Approx(96.0F));
    CHECK(decodedLOD.maxUpdateStride == 3);

    hbn::World target;
    hbn::scene::SceneLoader loader;
    REQUIRE_MESSAGE(loader.instantiate(decoded, target, &error), error);
    const entt::entity targetAnimated = target.lookup(animated);
    REQUIRE_FALSE(isNull(targetAnimated));
    const auto* loaded = target.registry().try_get<hbn::AnimationBlendTree>(targetAnimated);
    REQUIRE(loaded != nullptr);
    CHECK(loaded->enabled);
    CHECK(loaded->samples.size() == 2);
    CHECK(loaded->samples[1].x == doctest::Approx(2.5F));
    CHECK(target.registry().try_get<hbn::AnimationRig>(targetAnimated) != nullptr);
    const auto* loadedFoot = target.registry().try_get<hbn::AnimationFootIK>(targetAnimated);
    REQUIRE(loadedFoot != nullptr);
    CHECK(loadedFoot->left.entity == root);
    CHECK(loadedFoot->right.position.z == doctest::Approx(3.0F));
    const auto* loadedLookAt = target.registry().try_get<hbn::AnimationLookAtIK>(targetAnimated);
    REQUIRE(loadedLookAt != nullptr);
    CHECK(loadedLookAt->target.entity == root);
    const auto* loadedLOD = target.registry().try_get<hbn::AnimationLOD>(targetAnimated);
    REQUIRE(loadedLOD != nullptr);
    CHECK(loadedLOD->cullDistance == doctest::Approx(96.0F));
    CHECK(loadedLOD->maxUpdateStride == 3);

    hbn::World deferredTarget;
    REQUIRE_MESSAGE(
        loader.instantiateDeferred(decoded, deferredTarget, deferredTarget.commands(), &error),
        error);
    deferredTarget.endFrame();
    const entt::entity deferredAnimated = deferredTarget.lookup(animated);
    REQUIRE_FALSE(isNull(deferredAnimated));
    REQUIRE(deferredTarget.registry().try_get<hbn::AnimationBlendTree>(deferredAnimated) !=
            nullptr);
    REQUIRE(deferredTarget.registry().try_get<hbn::AnimationLOD>(deferredAnimated) != nullptr);
    const auto* deferredFoot =
        deferredTarget.registry().try_get<hbn::AnimationFootIK>(deferredAnimated);
    REQUIRE(deferredFoot != nullptr);
    CHECK(deferredFoot->left.entity == root);

    hbn::scene::Prefab prefab;
    hbn::asset::AssetGuid prefabGuid;
    prefabGuid.bytes[0] = 0x43;
    REQUIRE_MESSAGE(hbn::scene::Prefab::create(document, root, prefabGuid, prefab, &error), error);
    std::vector<std::byte> prefabBytes;
    REQUIRE_MESSAGE(prefab.encode(prefabBytes, &error), error);
    hbn::scene::Prefab loadedPrefab;
    REQUIRE_MESSAGE(hbn::scene::Prefab::decode(prefabBytes, loadedPrefab, &error), error);
    REQUIRE(loadedPrefab.world() != nullptr);
    const entt::entity prefabAnimated = loadedPrefab.world()->lookup(animated);
    REQUIRE_FALSE(isNull(prefabAnimated));
    const auto* prefabTree =
        loadedPrefab.world()->registry().try_get<hbn::AnimationBlendTree>(prefabAnimated);
    REQUIRE(prefabTree != nullptr);
    CHECK(prefabTree->parameterX == doctest::Approx(0.75F));
    CHECK(prefabTree->samples.size() == 2);
    CHECK(loadedPrefab.world()->registry().try_get<hbn::AnimationRig>(prefabAnimated) != nullptr);
    const auto* prefabFoot =
        loadedPrefab.world()->registry().try_get<hbn::AnimationFootIK>(prefabAnimated);
    REQUIRE(prefabFoot != nullptr);
    CHECK(prefabFoot->left.entity == root);
    CHECK(loadedPrefab.world()->registry().try_get<hbn::AnimationHandIK>(prefabAnimated) !=
          nullptr);
    CHECK(loadedPrefab.world()->registry().try_get<hbn::AnimationLookAtIK>(prefabAnimated) !=
          nullptr);
    const auto* prefabLOD =
        loadedPrefab.world()->registry().try_get<hbn::AnimationLOD>(prefabAnimated);
    REQUIRE(prefabLOD != nullptr);
    CHECK(prefabLOD->lowRateDistance == doctest::Approx(48.0F));

    hbn::World prefabInstance;
    REQUIRE_MESSAGE(loadedPrefab.instantiate(prefabInstance, {}, {}, &error), error);
    prefabInstance.endFrame();
    const auto prefabFeet = prefabInstance.registry().view<const hbn::AnimationFootIK>();
    REQUIRE(prefabFeet.size() == 1);
    const hbn::AnimationFootIK& instanceFoot =
        prefabInstance.registry().get<hbn::AnimationFootIK>(prefabFeet.front());
    const entt::entity instanceRoot = prefabInstance.lookup(instanceFoot.left.entity);
    REQUIRE_FALSE(isNull(instanceRoot));
    CHECK(prefabInstance.registry().get<hbn::Name>(instanceRoot).value == "Root");
    const auto prefabLODs = prefabInstance.registry().view<const hbn::AnimationLOD>();
    REQUIRE(prefabLODs.size() == 1);
    CHECK(prefabInstance.registry().get<hbn::AnimationLOD>(prefabLODs.front()).maxUpdateStride ==
          3);

    hbn::World deferredInstance;
    REQUIRE_MESSAGE(loadedPrefab.instantiateDeferred(deferredInstance, deferredInstance.commands(),
                                                     {}, {}, &error),
                    error);
    deferredInstance.endFrame();
    const auto deferredFeet = deferredInstance.registry().view<const hbn::AnimationFootIK>();
    REQUIRE(deferredFeet.size() == 1);
    const hbn::AnimationFootIK& deferredInstanceFoot =
        deferredInstance.registry().get<hbn::AnimationFootIK>(deferredFeet.front());
    const entt::entity deferredRoot = deferredInstance.lookup(deferredInstanceFoot.left.entity);
    REQUIRE_FALSE(isNull(deferredRoot));
    CHECK(deferredInstance.registry().get<hbn::Name>(deferredRoot).value == "Root");
    const auto deferredLODs = deferredInstance.registry().view<const hbn::AnimationLOD>();
    REQUIRE(deferredLODs.size() == 1);
}

TEST_CASE("scene and prefab round-trip material property blocks") {
    hbn::World source;
    const hbn::PersistentId root =
        source.commands().create({}, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Root"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    const hbn::PersistentId character =
        source.commands().create(root, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Character"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            hbn::MaterialPropertyBlock block;
            block.properties.push_back(
                hbn::MaterialPropertyValue{"_BaseColor", {0.8F, 0.2F, 0.1F, 1.0F}, 4});
            block.properties.push_back(
                hbn::MaterialPropertyValue{"_EmissiveColor", {2.0F, 0.5F, 0.25F, 0.0F}, 3});
            block.properties.push_back(
                hbn::MaterialPropertyValue{"_Metallic", {0.75F, 0.0F, 0.0F, 0.0F}, 1});
            block.properties.push_back(
                hbn::MaterialPropertyValue{"_Smoothness", {0.35F, 0.0F, 0.0F, 0.0F}, 1});
            source.registry().emplace<hbn::MaterialPropertyBlock>(entity, std::move(block));
        });
    source.endFrame();

    hbn::scene::SceneData document;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(source, {}, document, &error), error);
    REQUIRE(document.materialPropertyBlocks().size() == 1);
    const hbn::scene::SceneMaterialPropertyBlockRecord& saved =
        document.materialPropertyBlocks().front();
    CHECK(saved.entity == character);
    REQUIRE(saved.block.properties.size() == 4);
    CHECK(saved.block.properties[0].name == "_BaseColor");
    CHECK(saved.block.properties[0].components == 4);
    CHECK(saved.block.properties[0].value[3] == doctest::Approx(1.0F));
    CHECK(saved.block.properties[1].name == "_EmissiveColor");
    CHECK(saved.block.properties[1].components == 3);
    CHECK(saved.block.properties[1].value[0] == doctest::Approx(2.0F));
    CHECK(saved.block.properties[2].name == "_Metallic");
    CHECK(saved.block.properties[2].components == 1);
    CHECK(saved.block.properties[2].value[0] == doctest::Approx(0.75F));
    CHECK(saved.block.properties[3].name == "_Smoothness");
    CHECK(saved.block.properties[3].value[0] == doctest::Approx(0.35F));

    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(document, bytes, &error), error);
    hbn::scene::SceneData decoded;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader::decode(bytes, decoded, &error), error);
    REQUIRE(decoded.materialPropertyBlocks().size() == 1);
    const hbn::scene::SceneMaterialPropertyBlockRecord& decodedBlock =
        decoded.materialPropertyBlocks().front();
    CHECK(decodedBlock.entity == character);
    REQUIRE(decodedBlock.block.properties.size() == 4);
    CHECK(decodedBlock.block.properties[0].name == "_BaseColor");
    CHECK(decodedBlock.block.properties[0].components == 4);
    CHECK(decodedBlock.block.properties[0].value[0] == doctest::Approx(0.8F));
    CHECK(decodedBlock.block.properties[1].name == "_EmissiveColor");
    CHECK(decodedBlock.block.properties[1].value[1] == doctest::Approx(0.5F));
    CHECK(decodedBlock.block.properties[2].name == "_Metallic");
    CHECK(decodedBlock.block.properties[2].value[0] == doctest::Approx(0.75F));
    CHECK(decodedBlock.block.properties[3].name == "_Smoothness");
    CHECK(decodedBlock.block.properties[3].value[0] == doctest::Approx(0.35F));

    hbn::World target;
    hbn::scene::SceneLoader loader;
    REQUIRE_MESSAGE(loader.instantiate(decoded, target, &error), error);
    const entt::entity targetCharacter = target.lookup(character);
    REQUIRE_FALSE(isNull(targetCharacter));
    const auto* loadedBlock =
        target.registry().try_get<hbn::MaterialPropertyBlock>(targetCharacter);
    REQUIRE(loadedBlock != nullptr);
    REQUIRE(loadedBlock->properties.size() == 4);
    CHECK(loadedBlock->properties[0].name == "_BaseColor");
    CHECK(loadedBlock->properties[1].value[0] == doctest::Approx(2.0F));
    CHECK(loadedBlock->properties[2].value[0] == doctest::Approx(0.75F));
    CHECK(loadedBlock->properties[3].value[0] == doctest::Approx(0.35F));

    hbn::World deferredTarget;
    REQUIRE_MESSAGE(
        loader.instantiateDeferred(decoded, deferredTarget, deferredTarget.commands(), &error),
        error);
    deferredTarget.endFrame();
    const entt::entity deferredCharacter = deferredTarget.lookup(character);
    REQUIRE_FALSE(isNull(deferredCharacter));
    const auto* deferredBlock =
        deferredTarget.registry().try_get<hbn::MaterialPropertyBlock>(deferredCharacter);
    REQUIRE(deferredBlock != nullptr);
    REQUIRE(deferredBlock->properties.size() == 4);
    CHECK(deferredBlock->properties[1].components == 3);
    CHECK(deferredBlock->properties[2].value[0] == doctest::Approx(0.75F));

    hbn::scene::Prefab prefab;
    hbn::asset::AssetGuid prefabGuid;
    prefabGuid.bytes[0] = 0x44;
    REQUIRE_MESSAGE(hbn::scene::Prefab::create(document, root, prefabGuid, prefab, &error), error);
    std::vector<std::byte> prefabBytes;
    REQUIRE_MESSAGE(prefab.encode(prefabBytes, &error), error);
    hbn::scene::Prefab loadedPrefab;
    REQUIRE_MESSAGE(hbn::scene::Prefab::decode(prefabBytes, loadedPrefab, &error), error);
    REQUIRE(loadedPrefab.world() != nullptr);
    const entt::entity prefabCharacter = loadedPrefab.world()->lookup(character);
    REQUIRE_FALSE(isNull(prefabCharacter));
    const auto* prefabBlock =
        loadedPrefab.world()->registry().try_get<hbn::MaterialPropertyBlock>(prefabCharacter);
    REQUIRE(prefabBlock != nullptr);
    REQUIRE(prefabBlock->properties.size() == 4);
    CHECK(prefabBlock->properties[0].value[2] == doctest::Approx(0.1F));
    CHECK(prefabBlock->properties[3].value[0] == doctest::Approx(0.35F));

    hbn::World prefabInstance;
    REQUIRE_MESSAGE(loadedPrefab.instantiate(prefabInstance, {}, {}, &error), error);
    prefabInstance.endFrame();
    const auto prefabBlocks = prefabInstance.registry().view<const hbn::MaterialPropertyBlock>();
    REQUIRE(prefabBlocks.size() == 1);
    const hbn::MaterialPropertyBlock& instanceBlock =
        prefabInstance.registry().get<hbn::MaterialPropertyBlock>(prefabBlocks.front());
    REQUIRE(instanceBlock.properties.size() == 4);
    CHECK(instanceBlock.properties[0].name == "_BaseColor");
    CHECK(instanceBlock.properties[2].value[0] == doctest::Approx(0.75F));

    hbn::World deferredInstance;
    REQUIRE_MESSAGE(loadedPrefab.instantiateDeferred(deferredInstance, deferredInstance.commands(),
                                                     {}, {}, &error),
                    error);
    deferredInstance.endFrame();
    const auto deferredBlocks =
        deferredInstance.registry().view<const hbn::MaterialPropertyBlock>();
    REQUIRE(deferredBlocks.size() == 1);
    const hbn::MaterialPropertyBlock& deferredInstanceBlock =
        deferredInstance.registry().get<hbn::MaterialPropertyBlock>(deferredBlocks.front());
    REQUIRE(deferredInstanceBlock.properties.size() == 4);
    CHECK(deferredInstanceBlock.properties[1].value[0] == doctest::Approx(2.0F));
}
TEST_CASE("scene and prefab round-trip animation graphs and controllers") {
    hbn::World source;
    const hbn::PersistentId root =
        source.commands().create({}, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Root"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    const hbn::PersistentId animated =
        source.commands().create(root, [&source, root](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Animated"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});

            hbn::AnimationGraph graph;
            graph.enabled = true;
            graph.parameters = {
                hbn::AnimationParameter{"speed", hbn::AnimationParameterType::Float, 1.5F, false},
                hbn::AnimationParameter{"grounded", hbn::AnimationParameterType::Bool, 0.0F, true},
                hbn::AnimationParameter{"jump", hbn::AnimationParameterType::Trigger, 0.0F, false},
            };
            hbn::AnimationGraphLayer base;
            base.name = "Base";
            base.weight = 0.75F;
            base.targetWeight = 1.0F;
            base.fadeSpeed = 2.0F;
            base.boneMask = {1.0F, 0.25F};
            hbn::AnimationGraphState locomotion;
            locomotion.name = "locomotion";
            locomotion.useBlendTree = true;
            locomotion.blendMode = hbn::AnimationBlendMode::Directional2D;
            locomotion.blendParameterX = 0;
            locomotion.blendParameterY = 1;
            locomotion.synchronizePhase = false;
            locomotion.samples = {{0, 0.0F, 0.0F}, {1, 1.0F, 0.5F}};
            locomotion.speed = 1.25F;
            locomotion.loop = false;
            base.states.push_back(locomotion);
            hbn::AnimationGraphTransition transition;
            transition.fromState = 0;
            transition.toState = -1;
            transition.trigger = hbn::AnimationStateTrigger::Marker;
            transition.marker = 0x1234;
            transition.hasExitTime = true;
            transition.exitTime = 0.5F;
            transition.synchronizePhase = true;
            transition.fadeDuration = 0.3F;
            transition.fadeMode = hbn::AnimationFadeMode::NormalizedDuration;
            transition.conditions = {
                hbn::AnimationTransitionCondition{0, hbn::AnimationConditionOp::Greater, 2.0F},
                hbn::AnimationTransitionCondition{2, hbn::AnimationConditionOp::Trigger, 0.0F},
            };
            base.transitions.push_back(transition);
            base.defaultState = 0;
            base.currentState = 7;
            base.time = 3.5F;
            graph.layers.push_back(std::move(base));

            hbn::AnimationGraphLayer upper;
            upper.name = "Upper";
            upper.additive = true;
            upper.weight = 0.5F;
            hbn::AnimationGraphState wave;
            wave.name = "wave";
            wave.clipIndex = 3;
            wave.loop = false;
            upper.states.push_back(std::move(wave));
            upper.defaultState = 0;
            graph.layers.push_back(std::move(upper));
            graph.parameterValues = {9.0F, 1.0F, 0.0F};
            graph.parameterFlags = {1, 1, 1};
            source.registry().emplace<hbn::AnimationGraph>(entity, std::move(graph));

            hbn::AnimatorController controller;
            controller.controller.bytes[0] = 0x51;
            controller.controller.bytes[15] = 0xa7;
            controller.enabled = false;
            source.registry().emplace<hbn::AnimatorController>(entity, controller);

            hbn::TimelinePlayerConfig timeline;
            timeline.asset.bytes[0] = 0x61;
            timeline.loop = true;
            timeline.speed = 0.5F;
            timeline.startTime = 1.25;
            timeline.bindings = {root};
            source.registry().emplace<hbn::TimelinePlayerConfig>(entity, timeline);
        });
    source.endFrame();

    hbn::scene::SceneData document;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(source, {}, document, &error), error);
    REQUIRE(document.animationGraphs().size() == 1);
    CHECK(document.animationGraphs().front().entity == animated);
    REQUIRE(document.animatorControllers().size() == 1);
    CHECK(document.animatorControllers().front().entity == animated);
    REQUIRE(document.timelinePlayerConfigs().size() == 1);
    CHECK(document.timelinePlayerConfigs().front().entity == animated);

    std::vector<std::byte> metadata;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encodeMetadata(document, metadata, &error), error);
    hbn::scene::SceneData metadataOnly;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader::applyMetadata(metadata, metadataOnly, &error), error);
    REQUIRE(metadataOnly.animationGraphs().size() == 1);

    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(document, bytes, &error), error);
    hbn::scene::SceneData decoded;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader::decode(bytes, decoded, &error), error);
    REQUIRE(decoded.animationGraphs().size() == 1);
    const hbn::AnimationGraph& decodedGraph = decoded.animationGraphs().front().graph;
    CHECK(decoded.animationGraphs().front().entity == animated);
    CHECK(decodedGraph.enabled);
    CHECK(decodedGraph.parameterValues.empty());
    CHECK(decodedGraph.parameterFlags.empty());
    REQUIRE(decodedGraph.parameters.size() == 3);
    CHECK(decodedGraph.parameters[0].name == "speed");
    CHECK(decodedGraph.parameters[0].type == hbn::AnimationParameterType::Float);
    CHECK(decodedGraph.parameters[0].defaultValue == doctest::Approx(1.5F));
    CHECK(decodedGraph.parameters[1].type == hbn::AnimationParameterType::Bool);
    CHECK(decodedGraph.parameters[1].defaultBool);
    CHECK(decodedGraph.parameters[2].type == hbn::AnimationParameterType::Trigger);
    REQUIRE(decodedGraph.layers.size() == 2);
    const hbn::AnimationGraphLayer& decodedBase = decodedGraph.layers[0];
    CHECK(decodedBase.name == "Base");
    CHECK_FALSE(decodedBase.additive);
    CHECK(decodedBase.weight == doctest::Approx(0.75F));
    CHECK(decodedBase.targetWeight == doctest::Approx(1.0F));
    CHECK(decodedBase.fadeSpeed == doctest::Approx(2.0F));
    REQUIRE(decodedBase.boneMask.size() == 2);
    CHECK(decodedBase.boneMask[0] == doctest::Approx(1.0F));
    CHECK(decodedBase.boneMask[1] == doctest::Approx(0.25F));
    REQUIRE(decodedBase.states.size() == 1);
    const hbn::AnimationGraphState& decodedState = decodedBase.states[0];
    CHECK(decodedState.name == "locomotion");
    CHECK(decodedState.useBlendTree);
    CHECK(decodedState.blendMode == hbn::AnimationBlendMode::Directional2D);
    CHECK(decodedState.blendParameterX == 0);
    CHECK(decodedState.blendParameterY == 1);
    CHECK_FALSE(decodedState.synchronizePhase);
    CHECK(decodedState.speed == doctest::Approx(1.25F));
    CHECK_FALSE(decodedState.loop);
    REQUIRE(decodedState.samples.size() == 2);
    CHECK(decodedState.samples[1].clipIndex == 1);
    CHECK(decodedState.samples[1].x == doctest::Approx(1.0F));
    CHECK(decodedState.samples[1].y == doctest::Approx(0.5F));
    REQUIRE(decodedBase.transitions.size() == 1);
    const hbn::AnimationGraphTransition& decodedTransition = decodedBase.transitions[0];
    CHECK(decodedTransition.fromState == 0);
    CHECK(decodedTransition.toState == -1);
    CHECK(decodedTransition.trigger == hbn::AnimationStateTrigger::Marker);
    CHECK(decodedTransition.marker == 0x1234);
    CHECK(decodedTransition.hasExitTime);
    CHECK(decodedTransition.exitTime == doctest::Approx(0.5F));
    CHECK(decodedTransition.synchronizePhase);
    CHECK(decodedTransition.fadeDuration == doctest::Approx(0.3F));
    CHECK(decodedTransition.fadeMode == hbn::AnimationFadeMode::NormalizedDuration);
    REQUIRE(decodedTransition.conditions.size() == 2);
    CHECK(decodedTransition.conditions[0].parameter == 0);
    CHECK(decodedTransition.conditions[0].op == hbn::AnimationConditionOp::Greater);
    CHECK(decodedTransition.conditions[0].threshold == doctest::Approx(2.0F));
    CHECK(decodedTransition.conditions[1].op == hbn::AnimationConditionOp::Trigger);
    CHECK(decodedBase.defaultState == 0);
    CHECK(decodedBase.currentState == 0);
    CHECK(decodedBase.time == 0.0F);
    const hbn::AnimationGraphLayer& decodedUpper = decodedGraph.layers[1];
    CHECK(decodedUpper.name == "Upper");
    CHECK(decodedUpper.additive);
    CHECK(decodedUpper.weight == doctest::Approx(0.5F));
    REQUIRE(decodedUpper.states.size() == 1);
    CHECK(decodedUpper.states[0].clipIndex == 3);

    REQUIRE(decoded.animatorControllers().size() == 1);
    const hbn::AnimatorController& decodedController =
        decoded.animatorControllers().front().controller;
    CHECK(decodedController.controller ==
          document.animatorControllers().front().controller.controller);
    CHECK_FALSE(decodedController.enabled);
    REQUIRE(decoded.timelinePlayerConfigs().size() == 1);
    const hbn::TimelinePlayerConfig& decodedTimeline =
        decoded.timelinePlayerConfigs().front().config;
    CHECK(decodedTimeline.asset == document.timelinePlayerConfigs().front().config.asset);
    CHECK(decodedTimeline.loop);
    CHECK(decodedTimeline.speed == doctest::Approx(0.5F));
    CHECK(decodedTimeline.startTime == doctest::Approx(1.25));
    REQUIRE(decodedTimeline.bindings.size() == 1);
    CHECK(decodedTimeline.bindings[0] == root);

    hbn::World target;
    hbn::scene::SceneLoader loader;
    REQUIRE_MESSAGE(loader.instantiate(decoded, target, &error), error);
    const entt::entity targetAnimated = target.lookup(animated);
    REQUIRE_FALSE(isNull(targetAnimated));
    const auto* loadedGraph = target.registry().try_get<hbn::AnimationGraph>(targetAnimated);
    REQUIRE(loadedGraph != nullptr);
    CHECK(loadedGraph->layers.size() == 2);
    CHECK(loadedGraph->layers[1].states[0].clipIndex == 3);
    const auto* loadedController =
        target.registry().try_get<hbn::AnimatorController>(targetAnimated);
    REQUIRE(loadedController != nullptr);
    CHECK_FALSE(loadedController->enabled);
    const auto* loadedTimeline =
        target.registry().try_get<hbn::TimelinePlayerConfig>(targetAnimated);
    REQUIRE(loadedTimeline != nullptr);
    CHECK(loadedTimeline->loop);
    CHECK(loadedTimeline->bindings.size() == 1);

    hbn::World deferredTarget;
    REQUIRE_MESSAGE(
        loader.instantiateDeferred(decoded, deferredTarget, deferredTarget.commands(), &error),
        error);
    deferredTarget.endFrame();
    const entt::entity deferredAnimated = deferredTarget.lookup(animated);
    REQUIRE_FALSE(isNull(deferredAnimated));
    REQUIRE(deferredTarget.registry().try_get<hbn::AnimationGraph>(deferredAnimated) != nullptr);
    REQUIRE(deferredTarget.registry().try_get<hbn::AnimatorController>(deferredAnimated) !=
            nullptr);
    REQUIRE(deferredTarget.registry().try_get<hbn::TimelinePlayerConfig>(deferredAnimated) !=
            nullptr);

    hbn::scene::Prefab prefab;
    hbn::asset::AssetGuid prefabGuid;
    prefabGuid.bytes[0] = 0x52;
    REQUIRE_MESSAGE(hbn::scene::Prefab::create(document, root, prefabGuid, prefab, &error), error);
    std::vector<std::byte> prefabBytes;
    REQUIRE_MESSAGE(prefab.encode(prefabBytes, &error), error);
    hbn::scene::Prefab loadedPrefab;
    REQUIRE_MESSAGE(hbn::scene::Prefab::decode(prefabBytes, loadedPrefab, &error), error);
    REQUIRE(loadedPrefab.world() != nullptr);
    const entt::entity prefabAnimated = loadedPrefab.world()->lookup(animated);
    REQUIRE_FALSE(isNull(prefabAnimated));
    const auto* prefabGraph =
        loadedPrefab.world()->registry().try_get<hbn::AnimationGraph>(prefabAnimated);
    REQUIRE(prefabGraph != nullptr);
    CHECK(prefabGraph->layers[1].name == "Upper");
    CHECK(prefabGraph->layers[0].transitions.size() == 1);
    REQUIRE(loadedPrefab.world()->registry().try_get<hbn::AnimatorController>(prefabAnimated) !=
            nullptr);
    const auto* prefabTimeline =
        loadedPrefab.world()->registry().try_get<hbn::TimelinePlayerConfig>(prefabAnimated);
    REQUIRE(prefabTimeline != nullptr);
    CHECK(prefabTimeline->loop);
    CHECK(prefabTimeline->bindings.size() == 1);
}

TEST_CASE("scene and prefab round-trip video players") {
    hbn::World source;
    const hbn::PersistentId root =
        source.commands().create({}, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Root"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    const hbn::PersistentId videoEntity =
        source.commands().create(root, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Video"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            hbn::VideoPlayer video;
            video.assetPath = "video/intro.webm";
            video.subtitlePath = "video/intro.vtt";
            video.playOnAwake = false;
            video.paused = true;
            video.loop = true;
            video.muted = true;
            video.muteEmbeddedAudio = true;
            video.volume = 0.3F;
            video.playbackSpeed = 1.25F;
            video.renderMode = hbn::VideoRenderMode::Fullscreen;
            video.aspectMode = hbn::VideoAspectMode::Cover;
            video.surfaceSize = {2.0F, 1.0F};
            video.doubleSided = true;
            video.receiveScenePostProcess = false;
            video.subtitlesEnabled = false;
            video.sortingLayer = 3;
            video.sortingOrder = -2;
            video.rendererPriority = 4;
            video.restartRequested = true;
            video.seekRequested = true;
            video.seekTime = 5.0;
            source.registry().emplace<hbn::VideoPlayer>(entity, std::move(video));
        });
    source.endFrame();

    hbn::scene::SceneData document;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(source, {}, document, &error), error);
    REQUIRE(document.videoPlayers().size() == 1);
    CHECK(document.videoPlayers().front().entity == videoEntity);
    CHECK_FALSE(document.videoPlayers().front().player.restartRequested);
    CHECK_FALSE(document.videoPlayers().front().player.seekRequested);

    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(document, bytes, &error), error);
    hbn::scene::SceneData decoded;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader::decode(bytes, decoded, &error), error);
    REQUIRE(decoded.videoPlayers().size() == 1);
    const hbn::VideoPlayer& decodedVideo = decoded.videoPlayers().front().player;
    CHECK(decodedVideo.assetPath == "video/intro.webm");
    CHECK(decodedVideo.subtitlePath == "video/intro.vtt");
    CHECK_FALSE(decodedVideo.playOnAwake);
    CHECK(decodedVideo.paused);
    CHECK(decodedVideo.loop);
    CHECK(decodedVideo.muted);
    CHECK(decodedVideo.muteEmbeddedAudio);
    CHECK(decodedVideo.volume == doctest::Approx(0.3F));
    CHECK(decodedVideo.playbackSpeed == doctest::Approx(1.25F));
    CHECK(decodedVideo.renderMode == hbn::VideoRenderMode::Fullscreen);
    CHECK(decodedVideo.aspectMode == hbn::VideoAspectMode::Cover);
    CHECK(decodedVideo.surfaceSize.x == doctest::Approx(2.0F));
    CHECK(decodedVideo.surfaceSize.y == doctest::Approx(1.0F));
    CHECK(decodedVideo.doubleSided);
    CHECK_FALSE(decodedVideo.receiveScenePostProcess);
    CHECK_FALSE(decodedVideo.subtitlesEnabled);
    CHECK(decodedVideo.sortingLayer == 3);
    CHECK(decodedVideo.sortingOrder == -2);
    CHECK(decodedVideo.rendererPriority == 4);

    hbn::World target;
    hbn::scene::SceneLoader loader;
    REQUIRE_MESSAGE(loader.instantiate(decoded, target, &error), error);
    const entt::entity targetVideo = target.lookup(videoEntity);
    REQUIRE_FALSE(isNull(targetVideo));
    const auto* loaded = target.registry().try_get<hbn::VideoPlayer>(targetVideo);
    REQUIRE(loaded != nullptr);
    CHECK(loaded->assetPath == "video/intro.webm");
    CHECK(loaded->loop);
    CHECK_FALSE(loaded->restartRequested);
    CHECK_FALSE(loaded->seekRequested);

    hbn::World deferredTarget;
    REQUIRE_MESSAGE(
        loader.instantiateDeferred(decoded, deferredTarget, deferredTarget.commands(), &error),
        error);
    deferredTarget.endFrame();
    const entt::entity deferredVideo = deferredTarget.lookup(videoEntity);
    REQUIRE_FALSE(isNull(deferredVideo));
    REQUIRE(deferredTarget.registry().try_get<hbn::VideoPlayer>(deferredVideo) != nullptr);

    hbn::scene::Prefab prefab;
    hbn::asset::AssetGuid prefabGuid;
    prefabGuid.bytes[0] = 0x47;
    REQUIRE_MESSAGE(hbn::scene::Prefab::create(document, root, prefabGuid, prefab, &error), error);
    std::vector<std::byte> prefabBytes;
    REQUIRE_MESSAGE(prefab.encode(prefabBytes, &error), error);
    hbn::scene::Prefab loadedPrefab;
    REQUIRE_MESSAGE(hbn::scene::Prefab::decode(prefabBytes, loadedPrefab, &error), error);
    REQUIRE(loadedPrefab.world() != nullptr);
    const entt::entity prefabVideo = loadedPrefab.world()->lookup(videoEntity);
    REQUIRE_FALSE(isNull(prefabVideo));
    const auto* prefabPlayer =
        loadedPrefab.world()->registry().try_get<hbn::VideoPlayer>(prefabVideo);
    REQUIRE(prefabPlayer != nullptr);
    CHECK(prefabPlayer->assetPath == "video/intro.webm");
    CHECK(prefabPlayer->subtitlePath == "video/intro.vtt");

    hbn::World prefabInstance;
    REQUIRE_MESSAGE(loadedPrefab.instantiate(prefabInstance, {}, {}, &error), error);
    prefabInstance.endFrame();
    const entt::entity instanceVideo = prefabInstance.lookup(videoEntity);
    REQUIRE_FALSE(isNull(instanceVideo));
    const auto* instancePlayer = prefabInstance.registry().try_get<hbn::VideoPlayer>(instanceVideo);
    REQUIRE(instancePlayer != nullptr);
    CHECK(instancePlayer->assetPath == "video/intro.webm");
    CHECK(instancePlayer->playbackSpeed == doctest::Approx(1.25F));
}

TEST_CASE("scene and prefab round-trip timeline player configs") {
    hbn::World source;
    const hbn::PersistentId root =
        source.commands().create({}, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Root"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    const hbn::PersistentId target =
        source.commands().create(root, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Target"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    const hbn::PersistentId player =
        source.commands().create(root, [&source, target](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Timeline"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            hbn::TimelinePlayerConfig config;
            config.asset.bytes[0] = 0x11;
            config.asset.bytes[15] = 0x22;
            config.loop = true;
            config.speed = 0.5F;
            config.startTime = 1.25;
            config.bindings = {target, hbn::PersistentId::invalid()};
            source.registry().emplace<hbn::TimelinePlayerConfig>(entity, std::move(config));
        });
    source.endFrame();

    hbn::scene::SceneData document;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(source, {}, document, &error), error);
    REQUIRE(document.timelinePlayerConfigs().size() == 1);
    CHECK(document.timelinePlayerConfigs().front().entity == player);

    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(document, bytes, &error), error);
    hbn::scene::SceneData decoded;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader::decode(bytes, decoded, &error), error);
    REQUIRE(decoded.timelinePlayerConfigs().size() == 1);
    const hbn::TimelinePlayerConfig& decodedConfig = decoded.timelinePlayerConfigs().front().config;
    CHECK(decodedConfig.asset.bytes[0] == 0x11);
    CHECK(decodedConfig.asset.bytes[15] == 0x22);
    CHECK(decodedConfig.loop);
    CHECK(decodedConfig.speed == doctest::Approx(0.5F));
    CHECK(decodedConfig.startTime == doctest::Approx(1.25));
    REQUIRE(decodedConfig.bindings.size() == 2);
    CHECK(decodedConfig.bindings[0] == target);
    CHECK_FALSE(decodedConfig.bindings[1].valid());

    hbn::World loaded;
    hbn::scene::SceneLoader loader;
    REQUIRE_MESSAGE(loader.instantiate(decoded, loaded, &error), error);
    const entt::entity loadedPlayer = loaded.lookup(player);
    REQUIRE_FALSE(isNull(loadedPlayer));
    const auto* loadedConfig = loaded.registry().try_get<hbn::TimelinePlayerConfig>(loadedPlayer);
    REQUIRE(loadedConfig != nullptr);
    CHECK(loadedConfig->bindings == decodedConfig.bindings);

    hbn::World deferred;
    REQUIRE_MESSAGE(loader.instantiateDeferred(decoded, deferred, deferred.commands(), &error),
                    error);
    deferred.endFrame();
    const entt::entity deferredPlayer = deferred.lookup(player);
    REQUIRE_FALSE(isNull(deferredPlayer));
    const auto* deferredConfig =
        deferred.registry().try_get<hbn::TimelinePlayerConfig>(deferredPlayer);
    REQUIRE(deferredConfig != nullptr);
    CHECK(deferredConfig->speed == doctest::Approx(0.5F));

    hbn::scene::Prefab prefab;
    hbn::asset::AssetGuid prefabGuid;
    prefabGuid.bytes[0] = 0x33;
    REQUIRE_MESSAGE(hbn::scene::Prefab::create(document, root, prefabGuid, prefab, &error), error);
    std::vector<std::byte> prefabBytes;
    REQUIRE_MESSAGE(prefab.encode(prefabBytes, &error), error);
    hbn::scene::Prefab loadedPrefab;
    REQUIRE_MESSAGE(hbn::scene::Prefab::decode(prefabBytes, loadedPrefab, &error), error);
    hbn::World instance;
    hbn::PersistentId instanceRoot;
    REQUIRE_MESSAGE(loadedPrefab.instantiate(instance, {}, {}, &error, nullptr, &instanceRoot),
                    error);
    const entt::entity instancePlayer = instance.lookup(player);
    REQUIRE_FALSE(isNull(instancePlayer));
    const auto* instanceConfig =
        instance.registry().try_get<hbn::TimelinePlayerConfig>(instancePlayer);
    REQUIRE(instanceConfig != nullptr);
    REQUIRE(instanceConfig->bindings.size() == 2);
    const entt::entity instanceTarget = instance.lookup(target);
    REQUIRE_FALSE(isNull(instanceTarget));
    CHECK(instanceConfig->bindings[0] == instance.persistentId(instanceTarget));
    CHECK_FALSE(instanceConfig->bindings[1].valid());
}

TEST_CASE("scene and prefab round-trip vfx emitters") {
    hbn::World source;
    hbn::vfx::VfxEmitter emitter;
    emitter.effect.name = "sparks";
    emitter.effect.emissionRate = 12.5f;
    emitter.effect.lifetime = 2.0f;
    emitter.effect.startSpeed = 3.0f;
    emitter.effect.gravity = hbn::Vec3{0.0f, -4.0f, 0.0f};
    emitter.effect.size = 0.75f;
    emitter.effect.duration = 3.0f;
    emitter.effect.looping = false;
    emitter.effect.maxParticles = 64;
    emitter.effect.seed = 99;
    emitter.effect.color = hbn::Vec4{0.9f, 0.2f, 0.1f, 1.0f};
    emitter.effect.colorOverLife.setEndpoints(hbn::Vec4{1.0f, 0.8f, 0.2f, 1.0f},
                                              hbn::Vec4{0.1f, 0.2f, 1.0f, 0.0f});
    emitter.effect.sizeOverLife.setEndpoints(0.5f, 1.5f);
    emitter.effect.alphaOverLife.setEndpoints(1.0f, 0.0f);
    emitter.effect.emissionOverLife.setEndpoints(0.25f, 1.0f);
    emitter.effect.softParticles = false;
    emitter.effect.softDistance = 0.37f;
    emitter.assetPath = "sparks.vfxb";
    emitter.playing = false;
    emitter.playRate = 0.5f;
    emitter.gpuUseEffectDesc = true;
    emitter.sortingLayer = 2;
    emitter.sortingOrder = -4;
    emitter.rendererPriority = 6;
    hbn::vfx::VfxProperty tint;
    tint.name = "Tint";
    tint.kind = hbn::vfx::VfxPropertyKind::Color;
    tint.values = {0.2f, 0.4f, 0.6f, 0.8f};
    emitter.properties.push_back(tint);

    const hbn::PersistentId root =
        source.commands().create({}, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Root"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    const hbn::PersistentId vfx =
        source.commands().create(root, [&source, &emitter](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Sparks"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            source.registry().emplace<hbn::vfx::VfxEmitter>(entity, emitter);
        });
    source.endFrame();

    hbn::scene::SceneData document;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(source, {}, document, &error), error);
    REQUIRE(document.vfxEmitters().size() == 1);
    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(document, bytes, &error), error);
    hbn::scene::SceneData decoded;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader::decode(bytes, decoded, &error), error);
    REQUIRE(decoded.vfxEmitters().size() == 1);
    CHECK(decoded.vfxEmitters().front().entity == vfx);
    CHECK(decoded.vfxEmitters().front().emitter.effect.name == "sparks");
    CHECK(decoded.vfxEmitters().front().emitter.effect.colorOverLife.keys[0].color.x ==
          doctest::Approx(1.0f));
    CHECK(decoded.vfxEmitters().front().emitter.effect.sizeOverLife.keys[1].value ==
          doctest::Approx(1.5f));
    CHECK(decoded.vfxEmitters().front().emitter.properties.size() == 1);

    hbn::World target;
    hbn::scene::SceneLoader loader;
    REQUIRE_MESSAGE(loader.instantiate(decoded, target, &error), error);
    const entt::entity targetRoot = target.lookup(root);
    const entt::entity targetVfx = target.lookup(vfx);
    REQUIRE_FALSE(isNull(targetRoot));
    REQUIRE_FALSE(isNull(targetVfx));
    const hbn::vfx::VfxEmitter* loaded = target.registry().try_get<hbn::vfx::VfxEmitter>(targetVfx);
    REQUIRE(loaded != nullptr);
    CHECK(loaded->effect.name == "sparks");
    CHECK(loaded->effect.emissionRate == doctest::Approx(12.5f));
    CHECK(loaded->assetPath == "sparks.vfxb");
    CHECK_FALSE(loaded->effect.looping);
    CHECK(loaded->effect.softParticles == false);
    CHECK(loaded->effect.softDistance == doctest::Approx(0.37f));
    CHECK(loaded->sortingOrder == -4);
    CHECK(loaded->rendererPriority == 6);
    REQUIRE(loaded->properties.size() == 1);
    CHECK(loaded->properties.front().name == "Tint");
    CHECK(loaded->properties.front().values[3] == doctest::Approx(0.8f));

    hbn::scene::Prefab prefab;
    hbn::asset::AssetGuid prefabGuid;
    prefabGuid.bytes[0] = 0x42;
    REQUIRE_MESSAGE(hbn::scene::Prefab::create(document, root, prefabGuid, prefab, &error), error);
    std::vector<std::byte> prefabBytes;
    REQUIRE_MESSAGE(prefab.encode(prefabBytes, &error), error);
    hbn::scene::Prefab loadedPrefab;
    REQUIRE_MESSAGE(hbn::scene::Prefab::decode(prefabBytes, loadedPrefab, &error), error);
    REQUIRE(loadedPrefab.world() != nullptr);
    const entt::entity prefabEmitter = loadedPrefab.world()->lookup(vfx);
    REQUIRE_FALSE(isNull(prefabEmitter));
    const hbn::vfx::VfxEmitter* prefabVfx =
        loadedPrefab.world()->registry().try_get<hbn::vfx::VfxEmitter>(prefabEmitter);
    REQUIRE(prefabVfx != nullptr);
    CHECK(prefabVfx->effect.name == "sparks");
    CHECK(prefabVfx->effect.softDistance == doctest::Approx(0.37f));
    CHECK(prefabVfx->assetPath == "sparks.vfxb");
}

TEST_CASE("scene round trips AI components and prefabs") {
    hbn::World source;
    const hbn::PersistentId rootId = source.commands().create();
    const hbn::PersistentId agentId = source.commands().create(rootId);
    source.endFrame();
    const entt::entity root = source.lookup(rootId);
    const entt::entity agent = source.lookup(agentId);
    REQUIRE_FALSE(isNull(root));
    REQUIRE_FALSE(isNull(agent));
    source.registry().emplace<hbn::LocalTransform>(root, hbn::LocalTransform{});
    source.registry().emplace<hbn::LocalTransform>(agent, hbn::LocalTransform{});

    hbn::NavAgent nav;
    nav.agentType = 2;
    nav.speed = 5.5f;
    nav.avoidance = hbn::NavAgentAvoidance::Crowd;
    source.registry().emplace<hbn::NavAgent>(agent, nav);

    hbn::NavMeshVolume volume;
    volume.center = hbn::Vec3{1.0f, 2.0f, 3.0f};
    volume.extents = hbn::Vec3{8.0f, 4.0f, 6.0f};
    volume.source = hbn::NavMeshVolumeSource::Collision;
    source.registry().emplace<hbn::NavMeshVolume>(root, volume);

    hbn::BehaviorTreeAgent behavior;
    behavior.asset.bytes[0] = 0x91;
    behavior.tickInterval = 0.25f;
    hbn::BlackboardValue boolValue;
    boolValue.name = "alert";
    boolValue.type = hbn::BlackboardValueType::Bool;
    boolValue.boolValue = true;
    behavior.blackboard.push_back(boolValue);
    hbn::BlackboardValue vecValue;
    vecValue.name = "home";
    vecValue.type = hbn::BlackboardValueType::Vec3;
    vecValue.vec3Value = hbn::Vec3{4.0f, 5.0f, 6.0f};
    behavior.blackboard.push_back(vecValue);
    source.registry().emplace<hbn::BehaviorTreeAgent>(agent, behavior);

    hbn::scene::SceneData saved;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(source, {}, saved, &error), error);
    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(saved, bytes, &error), error);

    hbn::scene::SceneData decoded;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader::decode(bytes, decoded, &error), error);
    hbn::World target;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader{}.instantiate(decoded, target, &error), error);

    const entt::entity targetAgent = target.lookup(agentId);
    const entt::entity targetRoot = target.lookup(rootId);
    REQUIRE_FALSE(isNull(targetAgent));
    REQUIRE_FALSE(isNull(targetRoot));
    const hbn::NavAgent& loadedNav = target.registry().get<hbn::NavAgent>(targetAgent);
    CHECK(loadedNav.agentType == nav.agentType);
    CHECK(loadedNav.speed == nav.speed);
    CHECK(loadedNav.avoidance == hbn::NavAgentAvoidance::Crowd);
    const hbn::NavMeshVolume& loadedVolume = target.registry().get<hbn::NavMeshVolume>(targetRoot);
    CHECK(loadedVolume.center == volume.center);
    CHECK(loadedVolume.extents == volume.extents);
    CHECK(loadedVolume.source == hbn::NavMeshVolumeSource::Collision);
    const hbn::BehaviorTreeAgent& loadedBehavior =
        target.registry().get<hbn::BehaviorTreeAgent>(targetAgent);
    CHECK(loadedBehavior.asset == behavior.asset);
    CHECK(loadedBehavior.tickInterval == behavior.tickInterval);
    REQUIRE(loadedBehavior.blackboard.size() == 2);
    CHECK(loadedBehavior.blackboard[0].name == "alert");
    CHECK(loadedBehavior.blackboard[0].type == hbn::BlackboardValueType::Bool);
    CHECK(loadedBehavior.blackboard[0].boolValue);
    CHECK(loadedBehavior.blackboard[1].name == "home");
    CHECK(loadedBehavior.blackboard[1].vec3Value == (hbn::Vec3{4.0f, 5.0f, 6.0f}));

    hbn::asset::AssetGuid prefabGuid;
    prefabGuid.bytes[0] = 0x92;
    hbn::scene::Prefab prefab;
    REQUIRE_MESSAGE(hbn::scene::Prefab::create(saved, agentId, prefabGuid, prefab, &error), error);
    hbn::World prefabWorld;
    REQUIRE_MESSAGE(prefab.instantiate(prefabWorld, {}, {}, &error), error);
    const auto prefabNavs = prefabWorld.registry().view<const hbn::NavAgent>();
    REQUIRE(prefabNavs.size() == 1);
    CHECK(prefabWorld.registry().get<hbn::NavAgent>(prefabNavs.front()).speed == nav.speed);
    const auto prefabBehaviors = prefabWorld.registry().view<const hbn::BehaviorTreeAgent>();
    REQUIRE(prefabBehaviors.size() == 1);
    CHECK(prefabWorld.registry()
              .get<hbn::BehaviorTreeAgent>(prefabBehaviors.front())
              .blackboard.size() == 2);
}

TEST_CASE("deferred instantiation leaves the target empty when hierarchy validation fails") {
    hbn::World source;
    source.commands().createWithId(hbn::PersistentId(10));
    source.commands().createWithId(hbn::PersistentId(11));
    source.endFrame();
    const entt::entity ten = source.lookup(hbn::PersistentId(10));
    const entt::entity eleven = source.lookup(hbn::PersistentId(11));
    REQUIRE_FALSE(isNull(ten));
    REQUIRE_FALSE(isNull(eleven));
    source.registry().emplace<hbn::Parent>(ten, hbn::Parent{eleven});
    source.registry().emplace<hbn::Parent>(eleven, hbn::Parent{ten});

    hbn::scene::SceneData scene;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(source, {}, scene, &error), error);

    hbn::scene::SceneLoader loader;
    hbn::World target;
    std::vector<hbn::PersistentId> created;
    CHECK_FALSE(
        loader.instantiateDeferred(scene, target, target.commands(), &error, nullptr, &created));
    CHECK_FALSE(error.empty());
    CHECK(created.empty());
    target.endFrame();
    CHECK(target.registry().view<hbn::PersistentId>().size() == 0);
}

TEST_CASE("vfx particle integration matches serial execution with jobs") {
    const bool previousInitialized = hbn::jobs::initialized();
    const std::uint32_t previousWorkers = hbn::jobs::workerCount();
    hbn::jobs::shutdown();

    hbn::vfx::VfxEffectDesc effect;
    effect.name = "jobs particle test";
    effect.emissionRate = 16384.0f;
    effect.lifetime = 1000.0f;
    effect.startSpeed = 2.0f;
    effect.size = 0.25f;
    effect.duration = 1000.0f;
    effect.looping = true;
    effect.maxParticles = 16384;
    effect.seed = 42;

    hbn::vfx::VfxSimulation serial(effect);
    serial.step(1.0f, true);
    REQUIRE(serial.particles().size() == 16384);

    std::string error;
    REQUIRE_MESSAGE(hbn::jobs::initialize(hbn::jobs::Config{2}, &error), error);

    hbn::vfx::VfxEffectDesc smallEffect = effect;
    smallEffect.emissionRate = 8192.0f;
    smallEffect.maxParticles = 8192;
    hbn::jobs::resetStats();
    hbn::vfx::VfxSimulation small(smallEffect);
    small.step(1.0f, true);
    CHECK(hbn::jobs::stats().parallelCalls == 0);

    hbn::jobs::resetStats();
    hbn::vfx::VfxSimulation parallel(effect);
    parallel.step(1.0f, true);
    REQUIRE(parallel.particles().size() == serial.particles().size());
    if (hbn::jobs::compiledIn() && hbn::jobs::workerCount() > 1) {
        CHECK(hbn::jobs::stats().parallelCalls > 0);
    }

    for (std::size_t index = 0; index < serial.particles().size(); ++index) {
        const hbn::vfx::VfxParticle& lhs = serial.particles()[index];
        const hbn::vfx::VfxParticle& rhs = parallel.particles()[index];
        CHECK(lhs.position.x == rhs.position.x);
        CHECK(lhs.position.y == rhs.position.y);
        CHECK(lhs.position.z == rhs.position.z);
        CHECK(lhs.velocity.x == rhs.velocity.x);
        CHECK(lhs.velocity.y == rhs.velocity.y);
        CHECK(lhs.velocity.z == rhs.velocity.z);
        CHECK(lhs.age == rhs.age);
        CHECK(lhs.lifetime == rhs.lifetime);
        CHECK(lhs.size == rhs.size);
        CHECK(lhs.color == rhs.color);
    }

    serial.step(1.0f / 60.0f, false);
    parallel.step(1.0f / 60.0f, false);
    REQUIRE(parallel.particles().size() == serial.particles().size());
    for (std::size_t index = 0; index < serial.particles().size(); ++index) {
        CHECK(serial.particles()[index].position.x == parallel.particles()[index].position.x);
        CHECK(serial.particles()[index].position.y == parallel.particles()[index].position.y);
        CHECK(serial.particles()[index].position.z == parallel.particles()[index].position.z);
        CHECK(serial.particles()[index].color == parallel.particles()[index].color);
    }

    hbn::jobs::shutdown();
    if (previousInitialized) {
        REQUIRE(hbn::jobs::initialize(hbn::jobs::Config{previousWorkers}, &error));
    }
}

TEST_CASE("humanoid avatar asset parses mappings and rejects malformed documents") {
    hbn::animation::HumanoidAvatarDesc avatar;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::parseHumanoidAvatar(
                        R"({
                            "version": 1,
                            "skeleton": "guid:00112233445566778899aabbccddeeff",
                            "hipsHeight": 1.25,
                            "bones": [
                                {"role": "Hips", "bone": "Hips"},
                                {"role": "Spine", "bone": "Spine"}
                            ]
                        })",
                        avatar, &error),
                    error);
    CHECK(avatar.version == 1);
    CHECK(avatar.skeleton == "guid:00112233445566778899aabbccddeeff");
    CHECK(avatar.hipsHeight == doctest::Approx(1.25f));
    REQUIRE(avatar.bones.size() == 2);
    CHECK(avatar.bones[0].role == "Hips");
    CHECK(avatar.bones[1].bone == "Spine");

    CHECK_FALSE(hbn::scene::parseHumanoidAvatar(R"({"version": 2})", avatar, &error));
    CHECK(error.find("version") != std::string::npos);
    CHECK_FALSE(hbn::scene::parseHumanoidAvatar(R"({"version": 1, "bones": [{"role": "Hips"}]})",
                                                avatar, &error));
    CHECK(error.find("bone") != std::string::npos);
}

TEST_CASE("scene and prefab round-trip destructibles") {
    hbn::World source;
    const hbn::PersistentId root =
        source.commands().create({}, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Root"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    const hbn::PersistentId character =
        source.commands().create(root, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Character"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    const hbn::PersistentId partA =
        source.commands().create(character, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Sword"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    const hbn::PersistentId partB =
        source.commands().create(character, [&source](const entt::entity entity) {
            source.registry().emplace<hbn::Name>(entity, hbn::Name{"Shield"});
            source.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        });
    source.endFrame();

    hbn::Destructible destructible;
    destructible.kind = hbn::DestructionKind::Character;
    destructible.fracture.bytes[0] = 0x42;
    destructible.health = 25.0F;
    destructible.impactThreshold = 3.0F;
    destructible.debrisLifetime = 2.0F;
    destructible.maxChunks = 8;
    destructible.detachableParts = {partA, partB};
    destructible.enabled = false;
    source.registry().emplace<hbn::Destructible>(source.lookup(character), destructible);

    hbn::scene::SceneData document;
    std::string error;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::write(source, {}, document, &error), error);
    REQUIRE(document.destructibles().size() == 1);
    const hbn::scene::SceneDestructibleRecord& saved = document.destructibles().front();
    CHECK(saved.entity == character);
    CHECK(saved.destructible.kind == hbn::DestructionKind::Character);
    CHECK(saved.destructible.fracture == destructible.fracture);
    CHECK(saved.destructible.health == doctest::Approx(25.0F));
    CHECK(saved.destructible.impactThreshold == doctest::Approx(3.0F));
    CHECK(saved.destructible.debrisLifetime == doctest::Approx(2.0F));
    CHECK(saved.destructible.maxChunks == 8U);
    REQUIRE(saved.destructible.detachableParts.size() == 2);
    CHECK(saved.destructible.detachableParts[0] == partA);
    CHECK(saved.destructible.detachableParts[1] == partB);
    CHECK_FALSE(saved.destructible.enabled);

    std::vector<std::byte> metadata;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encodeMetadata(document, metadata, &error), error);
    hbn::scene::SceneData metadataOnly;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader::applyMetadata(metadata, metadataOnly, &error), error);
    REQUIRE(metadataOnly.destructibles().size() == 1);
    CHECK(metadataOnly.destructibles().front().destructible.maxChunks == 8U);

    std::vector<std::byte> bytes;
    REQUIRE_MESSAGE(hbn::scene::SceneWriter::encode(document, bytes, &error), error);
    hbn::scene::SceneData decoded;
    REQUIRE_MESSAGE(hbn::scene::SceneLoader::decode(bytes, decoded, &error), error);
    REQUIRE(decoded.destructibles().size() == 1);
    const hbn::Destructible& decodedDestructible = decoded.destructibles().front().destructible;
    CHECK(decodedDestructible.kind == hbn::DestructionKind::Character);
    CHECK(decodedDestructible.health == doctest::Approx(25.0F));
    CHECK(decodedDestructible.maxChunks == 8U);
    CHECK(decodedDestructible.detachableParts.size() == 2);
    CHECK_FALSE(decodedDestructible.enabled);

    hbn::World target;
    hbn::scene::SceneLoader loader;
    REQUIRE_MESSAGE(loader.instantiate(decoded, target, &error), error);
    const entt::entity targetCharacter = target.lookup(character);
    REQUIRE_FALSE(isNull(targetCharacter));
    const auto* loaded = target.registry().try_get<hbn::Destructible>(targetCharacter);
    REQUIRE(loaded != nullptr);
    REQUIRE(loaded->detachableParts.size() == 2);
    CHECK_FALSE(isNull(target.lookup(loaded->detachableParts[0])));
    CHECK_FALSE(isNull(target.lookup(loaded->detachableParts[1])));
    CHECK_FALSE(target.registry().any_of<hbn::DestructibleState>(targetCharacter));

    hbn::World deferredTarget;
    REQUIRE_MESSAGE(
        loader.instantiateDeferred(decoded, deferredTarget, deferredTarget.commands(), &error),
        error);
    deferredTarget.endFrame();
    const entt::entity deferredCharacter = deferredTarget.lookup(character);
    REQUIRE_FALSE(isNull(deferredCharacter));
    const auto* deferred = deferredTarget.registry().try_get<hbn::Destructible>(deferredCharacter);
    REQUIRE(deferred != nullptr);
    REQUIRE(deferred->detachableParts.size() == 2);
    CHECK_FALSE(isNull(deferredTarget.lookup(deferred->detachableParts[0])));

    hbn::scene::Prefab prefab;
    hbn::asset::AssetGuid prefabGuid;
    prefabGuid.bytes[0] = 0x53;
    REQUIRE_MESSAGE(hbn::scene::Prefab::create(document, root, prefabGuid, prefab, &error), error);
    REQUIRE(prefab.world() != nullptr);
    const entt::entity prefabCharacter = prefab.world()->lookup(character);
    REQUIRE_FALSE(isNull(prefabCharacter));
    const auto* prefabDestructible =
        prefab.world()->registry().try_get<hbn::Destructible>(prefabCharacter);
    REQUIRE(prefabDestructible != nullptr);
    REQUIRE(prefabDestructible->detachableParts.size() == 2);
    CHECK_FALSE(isNull(prefab.world()->lookup(prefabDestructible->detachableParts[0])));

    hbn::World instance;
    REQUIRE_MESSAGE(prefab.instantiate(instance, {}, {}, &error), error);
    instance.endFrame();
    const auto instances = instance.registry().view<const hbn::Destructible>();
    REQUIRE(instances.size() == 1);
    const hbn::Destructible& instanceDestructible =
        instances.get<const hbn::Destructible>(instances.front());
    REQUIRE(instanceDestructible.detachableParts.size() == 2);
    CHECK_FALSE(isNull(instance.lookup(instanceDestructible.detachableParts[0])));
    CHECK_FALSE(isNull(instance.lookup(instanceDestructible.detachableParts[1])));
}
