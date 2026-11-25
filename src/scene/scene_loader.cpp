#include "hbn/scene/scene_loader.hpp"

#include "scene_format.hpp"

#include <hbn/core/log.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/persistent_id_index.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_HAS_HBG)
#include <hbn/components/render.hpp>
#endif

#if defined(HBN_HAS_PARCEL)

#include <parcel/assets/scene_asset.hpp>
#include <parcel/scene/component_codec.hpp>

#include <algorithm>
#include <cstdint>
#include <span>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hbn::scene {
namespace {

using EntityMap = std::unordered_map<std::uint64_t, entt::entity>;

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
    }
    return ColliderShape::Box;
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

template <typename T>
bool decode(const parcel::scene::ComponentChunk& chunk, std::size_t index, entt::entity ownerEntity,
            entt::registry& registry, scene::SceneLoadStats& stats, std::string* error,
            ParentOverride* parentOverride = nullptr) {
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
    } else if constexpr (std::is_same_v<T, parcel::scene::DecalComponent>) {
        registry.emplace_or_replace<Decal>(ownerEntity, makeDecal(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::ReflectionProbeComponent>) {
        registry.emplace_or_replace<ReflectionProbe>(ownerEntity, makeReflectionProbe(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::LocalFogVolumeComponent>) {
        registry.emplace_or_replace<LocalFogVolume>(ownerEntity, makeLocalFogVolume(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::AudioSourceComponent>) {
        registry.emplace_or_replace<AudioSource>(ownerEntity, makeAudioSource(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::AudioListenerComponent>) {
        registry.emplace_or_replace<AudioListener>(ownerEntity, AudioListener{value.enabled});
    } else if constexpr (std::is_same_v<T, parcel::scene::RigidBodyComponent>) {
        registry.emplace_or_replace<RigidBody>(ownerEntity, makeRigidBody(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::ColliderComponent>) {
        registry.emplace_or_replace<Collider>(ownerEntity, makeCollider(value));
    } else if constexpr (std::is_same_v<T, parcel::scene::ScriptComponent>) {
        registry.emplace_or_replace<Script>(ownerEntity, makeScript(value));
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
                    ParentOverride* parentOverride) {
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
    case parcel::scene::kAudioListenerComponentType:
        return decode<parcel::scene::AudioListenerComponent>(chunk, index, ownerEntity, registry,
                                                             stats, error);
    case parcel::scene::kRigidBodyComponentType:
        return decode<parcel::scene::RigidBodyComponent>(chunk, index, ownerEntity, registry, stats,
                                                         error);
    case parcel::scene::kColliderComponentType:
        return decode<parcel::scene::ColliderComponent>(chunk, index, ownerEntity, registry, stats,
                                                        error);
    case parcel::scene::kScriptComponentType:
        return decode<parcel::scene::ScriptComponent>(chunk, index, ownerEntity, registry, stats,
                                                      error);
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

} // namespace

bool instantiateParsed(const parcel::scene::SceneData& source, World& world, std::string* error,
                       SceneLoadStats* outStats) {
    if (source.entities.size() > parcel::scene::kMaxSceneEntities) {
        return fail(error, "scene exceeds the entity limit");
    }

    entt::registry& registry = world.registry();
    PersistentIdIndex& index = registry.ctx().get<PersistentIdIndex>();
    EntityMap entities;
    entities.reserve(source.entities.size());
    std::unordered_map<std::uint64_t, const parcel::scene::SceneEntityRecord*> records;
    records.reserve(source.entities.size());

    for (const parcel::scene::SceneEntityRecord& record : source.entities) {
        if (record.id.value == 0) {
            return fail(error, "scene entity id 0 is reserved for the root");
        }
        if (index.contains(PersistentId(record.id.value))) {
            return fail(error,
                        "scene entity id " + std::to_string(record.id.value) + " already exists");
        }
        if (!records.emplace(record.id.value, &record).second) {
            return fail(error, "duplicate scene entity id " + std::to_string(record.id.value));
        }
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
        registry.emplace<PersistentId>(entity, PersistentId(record.id.value));
        if (!index.bind(PersistentId(record.id.value), entity)) {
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
                                registry, stats, error, &parentOverride)) {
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
};

SceneData::SceneData() : impl_(std::make_unique<Impl>()) {}
SceneData::~SceneData() = default;
SceneData::SceneData(SceneData&&) noexcept = default;
SceneData& SceneData::operator=(SceneData&&) noexcept = default;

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

bool SceneLoader::decode(std::span<const std::byte> bytes, SceneData& out, std::string* error) {
    std::vector<std::byte> payload;
    if (!detail::unwrapScenePayload(bytes, payload, error)) {
        return false;
    }
    auto decoded = parcel::scene::DecodeScene(payload, parcel::scene::StandardComponentRegistry());
    if (!decoded) {
        return fail(error, decoded.GetError().ToString());
    }
    out.impl_->scene = std::move(decoded.Value());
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

bool SceneLoader::instantiate(const SceneData& scene, World& world, std::string* error,
                              SceneLoadStats* stats) {
    return instantiateParsed(scene.impl_->scene, world, error, stats);
}
} // namespace hbn::scene

#else

namespace hbn::scene {

struct SceneData::Impl {};

SceneData::SceneData() : impl_(std::make_unique<Impl>()) {}
SceneData::~SceneData() = default;
SceneData::SceneData(SceneData&&) noexcept = default;
SceneData& SceneData::operator=(SceneData&&) noexcept = default;

void* SceneData::nativeScene() noexcept { return nullptr; }
const void* SceneData::nativeScene() const noexcept { return nullptr; }

SceneSettingsReferences SceneData::settings() const noexcept { return {}; }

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

} // namespace hbn::scene

#endif
