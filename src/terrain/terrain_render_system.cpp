#include <hbn/terrain/terrain_render_system.hpp>

#include <utility>
#include <vector>

#include <hbn/scene/components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

namespace hbn::terrain {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

struct ChunkEntity {
    TerrainChunkKey key{};
    PersistentId id{};
    asset::AssetGuid mesh{};
    asset::AssetGuid material{};
    HeightFieldCollider collision{};
    bool hasCollision = false;
};

} // namespace

struct TerrainChunkRenderSystem::Impl {
    TerrainChunkRenderCache cache;
    asset::AssetGuid material{};
    std::vector<ChunkEntity> chunks;
    TerrainChunkRenderSystemStats stats{};
};

TerrainChunkRenderSystem::TerrainChunkRenderSystem() : impl_(std::make_unique<Impl>()) {}
TerrainChunkRenderSystem::~TerrainChunkRenderSystem() = default;

bool TerrainChunkRenderSystem::initialize(asset::RenderAssetRegistry& assets,
                                          const asset::AssetGuid material,
                                          const TerrainChunkRenderConfig config,
                                          std::string* error) {
    if (impl_->cache.initialized() || !impl_->chunks.empty()) {
        return fail(error, "terrain render system is already initialized");
    }
    if (!impl_->cache.initialize(assets, material, config, error)) {
        return false;
    }
    impl_->material = material;
    impl_->chunks.clear();
    impl_->stats = {};
    return true;
}

bool TerrainChunkRenderSystem::initializeAtlas(asset::RenderAssetRegistry& assets,
                                               TerrainChunkAtlasConfig atlas,
                                               const TerrainChunkRenderConfig config,
                                               std::string* error) {
    if (impl_->cache.initialized() || !impl_->chunks.empty()) {
        return fail(error, "terrain render system is already initialized");
    }
    if (!impl_->cache.initializeAtlas(assets, std::move(atlas), config, error)) {
        return false;
    }
    impl_->material = {};
    impl_->chunks.clear();
    impl_->stats = {};
    return true;
}

bool TerrainChunkRenderSystem::addChunk(World& world, const TerrainChunkKey key,
                                        TerrainService service, const asset::AssetGuid baseGuid,
                                        std::string* error) {
    (void)world;
    if (!impl_->cache.initialized()) {
        return fail(error, "terrain render system is not initialized");
    }

    ChunkEntity entry;
    entry.key = key;
    const TerrainAsset& asset = service.asset();
    const TerrainHeightfield& heightfield = service.heightfield();
    if (asset.resolution >= 4 && heightfield.resolution == asset.resolution &&
        heightfield.heights.size() ==
            static_cast<std::size_t>(heightfield.resolution) * heightfield.resolution) {
        const float spacing = asset.chunkSize / static_cast<float>(asset.resolution - 1);
        entry.collision.sampleCount = asset.resolution;
        entry.collision.offset = service.origin();
        entry.collision.scale = {spacing, asset.heightScale, spacing};
        entry.collision.heights = heightfield.heights;
        entry.collision.layer = asset.collisionLayer;
        entry.collision.mask = asset.collisionMask;
        entry.collision.revision = 1;
        entry.hasCollision = true;
    }

    if (!impl_->cache.addChunk(key, std::move(service), baseGuid, error)) {
        return false;
    }
    impl_->chunks.push_back(std::move(entry));
    impl_->stats.chunks = impl_->chunks.size();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool TerrainChunkRenderSystem::update(World& world, const Vec3 camera, std::string* error) {
    if (!impl_->cache.initialized()) {
        return fail(error, "terrain render system is not initialized");
    }
    if (!impl_->cache.update(camera, error)) {
        return false;
    }

    for (ChunkEntity& chunk : impl_->chunks) {
        const std::optional<asset::AssetGuid> mesh = impl_->cache.activeMesh(chunk.key);
        if (!mesh.has_value()) {
            continue;
        }

        const asset::AssetGuid material =
            impl_->cache.material(chunk.key).value_or(impl_->material);
        if (!material.valid()) {
            continue;
        }
        MeshRenderer renderer;
        renderer.mesh = *mesh;
        renderer.materials = {material};
        renderer.castShadows = true;
        renderer.receiveShadows = true;

        if (chunk.id.valid()) {
            const entt::entity entity = world.lookup(chunk.id);
            if (entity == entt::null) {
                continue;
            }
            if (chunk.mesh == *mesh && chunk.material == material) {
                continue;
            }
            world.commands().addComponent<MeshRenderer>(entity, renderer);
            chunk.mesh = *mesh;
            chunk.material = material;
            ++impl_->stats.meshUpdates;
            continue;
        }

        const bool hasCollision = chunk.hasCollision;
        const HeightFieldCollider collision = chunk.collision;
        const PersistentId id = world.commands().create(
            {}, [&world, renderer, hasCollision, collision](const entt::entity entity) {
                world.registry().emplace<LocalTransform>(entity, LocalTransform{});
                world.registry().emplace<MeshRenderer>(entity, renderer);
                if (hasCollision) {
                    world.registry().emplace<HeightFieldCollider>(entity, collision);
                }
            });
        if (!id.valid()) {
            continue;
        }
        chunk.id = id;
        chunk.mesh = *mesh;
        chunk.material = material;
        ++impl_->stats.entities;
        ++impl_->stats.meshUpdates;
    }

    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool TerrainChunkRenderSystem::removeChunk(World& world, const TerrainChunkKey key) {
    for (auto it = impl_->chunks.begin(); it != impl_->chunks.end(); ++it) {
        if (!(it->key == key)) {
            continue;
        }
        if (it->id.valid()) {
            world.commands().destroy(it->id);
            if (impl_->stats.entities > 0) {
                --impl_->stats.entities;
            }
        }
        impl_->chunks.erase(it);
        impl_->stats.chunks = impl_->chunks.size();
        return impl_->cache.removeChunk(key);
    }
    return false;
}

void TerrainChunkRenderSystem::shutdown(World& world) {
    for (const ChunkEntity& chunk : impl_->chunks) {
        if (chunk.id.valid()) {
            world.commands().destroy(chunk.id);
        }
    }
    impl_->chunks.clear();
    impl_->cache.clear();
    impl_->material = {};
    impl_->stats = {};
}

bool TerrainChunkRenderSystem::initialized() const noexcept { return impl_->cache.initialized(); }

std::size_t TerrainChunkRenderSystem::chunkCount() const noexcept { return impl_->chunks.size(); }

const TerrainChunkRenderSystemStats& TerrainChunkRenderSystem::stats() const noexcept {
    return impl_->stats;
}

std::optional<asset::AssetGuid>
TerrainChunkRenderSystem::activeMesh(const TerrainChunkKey key) const {
    return impl_->cache.activeMesh(key);
}

std::optional<std::uint32_t> TerrainChunkRenderSystem::activeLod(const TerrainChunkKey key) const {
    return impl_->cache.activeLod(key);
}

std::optional<asset::AssetGuid>
TerrainChunkRenderSystem::material(const TerrainChunkKey key) const {
    return impl_->cache.material(key);
}

} // namespace hbn::terrain
