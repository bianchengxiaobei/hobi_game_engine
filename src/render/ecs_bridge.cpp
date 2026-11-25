#include <hbn/render/ecs_bridge.hpp>

#include <hbn/world/skin.hpp>
#include <hbn/world/world.hpp>

#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(HBN_HAS_HBG)
#include <asset/skin.h>
#include <bgfx/bgfx.h>
#include <ecs_render/batch_builder.h>
#include <ecs_render/batch_table.h>
#include <ecs_render/extraction.h>
#include <ecs_render/graphics_archetype.h>
#include <ecs_render/instance_batch_allocator.h>
#include <ecs_render/instance_store.h>
#include <ecs_render/render_world.h>
#include <gfx/buffer.h>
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

constexpr std::uint32_t kMaxDrawSubmeshes = 255;

std::uint64_t drawBatchKey(const std::uint32_t batchId, const std::uint32_t submesh) {
    return (static_cast<std::uint64_t>(batchId) + 1u) << 8u |
           (static_cast<std::uint64_t>(submesh) + 1u);
}

class EcsBatchDrawSourceAdapter final : public hbg::render::EcsDrawSource {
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

    void rebuild(const World* world = nullptr) {
        if (world != nullptr) {
            world_ = world;
        }
        items_.clear();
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

            const hbg::asset::Mesh& mesh = scene_->meshes[batch->key.meshId];
            if (mesh.submeshes.empty()) {
                continue;
            }
            if (mesh.hasSkin) {
                appendSkinnedItems(id, mesh);
                continue;
            }
            if (mesh.hasMorphTargets()) {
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
                item.sortKey.stateKey = item.batchKey;
                applyFilter(item, table_->filter(batch->key.filterIndex));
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
                item.sortKey.stateKey = item.batchKey;
                applyFilter(item, table_->filter(batch->key.filterIndex));
                applyFrozenMotion(item, renderWorld_->flags()[slot]);
                items_.push_back(item);
            }
        }
    }

    void appendSkinnedItems(const std::uint32_t batchId, const hbg::asset::Mesh& mesh) {
        if (world_ == nullptr) {
            return;
        }
        const hbg::ecs_render::RenderBatch* batch = table_->batch(batchId);
        if (batch == nullptr) {
            return;
        }
        const hbg::ecs_render::BatchFilterSettings* filter = table_->filter(batch->key.filterIndex);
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
            const hbg::asset::Skin* skin = skinForSlot(slot);
            if (skin == nullptr) {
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
                item.sortKey.stateKey = item.batchKey;
                applyFilter(item, filter);
                applyFrozenMotion(item, renderWorld_->flags()[slot]);
                items_.push_back(item);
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

    bool commandPathActive() const override { return false; }
    bool gpuCompactionActive() const override { return false; }
    std::uint32_t compactedInstanceCount() const override { return 0; }

  private:
    const hbg::ecs_render::BatchTable* table_ = nullptr;
    const hbg::ecs_render::InstanceStore* store_ = nullptr;
    const hbg::ecs_render::RenderWorld* renderWorld_ = nullptr;
    const hbg::ecs_render::EcsBatchBuilder* builder_ = nullptr;
    const hbg::render::RenderScene* scene_ = nullptr;
    const World* world_ = nullptr;
    std::unordered_map<std::uint32_t, std::unique_ptr<hbg::asset::Skin>> skins_;
    std::vector<hbg::render::DrawItem> items_;
};

#endif

} // namespace

struct EcsBridge::Impl {
#if defined(HBN_HAS_HBG)
    hbg::ecs_render::RenderWorld renderWorld;
    hbg::ecs_render::GraphicsArchetypeRegistry archetypes;
    hbg::ecs_render::InstanceStore store;
    std::unique_ptr<hbg::ecs_render::InstanceStoreBatchAllocator> allocator;
    std::unique_ptr<hbg::ecs_render::BatchTable> table;
    std::unique_ptr<hbg::ecs_render::EcsBatchBuilder> builder;
    std::unique_ptr<EcsBatchDrawSourceAdapter> drawSource;
    const hbg::render::RenderScene* scene = nullptr;
    std::uint32_t archetype = 0;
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
    (void)resources;
    (void)config;
    return fail(error, "hbg renderer is unavailable");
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
    impl_->stats = {};
    impl_->initialized = false;
#endif
}

bool EcsBridge::initialized() const noexcept {
#if !defined(HBN_HAS_HBG)
    return false;
#else
    return impl_->initialized;
#endif
}

bool EcsBridge::update(World& world, std::string* error) {
#if !defined(HBN_HAS_HBG)
    (void)world;
    return fail(error, "hbg renderer is unavailable");
#else
    if (!impl_->initialized) {
        return fail(error, "render ECS bridge is not initialized");
    }

    hbg::ecs_render::extractAll(world.registry(), impl_->renderWorld, true);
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
