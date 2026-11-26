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

#endif

} // namespace

struct SceneResolveSystem::Impl {
    SceneResolveStats stats;
};

SceneResolveSystem::SceneResolveSystem() : impl_(std::make_unique<Impl>()) {}

SceneResolveSystem::~SceneResolveSystem() = default;

bool SceneResolveSystem::update(World& world, asset::RenderAssetRegistry& assets,
                                std::string* error) {
#if !defined(HBN_HAS_HBG)
    (void)world;
    (void)assets;
    impl_->stats = {};
    return fail(error, "hbg renderer is unavailable");
#else
    if (error != nullptr) {
        error->clear();
    }
    impl_->stats = {};

    const hbg::render::RenderScene* scene = assets.scene();
    if (scene == nullptr) {
        return fail(error, "render assets are unavailable");
    }

    entt::registry& registry = world.registry();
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
    return true;
#endif
}

const SceneResolveStats& SceneResolveSystem::stats() const noexcept { return impl_->stats; }

void SceneResolveSystem::reset() noexcept { impl_->stats = {}; }

} // namespace hbn::scene
