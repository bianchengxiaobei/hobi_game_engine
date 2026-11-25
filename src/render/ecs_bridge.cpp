#include <hbn/render/ecs_bridge.hpp>

#include <hbn/world/world.hpp>

#include <utility>

#if defined(HBN_HAS_HBG)
#include <bgfx/bgfx.h>
#include <ecs_render/batch_builder.h>
#include <ecs_render/batch_table.h>
#include <ecs_render/extraction.h>
#include <ecs_render/graphics_archetype.h>
#include <ecs_render/instance_batch_allocator.h>
#include <ecs_render/instance_store.h>
#include <gfx/buffer.h>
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
    impl_->builder.reset();
    impl_->table.reset();
    impl_->allocator.reset();
    impl_->store.shutdown();
    impl_->archetypes.clear();
    impl_->renderWorld.clear();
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

    const hbg::ecs_render::BatchTableStats tableStats = impl_->table->stats();
    impl_->stats.liveEntities = impl_->renderWorld.liveCount();
    impl_->stats.batches = tableStats.activeBatches;
    impl_->stats.slotsWritten = impl_->builder->slotsWritten();
    impl_->stats.bytesWritten = static_cast<std::size_t>(impl_->builder->bytesWritten());
    return true;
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
