#include <hbn/vegetation/vegetation_render_system.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <hbn/asset/render_assets.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/world.hpp>

namespace hbn::vegetation {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

std::uint64_t splitmix64(std::uint64_t value) noexcept {
    value += 0x9e3779b97f4a7c15ULL;
    value = (value ^ (value >> 30U)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27U)) * 0x94d049bb133111ebULL;
    return value ^ (value >> 31U);
}

asset::AssetGuid deriveMeshGuid(const asset::AssetGuid& base, const VegetationChunkKey key,
                                const std::uint32_t lod, const std::uint32_t group) noexcept {
    std::uint64_t first = 1469598103934665603ULL;
    std::uint64_t second = 1099511628211ULL;
    for (const std::uint8_t byte : base.bytes) {
        first = (first ^ byte) * 1099511628211ULL;
        second = (second + byte) * 1099511628211ULL;
    }
    const std::uint64_t values[4] = {key.x, key.z, lod, group};
    for (const std::uint64_t value : values) {
        first = splitmix64(first ^ (value + 0x9e3779b97f4a7c15ULL));
        second = splitmix64(second + value * 0x9e3779b97f4a7c15ULL);
    }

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

struct KeyHash {
    std::size_t operator()(const VegetationChunkKey key) const noexcept {
        return static_cast<std::size_t>((static_cast<std::uint64_t>(key.x) << 32U) | key.z);
    }
};

struct ChunkGroup {
    asset::AssetGuid material{};
    std::array<asset::AssetGuid, kVegetationMaxLods> meshGuids{};
    std::array<bool, kVegetationMaxLods> built{};
    std::array<bool, kVegetationMaxLods> empty{};
    PersistentId id{};
    std::uint32_t activeLod = 0;
    bool hasActive = false;
    bool disabled = false;
};

struct ChunkEntry {
    VegetationChunk chunk{};
    std::vector<ChunkGroup> groups;
    std::vector<std::uint32_t> instanceGroups;
};

struct ChunkCenter {
    float x = 0.0f;
    float z = 0.0f;
};

ChunkCenter centerOf(const VegetationChunk& chunk) noexcept {
    if (chunk.boundsMax.x > chunk.boundsMin.x || chunk.boundsMax.z > chunk.boundsMin.z) {
        return ChunkCenter{(chunk.boundsMin.x + chunk.boundsMax.x) * 0.5f,
                           (chunk.boundsMin.z + chunk.boundsMax.z) * 0.5f};
    }
    return ChunkCenter{};
}

std::uint32_t selectLod(const float distance, const std::vector<float>& distances,
                        const std::uint32_t currentLod, const float hysteresis) noexcept {
    for (std::uint32_t lod = 0; lod < distances.size(); ++lod) {
        const float threshold = distances[lod] + (lod == currentLod ? hysteresis : 0.0f);
        if (distance <= threshold) {
            return lod;
        }
    }
    return static_cast<std::uint32_t>(distances.size() - 1);
}

bool validatePrototype(const VegetationPrototype& prototype, std::string* error) {
    if (prototype.vertices.empty() || prototype.indices.empty()) {
        return fail(error, "vegetation prototype requires vertices and indices");
    }
    if (prototype.indices.size() % 3 != 0) {
        return fail(error, "vegetation prototype indices must form triangles");
    }
    for (const std::uint32_t index : prototype.indices) {
        if (index >= prototype.vertices.size()) {
            return fail(error, "vegetation prototype index is out of range");
        }
    }
    return true;
}

void setVisible(World& world, ChunkGroup& group, const bool visible) {
    if (!group.id.valid()) {
        return;
    }
    const entt::entity entity = world.lookup(group.id);
    if (entity == entt::null) {
        return;
    }
    if (visible && group.disabled) {
        world.commands().removeComponent<Disabled>(entity);
        group.disabled = false;
    } else if (!visible && !group.disabled) {
        world.commands().addComponent<Disabled>(entity, Disabled{1});
        group.disabled = true;
    }
}

void hideGroups(World& world, ChunkEntry& entry) {
    for (ChunkGroup& group : entry.groups) {
        setVisible(world, group, false);
    }
}

std::uint32_t currentLod(const ChunkEntry& entry) noexcept {
    for (const ChunkGroup& group : entry.groups) {
        if (group.hasActive) {
            return group.activeLod;
        }
    }
    return 0;
}

VegetationChunk groupChunk(const ChunkEntry& entry, const std::uint32_t groupIndex) {
    VegetationChunk chunk;
    chunk.x = entry.chunk.x;
    chunk.z = entry.chunk.z;
    chunk.boundsMin = entry.chunk.boundsMin;
    chunk.boundsMax = entry.chunk.boundsMax;
    chunk.instances.reserve(entry.chunk.instances.size());
    for (std::size_t index = 0; index < entry.chunk.instances.size(); ++index) {
        if (entry.instanceGroups[index] == groupIndex) {
            chunk.instances.push_back(entry.chunk.instances[index]);
        }
    }
    return chunk;
}

} // namespace

struct VegetationChunkRenderSystem::Impl {
    asset::RenderAssetRegistry* assets = nullptr;
    asset::AssetGuid baseGuid{};
    asset::AssetGuid material{};
    VegetationRenderConfig config{};
    VegetationPrototypeTable prototypes;
    std::unordered_map<VegetationChunkKey, ChunkEntry, KeyHash> chunks;
    VegetationChunkRenderStats stats{};
    bool initialized = false;

    asset::AssetGuid materialFor(const VegetationInstance& instance) const noexcept {
        if (instance.layer < prototypes.size() &&
            instance.species < prototypes[instance.layer].size()) {
            const asset::AssetGuid groupMaterial =
                prototypes[instance.layer][instance.species].material;
            if (groupMaterial.valid()) {
                return groupMaterial;
            }
        }
        return material;
    }

    std::uint32_t groupFor(ChunkEntry& entry, const asset::AssetGuid groupMaterial) {
        for (std::uint32_t index = 0; index < static_cast<std::uint32_t>(entry.groups.size());
             ++index) {
            if (entry.groups[index].material == groupMaterial) {
                return index;
            }
        }
        ChunkGroup group;
        group.material = groupMaterial;
        entry.groups.push_back(group);
        return static_cast<std::uint32_t>(entry.groups.size() - 1);
    }
};

VegetationChunkRenderSystem::VegetationChunkRenderSystem() : impl_(std::make_unique<Impl>()) {}
VegetationChunkRenderSystem::~VegetationChunkRenderSystem() = default;

bool VegetationChunkRenderSystem::initialize(asset::RenderAssetRegistry& assets,
                                             const asset::AssetGuid baseGuid,
                                             const asset::AssetGuid material,
                                             VegetationRenderConfig config, std::string* error) {
    if (impl_->initialized) {
        return fail(error, "vegetation render system is already initialized");
    }
    if (!baseGuid.valid() || !material.valid()) {
        return fail(error, "vegetation render system requires base and material GUIDs");
    }
    if (config.lodDistances.empty() || config.lodDistances.size() > kVegetationMaxLods) {
        return fail(error, "vegetation lodDistances must contain 1 to 4 entries");
    }
    for (std::size_t index = 0; index < config.lodDistances.size(); ++index) {
        if (!(config.lodDistances[index] > 0.0f) ||
            (index != 0 && config.lodDistances[index] < config.lodDistances[index - 1])) {
            return fail(error, "vegetation lodDistances must be positive and non-decreasing");
        }
    }
    if (!(config.drawDistance > 0.0f) || !(config.hysteresis >= 0.0f) ||
        config.maxMeshBuildsPerUpdate == 0) {
        return fail(error, "vegetation render config is invalid");
    }

    impl_->assets = &assets;
    impl_->baseGuid = baseGuid;
    impl_->material = material;
    impl_->config = std::move(config);
    impl_->prototypes.clear();
    impl_->chunks.clear();
    impl_->stats = {};
    impl_->initialized = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool VegetationChunkRenderSystem::setPrototype(const std::uint32_t layer,
                                               const std::uint32_t species,
                                               VegetationPrototype prototype, std::string* error) {
    if (!impl_->initialized) {
        return fail(error, "vegetation render system is not initialized");
    }
    if (layer >= kVegetationMaxRenderLayers || species >= kVegetationMaxSpeciesPerLayer) {
        return fail(error, "vegetation prototype layer or species is out of range");
    }
    if (!validatePrototype(prototype, error)) {
        return false;
    }
    if (impl_->prototypes.size() <= layer) {
        impl_->prototypes.resize(layer + 1);
    }
    if (impl_->prototypes[layer].size() <= species) {
        impl_->prototypes[layer].resize(species + 1);
    }
    impl_->prototypes[layer][species] = std::move(prototype);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool VegetationChunkRenderSystem::addChunk(World& world, VegetationChunk chunk,
                                           std::string* error) {
    const VegetationChunkKey key{chunk.x, chunk.z};
    return addChunk(world, std::move(chunk), key, error);
}

bool VegetationChunkRenderSystem::addChunk(World& world, VegetationChunk chunk,
                                           const VegetationChunkKey key, std::string* error) {
    (void)world;
    if (!impl_->initialized) {
        return fail(error, "vegetation render system is not initialized");
    }
    if (impl_->chunks.contains(key)) {
        return fail(error, "vegetation chunk already exists");
    }

    ChunkEntry entry;
    entry.chunk = std::move(chunk);
    entry.instanceGroups.resize(entry.chunk.instances.size());
    for (std::size_t index = 0; index < entry.chunk.instances.size(); ++index) {
        entry.instanceGroups[index] =
            impl_->groupFor(entry, impl_->materialFor(entry.chunk.instances[index]));
    }
    for (std::uint32_t group = 0; group < entry.groups.size(); ++group) {
        for (std::uint32_t lod = 0; lod < kVegetationMaxLods; ++lod) {
            entry.groups[group].meshGuids[lod] = deriveMeshGuid(impl_->baseGuid, key, lod, group);
        }
    }
    impl_->chunks.emplace(key, std::move(entry));
    impl_->stats.chunks = impl_->chunks.size();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool VegetationChunkRenderSystem::update(World& world, const Vec3 camera, std::string* error) {
    if (!impl_->initialized || impl_->assets == nullptr) {
        return fail(error, "vegetation render system is not initialized");
    }

    impl_->stats.visibleChunks = 0;
    impl_->stats.culled = 0;
    impl_->stats.visibleInstances = 0;
    impl_->stats.budgetCulled = 0;

    struct Candidate {
        float distance = 0.0f;
        VegetationChunkKey key{};
        std::size_t instances = 0;
    };
    std::vector<Candidate> candidates;
    candidates.reserve(impl_->chunks.size());
    for (auto& [key, entry] : impl_->chunks) {
        if (entry.chunk.instances.empty() || entry.groups.empty()) {
            hideGroups(world, entry);
            continue;
        }
        const ChunkCenter center = centerOf(entry.chunk);
        const float deltaX = camera.x - center.x;
        const float deltaZ = camera.z - center.z;
        const float distance = std::sqrt(deltaX * deltaX + deltaZ * deltaZ);
        if (distance > impl_->config.drawDistance) {
            hideGroups(world, entry);
            ++impl_->stats.culled;
            continue;
        }
        candidates.push_back(Candidate{distance, key, entry.chunk.instances.size()});
    }

    std::sort(candidates.begin(), candidates.end(), [](const Candidate& lhs, const Candidate& rhs) {
        if (lhs.distance != rhs.distance) {
            return lhs.distance < rhs.distance;
        }
        if (lhs.key.x != rhs.key.x) {
            return lhs.key.x < rhs.key.x;
        }
        return lhs.key.z < rhs.key.z;
    });

    std::size_t builds = 0;
    std::size_t usedInstances = 0;
    for (const Candidate& candidate : candidates) {
        auto found = impl_->chunks.find(candidate.key);
        if (found == impl_->chunks.end()) {
            continue;
        }
        ChunkEntry& entry = found->second;
        if (impl_->config.maxVisibleInstances != 0 &&
            candidate.instances > impl_->config.maxVisibleInstances - usedInstances) {
            hideGroups(world, entry);
            ++impl_->stats.budgetCulled;
            continue;
        }
        usedInstances += candidate.instances;

        const std::uint32_t desiredLod = selectLod(candidate.distance, impl_->config.lodDistances,
                                                   currentLod(entry), impl_->config.hysteresis);
        bool chunkVisible = false;
        for (std::uint32_t groupIndex = 0; groupIndex < entry.groups.size(); ++groupIndex) {
            ChunkGroup& group = entry.groups[groupIndex];
            if (!group.built[desiredLod]) {
                if (builds >= impl_->config.maxMeshBuildsPerUpdate) {
                    if (group.hasActive) {
                        chunkVisible = true;
                    }
                    continue;
                }
                VegetationChunk chunk = groupChunk(entry, groupIndex);
                VegetationChunkMesh mesh;
                if (!buildVegetationChunkMesh(chunk, impl_->prototypes, desiredLod,
                                              1U << desiredLod, mesh, error)) {
                    return false;
                }
                ++builds;
                if (mesh.emittedInstances == 0 || mesh.indices.empty()) {
                    group.built[desiredLod] = true;
                    group.empty[desiredLod] = true;
                    setVisible(world, group, false);
                    continue;
                }
                asset::ProceduralMeshDesc desc;
                desc.name = "vegetation.chunk";
                desc.vertices = mesh.vertices;
                desc.indices = mesh.indices;
                desc.material = group.material;
                if (!impl_->assets->addProceduralMesh(group.meshGuids[desiredLod], desc, error)) {
                    return false;
                }
                group.built[desiredLod] = true;
                ++impl_->stats.builtMeshes;
            }
            if (group.empty[desiredLod]) {
                setVisible(world, group, false);
                continue;
            }

            MeshRenderer renderer;
            renderer.mesh = group.meshGuids[desiredLod];
            renderer.materials = {group.material};
            renderer.castShadows = false;
            renderer.receiveShadows = true;

            if (group.id.valid()) {
                const entt::entity entity = world.lookup(group.id);
                if (entity == entt::null) {
                    group.id = {};
                    group.hasActive = false;
                    group.disabled = false;
                    continue;
                }
                if (!group.hasActive || group.activeLod != desiredLod) {
                    world.commands().addComponent<MeshRenderer>(entity, renderer);
                    group.activeLod = desiredLod;
                    group.hasActive = true;
                    ++impl_->stats.meshUpdates;
                    ++impl_->stats.lodSwitches;
                }
                setVisible(world, group, true);
                chunkVisible = true;
                continue;
            }

            const PersistentId id =
                world.commands().create({}, [&world, renderer](const entt::entity entity) {
                    world.registry().emplace<LocalTransform>(entity, LocalTransform{});
                    world.registry().emplace<MeshRenderer>(entity, renderer);
                });
            if (!id.valid()) {
                continue;
            }
            group.id = id;
            group.activeLod = desiredLod;
            group.hasActive = true;
            group.disabled = false;
            ++impl_->stats.entities;
            ++impl_->stats.meshUpdates;
            ++impl_->stats.lodSwitches;
            chunkVisible = true;
        }
        if (chunkVisible) {
            ++impl_->stats.visibleChunks;
        }
    }
    impl_->stats.visibleInstances = usedInstances;

    if (error != nullptr) {
        error->clear();
    }
    return true;
}
bool VegetationChunkRenderSystem::removeChunk(World& world, const VegetationChunkKey key) {
    const auto found = impl_->chunks.find(key);
    if (found == impl_->chunks.end()) {
        return false;
    }
    ChunkEntry& entry = found->second;
    for (ChunkGroup& group : entry.groups) {
        if (group.id.valid()) {
            world.commands().destroy(group.id);
            if (impl_->stats.entities > 0) {
                --impl_->stats.entities;
            }
        }
        for (std::uint32_t lod = 0; lod < kVegetationMaxLods; ++lod) {
            if (group.built[lod] && !group.empty[lod] && impl_->assets != nullptr) {
                (void)impl_->assets->queueProceduralMeshRemoval(group.meshGuids[lod]);
            }
        }
    }
    impl_->chunks.erase(found);
    impl_->stats.chunks = impl_->chunks.size();
    return true;
}

void VegetationChunkRenderSystem::releasePrototypeRange(const std::uint32_t firstLayer,
                                                        const std::uint32_t layerCount) noexcept {
    if (layerCount == 0 || firstLayer >= impl_->prototypes.size()) {
        return;
    }
    const std::size_t end =
        std::min(impl_->prototypes.size(), static_cast<std::size_t>(firstLayer) + layerCount);
    for (std::size_t layer = firstLayer; layer < end; ++layer) {
        impl_->prototypes[layer].clear();
    }
    while (!impl_->prototypes.empty() && impl_->prototypes.back().empty()) {
        impl_->prototypes.pop_back();
    }
}

void VegetationChunkRenderSystem::shutdown(World& world) {
    for (auto& [key, entry] : impl_->chunks) {
        (void)key;
        for (ChunkGroup& group : entry.groups) {
            if (group.id.valid()) {
                world.commands().destroy(group.id);
            }
            for (std::uint32_t lod = 0; lod < kVegetationMaxLods; ++lod) {
                if (group.built[lod] && !group.empty[lod] && impl_->assets != nullptr) {
                    (void)impl_->assets->queueProceduralMeshRemoval(group.meshGuids[lod]);
                }
            }
        }
    }
    impl_->chunks.clear();
    impl_->prototypes.clear();
    impl_->assets = nullptr;
    impl_->baseGuid = {};
    impl_->material = {};
    impl_->stats = {};
    impl_->initialized = false;
}

bool VegetationChunkRenderSystem::initialized() const noexcept { return impl_->initialized; }

std::size_t VegetationChunkRenderSystem::chunkCount() const noexcept {
    return impl_->chunks.size();
}

const VegetationChunkRenderStats& VegetationChunkRenderSystem::stats() const noexcept {
    return impl_->stats;
}

std::optional<asset::AssetGuid>
VegetationChunkRenderSystem::activeMesh(const VegetationChunkKey key,
                                        const std::size_t groupIndex) const {
    const auto found = impl_->chunks.find(key);
    if (found == impl_->chunks.end() || groupIndex >= found->second.groups.size()) {
        return std::nullopt;
    }
    const ChunkGroup& group = found->second.groups[groupIndex];
    if (!group.hasActive || !group.built[group.activeLod] || group.empty[group.activeLod]) {
        return std::nullopt;
    }
    return group.meshGuids[group.activeLod];
}

std::optional<std::uint32_t>
VegetationChunkRenderSystem::activeLod(const VegetationChunkKey key,
                                       const std::size_t groupIndex) const {
    const auto found = impl_->chunks.find(key);
    if (found == impl_->chunks.end() || groupIndex >= found->second.groups.size() ||
        !found->second.groups[groupIndex].hasActive) {
        return std::nullopt;
    }
    return found->second.groups[groupIndex].activeLod;
}

asset::AssetGuid VegetationChunkRenderSystem::meshGuid(const VegetationChunkKey key,
                                                       const std::uint32_t lod,
                                                       const std::uint32_t group) const {
    if (!impl_->baseGuid.valid() || lod >= kVegetationMaxLods) {
        return {};
    }
    return deriveMeshGuid(impl_->baseGuid, key, lod, group);
}

std::size_t VegetationChunkRenderSystem::groupCount(const VegetationChunkKey key) const noexcept {
    const auto found = impl_->chunks.find(key);
    return found == impl_->chunks.end() ? 0 : found->second.groups.size();
}

} // namespace hbn::vegetation
