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

asset::AssetGuid derivePrototypeMeshGuid(const asset::AssetGuid& base, const std::uint32_t layer,
                                         const std::uint32_t species,
                                         const std::uint32_t lod) noexcept {
    asset::AssetGuid result = base;
    const std::uint64_t tags[3] = {0x50524f54ULL, layer, species};
    std::uint64_t state = splitmix64(0x9e3779b97f4a7c15ULL ^ lod);
    for (const std::uint64_t tag : tags) {
        state = splitmix64(state ^ (tag + 0x9e3779b97f4a7c15ULL));
    }
    std::uint64_t tail = splitmix64(state ^ 0x9e3779b97f4a7c15ULL);
    for (std::size_t index = 0; index < 8; ++index) {
        result.bytes[index] ^= static_cast<std::uint8_t>(state >> (index * 8));
        result.bytes[index + 8] ^= static_cast<std::uint8_t>(tail >> (index * 8));
    }
    if (!result.valid()) {
        result.bytes[15] = 1;
    }
    return result;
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

struct AssetGuidHash {
    std::size_t operator()(const asset::AssetGuid& guid) const noexcept {
        std::uint64_t value = 1469598103934665603ULL;
        for (const std::uint8_t byte : guid.bytes) {
            value = (value ^ byte) * 1099511628211ULL;
        }
        return static_cast<std::size_t>(value);
    }
};

std::uint64_t cellId(const VegetationChunkKey key) noexcept {
    return (static_cast<std::uint64_t>(key.x) << 32U) | key.z;
}

struct MaterialUse {
    float distance = 0.0f;
    std::uint64_t cell = 0;
};

struct ChunkGroup {
    asset::AssetGuid material{};
    std::array<asset::AssetGuid, kVegetationMaxLods> meshGuids{};
    std::array<bool, kVegetationMaxLods> built{};
    std::array<bool, kVegetationMaxLods> empty{};
    PersistentId id{};
    std::uint32_t activeLod = 0;
    float fade = 1.0f;
    bool hasActive = false;
    bool disabled = false;
    bool fading = false;
};

struct PrototypeLods {
    std::array<asset::AssetGuid, kVegetationMaxLods> meshGuids{};
    std::array<bool, kVegetationMaxLods> built{};
};

struct InstanceEntry {
    PersistentId id{};
    std::uint32_t activeLod = 0;
    float fade = 1.0f;
    bool fading = false;
};

struct ChunkEntry {
    VegetationChunk chunk{};
    std::vector<ChunkGroup> groups;
    std::vector<std::uint32_t> instanceGroups;
    std::vector<InstanceEntry> instances;
    std::vector<asset::AssetGuid> materials;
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

Quat multiply(const Quat& lhs, const Quat& rhs) noexcept {
    return Quat{lhs.w * rhs.x + lhs.x * rhs.w + lhs.y * rhs.z - lhs.z * rhs.y,
                lhs.w * rhs.y - lhs.x * rhs.z + lhs.y * rhs.w + lhs.z * rhs.x,
                lhs.w * rhs.z + lhs.x * rhs.y - lhs.y * rhs.x + lhs.z * rhs.w,
                lhs.w * rhs.w - lhs.x * rhs.x - lhs.y * rhs.y - lhs.z * rhs.z};
}

Quat yawRotation(const float radians) noexcept {
    const float half = radians * 0.5f;
    return Quat{0.0f, std::sin(half), 0.0f, std::cos(half)};
}

Quat tiltRotation(const Vec2 direction, const float radians) noexcept {
    const Vec3 axis{direction.y, 0.0f, -direction.x};
    const float half = radians * 0.5f;
    const float sine = std::sin(half);
    return Quat{axis.x * sine, axis.y * sine, axis.z * sine, std::cos(half)};
}

Vec2 normalizedWindDirection(const Vec2 direction) noexcept {
    const float length = std::sqrt(direction.x * direction.x + direction.y * direction.y);
    if (!(length > 1.0e-5f)) {
        return Vec2{1.0f, 0.0f};
    }
    return Vec2{direction.x / length, direction.y / length};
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
    if (!(prototype.windStrengthScale >= 0.0f) || !(prototype.windSpeedScale >= 0.0f)) {
        return fail(error, "vegetation prototype wind values must be non-negative");
    }
    if (prototype.lodDistances.size() > kVegetationMaxLods) {
        return fail(error, "vegetation prototype lodDistances must contain at most 4 entries");
    }
    for (std::size_t index = 0; index < prototype.lodDistances.size(); ++index) {
        if (!(prototype.lodDistances[index] > 0.0f) ||
            (index != 0 && prototype.lodDistances[index] < prototype.lodDistances[index - 1])) {
            return fail(error,
                        "vegetation prototype lodDistances must be positive and non-decreasing");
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
    std::vector<std::vector<PrototypeLods>> prototypeLods;
    std::unordered_map<VegetationChunkKey, ChunkEntry, KeyHash> chunks;
    std::unordered_map<asset::AssetGuid, std::vector<asset::AssetGuid>, AssetGuidHash>
        materialTextures;
    VegetationChunkRenderStats stats{};
    float timeSeconds = 0.0f;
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

    bool ensurePrototypeLods(const std::uint32_t layer, const std::uint32_t species,
                             std::string* error) {
        if (layer >= prototypes.size() || species >= prototypes[layer].size()) {
            return fail(error, "vegetation instance references a missing prototype");
        }
        if (prototypeLods.size() <= layer) {
            prototypeLods.resize(layer + 1);
        }
        if (prototypeLods[layer].size() <= species) {
            prototypeLods[layer].resize(species + 1);
        }
        PrototypeLods& lods = prototypeLods[layer][species];
        const VegetationPrototype& prototype = prototypes[layer][species];
        for (std::uint32_t lod = 0; lod < kVegetationMaxLods; ++lod) {
            if (lods.built[lod]) {
                continue;
            }
            const asset::AssetGuid guid = derivePrototypeMeshGuid(baseGuid, layer, species, lod);
            if (assets->meshIndex(guid).has_value()) {
                lods.meshGuids[lod] = guid;
                lods.built[lod] = true;
                continue;
            }
            VegetationPrototype decimated;
            if (!buildVegetationPrototypeLod(prototype, lod, decimated, error)) {
                return false;
            }
            asset::ProceduralMeshDesc desc;
            desc.name = "vegetation.prototype";
            desc.vertices = decimated.vertices;
            desc.indices = decimated.indices;
            desc.material = decimated.material.valid() ? decimated.material : material;
            if (!assets->addProceduralMesh(guid, desc, error)) {
                return false;
            }
            lods.meshGuids[lod] = guid;
            lods.built[lod] = true;
            ++stats.builtMeshes;
        }
        return true;
    }

    void queuePrototypeRemovals(const std::uint32_t layer,
                                const std::uint32_t layerCount) noexcept {
        if (assets == nullptr || layer >= prototypeLods.size()) {
            return;
        }
        const std::size_t end =
            std::min(prototypeLods.size(), static_cast<std::size_t>(layer) + layerCount);
        for (std::size_t current = layer; current < end; ++current) {
            for (PrototypeLods& lods : prototypeLods[current]) {
                for (std::uint32_t lod = 0; lod < kVegetationMaxLods; ++lod) {
                    if (lods.built[lod]) {
                        (void)assets->queueProceduralMeshRemoval(lods.meshGuids[lod]);
                        lods.built[lod] = false;
                    }
                }
            }
        }
    }

    void destroyInstances(World& world, ChunkEntry& entry) {
        for (InstanceEntry& instance : entry.instances) {
            if (instance.id.valid()) {
                world.commands().destroy(instance.id);
                if (stats.entities > 0) {
                    --stats.entities;
                }
            }
            instance = {};
        }
    }

    bool updateInstanced(World& world, Vec3 camera, float deltaSeconds, std::string* error);
    void updateTextureResidency(Vec3 camera);
};

VegetationChunkRenderSystem::VegetationChunkRenderSystem() : impl_(std::make_unique<Impl>()) {}
VegetationChunkRenderSystem::~VegetationChunkRenderSystem() = default;

bool VegetationChunkRenderSystem::Impl::updateInstanced(World& world, const Vec3 camera,
                                                        const float deltaSeconds,
                                                        std::string* error) {
    struct Candidate {
        float distance = 0.0f;
        VegetationChunkKey key{};
        std::size_t instances = 0;
    };
    std::vector<Candidate> candidates;
    candidates.reserve(chunks.size());
    for (auto& [key, entry] : chunks) {
        if (entry.chunk.instances.empty()) {
            destroyInstances(world, entry);
            continue;
        }
        const ChunkCenter center = centerOf(entry.chunk);
        const float deltaX = camera.x - center.x;
        const float deltaZ = camera.z - center.z;
        const float distance = std::sqrt(deltaX * deltaX + deltaZ * deltaZ);
        if (distance > config.drawDistance) {
            destroyInstances(world, entry);
            ++stats.culled;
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

    const Vec2 windDirection = normalizedWindDirection(config.windDirection);
    std::size_t usedInstances = 0;
    std::size_t visibleChunks = 0;
    for (const Candidate& candidate : candidates) {
        const auto found = chunks.find(candidate.key);
        if (found == chunks.end()) {
            continue;
        }
        ChunkEntry& entry = found->second;
        if (config.maxVisibleInstances != 0 &&
            candidate.instances > config.maxVisibleInstances - usedInstances) {
            destroyInstances(world, entry);
            ++stats.budgetCulled;
            continue;
        }
        usedInstances += candidate.instances;

        bool chunkVisible = false;
        for (std::size_t index = 0; index < entry.chunk.instances.size(); ++index) {
            const VegetationInstance& instance = entry.chunk.instances[index];
            if (instance.layer >= prototypes.size() ||
                instance.species >= prototypes[instance.layer].size()) {
                return fail(error, "vegetation instance references a missing prototype");
            }
            if (entry.instances.size() < entry.chunk.instances.size()) {
                entry.instances.resize(entry.chunk.instances.size());
            }
            InstanceEntry& state = entry.instances[index];
            const float instanceDeltaX = camera.x - instance.position.x;
            const float instanceDeltaZ = camera.z - instance.position.z;
            const float instanceDistance =
                std::sqrt(instanceDeltaX * instanceDeltaX + instanceDeltaZ * instanceDeltaZ);
            const VegetationPrototype& prototype = prototypes[instance.layer][instance.species];
            const std::vector<float>& lodDistances =
                prototype.lodDistances.empty() ? config.lodDistances : prototype.lodDistances;
            const std::uint32_t desiredLod = std::min(
                selectLod(instanceDistance, lodDistances, state.activeLod, config.hysteresis),
                kVegetationMaxLods - 1);

            if (!ensurePrototypeLods(instance.layer, instance.species, error)) {
                return false;
            }

            const asset::AssetGuid meshGuid =
                prototypeLods[instance.layer][instance.species].meshGuids[desiredLod];
            const asset::AssetGuid instanceMaterial = materialFor(instance);
            const std::uint64_t phaseHash =
                splitmix64((static_cast<std::uint64_t>(candidate.key.x) << 32U) ^ candidate.key.z ^
                           static_cast<std::uint64_t>(index));
            const float phase =
                static_cast<float>(phaseHash & 0xffffULL) / 65535.0f * 6.28318530718f;
            Quat rotation = yawRotation(instance.yawRadians);
            if (config.wind) {
                const float strength = config.windStrength * prototype.windStrengthScale;
                const float speed = config.windSpeed * prototype.windSpeedScale;
                const float angle = strength * std::sin(timeSeconds * speed + phase);
                rotation = multiply(tiltRotation(windDirection, angle), rotation);
            }

            if (!state.id.valid()) {
                LocalTransform transform;
                transform.position = instance.position;
                transform.rotation = rotation;
                transform.scale = Vec3{instance.scale, instance.scale, instance.scale};
                MeshRenderer renderer;
                renderer.mesh = meshGuid;
                renderer.materials = {instanceMaterial};
                renderer.castShadows = false;
                renderer.receiveShadows = true;
                const bool fadeEnabled = config.lodFadeSeconds > 0.0f;
                const PersistentId id = world.commands().create(
                    {}, [&world, transform, renderer, fadeEnabled](const entt::entity entity) {
                        auto& registry = world.registry();
                        registry.emplace<LocalTransform>(entity, transform);
                        registry.emplace<MeshRenderer>(entity, renderer);
                        if (fadeEnabled) {
                            registry.emplace<::hbn::RenderLodFade>(entity, ::hbn::RenderLodFade{});
                        }
                    });
                if (id.valid()) {
                    state.id = id;
                    state.activeLod = desiredLod;
                    state.fade = 1.0f;
                    state.fading = false;
                    ++stats.entities;
                    ++stats.meshUpdates;
                    ++stats.lodSwitches;
                    chunkVisible = true;
                }
                continue;
            }

            const entt::entity entity = world.lookup(state.id);
            if (entity == entt::null) {
                if (stats.entities > 0) {
                    --stats.entities;
                }
                state = {};
                continue;
            }

            if (desiredLod != state.activeLod) {
                MeshRenderer renderer;
                renderer.mesh = meshGuid;
                renderer.materials = {instanceMaterial};
                renderer.castShadows = false;
                renderer.receiveShadows = true;
                world.commands().addComponent<MeshRenderer>(entity, renderer);
                state.activeLod = desiredLod;
                ++stats.meshUpdates;
                ++stats.lodSwitches;
                if (config.lodFadeSeconds > 0.0f) {
                    state.fade = 0.0f;
                    state.fading = true;
                    world.commands().addComponent<::hbn::RenderLodFade>(
                        entity, ::hbn::RenderLodFade{Vec4{0.0f, 1.0f, 0.0f, 0.0f}});
                } else {
                    state.fade = 1.0f;
                    state.fading = false;
                    world.commands().removeComponent<::hbn::RenderLodFade>(entity);
                }
            }

            if (state.fading) {
                if (config.lodFadeSeconds > 0.0f && deltaSeconds > 0.0f) {
                    state.fade = std::min(1.0f, state.fade + deltaSeconds / config.lodFadeSeconds);
                } else {
                    state.fade = 1.0f;
                }
                world.commands().addComponent<::hbn::RenderLodFade>(
                    entity, ::hbn::RenderLodFade{Vec4{state.fade, 1.0f, 0.0f, 0.0f}});
                if (state.fade >= 1.0f) {
                    state.fading = false;
                } else {
                    ++stats.fadingInstances;
                }
            }

            if (config.wind) {
                if (auto* transform = world.registry().try_get<LocalTransform>(entity);
                    transform != nullptr) {
                    transform->rotation = rotation;
                }
            }
            chunkVisible = true;
        }
        if (chunkVisible) {
            ++visibleChunks;
        }
    }

    stats.visibleChunks = visibleChunks;
    stats.visibleInstances = usedInstances;
    stats.instanceEntities = usedInstances;
    if (config.wind) {
        stats.windInstances = usedInstances;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void VegetationChunkRenderSystem::Impl::updateTextureResidency(const Vec3 camera) {
    if (assets == nullptr) {
        return;
    }
    std::unordered_map<asset::AssetGuid, MaterialUse, AssetGuidHash> uses;
    for (const auto& [key, entry] : chunks) {
        if (entry.materials.empty()) {
            continue;
        }
        const ChunkCenter center = centerOf(entry.chunk);
        const float deltaX = camera.x - center.x;
        const float deltaZ = camera.z - center.z;
        const float distance = std::sqrt(deltaX * deltaX + deltaZ * deltaZ);
        if (distance > config.drawDistance) {
            continue;
        }
        for (const asset::AssetGuid& materialGuid : entry.materials) {
            auto found = uses.find(materialGuid);
            if (found == uses.end()) {
                uses.emplace(materialGuid, MaterialUse{distance, cellId(key)});
            } else if (distance < found->second.distance) {
                found->second.distance = distance;
                found->second.cell = cellId(key);
            }
        }
    }

    auto& residency = assets->textureResidency();
    for (const auto& [materialGuid, use] : uses) {
        auto cached = materialTextures.find(materialGuid);
        if (cached == materialTextures.end()) {
            std::vector<asset::AssetGuid> images = assets->materialTextures(materialGuid);
            if (images.empty()) {
                continue;
            }
            for (const asset::AssetGuid& image : images) {
                (void)assets->setTextureUsage(image, asset::TextureUsage::Vegetation);
            }
            cached = materialTextures.emplace(materialGuid, std::move(images)).first;
        }
        for (const asset::AssetGuid& image : cached->second) {
            (void)residency.setCell(image, use.cell);
            (void)residency.setTargetMipByDistance(image, use.distance,
                                                   config.textureFullDetailDistance,
                                                   config.textureMinimumDetailDistance);
        }
    }
}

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
    if (!(config.lodFadeSeconds >= 0.0f) || !(config.windStrength >= 0.0f) ||
        !(config.windSpeed >= 0.0f)) {
        return fail(error, "vegetation fade or wind settings are invalid");
    }
    if (config.wind && !config.instancing) {
        return fail(error, "vegetation wind requires instanced rendering");
    }
    if (!std::isfinite(config.textureFullDetailDistance) ||
        !(config.textureFullDetailDistance >= 0.0f) ||
        !std::isfinite(config.textureMinimumDetailDistance) ||
        !(config.textureMinimumDetailDistance > config.textureFullDetailDistance)) {
        return fail(error, "vegetation texture residency distances are invalid");
    }

    impl_->assets = &assets;
    impl_->baseGuid = baseGuid;
    impl_->material = material;
    impl_->config = std::move(config);
    impl_->prototypes.clear();
    impl_->prototypeLods.clear();
    impl_->chunks.clear();
    impl_->materialTextures.clear();
    impl_->stats = {};
    impl_->timeSeconds = 0.0f;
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
    if (impl_->prototypeLods.size() <= layer) {
        impl_->prototypeLods.resize(layer + 1);
    }
    if (impl_->prototypeLods[layer].size() <= species) {
        impl_->prototypeLods[layer].resize(species + 1);
    }
    impl_->prototypeLods[layer][species] = {};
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
    for (const VegetationInstance& instance : entry.chunk.instances) {
        const asset::AssetGuid instanceMaterial = impl_->materialFor(instance);
        if (std::find(entry.materials.begin(), entry.materials.end(), instanceMaterial) ==
            entry.materials.end()) {
            entry.materials.push_back(instanceMaterial);
        }
    }
    if (impl_->config.instancing) {
        entry.instances.resize(entry.chunk.instances.size());
    } else {
        entry.instanceGroups.resize(entry.chunk.instances.size());
        for (std::size_t index = 0; index < entry.chunk.instances.size(); ++index) {
            entry.instanceGroups[index] =
                impl_->groupFor(entry, impl_->materialFor(entry.chunk.instances[index]));
        }
        for (std::uint32_t group = 0; group < entry.groups.size(); ++group) {
            for (std::uint32_t lod = 0; lod < kVegetationMaxLods; ++lod) {
                entry.groups[group].meshGuids[lod] =
                    deriveMeshGuid(impl_->baseGuid, key, lod, group);
            }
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
    return update(world, camera, 0.0f, error);
}

bool VegetationChunkRenderSystem::update(World& world, const Vec3 camera, const float deltaSeconds,
                                         std::string* error) {
    if (!impl_->initialized || impl_->assets == nullptr) {
        return fail(error, "vegetation render system is not initialized");
    }

    impl_->timeSeconds += deltaSeconds;
    impl_->stats.visibleChunks = 0;
    impl_->stats.culled = 0;
    impl_->stats.visibleInstances = 0;
    impl_->stats.budgetCulled = 0;
    impl_->stats.fadingInstances = 0;
    impl_->stats.windInstances = 0;
    if (impl_->config.instancing) {
        if (!impl_->updateInstanced(world, camera, deltaSeconds, error)) {
            return false;
        }
        impl_->updateTextureResidency(camera);
        return true;
    }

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

            const bool fadeEnabled = impl_->config.lodFadeSeconds > 0.0f;
            if (group.id.valid()) {
                const entt::entity entity = world.lookup(group.id);
                if (entity == entt::null) {
                    group.id = {};
                    group.hasActive = false;
                    group.disabled = false;
                    group.fading = false;
                    group.fade = 1.0f;
                    continue;
                }
                if (!group.hasActive || group.activeLod != desiredLod) {
                    world.commands().addComponent<MeshRenderer>(entity, renderer);
                    group.activeLod = desiredLod;
                    group.hasActive = true;
                    ++impl_->stats.meshUpdates;
                    ++impl_->stats.lodSwitches;
                    if (fadeEnabled) {
                        group.fading = true;
                        group.fade = 0.0f;
                        world.commands().addComponent<::hbn::RenderLodFade>(
                            entity, ::hbn::RenderLodFade{Vec4{0.0f, 1.0f, 0.0f, 0.0f}});
                    } else {
                        group.fading = false;
                        group.fade = 1.0f;
                        if (world.registry().all_of<::hbn::RenderLodFade>(entity)) {
                            world.commands().removeComponent<::hbn::RenderLodFade>(entity);
                        }
                    }
                }
                if (group.fading) {
                    if (fadeEnabled && deltaSeconds > 0.0f) {
                        group.fade = std::min(1.0f, group.fade + deltaSeconds /
                                                                     impl_->config.lodFadeSeconds);
                    } else {
                        group.fade = 1.0f;
                    }
                    world.commands().addComponent<::hbn::RenderLodFade>(
                        entity, ::hbn::RenderLodFade{Vec4{group.fade, 1.0f, 0.0f, 0.0f}});
                    if (group.fade >= 1.0f) {
                        group.fading = false;
                    } else {
                        ++impl_->stats.fadingInstances;
                    }
                }
                setVisible(world, group, true);
                chunkVisible = true;
                continue;
            }

            const PersistentId id = world.commands().create({}, [&world, renderer, fadeEnabled](
                                                                    const entt::entity entity) {
                world.registry().emplace<LocalTransform>(entity, LocalTransform{});
                world.registry().emplace<MeshRenderer>(entity, renderer);
                if (fadeEnabled) {
                    world.registry().emplace<::hbn::RenderLodFade>(entity, ::hbn::RenderLodFade{});
                }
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
    impl_->updateTextureResidency(camera);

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
    if (impl_->config.instancing) {
        impl_->destroyInstances(world, entry);
        impl_->chunks.erase(found);
        impl_->stats.chunks = impl_->chunks.size();
        return true;
    }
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
    impl_->queuePrototypeRemovals(firstLayer, layerCount);
    const std::size_t end =
        std::min(impl_->prototypes.size(), static_cast<std::size_t>(firstLayer) + layerCount);
    for (std::size_t layer = firstLayer; layer < end; ++layer) {
        impl_->prototypes[layer].clear();
        if (layer < impl_->prototypeLods.size()) {
            impl_->prototypeLods[layer].clear();
        }
    }
    while (!impl_->prototypes.empty() && impl_->prototypes.back().empty()) {
        impl_->prototypes.pop_back();
    }
    while (!impl_->prototypeLods.empty() && impl_->prototypeLods.back().empty()) {
        impl_->prototypeLods.pop_back();
    }
}

void VegetationChunkRenderSystem::shutdown(World& world) {
    for (auto& [key, entry] : impl_->chunks) {
        (void)key;
        if (impl_->config.instancing) {
            impl_->destroyInstances(world, entry);
            continue;
        }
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
    if (!impl_->prototypeLods.empty()) {
        impl_->queuePrototypeRemovals(0, static_cast<std::uint32_t>(impl_->prototypeLods.size()));
    }
    impl_->chunks.clear();
    impl_->materialTextures.clear();
    impl_->prototypes.clear();
    impl_->prototypeLods.clear();
    impl_->timeSeconds = 0.0f;
    impl_->assets = nullptr;
    impl_->baseGuid = {};
    impl_->material = {};
    impl_->stats = {};
    impl_->initialized = false;
}

bool VegetationChunkRenderSystem::initialized() const noexcept { return impl_->initialized; }

bool VegetationChunkRenderSystem::instanced() const noexcept {
    return impl_->initialized && impl_->config.instancing;
}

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
    if (found == impl_->chunks.end()) {
        return std::nullopt;
    }
    if (impl_->config.instancing) {
        if (groupIndex != 0) {
            return std::nullopt;
        }
        const ChunkEntry& entry = found->second;
        for (std::size_t index = 0; index < entry.chunk.instances.size(); ++index) {
            if (index >= entry.instances.size() || !entry.instances[index].id.valid()) {
                continue;
            }
            const VegetationInstance& instance = entry.chunk.instances[index];
            if (instance.layer >= impl_->prototypeLods.size() ||
                instance.species >= impl_->prototypeLods[instance.layer].size()) {
                return std::nullopt;
            }
            const PrototypeLods& lods = impl_->prototypeLods[instance.layer][instance.species];
            const std::uint32_t lod = entry.instances[index].activeLod;
            if (lod >= kVegetationMaxLods || !lods.built[lod]) {
                return std::nullopt;
            }
            return lods.meshGuids[lod];
        }
        return std::nullopt;
    }
    if (groupIndex >= found->second.groups.size()) {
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
    if (found == impl_->chunks.end()) {
        return std::nullopt;
    }
    if (impl_->config.instancing) {
        if (groupIndex != 0 || found->second.instances.empty() ||
            !found->second.instances.front().id.valid()) {
            return std::nullopt;
        }
        return found->second.instances.front().activeLod;
    }
    if (groupIndex >= found->second.groups.size() || !found->second.groups[groupIndex].hasActive) {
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
    if (impl_->config.instancing) {
        return {};
    }
    return deriveMeshGuid(impl_->baseGuid, key, lod, group);
}

std::size_t VegetationChunkRenderSystem::groupCount(const VegetationChunkKey key) const noexcept {
    const auto found = impl_->chunks.find(key);
    if (found == impl_->chunks.end() || impl_->config.instancing) {
        return 0;
    }
    return found->second.groups.size();
}

} // namespace hbn::vegetation
