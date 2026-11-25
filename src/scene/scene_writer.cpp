#include <hbn/scene/scene_writer.hpp>

#include "scene_format.hpp"

#include <hbn/platform/file_system.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(HBN_HAS_PARCEL)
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
    }
    return parcel::scene::ColliderShape::Box;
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
    parcel::scene::ComponentChunk chunk;
    chunk.type = parcel::scene::ComponentCodec<T>::type_id;
    chunk.schema_version = parcel::scene::ComponentCodec<T>::schema_version;
    chunk.owners.push_back(parcel::scene::SceneEntityId{owner});
    chunk.payloads.push_back(std::move(encoded.Value()));
    scene.components.push_back(std::move(chunk));
    ++stats.components;
    return true;
}

struct EntityEntry {
    entt::entity entity = entt::null;
    std::uint64_t id = 0;
};

#endif

} // namespace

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
    std::sort(entries.begin(), entries.end(),
              [](const EntityEntry& lhs, const EntityEntry& rhs) { return lhs.id < rhs.id; });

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
        if (const AudioSource* component = registry.try_get<AudioSource>(entity)) {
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
        if (const Script* component = registry.try_get<Script>(entity)) {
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

    *static_cast<parcel::scene::SceneData*>(out.nativeScene()) = std::move(native);
    saveStats.entities = entries.size();
    if (stats != nullptr) {
        *stats = saveStats;
    }
    return true;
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
    out = detail::wrapScenePayload(encoded.Value());
    if (out.empty()) {
        return fail(error, "scene payload is too large");
    }
    return true;
#endif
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

} // namespace hbn::scene
