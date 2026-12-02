#include <hbn/scene/scene_resolve.hpp>

#include <hbn/asset/render_assets.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_HAS_HBG)
#include <hbn/components/render.hpp>
#include <hbn/scene/components.hpp>
#include <render/scene/render_scene.h>

#include <algorithm>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>
#elif defined(HBN_HAS_HDRP)
#include <hbn/render/world_transform.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/skin.hpp>
#include <render/scene/render_scene.h>

#include <algorithm>
#include <limits>
#include <optional>
#include <vector>
#endif

namespace hbn::scene {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

#if defined(HBN_HAS_HBG)

struct SceneResolveMarker {};

struct DesiredRenderable {
    components::MaterialMeshInfo info;
    components::RenderBounds bounds;
    components::RenderFilterSettings filter;
};

std::optional<std::vector<std::uint32_t>>
resolveSubmeshMaterials(const asset::RenderAssetRegistry& assets,
                        const hbg::render::RenderScene& scene, const MeshRenderer& renderer,
                        const hbg::asset::Mesh& mesh) {
    const std::size_t submeshCount = mesh.submeshes.empty() ? 1 : mesh.submeshes.size();
    std::vector<std::uint32_t> materialIndices;
    materialIndices.reserve(submeshCount);
    for (std::size_t index = 0; index < submeshCount; ++index) {
        std::optional<std::uint32_t> materialIndex;
        if (!renderer.materials.empty()) {
            std::size_t slot = 0;
            if (index < renderer.submeshMaterials.size()) {
                const std::int32_t selected = renderer.submeshMaterials[index];
                if (selected < 0 ||
                    static_cast<std::size_t>(selected) >= renderer.materials.size()) {
                    return std::nullopt;
                }
                slot = static_cast<std::size_t>(selected);
            } else if (index < renderer.materials.size()) {
                slot = index;
            } else if (renderer.materials.size() != 1) {
                return std::nullopt;
            }
            materialIndex = assets.materialIndex(renderer.materials[slot]);
        } else if (!mesh.submeshes.empty()) {
            const std::int32_t baked = mesh.submeshes[index].materialIndex;
            if (baked >= 0 && static_cast<std::size_t>(baked) < scene.materials.size()) {
                materialIndex = static_cast<std::uint32_t>(baked);
            }
        }

        if (!materialIndex || *materialIndex >= scene.materials.size()) {
            return std::nullopt;
        }
        materialIndices.push_back(*materialIndex);
    }
    return materialIndices;
}

void fillMorphTargetNames(MorphWeights& morph, const hbg::asset::Mesh& mesh) {
    morph.targetNames.resize(mesh.morphTargets.size());
    for (std::size_t index = 0; index < mesh.morphTargets.size(); ++index) {
        morph.targetNames[index] = mesh.morphTargets[index].name.empty()
                                       ? "morph." + std::to_string(index)
                                       : mesh.morphTargets[index].name;
    }
}

void syncBlendShapeWeights(World& world, entt::registry& registry, const entt::entity entity,
                           const std::vector<float>& weights) {
    components::BlendShapeWeights* blend = registry.try_get<components::BlendShapeWeights>(entity);
    if (blend == nullptr) {
        components::BlendShapeWeights imported;
        imported.count =
            static_cast<std::uint32_t>(std::min(weights.size(), imported.values.size()));
        std::copy_n(weights.begin(), imported.count, imported.values.begin());
        world.commands().addComponent<components::BlendShapeWeights>(entity, imported);
        return;
    }
    blend->count = static_cast<std::uint32_t>(std::min(weights.size(), blend->values.size()));
    std::copy_n(weights.begin(), blend->count, blend->values.begin());
}

void resolveMorphWeights(World& world, entt::registry& registry, const entt::entity entity,
                         const hbg::asset::Mesh& mesh, SceneResolveStats& stats) {
    if (mesh.morphTargets.empty()) {
        return;
    }
    ++stats.morphsResolved;
    const std::size_t targetCount = mesh.morphTargets.size();
    const std::vector<float> defaults = mesh.morphWeights.size() == targetCount
                                            ? mesh.morphWeights
                                            : std::vector<float>(targetCount, 0.0f);
    if (MorphWeights* morph = registry.try_get<MorphWeights>(entity); morph != nullptr) {
        fillMorphTargetNames(*morph, mesh);
        if (morph->weights.size() != targetCount) {
            morph->weights = defaults;
        }
        syncBlendShapeWeights(world, registry, entity, morph->weights);
        return;
    }

    MorphWeights imported;
    imported.weights = defaults;
    fillMorphTargetNames(imported, mesh);
    syncBlendShapeWeights(world, registry, entity, imported.weights);
    world.commands().addComponent<MorphWeights>(entity, std::move(imported));
}

bool buildMeshCollision(const hbg::asset::Mesh& mesh, const asset::AssetGuid guid,
                        const std::uint64_t revision, const MeshCollisionSettings& settings,
                        MeshCollision& collision) {
    if (mesh.vertices.empty() || mesh.indices.empty() || mesh.indices.size() % 3 != 0) {
        return false;
    }
    collision = {};
    collision.mesh = guid;
    collision.revision = revision;
    collision.settings = settings;
    collision.vertices.reserve(mesh.vertices.size());
    for (const hbg::asset::MeshVertex& vertex : mesh.vertices) {
        collision.vertices.push_back(Vec3{vertex.position.x, vertex.position.y, vertex.position.z});
    }
    collision.indices = mesh.indices;
    return true;
}

#endif

} // namespace

struct SceneResolveSystem::Impl {
    SceneResolveStats stats;
};

SceneResolveSystem::SceneResolveSystem() : impl_(std::make_unique<Impl>()) {}

SceneResolveSystem::~SceneResolveSystem() = default;

bool SceneResolveSystem::update(World& world, asset::RenderAssetRegistry& assets,
                                std::string* error) {
#if !defined(HBN_HAS_HBG) && !defined(HBN_HAS_HDRP)
    (void)world;
    (void)assets;
    impl_->stats = {};
    return fail(error, "hbg renderer is unavailable");
#elif defined(HBN_HAS_HBG)
    if (error != nullptr) {
        error->clear();
    }
    impl_->stats = {};

    const hbg::render::RenderScene* scene = assets.scene();
    if (scene == nullptr) {
        return fail(error, "render assets are unavailable");
    }

    entt::registry& registry = world.registry();
    for (const entt::entity entity : registry.view<Collider>()) {
        const Collider& collider = registry.get<Collider>(entity);
        const MeshRenderer* renderer = registry.try_get<MeshRenderer>(entity);
        const MeshCollision* existing = registry.try_get<MeshCollision>(entity);
        const MeshCollisionSettings* settings = registry.try_get<MeshCollisionSettings>(entity);
        const MeshCollisionSettings desiredSettings = settings != nullptr ? *settings
                                                                          : MeshCollisionSettings{};
        if (registry.try_get<CompoundCollider>(entity) != nullptr) {
            if (existing != nullptr) {
                world.commands().removeComponent<MeshCollision>(entity);
            }
            continue;
        }
        if ((collider.shape != ColliderShape::Mesh &&
             collider.shape != ColliderShape::ConvexHull) ||
            renderer == nullptr || !renderer->mesh.valid()) {
            if (existing != nullptr) {
                world.commands().removeComponent<MeshCollision>(entity);
            }
            continue;
        }
        const std::optional<std::uint32_t> meshIndex = assets.meshIndex(renderer->mesh);
        if (!meshIndex || *meshIndex >= scene->meshes.size()) {
            if (existing != nullptr) {
                world.commands().removeComponent<MeshCollision>(entity);
            }
            continue;
        }
        const std::uint64_t revision = assets.revision();
        if (existing != nullptr && existing->mesh == renderer->mesh &&
            existing->revision == revision && existing->settings == desiredSettings &&
            !existing->vertices.empty()) {
            continue;
        }
        MeshCollision collision;
        if (buildMeshCollision(scene->meshes[*meshIndex], renderer->mesh, revision,
                               desiredSettings, collision)) {
            world.commands().addComponent<MeshCollision>(entity, std::move(collision));
        } else if (existing != nullptr) {
            world.commands().removeComponent<MeshCollision>(entity);
        }
    }
    const auto rendererView = registry.view<MeshRenderer>();
    std::unordered_map<entt::entity, DesiredRenderable> desired;
    desired.reserve(rendererView.size());

    for (const entt::entity entity : rendererView) {
        const MeshRenderer& renderer = registry.get<MeshRenderer>(entity);
        ++impl_->stats.renderers;

        const std::optional<std::uint32_t> meshIndex = assets.meshIndex(renderer.mesh);
        if (!meshIndex || *meshIndex >= scene->meshes.size()) {
            continue;
        }

        const hbg::asset::Mesh& mesh = scene->meshes[*meshIndex];
        const hbg::Bounds meshBounds = mesh.bounds;
        const std::size_t submeshCount = mesh.submeshes.empty() ? 1 : mesh.submeshes.size();
        const std::optional<std::vector<std::uint32_t>> materialIndices =
            resolveSubmeshMaterials(assets, *scene, renderer, mesh);
        if (!materialIndices) {
            impl_->stats.submeshesSkipped += submeshCount;
            continue;
        }

        const std::optional<std::uint32_t> viewIndex =
            assets.resolveMeshView(*meshIndex, std::span<const std::uint32_t>(*materialIndices));
        if (!viewIndex) {
            impl_->stats.submeshesSkipped += submeshCount;
            continue;
        }
        impl_->stats.submeshesResolved += materialIndices->size();
        resolveMorphWeights(world, registry, entity, mesh, impl_->stats);

        DesiredRenderable renderable;
        renderable.info = components::MaterialMeshInfo::fromArrayIndices(
            static_cast<std::int32_t>(materialIndices->front()),
            static_cast<std::int32_t>(*viewIndex), 0);
        renderable.bounds.value = meshBounds;
        renderable.filter.motionMode = components::MotionVectorGenerationMode::Object;
        renderable.filter.shadowCastingMode = renderer.castShadows
                                                  ? components::ShadowCastingMode::On
                                                  : components::ShadowCastingMode::Off;
        renderable.filter.receiveShadows = renderer.receiveShadows;
        renderable.filter.renderingLayerMask = renderer.lightLayerMask;
        renderable.filter.sortingLayer = renderer.sortingLayer;
        renderable.filter.sortingOrder = renderer.sortingOrder;
        renderable.filter.rendererPriority = renderer.rendererPriority;
        if (const Layer* layer = registry.try_get<Layer>(entity)) {
            renderable.filter.layer =
                static_cast<std::int32_t>(std::min<std::uint32_t>(layer->value, 255u));
        }

        desired.emplace(entity, renderable);
    }

    std::vector<entt::entity> stale;
    for (const entt::entity entity : registry.view<SceneResolveMarker>()) {
        if (!desired.contains(entity)) {
            stale.push_back(entity);
        }
    }
    for (const entt::entity entity : stale) {
        if (registry.all_of<components::MaterialMeshInfo>(entity)) {
            world.commands().removeComponent<components::MaterialMeshInfo>(entity);
        }
        if (registry.all_of<components::RenderBounds>(entity)) {
            world.commands().removeComponent<components::RenderBounds>(entity);
        }
        if (registry.all_of<components::RenderFilterSettings>(entity)) {
            world.commands().removeComponent<components::RenderFilterSettings>(entity);
        }
        world.commands().removeComponent<SceneResolveMarker>(entity);
    }

    for (const auto& [entity, renderable] : desired) {
        if (registry.all_of<components::MaterialMeshInfo>(entity)) {
            registry.get<components::MaterialMeshInfo>(entity) = renderable.info;
        } else {
            world.commands().addComponent<components::MaterialMeshInfo>(entity, renderable.info);
        }
        if (registry.all_of<components::RenderBounds>(entity)) {
            registry.get<components::RenderBounds>(entity) = renderable.bounds;
        } else {
            world.commands().addComponent<components::RenderBounds>(entity, renderable.bounds);
        }
        if (registry.all_of<components::RenderFilterSettings>(entity)) {
            registry.get<components::RenderFilterSettings>(entity) = renderable.filter;
        } else {
            world.commands().addComponent<components::RenderFilterSettings>(entity,
                                                                            renderable.filter);
        }
        if (!registry.all_of<SceneResolveMarker>(entity)) {
            world.commands().addComponent<SceneResolveMarker>(entity);
        }
    }

    impl_->stats.resolved = desired.size();
    impl_->stats.skipped = impl_->stats.renderers - impl_->stats.resolved;

    hbg::render::RenderScene* renderScene = assets.scene();
    if (renderScene != nullptr) {
        const auto imageIndex = [&assets](const asset::AssetGuid guid) -> int {
            if (!guid.valid()) {
                return -1;
            }
            const std::optional<std::uint32_t> index = assets.imageIndex(guid);
            return index.has_value() ? static_cast<int>(*index) : -1;
        };

        renderScene->decals.clear();
        for (const entt::entity entity : registry.view<Decal>()) {
            const Decal& source = registry.get<Decal>(entity);
            hbg::render::Decal target;
            target.albedoImage = imageIndex(source.albedo);
            target.normalImage = imageIndex(source.normal);
            target.maskImage = imageIndex(source.mask);
            target.position = source.position;
            target.rotation = source.rotation;
            target.size = source.size;
            target.baseColor = source.baseColor;
            target.opacity = source.opacity;
            target.angleFade = source.angleFade;
            target.normalBlend = source.normalBlend;
            target.metallic = source.metallic;
            target.ambientOcclusion = source.ambientOcclusion;
            target.roughness = source.roughness;
            target.enabled = source.enabled;
            renderScene->decals.push_back(std::move(target));
        }

        renderScene->probes.clear();
        for (const entt::entity entity : registry.view<ReflectionProbe>()) {
            const ReflectionProbe& source = registry.get<ReflectionProbe>(entity);
            hbg::render::ReflectionProbe target;
            target.image = imageIndex(source.image);
            target.position = source.position;
            target.rotation = source.rotation;
            target.boxExtents = source.boxExtents;
            target.blendDistance = source.blendDistance;
            target.intensity = source.intensity;
            target.enabled = source.enabled;
            renderScene->probes.push_back(std::move(target));
        }

        renderScene->localFogVolumes.clear();
        for (const entt::entity entity : registry.view<LocalFogVolume>()) {
            const LocalFogVolume& source = registry.get<LocalFogVolume>(entity);
            hbg::render::LocalFogVolume target;
            target.enabled = source.enabled;
            target.shape = source.shape == LocalFogShape::Sphere
                               ? hbg::render::LocalFogShape::Sphere
                               : hbg::render::LocalFogShape::Box;
            target.center = source.center;
            target.rotation = source.rotation;
            target.size = source.size;
            target.albedo = source.albedo;
            target.meanFreePath = source.meanFreePath;
            target.anisotropy = source.anisotropy;
            target.positiveFade = source.positiveFade;
            target.negativeFade = source.negativeFade;
            target.invertFade = source.invertFade;
            target.falloff = source.falloff == LocalFogFalloff::Exponential
                                ? hbg::render::LocalFogFalloff::Exponential
                                : hbg::render::LocalFogFalloff::Linear;
            target.distanceFadeStart = source.distanceFadeStart;
            target.distanceFadeEnd = source.distanceFadeEnd;
            target.maskImage = imageIndex(source.mask);
            target.maskTiling = source.maskTiling;
            target.maskScroll = source.maskScroll;
            switch (source.maskPlane) {
            case LocalFogMaskPlane::XY:
                target.maskPlane = hbg::render::LocalFogMaskPlane::XY;
                break;
            case LocalFogMaskPlane::YZ:
                target.maskPlane = hbg::render::LocalFogMaskPlane::YZ;
                break;
            case LocalFogMaskPlane::XZ:
            default:
                target.maskPlane = hbg::render::LocalFogMaskPlane::XZ;
                break;
            }
            target.maskIntensity = source.maskIntensity;
            target.maskInvert = source.maskInvert;
            renderScene->localFogVolumes.push_back(std::move(target));
        }
    }
    return true;
#else
    if (error != nullptr) {
        error->clear();
    }
    impl_->stats = {};

    hbg::render::RenderScene* scene = assets.scene();
    if (scene == nullptr) {
        return fail(error, "render assets are unavailable");
    }

    entt::registry& registry = world.registry();
    scene->objects.clear();
    scene->nodes.clear();
    scene->skins.clear();

    const auto transformBounds = [](const hbg::Bounds& local, const hbg::Mat4& world) {
        hbg::Bounds result;
        if (!local.valid()) {
            return result;
        }
        hbg::Vec3 minimum(std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                          std::numeric_limits<float>::max());
        hbg::Vec3 maximum(-std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(),
                          -std::numeric_limits<float>::max());
        for (int corner = 0; corner < 8; ++corner) {
            const hbg::Vec3 point =
                hbg::transformPoint(world,
                                    hbg::Vec3((corner & 1) != 0 ? local.max.x : local.min.x,
                                              (corner & 2) != 0 ? local.max.y : local.min.y,
                                              (corner & 4) != 0 ? local.max.z : local.min.z));
            minimum.x = std::min(minimum.x, point.x);
            minimum.y = std::min(minimum.y, point.y);
            minimum.z = std::min(minimum.z, point.z);
            maximum.x = std::max(maximum.x, point.x);
            maximum.y = std::max(maximum.y, point.y);
            maximum.z = std::max(maximum.z, point.z);
        }
        result.min = minimum;
        result.max = maximum;
        return result;
    };

    for (const entt::entity entity : registry.view<MeshRenderer>()) {
        ++impl_->stats.renderers;
        const MeshRenderer& renderer = registry.get<MeshRenderer>(entity);
        const WorldTransform* transform = registry.try_get<WorldTransform>(entity);
        if (transform == nullptr || !renderer.mesh.valid()) {
            ++impl_->stats.skipped;
            continue;
        }
        const std::optional<std::uint32_t> meshIndex = assets.meshIndex(renderer.mesh);
        if (!meshIndex || *meshIndex >= scene->meshes.size()) {
            ++impl_->stats.skipped;
            continue;
        }

        std::vector<std::uint32_t> materialIndices;
        materialIndices.reserve(renderer.materials.size());
        bool materialsValid = true;
        for (const asset::AssetGuid& guid : renderer.materials) {
            const std::optional<std::uint32_t> materialIndex = assets.materialIndex(guid);
            if (!materialIndex) {
                materialsValid = false;
                break;
            }
            materialIndices.push_back(*materialIndex);
        }
        if (!materialsValid) {
            ++impl_->stats.skipped;
            continue;
        }

        const std::optional<std::uint32_t> view =
            assets.resolveMeshView(*meshIndex, materialIndices, nullptr);
        if (!view || *view >= scene->meshes.size()) {
            ++impl_->stats.skipped;
            continue;
        }

        const hbg::asset::Mesh& mesh = scene->meshes[*view];

        int skinIndex = -1;
        const SkinBinding* binding = registry.try_get<SkinBinding>(entity);
        if (binding != nullptr && !binding->joints.empty() &&
            binding->joints.size() == binding->inverseBindMatrices.size() &&
            mesh.skinVertices.size() == mesh.vertices.size()) {
            std::vector<entt::entity> jointEntities;
            jointEntities.reserve(binding->joints.size());
            bool jointsValid = true;
            for (const PersistentId id : binding->joints) {
                const entt::entity joint = world.lookup(id);
                if (joint == entt::null || registry.try_get<WorldTransform>(joint) == nullptr) {
                    jointsValid = false;
                    break;
                }
                jointEntities.push_back(joint);
            }
            if (jointsValid) {
                hbg::asset::Skin skin;
                skin.inverseBindMatrices = binding->inverseBindMatrices;
                skin.joints.reserve(jointEntities.size());
                const std::uint32_t base =
                    static_cast<std::uint32_t>(scene->nodes.size());
                for (std::size_t index = 0; index < jointEntities.size(); ++index) {
                    const WorldTransform* jointWorld =
                        registry.try_get<WorldTransform>(jointEntities[index]);
                    hbg::asset::SceneNode node;
                    node.hasMatrix = true;
                    node.matrix = jointWorld->value;
                    scene->nodes.push_back(std::move(node));
                    skin.joints.push_back(base + static_cast<std::uint32_t>(index));
                }
                skinIndex = static_cast<int>(scene->skins.size());
                scene->skins.push_back(std::move(skin));
            }
        }

        hbg::render::RenderObject object;
        if (const Name* name = registry.try_get<Name>(entity)) {
            object.name = name->value;
        }
        object.meshIndex = *view;
        object.skinIndex = skinIndex;
        object.world = transform->value;
        object.prevWorld = transform->value;
        object.worldBounds = transformBounds(mesh.bounds, transform->value);
        object.sortingLayer = renderer.sortingLayer;
        object.sortingOrder = renderer.sortingOrder;
        object.rendererPriority = renderer.rendererPriority;
        object.lightLayerMask = renderer.lightLayerMask;
        object.decalLayerMask = renderer.decalLayerMask;
        object.shadowCastingMode = renderer.castShadows ? hbg::render::ShadowCastingMode::On
                                                        : hbg::render::ShadowCastingMode::Off;
        object.receiveShadows = renderer.receiveShadows;
        if (const Layer* layer = registry.try_get<Layer>(entity)) {
            object.layer = layer->value;
        }
        if (const MorphWeights* morph = registry.try_get<MorphWeights>(entity);
            morph != nullptr && !morph->weights.empty()) {
            object.morphWeights = morph->weights;
        }
        object.staticShadowCaster = false;
        scene->objects.push_back(std::move(object));
        ++impl_->stats.resolved;
        impl_->stats.submeshesResolved += mesh.submeshes.size();
    }

    if (impl_->stats.renderers >= impl_->stats.resolved) {
        impl_->stats.skipped = impl_->stats.renderers - impl_->stats.resolved;
    }

    const auto imageIndex = [&assets](const asset::AssetGuid guid) -> int {
        if (!guid.valid()) {
            return -1;
        }
        const std::optional<std::uint32_t> index = assets.imageIndex(guid);
        return index.has_value() ? static_cast<int>(*index) : -1;
    };

    scene->decals.clear();
    for (const entt::entity entity : registry.view<Decal>()) {
        const Decal& source = registry.get<Decal>(entity);
        hbg::render::Decal target;
        target.albedoImage = imageIndex(source.albedo);
        target.normalImage = imageIndex(source.normal);
        target.maskImage = imageIndex(source.mask);
        target.position = source.position;
        target.rotation = source.rotation;
        target.size = source.size;
        target.baseColor = source.baseColor;
        target.opacity = source.opacity;
        target.angleFade = source.angleFade;
        target.normalBlend = source.normalBlend;
        target.metallic = source.metallic;
        target.ambientOcclusion = source.ambientOcclusion;
        target.roughness = source.roughness;
        target.layerMask = source.layerMask;
        target.channelMask = source.channelMask;
        target.enabled = source.enabled;
        scene->decals.push_back(std::move(target));
    }

    scene->probes.clear();
    for (const entt::entity entity : registry.view<ReflectionProbe>()) {
        const ReflectionProbe& source = registry.get<ReflectionProbe>(entity);
        hbg::render::ReflectionProbe target;
        target.image = imageIndex(source.image);
        target.position = source.position;
        target.rotation = source.rotation;
        target.boxExtents = source.boxExtents;
        target.blendDistance = source.blendDistance;
        target.intensity = source.intensity;
        target.enabled = source.enabled;
        scene->probes.push_back(std::move(target));
    }

    scene->localFogVolumes.clear();
    for (const entt::entity entity : registry.view<LocalFogVolume>()) {
        const LocalFogVolume& source = registry.get<LocalFogVolume>(entity);
        hbg::render::LocalFogVolume target;
        target.enabled = source.enabled;
        target.shape = source.shape == LocalFogShape::Sphere
                           ? hbg::render::LocalFogShape::Sphere
                           : hbg::render::LocalFogShape::Box;
        target.center = source.center;
        target.rotation = source.rotation;
        target.size = source.size;
        target.albedo = source.albedo;
        target.meanFreePath = source.meanFreePath;
        target.anisotropy = source.anisotropy;
        target.positiveFade = source.positiveFade;
        target.negativeFade = source.negativeFade;
        target.invertFade = source.invertFade;
        target.falloff = source.falloff == LocalFogFalloff::Exponential
                            ? hbg::render::LocalFogFalloff::Exponential
                            : hbg::render::LocalFogFalloff::Linear;
        target.distanceFadeStart = source.distanceFadeStart;
        target.distanceFadeEnd = source.distanceFadeEnd;
        target.maskImage = imageIndex(source.mask);
        target.maskTiling = source.maskTiling;
        target.maskScroll = source.maskScroll;
        switch (source.maskPlane) {
        case LocalFogMaskPlane::XY:
            target.maskPlane = hbg::render::LocalFogMaskPlane::XY;
            break;
        case LocalFogMaskPlane::YZ:
            target.maskPlane = hbg::render::LocalFogMaskPlane::YZ;
            break;
        case LocalFogMaskPlane::XZ:
        default:
            target.maskPlane = hbg::render::LocalFogMaskPlane::XZ;
            break;
        }
        target.maskIntensity = source.maskIntensity;
        target.maskInvert = source.maskInvert;
        scene->localFogVolumes.push_back(std::move(target));
    }

    scene->recomputeBounds();
    return true;
#endif
}

const SceneResolveStats& SceneResolveSystem::stats() const noexcept { return impl_->stats; }

void SceneResolveSystem::reset() noexcept { impl_->stats = {}; }

} // namespace hbn::scene
