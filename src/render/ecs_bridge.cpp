#include <hbn/render/ecs_bridge.hpp>

#include <hbn/world/components.hpp>
#include <hbn/world/skin.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <array>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(HBN_HAS_HBG)
#include <asset/mesh.h>
#include <asset/skin.h>
#include <bgfx/bgfx.h>
#include <ecs_deform/buffers.h>
#include <ecs_render/batch_builder.h>
#include <ecs_render/batch_key.h>
#include <ecs_render/batch_table.h>
#include <ecs_render/culling_splits.h>
#include <ecs_render/extraction.h>
#include <ecs_render/graphics_archetype.h>
#include <ecs_render/instance_batch_allocator.h>
#include <ecs_render/instance_store.h>
#include <ecs_render/material_property_registry.h>
#include <ecs_render/render_world.h>
#include <gfx/buffer.h>
#include <gfx/resource_manager.h>
#include <hbn/components/render.hpp>
#include <render/culling/draw_source.h>
#include <render/material/render_queue.h>
#include <render/material/shader_pass.h>
#include <render/scene/render_scene.h>
#endif

namespace hbn::render {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

#if defined(HBN_HAS_HBG)

hbg::gfx::VertexLayout instanceLayout() {
    hbg::gfx::VertexLayout layout;
    for (std::uint8_t index = 0; index < 8; ++index) {
        layout.add(static_cast<bgfx::Attrib::Enum>(bgfx::Attrib::TexCoord0 + index), 4,
                   bgfx::AttribType::Float);
    }
    layout.end();
    return layout;
}

void applyFilter(hbg::render::DrawItem& item, const hbg::ecs_render::BatchFilterSettings* filter) {
    if (filter == nullptr) {
        return;
    }
    item.lightLayerMask = filter->renderingLayerMask;
    item.shadowCastingMode = static_cast<hbg::render::ShadowCastingMode>(filter->shadowCastingMode);
    item.motionMode = static_cast<hbg::render::MotionVectorGenerationMode>(filter->motionMode);
    item.receiveShadows = filter->receiveShadows;
    item.staticShadowCaster = filter->staticShadowCaster;
    if (filter->shadowCastingMode == hbg::ecs_render::BatchShadowMode::Off) {
        item.passMask &= ~hbg::render::shaderPassMask(hbg::render::ShaderPass::ShadowCaster);
    } else if (filter->shadowCastingMode == hbg::ecs_render::BatchShadowMode::ShadowsOnly) {
        item.passMask &= hbg::render::shaderPassMask(hbg::render::ShaderPass::ShadowCaster);
    }
    if (filter->motionMode == hbg::ecs_render::BatchMotionMode::Camera) {
        item.passMask &= ~hbg::render::kMotionVectorsPassMask;
    }
}

void applyFrozenMotion(hbg::render::DrawItem& item, const std::uint32_t flags) {
    if ((flags & static_cast<std::uint32_t>(hbg::ecs_render::RenderEntityFlag::Frozen)) != 0) {
        item.passMask &= ~hbg::render::kMotionVectorsPassMask;
    }
}

// Renderer-neutral LOD fade components are mirrored into the ECS backend's
// per-instance property component before extraction. Other engine modules can
// then request LOD dithering without depending on backend headers.
void syncRenderLodFade(World& world) {
    entt::registry& registry = world.registry();
    std::vector<std::pair<entt::entity, hbn::RenderLodFade>> sources;
    for (const auto [entity, fade] : registry.view<hbn::RenderLodFade>().each()) {
        sources.emplace_back(entity, fade);
    }

    std::vector<entt::entity> stale;
    for (const entt::entity entity :
         registry.view<hbn::components::BuiltinMaterialPropertyUnity_LODFade>()) {
        if (!registry.all_of<hbn::RenderLodFade>(entity)) {
            stale.push_back(entity);
        }
    }
    for (const entt::entity entity : stale) {
        registry.remove<hbn::components::BuiltinMaterialPropertyUnity_LODFade>(entity);
    }

    for (const auto& [entity, fade] : sources) {
        const hbg::Vec4 value{fade.value.x, fade.value.y, fade.value.z, fade.value.w};
        if (auto* external =
                registry.try_get<hbn::components::BuiltinMaterialPropertyUnity_LODFade>(
                    entity);
            external != nullptr) {
            external->value = value;
        } else {
            registry.emplace<hbn::components::BuiltinMaterialPropertyUnity_LODFade>(
                entity, hbn::components::BuiltinMaterialPropertyUnity_LODFade{value});
        }
    }
}

const hbg::asset::Skin& morphOnlySkin() {
    static const hbg::asset::Skin skin = [] {
        hbg::asset::Skin result;
        result.boneCount = 1;
        result.jointWorld = {Mat4::identity()};
        result.inverseBindMatrices = {Mat4::identity()};
        result.matrices = {Mat4::identity()};
        return result;
    }();
    return skin;
}

constexpr std::uint32_t kMaxDrawSubmeshes = 255;

std::uint64_t drawBatchKey(const std::uint32_t batchId, const std::uint32_t submesh) {
    return (static_cast<std::uint64_t>(batchId) + 1u) << 8u |
           (static_cast<std::uint64_t>(submesh) + 1u);
}

class EcsBatchDrawSourceAdapter final : public hbg::render::EcsDrawSource {
    struct PreviousDeformation {
        std::uint32_t deformedVertexOffset = UINT32_MAX;
        std::uint32_t vertexCount = 0;
        std::uint32_t meshIndex = UINT32_MAX;
        entt::entity owner = entt::null;
    };

  public:
    EcsBatchDrawSourceAdapter(const hbg::ecs_render::BatchTable& table,
                              const hbg::ecs_render::InstanceStore& store,
                              const hbg::ecs_render::RenderWorld& renderWorld,
                              const hbg::ecs_render::EcsBatchBuilder& builder)
        : table_(&table), store_(&store), renderWorld_(&renderWorld), builder_(&builder) {}

    void setScene(const hbg::render::RenderScene* scene) {
        scene_ = scene;
        rebuild();
    }

    void setCameraCullingMask(const std::uint32_t mask) noexcept { cameraCullingMask_ = mask; }

    void rebuild(const World* world = nullptr) {
        if (world != nullptr) {
            world_ = world;
        }
        items_.clear();
        hasDeformation_ = false;
        if (scene_ == nullptr || table_ == nullptr || store_ == nullptr ||
            renderWorld_ == nullptr) {
            return;
        }
        items_.reserve(table_->batchCount() + renderWorld_->slotCount());

        for (std::uint32_t id = 0; id < table_->batchCount(); ++id) {
            const hbg::ecs_render::RenderBatch* batch = table_->batch(id);
            if (batch == nullptr || !batch->alive || batch->liveCount == 0 ||
                batch->highWater == 0 || batch->gpuAllocation.empty() ||
                batch->gpuStride != store_->stride() ||
                batch->key.meshId >= scene_->meshes.size()) {
                continue;
            }
            const hbg::ecs_render::BatchFilterSettings* filter =
                table_->filter(batch->key.filterIndex);
            if (!layerVisible(filter)) {
                continue;
            }

            const hbg::asset::Mesh& mesh = scene_->meshes[batch->key.meshId];
            if (mesh.submeshes.empty()) {
                continue;
            }
            if (mesh.hasSkin || mesh.hasMorphTargets()) {
                appendDeformableItems(id, mesh);
                continue;
            }
            const std::uint64_t firstInstance = batch->gpuAllocation.begin / batch->gpuStride;
            if (firstInstance > UINT32_MAX) {
                continue;
            }

            for (std::uint32_t submeshIndex = 0;
                 submeshIndex < mesh.submeshes.size() && submeshIndex < kMaxDrawSubmeshes;
                 ++submeshIndex) {
                const hbg::asset::SubMesh& submesh = mesh.submeshes[submeshIndex];
                if (submesh.indexCount == 0 || submesh.materialIndex >= scene_->materials.size()) {
                    continue;
                }
                const hbg::asset::Material& material = scene_->materials[submesh.materialIndex];
                const hbg::render::RenderQueueType queueType =
                    hbg::render::renderQueueType(material.renderQueue);
                if (hbg::render::isTransparentQueue(queueType)) {
                    continue;
                }

                hbg::render::DrawItem item;
                item.meshIndex = batch->key.meshId;
                item.subMeshIndex = submeshIndex;
                item.materialIndex = submesh.materialIndex;
                item.indexOffset = submesh.indexOffset;
                item.indexCount = submesh.indexCount;
                item.localBounds = submesh.bounds;
                item.worldBounds = batch->bounds;
                item.queueType = queueType;
                item.passMask = hbg::render::defaultShaderPassMask(material);
                if (store_->previousTransformOffset() == 0 || batch->instancePropertyMask != 0) {
                    item.passMask &= ~hbg::render::kMotionVectorsPassMask;
                }
                item.persistentInstances = true;
                item.instancePropertyMask = batch->instancePropertyMask;
                item.instancePropertyTexture = batch->instancePropertyTexture;
                item.instancePropertyParams =
                    hbg::Vec4(static_cast<float>(batch->instancePropertyTextureWidth),
                              static_cast<float>(batch->instancePropertyTextureTexels),
                              static_cast<float>(batch->instancePropertyTextureHeight),
                              static_cast<float>(batch->instancePropertyMask));
                item.firstInstance = static_cast<std::uint32_t>(firstInstance);
                item.instanceCount = batch->highWater;
                item.batchKey = drawBatchKey(id, submeshIndex);
                item.sortKey.renderQueue = material.renderQueue;
                if (filter != nullptr) {
                    item.sortKey.sortingLayer = filter->sortingLayer;
                    item.sortKey.sortingOrder = filter->sortingOrder;
                    item.sortKey.rendererPriority = filter->rendererPriority;
                }
                item.sortKey.stateKey = item.batchKey;
                applyFilter(item, filter);
                items_.push_back(item);
            }
        }

        for (std::uint32_t slot = 0; slot < renderWorld_->slotCount(); ++slot) {
            if (!renderWorld_->validSlot(slot)) {
                continue;
            }
            const hbg::ecs_render::BatchId batchId = renderWorld_->batchId(slot);
            const hbg::ecs_render::RenderBatch* batch = table_->batch(batchId);
            if (batch == nullptr || !batch->alive || batch->gpuAllocation.empty() ||
                batch->gpuStride != store_->stride() ||
                batch->key.meshId >= scene_->meshes.size()) {
                continue;
            }
            const hbg::ecs_render::BatchFilterSettings* filter =
                table_->filter(batch->key.filterIndex);
            if (!layerVisible(filter)) {
                continue;
            }
            const hbg::asset::Mesh& mesh = scene_->meshes[batch->key.meshId];
            if (mesh.submeshes.empty() || mesh.hasSkin || mesh.hasMorphTargets()) {
                continue;
            }
            const std::uint32_t slotInBatch = renderWorld_->slotInBatch(slot);
            if (slotInBatch == hbg::ecs_render::kInvalidBatchSlot ||
                slotInBatch >= batch->capacity || slotInBatch >= batch->used.size() ||
                batch->used[slotInBatch] == 0) {
                continue;
            }
            const std::uint64_t firstInstance = table_->gpuInstanceIndex({batchId, slotInBatch});
            if (firstInstance > UINT32_MAX) {
                continue;
            }

            for (std::uint32_t submeshIndex = 0;
                 submeshIndex < mesh.submeshes.size() && submeshIndex < kMaxDrawSubmeshes;
                 ++submeshIndex) {
                const hbg::asset::SubMesh& submesh = mesh.submeshes[submeshIndex];
                if (submesh.indexCount == 0 || submesh.materialIndex >= scene_->materials.size()) {
                    continue;
                }
                const hbg::asset::Material& material = scene_->materials[submesh.materialIndex];
                const hbg::render::RenderQueueType queueType =
                    hbg::render::renderQueueType(material.renderQueue);
                if (!hbg::render::isTransparentQueue(queueType)) {
                    continue;
                }

                hbg::render::DrawItem item;
                item.objectIndex = slot;
                item.meshIndex = batch->key.meshId;
                item.subMeshIndex = submeshIndex;
                item.materialIndex = submesh.materialIndex;
                item.indexOffset = submesh.indexOffset;
                item.indexCount = submesh.indexCount;
                item.world = renderWorld_->localToWorld()[slot];
                item.prevWorld = renderWorld_->previousLocalToWorld()[slot];
                item.localBounds = submesh.bounds;
                item.worldBounds = renderWorld_->worldBounds()[slot];
                item.queueType = queueType;
                item.passMask = hbg::render::defaultShaderPassMask(material);
                if (store_->previousTransformOffset() == 0 || batch->instancePropertyMask != 0) {
                    item.passMask &= ~hbg::render::kMotionVectorsPassMask;
                }
                item.transparent = true;
                item.persistentInstances = true;
                item.instancePropertyMask = batch->instancePropertyMask;
                item.instancePropertyTexture = batch->instancePropertyTexture;
                item.instancePropertyParams =
                    hbg::Vec4(static_cast<float>(batch->instancePropertyTextureWidth),
                              static_cast<float>(batch->instancePropertyTextureTexels),
                              static_cast<float>(batch->instancePropertyTextureHeight),
                              static_cast<float>(batch->instancePropertyMask));
                item.firstInstance = static_cast<std::uint32_t>(firstInstance);
                item.instanceCount = 1;
                item.batchKey = drawBatchKey(batchId, submeshIndex);
                item.sortKey.renderQueue = material.renderQueue;
                if (filter != nullptr) {
                    item.sortKey.sortingLayer = filter->sortingLayer;
                    item.sortKey.sortingOrder = filter->sortingOrder;
                    item.sortKey.rendererPriority = filter->rendererPriority;
                }
                item.sortKey.stateKey = item.batchKey;
                applyFilter(item, filter);
                applyFrozenMotion(item, renderWorld_->flags()[slot]);
                items_.push_back(item);
            }
        }
    }

    void appendDeformableItems(const std::uint32_t batchId, const hbg::asset::Mesh& mesh) {
        if (world_ == nullptr) {
            return;
        }
        const hbg::ecs_render::RenderBatch* batch = table_->batch(batchId);
        if (batch == nullptr) {
            return;
        }
        const hbg::ecs_render::BatchFilterSettings* filter = table_->filter(batch->key.filterIndex);
        if (!layerVisible(filter)) {
            return;
        }
        const auto slotInBatch = renderWorld_->slotInBatch();
        for (const std::uint32_t slot : renderWorld_->slotsForBatch(batchId)) {
            if (!renderWorld_->validSlot(slot)) {
                continue;
            }
            const std::uint32_t localSlot = slotInBatch[slot];
            if (localSlot == hbg::ecs_render::kInvalidBatchSlot || localSlot >= batch->capacity ||
                localSlot >= batch->used.size() || batch->used[localSlot] == 0) {
                continue;
            }
            const hbg::asset::Skin* skin = nullptr;
            if (mesh.hasSkin) {
                skin = skinForSlot(slot);
                if (skin == nullptr) {
                    continue;
                }
            }

            for (std::uint32_t submeshIndex = 0;
                 submeshIndex < mesh.submeshes.size() && submeshIndex < kMaxDrawSubmeshes;
                 ++submeshIndex) {
                const hbg::asset::SubMesh& submesh = mesh.submeshes[submeshIndex];
                if (submesh.indexCount == 0 || submesh.materialIndex >= scene_->materials.size()) {
                    continue;
                }
                const hbg::asset::Material& material = scene_->materials[submesh.materialIndex];
                const hbg::render::RenderQueueType queueType =
                    hbg::render::renderQueueType(material.renderQueue);

                hbg::render::DrawItem item;
                item.objectIndex = slot;
                item.meshIndex = batch->key.meshId;
                item.subMeshIndex = submeshIndex;
                item.materialIndex = submesh.materialIndex;
                item.indexOffset = submesh.indexOffset;
                item.indexCount = submesh.indexCount;
                item.world = renderWorld_->localToWorld()[slot];
                item.prevWorld = renderWorld_->previousLocalToWorld()[slot];
                item.localBounds = submesh.bounds;
                item.worldBounds = renderWorld_->worldBounds()[slot];
                item.queueType = queueType;
                item.passMask = hbg::render::defaultShaderPassMask(material);
                if (store_->previousTransformOffset() == 0 || batch->instancePropertyMask != 0) {
                    item.passMask &= ~hbg::render::kMotionVectorsPassMask;
                }
                item.transparent = hbg::render::isTransparentQueue(queueType);
                item.persistentInstances = false;
                item.skin = skin;
                item.forceSeparateBatch = true;
                item.instancePropertyMask = batch->instancePropertyMask;
                item.instancePropertyTexture = batch->instancePropertyTexture;
                item.instancePropertyParams =
                    hbg::Vec4(static_cast<float>(batch->instancePropertyTextureWidth),
                              static_cast<float>(batch->instancePropertyTextureTexels),
                              static_cast<float>(batch->instancePropertyTextureHeight),
                              static_cast<float>(batch->instancePropertyMask));
                item.firstInstance = 0;
                item.instanceCount = 1;
                item.batchKey = drawBatchKey(batchId, submeshIndex);
                item.sortKey.renderQueue = material.renderQueue;
                if (filter != nullptr) {
                    item.sortKey.sortingLayer = filter->sortingLayer;
                    item.sortKey.sortingOrder = filter->sortingOrder;
                    item.sortKey.rendererPriority = filter->rendererPriority;
                }
                item.sortKey.stateKey = item.batchKey;
                applyFilter(item, filter);
                applyFrozenMotion(item, renderWorld_->flags()[slot]);
                items_.push_back(item);
                hasDeformation_ = true;
            }
        }
    }

    const hbg::asset::Skin* skinForSlot(const std::uint32_t slot) {
        const entt::entity entity = renderWorld_->entity(slot);
        if (entity == entt::null) {
            return nullptr;
        }
        const entt::registry& registry = world_->registry();
        const SkinBinding* binding = registry.try_get<SkinBinding>(entity);
        if (binding == nullptr || binding->joints.empty() ||
            binding->joints.size() != binding->inverseBindMatrices.size()) {
            return nullptr;
        }

        const auto* meshTransform = registry.try_get<components::LocalToWorld>(entity);
        const Mat4 meshInverse =
            hbg::inverse(meshTransform != nullptr ? meshTransform->value : Mat4::identity());

        auto& entry = skins_[slot];
        if (!entry) {
            entry = std::make_unique<hbg::asset::Skin>();
        }
        hbg::asset::Skin& skin = *entry;
        const std::size_t boneCount = binding->joints.size();
        if (skin.matrices.size() == boneCount) {
            skin.previousMatrices = skin.matrices;
        } else {
            skin.previousMatrices.clear();
        }
        skin.boneCount = static_cast<std::uint32_t>(boneCount);
        skin.jointWorld.resize(boneCount);
        skin.inverseBindMatrices.resize(boneCount);
        skin.matrices.resize(boneCount);

        for (std::size_t index = 0; index < boneCount; ++index) {
            const entt::entity jointEntity = world_->lookup(binding->joints[index]);
            const auto* jointTransform = registry.try_get<components::LocalToWorld>(jointEntity);
            if (jointEntity == entt::null || jointTransform == nullptr) {
                return nullptr;
            }
            const Mat4 jointWorld = meshInverse * jointTransform->value;
            skin.jointWorld[index] = jointWorld;
            skin.inverseBindMatrices[index] = binding->inverseBindMatrices[index];
            skin.matrices[index] = jointWorld * binding->inverseBindMatrices[index];
        }
        return &skin;
    }

    void updateDeformation() const override {
        if (!hasDeformation_) {
            deformation_.beginFrame();
            previousDeformations_.clear();
            return;
        }
        deformation_.beginFrame();
        std::vector<PreviousDeformation> next;
        if (renderWorld_ != nullptr) {
            next.resize(renderWorld_->slotCount());
        }
        if (scene_ == nullptr) {
            previousDeformations_.clear();
            return;
        }

        std::unordered_map<std::uint32_t, hbg::ecs_deform::DeformationAllocation> allocations;
        for (hbg::render::DrawItem& item : items_) {
            item.deformedVertexOffset = UINT32_MAX;
            item.sourceVertexOffset = UINT32_MAX;
            item.deformedVertexCount = 0;
            item.previousDeformedVertexOffset = UINT32_MAX;
            item.previousDeformedVertexCount = 0;
            item.skinInfluenceCount = 0;
            item.skinMatrixOffset = UINT32_MAX;
            item.skinBoneCount = 0;
            item.sparseRangeOffset = UINT32_MAX;
            item.morphRangeOffset = UINT32_MAX;
            item.morphWeightOffset = UINT32_MAX;
            item.morphTargetCount = 0;
            item.cpuSkinned = false;
            if (item.meshIndex >= scene_->meshes.size() || item.objectIndex == UINT32_MAX) {
                continue;
            }
            const hbg::asset::Mesh& mesh = scene_->meshes[item.meshIndex];
            const bool hasSkin = mesh.hasSkin && item.skin != nullptr && item.skin->valid();
            if (!hasSkin && !mesh.hasMorphTargets()) {
                continue;
            }
            if (item.subMeshIndex < mesh.submeshes.size()) {
                item.localBounds = mesh.submeshes[item.subMeshIndex].bounds;
            }
            if (renderWorld_ != nullptr && item.objectIndex < renderWorld_->slotCount()) {
                item.worldBounds = renderWorld_->worldBounds()[item.objectIndex];
            }

            const std::uint32_t slot = item.objectIndex;
            const entt::entity owner = renderWorld_ != nullptr && slot < renderWorld_->slotCount()
                                           ? renderWorld_->entity(slot)
                                           : entt::null;
            if (slot < previousDeformations_.size()) {
                const PreviousDeformation& previous = previousDeformations_[slot];
                if (previous.owner == owner && previous.meshIndex == item.meshIndex &&
                    previous.vertexCount == static_cast<std::uint32_t>(mesh.vertices.size())) {
                    item.previousDeformedVertexOffset = previous.deformedVertexOffset;
                    item.previousDeformedVertexCount = previous.vertexCount;
                }
            }

            std::span<const float> morphWeights(mesh.morphWeights);
            const std::uint32_t morphTargetCount = static_cast<std::uint32_t>(
                std::min<std::size_t>(mesh.morphTargets.size(), hbg::asset::kMaxMorphTargets));
            if (renderWorld_ != nullptr && slot < renderWorld_->slotCount() &&
                morphTargetCount != 0) {
                const hbg::ecs::BlendShapeWeights& weights =
                    renderWorld_->blendShapeWeights()[slot];
                if (weights.count == morphTargetCount && weights.count != 0) {
                    morphWeights = std::span<const float>(weights.values.data(), weights.count);
                }
            }

            hbg::ecs_deform::DeformationAllocation allocation;
            const auto found = allocations.find(slot);
            if (found != allocations.end()) {
                allocation = found->second;
            } else {
                const hbg::asset::Skin& skin = hasSkin ? *item.skin : morphOnlySkin();
                allocation =
                    deformation_.push(mesh, skin, static_cast<std::uint64_t>(item.meshIndex) + 1u,
                                      morphWeights, false, false);
                if (!allocation.valid()) {
                    continue;
                }
                allocations.emplace(slot, allocation);
                if (slot < next.size()) {
                    next[slot] = PreviousDeformation{allocation.deformedVertexOffset,
                                                     allocation.vertexCount, item.meshIndex, owner};
                }
            }
            item.deformedVertexOffset = allocation.deformedVertexOffset;
            item.sourceVertexOffset = allocation.sourceVertexOffset;
            item.deformedVertexCount = allocation.vertexCount;
            item.skinInfluenceCount = allocation.influenceCount;
            item.skinMatrixOffset = allocation.skinMatrixOffset;
            item.skinBoneCount = allocation.boneCount;
            item.sparseRangeOffset = allocation.sparseRangeOffset;
            item.morphRangeOffset = allocation.morphRangeOffset;
            item.morphWeightOffset = allocation.morphWeightOffset;
            item.morphTargetCount = allocation.morphTargetCount;
            item.cpuSkinned = allocation.cpuSkinning;
        }
        previousDeformations_ = std::move(next);
    }

    void resetDeformationHistory() const override {
        previousDeformations_.clear();
        for (hbg::render::DrawItem& item : items_) {
            item.previousDeformedVertexOffset = UINT32_MAX;
            item.previousDeformedVertexCount = 0;
        }
    }

    bool deformationFrame(hbg::render::DeformationFrameView& frame) const override {
        const auto vertices = deformation_.sourceVertices();
        const auto matrices = deformation_.skinMatrices();
        if (vertices.empty() || matrices.empty()) {
            return false;
        }
        frame.sourceVertices = vertices;
        frame.skinMatrices = matrices;
        frame.morphRanges = deformation_.morphRanges();
        frame.morphDeltas = deformation_.morphDeltas();
        frame.morphWeights = deformation_.morphWeights();
        frame.sparseSkin = deformation_.sparseSkin();
        frame.cpuDeformedVertices = deformation_.cpuDeformedVertices();
        frame.cpuDeformedPositions = deformation_.cpuDeformedPositions();
        frame.cpuSkinning = false;
        frame.deformedVertexCount = deformation_.activeLayout().deformedVertexCount();
        frame.activeIndex = deformation_.activeIndex();
        return frame.valid();
    }

    std::span<const hbg::render::DrawItem> items() const override { return items_; }

    hbg::gfx::BufferHandle instanceBuffer() const override {
        return store_ != nullptr ? store_->buffer() : hbg::gfx::BufferHandle{};
    }

    std::uint32_t instanceStride() const override {
        return store_ != nullptr ? store_->stride() : 0;
    }

    hbg::gfx::TextureHandle instancePropertyTexture(const std::uint64_t batchKey) const override {
        if (builder_ == nullptr || batchKey < (1ull << 8u)) {
            return {};
        }
        const std::uint64_t encodedBatch = (batchKey >> 8u) - 1u;
        if (encodedBatch > static_cast<std::uint64_t>(UINT32_MAX)) {
            return {};
        }
        return builder_->instancePropertyTexture(
            static_cast<hbg::ecs_render::BatchId>(encodedBatch));
    }

    void setGpuCompactionEnabled(const bool enabled) const override {
        if (compactedStoresInitialized_) {
            return;
        }
        gpuCompactionEnabled_ = enabled && store_ != nullptr && store_->gpuBacked();
    }

    void prepare(const hbg::render::ViewState& viewState) const override {
        commands_.clear();
        compactedData_.clear();
        compactedSourceIndices_.clear();
        gpuCompactionCount_ = 0;
        drawRangeCount_ = 0;
        commandPathActive_ = false;
        if (items_.empty() || table_ == nullptr || renderWorld_ == nullptr || store_ == nullptr) {
            return;
        }
        if (hasDeformation_) {
            return;
        }

        const hbg::Vec3 cameraPosition = viewState.cameraPosition();
        hbg::ecs_render::CullingSplit split;
        const auto& frustumPlanes = viewState.constants().frustumPlanes;
        split.cullingPlanes.assign(frustumPlanes.begin(), frustumPlanes.end());
        split.mask = 1;
        hbg::ecs_render::CullingView view;
        view.type = hbg::ecs_render::CullingViewType::Camera;
        view.splits.push_back(std::move(split));
        view.cameraPosition = cameraPosition;
        const hbg::ecs_render::CullingSplits splits(view);

        struct ItemPlan {
            std::uint32_t itemIndex = 0;
            hbg::ecs_render::BatchId batch = hbg::ecs_render::kInvalidBatch;
            bool compact = false;
            bool batchInside = false;
        };

        std::vector<ItemPlan> plans;
        std::vector<std::uint32_t> transparentItems;
        bool hasCompacted = false;
        for (std::size_t itemIndex = 0; itemIndex < items_.size(); ++itemIndex) {
            const hbg::render::DrawItem& item = items_[itemIndex];
            if (item.batchKey == 0 || item.skin != nullptr) {
                continue;
            }
            if (item.transparent) {
                if (!item.worldBounds.valid() || item.instanceCount == 0) {
                    continue;
                }
                if (splits.intersectInstance(0, item.worldBounds) ==
                    hbg::ecs_render::IntersectResult::Out) {
                    continue;
                }
                transparentItems.push_back(static_cast<std::uint32_t>(itemIndex));
                continue;
            }

            const std::uint64_t encodedBatch = (item.batchKey >> 8u) - 1u;
            if (encodedBatch > static_cast<std::uint64_t>(UINT32_MAX)) {
                return;
            }
            const hbg::ecs_render::BatchId batchId =
                static_cast<hbg::ecs_render::BatchId>(encodedBatch);
            const hbg::ecs_render::RenderBatch* batch = table_->batch(batchId);
            if (batch == nullptr || !item.worldBounds.valid()) {
                return;
            }

            const hbg::ecs_render::IntersectResult result =
                splits.intersectBatch(0, item.worldBounds);
            if (result == hbg::ecs_render::IntersectResult::Out) {
                continue;
            }

            ItemPlan plan;
            plan.itemIndex = static_cast<std::uint32_t>(itemIndex);
            plan.batch = batchId;
            plan.batchInside = result == hbg::ecs_render::IntersectResult::In;
            plan.compact = result == hbg::ecs_render::IntersectResult::Partial ||
                           batch->liveCount != item.instanceCount;
            hasCompacted = hasCompacted || plan.compact;
            plans.push_back(plan);
        }
        if (plans.empty() && transparentItems.empty()) {
            commandPathActive_ = true;
            return;
        }
        drawRangeCount_ = static_cast<std::uint32_t>(plans.size() + transparentItems.size());

        std::vector<std::uint32_t> compactBegin(plans.size(), UINT32_MAX);
        std::vector<std::uint32_t> compactCount(plans.size(), 0u);
        if (hasCompacted) {
            if (!ensureCompactedStore()) {
                return;
            }

            const auto slotInBatch = renderWorld_->slotInBatch();
            const auto worldBounds = renderWorld_->worldBounds();
            for (std::size_t planIndex = 0; planIndex < plans.size(); ++planIndex) {
                const ItemPlan& plan = plans[planIndex];
                if (!plan.compact) {
                    continue;
                }
                const hbg::ecs_render::RenderBatch* batch = table_->batch(plan.batch);
                if (batch == nullptr) {
                    return;
                }
                const std::uint32_t begin =
                    static_cast<std::uint32_t>(compactedSourceIndices_.size());
                for (const std::uint32_t slot : renderWorld_->slotsForBatch(plan.batch)) {
                    if (!renderWorld_->validSlot(slot)) {
                        continue;
                    }
                    const std::uint32_t batchSlot = slotInBatch[slot];
                    if (batchSlot == hbg::ecs_render::kInvalidBatchSlot ||
                        batchSlot >= batch->highWater || batchSlot >= batch->used.size() ||
                        batch->used[batchSlot] == 0) {
                        continue;
                    }
                    if (!plan.batchInside && splits.intersectInstance(0, worldBounds[slot]) ==
                                                 hbg::ecs_render::IntersectResult::Out) {
                        continue;
                    }
                    const std::uint64_t gpuInstance =
                        table_->gpuInstanceIndex(hbg::ecs_render::BatchSlot{plan.batch, batchSlot});
                    if (gpuInstance > UINT32_MAX || compactedSourceIndices_.size() >= UINT32_MAX) {
                        return;
                    }
                    compactedSourceIndices_.push_back(static_cast<std::uint32_t>(gpuInstance));
                }
                compactBegin[planIndex] = begin;
                compactCount[planIndex] =
                    static_cast<std::uint32_t>(compactedSourceIndices_.size()) - begin;
            }
        }

        const std::uint32_t stride = store_->stride();
        const std::span<const std::byte> sourceData = store_->cpuData();
        const bool gpuCompaction = gpuCompactionEnabled_;
        std::vector<hbg::render::EcsDrawCommand> commands;
        commands.reserve(plans.size());

        for (std::size_t planIndex = 0; planIndex < plans.size(); ++planIndex) {
            const ItemPlan& plan = plans[planIndex];
            const hbg::render::DrawItem& item = items_[plan.itemIndex];
            if (!plan.compact) {
                std::uint32_t remaining = item.instanceCount;
                std::uint32_t firstInstance = item.firstInstance;
                while (remaining != 0) {
                    const std::uint32_t count =
                        std::min(remaining, hbg::ecs_render::kMaxInstancesPerDrawCommand);
                    commands.push_back(
                        hbg::render::EcsDrawCommand{plan.itemIndex, firstInstance, count, false});
                    firstInstance += count;
                    remaining -= count;
                }
                continue;
            }

            const std::uint32_t begin = compactBegin[planIndex];
            const std::uint32_t compacted = compactCount[planIndex];
            std::uint32_t processed = 0;
            while (processed < compacted) {
                const std::uint32_t count = std::min<std::uint32_t>(
                    compacted - processed, hbg::ecs_render::kMaxInstancesPerDrawCommand);
                const std::uint64_t compactVertex =
                    gpuCompaction ? static_cast<std::uint64_t>(begin) + processed
                                  : compactedData_.size() / stride;
                if (compactVertex > UINT32_MAX) {
                    compactedData_.clear();
                    compactedSourceIndices_.clear();
                    return;
                }
                if (!gpuCompaction) {
                    for (std::uint32_t index = 0; index < count; ++index) {
                        const std::uint32_t sourceIndex =
                            compactedSourceIndices_[begin + processed + index];
                        const std::uint64_t sourceOffset =
                            static_cast<std::uint64_t>(sourceIndex) * stride;
                        if (sourceOffset > sourceData.size() ||
                            stride > sourceData.size() - sourceOffset) {
                            compactedData_.clear();
                            compactedSourceIndices_.clear();
                            return;
                        }
                        const std::byte* source = sourceData.data() + sourceOffset;
                        compactedData_.insert(compactedData_.end(), source, source + stride);
                    }
                }
                commands.push_back(hbg::render::EcsDrawCommand{
                    plan.itemIndex, static_cast<std::uint32_t>(compactVertex), count, true});
                processed += count;
            }
        }

        for (const std::uint32_t itemIndex : transparentItems) {
            const hbg::render::DrawItem& item = items_[itemIndex];
            for (std::uint32_t offset = 0; offset < item.instanceCount; ++offset) {
                if (item.firstInstance > UINT32_MAX - offset) {
                    compactedData_.clear();
                    compactedSourceIndices_.clear();
                    return;
                }
                commands.push_back(
                    hbg::render::EcsDrawCommand{itemIndex, item.firstInstance + offset, 1, false});
            }
        }

        if (commands.empty()) {
            compactedData_.clear();
            compactedSourceIndices_.clear();
            commandPathActive_ = true;
            return;
        }
        if (gpuCompaction && !compactedSourceIndices_.empty()) {
            const std::uint32_t writeIndex =
                (compactedStoreIndex_ + 1u) % static_cast<std::uint32_t>(compactedStores_.size());
            hbg::ecs_render::InstanceStore& store = compactedStores_[writeIndex];
            const std::uint64_t compactBytes =
                static_cast<std::uint64_t>(compactedSourceIndices_.size()) * stride;
            const std::uint32_t count = static_cast<std::uint32_t>(compactedSourceIndices_.size());
            if (compactBytes > UINT32_MAX || !store.ensureCapacity(compactBytes) ||
                !ensureCompactionIndexBuffer(count)) {
                compactedData_.clear();
                compactedSourceIndices_.clear();
                return;
            }
            compactedStoreIndex_ = writeIndex;
        } else if (!compactedData_.empty()) {
            const std::uint32_t writeIndex =
                (compactedStoreIndex_ + 1u) % static_cast<std::uint32_t>(compactedStores_.size());
            hbg::ecs_render::InstanceStore& store = compactedStores_[writeIndex];
            if (compactedData_.size() > UINT32_MAX ||
                !store.ensureCapacity(compactedData_.size()) ||
                !store.writeGpu(0, compactedData_.data(), compactedData_.size())) {
                compactedData_.clear();
                compactedSourceIndices_.clear();
                return;
            }
            compactedStoreIndex_ = writeIndex;
        }

        commands_ = std::move(commands);
        commandPathActive_ = true;
    }

    std::span<const hbg::render::EcsDrawCommand> commands() const override { return commands_; }

    std::uint32_t drawRangeCount() const override { return drawRangeCount_; }

    bool commandPathActive() const override { return commandPathActive_; }

    bool gpuCompactionActive() const override {
        return gpuCompactionEnabled_ && gpuCompactionCount_ != 0 &&
               compactionIndexBuffers_[compactionBufferIndex_].valid() &&
               commandInstanceBuffer().valid();
    }

    std::uint32_t compactedInstanceCount() const override {
        return static_cast<std::uint32_t>(compactedSourceIndices_.size());
    }

    hbg::gfx::BufferHandle commandInstanceBuffer() const override {
        return compactedStores_[compactedStoreIndex_].buffer();
    }

    hbg::gfx::BufferHandle compactionIndexBuffer() const override {
        return compactionIndexBuffers_[compactionBufferIndex_];
    }

  public:
    ~EcsBatchDrawSourceAdapter() override {
        releaseCompactionIndexBuffers();
        for (hbg::ecs_render::InstanceStore& store : compactedStores_) {
            store.shutdown();
        }
    }

  private:
    [[nodiscard]] bool
    layerVisible(const hbg::ecs_render::BatchFilterSettings* filter) const noexcept {
        if (filter == nullptr || cameraCullingMask_ == 0xffffffffU) {
            return true;
        }
        if (filter->layer >= 32) {
            return false;
        }
        return (cameraCullingMask_ & (1u << filter->layer)) != 0;
    }

    void releaseCompactionIndexBuffers() const {
        hbg::gfx::ResourceManager* resources =
            store_ != nullptr ? store_->resourceManager() : nullptr;
        if (resources != nullptr) {
            for (hbg::gfx::BufferHandle& buffer : compactionIndexBuffers_) {
                if (buffer.valid()) {
                    resources->destroyBuffer(buffer);
                }
            }
        }
        compactionIndexBuffers_ = {};
        compactionIndexCapacities_ = {};
        compactionBufferIndex_ = 0;
        gpuCompactionCount_ = 0;
    }

    bool ensureCompactionIndexBuffer(const std::uint32_t count) const {
        if (count == 0 || store_ == nullptr) {
            return false;
        }
        hbg::gfx::ResourceManager* resources = store_->resourceManager();
        const std::uint32_t stride = store_->stride();
        if (resources == nullptr || stride == 0 || stride % 16 != 0 || count > UINT32_MAX - 2u) {
            return false;
        }

        const std::uint32_t required = count + 2u;
        if (required > UINT32_MAX / sizeof(std::uint32_t)) {
            return false;
        }
        const std::uint32_t writeIndex = (compactionBufferIndex_ + 1u) %
                                         static_cast<std::uint32_t>(compactionIndexBuffers_.size());
        hbg::gfx::BufferHandle& buffer = compactionIndexBuffers_[writeIndex];
        if (!buffer.valid() || compactionIndexCapacities_[writeIndex] < required) {
            if (buffer.valid()) {
                resources->destroyBuffer(buffer);
            }
            hbg::gfx::BufferDesc desc;
            desc.type = hbg::gfx::BufferType::Storage;
            desc.count = required;
            desc.flags = BGFX_BUFFER_COMPUTE_READ;
            desc.name = "hbn.ecsBridge.compactionIndices";
            buffer = resources->createBuffer(desc);
            compactionIndexCapacities_[writeIndex] = buffer.valid() ? required : 0u;
            if (!buffer.valid()) {
                return false;
            }
        }

        compactionUploadData_.resize(required);
        compactionUploadData_[0] = count;
        compactionUploadData_[1] = stride / 16u;
        std::copy(compactedSourceIndices_.begin(), compactedSourceIndices_.end(),
                  compactionUploadData_.begin() + 2);
        if (!resources->updateBuffer(
                buffer, compactionUploadData_.data(),
                static_cast<std::uint32_t>(compactionUploadData_.size() * sizeof(std::uint32_t)))) {
            return false;
        }
        compactionBufferIndex_ = writeIndex;
        gpuCompactionCount_ = count;
        return true;
    }

    bool ensureCompactedStore() const {
        if (compactedStoresInitialized_) {
            return compactedStoresReady_;
        }
        compactedStoresInitialized_ = true;
        compactedStoresReady_ = false;
        if (store_ == nullptr) {
            return false;
        }

        for (hbg::ecs_render::InstanceStore& store : compactedStores_) {
            hbg::ecs_render::InstanceStoreConfig config;
            config.allocatorBytes = 1ull << 30;
            config.initialBufferBytes = 1ull << 20;
            config.maxBufferBytes = 1ull << 30;
            config.copyChunkBytes = 4ull << 20;
            config.bufferFlags =
                gpuCompactionEnabled_ ? BGFX_BUFFER_COMPUTE_READ_WRITE : BGFX_BUFFER_NONE;
            config.name = "hbn.ecsBridge.compacted";
            if (!store.initialize(store_->resourceManager(), store_->layout(), config)) {
                return false;
            }
        }
        if (store_->gpuBacked()) {
            for (const hbg::ecs_render::InstanceStore& store : compactedStores_) {
                if (!store.buffer().valid()) {
                    return false;
                }
            }
        }
        compactedStoresReady_ = true;
        return true;
    }

    const hbg::ecs_render::BatchTable* table_ = nullptr;
    const hbg::ecs_render::InstanceStore* store_ = nullptr;
    const hbg::ecs_render::RenderWorld* renderWorld_ = nullptr;
    const hbg::ecs_render::EcsBatchBuilder* builder_ = nullptr;
    const hbg::render::RenderScene* scene_ = nullptr;
    const World* world_ = nullptr;
    std::unordered_map<std::uint32_t, std::unique_ptr<hbg::asset::Skin>> skins_;
    mutable std::vector<hbg::render::DrawItem> items_;
    mutable std::vector<PreviousDeformation> previousDeformations_;
    mutable hbg::ecs_deform::DeformationFrame deformation_;
    mutable std::vector<hbg::render::EcsDrawCommand> commands_;
    mutable std::vector<std::byte> compactedData_;
    mutable std::vector<std::uint32_t> compactedSourceIndices_;
    mutable std::vector<std::uint32_t> compactionUploadData_;
    mutable std::array<hbg::ecs_render::InstanceStore, 3> compactedStores_;
    mutable std::array<hbg::gfx::BufferHandle, 3> compactionIndexBuffers_;
    mutable std::array<std::uint32_t, 3> compactionIndexCapacities_{};
    mutable std::uint32_t compactedStoreIndex_ = 0;
    mutable std::uint32_t compactionBufferIndex_ = 0;
    mutable std::uint32_t drawRangeCount_ = 0;
    mutable std::uint32_t gpuCompactionCount_ = 0;
    mutable bool compactedStoresInitialized_ = false;
    mutable bool compactedStoresReady_ = false;
    mutable bool gpuCompactionEnabled_ = false;
    mutable bool commandPathActive_ = false;
    std::uint32_t cameraCullingMask_ = 0xffffffffU;
    bool hasDeformation_ = false;
};

#endif

} // namespace

struct EcsBridge::Impl {
#if defined(HBN_HAS_HBG)
    hbg::ecs_render::RenderWorld renderWorld;
    hbg::ecs_render::GraphicsArchetypeRegistry archetypes;
    hbg::ecs_render::MaterialPropertyRegistry materialProperties;
    hbg::ecs_render::InstanceStore store;
    std::unique_ptr<hbg::ecs_render::InstanceStoreBatchAllocator> allocator;
    std::unique_ptr<hbg::ecs_render::BatchTable> table;
    std::unique_ptr<hbg::ecs_render::EcsBatchBuilder> builder;
    std::unique_ptr<EcsBatchDrawSourceAdapter> drawSource;
    const hbg::render::RenderScene* scene = nullptr;
    std::uint32_t archetype = 0;
    std::uint32_t cameraCullingMask = 0xffffffffU;
    EcsBridgeStats stats;
    bool initialized = false;
#elif defined(HBN_HAS_HDRP)
    EcsBridgeStats stats;
    bool initialized = false;
#endif
};

EcsBridge::EcsBridge() : impl_(std::make_unique<Impl>()) {}

EcsBridge::~EcsBridge() { shutdown(); }

bool EcsBridge::initialize(const EcsBridgeConfig& config, std::string* error) {
    return initializeWithResources(nullptr, config, error);
}

bool EcsBridge::initializeWithResources(hbg::gfx::ResourceManager* resources,
                                        const EcsBridgeConfig& config, std::string* error) {
#if !defined(HBN_HAS_HBG)
#if defined(HBN_HAS_HDRP)
    (void)resources;
    (void)config;
    impl_->initialized = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
#else
    (void)resources;
    (void)config;
    return fail(error, "hbg renderer is unavailable");
#endif
#else
    if (impl_->initialized) {
        if ((resources != nullptr) != impl_->store.gpuBacked()) {
            return fail(error, "EcsBridge is already initialized with different storage");
        }
        return true;
    }

    hbg::ecs_render::InstanceStoreConfig storeConfig;
    storeConfig.allocatorBytes = config.allocatorBytes;
    storeConfig.initialBufferBytes = config.initialInstanceBytes;
    storeConfig.maxBufferBytes = config.maxInstanceBytes;
    storeConfig.copyChunkBytes = config.copyChunkBytes;
    storeConfig.name = "hbn.ecsBridge";
    if (!impl_->store.initialize(resources, instanceLayout(), storeConfig)) {
        return fail(error, "failed to initialize the instance store");
    }

    impl_->archetype = impl_->archetypes.findOrAdd(hbg::ecs_render::GraphicsArchetype({}, 64));
    impl_->allocator = std::make_unique<hbg::ecs_render::InstanceStoreBatchAllocator>(
        impl_->store, impl_->archetypes);
    const std::uint32_t maxEntitiesPerBatch =
        config.maxEntitiesPerBatch != 0 ? config.maxEntitiesPerBatch : 65536;
    hbg::ecs_render::BatchTableConfig tableConfig;
    tableConfig.defaultMaxEntitiesPerBatch = maxEntitiesPerBatch;
    tableConfig.allocationPolicy = impl_->allocator.get();
    impl_->table = std::make_unique<hbg::ecs_render::BatchTable>(tableConfig);
    impl_->builder = std::make_unique<hbg::ecs_render::EcsBatchBuilder>(
        *impl_->table, impl_->store, impl_->archetype, maxEntitiesPerBatch);
    impl_->drawSource = std::make_unique<EcsBatchDrawSourceAdapter>(
        *impl_->table, impl_->store, impl_->renderWorld, *impl_->builder);
    impl_->drawSource->setCameraCullingMask(impl_->cameraCullingMask);
    impl_->drawSource->setScene(impl_->scene);
    impl_->initialized = true;
    impl_->stats = {};
    return true;
#endif
}

void EcsBridge::shutdown() {
#if defined(HBN_HAS_HBG)
    if (impl_ == nullptr) {
        return;
    }
    impl_->drawSource.reset();
    impl_->builder.reset();
    impl_->table.reset();
    impl_->allocator.reset();
    impl_->store.shutdown();
    impl_->archetypes.clear();
    impl_->renderWorld.clear();
    impl_->scene = nullptr;
    impl_->cameraCullingMask = 0xffffffffU;
    impl_->stats = {};
    impl_->initialized = false;
#elif defined(HBN_HAS_HDRP)
    if (impl_ != nullptr) {
        impl_->stats = {};
        impl_->initialized = false;
    }
#endif
}

bool EcsBridge::initialized() const noexcept {
#if !defined(HBN_HAS_HBG)
#if defined(HBN_HAS_HDRP)
    return impl_->initialized;
#else
    return false;
#endif
#else
    return impl_->initialized;
#endif
}

bool EcsBridge::update(World& world, std::string* error) {
#if !defined(HBN_HAS_HBG)
#if defined(HBN_HAS_HDRP)
    (void)world;
    if (error != nullptr) {
        error->clear();
    }
    return impl_->initialized;
#else
    (void)world;
    return fail(error, "hbg renderer is unavailable");
#endif
#else
    if (!impl_->initialized) {
        return fail(error, "render ECS bridge is not initialized");
    }

    syncRenderLodFade(world);
    hbg::ecs_render::extractAll(world.registry(), impl_->renderWorld, true);
    impl_->builder->setMaterialPropertySource(world.registry(), impl_->materialProperties,
                                              impl_->archetypes);
    if (!impl_->builder->rebuild(impl_->renderWorld, error)) {
        return false;
    }
    impl_->builder->endFrame();
    if (impl_->drawSource) {
        impl_->drawSource->rebuild(&world);
    }

    const hbg::ecs_render::BatchTableStats tableStats = impl_->table->stats();
    impl_->stats.liveEntities = impl_->renderWorld.liveCount();
    impl_->stats.batches = tableStats.activeBatches;
    impl_->stats.slotsWritten = impl_->builder->slotsWritten();
    impl_->stats.bytesWritten = static_cast<std::size_t>(impl_->builder->bytesWritten());
    return true;
#endif
}

void EcsBridge::setRenderScene(const hbg::render::RenderScene* scene) noexcept {
#if defined(HBN_HAS_HBG)
    impl_->scene = scene;
    if (impl_->drawSource) {
        impl_->drawSource->setScene(scene);
    }
#else
    (void)scene;
#endif
}

void EcsBridge::setCameraCullingMask(const std::uint32_t mask) noexcept {
#if defined(HBN_HAS_HBG)
    impl_->cameraCullingMask = mask;
    if (impl_->drawSource) {
        impl_->drawSource->setCameraCullingMask(mask);
    }
#else
    (void)mask;
#endif
}

const hbg::render::EcsDrawSource* EcsBridge::drawSource() const noexcept {
#if !defined(HBN_HAS_HBG)
    return nullptr;
#else
    return impl_->drawSource.get();
#endif
}

EcsBridgeStats EcsBridge::stats() const noexcept {
#if !defined(HBN_HAS_HBG)
    return {};
#else
    return impl_->stats;
#endif
}

} // namespace hbn::render
