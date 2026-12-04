#include "hbn/scene/scene_loader.hpp"

#include "audio_metadata.hpp"
#include "scene_format.hpp"

#include <hbn/core/cell_id.hpp>
#include <hbn/core/log.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/command_buffer.hpp>
#include <hbn/world/persistent_id_index.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_HAS_HBG)
#include <hbn/components/render.hpp>
#endif

#if defined(HBN_HAS_PARCEL)

#include <parcel/assets/scene_asset.hpp>
#include <parcel/scene/component_codec.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hbn::scene {
namespace {

using EntityMap = std::unordered_map<std::uint64_t, entt::entity>;
using PersistentIdMap = std::unordered_map<std::uint64_t, PersistentId>;

PersistentId targetIdFor(const SceneLoadOptions& options, std::uint64_t source) noexcept {
    return options.cellSlot == kGlobalCellSlot
               ? PersistentId(source)
               : toCellEntityId(PersistentId(source), options.cellSlot);
}

template <typename T>
void takeStagedComponent(World& target, World& source, const entt::entity targetEntity,
                         const entt::entity sourceEntity) {
    T* value = source.registry().try_get<T>(sourceEntity);
    if (value != nullptr) {
        target.registry().emplace_or_replace<T>(targetEntity, std::move(*value));
    }
}

using TransferTypes = std::tuple<
    std::type_identity<Name>, std::type_identity<LocalTransform>, std::type_identity<Layer>,
    std::type_identity<Disabled>, std::type_identity<Camera>, std::type_identity<Light>,
    std::type_identity<MeshRenderer>, std::type_identity<SpriteRenderer>,
    std::type_identity<SpriteMask>, std::type_identity<PlanarLight>,
    std::type_identity<PlanarShadowCaster>, std::type_identity<PlanarLightSettings>,
    std::type_identity<Decal>, std::type_identity<ReflectionProbe>,
    std::type_identity<LocalFogVolume>, std::type_identity<AudioSource>,
    std::type_identity<AudioListener>, std::type_identity<AudioReverbZone>,
    std::type_identity<RigidBody>, std::type_identity<Collider>,
    std::type_identity<MeshCollisionSettings>, std::type_identity<CompoundCollider>,
    std::type_identity<CharacterController>, std::type_identity<Script>,
    std::type_identity<NavAgent>, std::type_identity<NavMeshVolume>,
    std::type_identity<BehaviorTreeAgent>, std::type_identity<AnimationPlayer>,
    std::type_identity<AnimationBlendTree>, std::type_identity<AnimationGraph>,
    std::type_identity<AnimatorController>, std::type_identity<AnimationLOD>,
    std::type_identity<AnimationRig>, std::type_identity<MorphWeights>,
#if defined(HBN_HAS_HBG)
    std::type_identity<hbn::components::BlendShapeWeights>,
#endif
    std::type_identity<SkinBinding>, std::type_identity<SoftBody>, std::type_identity<Joint>,
    std::type_identity<RigidBody2D>, std::type_identity<Collider2D>, std::type_identity<Joint2D>,
    std::type_identity<WheeledVehicle>, std::type_identity<WheeledVehicle2D>,
    std::type_identity<Ragdoll>, std::type_identity<PrefabSource>, std::type_identity<VideoPlayer>,
    std::type_identity<TimelinePlayerConfig>, std::type_identity<vfx::VfxEmitter>,
    std::type_identity<MaterialPropertyBlock>, std::type_identity<Destructible>>;

static_assert(std::tuple_size_v<TransferTypes> <= 64);

template <typename T, typename Tuple> struct TupleIndex;

template <typename T, typename... Rest>
struct TupleIndex<T, std::tuple<std::type_identity<T>, Rest...>>
    : std::integral_constant<std::size_t, 0> {};

template <typename T, typename First, typename... Rest>
struct TupleIndex<T, std::tuple<First, Rest...>>
    : std::integral_constant<std::size_t, 1 + TupleIndex<T, std::tuple<Rest...>>::value> {};

template <typename T> constexpr std::uint64_t transferBit() {
    return std::uint64_t{1} << TupleIndex<T, TransferTypes>::value;
}

struct TransferInfo {
    std::uint64_t mask = 0;
    bool known = true;
};

TransferInfo transferInfoFor(parcel::scene::ComponentTypeId type) {
    switch (type) {
    case parcel::scene::kTransformComponentType:
        return {transferBit<LocalTransform>(), true};
    case parcel::scene::kCameraComponentType:
        return {transferBit<Camera>(), true};
    case parcel::scene::kLightComponentType:
        return {transferBit<Light>(), true};
    case parcel::scene::kMeshRendererComponentType:
        return {transferBit<MeshRenderer>(), true};
    case parcel::scene::kSpriteRendererComponentType:
        return {transferBit<SpriteRenderer>(), true};
    case parcel::scene::kSpriteMaskComponentType:
        return {transferBit<SpriteMask>(), true};
    case parcel::scene::kPlanarLightComponentType:
        return {transferBit<PlanarLight>(), true};
    case parcel::scene::kPlanarShadowCasterComponentType:
        return {transferBit<PlanarShadowCaster>(), true};
    case parcel::scene::kPlanarLightSettingsComponentType:
        return {transferBit<PlanarLightSettings>(), true};
    case parcel::scene::kDecalComponentType:
        return {transferBit<Decal>(), true};
    case parcel::scene::kReflectionProbeComponentType:
        return {transferBit<ReflectionProbe>(), true};
    case parcel::scene::kLocalFogVolumeComponentType:
        return {transferBit<LocalFogVolume>(), true};
    case parcel::scene::kAudioSourceComponentType:
        return {transferBit<AudioSource>(), true};
    case parcel::scene::kAudioSourceMixComponentType:
        return {0, true};
    case parcel::scene::kAudioReverbZoneComponentType:
        return {transferBit<AudioReverbZone>(), true};
    case parcel::scene::kAudioListenerComponentType:
        return {transferBit<AudioListener>(), true};
    case parcel::scene::kRigidBodyComponentType:
        return {transferBit<RigidBody>(), true};
    case parcel::scene::kColliderComponentType:
        return {transferBit<Collider>(), true};
    case parcel::scene::kMeshCollisionSettingsComponentType:
        return {transferBit<MeshCollisionSettings>(), true};
    case parcel::scene::kCompoundColliderComponentType:
        return {transferBit<CompoundCollider>(), true};
    case parcel::scene::kCharacterControllerComponentType:
        return {transferBit<CharacterController>(), true};
    case parcel::scene::kJointComponentType:
        return {transferBit<Joint>(), true};
    case parcel::scene::kRigidBody2DComponentType:
        return {transferBit<RigidBody2D>(), true};
    case parcel::scene::kCollider2DComponentType:
        return {transferBit<Collider2D>(), true};
    case parcel::scene::kJoint2DComponentType:
        return {transferBit<Joint2D>(), true};
    case parcel::scene::kWheeledVehicleComponentType:
        return {transferBit<WheeledVehicle>(), true};
    case parcel::scene::kWheeledVehicle2DComponentType:
        return {transferBit<WheeledVehicle2D>(), true};
    case parcel::scene::kRagdollComponentType:
        return {transferBit<Ragdoll>(), true};
    case parcel::scene::kScriptComponentType:
        return {transferBit<Script>(), true};
    case parcel::scene::kNavAgentComponentType:
        return {transferBit<NavAgent>(), true};
    case parcel::scene::kNavMeshVolumeComponentType:
        return {transferBit<NavMeshVolume>(), true};
    case parcel::scene::kBehaviorTreeComponentType:
        return {transferBit<BehaviorTreeAgent>(), true};
    case parcel::scene::kAnimationPlayerComponentType:
        return {transferBit<AnimationPlayer>(), true};
    case parcel::scene::kSkinComponentType:
        return {transferBit<SkinBinding>(), true};
    case parcel::scene::kMorphComponentType:
#if defined(HBN_HAS_HBG)
        return {transferBit<MorphWeights>() | transferBit<hbn::components::BlendShapeWeights>(),
                true};
#else
        return {transferBit<MorphWeights>(), true};
#endif
    default:
        return {0, false};
    }
}

template <typename... Tags, std::size_t... Indices>
void transferMaskedImpl(World& target, World& staging, entt::entity targetEntity,
                        entt::entity sourceEntity, std::uint64_t mask, std::tuple<Tags...>,
                        std::index_sequence<Indices...>) {
    ((mask & (std::uint64_t{1} << Indices)
          ? takeStagedComponent<typename Tags::type>(target, staging, targetEntity, sourceEntity)
          : void()),
     ...);
}

template <typename... Tags>
void transferMasked(World& target, World& staging, entt::entity targetEntity,
                    entt::entity sourceEntity, std::uint64_t mask, std::tuple<Tags...> tags) {
    transferMaskedImpl(target, staging, targetEntity, sourceEntity, mask, tags,
                       std::index_sequence_for<Tags...>{});
}

template <typename... Tags>
void transferAll(World& target, World& staging, entt::entity targetEntity,
                 entt::entity sourceEntity, std::tuple<Tags...>) {
    (takeStagedComponent<typename Tags::type>(target, staging, targetEntity, sourceEntity), ...);
}

std::string componentError(parcel::scene::ComponentTypeId type, const parcel::core::Error& error) {
    return "component " + std::to_string(type) + " decode failed: " + error.ToString();
}

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

Vec2 toEngine(const parcel::Vec2& value) { return Vec2{value.x, value.y}; }
Vec3 toEngine(const parcel::Vec3& value) { return Vec3{value.x, value.y, value.z}; }
Vec4 toEngine(const parcel::Vec4& value) { return Vec4{value.x, value.y, value.z, value.w}; }
Quat toEngine(const parcel::Quat& value) { return Quat{value.x, value.y, value.z, value.w}; }

Mat4 toEngine(const parcel::Mat4& value) {
    Mat4 result{};
    for (std::size_t index = 0; index < result.values.size(); ++index) {
        result.values[index] = value.m[index];
    }
    return result;
}

asset::AssetGuid toEngine(const parcel::core::AssetGuid& value) {
    asset::AssetGuid result;
    std::copy(value.bytes.begin(), value.bytes.end(), result.bytes.begin());
    return result;
}

CameraProjection toEngine(parcel::scene::CameraComponent::Projection value) {
    return value == parcel::scene::CameraComponent::Projection::Orthographic
               ? CameraProjection::Orthographic
               : CameraProjection::Perspective;
}

LightType toEngine(parcel::scene::LightType value) {
    switch (value) {
    case parcel::scene::LightType::Directional:
        return LightType::Directional;
    case parcel::scene::LightType::Point:
        return LightType::Point;
    case parcel::scene::LightType::Spot:
        return LightType::Spot;
    case parcel::scene::LightType::Area:
        return LightType::Area;
    }
    return LightType::Point;
}

LightCookieMode toEngine(parcel::scene::LightCookieMode value) {
    switch (value) {
    case parcel::scene::LightCookieMode::None:
        return LightCookieMode::None;
    case parcel::scene::LightCookieMode::Clamp:
        return LightCookieMode::Clamp;
    case parcel::scene::LightCookieMode::Repeat:
        return LightCookieMode::Repeat;
    }
    return LightCookieMode::None;
}

LightCookieType toEngine(parcel::scene::LightCookieType value) {
    switch (value) {
    case parcel::scene::LightCookieType::None:
        return LightCookieType::None;
    case parcel::scene::LightCookieType::Spot2D:
        return LightCookieType::Spot2D;
    case parcel::scene::LightCookieType::PointOctahedral:
        return LightCookieType::PointOctahedral;
    }
    return LightCookieType::None;
}

LightAreaShape toEngine(parcel::scene::LightAreaShape value) {
    switch (value) {
    case parcel::scene::LightAreaShape::Rectangle:
        return LightAreaShape::Rectangle;
    case parcel::scene::LightAreaShape::Tube:
        return LightAreaShape::Tube;
    case parcel::scene::LightAreaShape::Disc:
        return LightAreaShape::Disc;
    }
    return LightAreaShape::Rectangle;
}

ShadowUpdateMode toEngine(parcel::scene::ShadowUpdateMode value) {
    switch (value) {
    case parcel::scene::ShadowUpdateMode::EveryFrame:
        return ShadowUpdateMode::EveryFrame;
    case parcel::scene::ShadowUpdateMode::OnEnable:
        return ShadowUpdateMode::OnEnable;
    case parcel::scene::ShadowUpdateMode::OnDemand:
        return ShadowUpdateMode::OnDemand;
    }
    return ShadowUpdateMode::EveryFrame;
}

LocalFogShape toEngine(parcel::scene::LocalFogShape value) {
    return value == parcel::scene::LocalFogShape::Sphere ? LocalFogShape::Sphere
                                                         : LocalFogShape::Box;
}

LocalFogFalloff toEngine(parcel::scene::LocalFogFalloff value) {
    return value == parcel::scene::LocalFogFalloff::Exponential ? LocalFogFalloff::Exponential
                                                                : LocalFogFalloff::Linear;
}

LocalFogMaskPlane toEngine(parcel::scene::LocalFogMaskPlane value) {
    switch (value) {
    case parcel::scene::LocalFogMaskPlane::XY:
        return LocalFogMaskPlane::XY;
    case parcel::scene::LocalFogMaskPlane::XZ:
        return LocalFogMaskPlane::XZ;
    case parcel::scene::LocalFogMaskPlane::YZ:
        return LocalFogMaskPlane::YZ;
    }
    return LocalFogMaskPlane::XZ;
}

AudioRolloffMode toEngine(parcel::scene::AudioRolloffMode value) {
    return value == parcel::scene::AudioRolloffMode::Linear ? AudioRolloffMode::Linear
                                                            : AudioRolloffMode::Logarithmic;
}

AudioBus toEngine(parcel::scene::AudioBus value) {
    switch (value) {
    case parcel::scene::AudioBus::Master:
        return AudioBus::Master;
    case parcel::scene::AudioBus::Music:
        return AudioBus::Music;
    case parcel::scene::AudioBus::Sfx:
        return AudioBus::Sfx;
    case parcel::scene::AudioBus::Voice:
        return AudioBus::Voice;
    }
    return AudioBus::Sfx;
}

AudioReverbPreset toEngine(parcel::scene::AudioReverbPreset value) {
    switch (value) {
    case parcel::scene::AudioReverbPreset::Off:
        return AudioReverbPreset::Off;
    case parcel::scene::AudioReverbPreset::Generic:
        return AudioReverbPreset::Generic;
    case parcel::scene::AudioReverbPreset::Room:
        return AudioReverbPreset::Room;
    case parcel::scene::AudioReverbPreset::Hall:
        return AudioReverbPreset::Hall;
    case parcel::scene::AudioReverbPreset::Cave:
        return AudioReverbPreset::Cave;
    case parcel::scene::AudioReverbPreset::Outdoor:
        return AudioReverbPreset::Outdoor;
    }
    return AudioReverbPreset::Generic;
}

MotionType toEngine(parcel::scene::MotionType value) {
    switch (value) {
    case parcel::scene::MotionType::Static:
        return MotionType::Static;
    case parcel::scene::MotionType::Kinematic:
        return MotionType::Kinematic;
    case parcel::scene::MotionType::Dynamic:
        return MotionType::Dynamic;
    }
    return MotionType::Dynamic;
}

RigidBodyInterpolation toEngine(parcel::scene::RigidBodyInterpolation value) {
    switch (value) {
    case parcel::scene::RigidBodyInterpolation::None:
        return RigidBodyInterpolation::None;
    case parcel::scene::RigidBodyInterpolation::Interpolate:
        return RigidBodyInterpolation::Interpolate;
    case parcel::scene::RigidBodyInterpolation::Extrapolate:
        return RigidBodyInterpolation::Extrapolate;
    }
    return RigidBodyInterpolation::None;
}

ColliderShape toEngine(parcel::scene::ColliderShape value) {
    switch (value) {
    case parcel::scene::ColliderShape::Box:
        return ColliderShape::Box;
    case parcel::scene::ColliderShape::Sphere:
        return ColliderShape::Sphere;
    case parcel::scene::ColliderShape::Capsule:
        return ColliderShape::Capsule;
    case parcel::scene::ColliderShape::Mesh:
        return ColliderShape::Mesh;
    case parcel::scene::ColliderShape::ConvexHull:
        return ColliderShape::ConvexHull;
    }
    return ColliderShape::Box;
}

Collider2DShape toEngine(parcel::scene::Collider2DShape value) {
    switch (value) {
    case parcel::scene::Collider2DShape::Box:
        return Collider2DShape::Box;
    case parcel::scene::Collider2DShape::Circle:
        return Collider2DShape::Circle;
    case parcel::scene::Collider2DShape::Capsule:
        return Collider2DShape::Capsule;
    case parcel::scene::Collider2DShape::Polygon:
        return Collider2DShape::Polygon;
    case parcel::scene::Collider2DShape::Edge:
        return Collider2DShape::Edge;
    case parcel::scene::Collider2DShape::Sprite:
        return Collider2DShape::Sprite;
    }
    return Collider2DShape::Box;
}

Joint2DKind toEngine(parcel::scene::Joint2DKind value) {
    switch (value) {
    case parcel::scene::Joint2DKind::Distance:
        return Joint2DKind::Distance;
    case parcel::scene::Joint2DKind::Revolute:
        return Joint2DKind::Revolute;
    case parcel::scene::Joint2DKind::Prismatic:
        return Joint2DKind::Prismatic;
    case parcel::scene::Joint2DKind::Weld:
        return Joint2DKind::Weld;
    case parcel::scene::Joint2DKind::Wheel:
        return Joint2DKind::Wheel;
    }
    return Joint2DKind::Distance;
}

CompoundPartShape toEngine(parcel::scene::CompoundPartShape value) {
    switch (value) {
    case parcel::scene::CompoundPartShape::Box:
        return CompoundPartShape::Box;
    case parcel::scene::CompoundPartShape::Sphere:
        return CompoundPartShape::Sphere;
    case parcel::scene::CompoundPartShape::Capsule:
        return CompoundPartShape::Capsule;
    case parcel::scene::CompoundPartShape::ConvexHull:
        return CompoundPartShape::ConvexHull;
    }
    return CompoundPartShape::Box;
}

ScriptLanguage toEngine(parcel::scene::ScriptLanguage value) {
    switch (value) {
    case parcel::scene::ScriptLanguage::CSharp:
        return ScriptLanguage::CSharp;
    case parcel::scene::ScriptLanguage::Lua:
        return ScriptLanguage::Lua;
    case parcel::scene::ScriptLanguage::Native:
        return ScriptLanguage::Native;
    }
    return ScriptLanguage::CSharp;
}

ScriptPropertyType toEngine(parcel::scene::PropertyType value) {
    switch (value) {
    case parcel::scene::PropertyType::Bool:
        return ScriptPropertyType::Bool;
    case parcel::scene::PropertyType::Int:
        return ScriptPropertyType::Int;
    case parcel::scene::PropertyType::Float:
        return ScriptPropertyType::Float;
    case parcel::scene::PropertyType::String:
        return ScriptPropertyType::String;
    case parcel::scene::PropertyType::Vec2:
        return ScriptPropertyType::Vec2;
    case parcel::scene::PropertyType::Vec3:
        return ScriptPropertyType::Vec3;
    case parcel::scene::PropertyType::Vec4:
        return ScriptPropertyType::Vec4;
    case parcel::scene::PropertyType::Guid:
        return ScriptPropertyType::Guid;
    }
    return ScriptPropertyType::Bool;
}

Camera makeCamera(const parcel::scene::CameraComponent& source) {
    Camera result;
    result.projection = toEngine(source.projection);
    result.yfov = source.yfov;
    result.aspect = source.aspect;
    result.nearClip = source.near_clip;
    result.farClip = source.far_clip;
    result.xmag = source.xmag;
    result.ymag = source.ymag;
    result.clearColor = toEngine(source.clear_color);
    result.cullingMask = source.culling_mask;
    result.priority = source.priority;
    return result;
}

Light makeLight(const parcel::scene::LightComponent& source) {
    Light result;
    result.type = toEngine(source.type);
    result.color = toEngine(source.color);
    result.intensity = source.intensity;
    result.range = source.range;
    result.innerConeAngle = source.inner_cone_angle;
    result.outerConeAngle = source.outer_cone_angle;
    result.areaShape = toEngine(source.area_shape);
    result.areaWidth = source.area_width;
    result.areaHeight = source.area_height;
    result.areaShadowCone = source.area_shadow_cone;
    result.castShadows = source.cast_shadows;
    result.shadowConfigured = source.shadow_configured;
    result.lightLayerMask = source.light_layer_mask;
    result.cookieMode = toEngine(source.cookie_mode);
    result.cookieType = toEngine(source.cookie_type);
    result.cookieScale = toEngine(source.cookie_scale);
    result.cookieOffset = toEngine(source.cookie_offset);
    result.cookie = toEngine(source.cookie);
    result.ies = toEngine(source.ies);
    result.hasIes = source.has_ies;
    result.iesCut = source.ies_cut;
    result.shadow.dimmer = source.shadow.dimmer;
    result.shadow.fadeDistance = source.shadow.fade_distance;
    result.shadow.nearPlane = source.shadow.near_plane;
    result.shadow.resolution = source.shadow.resolution;
    result.shadow.tint = toEngine(source.shadow.tint);
    result.shadow.penumbraTint = source.shadow.penumbra_tint;
    result.shadow.updateMode = toEngine(source.shadow.update_mode);
    result.shadow.contactShadows = source.shadow.contact_shadows;
    result.shadow.softness = source.shadow.softness;
    result.shadow.blockerSamples = source.shadow.blocker_samples;
    result.shadow.filterSamples = source.shadow.filter_samples;
    return result;
}

MeshRenderer makeMeshRenderer(const parcel::scene::MeshRendererComponent& source) {
    MeshRenderer result;
    result.mesh = toEngine(source.mesh);
    result.materials.reserve(source.materials.size());
    for (const parcel::core::AssetGuid& guid : source.materials) {
        result.materials.push_back(toEngine(guid));
    }
    result.submeshMaterials = source.submesh_materials;
    result.castShadows = source.cast_shadows;
    result.receiveShadows = source.receive_shadows;
    result.sortingLayer = source.sorting_layer;
    result.sortingOrder = source.sorting_order;
    result.rendererPriority = source.renderer_priority;
    result.lightLayerMask = source.light_layer_mask;
    result.decalLayerMask = source.decal_layer_mask;
    result.lightmapAtlas = toEngine(source.lightmap_atlas);
    result.lightmapSt = toEngine(source.lightmap_st);
    result.lightmapSize = toEngine(source.lightmap_size);
    return result;
}

SpriteRenderer makeSpriteRenderer(const parcel::scene::SpriteRendererComponent& source) {
    SpriteRenderer result;
    result.sprite = toEngine(source.sprite);
    result.color = toEngine(source.color);
    result.flipX = source.flip_x;
    result.flipY = source.flip_y;
    result.alphaClip = source.alpha_clip;
    result.alphaCutoff = source.alpha_cutoff;
    result.sortingLayer = source.sorting_layer;
    result.sortingOrder = source.sorting_order;
    result.rendererPriority = source.renderer_priority;
    result.lightLayerMask = source.light_layer_mask;
    result.castShadows = source.cast_shadows;
    result.receiveShadows = source.receive_shadows;
    result.size = toEngine(source.size);
    result.drawMode = static_cast<SpriteDrawMode>(source.draw_mode);
    result.tileMode = static_cast<SpriteTileMode>(source.tile_mode);
    result.sortPoint = static_cast<SpriteSortPoint>(source.sort_point);
    result.maskInteraction = static_cast<SpriteMaskInteraction>(source.mask_interaction);
    return result;
}

SpriteMask makeSpriteMask(const parcel::scene::SpriteMaskComponent& source) {
    SpriteMask result;
    result.sprite = toEngine(source.sprite);
    result.alphaCutoff = source.alpha_cutoff;
    result.frontRange = source.front_range;
    result.backRange = source.back_range;
    result.enabled = source.enabled;
    return result;
}

PlanarLightStyle makePlanarLightStyle(const parcel::scene::PlanarLightStyle& source) {
    PlanarLightStyle result;
    result.enabled = source.enabled;
    result.blendMode = static_cast<PlanarLightBlendMode>(source.blend_mode);
    result.maskChannel = static_cast<PlanarLightMaskChannel>(source.mask_channel);
    return result;
}

PlanarLight makePlanarLight(const parcel::scene::PlanarLightComponent& source) {
    PlanarLight result;
    result.shape = static_cast<PlanarLightShape>(source.shape);
    result.color = toEngine(source.color);
    result.intensity = source.intensity;
    result.falloffIntensity = source.falloff_intensity;
    result.falloffDistance = source.falloff_distance;
    result.pointInnerRadius = source.point_inner_radius;
    result.pointOuterRadius = source.point_outer_radius;
    result.pointInnerAngle = source.point_inner_angle;
    result.pointOuterAngle = source.point_outer_angle;
    result.shapePath.reserve(source.shape_path.size());
    for (const parcel::Vec2& point : source.shape_path) {
        result.shapePath.push_back(toEngine(point));
    }
    result.cookie = toEngine(source.cookie);
    result.blendStyle = source.blend_style;
    result.lightOrder = source.light_order;
    result.overlapOperation = static_cast<PlanarLightOverlapOperation>(source.overlap_operation);
    result.useNormalMap = source.use_normal_map;
    result.normalMapDistance = source.normal_map_distance;
    result.shadowsEnabled = source.shadows_enabled;
    result.shadowIntensity = source.shadow_intensity;
    result.shadowSoftness = source.shadow_softness;
    result.shadowSoftnessFalloff = source.shadow_softness_falloff;
    result.volumetricEnabled = source.volumetric_enabled;
    result.volumeIntensity = source.volume_intensity;
    result.volumetricShadows = source.volumetric_shadows;
    result.shadowVolumeIntensity = source.shadow_volume_intensity;
    const std::size_t targetCount =
        std::min(source.target_sorting_layers.size(), kMaxPlanarTargetSortingLayers);
    result.targetSortingLayerCount = static_cast<std::uint8_t>(targetCount);
    std::copy_n(source.target_sorting_layers.begin(), targetCount,
                result.targetSortingLayers.begin());
    result.lightLayerMask = source.light_layer_mask;
    result.enabled = source.enabled;
    return result;
}

PlanarShadowCaster
makePlanarShadowCaster(const parcel::scene::PlanarShadowCasterComponent& source) {
    PlanarShadowCaster result;
    result.sprite = toEngine(source.sprite);
    result.shapePath.reserve(source.shape_path.size());
    for (const parcel::Vec2& point : source.shape_path) {
        result.shapePath.push_back(toEngine(point));
    }
    result.alphaCutoff = source.alpha_cutoff;
    result.castsShadows = source.casts_shadows;
    result.selfShadows = source.self_shadows;
    const std::size_t targetCount =
        std::min(source.target_sorting_layers.size(), kMaxPlanarTargetSortingLayers);
    result.targetSortingLayerCount = static_cast<std::uint8_t>(targetCount);
    std::copy_n(source.target_sorting_layers.begin(), targetCount,
                result.targetSortingLayers.begin());
    result.lightLayerMask = source.light_layer_mask;
    result.enabled = source.enabled;
    return result;
}

PlanarLightSettings
makePlanarLightSettings(const parcel::scene::PlanarLightSettingsComponent& source) {
    PlanarLightSettings result;
    for (std::size_t index = 0; index < result.styles.size(); ++index) {
        result.styles[index] = makePlanarLightStyle(source.styles[index]);
    }
    return result;
}

Decal makeDecal(const parcel::scene::DecalComponent& source) {
    Decal result;
    result.albedo = toEngine(source.albedo);
    result.normal = toEngine(source.normal);
    result.mask = toEngine(source.mask);
    result.position = toEngine(source.position);
    result.rotation = toEngine(source.rotation);
    result.size = toEngine(source.size);
    result.baseColor = toEngine(source.base_color);
    result.opacity = source.opacity;
    result.angleFade = source.angle_fade;
    result.normalBlend = source.normal_blend;
    result.metallic = source.metallic;
    result.ambientOcclusion = source.ambient_occlusion;
    result.roughness = source.roughness;
    result.layerMask = source.layer_mask;
    result.channelMask = source.channel_mask;
    result.enabled = source.enabled;
    return result;
}

ReflectionProbe makeReflectionProbe(const parcel::scene::ReflectionProbeComponent& source) {
    ReflectionProbe result;
    result.image = toEngine(source.image);
    result.position = toEngine(source.position);
    result.rotation = toEngine(source.rotation);
    result.boxExtents = toEngine(source.box_extents);
    result.blendDistance = source.blend_distance;
    result.intensity = source.intensity;
    result.enabled = source.enabled;
    return result;
}

LocalFogVolume makeLocalFogVolume(const parcel::scene::LocalFogVolumeComponent& source) {
    LocalFogVolume result;
    result.enabled = source.enabled;
    result.shape = toEngine(source.shape);
    result.center = toEngine(source.center);
    result.rotation = toEngine(source.rotation);
    result.size = toEngine(source.size);
    result.albedo = toEngine(source.albedo);
    result.meanFreePath = source.mean_free_path;
    result.anisotropy = source.anisotropy;
    result.positiveFade = toEngine(source.positive_fade);
    result.negativeFade = toEngine(source.negative_fade);
    result.invertFade = source.invert_fade;
    result.falloff = toEngine(source.falloff);
    result.distanceFadeStart = source.distance_fade_start;
    result.distanceFadeEnd = source.distance_fade_end;
    result.mask = toEngine(source.mask);
    result.maskTiling = toEngine(source.mask_tiling);
    result.maskScroll = toEngine(source.mask_scroll);
    result.maskPlane = toEngine(source.mask_plane);
    result.maskIntensity = source.mask_intensity;
    result.maskInvert = source.mask_invert;
    return result;
}

AudioSource makeAudioSource(const parcel::scene::AudioSourceComponent& source) {
    AudioSource result;
    result.clip = toEngine(source.clip);
    result.volume = source.volume;
    result.pitch = source.pitch;
    result.loop = source.loop;
    result.playOnAwake = source.play_on_awake;
    result.spatial = source.spatial;
    result.minDistance = source.min_distance;
    result.maxDistance = source.max_distance;
    result.rolloff = toEngine(source.rolloff);
    return result;
}

void applyAudioSourceMix(AudioSource& source, const parcel::scene::AudioSourceMixComponent& mix) {
    source.bus = toEngine(mix.bus);
    source.priority = mix.priority;
    source.occlusionEnabled = mix.occlusion_enabled;
    source.occlusionGain = std::clamp(mix.occlusion_gain, 0.0f, 1.0f);
    source.occlusionLowPassGain = std::clamp(mix.occlusion_low_pass_gain, 0.0f, 1.0f);
    source.occlusionLowPassGainHighFrequency =
        std::clamp(mix.occlusion_low_pass_gain_high_frequency, 0.0f, 1.0f);
}

AudioReverbZone makeAudioReverbZone(const parcel::scene::AudioReverbZoneComponent& zone) {
    AudioReverbZone result;
    result.halfExtents = toEngine(zone.half_extents);
    result.preset = toEngine(zone.preset);
    result.priority = zone.priority;
    result.transitionSeconds = zone.transition_seconds;
    result.enabled = zone.enabled;
    return result;
}

RigidBody makeRigidBody(const parcel::scene::RigidBodyComponent& source) {
    RigidBody result;
    result.motionType = toEngine(source.motion_type);
    result.mass = source.mass;
    result.drag = source.drag;
    result.angularDrag = source.angular_drag;
    result.useGravity = source.use_gravity;
    result.constraints = source.constraints;
    result.interpolation = toEngine(source.interpolation);
    return result;
}

Collider makeCollider(const parcel::scene::ColliderComponent& source) {
    Collider result;
    result.shape = toEngine(source.shape);
    result.size = toEngine(source.size);
    result.center = toEngine(source.center);
    result.trigger = source.trigger;
    result.friction = source.friction;
    result.restitution = source.restitution;
    result.layer = source.layer;
    result.mask = source.mask;
    return result;
}

MeshCollisionSettings
makeMeshCollisionSettings(const parcel::scene::MeshCollisionSettingsComponent& source) {
    MeshCollisionSettings result;
    result.doubleSided = source.double_sided;
    result.convex = source.convex;
    result.walkable = source.walkable;
    return result;
}

CompoundCollider makeCompoundCollider(const parcel::scene::CompoundColliderComponent& source) {
    CompoundCollider result;
    result.parts.reserve(source.parts.size());
    for (const parcel::scene::CompoundColliderPart& part : source.parts) {
        CompoundPart target;
        target.shape = toEngine(part.shape);
        target.center = toEngine(part.center);
        target.rotation = toEngine(part.rotation);
        target.size = toEngine(part.size);
        target.vertices.reserve(part.vertices.size());
        for (const parcel::Vec3 vertex : part.vertices) {
            target.vertices.push_back(toEngine(vertex));
        }
        result.parts.push_back(target);
    }
    result.revision = source.revision;
    result.trigger = source.trigger;
    result.friction = source.friction;
    result.restitution = source.restitution;
    result.layer = source.layer;
    result.mask = source.mask;
    return result;
}

CharacterController
makeCharacterController(const parcel::scene::CharacterControllerComponent& source) {
    CharacterController result;
    result.radius = source.radius;
    result.height = source.height;
    result.mass = source.mass;
    result.maxStrength = source.max_strength;
    result.maxSlopeAngle = source.max_slope_angle;
    result.mask = source.mask;
    result.useGravity = source.use_gravity;
    return result;
}

Joint makeJoint(const parcel::scene::JointComponent& source) {
    Joint result;
    result.connected = PersistentId(source.connected.value);
    switch (source.kind) {
    case parcel::scene::JointKind::Fixed:
        result.kind = hbn::JointKind::Fixed;
        break;
    case parcel::scene::JointKind::Hinge:
        result.kind = hbn::JointKind::Hinge;
        break;
    case parcel::scene::JointKind::Distance:
        result.kind = hbn::JointKind::Distance;
        break;
    }
    result.anchorA = toEngine(source.anchor_a);
    result.anchorB = toEngine(source.anchor_b);
    result.axis = toEngine(source.axis);
    result.minDistance = source.min_distance;
    result.maxDistance = source.max_distance;
    result.minAngle = source.min_angle;
    result.maxAngle = source.max_angle;
    return result;
}

RigidBody2D makeRigidBody2D(const parcel::scene::RigidBody2DComponent& source) {
    RigidBody2D result;
    result.motionType = toEngine(source.motion_type);
    result.mass = source.mass;
    result.gravityScale = source.gravity_scale;
    result.linearDamping = source.linear_damping;
    result.angularDamping = source.angular_damping;
    result.fixedRotation = source.fixed_rotation;
    result.enabled = source.enabled;
    result.continuous = source.continuous;
    return result;
}

Collider2D makeCollider2D(const parcel::scene::Collider2DComponent& source) {
    Collider2D result;
    result.shape = toEngine(source.shape);
    result.size = toEngine(source.size);
    result.radius = source.radius;
    result.offset = toEngine(source.offset);
    result.points.reserve(source.points.size());
    for (const parcel::Vec2 point : source.points) {
        result.points.push_back(toEngine(point));
    }
    result.trigger = source.trigger;
    result.enabled = source.enabled;
    result.friction = source.friction;
    result.restitution = source.restitution;
    result.layer = source.layer;
    result.mask = source.mask;
    result.oneWay = source.one_way;
    return result;
}

Joint2D makeJoint2D(const parcel::scene::Joint2DComponent& source) {
    Joint2D result;
    result.connected = PersistentId(source.connected.value);
    result.kind = toEngine(source.kind);
    result.anchorA = toEngine(source.anchor_a);
    result.anchorB = toEngine(source.anchor_b);
    result.axis = toEngine(source.axis);
    result.length = source.length;
    result.enableLimit = source.enable_limit;
    result.minLimit = source.min_limit;
    result.maxLimit = source.max_limit;
    result.enableMotor = source.enable_motor;
    result.motorSpeed = source.motor_speed;
    result.maxMotorForce = source.max_motor_force;
    result.frequency = source.frequency;
    result.damping = source.damping;
    result.collideConnected = source.collide_connected;
    result.enabled = source.enabled;
    return result;
}

WheeledVehicle2D makeWheeledVehicle2D(const parcel::scene::WheeledVehicle2DComponent& source) {
    WheeledVehicle2D result;
    result.motorSpeed = source.motor_speed;
    result.enabled = source.enabled;
    result.wheels.reserve(source.wheels.size());
    for (const parcel::scene::WheeledVehicle2DWheelComponent& sourceWheel : source.wheels) {
        WheeledVehicle2DWheel wheel;
        wheel.wheel = PersistentId(sourceWheel.wheel.value);
        wheel.anchorA = toEngine(sourceWheel.anchor_a);
        wheel.anchorB = toEngine(sourceWheel.anchor_b);
        wheel.axis = toEngine(sourceWheel.axis);
        wheel.frequency = sourceWheel.frequency;
        wheel.damping = sourceWheel.damping;
        wheel.enableLimit = sourceWheel.enable_limit;
        wheel.minLimit = sourceWheel.min_limit;
        wheel.maxLimit = sourceWheel.max_limit;
        wheel.enableMotor = sourceWheel.enable_motor;
        wheel.maxMotorTorque = sourceWheel.max_motor_torque;
        wheel.drive = sourceWheel.drive;
        result.wheels.push_back(wheel);
    }
    return result;
}

WheeledVehicle makeWheeledVehicle(const parcel::scene::WheeledVehicleComponent& source) {
    WheeledVehicle result;
    result.chassis = PersistentId(source.chassis.value);
    result.wheels.reserve(source.wheels.size());
    for (const parcel::scene::WheeledVehicleWheelComponent& sourceWheel : source.wheels) {
        WheeledVehicleWheel wheel;
        wheel.position = toEngine(sourceWheel.position);
        wheel.radius = sourceWheel.radius;
        wheel.width = sourceWheel.width;
        wheel.suspensionMinLength = sourceWheel.suspension_min_length;
        wheel.suspensionMaxLength = sourceWheel.suspension_max_length;
        wheel.steerable = sourceWheel.steerable;
        wheel.maxSteerAngle = sourceWheel.max_steer_angle;
        wheel.brakeTorque = sourceWheel.brake_torque;
        wheel.handbrakeTorque = sourceWheel.handbrake_torque;
        wheel.suspensionFrequency = sourceWheel.suspension_frequency;
        wheel.suspensionDamping = sourceWheel.suspension_damping;
        wheel.tireFriction = sourceWheel.tire_friction;
        result.wheels.push_back(wheel);
    }
    result.up = toEngine(source.up);
    result.forward = toEngine(source.forward);
    result.maxPitchRollAngle = source.max_pitch_roll_angle;
    result.maxEngineTorque = source.max_engine_torque;
    result.engineIdleRPM = source.engine_idle_rpm;
    result.engineMaxRPM = source.engine_max_rpm;
    result.engineTorqueCurve.reserve(source.engine_torque_curve.size());
    for (const parcel::scene::WheeledVehicleTorquePointComponent& sourcePoint :
         source.engine_torque_curve) {
        result.engineTorqueCurve.push_back({sourcePoint.rpm, sourcePoint.torque_ratio});
    }
    result.differentialTorqueSplit = source.differential_torque_split;
    result.antiRollBarStiffness = source.anti_roll_bar_stiffness;
    return result;
}

Ragdoll makeRagdoll(const parcel::scene::RagdollComponent& source) {
    Ragdoll result;
    result.layer = source.layer;
    result.mask = source.mask;
    result.useGravity = source.use_gravity;
    result.active = source.active;
    result.bones.reserve(source.bones.size());
    for (const parcel::scene::RagdollBoneComponent& sourceBone : source.bones) {
        RagdollBone bone;
        bone.entity = PersistentId(sourceBone.entity.value);
        bone.parent = PersistentId(sourceBone.parent.value);
        bone.anchor = toEngine(sourceBone.anchor);
        bone.radius = sourceBone.radius;
        bone.halfHeight = sourceBone.half_height;
        bone.mass = sourceBone.mass;
        result.bones.push_back(bone);
    }
    return result;
}

NavAgentAvoidance toEngine(const parcel::scene::NavAgentAvoidance value) {
    switch (value) {
    case parcel::scene::NavAgentAvoidance::None:
        return NavAgentAvoidance::None;
    case parcel::scene::NavAgentAvoidance::Crowd:
        return NavAgentAvoidance::Crowd;
    case parcel::scene::NavAgentAvoidance::Steering:
        return NavAgentAvoidance::Steering;
    }
    return NavAgentAvoidance::Steering;
}

NavMeshVolumeSource toEngine(const parcel::scene::NavMeshVolumeSource value) {
    switch (value) {
    case parcel::scene::NavMeshVolumeSource::Render:
        return NavMeshVolumeSource::Render;
    case parcel::scene::NavMeshVolumeSource::Collision:
        return NavMeshVolumeSource::Collision;
    case parcel::scene::NavMeshVolumeSource::Both:
        return NavMeshVolumeSource::Both;
    }
    return NavMeshVolumeSource::Both;
}

BlackboardValueType toEngine(const parcel::scene::BlackboardValueType value) {
    switch (value) {
    case parcel::scene::BlackboardValueType::Bool:
        return BlackboardValueType::Bool;
    case parcel::scene::BlackboardValueType::Int:
        return BlackboardValueType::Int;
    case parcel::scene::BlackboardValueType::Float:
        return BlackboardValueType::Float;
    case parcel::scene::BlackboardValueType::String:
        return BlackboardValueType::String;
    case parcel::scene::BlackboardValueType::Vec3:
        return BlackboardValueType::Vec3;
    }
    return BlackboardValueType::Bool;
}

NavAgent makeNavAgent(const parcel::scene::NavAgentComponent& source) {
    NavAgent result;
    result.agentType = source.agent_type;
    result.radius = source.radius;
    result.height = source.height;
    result.speed = source.speed;
    result.acceleration = source.acceleration;
    result.angularSpeed = source.angular_speed;
    result.stoppingDistance = source.stopping_distance;
    result.areaMask = source.area_mask;
    result.avoidance = toEngine(source.avoidance);
    result.enabled = source.enabled;
    return result;
}

NavMeshVolume makeNavMeshVolume(const parcel::scene::NavMeshVolumeComponent& source) {
    NavMeshVolume result;
    result.center = toEngine(source.center);
    result.extents = toEngine(source.extents);
    result.agentType = source.agent_type;
    result.area = source.area;
    result.includeLayers = source.include_layers;
    result.excludeLayers = source.exclude_layers;
    result.source = toEngine(source.source);
    result.enabled = source.enabled;
    return result;
}

BehaviorTreeAgent makeBehaviorTreeAgent(const parcel::scene::BehaviorTreeComponent& source) {
    BehaviorTreeAgent result;
    result.asset = toEngine(source.asset);
    result.tickInterval = source.tick_interval;
    result.enabled = source.enabled;
    result.blackboard.reserve(source.blackboard.size());
    for (const parcel::scene::BlackboardValue& sourceValue : source.blackboard) {
        BlackboardValue value;
        value.name = sourceValue.name;
        value.type = toEngine(sourceValue.type);
        value.boolValue = sourceValue.bool_value;
        value.intValue = sourceValue.int_value;
        value.floatValue = sourceValue.float_value;
        value.stringValue = sourceValue.string_value;
        value.vec3Value = toEngine(sourceValue.vec3_value);
        result.blackboard.push_back(std::move(value));
    }
    return result;
}

Script makeScript(const parcel::scene::ScriptComponent& source) {
    Script result;
    result.language = toEngine(source.language);
    result.script = toEngine(source.script);
    result.className = source.class_name;
    result.moduleName = source.module_name;
    result.enabled = source.enabled;
    result.properties.reserve(source.properties.properties.size());
    for (const parcel::scene::ScriptProperty& sourceProperty : source.properties.properties) {
        ScriptProperty property;
        property.name = sourceProperty.name;
        property.type = toEngine(sourceProperty.type);
        property.boolValue = sourceProperty.bool_value;
        property.intValue = sourceProperty.int_value;
        property.floatValue = sourceProperty.float_value;
        property.stringValue = sourceProperty.string_value;
        property.vec2Value = toEngine(sourceProperty.vec2_value);
        property.vec3Value = toEngine(sourceProperty.vec3_value);
        property.vec4Value = toEngine(sourceProperty.vec4_value);
        property.guidValue = toEngine(sourceProperty.guid_value);
        result.properties.push_back(std::move(property));
    }
    return result;
}

AnimationPlayer makeAnimationPlayer(const parcel::scene::AnimationPlayerComponent& source) {
    AnimationPlayer result;
    result.clips.reserve(source.clips.size());
    for (const parcel::core::AssetGuid& guid : source.clips) {
        result.clips.push_back(toEngine(guid));
    }
    return result;
}

SkinBinding makeSkinBinding(const parcel::scene::SkinComponent& source) {
    SkinBinding result;
    result.joints.reserve(source.joints.size());
    for (const parcel::scene::SceneEntityId& joint : source.joints) {
        result.joints.push_back(PersistentId(joint.value));
    }
    result.inverseBindMatrices.reserve(source.inverse_bind_matrices.size());
    for (const parcel::Mat4& matrix : source.inverse_bind_matrices) {
        result.inverseBindMatrices.push_back(toEngine(matrix));
    }
    return result;
}

struct ParentOverride {
    bool set = false;
    std::uint64_t value = 0;
};

using AudioSourceMixMap = std::unordered_map<entt::entity, parcel::scene::AudioSourceMixComponent>;

template <typename T>
bool decode(const parcel::scene::ComponentChunk& chunk, std::size_t index, entt::entity ownerEntity,
            entt::registry& registry, scene::SceneLoadStats& stats, std::string* error,
            ParentOverride* parentOverride = nullptr, AudioSourceMixMap* audioSourceMixes = nullptr,
            std::unordered_set<entt::entity>* nativeAudioSources = nullptr,
            std::unordered_set<entt::entity>* nativeAudioZones = nullptr) {
    auto decoded =
        parcel::scene::ComponentCodec<T>::Decode(std::span<const std::byte>(chunk.payloads[index]));
    if (!decoded) {
        return fail(error, componentError(chunk.type, decoded.GetError()));
    }

    const auto& value = decoded.Value();
    if constexpr (std::is_same_v<T, parcel::scene::TransformComponent>) {
        LocalTransform transform;
        transform.position = toEngine(value.position);
        transform.rotation = toEngine(value.rotation);
        transform.scale = toEngine(value.scale);
        registry.emplace_or_replace<LocalTransform>(ownerEntity, transform);
        if (parentOverride != nullptr) {
            parentOverride->set = true;
            parentOverride->value = value.parent.value;
        }
    } else if constexpr (std::is_same_v<T, parcel::scene::CameraComponent>) {
        registry.emplace_or_replace<Camera>(ownerEntity, makeCamera(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::LightComponent>) {
        registry.emplace_or_replace<Light>(ownerEntity, makeLight(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::MeshRendererComponent>) {
        registry.emplace_or_replace<MeshRenderer>(ownerEntity, makeMeshRenderer(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::SpriteRendererComponent>) {
        registry.emplace_or_replace<SpriteRenderer>(ownerEntity, makeSpriteRenderer(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::SpriteMaskComponent>) {
        registry.emplace_or_replace<SpriteMask>(ownerEntity, makeSpriteMask(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::PlanarLightComponent>) {
        registry.emplace_or_replace<PlanarLight>(ownerEntity, makePlanarLight(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::PlanarShadowCasterComponent>) {
        registry.emplace_or_replace<PlanarShadowCaster>(ownerEntity, makePlanarShadowCaster(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::PlanarLightSettingsComponent>) {
        registry.emplace_or_replace<PlanarLightSettings>(ownerEntity,
                                                         makePlanarLightSettings(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::DecalComponent>) {
        registry.emplace_or_replace<Decal>(ownerEntity, makeDecal(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::ReflectionProbeComponent>) {
        registry.emplace_or_replace<ReflectionProbe>(ownerEntity, makeReflectionProbe(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::LocalFogVolumeComponent>) {
        registry.emplace_or_replace<LocalFogVolume>(ownerEntity, makeLocalFogVolume(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::AudioSourceComponent>) {
        registry.emplace_or_replace<AudioSource>(ownerEntity, makeAudioSource(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::AudioSourceMixComponent>) {
        if (audioSourceMixes != nullptr) {
            (*audioSourceMixes)[ownerEntity] = value;
        }
        if (nativeAudioSources != nullptr) {
            nativeAudioSources->insert(ownerEntity);
        }
    } else if constexpr (std::is_same_v<T, parcel::scene::AudioReverbZoneComponent>) {
        registry.emplace_or_replace<AudioReverbZone>(ownerEntity, makeAudioReverbZone(value));
        if (nativeAudioZones != nullptr) {
            nativeAudioZones->insert(ownerEntity);
        }
    } else if constexpr (std::is_same_v<T, parcel::scene::AudioListenerComponent>) {
        registry.emplace_or_replace<AudioListener>(ownerEntity, AudioListener{value.enabled});
    } else if constexpr (std::is_same_v<T, parcel::scene::RigidBodyComponent>) {
        registry.emplace_or_replace<RigidBody>(ownerEntity, makeRigidBody(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::ColliderComponent>) {
        registry.emplace_or_replace<Collider>(ownerEntity, makeCollider(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::MeshCollisionSettingsComponent>) {
        registry.emplace_or_replace<MeshCollisionSettings>(ownerEntity,
                                                           makeMeshCollisionSettings(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::CompoundColliderComponent>) {
        registry.emplace_or_replace<CompoundCollider>(ownerEntity, makeCompoundCollider(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::CharacterControllerComponent>) {
        registry.emplace_or_replace<CharacterController>(ownerEntity,
                                                         makeCharacterController(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::JointComponent>) {
        registry.emplace_or_replace<Joint>(ownerEntity, makeJoint(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::RigidBody2DComponent>) {
        registry.emplace_or_replace<RigidBody2D>(ownerEntity, makeRigidBody2D(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::Collider2DComponent>) {
        registry.emplace_or_replace<Collider2D>(ownerEntity, makeCollider2D(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::Joint2DComponent>) {
        registry.emplace_or_replace<Joint2D>(ownerEntity, makeJoint2D(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::WheeledVehicleComponent>) {
        registry.emplace_or_replace<WheeledVehicle>(ownerEntity, makeWheeledVehicle(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::WheeledVehicle2DComponent>) {
        registry.emplace_or_replace<WheeledVehicle2D>(ownerEntity, makeWheeledVehicle2D(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::RagdollComponent>) {
        registry.emplace_or_replace<Ragdoll>(ownerEntity, makeRagdoll(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::ScriptComponent>) {
        registry.emplace_or_replace<Script>(ownerEntity, makeScript(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::NavAgentComponent>) {
        registry.emplace_or_replace<NavAgent>(ownerEntity, makeNavAgent(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::NavMeshVolumeComponent>) {
        registry.emplace_or_replace<NavMeshVolume>(ownerEntity, makeNavMeshVolume(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::BehaviorTreeComponent>) {
        registry.emplace_or_replace<BehaviorTreeAgent>(ownerEntity, makeBehaviorTreeAgent(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::AnimationPlayerComponent>) {
        registry.emplace_or_replace<AnimationPlayer>(ownerEntity, makeAnimationPlayer(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::SkinComponent>) {
        registry.emplace_or_replace<SkinBinding>(ownerEntity, makeSkinBinding(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::MorphComponent>) {
        registry.emplace_or_replace<MorphWeights>(ownerEntity, MorphWeights{value.weights});
#if defined(HBN_HAS_HBG)
        hbn::components::BlendShapeWeights blend;
        blend.count =
            static_cast<std::uint32_t>(std::min(value.weights.size(), blend.values.size()));
        std::copy_n(value.weights.begin(), blend.count, blend.values.begin());
        registry.emplace_or_replace<hbn::components::BlendShapeWeights>(ownerEntity, blend);
#endif
    }

    ++stats.components;
    return true;
}

bool applyComponent(const parcel::scene::ComponentChunk& chunk, std::size_t index,
                    const parcel::scene::SceneEntityRecord& owner, entt::entity ownerEntity,
                    entt::registry& registry, scene::SceneLoadStats& stats, std::string* error,
                    ParentOverride* parentOverride, AudioSourceMixMap* audioSourceMixes,
                    std::unordered_set<entt::entity>* nativeAudioSources,
                    std::unordered_set<entt::entity>* nativeAudioZones) {
    switch (chunk.type) {
    case parcel::scene::kTransformComponentType:
        return decode<parcel::scene::TransformComponent>(chunk, index, ownerEntity, registry, stats,
                                                         error, parentOverride);
    case parcel::scene::kCameraComponentType:
        return decode<parcel::scene::CameraComponent>(chunk, index, ownerEntity, registry, stats,
                                                      error);
    case parcel::scene::kLightComponentType:
        return decode<parcel::scene::LightComponent>(chunk, index, ownerEntity, registry, stats,
                                                     error);
    case parcel::scene::kMeshRendererComponentType:
        return decode<parcel::scene::MeshRendererComponent>(chunk, index, ownerEntity, registry,
                                                            stats, error);
    case parcel::scene::kSpriteRendererComponentType:
        return decode<parcel::scene::SpriteRendererComponent>(chunk, index, ownerEntity, registry,
                                                              stats, error);
    case parcel::scene::kSpriteMaskComponentType:
        return decode<parcel::scene::SpriteMaskComponent>(chunk, index, ownerEntity, registry,
                                                          stats, error);
    case parcel::scene::kPlanarLightComponentType:
        return decode<parcel::scene::PlanarLightComponent>(chunk, index, ownerEntity, registry,
                                                           stats, error);
    case parcel::scene::kPlanarShadowCasterComponentType:
        return decode<parcel::scene::PlanarShadowCasterComponent>(chunk, index, ownerEntity,
                                                                  registry, stats, error);
    case parcel::scene::kPlanarLightSettingsComponentType:
        return decode<parcel::scene::PlanarLightSettingsComponent>(chunk, index, ownerEntity,
                                                                   registry, stats, error);
    case parcel::scene::kDecalComponentType:
        return decode<parcel::scene::DecalComponent>(chunk, index, ownerEntity, registry, stats,
                                                     error);
    case parcel::scene::kReflectionProbeComponentType:
        return decode<parcel::scene::ReflectionProbeComponent>(chunk, index, ownerEntity, registry,
                                                               stats, error);
    case parcel::scene::kLocalFogVolumeComponentType:
        return decode<parcel::scene::LocalFogVolumeComponent>(chunk, index, ownerEntity, registry,
                                                              stats, error);
    case parcel::scene::kAudioSourceComponentType:
        return decode<parcel::scene::AudioSourceComponent>(chunk, index, ownerEntity, registry,
                                                           stats, error);
    case parcel::scene::kAudioSourceMixComponentType:
        return decode<parcel::scene::AudioSourceMixComponent>(
            chunk, index, ownerEntity, registry, stats, error, nullptr, audioSourceMixes,
            nativeAudioSources, nativeAudioZones);
    case parcel::scene::kAudioReverbZoneComponentType:
        return decode<parcel::scene::AudioReverbZoneComponent>(
            chunk, index, ownerEntity, registry, stats, error, nullptr, audioSourceMixes,
            nativeAudioSources, nativeAudioZones);
    case parcel::scene::kAudioListenerComponentType:
        return decode<parcel::scene::AudioListenerComponent>(chunk, index, ownerEntity, registry,
                                                             stats, error);
    case parcel::scene::kRigidBodyComponentType:
        return decode<parcel::scene::RigidBodyComponent>(chunk, index, ownerEntity, registry, stats,
                                                         error);
    case parcel::scene::kColliderComponentType:
        return decode<parcel::scene::ColliderComponent>(chunk, index, ownerEntity, registry, stats,
                                                        error);
    case parcel::scene::kMeshCollisionSettingsComponentType:
        return decode<parcel::scene::MeshCollisionSettingsComponent>(chunk, index, ownerEntity,
                                                                     registry, stats, error);
    case parcel::scene::kCompoundColliderComponentType:
        return decode<parcel::scene::CompoundColliderComponent>(chunk, index, ownerEntity, registry,
                                                                stats, error);
    case parcel::scene::kCharacterControllerComponentType:
        return decode<parcel::scene::CharacterControllerComponent>(chunk, index, ownerEntity,
                                                                   registry, stats, error);
    case parcel::scene::kJointComponentType:
        return decode<parcel::scene::JointComponent>(chunk, index, ownerEntity, registry, stats,
                                                     error);
    case parcel::scene::kRigidBody2DComponentType:
        return decode<parcel::scene::RigidBody2DComponent>(chunk, index, ownerEntity, registry,
                                                           stats, error);
    case parcel::scene::kCollider2DComponentType:
        return decode<parcel::scene::Collider2DComponent>(chunk, index, ownerEntity, registry,
                                                          stats, error);
    case parcel::scene::kJoint2DComponentType:
        return decode<parcel::scene::Joint2DComponent>(chunk, index, ownerEntity, registry, stats,
                                                       error);
    case parcel::scene::kWheeledVehicleComponentType:
        return decode<parcel::scene::WheeledVehicleComponent>(chunk, index, ownerEntity, registry,
                                                              stats, error);
    case parcel::scene::kWheeledVehicle2DComponentType:
        return decode<parcel::scene::WheeledVehicle2DComponent>(chunk, index, ownerEntity, registry,
                                                                stats, error);
    case parcel::scene::kRagdollComponentType:
        return decode<parcel::scene::RagdollComponent>(chunk, index, ownerEntity, registry, stats,
                                                       error);
    case parcel::scene::kScriptComponentType:
        return decode<parcel::scene::ScriptComponent>(chunk, index, ownerEntity, registry, stats,
                                                      error);
    case parcel::scene::kNavAgentComponentType:
        return decode<parcel::scene::NavAgentComponent>(chunk, index, ownerEntity, registry, stats,
                                                        error);
    case parcel::scene::kNavMeshVolumeComponentType:
        return decode<parcel::scene::NavMeshVolumeComponent>(chunk, index, ownerEntity, registry,
                                                             stats, error);
    case parcel::scene::kBehaviorTreeComponentType:
        return decode<parcel::scene::BehaviorTreeComponent>(chunk, index, ownerEntity, registry,
                                                            stats, error);
    case parcel::scene::kAnimationPlayerComponentType:
        return decode<parcel::scene::AnimationPlayerComponent>(chunk, index, ownerEntity, registry,
                                                               stats, error);
    case parcel::scene::kSkinComponentType:
        return decode<parcel::scene::SkinComponent>(chunk, index, ownerEntity, registry, stats,
                                                    error);
    case parcel::scene::kMorphComponentType:
        return decode<parcel::scene::MorphComponent>(chunk, index, ownerEntity, registry, stats,
                                                     error);
    default:
        HBN_LOG_WARN("scene") << "skipping unknown component type " << chunk.type << " for entity "
                              << owner.id.value;
        ++stats.skippedComponents;
        return true;
    }
}

bool validateHierarchy(const std::unordered_map<std::uint64_t, std::uint64_t>& parents,
                       std::string* error) {
    std::unordered_set<std::uint64_t> visited;
    for (const auto& [id, parent] : parents) {
        visited.clear();
        std::uint64_t current = id;
        while (current != 0) {
            if (!visited.insert(current).second) {
                return fail(error, "scene hierarchy contains a cycle at entity " +
                                       std::to_string(current));
            }
            const auto it = parents.find(current);
            if (it == parents.end()) {
                return fail(error, "scene entity " + std::to_string(current) +
                                       " references a missing parent");
            }
            current = it->second;
        }
    }
    return true;
}

void remapSceneReferences(entt::registry& registry, const PersistentIdMap& targetIds) {
    const auto remap = [&targetIds](PersistentId id) {
        const auto it = targetIds.find(id.value);
        return it != targetIds.end() ? it->second : id;
    };

    for (auto [entity, joint] : registry.view<Joint>().each()) {
        (void)entity;
        joint.connected = remap(joint.connected);
    }
    for (auto [entity, joint] : registry.view<Joint2D>().each()) {
        (void)entity;
        joint.connected = remap(joint.connected);
    }
    for (auto [entity, vehicle] : registry.view<WheeledVehicle>().each()) {
        (void)entity;
        vehicle.chassis = remap(vehicle.chassis);
    }
    for (auto [entity, ragdoll] : registry.view<Ragdoll>().each()) {
        (void)entity;
        for (RagdollBone& bone : ragdoll.bones) {
            bone.entity = remap(bone.entity);
            bone.parent = remap(bone.parent);
        }
    }
    for (auto [entity, skin] : registry.view<SkinBinding>().each()) {
        (void)entity;
        for (PersistentId& joint : skin.joints) {
            joint = remap(joint);
        }
    }
}

void remapEntityReferences(entt::registry& registry, entt::entity entity,
                           const PersistentIdMap& targetIds) {
    const auto remap = [&targetIds](PersistentId id) {
        const auto it = targetIds.find(id.value);
        return it != targetIds.end() ? it->second : id;
    };
    if (auto* joint = registry.try_get<Joint>(entity); joint != nullptr) {
        joint->connected = remap(joint->connected);
    }
    if (auto* joint = registry.try_get<Joint2D>(entity); joint != nullptr) {
        joint->connected = remap(joint->connected);
    }
    if (auto* vehicle = registry.try_get<WheeledVehicle>(entity); vehicle != nullptr) {
        vehicle->chassis = remap(vehicle->chassis);
    }
    if (auto* ragdoll = registry.try_get<Ragdoll>(entity); ragdoll != nullptr) {
        for (RagdollBone& bone : ragdoll->bones) {
            bone.entity = remap(bone.entity);
            bone.parent = remap(bone.parent);
        }
    }
    if (auto* skin = registry.try_get<SkinBinding>(entity); skin != nullptr) {
        for (PersistentId& joint : skin->joints) {
            joint = remap(joint);
        }
    }
}

struct DeferredEntityRef {
    const parcel::scene::ComponentChunk* chunk = nullptr;
    std::size_t index = 0;
};

struct DeferredStaging {
    const parcel::scene::SceneData* source = nullptr;
    SceneLoadOptions options;
    std::shared_ptr<World> world;
    EntityMap entities;
    PersistentIdMap targetIds;
    std::unordered_map<std::uint64_t, const parcel::scene::SceneEntityRecord*> records;
    std::unordered_map<std::uint64_t, std::size_t> sourceIndexById;
    std::vector<std::vector<DeferredEntityRef>> components;
    std::vector<std::uint64_t> transferMasks;
    std::vector<std::uint8_t> fullTransfer;
    std::vector<std::size_t> order;
    std::unordered_map<std::uint64_t, std::uint64_t> parents;
    std::unordered_map<std::uint64_t, const ScenePrefabSourceRecord*> prefabSources;
    std::unordered_map<std::uint64_t, const SceneVfxEmitterRecord*> vfxEmitters;
    std::unordered_map<std::uint64_t, const SceneMaterialPropertyBlockRecord*>
        materialPropertyBlocks;
    std::unordered_map<std::uint64_t, const SceneAnimationBlendTreeRecord*> blendTrees;
    std::unordered_map<std::uint64_t, const SceneAnimationGraphRecord*> animationGraphs;
    std::unordered_map<std::uint64_t, const SceneAnimatorControllerRecord*> animatorControllers;
    std::unordered_map<std::uint64_t, const SceneAnimationIKRecord*> animationIKs;
    std::unordered_map<std::uint64_t, const SceneAnimationLODRecord*> animationLODs;
    std::unordered_map<std::uint64_t, const SceneSpringBoneRecord*> springBones;
    std::unordered_map<std::uint64_t, const SceneSoftBodyRecord*> softBodies;
    std::unordered_map<std::uint64_t, const SceneDestructibleRecord*> destructibles;
    std::unordered_map<std::uint64_t, const SceneVideoPlayerRecord*> videoPlayers;
    std::unordered_map<std::uint64_t, const SceneTimelinePlayerConfigRecord*> timelineConfigs;
    AudioSourceMixMap audioSourceMixes;
    std::unordered_set<entt::entity> nativeAudioSources;
    std::unordered_set<entt::entity> nativeAudioZones;
    SceneLoadStats stats;
    std::uint64_t maxLocalId = 0;
    std::size_t next = 0;
    bool finalized = false;
};

bool prepareDeferredStaging(DeferredStaging& state, const SceneData& scene,
                            const parcel::scene::SceneData& source, const SceneLoadOptions& options,
                            std::string* error) {
    if (source.entities.size() > parcel::scene::kMaxSceneEntities) {
        return fail(error, "scene exceeds the entity limit");
    }
    if (source.entities.empty()) {
        return fail(error, "scene has no entities");
    }

    state.source = &source;
    state.options = options;
    entt::registry& registry = state.world->registry();
    PersistentIdIndex& index = registry.ctx().get<PersistentIdIndex>();
    state.records.reserve(source.entities.size());
    state.targetIds.reserve(source.entities.size());
    state.sourceIndexById.reserve(source.entities.size());

    for (std::size_t i = 0; i < source.entities.size(); ++i) {
        const parcel::scene::SceneEntityRecord& record = source.entities[i];
        if (record.id.value == 0) {
            return fail(error, "scene entity id 0 is reserved for the root");
        }
        if (!state.records.emplace(record.id.value, &record).second) {
            return fail(error, "duplicate scene entity id " + std::to_string(record.id.value));
        }
        const PersistentId targetId = targetIdFor(options, record.id.value);
        if (!targetId.valid()) {
            return fail(error, "scene entity id " + std::to_string(record.id.value) +
                                   " cannot be mapped to cell slot " +
                                   std::to_string(options.cellSlot));
        }
        if (index.contains(targetId)) {
            return fail(error, "scene entity id " + std::to_string(record.id.value) +
                                   " already exists in cell slot " +
                                   std::to_string(options.cellSlot));
        }
        state.targetIds.emplace(record.id.value, targetId);
        state.sourceIndexById.emplace(record.id.value, i);
    }
    for (const parcel::scene::SceneEntityRecord& record : source.entities) {
        if (!record.parent.IsRoot() &&
            state.records.find(record.parent.value) == state.records.end()) {
            return fail(error, "scene entity " + std::to_string(record.id.value) +
                                   " references a missing parent");
        }
    }

    for (const ScenePrefabSourceRecord& record : scene.prefabSources()) {
        if (state.records.find(record.entity.value) == state.records.end()) {
            return fail(error, "prefab source references missing entity " +
                                   std::to_string(record.entity.value));
        }
        state.prefabSources.emplace(record.entity.value, &record);
    }
    for (const SceneVfxEmitterRecord& record : scene.vfxEmitters()) {
        if (state.records.find(record.entity.value) == state.records.end()) {
            return fail(error, "vfx emitter references missing entity " +
                                   std::to_string(record.entity.value));
        }
        state.vfxEmitters.emplace(record.entity.value, &record);
    }
    for (const SceneMaterialPropertyBlockRecord& record : scene.materialPropertyBlocks()) {
        if (state.records.find(record.entity.value) == state.records.end()) {
            return fail(error, "material property block references missing entity " +
                                   std::to_string(record.entity.value));
        }
        state.materialPropertyBlocks.emplace(record.entity.value, &record);
    }
    for (const SceneAnimationBlendTreeRecord& record : scene.animationBlendTrees()) {
        if (state.records.find(record.entity.value) == state.records.end()) {
            return fail(error, "animation blend tree references missing entity " +
                                   std::to_string(record.entity.value));
        }
        state.blendTrees.emplace(record.entity.value, &record);
    }
    for (const SceneAnimationGraphRecord& record : scene.animationGraphs()) {
        if (state.records.find(record.entity.value) == state.records.end()) {
            return fail(error, "animation graph references missing entity " +
                                   std::to_string(record.entity.value));
        }
        state.animationGraphs.emplace(record.entity.value, &record);
    }
    for (const SceneAnimatorControllerRecord& record : scene.animatorControllers()) {
        if (state.records.find(record.entity.value) == state.records.end()) {
            return fail(error, "animator controller references missing entity " +
                                   std::to_string(record.entity.value));
        }
        state.animatorControllers.emplace(record.entity.value, &record);
    }
    for (const SceneAnimationIKRecord& record : scene.animationIKs()) {
        if (state.records.find(record.entity.value) == state.records.end()) {
            return fail(error, "animation IK references missing entity " +
                                   std::to_string(record.entity.value));
        }
        state.animationIKs.emplace(record.entity.value, &record);
    }
    for (const SceneAnimationLODRecord& record : scene.animationLODs()) {
        if (state.records.find(record.entity.value) == state.records.end()) {
            return fail(error, "animation LOD references missing entity " +
                                   std::to_string(record.entity.value));
        }
        state.animationLODs.emplace(record.entity.value, &record);
    }
    for (const SceneSpringBoneRecord& record : scene.springBones()) {
        if (state.records.find(record.entity.value) == state.records.end()) {
            return fail(error, "spring bone references missing entity " +
                                   std::to_string(record.entity.value));
        }
        state.springBones.emplace(record.entity.value, &record);
    }
    for (const SceneSoftBodyRecord& record : scene.softBodies()) {
        if (state.records.find(record.entity.value) == state.records.end()) {
            return fail(error, "soft body references missing entity " +
                                   std::to_string(record.entity.value));
        }
        state.softBodies.emplace(record.entity.value, &record);
    }
    for (const SceneDestructibleRecord& record : scene.destructibles()) {
        if (state.records.find(record.entity.value) == state.records.end()) {
            return fail(error, "destructible references missing entity " +
                                   std::to_string(record.entity.value));
        }
        state.destructibles.emplace(record.entity.value, &record);
    }
    for (const SceneVideoPlayerRecord& record : scene.videoPlayers()) {
        if (state.records.find(record.entity.value) == state.records.end()) {
            return fail(error, "video player references missing entity " +
                                   std::to_string(record.entity.value));
        }
        state.videoPlayers.emplace(record.entity.value, &record);
    }
    for (const SceneTimelinePlayerConfigRecord& record : scene.timelinePlayerConfigs()) {
        if (state.records.find(record.entity.value) == state.records.end()) {
            return fail(error, "timeline player config references missing entity " +
                                   std::to_string(record.entity.value));
        }
        state.timelineConfigs.emplace(record.entity.value, &record);
    }

    state.components.resize(source.entities.size());
    state.transferMasks.assign(source.entities.size(), 0);
    state.fullTransfer.assign(source.entities.size(), 0);
    for (const parcel::scene::ComponentChunk& chunk : source.components) {
        if (chunk.owners.size() != chunk.payloads.size()) {
            return fail(error, "component chunk " + std::to_string(chunk.type) +
                                   " has mismatched owners and payloads");
        }
        const parcel::scene::ComponentTypeInfo* info =
            parcel::scene::StandardComponentRegistry().Find(chunk.type);
        if (info != nullptr && info->schema_version != chunk.schema_version) {
            return fail(error, "component " + std::to_string(chunk.type) + " schema version " +
                                   std::to_string(chunk.schema_version) + " is unsupported");
        }
        for (std::size_t componentIndex = 0; componentIndex < chunk.owners.size();
             ++componentIndex) {
            const std::uint64_t ownerId = chunk.owners[componentIndex].value;
            const auto ownerIt = state.sourceIndexById.find(ownerId);
            if (ownerIt == state.sourceIndexById.end()) {
                return fail(error, "component chunk " + std::to_string(chunk.type) +
                                       " references unknown entity " + std::to_string(ownerId));
            }
            state.components[ownerIt->second].push_back(DeferredEntityRef{&chunk, componentIndex});
        }
    }

    state.entities.reserve(source.entities.size());
    state.stats.entities = source.entities.size();
    for (const parcel::scene::SceneEntityRecord& record : source.entities) {
        state.parents.emplace(record.id.value, record.parent.value);
    }

    state.order.resize(source.entities.size());
    for (std::size_t i = 0; i < state.order.size(); ++i) {
        state.order[i] = i;
    }
    std::sort(state.order.begin(), state.order.end(),
              [&source, &state](std::size_t lhs, std::size_t rhs) {
                  return state.targetIds.at(source.entities[lhs].id.value) <
                         state.targetIds.at(source.entities[rhs].id.value);
              });
    for (const auto& [sourceId, targetId] : state.targetIds) {
        (void)sourceId;
        const PersistentId::Value local =
            options.cellSlot == kGlobalCellSlot ? targetId.value : cellLocalIdOf(targetId);
        state.maxLocalId = std::max(state.maxLocalId, local);
    }
    return true;
}

bool decodeDeferredEntity(DeferredStaging& state, std::size_t sourceIndex, std::string* error) {
    const parcel::scene::SceneEntityRecord& record = state.source->entities[sourceIndex];
    entt::registry& registry = state.world->registry();
    entt::entity owner = entt::null;
    if (const auto it = state.entities.find(record.id.value); it != state.entities.end()) {
        owner = it->second;
    } else {
        owner = registry.create();
        const PersistentId targetId = state.targetIds.at(record.id.value);
        registry.emplace<PersistentId>(owner, targetId);
        if (!registry.ctx().get<PersistentIdIndex>().bind(targetId, owner)) {
            registry.destroy(owner);
            return fail(error, "failed to bind scene entity id " + std::to_string(record.id.value));
        }
        state.entities.emplace(record.id.value, owner);
    }
    for (const DeferredEntityRef& ref : state.components[sourceIndex]) {
        ParentOverride parentOverride;
        if (!applyComponent(*ref.chunk, ref.index, record, owner, state.world->registry(),
                            state.stats, error, &parentOverride, &state.audioSourceMixes,
                            &state.nativeAudioSources, &state.nativeAudioZones)) {
            return false;
        }
        if (parentOverride.set) {
            if (parentOverride.value != 0 &&
                state.records.find(parentOverride.value) == state.records.end()) {
                return fail(error, "transform on entity " + std::to_string(record.id.value) +
                                       " references a missing parent");
            }
            state.parents[record.id.value] = parentOverride.value;
        }
        const TransferInfo transfer = transferInfoFor(ref.chunk->type);
        state.transferMasks[sourceIndex] |= transfer.mask;
        if (!transfer.known) {
            state.fullTransfer[sourceIndex] = 1;
        }
    }
    if (state.options.cellSlot != kGlobalCellSlot) {
        remapEntityReferences(state.world->registry(), owner, state.targetIds);
    }

    if (const auto it = state.prefabSources.find(record.id.value);
        it != state.prefabSources.end()) {
        const ScenePrefabSourceRecord& source = *it->second;
        registry.emplace_or_replace<PrefabSource>(
            owner, PrefabSource{source.guid, source.sourceId, source.root});
        state.transferMasks[sourceIndex] |= transferBit<PrefabSource>();
        ++state.stats.components;
    }
    if (const auto it = state.vfxEmitters.find(record.id.value); it != state.vfxEmitters.end()) {
        registry.emplace_or_replace<vfx::VfxEmitter>(owner, it->second->emitter);
        state.transferMasks[sourceIndex] |= transferBit<vfx::VfxEmitter>();
        ++state.stats.components;
    }
    if (const auto it = state.materialPropertyBlocks.find(record.id.value);
        it != state.materialPropertyBlocks.end()) {
        registry.emplace_or_replace<MaterialPropertyBlock>(owner, it->second->block);
        state.transferMasks[sourceIndex] |= transferBit<MaterialPropertyBlock>();
        ++state.stats.components;
    }
    if (const auto it = state.blendTrees.find(record.id.value); it != state.blendTrees.end()) {
        registry.emplace_or_replace<AnimationBlendTree>(owner, it->second->blendTree);
        state.transferMasks[sourceIndex] |= transferBit<AnimationBlendTree>();
        ++state.stats.components;
    }
    if (const auto it = state.animationGraphs.find(record.id.value);
        it != state.animationGraphs.end()) {
        registry.emplace_or_replace<AnimationGraph>(owner, it->second->graph);
        state.transferMasks[sourceIndex] |= transferBit<AnimationGraph>();
        ++state.stats.components;
    }
    if (const auto it = state.animatorControllers.find(record.id.value);
        it != state.animatorControllers.end()) {
        registry.emplace_or_replace<AnimatorController>(owner, it->second->controller);
        state.transferMasks[sourceIndex] |= transferBit<AnimatorController>();
        ++state.stats.components;
    }
    if (const auto it = state.animationIKs.find(record.id.value); it != state.animationIKs.end()) {
        const SceneAnimationIKRecord& source = *it->second;
        const auto remapTarget = [&state](AnimationIKTarget& target) {
            if (target.space == AnimationIKSpace::Entity && target.entity.valid()) {
                target.entity = targetIdFor(state.options, target.entity.value);
            }
        };
        if (source.hasRig) {
            registry.emplace_or_replace<AnimationRig>(owner, source.rig);
            state.transferMasks[sourceIndex] |= transferBit<AnimationRig>();
            ++state.stats.components;
        }
        if (source.hasFoot) {
            AnimationFootIK foot = source.foot;
            remapTarget(foot.left);
            remapTarget(foot.right);
            registry.emplace_or_replace<AnimationFootIK>(owner, std::move(foot));
            ++state.stats.components;
        }
        if (source.hasHand) {
            AnimationHandIK hand = source.hand;
            remapTarget(hand.left);
            remapTarget(hand.right);
            registry.emplace_or_replace<AnimationHandIK>(owner, std::move(hand));
            ++state.stats.components;
        }
        if (source.hasLookAt) {
            AnimationLookAtIK lookAt = source.lookAt;
            remapTarget(lookAt.target);
            registry.emplace_or_replace<AnimationLookAtIK>(owner, std::move(lookAt));
            ++state.stats.components;
        }
    }
    if (const auto it = state.animationLODs.find(record.id.value);
        it != state.animationLODs.end()) {
        registry.emplace_or_replace<AnimationLOD>(owner, it->second->lod);
        state.transferMasks[sourceIndex] |= transferBit<AnimationLOD>();
        ++state.stats.components;
    }
    if (const auto it = state.springBones.find(record.id.value); it != state.springBones.end()) {
        registry.emplace_or_replace<SpringBone>(owner, it->second->springBone);
        ++state.stats.components;
    }
    if (const auto it = state.softBodies.find(record.id.value); it != state.softBodies.end()) {
        registry.emplace_or_replace<SoftBody>(owner, it->second->softBody);
        state.transferMasks[sourceIndex] |= transferBit<SoftBody>();
        ++state.stats.components;
    }
    if (const auto it = state.destructibles.find(record.id.value);
        it != state.destructibles.end()) {
        Destructible destructible = it->second->destructible;
        for (PersistentId& part : destructible.detachableParts) {
            const auto remapped = state.targetIds.find(part.value);
            if (remapped != state.targetIds.end()) {
                part = remapped->second;
            }
        }
        registry.emplace_or_replace<Destructible>(owner, std::move(destructible));
        state.transferMasks[sourceIndex] |= transferBit<Destructible>();
        ++state.stats.components;
    }
    if (const auto it = state.videoPlayers.find(record.id.value); it != state.videoPlayers.end()) {
        VideoPlayer player = it->second->player;
        player.restartRequested = false;
        player.seekRequested = false;
        player.seekTime = 0.0;
        registry.emplace_or_replace<VideoPlayer>(owner, std::move(player));
        state.transferMasks[sourceIndex] |= transferBit<VideoPlayer>();
        ++state.stats.components;
    }
    if (const auto it = state.timelineConfigs.find(record.id.value);
        it != state.timelineConfigs.end()) {
        TimelinePlayerConfig config = it->second->config;
        for (PersistentId& binding : config.bindings) {
            const auto remapped = state.targetIds.find(binding.value);
            if (remapped != state.targetIds.end()) {
                binding = remapped->second;
            }
        }
        registry.emplace_or_replace<TimelinePlayerConfig>(owner, std::move(config));
        state.transferMasks[sourceIndex] |= transferBit<TimelinePlayerConfig>();
        ++state.stats.components;
    }
    return true;
}

bool finalizeDeferredStaging(DeferredStaging& state, std::string* error) {
    entt::registry& registry = state.world->registry();
    for (const auto& [entity, mix] : state.audioSourceMixes) {
        if (AudioSource* audioSource = registry.try_get<AudioSource>(entity)) {
            applyAudioSourceMix(*audioSource, mix);
        }
    }
    detail::applyAudioMetadata(registry, state.nativeAudioSources, state.nativeAudioZones);
    if (!validateHierarchy(state.parents, error)) {
        return false;
    }
    state.finalized = true;
    return true;
}

void queueDeferredIK(World& target, CommandBuffer& commands, PersistentId id, World& staging,
                     entt::entity source, const SceneLoadOptions& options) {
    const auto remapIKTarget = [options](AnimationIKTarget& value) {
        if (value.space == AnimationIKSpace::Entity && value.entity.valid()) {
            value.entity = targetIdFor(options, value.entity.value);
        }
    };
    if (const AnimationFootIK* value = staging.registry().try_get<AnimationFootIK>(source);
        value != nullptr) {
        commands.withComponent(
            id, [targetPtr = &target, copy = *value, remapIKTarget](entt::entity entity) mutable {
                AnimationFootIK foot = copy;
                remapIKTarget(foot.left);
                remapIKTarget(foot.right);
                targetPtr->registry().emplace_or_replace<AnimationFootIK>(entity, std::move(foot));
            });
    }
    if (const AnimationHandIK* value = staging.registry().try_get<AnimationHandIK>(source);
        value != nullptr) {
        commands.withComponent(
            id, [targetPtr = &target, copy = *value, remapIKTarget](entt::entity entity) mutable {
                AnimationHandIK hand = copy;
                remapIKTarget(hand.left);
                remapIKTarget(hand.right);
                targetPtr->registry().emplace_or_replace<AnimationHandIK>(entity, std::move(hand));
            });
    }
    if (const AnimationLookAtIK* value = staging.registry().try_get<AnimationLookAtIK>(source);
        value != nullptr) {
        commands.withComponent(id, [targetPtr = &target, copy = *value,
                                    remapIKTarget](entt::entity entity) mutable {
            AnimationLookAtIK lookAt = copy;
            remapIKTarget(lookAt.target);
            targetPtr->registry().emplace_or_replace<AnimationLookAtIK>(entity, std::move(lookAt));
        });
    }
}

void queueDeferredSpringBone(World& target, CommandBuffer& commands, PersistentId id,
                             World& staging, entt::entity source, const SceneLoadOptions& options) {
    const SpringBone* value = staging.registry().try_get<SpringBone>(source);
    if (value == nullptr) {
        return;
    }
    SpringBone springBone = *value;
    for (PersistentId& joint : springBone.joints) {
        if (joint.valid()) {
            joint = targetIdFor(options, joint.value);
        }
    }
    for (SpringBoneCollider& collider : springBone.colliders) {
        if (collider.entity.valid()) {
            collider.entity = targetIdFor(options, collider.entity.value);
        }
    }
    commands.withComponent(
        id, [targetPtr = &target, springBone = std::move(springBone)](entt::entity entity) mutable {
            targetPtr->registry().emplace_or_replace<SpringBone>(entity, std::move(springBone));
        });
}

void queueDeferredEntity(World& target, CommandBuffer& commands, PersistentId id,
                         const std::shared_ptr<World>& staging, entt::entity source,
                         const parcel::scene::SceneEntityRecord& record,
                         const SceneLoadOptions& options, std::uint64_t transferMask,
                         bool fullTransfer) {
    commands.createWithId(
        id, PersistentId::invalid(),
        [targetPtr = &target, staging, source, recordCopy = record, transferMask,
         fullTransfer](entt::entity targetEntity) {
            targetPtr->registry().emplace_or_replace<Name>(targetEntity, Name{recordCopy.name});
            targetPtr->registry().emplace_or_replace<LocalTransform>(
                targetEntity, LocalTransform{toEngine(recordCopy.transform.position),
                                             toEngine(recordCopy.transform.rotation),
                                             toEngine(recordCopy.transform.scale)});
            targetPtr->registry().emplace_or_replace<Layer>(targetEntity, Layer{recordCopy.layer});
            targetPtr->registry().emplace_or_replace<Disabled>(targetEntity,
                                                               Disabled{recordCopy.flags});
            if (fullTransfer) {
                transferAll(*targetPtr, *staging, targetEntity, source, TransferTypes{});
            } else {
                transferMasked(*targetPtr, *staging, targetEntity, source, transferMask,
                               TransferTypes{});
            }
        });
    queueDeferredIK(target, commands, id, *staging, source, options);
    queueDeferredSpringBone(target, commands, id, *staging, source, options);
}

void queueDeferredHierarchy(World& target, CommandBuffer& commands, const DeferredStaging& state) {
    std::unordered_map<std::uint64_t, std::vector<PersistentId>> children;
    for (const parcel::scene::SceneEntityRecord& record : state.source->entities) {
        const auto parentIt = state.parents.find(record.id.value);
        if (parentIt == state.parents.end() || parentIt->second == 0) {
            continue;
        }
        const auto parentTarget = state.targetIds.find(parentIt->second);
        if (parentTarget == state.targetIds.end()) {
            continue;
        }
        const PersistentId targetId = state.targetIds.at(record.id.value);
        commands.withComponent(
            targetId, [targetPtr = &target, parentId = parentTarget->second](entt::entity entity) {
                const entt::entity parentEntity = targetPtr->lookup(parentId);
                if (parentEntity != entt::null) {
                    targetPtr->registry().emplace_or_replace<Parent>(entity, Parent{parentEntity});
                }
            });
        children[parentIt->second].push_back(targetId);
    }
    for (const auto& [parentSource, childIds] : children) {
        (void)parentSource;
        const auto ownerIt = state.targetIds.find(parentSource);
        if (ownerIt == state.targetIds.end()) {
            continue;
        }
        commands.withComponent(
            ownerIt->second, [targetPtr = &target, childIds](entt::entity entity) mutable {
                auto& targetChildren = targetPtr->registry().get_or_emplace<Children>(entity);
                targetChildren.value.clear();
                targetChildren.value.reserve(childIds.size());
                for (const PersistentId childId : childIds) {
                    const entt::entity child = targetPtr->lookup(childId);
                    if (child != entt::null) {
                        targetChildren.value.push_back(child);
                    }
                }
            });
    }
}

} // namespace

struct SceneDeferredCommit::Impl {
    DeferredStaging state;
    bool prepared = false;
    bool reserved = false;
    bool complete = false;
};

SceneDeferredCommit::SceneDeferredCommit() : impl_(std::make_unique<Impl>()) {}
SceneDeferredCommit::~SceneDeferredCommit() = default;
SceneDeferredCommit::SceneDeferredCommit(SceneDeferredCommit&&) noexcept = default;
SceneDeferredCommit& SceneDeferredCommit::operator=(SceneDeferredCommit&&) noexcept = default;

std::size_t SceneDeferredCommit::entityCount() const noexcept {
    if (!impl_ || impl_->state.source == nullptr) {
        return 0;
    }
    return impl_->state.source->entities.size();
}

std::size_t SceneDeferredCommit::remaining() const noexcept {
    if (!impl_ || impl_->state.source == nullptr) {
        return 0;
    }
    return impl_->state.order.size() - impl_->state.next;
}

bool SceneDeferredCommit::complete() const noexcept { return impl_ && impl_->complete; }

SceneLoadStats SceneDeferredCommit::stats() const noexcept {
    return impl_ ? impl_->state.stats : SceneLoadStats{};
}

bool SceneDeferredCommit::commit(World& world, CommandBuffer& commands, std::uint32_t maxEntities,
                                 double maxMs, std::vector<PersistentId>* createdEntities,
                                 std::string* error) {
    if (!impl_ || !impl_->prepared) {
        return fail(error, "deferred scene is not prepared");
    }
    if (&commands != &world.commands()) {
        return fail(error, "scene commands must belong to the target world");
    }
    Impl& impl = *impl_;
    if (impl.complete) {
        return true;
    }
    DeferredStaging& state = impl.state;
    if (!impl.reserved) {
        commands.reserveIdsThrough(state.maxLocalId);
        impl.reserved = true;
    }

    const std::size_t total = state.order.size();
    if (state.next < total) {
        std::size_t end = total;
        if (maxEntities > 0) {
            end = std::min(total, state.next + static_cast<std::size_t>(maxEntities));
        }
        const auto start = std::chrono::steady_clock::now();
        std::size_t decoded = state.next;
        while (decoded < end) {
            if (!decodeDeferredEntity(state, state.order[decoded], error)) {
                return false;
            }
            ++decoded;
            if (maxMs > 0.0 && decoded < end) {
                const double elapsed = std::chrono::duration<double, std::milli>(
                                           std::chrono::steady_clock::now() - start)
                                           .count();
                if (elapsed >= maxMs) {
                    break;
                }
            }
        }
        const bool finalSlice = decoded == total;
        if (finalSlice && !finalizeDeferredStaging(state, error)) {
            return false;
        }
        for (std::size_t i = state.next; i < decoded; ++i) {
            const parcel::scene::SceneEntityRecord& record = state.source->entities[state.order[i]];
            const PersistentId id = state.targetIds.at(record.id.value);
            queueDeferredEntity(world, commands, id, state.world,
                                state.entities.at(record.id.value), record, state.options,
                                state.transferMasks[state.order[i]],
                                state.fullTransfer[state.order[i]] != 0);
            if (createdEntities != nullptr) {
                createdEntities->push_back(id);
            }
        }
        state.next = decoded;
    }

    if (state.next == total) {
        if (!state.finalized && !finalizeDeferredStaging(state, error)) {
            return false;
        }
        queueDeferredHierarchy(world, commands, state);
        impl.complete = true;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool instantiateParsed(const parcel::scene::SceneData& source, World& world,
                       const SceneLoadOptions& options, std::string* error,
                       SceneLoadStats* outStats) {
    if (source.entities.size() > parcel::scene::kMaxSceneEntities) {
        return fail(error, "scene exceeds the entity limit");
    }

    entt::registry& registry = world.registry();
    PersistentIdIndex& index = registry.ctx().get<PersistentIdIndex>();
    EntityMap entities;
    entities.reserve(source.entities.size());
    PersistentIdMap targetIds;
    targetIds.reserve(source.entities.size());
    std::unordered_map<std::uint64_t, const parcel::scene::SceneEntityRecord*> records;
    records.reserve(source.entities.size());

    for (const parcel::scene::SceneEntityRecord& record : source.entities) {
        if (record.id.value == 0) {
            return fail(error, "scene entity id 0 is reserved for the root");
        }
        if (!records.emplace(record.id.value, &record).second) {
            return fail(error, "duplicate scene entity id " + std::to_string(record.id.value));
        }
        const PersistentId targetId = targetIdFor(options, record.id.value);
        if (!targetId.valid()) {
            return fail(error, "scene entity id " + std::to_string(record.id.value) +
                                   " cannot be mapped to cell slot " +
                                   std::to_string(options.cellSlot));
        }
        if (index.contains(targetId)) {
            return fail(error, "scene entity id " + std::to_string(record.id.value) +
                                   " already exists in cell slot " +
                                   std::to_string(options.cellSlot));
        }
        targetIds.emplace(record.id.value, targetId);
    }
    for (const parcel::scene::SceneEntityRecord& record : source.entities) {
        if (!record.parent.IsRoot() && records.find(record.parent.value) == records.end()) {
            return fail(error, "scene entity " + std::to_string(record.id.value) +
                                   " references a missing parent");
        }
    }

    std::vector<entt::entity> created;
    created.reserve(source.entities.size());
    auto rollback = [&]() {
        for (entt::entity entity : created) {
            if (auto* id = registry.try_get<PersistentId>(entity); id != nullptr) {
                index.unbind(*id);
            }
            if (registry.valid(entity)) {
                registry.destroy(entity);
            }
        }
    };

    for (const parcel::scene::SceneEntityRecord& record : source.entities) {
        const entt::entity entity = registry.create();
        const PersistentId targetId = targetIds.at(record.id.value);
        registry.emplace<PersistentId>(entity, targetId);
        if (!index.bind(targetId, entity)) {
            registry.destroy(entity);
            rollback();
            return fail(error, "failed to bind scene entity id " + std::to_string(record.id.value));
        }
        registry.emplace<Name>(entity, Name{record.name});
        registry.emplace<LocalTransform>(entity, LocalTransform{
                                                     toEngine(record.transform.position),
                                                     toEngine(record.transform.rotation),
                                                     toEngine(record.transform.scale),
                                                 });
        registry.emplace<Layer>(entity, Layer{record.layer});
        registry.emplace<Disabled>(entity, Disabled{record.flags});
        entities.emplace(record.id.value, entity);
        created.push_back(entity);
    }

    SceneLoadStats stats;
    stats.entities = created.size();
    AudioSourceMixMap audioSourceMixes;
    std::unordered_set<entt::entity> nativeAudioSources;
    std::unordered_set<entt::entity> nativeAudioZones;
    std::unordered_map<std::uint64_t, std::uint64_t> parents;
    for (const auto& [id, record] : records) {
        parents.emplace(id, record->parent.value);
    }

    for (const parcel::scene::ComponentChunk& chunk : source.components) {
        if (chunk.owners.size() != chunk.payloads.size()) {
            rollback();
            return fail(error, "component chunk " + std::to_string(chunk.type) +
                                   " has mismatched owners and payloads");
        }

        const parcel::scene::ComponentTypeInfo* info =
            parcel::scene::StandardComponentRegistry().Find(chunk.type);
        if (info != nullptr && info->schema_version != chunk.schema_version) {
            rollback();
            return fail(error, "component " + std::to_string(chunk.type) + " schema version " +
                                   std::to_string(chunk.schema_version) + " is unsupported");
        }

        for (std::size_t componentIndex = 0; componentIndex < chunk.owners.size();
             ++componentIndex) {
            const std::uint64_t ownerId = chunk.owners[componentIndex].value;
            const auto ownerIt = records.find(ownerId);
            if (ownerIt == records.end()) {
                rollback();
                return fail(error, "component chunk " + std::to_string(chunk.type) +
                                       " references unknown entity " + std::to_string(ownerId));
            }

            ParentOverride parentOverride;
            if (!applyComponent(chunk, componentIndex, *ownerIt->second, entities.at(ownerId),
                                registry, stats, error, &parentOverride, &audioSourceMixes,
                                &nativeAudioSources, &nativeAudioZones)) {
                rollback();
                return false;
            }
            if (parentOverride.set) {
                if (parentOverride.value != 0 &&
                    records.find(parentOverride.value) == records.end()) {
                    rollback();
                    return fail(error, "transform on entity " + std::to_string(ownerId) +
                                           " references a missing parent");
                }
                parents[ownerId] = parentOverride.value;
            }
        }
    }

    for (const auto& [entity, mix] : audioSourceMixes) {
        if (AudioSource* audioSource = registry.try_get<AudioSource>(entity)) {
            applyAudioSourceMix(*audioSource, mix);
        }
    }
    detail::applyAudioMetadata(registry, nativeAudioSources, nativeAudioZones);

    if (!validateHierarchy(parents, error)) {
        rollback();
        return false;
    }

    for (const parcel::scene::SceneEntityRecord& record : source.entities) {
        const auto parentIt = parents.find(record.id.value);
        if (parentIt == parents.end() || parentIt->second == 0) {
            continue;
        }
        const entt::entity entity = entities.at(record.id.value);
        const entt::entity parent = entities.at(parentIt->second);
        registry.emplace<Parent>(entity, Parent{parent});
        auto& children = registry.get_or_emplace<Children>(parent);
        children.value.push_back(entity);
    }

    if (options.cellSlot != kGlobalCellSlot) {
        remapSceneReferences(registry, targetIds);
    }

    std::uint64_t maxId = 0;
    for (const parcel::scene::SceneEntityRecord& record : source.entities) {
        maxId = std::max(maxId, record.id.value);
    }
    world.commands().reserveIdsThrough(maxId);
    if (outStats != nullptr) {
        *outStats = stats;
    }
    return true;
}

struct SceneData::Impl {
    parcel::scene::SceneData scene;
    std::vector<ScenePrefabSourceRecord> prefabSources;
    std::vector<SceneVfxEmitterRecord> vfxEmitters;
    std::vector<SceneMaterialPropertyBlockRecord> materialPropertyBlocks;
    std::vector<SceneAnimationBlendTreeRecord> animationBlendTrees;
    std::vector<SceneAnimationGraphRecord> animationGraphs;
    std::vector<SceneAnimatorControllerRecord> animatorControllers;
    std::vector<SceneAnimationIKRecord> animationIKs;
    std::vector<SceneAnimationLODRecord> animationLODs;
    std::vector<SceneSpringBoneRecord> springBones;
    std::vector<SceneSoftBodyRecord> softBodies;
    std::vector<SceneDestructibleRecord> destructibles;
    std::vector<SceneVideoPlayerRecord> videoPlayers;
    std::vector<SceneTimelinePlayerConfigRecord> timelineConfigs;
};

SceneData::SceneData() : impl_(std::make_unique<Impl>()) {}
SceneData::~SceneData() = default;
SceneData::SceneData(SceneData&&) noexcept = default;
SceneData& SceneData::operator=(SceneData&&) noexcept = default;

bool SceneLoader::beginDeferred(const SceneData& scene, const SceneLoadOptions& options,
                                SceneDeferredCommit& out, std::string* error) {
    out = SceneDeferredCommit{};
    out.impl_->state.world = std::make_shared<World>();
    if (!prepareDeferredStaging(out.impl_->state, scene, scene.impl_->scene, options, error)) {
        out = SceneDeferredCommit{};
        return false;
    }
    out.impl_->prepared = true;
    return true;
}

void* SceneData::nativeScene() noexcept { return &impl_->scene; }
const void* SceneData::nativeScene() const noexcept { return &impl_->scene; }

SceneSettingsReferences SceneData::settings() const noexcept {
    SceneSettingsReferences result;
    result.pipelineSettings = toEngine(impl_->scene.pipeline_settings);
    result.frameSettings = toEngine(impl_->scene.frame_settings);
    result.postProcessProfile = toEngine(impl_->scene.post_process_profile);
    result.shadowSettings = toEngine(impl_->scene.shadow_settings);
    result.volumetricFogProfile = toEngine(impl_->scene.volumetric_fog_profile);
    return result;
}

std::size_t SceneData::entityCount() const noexcept { return impl_->scene.entities.size(); }

std::span<const ScenePrefabSourceRecord> SceneData::prefabSources() const noexcept {
    return impl_->prefabSources;
}

void SceneData::setPrefabSources(std::vector<ScenePrefabSourceRecord> sources) {
    impl_->prefabSources = std::move(sources);
}

std::span<const SceneVfxEmitterRecord> SceneData::vfxEmitters() const noexcept {
    return impl_->vfxEmitters;
}

void SceneData::setVfxEmitters(std::vector<SceneVfxEmitterRecord> emitters) {
    impl_->vfxEmitters = std::move(emitters);
}

std::span<const SceneMaterialPropertyBlockRecord>
SceneData::materialPropertyBlocks() const noexcept {
    return impl_->materialPropertyBlocks;
}

void SceneData::setMaterialPropertyBlocks(std::vector<SceneMaterialPropertyBlockRecord> blocks) {
    impl_->materialPropertyBlocks = std::move(blocks);
}

std::span<const SceneAnimationBlendTreeRecord> SceneData::animationBlendTrees() const noexcept {
    return impl_->animationBlendTrees;
}

void SceneData::setAnimationBlendTrees(std::vector<SceneAnimationBlendTreeRecord> blendTrees) {
    impl_->animationBlendTrees = std::move(blendTrees);
}

std::span<const SceneAnimationGraphRecord> SceneData::animationGraphs() const noexcept {
    return impl_->animationGraphs;
}

void SceneData::setAnimationGraphs(std::vector<SceneAnimationGraphRecord> graphs) {
    impl_->animationGraphs = std::move(graphs);
}

std::span<const SceneAnimatorControllerRecord> SceneData::animatorControllers() const noexcept {
    return impl_->animatorControllers;
}

void SceneData::setAnimatorControllers(std::vector<SceneAnimatorControllerRecord> controllers) {
    impl_->animatorControllers = std::move(controllers);
}

std::span<const SceneAnimationIKRecord> SceneData::animationIKs() const noexcept {
    return impl_->animationIKs;
}

void SceneData::setAnimationIKs(std::vector<SceneAnimationIKRecord> iks) {
    impl_->animationIKs = std::move(iks);
}

std::span<const SceneAnimationLODRecord> SceneData::animationLODs() const noexcept {
    return impl_->animationLODs;
}

void SceneData::setAnimationLODs(std::vector<SceneAnimationLODRecord> lods) {
    impl_->animationLODs = std::move(lods);
}

std::span<const SceneSpringBoneRecord> SceneData::springBones() const noexcept {
    return impl_->springBones;
}

void SceneData::setSpringBones(std::vector<SceneSpringBoneRecord> springBones) {
    impl_->springBones = std::move(springBones);
}

std::span<const SceneSoftBodyRecord> SceneData::softBodies() const noexcept {
    return impl_->softBodies;
}

void SceneData::setSoftBodies(std::vector<SceneSoftBodyRecord> softBodies) {
    impl_->softBodies = std::move(softBodies);
}

std::span<const SceneDestructibleRecord> SceneData::destructibles() const noexcept {
    return impl_->destructibles;
}

void SceneData::setDestructibles(std::vector<SceneDestructibleRecord> destructibles) {
    impl_->destructibles = std::move(destructibles);
}

std::span<const SceneVideoPlayerRecord> SceneData::videoPlayers() const noexcept {
    return impl_->videoPlayers;
}

void SceneData::setVideoPlayers(std::vector<SceneVideoPlayerRecord> players) {
    impl_->videoPlayers = std::move(players);
}

std::span<const SceneTimelinePlayerConfigRecord> SceneData::timelinePlayerConfigs() const noexcept {
    return impl_->timelineConfigs;
}

void SceneData::setTimelinePlayerConfigs(std::vector<SceneTimelinePlayerConfigRecord> configs) {
    impl_->timelineConfigs = std::move(configs);
}

PersistentId SceneData::rootEntity() const noexcept {
    for (const parcel::scene::SceneEntityRecord& record : impl_->scene.entities) {
        if (record.parent.IsRoot() && record.id.value != 0) {
            return PersistentId(record.id.value);
        }
    }
    return PersistentId::invalid();
}

bool SceneLoader::decode(std::span<const std::byte> bytes, SceneData& out, std::string* error) {
    std::vector<std::byte> payload;
    std::vector<std::byte> metadata;
    if (!detail::unwrapScenePayload(bytes, payload, metadata, error)) {
        return false;
    }
    auto decoded = parcel::scene::DecodeScene(payload, parcel::scene::StandardComponentRegistry());
    if (!decoded) {
        return fail(error, decoded.GetError().ToString());
    }
    std::vector<ScenePrefabSourceRecord> prefabSources;
    std::vector<SceneVfxEmitterRecord> vfxEmitters;
    std::vector<SceneMaterialPropertyBlockRecord> materialPropertyBlocks;
    std::vector<SceneAnimationBlendTreeRecord> animationBlendTrees;
    std::vector<SceneAnimationGraphRecord> animationGraphs;
    std::vector<SceneAnimatorControllerRecord> animatorControllers;
    std::vector<SceneAnimationIKRecord> animationIKs;
    std::vector<SceneAnimationLODRecord> animationLODs;
    std::vector<SceneSpringBoneRecord> springBones;
    std::vector<SceneSoftBodyRecord> softBodies;
    std::vector<SceneDestructibleRecord> destructibles;
    std::vector<SceneVideoPlayerRecord> videoPlayers;
    std::vector<SceneTimelinePlayerConfigRecord> timelineConfigs;
    if (!detail::decodeSceneMetadata(metadata, prefabSources, vfxEmitters, materialPropertyBlocks,
                                     animationBlendTrees, animationGraphs, animatorControllers,
                                     animationIKs, animationLODs, springBones, softBodies,
                                     destructibles, videoPlayers, timelineConfigs, error)) {
        return false;
    }
    out.impl_->scene = std::move(decoded.Value());
    out.impl_->prefabSources = std::move(prefabSources);
    out.impl_->vfxEmitters = std::move(vfxEmitters);
    out.impl_->materialPropertyBlocks = std::move(materialPropertyBlocks);
    out.impl_->animationBlendTrees = std::move(animationBlendTrees);
    out.impl_->animationGraphs = std::move(animationGraphs);
    out.impl_->animatorControllers = std::move(animatorControllers);
    out.impl_->animationIKs = std::move(animationIKs);
    out.impl_->animationLODs = std::move(animationLODs);
    out.impl_->springBones = std::move(springBones);
    out.impl_->softBodies = std::move(softBodies);
    out.impl_->destructibles = std::move(destructibles);
    out.impl_->videoPlayers = std::move(videoPlayers);
    out.impl_->timelineConfigs = std::move(timelineConfigs);
    return true;
}

bool SceneLoader::load(const asset::AssetService& assets, asset::AssetHandle handle, SceneData& out,
                       std::string* error) {
    if (assets.assetKind(handle) != asset::AssetKind::Scene) {
        return fail(error, "asset handle does not reference a scene");
    }
    const auto* scene = static_cast<const parcel::assets::SceneAsset*>(assets.readyAsset(handle));
    if (scene == nullptr) {
        return fail(error, "scene asset is not ready");
    }
    out.impl_->scene = scene->scene;
    return true;
}

bool SceneLoader::applyMetadata(std::span<const std::byte> metadata, SceneData& out,
                                std::string* error) {
    std::vector<ScenePrefabSourceRecord> prefabSources;
    std::vector<SceneVfxEmitterRecord> vfxEmitters;
    std::vector<SceneMaterialPropertyBlockRecord> materialPropertyBlocks;
    std::vector<SceneAnimationBlendTreeRecord> animationBlendTrees;
    std::vector<SceneAnimationGraphRecord> animationGraphs;
    std::vector<SceneAnimatorControllerRecord> animatorControllers;
    std::vector<SceneAnimationIKRecord> animationIKs;
    std::vector<SceneAnimationLODRecord> animationLODs;
    std::vector<SceneSpringBoneRecord> springBones;
    std::vector<SceneSoftBodyRecord> softBodies;
    std::vector<SceneDestructibleRecord> destructibles;
    std::vector<SceneVideoPlayerRecord> videoPlayers;
    std::vector<SceneTimelinePlayerConfigRecord> timelineConfigs;
    if (!detail::decodeSceneMetadata(metadata, prefabSources, vfxEmitters, materialPropertyBlocks,
                                     animationBlendTrees, animationGraphs, animatorControllers,
                                     animationIKs, animationLODs, springBones, softBodies,
                                     destructibles, videoPlayers, timelineConfigs, error)) {
        return false;
    }
    out.impl_->prefabSources = std::move(prefabSources);
    out.impl_->vfxEmitters = std::move(vfxEmitters);
    out.impl_->materialPropertyBlocks = std::move(materialPropertyBlocks);
    out.impl_->animationBlendTrees = std::move(animationBlendTrees);
    out.impl_->animationGraphs = std::move(animationGraphs);
    out.impl_->animatorControllers = std::move(animatorControllers);
    out.impl_->animationIKs = std::move(animationIKs);
    out.impl_->animationLODs = std::move(animationLODs);
    out.impl_->springBones = std::move(springBones);
    out.impl_->softBodies = std::move(softBodies);
    out.impl_->destructibles = std::move(destructibles);
    out.impl_->videoPlayers = std::move(videoPlayers);
    out.impl_->timelineConfigs = std::move(timelineConfigs);
    return true;
}

bool SceneLoader::instantiate(const SceneData& scene, World& world, std::string* error,
                              SceneLoadStats* stats) {
    return instantiate(scene, world, SceneLoadOptions{}, error, stats);
}

bool SceneLoader::instantiate(const SceneData& scene, World& world, const SceneLoadOptions& options,
                              std::string* error, SceneLoadStats* stats) {
    SceneLoadStats localStats;
    if (!instantiateParsed(scene.impl_->scene, world, options, error,
                           stats != nullptr ? &localStats : nullptr)) {
        return false;
    }
    for (const ScenePrefabSourceRecord& record : scene.prefabSources()) {
        const PersistentId entityId = targetIdFor(options, record.entity.value);
        const entt::entity entity = entityId.valid() ? world.lookup(entityId) : entt::null;
        if (entity == entt::null) {
            return fail(error, "prefab source references missing entity " +
                                   std::to_string(record.entity.value));
        }
        world.registry().emplace_or_replace<PrefabSource>(
            entity, PrefabSource{record.guid, record.sourceId, record.root});
        ++localStats.components;
    }
    for (const SceneVfxEmitterRecord& record : scene.vfxEmitters()) {
        const PersistentId entityId = targetIdFor(options, record.entity.value);
        const entt::entity entity = entityId.valid() ? world.lookup(entityId) : entt::null;
        if (entity == entt::null) {
            return fail(error, "vfx emitter references missing entity " +
                                   std::to_string(record.entity.value));
        }
        world.registry().emplace_or_replace<vfx::VfxEmitter>(entity, record.emitter);
        ++localStats.components;
    }
    for (const SceneMaterialPropertyBlockRecord& record : scene.materialPropertyBlocks()) {
        const PersistentId entityId = targetIdFor(options, record.entity.value);
        const entt::entity entity = entityId.valid() ? world.lookup(entityId) : entt::null;
        if (entity == entt::null) {
            return fail(error, "material property block references missing entity " +
                                   std::to_string(record.entity.value));
        }
        world.registry().emplace_or_replace<MaterialPropertyBlock>(entity, record.block);
        ++localStats.components;
    }
    for (const SceneAnimationBlendTreeRecord& record : scene.animationBlendTrees()) {
        const PersistentId entityId = targetIdFor(options, record.entity.value);
        const entt::entity entity = entityId.valid() ? world.lookup(entityId) : entt::null;
        if (entity == entt::null) {
            return fail(error, "animation blend tree references missing entity " +
                                   std::to_string(record.entity.value));
        }
        world.registry().emplace_or_replace<AnimationBlendTree>(entity, record.blendTree);
        ++localStats.components;
    }
    for (const SceneAnimationGraphRecord& record : scene.animationGraphs()) {
        const PersistentId entityId = targetIdFor(options, record.entity.value);
        const entt::entity entity = entityId.valid() ? world.lookup(entityId) : entt::null;
        if (entity == entt::null) {
            return fail(error, "animation graph references missing entity " +
                                   std::to_string(record.entity.value));
        }
        world.registry().emplace_or_replace<AnimationGraph>(entity, record.graph);
        ++localStats.components;
    }
    for (const SceneAnimatorControllerRecord& record : scene.animatorControllers()) {
        const PersistentId entityId = targetIdFor(options, record.entity.value);
        const entt::entity entity = entityId.valid() ? world.lookup(entityId) : entt::null;
        if (entity == entt::null) {
            return fail(error, "animator controller references missing entity " +
                                   std::to_string(record.entity.value));
        }
        world.registry().emplace_or_replace<AnimatorController>(entity, record.controller);
        ++localStats.components;
    }
    for (const SceneAnimationIKRecord& record : scene.animationIKs()) {
        const PersistentId entityId = targetIdFor(options, record.entity.value);
        const entt::entity entity = entityId.valid() ? world.lookup(entityId) : entt::null;
        if (entity == entt::null) {
            return fail(error, "animation IK references missing entity " +
                                   std::to_string(record.entity.value));
        }
        const auto remapTarget = [&](AnimationIKTarget& target) {
            if (target.space == AnimationIKSpace::Entity && target.entity.valid()) {
                target.entity = targetIdFor(options, target.entity.value);
            }
        };
        if (record.hasRig) {
            world.registry().emplace_or_replace<AnimationRig>(entity, record.rig);
            ++localStats.components;
        }
        if (record.hasFoot) {
            AnimationFootIK foot = record.foot;
            remapTarget(foot.left);
            remapTarget(foot.right);
            world.registry().emplace_or_replace<AnimationFootIK>(entity, std::move(foot));
            ++localStats.components;
        }
        if (record.hasHand) {
            AnimationHandIK hand = record.hand;
            remapTarget(hand.left);
            remapTarget(hand.right);
            world.registry().emplace_or_replace<AnimationHandIK>(entity, std::move(hand));
            ++localStats.components;
        }
        if (record.hasLookAt) {
            AnimationLookAtIK lookAt = record.lookAt;
            remapTarget(lookAt.target);
            world.registry().emplace_or_replace<AnimationLookAtIK>(entity, std::move(lookAt));
            ++localStats.components;
        }
    }
    for (const SceneAnimationLODRecord& record : scene.animationLODs()) {
        const PersistentId entityId = targetIdFor(options, record.entity.value);
        const entt::entity entity = entityId.valid() ? world.lookup(entityId) : entt::null;
        if (entity == entt::null) {
            return fail(error, "animation LOD references missing entity " +
                                   std::to_string(record.entity.value));
        }
        world.registry().emplace_or_replace<AnimationLOD>(entity, record.lod);
        ++localStats.components;
    }
    for (const SceneSpringBoneRecord& record : scene.springBones()) {
        const PersistentId entityId = targetIdFor(options, record.entity.value);
        const entt::entity entity = entityId.valid() ? world.lookup(entityId) : entt::null;
        if (entity == entt::null) {
            return fail(error, "spring bone references missing entity " +
                                   std::to_string(record.entity.value));
        }
        SpringBone springBone = record.springBone;
        for (PersistentId& joint : springBone.joints) {
            if (joint.valid()) {
                joint = targetIdFor(options, joint.value);
            }
        }
        for (SpringBoneCollider& collider : springBone.colliders) {
            if (collider.entity.valid()) {
                collider.entity = targetIdFor(options, collider.entity.value);
            }
        }
        world.registry().emplace_or_replace<SpringBone>(entity, std::move(springBone));
        ++localStats.components;
    }
    for (const SceneSoftBodyRecord& record : scene.softBodies()) {
        const PersistentId entityId = targetIdFor(options, record.entity.value);
        const entt::entity entity = entityId.valid() ? world.lookup(entityId) : entt::null;
        if (entity == entt::null) {
            return fail(error, "soft body references missing entity " +
                                   std::to_string(record.entity.value));
        }
        world.registry().emplace_or_replace<SoftBody>(entity, record.softBody);
        ++localStats.components;
    }
    for (const SceneDestructibleRecord& record : scene.destructibles()) {
        const PersistentId entityId = targetIdFor(options, record.entity.value);
        const entt::entity entity = entityId.valid() ? world.lookup(entityId) : entt::null;
        if (entity == entt::null) {
            return fail(error, "destructible references missing entity " +
                                   std::to_string(record.entity.value));
        }
        Destructible destructible = record.destructible;
        for (PersistentId& part : destructible.detachableParts) {
            if (part.valid()) {
                part = targetIdFor(options, part.value);
            }
        }
        world.registry().emplace_or_replace<Destructible>(entity, std::move(destructible));
        ++localStats.components;
    }
    for (const SceneVideoPlayerRecord& record : scene.videoPlayers()) {
        const PersistentId entityId = targetIdFor(options, record.entity.value);
        const entt::entity entity = entityId.valid() ? world.lookup(entityId) : entt::null;
        if (entity == entt::null) {
            return fail(error, "video player references missing entity " +
                                   std::to_string(record.entity.value));
        }
        VideoPlayer player = record.player;
        player.restartRequested = false;
        player.seekRequested = false;
        player.seekTime = 0.0;
        world.registry().emplace_or_replace<VideoPlayer>(entity, std::move(player));
        ++localStats.components;
    }
    for (const SceneTimelinePlayerConfigRecord& record : scene.timelinePlayerConfigs()) {
        const PersistentId entityId = targetIdFor(options, record.entity.value);
        const entt::entity entity = entityId.valid() ? world.lookup(entityId) : entt::null;
        if (entity == entt::null) {
            return fail(error, "timeline player config references missing entity " +
                                   std::to_string(record.entity.value));
        }
        TimelinePlayerConfig config = record.config;
        for (PersistentId& binding : config.bindings) {
            if (binding.valid()) {
                binding = targetIdFor(options, binding.value);
            }
        }
        world.registry().emplace_or_replace<TimelinePlayerConfig>(entity, std::move(config));
        ++localStats.components;
    }
    if (stats != nullptr) {
        *stats = localStats;
    }
    return true;
}

bool SceneLoader::instantiateDeferred(const SceneData& scene, World& world, CommandBuffer& commands,
                                      std::string* error, SceneLoadStats* stats,
                                      std::vector<PersistentId>* createdEntities) {
    return instantiateDeferred(scene, world, commands, SceneLoadOptions{}, error, stats,
                               createdEntities);
}

bool SceneLoader::instantiateDeferred(const SceneData& scene, World& world, CommandBuffer& commands,
                                      const SceneLoadOptions& options, std::string* error,
                                      SceneLoadStats* stats,
                                      std::vector<PersistentId>* createdEntities) {
    if (createdEntities != nullptr) {
        createdEntities->clear();
    }
    if (&commands != &world.commands()) {
        return fail(error, "scene commands must belong to the target world");
    }
    SceneDeferredCommit batch;
    if (!beginDeferred(scene, options, batch, error)) {
        return false;
    }
    if (!batch.commit(world, commands, 0, 0.0, createdEntities, error)) {
        return false;
    }
    if (stats != nullptr) {
        *stats = batch.stats();
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}
} // namespace hbn::scene

#else

namespace hbn::scene {

struct SceneData::Impl {
    std::vector<ScenePrefabSourceRecord> prefabSources;
    std::vector<SceneVfxEmitterRecord> vfxEmitters;
    std::vector<SceneMaterialPropertyBlockRecord> materialPropertyBlocks;
    std::vector<SceneAnimationBlendTreeRecord> animationBlendTrees;
    std::vector<SceneAnimationGraphRecord> animationGraphs;
    std::vector<SceneAnimatorControllerRecord> animatorControllers;
    std::vector<SceneAnimationIKRecord> animationIKs;
    std::vector<SceneAnimationLODRecord> animationLODs;
    std::vector<SceneSpringBoneRecord> springBones;
    std::vector<SceneSoftBodyRecord> softBodies;
    std::vector<SceneDestructibleRecord> destructibles;
    std::vector<SceneVideoPlayerRecord> videoPlayers;
    std::vector<SceneTimelinePlayerConfigRecord> timelineConfigs;
};

SceneData::SceneData() : impl_(std::make_unique<Impl>()) {}
SceneData::~SceneData() = default;
SceneData::SceneData(SceneData&&) noexcept = default;
SceneData& SceneData::operator=(SceneData&&) noexcept = default;

void* SceneData::nativeScene() noexcept { return nullptr; }
const void* SceneData::nativeScene() const noexcept { return nullptr; }

SceneSettingsReferences SceneData::settings() const noexcept { return {}; }
std::size_t SceneData::entityCount() const noexcept { return 0; }
std::span<const ScenePrefabSourceRecord> SceneData::prefabSources() const noexcept {
    return impl_->prefabSources;
}

void SceneData::setPrefabSources(std::vector<ScenePrefabSourceRecord> sources) {
    impl_->prefabSources = std::move(sources);
}

std::span<const SceneVfxEmitterRecord> SceneData::vfxEmitters() const noexcept {
    return impl_->vfxEmitters;
}

void SceneData::setVfxEmitters(std::vector<SceneVfxEmitterRecord> emitters) {
    impl_->vfxEmitters = std::move(emitters);
}

std::span<const SceneMaterialPropertyBlockRecord>
SceneData::materialPropertyBlocks() const noexcept {
    return impl_->materialPropertyBlocks;
}

void SceneData::setMaterialPropertyBlocks(std::vector<SceneMaterialPropertyBlockRecord> blocks) {
    impl_->materialPropertyBlocks = std::move(blocks);
}

std::span<const SceneAnimationBlendTreeRecord> SceneData::animationBlendTrees() const noexcept {
    return impl_->animationBlendTrees;
}

void SceneData::setAnimationBlendTrees(std::vector<SceneAnimationBlendTreeRecord> blendTrees) {
    impl_->animationBlendTrees = std::move(blendTrees);
}

std::span<const SceneAnimationGraphRecord> SceneData::animationGraphs() const noexcept {
    return impl_->animationGraphs;
}

void SceneData::setAnimationGraphs(std::vector<SceneAnimationGraphRecord> graphs) {
    impl_->animationGraphs = std::move(graphs);
}

std::span<const SceneAnimatorControllerRecord> SceneData::animatorControllers() const noexcept {
    return impl_->animatorControllers;
}

void SceneData::setAnimatorControllers(std::vector<SceneAnimatorControllerRecord> controllers) {
    impl_->animatorControllers = std::move(controllers);
}

std::span<const SceneAnimationIKRecord> SceneData::animationIKs() const noexcept {
    return impl_->animationIKs;
}

void SceneData::setAnimationIKs(std::vector<SceneAnimationIKRecord> iks) {
    impl_->animationIKs = std::move(iks);
}

std::span<const SceneAnimationLODRecord> SceneData::animationLODs() const noexcept {
    return impl_->animationLODs;
}

void SceneData::setAnimationLODs(std::vector<SceneAnimationLODRecord> lods) {
    impl_->animationLODs = std::move(lods);
}

std::span<const SceneSpringBoneRecord> SceneData::springBones() const noexcept {
    return impl_->springBones;
}

void SceneData::setSpringBones(std::vector<SceneSpringBoneRecord> springBones) {
    impl_->springBones = std::move(springBones);
}

std::span<const SceneSoftBodyRecord> SceneData::softBodies() const noexcept {
    return impl_->softBodies;
}

void SceneData::setSoftBodies(std::vector<SceneSoftBodyRecord> softBodies) {
    impl_->softBodies = std::move(softBodies);
}

std::span<const SceneDestructibleRecord> SceneData::destructibles() const noexcept {
    return impl_->destructibles;
}

void SceneData::setDestructibles(std::vector<SceneDestructibleRecord> destructibles) {
    impl_->destructibles = std::move(destructibles);
}

std::span<const SceneVideoPlayerRecord> SceneData::videoPlayers() const noexcept {
    return impl_->videoPlayers;
}

void SceneData::setVideoPlayers(std::vector<SceneVideoPlayerRecord> players) {
    impl_->videoPlayers = std::move(players);
}

std::span<const SceneTimelinePlayerConfigRecord> SceneData::timelinePlayerConfigs() const noexcept {
    return impl_->timelineConfigs;
}

void SceneData::setTimelinePlayerConfigs(std::vector<SceneTimelinePlayerConfigRecord> configs) {
    impl_->timelineConfigs = std::move(configs);
}

PersistentId SceneData::rootEntity() const noexcept { return PersistentId::invalid(); }

bool SceneLoader::decode(std::span<const std::byte>, SceneData&, std::string* error) {
    if (error != nullptr) {
        *error = "Parcel scene runtime is unavailable";
    }
    return false;
}

bool SceneLoader::load(const asset::AssetService&, asset::AssetHandle, SceneData&,
                       std::string* error) {
    if (error != nullptr) {
        *error = "Parcel scene runtime is unavailable";
    }
    return false;
}

bool SceneLoader::instantiate(const SceneData&, World&, std::string* error, SceneLoadStats* stats) {
    if (error != nullptr) {
        *error = "Parcel scene runtime is unavailable";
    }
    if (stats != nullptr) {
        *stats = {};
    }
    return false;
}

bool SceneLoader::instantiate(const SceneData&, World&, const SceneLoadOptions&, std::string* error,
                              SceneLoadStats* stats) {
    if (error != nullptr) {
        *error = "Parcel scene runtime is unavailable";
    }
    if (stats != nullptr) {
        *stats = {};
    }
    return false;
}

bool SceneLoader::instantiateDeferred(const SceneData&, World&, CommandBuffer&, std::string* error,
                                      SceneLoadStats* stats,
                                      std::vector<PersistentId>* createdEntities) {
    if (error != nullptr) {
        *error = "Parcel scene runtime is unavailable";
    }
    if (stats != nullptr) {
        *stats = {};
    }
    if (createdEntities != nullptr) {
        createdEntities->clear();
    }
    return false;
}

bool SceneLoader::instantiateDeferred(const SceneData&, World&, CommandBuffer&,
                                      const SceneLoadOptions&, std::string* error,
                                      SceneLoadStats* stats,
                                      std::vector<PersistentId>* createdEntities) {
    if (error != nullptr) {
        *error = "Parcel scene runtime is unavailable";
    }
    if (stats != nullptr) {
        *stats = {};
    }
    if (createdEntities != nullptr) {
        createdEntities->clear();
    }
    return false;
}

struct SceneDeferredCommit::Impl {};

SceneDeferredCommit::SceneDeferredCommit() : impl_(std::make_unique<Impl>()) {}
SceneDeferredCommit::~SceneDeferredCommit() = default;
SceneDeferredCommit::SceneDeferredCommit(SceneDeferredCommit&&) noexcept = default;
SceneDeferredCommit& SceneDeferredCommit::operator=(SceneDeferredCommit&&) noexcept = default;

std::size_t SceneDeferredCommit::entityCount() const noexcept { return 0; }
std::size_t SceneDeferredCommit::remaining() const noexcept { return 0; }
bool SceneDeferredCommit::complete() const noexcept { return false; }
SceneLoadStats SceneDeferredCommit::stats() const noexcept { return {}; }

bool SceneDeferredCommit::commit(World&, CommandBuffer&, std::uint32_t, double,
                                 std::vector<PersistentId>* createdEntities, std::string* error) {
    if (error != nullptr) {
        *error = "Parcel scene runtime is unavailable";
    }
    if (createdEntities != nullptr) {
        createdEntities->clear();
    }
    return false;
}

bool SceneLoader::beginDeferred(const SceneData&, const SceneLoadOptions&, SceneDeferredCommit&,
                                std::string* error) {
    if (error != nullptr) {
        *error = "Parcel scene runtime is unavailable";
    }
    return false;
}

} // namespace hbn::scene

#endif
