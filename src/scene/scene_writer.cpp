#include <hbn/scene/scene_writer.hpp>

#include "audio_metadata.hpp"
#include "scene_format.hpp"

#include <hbn/core/cell_id.hpp>
#include <hbn/platform/file_system.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(HBN_HAS_PARCEL)
#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/scene_asset.hpp>
#include <parcel/assets/serializers.hpp>
#include <parcel/scene/component_codec.hpp>
#include <parcel/scene/scene_data.hpp>
#endif

namespace hbn::scene {

namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

#if defined(HBN_HAS_PARCEL)

parcel::Vec2 toParcel(const Vec2& value) { return parcel::Vec2{value.x, value.y}; }
parcel::Vec3 toParcel(const Vec3& value) { return parcel::Vec3{value.x, value.y, value.z}; }
parcel::Vec4 toParcel(const Vec4& value) {
    return parcel::Vec4{value.x, value.y, value.z, value.w};
}
parcel::Quat toParcel(const Quat& value) {
    return parcel::Quat{value.x, value.y, value.z, value.w};
}

parcel::Mat4 toParcel(const Mat4& value) {
    parcel::Mat4 result{};
    for (std::size_t index = 0; index < value.values.size(); ++index) {
        result.m[index] = value.values[index];
    }
    return result;
}

parcel::core::AssetGuid toParcel(const asset::AssetGuid& value) {
    parcel::core::AssetGuid result;
    std::copy(value.bytes.begin(), value.bytes.end(), result.bytes.begin());
    return result;
}

parcel::scene::CameraComponent::Projection toParcel(CameraProjection value) {
    return value == CameraProjection::Orthographic
               ? parcel::scene::CameraComponent::Projection::Orthographic
               : parcel::scene::CameraComponent::Projection::Perspective;
}

parcel::scene::LightType toParcel(LightType value) {
    switch (value) {
    case LightType::Directional:
        return parcel::scene::LightType::Directional;
    case LightType::Point:
        return parcel::scene::LightType::Point;
    case LightType::Spot:
        return parcel::scene::LightType::Spot;
    case LightType::Area:
        return parcel::scene::LightType::Area;
    }
    return parcel::scene::LightType::Point;
}

parcel::scene::LightCookieMode toParcel(LightCookieMode value) {
    switch (value) {
    case LightCookieMode::None:
        return parcel::scene::LightCookieMode::None;
    case LightCookieMode::Clamp:
        return parcel::scene::LightCookieMode::Clamp;
    case LightCookieMode::Repeat:
        return parcel::scene::LightCookieMode::Repeat;
    }
    return parcel::scene::LightCookieMode::None;
}

parcel::scene::LightCookieType toParcel(LightCookieType value) {
    switch (value) {
    case LightCookieType::None:
        return parcel::scene::LightCookieType::None;
    case LightCookieType::Spot2D:
        return parcel::scene::LightCookieType::Spot2D;
    case LightCookieType::PointOctahedral:
        return parcel::scene::LightCookieType::PointOctahedral;
    }
    return parcel::scene::LightCookieType::None;
}

parcel::scene::LightAreaShape toParcel(LightAreaShape value) {
    switch (value) {
    case LightAreaShape::Rectangle:
        return parcel::scene::LightAreaShape::Rectangle;
    case LightAreaShape::Tube:
        return parcel::scene::LightAreaShape::Tube;
    case LightAreaShape::Disc:
        return parcel::scene::LightAreaShape::Disc;
    }
    return parcel::scene::LightAreaShape::Rectangle;
}

parcel::scene::ShadowUpdateMode toParcel(ShadowUpdateMode value) {
    switch (value) {
    case ShadowUpdateMode::EveryFrame:
        return parcel::scene::ShadowUpdateMode::EveryFrame;
    case ShadowUpdateMode::OnEnable:
        return parcel::scene::ShadowUpdateMode::OnEnable;
    case ShadowUpdateMode::OnDemand:
        return parcel::scene::ShadowUpdateMode::OnDemand;
    }
    return parcel::scene::ShadowUpdateMode::EveryFrame;
}

parcel::scene::LocalFogShape toParcel(LocalFogShape value) {
    return value == LocalFogShape::Sphere ? parcel::scene::LocalFogShape::Sphere
                                          : parcel::scene::LocalFogShape::Box;
}

parcel::scene::LocalFogFalloff toParcel(LocalFogFalloff value) {
    return value == LocalFogFalloff::Exponential ? parcel::scene::LocalFogFalloff::Exponential
                                                 : parcel::scene::LocalFogFalloff::Linear;
}

parcel::scene::LocalFogMaskPlane toParcel(LocalFogMaskPlane value) {
    switch (value) {
    case LocalFogMaskPlane::XY:
        return parcel::scene::LocalFogMaskPlane::XY;
    case LocalFogMaskPlane::XZ:
        return parcel::scene::LocalFogMaskPlane::XZ;
    case LocalFogMaskPlane::YZ:
        return parcel::scene::LocalFogMaskPlane::YZ;
    }
    return parcel::scene::LocalFogMaskPlane::XZ;
}

parcel::scene::AudioRolloffMode toParcel(AudioRolloffMode value) {
    return value == AudioRolloffMode::Linear ? parcel::scene::AudioRolloffMode::Linear
                                             : parcel::scene::AudioRolloffMode::Logarithmic;
}

parcel::scene::MotionType toParcel(MotionType value) {
    switch (value) {
    case MotionType::Static:
        return parcel::scene::MotionType::Static;
    case MotionType::Kinematic:
        return parcel::scene::MotionType::Kinematic;
    case MotionType::Dynamic:
        return parcel::scene::MotionType::Dynamic;
    }
    return parcel::scene::MotionType::Dynamic;
}

parcel::scene::RigidBodyInterpolation toParcel(RigidBodyInterpolation value) {
    switch (value) {
    case RigidBodyInterpolation::None:
        return parcel::scene::RigidBodyInterpolation::None;
    case RigidBodyInterpolation::Interpolate:
        return parcel::scene::RigidBodyInterpolation::Interpolate;
    case RigidBodyInterpolation::Extrapolate:
        return parcel::scene::RigidBodyInterpolation::Extrapolate;
    }
    return parcel::scene::RigidBodyInterpolation::None;
}

parcel::scene::ColliderShape toParcel(ColliderShape value) {
    switch (value) {
    case ColliderShape::Box:
        return parcel::scene::ColliderShape::Box;
    case ColliderShape::Sphere:
        return parcel::scene::ColliderShape::Sphere;
    case ColliderShape::Capsule:
        return parcel::scene::ColliderShape::Capsule;
    case ColliderShape::Mesh:
        return parcel::scene::ColliderShape::Mesh;
    case ColliderShape::ConvexHull:
        return parcel::scene::ColliderShape::ConvexHull;
    }
    return parcel::scene::ColliderShape::Box;
}

parcel::scene::CompoundPartShape toParcel(CompoundPartShape value) {
    switch (value) {
    case CompoundPartShape::Box:
        return parcel::scene::CompoundPartShape::Box;
    case CompoundPartShape::Sphere:
        return parcel::scene::CompoundPartShape::Sphere;
    case CompoundPartShape::Capsule:
        return parcel::scene::CompoundPartShape::Capsule;
    case CompoundPartShape::ConvexHull:
        return parcel::scene::CompoundPartShape::ConvexHull;
    }
    return parcel::scene::CompoundPartShape::Box;
}

parcel::scene::JointKind toParcel(JointKind value) {
    switch (value) {
    case JointKind::Fixed:
        return parcel::scene::JointKind::Fixed;
    case JointKind::Hinge:
        return parcel::scene::JointKind::Hinge;
    case JointKind::Distance:
        return parcel::scene::JointKind::Distance;
    }
    return parcel::scene::JointKind::Fixed;
}

parcel::scene::Collider2DShape toParcel(Collider2DShape value) {
    switch (value) {
    case Collider2DShape::Box:
        return parcel::scene::Collider2DShape::Box;
    case Collider2DShape::Circle:
        return parcel::scene::Collider2DShape::Circle;
    case Collider2DShape::Capsule:
        return parcel::scene::Collider2DShape::Capsule;
    case Collider2DShape::Polygon:
        return parcel::scene::Collider2DShape::Polygon;
    case Collider2DShape::Edge:
        return parcel::scene::Collider2DShape::Edge;
    case Collider2DShape::Sprite:
        return parcel::scene::Collider2DShape::Sprite;
    }
    return parcel::scene::Collider2DShape::Box;
}

parcel::scene::Joint2DKind toParcel(Joint2DKind value) {
    switch (value) {
    case Joint2DKind::Distance:
        return parcel::scene::Joint2DKind::Distance;
    case Joint2DKind::Revolute:
        return parcel::scene::Joint2DKind::Revolute;
    case Joint2DKind::Prismatic:
        return parcel::scene::Joint2DKind::Prismatic;
    case Joint2DKind::Weld:
        return parcel::scene::Joint2DKind::Weld;
    case Joint2DKind::Wheel:
        return parcel::scene::Joint2DKind::Wheel;
    }
    return parcel::scene::Joint2DKind::Distance;
}

parcel::scene::ScriptLanguage toParcel(ScriptLanguage value) {
    switch (value) {
    case ScriptLanguage::CSharp:
        return parcel::scene::ScriptLanguage::CSharp;
    case ScriptLanguage::Lua:
        return parcel::scene::ScriptLanguage::Lua;
    case ScriptLanguage::Native:
        return parcel::scene::ScriptLanguage::Native;
    }
    return parcel::scene::ScriptLanguage::CSharp;
}

parcel::scene::PropertyType toParcel(ScriptPropertyType value) {
    switch (value) {
    case ScriptPropertyType::Bool:
        return parcel::scene::PropertyType::Bool;
    case ScriptPropertyType::Int:
        return parcel::scene::PropertyType::Int;
    case ScriptPropertyType::Float:
        return parcel::scene::PropertyType::Float;
    case ScriptPropertyType::String:
        return parcel::scene::PropertyType::String;
    case ScriptPropertyType::Vec2:
        return parcel::scene::PropertyType::Vec2;
    case ScriptPropertyType::Vec3:
        return parcel::scene::PropertyType::Vec3;
    case ScriptPropertyType::Vec4:
        return parcel::scene::PropertyType::Vec4;
    case ScriptPropertyType::Guid:
        return parcel::scene::PropertyType::Guid;
    }
    return parcel::scene::PropertyType::Bool;
}

parcel::scene::CameraComponent toParcel(const Camera& source) {
    parcel::scene::CameraComponent result;
    result.projection = toParcel(source.projection);
    result.yfov = source.yfov;
    result.aspect = source.aspect;
    result.near_clip = source.nearClip;
    result.far_clip = source.farClip;
    result.xmag = source.xmag;
    result.ymag = source.ymag;
    result.clear_color = toParcel(source.clearColor);
    result.culling_mask = source.cullingMask;
    result.priority = source.priority;
    return result;
}

parcel::scene::LightComponent toParcel(const Light& source) {
    parcel::scene::LightComponent result;
    result.type = toParcel(source.type);
    result.color = toParcel(source.color);
    result.intensity = source.intensity;
    result.range = source.range;
    result.inner_cone_angle = source.innerConeAngle;
    result.outer_cone_angle = source.outerConeAngle;
    result.area_shape = toParcel(source.areaShape);
    result.area_width = source.areaWidth;
    result.area_height = source.areaHeight;
    result.area_shadow_cone = source.areaShadowCone;
    result.cast_shadows = source.castShadows;
    result.shadow_configured = source.shadowConfigured;
    result.light_layer_mask = source.lightLayerMask;
    result.cookie_mode = toParcel(source.cookieMode);
    result.cookie_type = toParcel(source.cookieType);
    result.cookie_scale = toParcel(source.cookieScale);
    result.cookie_offset = toParcel(source.cookieOffset);
    result.cookie = toParcel(source.cookie);
    result.ies = toParcel(source.ies);
    result.has_ies = source.hasIes;
    result.ies_cut = source.iesCut;
    result.shadow.dimmer = source.shadow.dimmer;
    result.shadow.fade_distance = source.shadow.fadeDistance;
    result.shadow.near_plane = source.shadow.nearPlane;
    result.shadow.resolution = source.shadow.resolution;
    result.shadow.tint = toParcel(source.shadow.tint);
    result.shadow.penumbra_tint = source.shadow.penumbraTint;
    result.shadow.update_mode = toParcel(source.shadow.updateMode);
    result.shadow.contact_shadows = source.shadow.contactShadows;
    result.shadow.softness = source.shadow.softness;
    result.shadow.blocker_samples = source.shadow.blockerSamples;
    result.shadow.filter_samples = source.shadow.filterSamples;
    return result;
}

parcel::scene::MeshRendererComponent toParcel(const MeshRenderer& source) {
    parcel::scene::MeshRendererComponent result;
    result.mesh = toParcel(source.mesh);
    result.materials.reserve(source.materials.size());
    for (const asset::AssetGuid& guid : source.materials) {
        result.materials.push_back(toParcel(guid));
    }
    result.submesh_materials = source.submeshMaterials;
    result.cast_shadows = source.castShadows;
    result.receive_shadows = source.receiveShadows;
    result.sorting_layer = source.sortingLayer;
    result.sorting_order = source.sortingOrder;
    result.renderer_priority = source.rendererPriority;
    result.light_layer_mask = source.lightLayerMask;
    result.decal_layer_mask = source.decalLayerMask;
    result.lightmap_atlas = toParcel(source.lightmapAtlas);
    result.lightmap_st = toParcel(source.lightmapSt);
    result.lightmap_size = toParcel(source.lightmapSize);
    return result;
}

parcel::scene::SpriteRendererComponent toParcel(const SpriteRenderer& source) {
    parcel::scene::SpriteRendererComponent result;
    result.sprite = toParcel(source.sprite);
    result.color = toParcel(source.color);
    result.flip_x = source.flipX;
    result.flip_y = source.flipY;
    result.alpha_clip = source.alphaClip;
    result.alpha_cutoff = source.alphaCutoff;
    result.sorting_layer = source.sortingLayer;
    result.sorting_order = source.sortingOrder;
    result.renderer_priority = source.rendererPriority;
    result.light_layer_mask = source.lightLayerMask;
    result.cast_shadows = source.castShadows;
    result.receive_shadows = source.receiveShadows;
    result.size = toParcel(source.size);
    result.draw_mode = static_cast<parcel::scene::SpriteDrawMode>(source.drawMode);
    result.tile_mode = static_cast<parcel::scene::SpriteTileMode>(source.tileMode);
    result.sort_point = static_cast<parcel::scene::SpriteSortPoint>(source.sortPoint);
    result.mask_interaction =
        static_cast<parcel::scene::SpriteMaskInteraction>(source.maskInteraction);
    return result;
}

parcel::scene::PlanarLightStyle toParcel(const PlanarLightStyle& source) {
    parcel::scene::PlanarLightStyle result;
    result.enabled = source.enabled;
    result.blend_mode = static_cast<parcel::scene::PlanarLightBlendMode>(source.blendMode);
    result.mask_channel = static_cast<parcel::scene::PlanarLightMaskChannel>(source.maskChannel);
    return result;
}

parcel::scene::PlanarLightComponent toParcel(const PlanarLight& source) {
    parcel::scene::PlanarLightComponent result;
    result.shape = static_cast<parcel::scene::PlanarLightShape>(source.shape);
    result.color = toParcel(source.color);
    result.intensity = source.intensity;
    result.falloff_intensity = source.falloffIntensity;
    result.falloff_distance = source.falloffDistance;
    result.point_inner_radius = source.pointInnerRadius;
    result.point_outer_radius = source.pointOuterRadius;
    result.point_inner_angle = source.pointInnerAngle;
    result.point_outer_angle = source.pointOuterAngle;
    result.shape_path.reserve(source.shapePath.size());
    for (const Vec2& point : source.shapePath) {
        result.shape_path.push_back(toParcel(point));
    }
    result.cookie = toParcel(source.cookie);
    result.blend_style = source.blendStyle;
    result.light_order = source.lightOrder;
    result.overlap_operation =
        static_cast<parcel::scene::PlanarLightOverlapOperation>(source.overlapOperation);
    result.use_normal_map = source.useNormalMap;
    result.normal_map_distance = source.normalMapDistance;
    result.shadows_enabled = source.shadowsEnabled;
    result.shadow_intensity = source.shadowIntensity;
    result.shadow_softness = source.shadowSoftness;
    result.shadow_softness_falloff = source.shadowSoftnessFalloff;
    result.volumetric_enabled = source.volumetricEnabled;
    result.volume_intensity = source.volumeIntensity;
    result.volumetric_shadows = source.volumetricShadows;
    result.shadow_volume_intensity = source.shadowVolumeIntensity;
    const std::size_t targetCount = std::min(
        static_cast<std::size_t>(source.targetSortingLayerCount), kMaxPlanarTargetSortingLayers);
    result.target_sorting_layers.assign(source.targetSortingLayers.begin(),
                                        source.targetSortingLayers.begin() + targetCount);
    result.light_layer_mask = source.lightLayerMask;
    result.enabled = source.enabled;
    return result;
}

parcel::scene::PlanarShadowCasterComponent toParcel(const PlanarShadowCaster& source) {
    parcel::scene::PlanarShadowCasterComponent result;
    result.sprite = toParcel(source.sprite);
    result.shape_path.reserve(source.shapePath.size());
    for (const Vec2& point : source.shapePath) {
        result.shape_path.push_back(toParcel(point));
    }
    result.alpha_cutoff = source.alphaCutoff;
    result.casts_shadows = source.castsShadows;
    result.self_shadows = source.selfShadows;
    const std::size_t targetCount = std::min(
        static_cast<std::size_t>(source.targetSortingLayerCount), kMaxPlanarTargetSortingLayers);
    result.target_sorting_layers.assign(source.targetSortingLayers.begin(),
                                        source.targetSortingLayers.begin() + targetCount);
    result.light_layer_mask = source.lightLayerMask;
    result.enabled = source.enabled;
    return result;
}

parcel::scene::PlanarLightSettingsComponent toParcel(const PlanarLightSettings& source) {
    parcel::scene::PlanarLightSettingsComponent result;
    for (std::size_t index = 0; index < result.styles.size(); ++index) {
        result.styles[index] = toParcel(source.styles[index]);
    }
    return result;
}

bool validatePlanarLimits(const PlanarLight& source, std::string* error) {
    if (source.shapePath.size() > kMaxPlanarShapePoints) {
        return fail(error, "PlanarLight shape path exceeds 256 points");
    }
    if (source.targetSortingLayerCount > kMaxPlanarTargetSortingLayers) {
        return fail(error, "PlanarLight target sorting layer count exceeds 16");
    }
    return true;
}

bool validatePlanarLimits(const PlanarShadowCaster& source, std::string* error) {
    if (source.shapePath.size() > kMaxPlanarShapePoints) {
        return fail(error, "PlanarShadowCaster shape path exceeds 256 points");
    }
    if (source.targetSortingLayerCount > kMaxPlanarTargetSortingLayers) {
        return fail(error, "PlanarShadowCaster target sorting layer count exceeds 16");
    }
    return true;
}

parcel::scene::SpriteMaskComponent toParcel(const SpriteMask& source) {
    parcel::scene::SpriteMaskComponent result;
    result.sprite = toParcel(source.sprite);
    result.alpha_cutoff = source.alphaCutoff;
    result.front_range = source.frontRange;
    result.back_range = source.backRange;
    result.enabled = source.enabled;
    return result;
}

parcel::scene::DecalComponent toParcel(const Decal& source) {
    parcel::scene::DecalComponent result;
    result.albedo = toParcel(source.albedo);
    result.normal = toParcel(source.normal);
    result.mask = toParcel(source.mask);
    result.position = toParcel(source.position);
    result.rotation = toParcel(source.rotation);
    result.size = toParcel(source.size);
    result.base_color = toParcel(source.baseColor);
    result.opacity = source.opacity;
    result.angle_fade = source.angleFade;
    result.normal_blend = source.normalBlend;
    result.metallic = source.metallic;
    result.ambient_occlusion = source.ambientOcclusion;
    result.roughness = source.roughness;
    result.layer_mask = source.layerMask;
    result.channel_mask = source.channelMask;
    result.enabled = source.enabled;
    return result;
}

parcel::scene::ReflectionProbeComponent toParcel(const ReflectionProbe& source) {
    parcel::scene::ReflectionProbeComponent result;
    result.image = toParcel(source.image);
    result.position = toParcel(source.position);
    result.rotation = toParcel(source.rotation);
    result.box_extents = toParcel(source.boxExtents);
    result.blend_distance = source.blendDistance;
    result.intensity = source.intensity;
    result.enabled = source.enabled;
    return result;
}

parcel::scene::LocalFogVolumeComponent toParcel(const LocalFogVolume& source) {
    parcel::scene::LocalFogVolumeComponent result;
    result.enabled = source.enabled;
    result.shape = toParcel(source.shape);
    result.center = toParcel(source.center);
    result.rotation = toParcel(source.rotation);
    result.size = toParcel(source.size);
    result.albedo = toParcel(source.albedo);
    result.mean_free_path = source.meanFreePath;
    result.anisotropy = source.anisotropy;
    result.positive_fade = toParcel(source.positiveFade);
    result.negative_fade = toParcel(source.negativeFade);
    result.invert_fade = source.invertFade;
    result.falloff = toParcel(source.falloff);
    result.distance_fade_start = source.distanceFadeStart;
    result.distance_fade_end = source.distanceFadeEnd;
    result.mask = toParcel(source.mask);
    result.mask_tiling = toParcel(source.maskTiling);
    result.mask_scroll = toParcel(source.maskScroll);
    result.mask_plane = toParcel(source.maskPlane);
    result.mask_intensity = source.maskIntensity;
    result.mask_invert = source.maskInvert;
    return result;
}

parcel::scene::AudioSourceComponent toParcel(const AudioSource& source) {
    parcel::scene::AudioSourceComponent result;
    result.clip = toParcel(source.clip);
    result.volume = source.volume;
    result.pitch = source.pitch;
    result.loop = source.loop;
    result.play_on_awake = source.playOnAwake;
    result.spatial = source.spatial;
    result.min_distance = source.minDistance;
    result.max_distance = source.maxDistance;
    result.rolloff = toParcel(source.rolloff);
    return result;
}

parcel::scene::AudioBus toParcel(const AudioBus value) {
    switch (value) {
    case AudioBus::Master:
        return parcel::scene::AudioBus::Master;
    case AudioBus::Music:
        return parcel::scene::AudioBus::Music;
    case AudioBus::Sfx:
        return parcel::scene::AudioBus::Sfx;
    case AudioBus::Voice:
        return parcel::scene::AudioBus::Voice;
    }
    return parcel::scene::AudioBus::Sfx;
}

parcel::scene::AudioReverbPreset toParcel(const AudioReverbPreset value) {
    switch (value) {
    case AudioReverbPreset::Off:
        return parcel::scene::AudioReverbPreset::Off;
    case AudioReverbPreset::Generic:
        return parcel::scene::AudioReverbPreset::Generic;
    case AudioReverbPreset::Room:
        return parcel::scene::AudioReverbPreset::Room;
    case AudioReverbPreset::Hall:
        return parcel::scene::AudioReverbPreset::Hall;
    case AudioReverbPreset::Cave:
        return parcel::scene::AudioReverbPreset::Cave;
    case AudioReverbPreset::Outdoor:
        return parcel::scene::AudioReverbPreset::Outdoor;
    }
    return parcel::scene::AudioReverbPreset::Generic;
}

parcel::scene::AudioSourceMixComponent toParcelMix(const AudioSource& source) {
    parcel::scene::AudioSourceMixComponent result;
    result.bus = toParcel(source.bus);
    result.priority = source.priority;
    result.occlusion_enabled = source.occlusionEnabled;
    result.occlusion_gain = source.occlusionGain;
    result.occlusion_low_pass_gain = source.occlusionLowPassGain;
    result.occlusion_low_pass_gain_high_frequency = source.occlusionLowPassGainHighFrequency;
    return result;
}

parcel::scene::AudioReverbZoneComponent toParcel(const AudioReverbZone& zone) {
    parcel::scene::AudioReverbZoneComponent result;
    result.half_extents = toParcel(zone.halfExtents);
    result.preset = toParcel(zone.preset);
    result.priority = zone.priority;
    result.transition_seconds = zone.transitionSeconds;
    result.enabled = zone.enabled;
    return result;
}

parcel::scene::AudioListenerComponent toParcel(const AudioListener& source) {
    parcel::scene::AudioListenerComponent result;
    result.enabled = source.enabled;
    return result;
}

parcel::scene::RigidBodyComponent toParcel(const RigidBody& source) {
    parcel::scene::RigidBodyComponent result;
    result.motion_type = toParcel(source.motionType);
    result.mass = source.mass;
    result.drag = source.drag;
    result.angular_drag = source.angularDrag;
    result.use_gravity = source.useGravity;
    result.constraints = source.constraints;
    result.interpolation = toParcel(source.interpolation);
    return result;
}

parcel::scene::ColliderComponent toParcel(const Collider& source) {
    parcel::scene::ColliderComponent result;
    result.shape = toParcel(source.shape);
    result.size = toParcel(source.size);
    result.center = toParcel(source.center);
    result.trigger = source.trigger;
    result.friction = source.friction;
    result.restitution = source.restitution;
    result.layer = source.layer;
    result.mask = source.mask;
    return result;
}

parcel::scene::MeshCollisionSettingsComponent toParcel(const MeshCollisionSettings& source) {
    parcel::scene::MeshCollisionSettingsComponent result;
    result.double_sided = source.doubleSided;
    result.convex = source.convex;
    result.walkable = source.walkable;
    return result;
}

parcel::scene::CompoundColliderComponent toParcel(const CompoundCollider& source) {
    parcel::scene::CompoundColliderComponent result;
    result.parts.reserve(source.parts.size());
    for (const CompoundPart& part : source.parts) {
        parcel::scene::CompoundColliderPart target;
        target.shape = toParcel(part.shape);
        target.center = toParcel(part.center);
        target.rotation = toParcel(part.rotation);
        target.size = toParcel(part.size);
        target.vertices.reserve(part.vertices.size());
        for (const Vec3 vertex : part.vertices) {
            target.vertices.push_back(toParcel(vertex));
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

parcel::scene::CharacterControllerComponent toParcel(const CharacterController& source) {
    parcel::scene::CharacterControllerComponent result;
    result.radius = source.radius;
    result.height = source.height;
    result.mass = source.mass;
    result.max_strength = source.maxStrength;
    result.max_slope_angle = source.maxSlopeAngle;
    result.mask = source.mask;
    result.use_gravity = source.useGravity;
    return result;
}

parcel::scene::JointComponent toParcel(const Joint& source) {
    parcel::scene::JointComponent result;
    result.connected = parcel::scene::SceneEntityId{source.connected.value};
    result.kind = toParcel(source.kind);
    result.anchor_a = toParcel(source.anchorA);
    result.anchor_b = toParcel(source.anchorB);
    result.axis = toParcel(source.axis);
    result.min_distance = source.minDistance;
    result.max_distance = source.maxDistance;
    result.min_angle = source.minAngle;
    result.max_angle = source.maxAngle;
    return result;
}

parcel::scene::RigidBody2DComponent toParcel(const RigidBody2D& source) {
    parcel::scene::RigidBody2DComponent result;
    result.motion_type = toParcel(source.motionType);
    result.mass = source.mass;
    result.gravity_scale = source.gravityScale;
    result.linear_damping = source.linearDamping;
    result.angular_damping = source.angularDamping;
    result.fixed_rotation = source.fixedRotation;
    result.enabled = source.enabled;
    result.continuous = source.continuous;
    return result;
}

parcel::scene::Collider2DComponent toParcel(const Collider2D& source) {
    parcel::scene::Collider2DComponent result;
    result.shape = toParcel(source.shape);
    result.size = toParcel(source.size);
    result.radius = source.radius;
    result.offset = toParcel(source.offset);
    result.points.reserve(source.points.size());
    for (const Vec2 point : source.points) {
        result.points.push_back(toParcel(point));
    }
    result.trigger = source.trigger;
    result.enabled = source.enabled;
    result.friction = source.friction;
    result.restitution = source.restitution;
    result.layer = source.layer;
    result.mask = source.mask;
    result.one_way = source.oneWay;
    return result;
}

parcel::scene::Joint2DComponent toParcel(const Joint2D& source) {
    parcel::scene::Joint2DComponent result;
    result.connected = parcel::scene::SceneEntityId{source.connected.value};
    result.kind = toParcel(source.kind);
    result.anchor_a = toParcel(source.anchorA);
    result.anchor_b = toParcel(source.anchorB);
    result.axis = toParcel(source.axis);
    result.length = source.length;
    result.enable_limit = source.enableLimit;
    result.min_limit = source.minLimit;
    result.max_limit = source.maxLimit;
    result.enable_motor = source.enableMotor;
    result.motor_speed = source.motorSpeed;
    result.max_motor_force = source.maxMotorForce;
    result.frequency = source.frequency;
    result.damping = source.damping;
    result.collide_connected = source.collideConnected;
    result.enabled = source.enabled;
    return result;
}

parcel::scene::WheeledVehicle2DComponent toParcel(const WheeledVehicle2D& source) {
    parcel::scene::WheeledVehicle2DComponent result;
    result.motor_speed = source.motorSpeed;
    result.enabled = source.enabled;
    result.wheels.reserve(source.wheels.size());
    for (const WheeledVehicle2DWheel& sourceWheel : source.wheels) {
        parcel::scene::WheeledVehicle2DWheelComponent wheel;
        wheel.wheel = parcel::scene::SceneEntityId{sourceWheel.wheel.value};
        wheel.anchor_a = toParcel(sourceWheel.anchorA);
        wheel.anchor_b = toParcel(sourceWheel.anchorB);
        wheel.axis = toParcel(sourceWheel.axis);
        wheel.frequency = sourceWheel.frequency;
        wheel.damping = sourceWheel.damping;
        wheel.enable_limit = sourceWheel.enableLimit;
        wheel.min_limit = sourceWheel.minLimit;
        wheel.max_limit = sourceWheel.maxLimit;
        wheel.enable_motor = sourceWheel.enableMotor;
        wheel.max_motor_torque = sourceWheel.maxMotorTorque;
        wheel.drive = sourceWheel.drive;
        result.wheels.push_back(wheel);
    }
    return result;
}

parcel::scene::WheeledVehicleComponent toParcel(const WheeledVehicle& source) {
    parcel::scene::WheeledVehicleComponent result;
    result.chassis = parcel::scene::SceneEntityId{source.chassis.value};
    result.wheels.reserve(source.wheels.size());
    for (const WheeledVehicleWheel& sourceWheel : source.wheels) {
        parcel::scene::WheeledVehicleWheelComponent wheel;
        wheel.position = toParcel(sourceWheel.position);
        wheel.radius = sourceWheel.radius;
        wheel.width = sourceWheel.width;
        wheel.suspension_min_length = sourceWheel.suspensionMinLength;
        wheel.suspension_max_length = sourceWheel.suspensionMaxLength;
        wheel.steerable = sourceWheel.steerable;
        wheel.max_steer_angle = sourceWheel.maxSteerAngle;
        wheel.brake_torque = sourceWheel.brakeTorque;
        wheel.handbrake_torque = sourceWheel.handbrakeTorque;
        wheel.suspension_frequency = sourceWheel.suspensionFrequency;
        wheel.suspension_damping = sourceWheel.suspensionDamping;
        wheel.tire_friction = sourceWheel.tireFriction;
        result.wheels.push_back(wheel);
    }
    result.up = toParcel(source.up);
    result.forward = toParcel(source.forward);
    result.max_pitch_roll_angle = source.maxPitchRollAngle;
    result.max_engine_torque = source.maxEngineTorque;
    result.engine_idle_rpm = source.engineIdleRPM;
    result.engine_max_rpm = source.engineMaxRPM;
    result.engine_torque_curve.reserve(source.engineTorqueCurve.size());
    for (const WheeledVehicleTorquePoint& sourcePoint : source.engineTorqueCurve) {
        result.engine_torque_curve.push_back({sourcePoint.rpm, sourcePoint.torqueRatio});
    }
    result.differential_torque_split = source.differentialTorqueSplit;
    result.anti_roll_bar_stiffness = source.antiRollBarStiffness;
    return result;
}

parcel::scene::RagdollComponent toParcel(const Ragdoll& source) {
    parcel::scene::RagdollComponent result;
    result.layer = source.layer;
    result.mask = source.mask;
    result.use_gravity = source.useGravity;
    result.active = source.active;
    result.bones.reserve(source.bones.size());
    for (const RagdollBone& sourceBone : source.bones) {
        parcel::scene::RagdollBoneComponent bone;
        bone.entity = parcel::scene::SceneEntityId{sourceBone.entity.value};
        bone.parent = parcel::scene::SceneEntityId{sourceBone.parent.value};
        bone.anchor = toParcel(sourceBone.anchor);
        bone.radius = sourceBone.radius;
        bone.half_height = sourceBone.halfHeight;
        bone.mass = sourceBone.mass;
        result.bones.push_back(bone);
    }
    return result;
}

parcel::scene::ScriptComponent toParcel(const Script& source) {
    parcel::scene::ScriptComponent result;
    result.language = toParcel(source.language);
    result.script = toParcel(source.script);
    result.class_name = source.className;
    result.module_name = source.moduleName;
    result.enabled = source.enabled;
    result.properties.properties.reserve(source.properties.size());
    for (const ScriptProperty& sourceProperty : source.properties) {
        parcel::scene::ScriptProperty property;
        property.name = sourceProperty.name;
        property.type = toParcel(sourceProperty.type);
        property.bool_value = sourceProperty.boolValue;
        property.int_value = sourceProperty.intValue;
        property.float_value = sourceProperty.floatValue;
        property.string_value = sourceProperty.stringValue;
        property.vec2_value = toParcel(sourceProperty.vec2Value);
        property.vec3_value = toParcel(sourceProperty.vec3Value);
        property.vec4_value = toParcel(sourceProperty.vec4Value);
        property.guid_value = toParcel(sourceProperty.guidValue);
        result.properties.properties.push_back(std::move(property));
    }
    return result;
}

parcel::scene::NavAgentAvoidance toParcel(const NavAgentAvoidance value) {
    switch (value) {
    case NavAgentAvoidance::None:
        return parcel::scene::NavAgentAvoidance::None;
    case NavAgentAvoidance::Crowd:
        return parcel::scene::NavAgentAvoidance::Crowd;
    case NavAgentAvoidance::Steering:
        return parcel::scene::NavAgentAvoidance::Steering;
    }
    return parcel::scene::NavAgentAvoidance::Steering;
}

parcel::scene::NavMeshVolumeSource toParcel(const NavMeshVolumeSource value) {
    switch (value) {
    case NavMeshVolumeSource::Render:
        return parcel::scene::NavMeshVolumeSource::Render;
    case NavMeshVolumeSource::Collision:
        return parcel::scene::NavMeshVolumeSource::Collision;
    case NavMeshVolumeSource::Both:
        return parcel::scene::NavMeshVolumeSource::Both;
    }
    return parcel::scene::NavMeshVolumeSource::Both;
}

parcel::scene::BlackboardValueType toParcel(const BlackboardValueType value) {
    switch (value) {
    case BlackboardValueType::Bool:
        return parcel::scene::BlackboardValueType::Bool;
    case BlackboardValueType::Int:
        return parcel::scene::BlackboardValueType::Int;
    case BlackboardValueType::Float:
        return parcel::scene::BlackboardValueType::Float;
    case BlackboardValueType::String:
        return parcel::scene::BlackboardValueType::String;
    case BlackboardValueType::Vec3:
        return parcel::scene::BlackboardValueType::Vec3;
    }
    return parcel::scene::BlackboardValueType::Bool;
}

parcel::scene::NavAgentComponent toParcel(const NavAgent& source) {
    parcel::scene::NavAgentComponent result;
    result.agent_type = source.agentType;
    result.radius = source.radius;
    result.height = source.height;
    result.speed = source.speed;
    result.acceleration = source.acceleration;
    result.angular_speed = source.angularSpeed;
    result.stopping_distance = source.stoppingDistance;
    result.area_mask = source.areaMask;
    result.avoidance = toParcel(source.avoidance);
    result.enabled = source.enabled;
    return result;
}

parcel::scene::NavMeshVolumeComponent toParcel(const NavMeshVolume& source) {
    parcel::scene::NavMeshVolumeComponent result;
    result.center = toParcel(source.center);
    result.extents = toParcel(source.extents);
    result.agent_type = source.agentType;
    result.area = source.area;
    result.include_layers = source.includeLayers;
    result.exclude_layers = source.excludeLayers;
    result.source = toParcel(source.source);
    result.enabled = source.enabled;
    return result;
}

parcel::scene::BehaviorTreeComponent toParcel(const BehaviorTreeAgent& source) {
    parcel::scene::BehaviorTreeComponent result;
    result.asset = toParcel(source.asset);
    result.tick_interval = source.tickInterval;
    result.enabled = source.enabled;
    result.blackboard.reserve(source.blackboard.size());
    for (const BlackboardValue& sourceValue : source.blackboard) {
        parcel::scene::BlackboardValue value;
        value.name = sourceValue.name;
        value.type = toParcel(sourceValue.type);
        value.bool_value = sourceValue.boolValue;
        value.int_value = sourceValue.intValue;
        value.float_value = sourceValue.floatValue;
        value.string_value = sourceValue.stringValue;
        value.vec3_value = toParcel(sourceValue.vec3Value);
        result.blackboard.push_back(std::move(value));
    }
    return result;
}

parcel::scene::AnimationPlayerComponent toParcel(const AnimationPlayer& source) {
    parcel::scene::AnimationPlayerComponent result;
    result.clips.reserve(source.clips.size());
    for (const asset::AssetGuid& guid : source.clips) {
        result.clips.push_back(toParcel(guid));
    }
    return result;
}

parcel::scene::SkinComponent toParcel(const SkinBinding& source) {
    parcel::scene::SkinComponent result;
    result.joints.reserve(source.joints.size());
    for (const PersistentId joint : source.joints) {
        result.joints.push_back(parcel::scene::SceneEntityId{joint.value});
    }
    result.inverse_bind_matrices.reserve(source.inverseBindMatrices.size());
    for (const Mat4& matrix : source.inverseBindMatrices) {
        result.inverse_bind_matrices.push_back(toParcel(matrix));
    }
    return result;
}

parcel::scene::MorphComponent toParcel(const MorphWeights& source) {
    parcel::scene::MorphComponent result;
    result.weights = source.weights;
    return result;
}

template <typename T>
bool addChunk(parcel::scene::SceneData& scene, std::uint64_t owner, const T& value,
              SceneSaveStats& stats, std::string* error) {
    auto encoded = parcel::scene::EncodeComponent(value);
    if (!encoded) {
        return fail(error, "component " +
                               std::to_string(parcel::scene::ComponentCodec<T>::type_id) +
                               " encode failed: " + encoded.GetError().ToString());
    }
    const parcel::scene::ComponentTypeId type = parcel::scene::ComponentCodec<T>::type_id;
    auto existing = std::find_if(
        scene.components.begin(), scene.components.end(),
        [type](const parcel::scene::ComponentChunk& chunk) { return chunk.type == type; });
    if (existing == scene.components.end()) {
        parcel::scene::ComponentChunk chunk;
        chunk.type = type;
        chunk.schema_version = parcel::scene::ComponentCodec<T>::schema_version;
        chunk.owners.push_back(parcel::scene::SceneEntityId{owner});
        chunk.payloads.push_back(std::move(encoded.Value()));
        scene.components.push_back(std::move(chunk));
    } else {
        existing->owners.push_back(parcel::scene::SceneEntityId{owner});
        existing->payloads.push_back(std::move(encoded.Value()));
    }
    ++stats.components;
    return true;
}

struct EntityEntry {
    entt::entity entity = entt::null;
    std::uint64_t id = 0;
};

#endif

} // namespace

#if defined(HBN_HAS_PARCEL)
void orderEntriesByHierarchy(const World& world, std::vector<EntityEntry>& entries) {
    const auto idLess = [&world](const EntityEntry& left, const EntityEntry& right) {
        return left.id < right.id;
    };
    std::sort(entries.begin(), entries.end(), idLess);

    std::unordered_map<entt::entity, std::vector<entt::entity>> children;
    std::unordered_set<entt::entity> hasParent;
    for (const EntityEntry& entry : entries) {
        const auto* parent = world.registry().try_get<Parent>(entry.entity);
        if (parent == nullptr || parent->value == entt::null || parent->value == entry.entity ||
            !world.registry().valid(parent->value)) {
            continue;
        }
        children[parent->value].push_back(entry.entity);
        hasParent.insert(entry.entity);
    }
    for (auto& [parent, childList] : children) {
        std::sort(childList.begin(), childList.end(),
                  [&world](const entt::entity left, const entt::entity right) {
                      return world.persistentId(left).value < world.persistentId(right).value;
                  });
        const auto* ordered = world.registry().try_get<Children>(parent);
        if (ordered == nullptr) {
            continue;
        }
        std::vector<entt::entity> reordered;
        reordered.reserve(childList.size());
        for (const entt::entity child : ordered->value) {
            if (!world.registry().valid(child) || child == parent ||
                std::find(reordered.begin(), reordered.end(), child) != reordered.end()) {
                continue;
            }
            const auto* parentOfChild = world.registry().try_get<Parent>(child);
            if (parentOfChild == nullptr || parentOfChild->value != parent) {
                continue;
            }
            reordered.push_back(child);
        }
        for (const entt::entity child : childList) {
            if (std::find(reordered.begin(), reordered.end(), child) == reordered.end()) {
                reordered.push_back(child);
            }
        }
        childList = std::move(reordered);
    }

    std::unordered_map<entt::entity, std::uint64_t> rank;
    std::unordered_set<entt::entity> visited;
    std::vector<entt::entity> pending;
    for (auto iterator = entries.rbegin(); iterator != entries.rend(); ++iterator) {
        if (hasParent.find(iterator->entity) == hasParent.end()) {
            pending.push_back(iterator->entity);
        }
    }
    std::uint64_t nextRank = 0;
    while (!pending.empty()) {
        const entt::entity entity = pending.back();
        pending.pop_back();
        if (!world.registry().valid(entity) || !visited.insert(entity).second) {
            continue;
        }
        rank[entity] = nextRank++;
        const auto childIt = children.find(entity);
        if (childIt != children.end()) {
            for (auto iterator = childIt->second.rbegin(); iterator != childIt->second.rend();
                 ++iterator) {
                pending.push_back(*iterator);
            }
        }
    }
    for (const EntityEntry& entry : entries) {
        if (visited.find(entry.entity) == visited.end()) {
            rank[entry.entity] = nextRank++;
        }
    }
    std::sort(entries.begin(), entries.end(),
              [&rank](const EntityEntry& left, const EntityEntry& right) {
                  return rank[left.entity] < rank[right.entity];
              });
}
#endif
bool SceneWriter::write(const World& world, const SceneSettingsReferences& settings, SceneData& out,
                        std::string* error, SceneSaveStats* stats) {
#if !defined(HBN_HAS_PARCEL)
    (void)world;
    (void)settings;
    (void)out;
    (void)stats;
    return fail(error, "Parcel scene runtime is unavailable");
#else
    if (out.nativeScene() == nullptr) {
        return fail(error, "scene document is unavailable");
    }
    if (stats != nullptr) {
        *stats = {};
    }

    const entt::registry& registry = world.registry();
    std::vector<EntityEntry> entries;
    for (const auto [entity, id] : registry.view<const PersistentId>().each()) {
        if (id.valid()) {
            entries.push_back(EntityEntry{entity, id.value});
        }
    }
    const auto* entityStorage = registry.storage<entt::entity>();
    if (entityStorage != nullptr && entityStorage->size() != entries.size()) {
        return fail(error, "world contains entities without a persistent id");
    }
    orderEntriesByHierarchy(world, entries);

    std::unordered_set<std::uint64_t> ids;
    ids.reserve(entries.size());
    for (const EntityEntry& entry : entries) {
        if (entry.id == 0) {
            return fail(error, "scene entity id 0 is reserved for the root");
        }
        if (!ids.insert(entry.id).second) {
            return fail(error, "duplicate scene entity id " + std::to_string(entry.id));
        }
    }

    parcel::scene::SceneData native;
    native.pipeline_settings = toParcel(settings.pipelineSettings);
    native.frame_settings = toParcel(settings.frameSettings);
    native.post_process_profile = toParcel(settings.postProcessProfile);
    native.shadow_settings = toParcel(settings.shadowSettings);
    native.volumetric_fog_profile = toParcel(settings.volumetricFogProfile);

    SceneSaveStats saveStats;
    native.entities.reserve(entries.size());
    for (const EntityEntry& entry : entries) {
        const entt::entity entity = entry.entity;
        parcel::scene::SceneEntityRecord record;
        record.id = parcel::scene::SceneEntityId{entry.id};

        if (const Parent* parent = registry.try_get<Parent>(entity)) {
            if (parent->value == entt::null) {
                record.parent = parcel::scene::SceneEntityId{0};
            } else {
                const PersistentId parentId = world.persistentId(parent->value);
                if (!parentId.valid()) {
                    return fail(error, "entity " + std::to_string(entry.id) +
                                           " has a parent without a persistent id");
                }
                if (!ids.contains(parentId.value)) {
                    return fail(error, "entity " + std::to_string(entry.id) +
                                           " references a parent outside the scene");
                }
                record.parent = parcel::scene::SceneEntityId{parentId.value};
            }
        }
        if (const Name* name = registry.try_get<Name>(entity)) {
            record.name = name->value;
        }
        if (const LocalTransform* transform = registry.try_get<LocalTransform>(entity)) {
            record.transform.position = toParcel(transform->position);
            record.transform.rotation = toParcel(transform->rotation);
            record.transform.scale = toParcel(transform->scale);
        }
        if (const Layer* layer = registry.try_get<Layer>(entity)) {
            record.layer = layer->value;
        }
        if (const Disabled* disabled = registry.try_get<Disabled>(entity)) {
            record.flags = disabled->flags;
        }
        native.entities.push_back(std::move(record));

        if (const Camera* component = registry.try_get<Camera>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const Light* component = registry.try_get<Light>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const MeshRenderer* component = registry.try_get<MeshRenderer>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const SpriteRenderer* component = registry.try_get<SpriteRenderer>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const SpriteMask* component = registry.try_get<SpriteMask>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const PlanarLight* component = registry.try_get<PlanarLight>(entity)) {
            if (!validatePlanarLimits(*component, error) ||
                !addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const PlanarShadowCaster* component = registry.try_get<PlanarShadowCaster>(entity)) {
            if (!validatePlanarLimits(*component, error) ||
                !addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const PlanarLightSettings* component = registry.try_get<PlanarLightSettings>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const Decal* component = registry.try_get<Decal>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const ReflectionProbe* component = registry.try_get<ReflectionProbe>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const LocalFogVolume* component = registry.try_get<LocalFogVolume>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        const AudioSource* audioSource = registry.try_get<AudioSource>(entity);
        if (audioSource != nullptr) {
            if (!addChunk(native, entry.id, toParcel(*audioSource), saveStats, error)) {
                return false;
            }
            if (detail::hasSourceMetadata(*audioSource) &&
                !addChunk(native, entry.id, toParcelMix(*audioSource), saveStats, error)) {
                return false;
            }
        }
        if (const AudioReverbZone* component = registry.try_get<AudioReverbZone>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const AudioListener* component = registry.try_get<AudioListener>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const RigidBody* component = registry.try_get<RigidBody>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const Collider* component = registry.try_get<Collider>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const MeshCollisionSettings* component =
                registry.try_get<MeshCollisionSettings>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const CompoundCollider* component = registry.try_get<CompoundCollider>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const CharacterController* component = registry.try_get<CharacterController>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const Joint* component = registry.try_get<Joint>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const RigidBody2D* component = registry.try_get<RigidBody2D>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const Collider2D* component = registry.try_get<Collider2D>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const Joint2D* component = registry.try_get<Joint2D>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const WheeledVehicle* component = registry.try_get<WheeledVehicle>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const WheeledVehicle2D* component = registry.try_get<WheeledVehicle2D>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const Ragdoll* component = registry.try_get<Ragdoll>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const Script* component = registry.try_get<Script>(entity)) {
            Script cleaned = *component;
            std::erase_if(cleaned.properties, [](const ScriptProperty& property) {
                return property.name.rfind(std::string(detail::kAudioMetadataPrefix), 0) == 0;
            });
            const bool synthetic = component->className == detail::kAudioMetadataClassName;
            if ((!synthetic || !cleaned.properties.empty()) &&
                !addChunk(native, entry.id, toParcel(cleaned), saveStats, error)) {
                return false;
            }
        }
        if (const NavAgent* component = registry.try_get<NavAgent>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const NavMeshVolume* component = registry.try_get<NavMeshVolume>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const BehaviorTreeAgent* component = registry.try_get<BehaviorTreeAgent>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const AnimationPlayer* component = registry.try_get<AnimationPlayer>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const SkinBinding* component = registry.try_get<SkinBinding>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
        if (const MorphWeights* component = registry.try_get<MorphWeights>(entity)) {
            if (!addChunk(native, entry.id, toParcel(*component), saveStats, error)) {
                return false;
            }
        }
    }

    std::vector<ScenePrefabSourceRecord> prefabSources;
    for (const auto [entity, source] : registry.view<const PrefabSource>().each()) {
        const PersistentId entityId = world.persistentId(entity);
        if (entityId.valid()) {
            prefabSources.push_back(
                ScenePrefabSourceRecord{entityId, source.guid, source.sourceId, source.root});
        }
    }
    std::sort(prefabSources.begin(), prefabSources.end(),
              [](const ScenePrefabSourceRecord& left, const ScenePrefabSourceRecord& right) {
                  return left.entity < right.entity;
              });
    out.setPrefabSources(std::move(prefabSources));

    std::vector<SceneVfxEmitterRecord> vfxEmitters;
    for (const auto [entity, emitter] : registry.view<const vfx::VfxEmitter>().each()) {
        const PersistentId entityId = world.persistentId(entity);
        if (entityId.valid()) {
            vfxEmitters.push_back(SceneVfxEmitterRecord{entityId, emitter});
        }
    }
    std::sort(vfxEmitters.begin(), vfxEmitters.end(),
              [](const SceneVfxEmitterRecord& left, const SceneVfxEmitterRecord& right) {
                  return left.entity < right.entity;
              });
    saveStats.components += vfxEmitters.size();
    out.setVfxEmitters(std::move(vfxEmitters));

    std::vector<SceneMaterialPropertyBlockRecord> materialPropertyBlocks;
    for (const auto [entity, block] : registry.view<const MaterialPropertyBlock>().each()) {
        const PersistentId entityId = world.persistentId(entity);
        if (entityId.valid()) {
            materialPropertyBlocks.push_back(SceneMaterialPropertyBlockRecord{entityId, block});
        }
    }
    std::sort(
        materialPropertyBlocks.begin(), materialPropertyBlocks.end(),
        [](const SceneMaterialPropertyBlockRecord& left,
           const SceneMaterialPropertyBlockRecord& right) { return left.entity < right.entity; });
    saveStats.components += materialPropertyBlocks.size();
    out.setMaterialPropertyBlocks(std::move(materialPropertyBlocks));

    std::vector<SceneAnimationBlendTreeRecord> animationBlendTrees;
    for (const auto [entity, blendTree] : registry.view<const AnimationBlendTree>().each()) {
        const PersistentId entityId = world.persistentId(entity);
        if (entityId.valid()) {
            animationBlendTrees.push_back(SceneAnimationBlendTreeRecord{entityId, blendTree});
        }
    }
    std::sort(
        animationBlendTrees.begin(), animationBlendTrees.end(),
        [](const SceneAnimationBlendTreeRecord& left, const SceneAnimationBlendTreeRecord& right) {
            return left.entity < right.entity;
        });
    saveStats.components += animationBlendTrees.size();
    out.setAnimationBlendTrees(std::move(animationBlendTrees));

    std::vector<SceneAnimationGraphRecord> animationGraphs;
    for (const auto [entity, graph] : registry.view<const AnimationGraph>().each()) {
        const PersistentId entityId = world.persistentId(entity);
        if (entityId.valid()) {
            animationGraphs.push_back(SceneAnimationGraphRecord{entityId, graph});
        }
    }
    std::sort(animationGraphs.begin(), animationGraphs.end(),
              [](const SceneAnimationGraphRecord& left, const SceneAnimationGraphRecord& right) {
                  return left.entity < right.entity;
              });
    saveStats.components += animationGraphs.size();
    out.setAnimationGraphs(std::move(animationGraphs));

    std::vector<SceneAnimatorControllerRecord> animatorControllers;
    for (const auto [entity, controller] : registry.view<const AnimatorController>().each()) {
        const PersistentId entityId = world.persistentId(entity);
        if (entityId.valid()) {
            animatorControllers.push_back(SceneAnimatorControllerRecord{entityId, controller});
        }
    }
    std::sort(
        animatorControllers.begin(), animatorControllers.end(),
        [](const SceneAnimatorControllerRecord& left, const SceneAnimatorControllerRecord& right) {
            return left.entity < right.entity;
        });
    saveStats.components += animatorControllers.size();
    out.setAnimatorControllers(std::move(animatorControllers));

    std::unordered_map<entt::entity, SceneAnimationIKRecord> animationIKs;
    const auto collectIK = [&](const entt::entity entity) -> SceneAnimationIKRecord& {
        SceneAnimationIKRecord& record = animationIKs[entity];
        record.entity = world.persistentId(entity);
        return record;
    };
    for (const auto [entity, rig] : registry.view<const AnimationRig>().each()) {
        SceneAnimationIKRecord& record = collectIK(entity);
        record.rig = rig;
        record.hasRig = true;
        ++saveStats.components;
    }
    for (const auto [entity, foot] : registry.view<const AnimationFootIK>().each()) {
        SceneAnimationIKRecord& record = collectIK(entity);
        record.foot = foot;
        record.hasFoot = true;
        ++saveStats.components;
    }
    for (const auto [entity, hand] : registry.view<const AnimationHandIK>().each()) {
        SceneAnimationIKRecord& record = collectIK(entity);
        record.hand = hand;
        record.hasHand = true;
        ++saveStats.components;
    }
    for (const auto [entity, lookAt] : registry.view<const AnimationLookAtIK>().each()) {
        SceneAnimationIKRecord& record = collectIK(entity);
        record.lookAt = lookAt;
        record.hasLookAt = true;
        ++saveStats.components;
    }
    std::vector<SceneAnimationIKRecord> ikRecords;
    ikRecords.reserve(animationIKs.size());
    for (auto& [entity, record] : animationIKs) {
        if (record.entity.valid()) {
            ikRecords.push_back(std::move(record));
        }
    }
    std::sort(ikRecords.begin(), ikRecords.end(),
              [](const SceneAnimationIKRecord& left, const SceneAnimationIKRecord& right) {
                  return left.entity < right.entity;
              });
    out.setAnimationIKs(std::move(ikRecords));

    std::vector<SceneAnimationLODRecord> animationLODs;
    for (const auto [entity, lod] : registry.view<const AnimationLOD>().each()) {
        const PersistentId entityId = world.persistentId(entity);
        if (entityId.valid()) {
            animationLODs.push_back(SceneAnimationLODRecord{entityId, lod});
        }
    }
    std::sort(animationLODs.begin(), animationLODs.end(),
              [](const SceneAnimationLODRecord& left, const SceneAnimationLODRecord& right) {
                  return left.entity < right.entity;
              });
    saveStats.components += animationLODs.size();
    out.setAnimationLODs(std::move(animationLODs));

    std::vector<SceneSpringBoneRecord> springBones;
    for (const auto [entity, springBone] : registry.view<const SpringBone>().each()) {
        const PersistentId entityId = world.persistentId(entity);
        if (entityId.valid()) {
            springBones.push_back(SceneSpringBoneRecord{entityId, springBone});
        }
    }
    std::sort(springBones.begin(), springBones.end(),
              [](const SceneSpringBoneRecord& left, const SceneSpringBoneRecord& right) {
                  return left.entity < right.entity;
              });
    saveStats.components += springBones.size();
    out.setSpringBones(std::move(springBones));

    std::vector<SceneSoftBodyRecord> softBodies;
    for (const auto [entity, softBody] : registry.view<const SoftBody>().each()) {
        const PersistentId entityId = world.persistentId(entity);
        if (entityId.valid()) {
            softBodies.push_back(SceneSoftBodyRecord{entityId, softBody});
        }
    }
    std::sort(softBodies.begin(), softBodies.end(),
              [](const SceneSoftBodyRecord& left, const SceneSoftBodyRecord& right) {
                  return left.entity < right.entity;
              });
    saveStats.components += softBodies.size();
    out.setSoftBodies(std::move(softBodies));

    std::vector<SceneDestructibleRecord> destructibles;
    for (const auto [entity, destructible] : registry.view<const Destructible>().each()) {
        const PersistentId entityId = world.persistentId(entity);
        if (entityId.valid()) {
            destructibles.push_back(SceneDestructibleRecord{entityId, destructible});
        }
    }
    std::sort(destructibles.begin(), destructibles.end(),
              [](const SceneDestructibleRecord& left, const SceneDestructibleRecord& right) {
                  return left.entity < right.entity;
              });
    saveStats.components += destructibles.size();
    out.setDestructibles(std::move(destructibles));

    std::vector<SceneVideoPlayerRecord> videoPlayers;
    for (const auto [entity, player] : registry.view<const VideoPlayer>().each()) {
        const PersistentId entityId = world.persistentId(entity);
        if (!entityId.valid()) {
            continue;
        }
        VideoPlayer saved = player;
        saved.restartRequested = false;
        saved.seekRequested = false;
        saved.seekTime = 0.0;
        videoPlayers.push_back(SceneVideoPlayerRecord{entityId, std::move(saved)});
    }
    std::sort(videoPlayers.begin(), videoPlayers.end(),
              [](const SceneVideoPlayerRecord& left, const SceneVideoPlayerRecord& right) {
                  return left.entity < right.entity;
              });
    saveStats.components += videoPlayers.size();
    out.setVideoPlayers(std::move(videoPlayers));

    std::vector<SceneTimelinePlayerConfigRecord> timelineConfigs;
    for (const auto [entity, config] : registry.view<const TimelinePlayerConfig>().each()) {
        const PersistentId entityId = world.persistentId(entity);
        if (!entityId.valid()) {
            continue;
        }
        timelineConfigs.push_back(SceneTimelinePlayerConfigRecord{entityId, config});
    }
    std::sort(
        timelineConfigs.begin(), timelineConfigs.end(),
        [](const SceneTimelinePlayerConfigRecord& left,
           const SceneTimelinePlayerConfigRecord& right) { return left.entity < right.entity; });
    saveStats.components += timelineConfigs.size();
    out.setTimelinePlayerConfigs(std::move(timelineConfigs));

    *static_cast<parcel::scene::SceneData*>(out.nativeScene()) = std::move(native);
    saveStats.entities = entries.size();
    if (stats != nullptr) {
        *stats = saveStats;
    }
    return true;
#endif
}

bool SceneWriter::writeCell(const World& world, std::uint16_t cellSlot,
                            const SceneSettingsReferences& settings, SceneData& out,
                            std::string* error, SceneSaveStats* stats,
                            bool allowExternalReferences) {
#if !defined(HBN_HAS_PARCEL)
    (void)world;
    (void)cellSlot;
    (void)settings;
    (void)out;
    (void)stats;
    (void)allowExternalReferences;
    return fail(error, "Parcel scene runtime is unavailable");
#else
    if (out.nativeScene() == nullptr) {
        return fail(error, "scene document is unavailable");
    }
    if (stats != nullptr) {
        *stats = {};
    }

    const entt::registry& registry = world.registry();
    struct CellEntry {
        entt::entity entity = entt::null;
        PersistentId sourceId;
        PersistentId targetId;
    };
    std::vector<CellEntry> entries;
    std::unordered_map<std::uint64_t, PersistentId> targetIds;
    for (const auto [entity, id] : registry.view<const PersistentId>().each()) {
        if (!id.valid()) {
            return fail(error, "world contains an invalid persistent id");
        }
        if (cellSlotOf(id) != cellSlot) {
            continue;
        }
        const std::uint64_t local = cellSlot == kGlobalCellSlot ? id.value : cellLocalIdOf(id);
        if (local == 0) {
            return fail(error, "scene entity id 0 is reserved for the root");
        }
        const PersistentId targetId(local);
        if (!targetIds.emplace(id.value, targetId).second) {
            return fail(error, "duplicate cell entity id " + std::to_string(local));
        }
        entries.push_back(CellEntry{entity, id, targetId});
    }
    const auto* entityStorage = registry.storage<entt::entity>();
    if (entityStorage != nullptr &&
        entityStorage->size() != registry.view<const PersistentId>().size()) {
        return fail(error, "world contains entities without a persistent id");
    }
    World staging;
    for (const CellEntry& entry : entries) {
        staging.commands().createWithId(entry.targetId);
    }
    staging.endFrame();
    for (const CellEntry& entry : entries) {
        if (staging.lookup(entry.targetId) == entt::null) {
            return fail(error,
                        "failed to create cell entity " + std::to_string(entry.targetId.value));
        }
    }

    const entt::registry& sourceRegistry = registry;
    entt::registry& targetRegistry = staging.registry();
    for (const CellEntry& entry : entries) {
        const entt::entity sourceEntity = entry.entity;
        const entt::entity targetEntity = staging.lookup(entry.targetId);
        const auto copy = [&](auto tag) {
            using T = std::decay_t<decltype(tag)>;
            if (const T* value = sourceRegistry.try_get<T>(sourceEntity)) {
                targetRegistry.emplace<T>(targetEntity, *value);
            }
        };
        copy(Name{});
        copy(LocalTransform{});
        copy(Layer{});
        copy(Disabled{});
        copy(Camera{});
        copy(Light{});
        copy(MeshRenderer{});
        copy(SpriteRenderer{});
        copy(SpriteMask{});
        copy(MaterialPropertyBlock{});
        copy(PlanarLight{});
        copy(PlanarShadowCaster{});
        copy(PlanarLightSettings{});
        copy(Decal{});
        copy(ReflectionProbe{});
        copy(LocalFogVolume{});
        copy(AudioSource{});
        copy(AudioListener{});
        copy(AudioReverbZone{});
        copy(RigidBody{});
        copy(Collider{});
        copy(MeshCollisionSettings{});
        copy(CompoundCollider{});
        copy(CharacterController{});
        copy(Script{});
        copy(NavAgent{});
        copy(NavMeshVolume{});
        copy(BehaviorTreeAgent{});
        copy(AnimationPlayer{});
        copy(AnimationBlendTree{});
        copy(AnimationGraph{});
        copy(AnimatorController{});
        copy(SpringBone{});
        copy(SoftBody{});
        copy(MorphWeights{});
        copy(SkinBinding{});
        copy(Joint{});
        copy(RigidBody2D{});
        copy(Collider2D{});
        copy(Joint2D{});
        copy(WheeledVehicle{});
        copy(WheeledVehicle2D{});
        copy(Ragdoll{});
        copy(Destructible{});
        copy(PrefabSource{});
        copy(TimelinePlayerConfig{});
        copy(vfx::VfxEmitter{});
    }

    const auto remap = [&targetIds, allowExternalReferences](PersistentId& id, std::string* error,
                                                             const char* what) {
        if (!id.valid()) {
            return true;
        }
        const auto it = targetIds.find(id.value);
        if (it == targetIds.end()) {
            if (allowExternalReferences) {
                return true;
            }
            if (error != nullptr) {
                *error = std::string(what) + " references an entity outside the cell";
            }
            return false;
        }
        id = it->second;
        return true;
    };

    for (const CellEntry& entry : entries) {
        const entt::entity targetEntity = staging.lookup(entry.targetId);
        if (const Parent* parent = sourceRegistry.try_get<Parent>(entry.entity)) {
            if (parent->value != entt::null) {
                const PersistentId parentId = world.persistentId(parent->value);
                if (!parentId.valid()) {
                    return fail(error, "cell entity " + std::to_string(entry.targetId.value) +
                                           " has a parent without a persistent id");
                }
                const auto it = targetIds.find(parentId.value);
                if (it == targetIds.end()) {
                    return fail(error, "cell entity " + std::to_string(entry.targetId.value) +
                                           " references a parent outside the cell");
                }
                const entt::entity targetParent = staging.lookup(it->second);
                if (targetParent != entt::null) {
                    targetRegistry.emplace<Parent>(targetEntity, Parent{targetParent});
                }
            }
        }
        if (const Children* children = sourceRegistry.try_get<Children>(entry.entity)) {
            for (const entt::entity child : children->value) {
                if (child == entt::null) {
                    continue;
                }
                const PersistentId childId = world.persistentId(child);
                if (!childId.valid() || !targetIds.contains(childId.value)) {
                    return fail(error, "cell entity " + std::to_string(entry.targetId.value) +
                                           " has a child outside the cell");
                }
            }
        }
    }

    for (const CellEntry& entry : entries) {
        const entt::entity targetEntity = staging.lookup(entry.targetId);
        if (Joint* joint = targetRegistry.try_get<Joint>(targetEntity)) {
            if (!remap(joint->connected, error, "joint")) {
                return false;
            }
        }
        if (Joint2D* joint = targetRegistry.try_get<Joint2D>(targetEntity)) {
            if (!remap(joint->connected, error, "joint2d")) {
                return false;
            }
        }
        if (WheeledVehicle* vehicle = targetRegistry.try_get<WheeledVehicle>(targetEntity)) {
            if (!remap(vehicle->chassis, error, "vehicle")) {
                return false;
            }
        }
        if (Ragdoll* ragdoll = targetRegistry.try_get<Ragdoll>(targetEntity)) {
            for (RagdollBone& bone : ragdoll->bones) {
                if (!remap(bone.entity, error, "ragdoll") ||
                    !remap(bone.parent, error, "ragdoll")) {
                    return false;
                }
            }
        }
        if (SkinBinding* skin = targetRegistry.try_get<SkinBinding>(targetEntity)) {
            for (PersistentId& joint : skin->joints) {
                if (!remap(joint, error, "skin")) {
                    return false;
                }
            }
        }
        if (Destructible* destructible = targetRegistry.try_get<Destructible>(targetEntity)) {
            for (PersistentId& part : destructible->detachableParts) {
                if (!remap(part, error, "destructible part")) {
                    return false;
                }
            }
        }
        if (SpringBone* springBone = targetRegistry.try_get<SpringBone>(targetEntity)) {
            for (PersistentId& joint : springBone->joints) {
                if (!remap(joint, error, "spring bone")) {
                    return false;
                }
            }
            for (SpringBoneCollider& collider : springBone->colliders) {
                if (!remap(collider.entity, error, "spring bone collider")) {
                    return false;
                }
            }
        }
        if (TimelinePlayerConfig* config =
                targetRegistry.try_get<TimelinePlayerConfig>(targetEntity)) {
            for (PersistentId& binding : config->bindings) {
                if (!remap(binding, error, "timeline binding")) {
                    return false;
                }
            }
        }
    }

    return write(staging, settings, out, error, stats);
#endif
}

bool SceneWriter::encode(const SceneData& scene, std::vector<std::byte>& out, std::string* error) {
#if !defined(HBN_HAS_PARCEL)
    (void)scene;
    (void)out;
    return fail(error, "Parcel scene runtime is unavailable");
#else
    if (scene.nativeScene() == nullptr) {
        return fail(error, "scene document is unavailable");
    }
    const auto* native = static_cast<const parcel::scene::SceneData*>(scene.nativeScene());
    auto encoded = parcel::scene::EncodeScene(*native, parcel::scene::StandardComponentRegistry());
    if (!encoded) {
        return fail(error, encoded.GetError().ToString());
    }
    const std::vector<std::byte> metadata = detail::encodeSceneMetadata(
        scene.prefabSources(), scene.vfxEmitters(), scene.animationBlendTrees(),
        scene.animationIKs(), scene.animationLODs(), scene.springBones(), scene.softBodies(),
        scene.destructibles(), scene.videoPlayers(), scene.timelinePlayerConfigs(),
        scene.animationGraphs(), scene.animatorControllers(), scene.materialPropertyBlocks());
    if (metadata.empty() &&
        (!scene.animationGraphs().empty() || !scene.animatorControllers().empty() ||
         !scene.softBodies().empty() || !scene.destructibles().empty() ||
         !scene.materialPropertyBlocks().empty())) {
        return fail(error, "scene metadata encoding failed");
    }
    out = detail::wrapScenePayload(encoded.Value(), metadata);
    if (out.empty()) {
        return fail(error, "scene payload is too large");
    }
    return true;
#endif
}

bool SceneWriter::encodeAsset(const SceneData& scene, std::string_view name,
                              std::vector<std::byte>& out, std::string* error) {
#if !defined(HBN_HAS_PARCEL)
    (void)scene;
    (void)name;
    (void)out;
    return fail(error, "Parcel scene runtime is unavailable");
#else
    if (scene.nativeScene() == nullptr) {
        return fail(error, "scene document is unavailable");
    }
    parcel::assets::TypeRegistry registry;
    const auto registered = parcel::assets::RegisterStandardAssetSerializers(registry);
    if (!registered) {
        return fail(error, registered.GetError().ToString());
    }

    parcel::assets::SceneAsset asset;
    asset.name = std::string(name);
    asset.scene = *static_cast<const parcel::scene::SceneData*>(scene.nativeScene());
    auto encoded = parcel::assets::EncodeAssetBytes(asset, registry);
    if (!encoded) {
        return fail(error, encoded.GetError().ToString());
    }
    out = std::move(encoded).Value();
    return true;
#endif
}

bool SceneWriter::encodeMetadata(const SceneData& scene, std::vector<std::byte>& out,
                                 std::string* error) {
    out = detail::encodeSceneMetadata(
        scene.prefabSources(), scene.vfxEmitters(), scene.animationBlendTrees(),
        scene.animationIKs(), scene.animationLODs(), scene.springBones(), scene.softBodies(),
        scene.destructibles(), scene.videoPlayers(), scene.timelinePlayerConfigs(),
        scene.animationGraphs(), scene.animatorControllers(), scene.materialPropertyBlocks());
    if (out.empty() && (!scene.animationGraphs().empty() || !scene.animatorControllers().empty() ||
                        !scene.softBodies().empty() || !scene.destructibles().empty() ||
                        !scene.materialPropertyBlocks().empty())) {
        return fail(error, "scene metadata encoding failed");
    }
    return true;
}

bool SceneWriter::save(const World& world, const SceneSettingsReferences& settings,
                       std::string_view path, platform::IFileSystem& files, std::string* error,
                       SceneSaveStats* stats) {
#if !defined(HBN_HAS_PARCEL)
    (void)world;
    (void)settings;
    (void)path;
    (void)files;
    (void)stats;
    return fail(error, "Parcel scene runtime is unavailable");
#else
    if (stats != nullptr) {
        *stats = {};
    }
    if (path.empty()) {
        return fail(error, "scene file path is empty");
    }

    SceneData document;
    SceneSaveStats saveStats;
    if (!write(world, settings, document, error, &saveStats)) {
        return false;
    }

    std::vector<std::byte> bytes;
    if (!encode(document, bytes, error)) {
        return false;
    }

    std::string temporary(path);
    temporary += ".tmp";
    const auto written = files.writeFile(temporary, bytes);
    if (!written) {
        std::string message = "failed to write scene temporary file: " + written.error();
        const auto removed = files.removeFile(temporary);
        if (!removed) {
            message += "; " + removed.error();
        }
        return fail(error, std::move(message));
    }

    const auto replaced = files.replaceFile(temporary, path);
    if (!replaced) {
        std::string message = "failed to replace scene file: " + replaced.error();
        const auto removed = files.removeFile(temporary);
        if (!removed) {
            message += "; " + removed.error();
        }
        return fail(error, std::move(message));
    }

    if (stats != nullptr) {
        *stats = saveStats;
    }
    return true;
#endif
}

bool SceneWriter::saveCell(const World& world, std::uint16_t cellSlot,
                           const SceneSettingsReferences& settings, std::string_view path,
                           platform::IFileSystem& files, std::string* error,
                           SceneSaveStats* stats) {
#if !defined(HBN_HAS_PARCEL)
    (void)world;
    (void)cellSlot;
    (void)settings;
    (void)path;
    (void)files;
    (void)stats;
    return fail(error, "Parcel scene runtime is unavailable");
#else
    if (stats != nullptr) {
        *stats = {};
    }
    if (path.empty()) {
        return fail(error, "scene file path is empty");
    }

    SceneData document;
    SceneSaveStats saveStats;
    if (!writeCell(world, cellSlot, settings, document, error, &saveStats)) {
        return false;
    }

    std::vector<std::byte> bytes;
    if (!encode(document, bytes, error)) {
        return false;
    }

    std::string temporary(path);
    temporary += ".tmp";
    const auto written = files.writeFile(temporary, bytes);
    if (!written) {
        std::string message = "failed to write scene temporary file: " + written.error();
        const auto removed = files.removeFile(temporary);
        if (!removed) {
            message += "; " + removed.error();
        }
        return fail(error, std::move(message));
    }

    const auto replaced = files.replaceFile(temporary, path);
    if (!replaced) {
        std::string message = "failed to replace scene file: " + replaced.error();
        const auto removed = files.removeFile(temporary);
        if (!removed) {
            message += "; " + removed.error();
        }
        return fail(error, std::move(message));
    }

    if (stats != nullptr) {
        *stats = saveStats;
    }
    return true;
#endif
}

} // namespace hbn::scene
