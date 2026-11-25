#include <hbn/render/ecs_bridge.hpp>

#include <hbn/world/world.hpp>

#include <utility>
#include <vector>

#if defined(HBN_HAS_HBG)
#include <bgfx/bgfx.h>
#include <ecs_render/batch_builder.h>
#include <ecs_render/batch_table.h>
#include <ecs_render/extraction.h>
#include <ecs_render/graphics_archetype.h>
#include <ecs_render/instance_batch_allocator.h>
#include <ecs_render/instance_store.h>
#include <ecs_render/render_world.h>
#include <gfx/buffer.h>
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

    void rebuild() {
        items_.clear();
        if (scene_ == nullptr || table_ == nullptr || store_ == nullptr ||
            renderWorld_ == nullptr) {
            return;
        }
        items_.reserve(table_->batchCount());

        for (std::uint32_t id = 0; id < table_->batchCount(); ++id) {
            const hbg::ecs_render::RenderBatch* batch = table_->batch(id);
            if (batch == nullptr || !batch->alive || batch->liveCount == 0 ||
                batch->highWater == 0 || batch->gpuAllocation.empty() ||
                batch->gpuStride != store_->stride() ||
                batch->key.meshId >= scene_->meshes.size() ||
                batch->key.materialId >= scene_->materials.size()) {
                continue;
            }

            const hbg::asset::Material& material = scene_->materials[batch->key.materialId];
            const hbg::render::RenderQueueType queueType =
                hbg::render::renderQueueType(material.renderQueue);
            if (hbg::render::isTransparentQueue(queueType)) {
                continue;
            }

            const hbg::asset::Mesh& mesh = scene_->meshes[batch->key.meshId];
            if (mesh.submeshes.empty() || mesh.submeshes.front().indexCount == 0 || mesh.hasSkin ||
                mesh.hasMorphTargets()) {
                continue;
            }
            const hbg::asset::SubMesh& submesh = mesh.submeshes.front();
            const std::uint64_t firstInstance = batch->gpuAllocation.begin / batch->gpuStride;
            if (firstInstance > UINT32_MAX) {
                continue;
            }

            hbg::render::DrawItem item;
            item.meshIndex = batch->key.meshId;
            item.subMeshIndex = 0;
            item.materialIndex = batch->key.materialId;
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
            item.batchKey = static_cast<std::uint64_t>(id) + 1u;
            item.sortKey.renderQueue = material.renderQueue;
            item.sortKey.stateKey = item.batchKey;
            applyFilter(item, table_->filter(batch->key.filterIndex));
            items_.push_back(item);
        }

        for (std::uint32_t slot = 0; slot < renderWorld_->slotCount(); ++slot) {
            if (!renderWorld_->validSlot(slot)) {
                continue;
            }
            const hbg::ecs_render::BatchId batchId = renderWorld_->batchId(slot);
            const hbg::ecs_render::RenderBatch* batch = table_->batch(batchId);
            if (batch == nullptr || !batch->alive || batch->gpuAllocation.empty() ||
                batch->gpuStride != store_->stride() ||
                batch->key.meshId >= scene_->meshes.size() ||
                batch->key.materialId >= scene_->materials.size()) {
                continue;
            }
            const hbg::asset::Material& material = scene_->materials[batch->key.materialId];
            const hbg::render::RenderQueueType queueType =
                hbg::render::renderQueueType(material.renderQueue);
            if (!hbg::render::isTransparentQueue(queueType)) {
                continue;
            }
            const hbg::asset::Mesh& mesh = scene_->meshes[batch->key.meshId];
            if (mesh.submeshes.empty() || mesh.submeshes.front().indexCount == 0 || mesh.hasSkin ||
                mesh.hasMorphTargets()) {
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
            const hbg::asset::SubMesh& submesh = mesh.submeshes.front();

            hbg::render::DrawItem item;
            item.objectIndex = slot;
            item.meshIndex = batch->key.meshId;
            item.subMeshIndex = 0;
            item.materialIndex = batch->key.materialId;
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
            item.batchKey = static_cast<std::uint64_t>(batchId) + 1u;
            item.sortKey.renderQueue = material.renderQueue;
            item.sortKey.stateKey = item.batchKey;
            applyFilter(item, table_->filter(batch->key.filterIndex));
            applyFrozenMotion(item, renderWorld_->flags()[slot]);
            items_.push_back(item);
        }
    }

    std::span<const hbg::render::DrawItem> items() const override { return items_; }

    hbg::gfx::BufferHandle instanceBuffer() const override {
        return store_ != nullptr ? store_->buffer() : hbg::gfx::BufferHandle{};
    }

    std::uint32_t instanceStride() const override {
        return store_ != nullptr ? store_->stride() : 0;
    }

    hbg::gfx::TextureHandle instancePropertyTexture(const std::uint64_t batchKey) const override {
        if (builder_ == nullptr || batchKey == 0 ||
            batchKey > static_cast<std::uint64_t>(UINT32_MAX)) {
            return {};
        }
        return builder_->instancePropertyTexture(
            static_cast<hbg::ecs_render::BatchId>(batchKey - 1u));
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
#if !defined(HBN_HAS_HBG)
    (void)config;
    return fail(error, "hbg renderer is unavailable");
#else
    if (impl_->initialized) {
        return true;
    }

    hbg::ecs_render::InstanceStoreConfig storeConfig;
    storeConfig.allocatorBytes = config.allocatorBytes;
    storeConfig.initialBufferBytes = config.initialInstanceBytes;
    storeConfig.maxBufferBytes = config.maxInstanceBytes;
    storeConfig.copyChunkBytes = config.copyChunkBytes;
    storeConfig.name = "hbn.ecsBridge";
    if (!impl_->store.initialize(nullptr, instanceLayout(), storeConfig)) {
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
        impl_->drawSource->rebuild();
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
