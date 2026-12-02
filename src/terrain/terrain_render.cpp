#include <hbn/terrain/terrain_render.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <hbn/asset/render_assets.hpp>
#include <hbn/terrain/terrain_atlas.hpp>
#include <hbn/terrain/terrain_chunk.hpp>
#include <hbn/terrain/terrain_service.hpp>

namespace hbn::terrain {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

} // namespace

bool registerTerrainAtlasMaterial(asset::RenderAssetRegistry& assets,
                                  const TerrainAtlasImage& atlas, const asset::AssetGuid albedoGuid,
                                  const asset::AssetGuid normalGuid,
                                  const asset::AssetGuid materialGuid, std::string* error) {
    const std::size_t expected = static_cast<std::size_t>(atlas.width) * atlas.height * 4;
    if (!albedoGuid.valid() || !materialGuid.valid() || atlas.width == 0 || atlas.height == 0 ||
        atlas.albedo.size() != expected || (atlas.hasNormal() && atlas.normal.size() != expected)) {
        return fail(error, "terrain atlas image is invalid");
    }
    if (atlas.hasNormal() && (!normalGuid.valid() || normalGuid == albedoGuid)) {
        return fail(error, "terrain atlas normal requires a distinct valid guid");
    }

    asset::ProceduralImageDesc albedo;
    albedo.name = "terrain.atlas.albedo";
    albedo.usage = asset::TextureUsage::TerrainAtlas;
    albedo.width = atlas.width;
    albedo.height = atlas.height;
    albedo.pixels = atlas.albedo;
    if (!assets.addProceduralImage(albedoGuid, albedo, error)) {
        return false;
    }
    if (atlas.hasNormal()) {
        asset::ProceduralImageDesc normal;
        normal.name = "terrain.atlas.normal";
        normal.usage = asset::TextureUsage::TerrainAtlas;
        normal.width = atlas.width;
        normal.height = atlas.height;
        normal.pixels = atlas.normal;
        if (!assets.addProceduralImage(normalGuid, normal, error)) {
            return false;
        }
    }

    asset::ProceduralMaterialDesc material;
    material.name = "terrain.atlas.material";
    material.baseColorTexture = albedoGuid;
    material.normalTexture = atlas.hasNormal() ? normalGuid : asset::AssetGuid{};
    material.roughness = 0.9f;
    material.unlit = false;
    material.doubleSided = false;
    return assets.addProceduralMaterial(materialGuid, material, error);
}

bool registerTerrainChunkMesh(asset::RenderAssetRegistry& assets, const TerrainChunkMesh& mesh,
                              const asset::AssetGuid meshGuid, const asset::AssetGuid materialGuid,
                              std::string* error) {
    if (!meshGuid.valid() || !materialGuid.valid()) {
        return fail(error, "terrain mesh and material GUIDs are required");
    }
    if (mesh.vertices.empty() || mesh.indices.empty()) {
        return fail(error, "terrain chunk mesh is empty");
    }

    std::vector<asset::ProceduralVertex> vertices;
    vertices.reserve(mesh.vertices.size());
    for (const TerrainVertex& source : mesh.vertices) {
        asset::ProceduralVertex vertex;
        vertex.position = source.position;
        vertex.normal = source.normal;
        vertex.uv = source.uv;
        vertices.push_back(vertex);
    }

    asset::ProceduralMeshDesc desc;
    desc.name = "terrain.chunk";
    desc.vertices = vertices;
    desc.indices = mesh.indices;
    desc.material = materialGuid;
    return assets.addProceduralMesh(meshGuid, desc, error);
}

bool registerTerrainChunkLods(asset::RenderAssetRegistry& assets, const TerrainService& service,
                              const std::span<const asset::AssetGuid> meshGuids,
                              const asset::AssetGuid materialGuid, const float skirtDepth,
                              std::string* error) {
    if (meshGuids.empty() || meshGuids.size() > kTerrainLodLevels) {
        return fail(error, "terrain LOD GUID count is out of range");
    }
    for (std::size_t index = 0; index < meshGuids.size(); ++index) {
        if (!meshGuids[index].valid()) {
            return fail(error, "terrain LOD GUID is invalid");
        }
        for (std::size_t previous = 0; previous < index; ++previous) {
            if (meshGuids[previous] == meshGuids[index]) {
                return fail(error, "terrain LOD GUIDs must be unique");
            }
        }
        const float depth =
            skirtDepth > 0.0f
                ? skirtDepth
                : terrainSeamSkirtDepth(service.heightfield(), service.asset().heightScale,
                                        static_cast<std::uint32_t>(index));
        TerrainChunkMesh mesh;
        if (!service.buildChunkMesh(static_cast<std::uint32_t>(index), depth, mesh, error)) {
            return false;
        }
        if (!registerTerrainChunkMesh(assets, mesh, meshGuids[index], materialGuid, error)) {
            return false;
        }
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

namespace {

struct TerrainChunkKeyHash {
    std::size_t operator()(const TerrainChunkKey& key) const noexcept {
        std::uint64_t value =
            (static_cast<std::uint64_t>(static_cast<std::uint32_t>(key.x)) << 32) |
            static_cast<std::uint32_t>(key.z);
        value ^= value >> 33;
        value *= 0xff51afd7ed558ccdULL;
        value ^= value >> 33;
        return static_cast<std::size_t>(value);
    }
};

std::uint64_t mixHash(std::uint64_t value) noexcept {
    value ^= value >> 30;
    value *= 0xbf58476d1ce4e5b9ULL;
    value ^= value >> 27;
    value *= 0x94d049bb133111ebULL;
    value ^= value >> 31;
    return value;
}

asset::AssetGuid deriveTerrainMeshGuid(const asset::AssetGuid& base,
                                       const std::uint32_t lod) noexcept {
    std::uint64_t first = 1469598103934665603ULL;
    std::uint64_t second = 1099511628211ULL;
    for (const std::uint8_t byte : base.bytes) {
        first = (first ^ byte) * 1099511628211ULL;
        second = (second + byte) * 1099511628211ULL;
    }
    first = mixHash(first ^ (static_cast<std::uint64_t>(lod) + 0x9e3779b97f4a7c15ULL));
    second = mixHash(second + (static_cast<std::uint64_t>(lod) * 0x9e3779b97f4a7c15ULL));

    asset::AssetGuid result{};
    for (std::size_t index = 0; index < 8; ++index) {
        result.bytes[index] = static_cast<std::uint8_t>(first >> (index * 8));
        result.bytes[index + 8] = static_cast<std::uint8_t>(second >> (index * 8));
    }
    if (!result.valid()) {
        result.bytes[15] = 1;
    }
    return result;
}

asset::AssetGuid deriveTerrainAtlasGuid(const asset::AssetGuid& base, const std::uint32_t slot,
                                        const std::uint32_t kind) noexcept {
    return deriveTerrainMeshGuid(base, 0x10000000U + slot * 4U + kind);
}

std::uint64_t terrainCellId(const TerrainChunkKey key) noexcept {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(key.x)) << 32u) |
           static_cast<std::uint32_t>(key.z);
}

struct TerrainChunkEntry {
    TerrainService service;
    asset::AssetGuid baseGuid{};
    asset::AssetGuid material{};
    asset::AssetGuid atlasAlbedo{};
    asset::AssetGuid atlasNormal{};
    std::uint64_t atlasCell = 0;
    std::array<asset::AssetGuid, kTerrainLodLevels> meshGuids{};
    std::array<bool, kTerrainLodLevels> built{};
    std::uint32_t activeLod = 0;
    std::uint32_t atlasSlot = std::numeric_limits<std::uint32_t>::max();
    bool hasActive = false;
};

bool validateRenderConfig(const TerrainChunkRenderConfig& config, std::string* error) {
    if (config.maxActiveChunks == 0) {
        return fail(error, "terrain chunk budget must be positive");
    }
    if (!std::isfinite(config.hysteresis) || config.hysteresis < 0.0f) {
        return fail(error, "terrain LOD hysteresis is invalid");
    }
    for (std::size_t index = 0; index < config.lodDistances.size(); ++index) {
        const float distance = config.lodDistances[index];
        if (!std::isfinite(distance) || distance <= 0.0f ||
            (index > 0 && distance < config.lodDistances[index - 1])) {
            return fail(error, "terrain LOD distances are invalid");
        }
    }
    return true;
}

} // namespace

struct TerrainChunkRenderCache::Impl {
    asset::RenderAssetRegistry* assets = nullptr;
    asset::AssetGuid material{};
    TerrainChunkRenderConfig config{};
    TerrainChunkAtlasConfig atlasConfig{};
    std::vector<bool> atlasSlots;
    std::unordered_map<TerrainChunkKey, TerrainChunkEntry, TerrainChunkKeyHash> chunks;
    TerrainChunkRenderStats stats{};
    bool atlasEnabled = false;
    bool initialized = false;

    std::uint32_t acquireAtlasSlot() noexcept {
        for (std::uint32_t index = 0; index < atlasSlots.size(); ++index) {
            if (!atlasSlots[index]) {
                atlasSlots[index] = true;
                return index;
            }
        }
        return std::numeric_limits<std::uint32_t>::max();
    }

    void releaseAtlasSlot(const std::uint32_t slot) noexcept {
        if (slot < atlasSlots.size()) {
            atlasSlots[slot] = false;
        }
    }
};

TerrainChunkRenderCache::TerrainChunkRenderCache() : impl_(std::make_unique<Impl>()) {}
TerrainChunkRenderCache::~TerrainChunkRenderCache() = default;

bool TerrainChunkRenderCache::initialize(asset::RenderAssetRegistry& assets,
                                         const asset::AssetGuid material,
                                         const TerrainChunkRenderConfig config,
                                         std::string* error) {
    if (!material.valid() || !assets.materialIndex(material).has_value()) {
        return fail(error, "terrain render material is not registered");
    }
    if (!validateRenderConfig(config, error)) {
        return false;
    }

    impl_->assets = &assets;
    impl_->material = material;
    impl_->config = config;
    impl_->atlasConfig = {};
    impl_->atlasSlots.clear();
    impl_->chunks.clear();
    impl_->stats = {};
    impl_->atlasEnabled = false;
    impl_->initialized = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool TerrainChunkRenderCache::initializeAtlas(asset::RenderAssetRegistry& assets,
                                              TerrainChunkAtlasConfig atlas,
                                              const TerrainChunkRenderConfig config,
                                              std::string* error) {
    if (!atlas.baseGuid.valid()) {
        return fail(error, "terrain atlas base GUID is invalid");
    }
    if (atlas.layers.empty() || atlas.layers.size() > kTerrainMaxLayers || atlas.resolution == 0 ||
        atlas.resolution > kTerrainMaxResolution) {
        return fail(error, "terrain atlas configuration is invalid");
    }
    if (!validateRenderConfig(config, error)) {
        return false;
    }

    impl_->assets = &assets;
    impl_->material = {};
    impl_->config = config;
    impl_->atlasConfig = std::move(atlas);
    impl_->atlasSlots.assign(config.maxActiveChunks, false);
    impl_->chunks.clear();
    impl_->stats = {};
    impl_->atlasEnabled = true;
    impl_->initialized = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool TerrainChunkRenderCache::addChunk(const TerrainChunkKey key, TerrainService service,
                                       const asset::AssetGuid baseGuid, std::string* error) {
    if (!impl_->initialized || impl_->assets == nullptr) {
        return fail(error, "terrain render cache is not initialized");
    }
    if (!service.ready()) {
        return fail(error, "terrain chunk service is not configured");
    }
    if (!baseGuid.valid()) {
        return fail(error, "terrain chunk base GUID is invalid");
    }
    if (impl_->chunks.size() >= impl_->config.maxActiveChunks) {
        return fail(error, "terrain active chunk budget is exhausted");
    }
    for (const auto& [existingKey, existing] : impl_->chunks) {
        (void)existingKey;
        if (existing.baseGuid == baseGuid) {
            return fail(error, "terrain chunk base GUID is already active");
        }
    }
    if (impl_->chunks.find(key) != impl_->chunks.end()) {
        return fail(error, "terrain chunk is already active");
    }

    std::uint32_t atlasSlot = std::numeric_limits<std::uint32_t>::max();
    asset::AssetGuid atlasMaterial{};
    asset::AssetGuid atlasAlbedo{};
    asset::AssetGuid atlasNormal{};
    if (impl_->atlasEnabled) {
        if (!service.hasSplatMap()) {
            return fail(error, "terrain atlas requires a splat map");
        }
        atlasSlot = impl_->acquireAtlasSlot();
        if (atlasSlot == std::numeric_limits<std::uint32_t>::max()) {
            return fail(error, "terrain atlas slot budget is exhausted");
        }
        std::vector<TerrainAtlasLayer> atlasLayers;
        atlasLayers.reserve(impl_->atlasConfig.layers.size());
        for (const TerrainAtlasLayerSource& source : impl_->atlasConfig.layers) {
            atlasLayers.push_back(TerrainAtlasLayer{source.width, source.height, source.albedo,
                                                    source.normal, source.tiling});
        }
        TerrainAtlasImage atlas;
        if (!buildTerrainAtlas(service.splatMap(), atlasLayers, impl_->atlasConfig.resolution,
                               atlas, error)) {
            impl_->releaseAtlasSlot(atlasSlot);
            return false;
        }
        const asset::AssetGuid albedoGuid =
            deriveTerrainAtlasGuid(impl_->atlasConfig.baseGuid, atlasSlot, 0);
        const asset::AssetGuid normalGuid =
            deriveTerrainAtlasGuid(impl_->atlasConfig.baseGuid, atlasSlot, 1);
        atlasAlbedo = albedoGuid;
        atlasNormal = atlas.hasNormal() ? normalGuid : asset::AssetGuid{};
        const auto upload = [this, error](const asset::AssetGuid guid, const std::string_view name,
                                          const std::span<const std::uint8_t> pixels,
                                          const std::uint32_t width, const std::uint32_t height) {
            asset::ProceduralImageDesc desc;
            desc.name = name;
            desc.usage = asset::TextureUsage::TerrainAtlas;
            desc.width = width;
            desc.height = height;
            desc.pixels = pixels;
            if (impl_->assets->imageIndex(guid).has_value()) {
                return impl_->assets->updateProceduralImage(guid, desc, error);
            }
            return impl_->assets->addProceduralImage(guid, desc, error);
        };
        if (!upload(albedoGuid, "terrain.atlas.albedo", atlas.albedo, atlas.width, atlas.height) ||
            (atlas.hasNormal() && !upload(normalGuid, "terrain.atlas.normal", atlas.normal,
                                          atlas.width, atlas.height))) {
            impl_->releaseAtlasSlot(atlasSlot);
            return false;
        }
        asset::ProceduralMaterialDesc material;
        material.name = "terrain.atlas.material";
        material.baseColorTexture = albedoGuid;
        material.normalTexture = atlas.hasNormal() ? normalGuid : asset::AssetGuid{};
        material.roughness = 0.9f;
        material.unlit = false;
        material.doubleSided = false;
        atlasMaterial = deriveTerrainAtlasGuid(impl_->atlasConfig.baseGuid, atlasSlot, 2);
        if (!impl_->assets->addProceduralMaterial(atlasMaterial, material, error)) {
            impl_->releaseAtlasSlot(atlasSlot);
            return false;
        }
        ++impl_->stats.atlasUpdates;
    }

    TerrainChunkEntry entry;
    entry.service = std::move(service);
    entry.baseGuid = baseGuid;
    entry.material = impl_->atlasEnabled ? atlasMaterial : impl_->material;
    entry.atlasAlbedo = atlasAlbedo;
    entry.atlasNormal = atlasNormal;
    entry.atlasCell = terrainCellId(key);
    entry.atlasSlot = atlasSlot;
    for (std::uint32_t lod = 0; lod < kTerrainLodLevels; ++lod) {
        entry.meshGuids[lod] = deriveTerrainMeshGuid(baseGuid, lod);
    }
    impl_->chunks.emplace(key, std::move(entry));
    impl_->stats.chunks = impl_->chunks.size();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool TerrainChunkRenderCache::update(const Vec3 camera, std::string* error) {
    if (!impl_->initialized || impl_->assets == nullptr) {
        return fail(error, "terrain render cache is not initialized");
    }
    std::size_t builds = 0;
    for (auto& [key, entry] : impl_->chunks) {
        (void)key;
        const float halfChunk = entry.service.asset().chunkSize * 0.5f;
        const Vec3 origin = entry.service.origin();
        const float deltaX = camera.x - (origin.x + halfChunk);
        const float deltaZ = camera.z - (origin.z + halfChunk);
        const float distance = std::sqrt(deltaX * deltaX + deltaZ * deltaZ);
        if (impl_->assets != nullptr && entry.atlasAlbedo.valid()) {
            auto& residency = impl_->assets->textureResidency();
            residency.setCell(entry.atlasAlbedo, entry.atlasCell);
            residency.setTargetMipByDistance(entry.atlasAlbedo, distance, 0.0f,
                                             impl_->config.lodDistances.back());
            if (entry.atlasNormal.valid()) {
                residency.setCell(entry.atlasNormal, entry.atlasCell);
                residency.setTargetMipByDistance(entry.atlasNormal, distance, 0.0f,
                                                 impl_->config.lodDistances.back());
            }
        }
        const std::uint32_t currentLod = entry.hasActive ? entry.activeLod : 0;
        const std::uint32_t desiredLod = selectTerrainLod(distance, impl_->config.lodDistances,
                                                          currentLod, impl_->config.hysteresis);

        if (!entry.built[desiredLod]) {
            if (builds >= impl_->config.maxMeshBuildsPerUpdate) {
                ++impl_->stats.deferredBuilds;
                continue;
            }
            if (!buildLod(key, desiredLod, error)) {
                return false;
            }
            ++builds;
        }
        if (!entry.hasActive || entry.activeLod != desiredLod) {
            entry.activeLod = desiredLod;
            entry.hasActive = true;
            ++impl_->stats.lodSwitches;
        }
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool TerrainChunkRenderCache::removeChunk(const TerrainChunkKey key) {
    const auto found = impl_->chunks.find(key);
    if (found == impl_->chunks.end()) {
        return false;
    }
    if (impl_->assets != nullptr) {
        for (std::uint32_t lod = 0; lod < kTerrainLodLevels; ++lod) {
            if (!found->second.built[lod]) {
                continue;
            }
            if (impl_->assets->queueProceduralMeshRemoval(found->second.meshGuids[lod])) {
                ++impl_->stats.deferredReleases;
            }
        }
        auto& residency = impl_->assets->textureResidency();
        residency.unregisterTexture(found->second.atlasAlbedo);
        residency.unregisterTexture(found->second.atlasNormal);
    }
    impl_->releaseAtlasSlot(found->second.atlasSlot);
    impl_->chunks.erase(found);
    impl_->stats.chunks = impl_->chunks.size();
    return true;
}

void TerrainChunkRenderCache::clear() noexcept {
    if (impl_->assets != nullptr) {
        for (auto& [key, entry] : impl_->chunks) {
            (void)key;
            for (std::uint32_t lod = 0; lod < kTerrainLodLevels; ++lod) {
                if (entry.built[lod]) {
                    try {
                        (void)impl_->assets->queueProceduralMeshRemoval(entry.meshGuids[lod]);
                    } catch (...) {
                    }
                }
            }
            auto& residency = impl_->assets->textureResidency();
            residency.unregisterTexture(entry.atlasAlbedo);
            residency.unregisterTexture(entry.atlasNormal);
        }
    }
    impl_->chunks.clear();
    impl_->stats = {};
    impl_->assets = nullptr;
    impl_->material = {};
    impl_->config = {};
    impl_->atlasConfig = {};
    impl_->atlasSlots.clear();
    impl_->atlasEnabled = false;
    impl_->initialized = false;
}

bool TerrainChunkRenderCache::initialized() const noexcept { return impl_->initialized; }

std::size_t TerrainChunkRenderCache::chunkCount() const noexcept { return impl_->chunks.size(); }

const TerrainChunkRenderStats& TerrainChunkRenderCache::stats() const noexcept {
    return impl_->stats;
}

std::optional<asset::AssetGuid> TerrainChunkRenderCache::meshGuid(const TerrainChunkKey key,
                                                                  const std::uint32_t lod) const {
    const auto found = impl_->chunks.find(key);
    if (found == impl_->chunks.end() || lod >= kTerrainLodLevels) {
        return std::nullopt;
    }
    return found->second.meshGuids[lod];
}

std::optional<asset::AssetGuid>
TerrainChunkRenderCache::activeMesh(const TerrainChunkKey key) const {
    const auto found = impl_->chunks.find(key);
    if (found == impl_->chunks.end() || !found->second.hasActive) {
        return std::nullopt;
    }
    const TerrainChunkEntry& entry = found->second;
    return entry.meshGuids[entry.activeLod];
}

std::optional<std::uint32_t> TerrainChunkRenderCache::activeLod(const TerrainChunkKey key) const {
    const auto found = impl_->chunks.find(key);
    if (found == impl_->chunks.end() || !found->second.hasActive) {
        return std::nullopt;
    }
    return found->second.activeLod;
}

std::optional<asset::AssetGuid> TerrainChunkRenderCache::material(const TerrainChunkKey key) const {
    const auto found = impl_->chunks.find(key);
    if (found == impl_->chunks.end() || !found->second.material.valid()) {
        return std::nullopt;
    }
    return found->second.material;
}

std::optional<TerrainChunkAtlasImages>
TerrainChunkRenderCache::atlasImages(const TerrainChunkKey key) const {
    const auto found = impl_->chunks.find(key);
    if (found == impl_->chunks.end() || !found->second.atlasAlbedo.valid()) {
        return std::nullopt;
    }
    return TerrainChunkAtlasImages{found->second.atlasAlbedo, found->second.atlasNormal};
}

bool TerrainChunkRenderCache::buildLod(const TerrainChunkKey key, const std::uint32_t lod,
                                       std::string* error) {
    const auto found = impl_->chunks.find(key);
    if (found == impl_->chunks.end() || lod >= kTerrainLodLevels) {
        return fail(error, "terrain chunk LOD build target is invalid");
    }
    TerrainChunkEntry& entry = found->second;
    if (entry.built[lod]) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    if (impl_->assets == nullptr) {
        return fail(error, "terrain render cache has no asset registry");
    }
    TerrainChunkMesh mesh;
    const float depth = impl_->config.skirtDepth > 0.0f
                            ? impl_->config.skirtDepth
                            : terrainSeamSkirtDepth(entry.service.heightfield(),
                                                    entry.service.asset().heightScale, lod);
    if (!entry.service.buildChunkMesh(lod, depth, mesh, error)) {
        return false;
    }
    if (!registerTerrainChunkMesh(*impl_->assets, mesh, entry.meshGuids[lod], entry.material,
                                  error)) {
        return false;
    }
    entry.built[lod] = true;
    ++impl_->stats.builtMeshes;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace hbn::terrain
