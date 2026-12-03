#include <hbn/vegetation/vegetation_cell_renderer.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <limits>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <hbn/scene/components.hpp>
#include <hbn/vegetation/vegetation_components.hpp>
#include <hbn/world/command_buffer.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

namespace hbn::vegetation {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

bool anyReady(const std::vector<bool>& ready) {
    return std::any_of(ready.begin(), ready.end(), [](const bool value) { return value; });
}

} // namespace

struct VegetationCellRenderer::Impl {
    struct CellChunks {
        std::vector<std::vector<VegetationChunkKey>> keys;
        std::vector<std::string> addresses;
        std::vector<std::vector<PersistentId>> gameplay;
        std::vector<bool> ready;
    };

    struct LayerAllocation {
        std::uint32_t base = 0;
        std::uint32_t layers = 0;
        std::uint32_t refs = 0;
    };

    struct PendingCell {
        streaming::CellDesc cell;
        std::size_t assetIndex = 0;
        std::string address;
    };

    VegetationCellContentProvider* provider = nullptr;
    VegetationPrototypeLoader* prototypeLoader = nullptr;
    VegetationChunkRenderSystem* renderSystem = nullptr;
    asset::RenderAssetRegistry* renderAssets = nullptr;
    const streaming::WorldPartition* partition = nullptr;
    VegetationHeightSampler sampleHeight;
    VegetationCellRenderConfig config;
    std::unordered_map<std::string, LayerAllocation> layerBases;
    std::map<std::uint32_t, std::uint32_t> freeLayerRanges;
    std::unordered_map<std::uint16_t, CellChunks> cells;
    std::vector<PendingCell> pendingCells;
    std::uint32_t nextLayerBase = 0;
    VegetationCellRenderStats stats{};
    std::string lastError;
    bool connected = false;

    bool failure(std::string message) {
        ++stats.failures;
        lastError = std::move(message);
        return false;
    }

    void removeKeys(World& world, std::vector<VegetationChunkKey>& keys) {
        for (const VegetationChunkKey key : keys) {
            if (renderSystem->removeChunk(world, key) && stats.chunks > 0) {
                --stats.chunks;
            }
        }
        keys.clear();
    }

    bool allocateLayerRange(const std::uint32_t layers, std::uint32_t& base) {
        if (layers == 0 || layers > kVegetationMaxRenderLayers) {
            return false;
        }
        for (auto range = freeLayerRanges.begin(); range != freeLayerRanges.end(); ++range) {
            if (range->second >= layers) {
                base = range->first;
                if (range->second == layers) {
                    freeLayerRanges.erase(range);
                } else {
                    const std::uint32_t start = range->first;
                    const std::uint32_t count = range->second - layers;
                    freeLayerRanges.erase(range);
                    freeLayerRanges.emplace(start + layers, count);
                }
                return true;
            }
        }
        if (layers > kVegetationMaxRenderLayers - nextLayerBase) {
            return false;
        }
        base = nextLayerBase;
        nextLayerBase += layers;
        return true;
    }

    void releaseLayerRange(const std::uint32_t base, const std::uint32_t layers) {
        renderSystem->releasePrototypeRange(base, layers);
        freeLayerRanges[base] = layers;
        auto current = freeLayerRanges.find(base);
        if (current != freeLayerRanges.begin()) {
            auto previous = std::prev(current);
            if (previous->first + previous->second == current->first) {
                previous->second += current->second;
                freeLayerRanges.erase(current);
                current = previous;
            }
        }
        auto next = std::next(current);
        if (next != freeLayerRanges.end() && current->first + current->second == next->first) {
            current->second += next->second;
            freeLayerRanges.erase(next);
        }
    }

    bool prototypeBase(const std::string& address, const VegetationPrototypeTable& prototypes,
                       std::uint32_t& base, std::string* error) {
        const auto existing = layerBases.find(address);
        if (existing != layerBases.end()) {
            ++existing->second.refs;
            base = existing->second.base;
            return true;
        }
        const std::size_t layerCount = prototypes.size();
        if (layerCount == 0) {
            return fail(error, "vegetation asset has no layers");
        }
        std::uint32_t allocated = 0;
        if (!allocateLayerRange(static_cast<std::uint32_t>(layerCount), allocated)) {
            return fail(error, "vegetation render layer budget is exhausted");
        }

        base = allocated;
        bool success = true;
        for (std::size_t layer = 0; layer < prototypes.size() && success; ++layer) {
            for (std::size_t species = 0; species < prototypes[layer].size(); ++species) {
                if (!renderSystem->setPrototype(static_cast<std::uint32_t>(base + layer),
                                                static_cast<std::uint32_t>(species),
                                                prototypes[layer][species], error)) {
                    success = false;
                    break;
                }
            }
        }
        if (!success) {
            releaseLayerRange(allocated, static_cast<std::uint32_t>(layerCount));
            return false;
        }
        layerBases.emplace(address,
                           LayerAllocation{base, static_cast<std::uint32_t>(layerCount), 1});
        return true;
    }

    void releasePrototypeBase(const std::string& address) {
        const auto found = layerBases.find(address);
        if (found == layerBases.end()) {
            return;
        }
        LayerAllocation& allocation = found->second;
        if (allocation.refs > 1) {
            --allocation.refs;
            return;
        }
        releaseLayerRange(allocation.base, allocation.layers);
        layerBases.erase(found);
    }
    void destroyGameplay(World& world, std::vector<PersistentId>& ids) {
        for (const PersistentId id : ids) {
            if (id.valid()) {
                world.commands().destroy(id);
                if (stats.gameplayEntities > 0) {
                    --stats.gameplayEntities;
                }
            }
        }
        ids.clear();
    }

    void spawnGameplay(World& world, const streaming::CellDesc& cell, const std::size_t assetIndex,
                       const std::vector<VegetationChunk>& chunks, std::vector<PersistentId>& ids) {
        if (!config.spawnGameplayColliders) {
            return;
        }
        const VegetationAsset* asset = nullptr;
        const VegetationCellAsset* loaded = provider->asset(cell.slot, assetIndex);
        if (loaded != nullptr) {
            asset = &loaded->data.asset;
        }
        if (asset == nullptr) {
            return;
        }
        for (const VegetationChunk& chunk : chunks) {
            for (const VegetationInstance& instance : chunk.instances) {
                if (instance.layer >= asset->layers.size()) {
                    continue;
                }
                const VegetationLayer& layer = asset->layers[instance.layer];
                if (instance.species >= layer.species.size()) {
                    continue;
                }
                const VegetationGameplay& gameplay = layer.species[instance.species].gameplay;
                if (!gameplay.enabled) {
                    continue;
                }
                LocalTransform transform;
                transform.position = instance.position;
                const float halfYaw = instance.yawRadians * 0.5f;
                transform.rotation = Quat{0.0f, std::sin(halfYaw), 0.0f, std::cos(halfYaw)};
                transform.scale = Vec3{instance.scale, instance.scale, instance.scale};

                Collider collider;
                collider.friction = gameplay.friction;
                collider.center = Vec3{0.0f, gameplay.colliderHeight * 0.5f, 0.0f};
                if (gameplay.colliderHeight > gameplay.colliderRadius * 2.0f) {
                    collider.shape = ColliderShape::Capsule;
                    collider.size = Vec3{gameplay.colliderRadius * 2.0f, gameplay.colliderHeight,
                                         gameplay.colliderRadius * 2.0f};
                } else {
                    collider.shape = ColliderShape::Sphere;
                    collider.size =
                        Vec3{gameplay.colliderRadius * 2.0f, gameplay.colliderRadius * 2.0f,
                             gameplay.colliderRadius * 2.0f};
                    collider.center = Vec3{0.0f, gameplay.colliderRadius, 0.0f};
                }
                RigidBody body;
                body.motionType = MotionType::Static;
                body.useGravity = false;
                const VegetationGameplayTag tag{cell.slot, instance.layer, instance.species};
                const PersistentId id = world.commands().create(
                    {}, [&world, transform, collider, body, tag](const entt::entity entity) {
                        auto& registry = world.registry();
                        registry.emplace<LocalTransform>(entity, transform);
                        registry.emplace<Collider>(entity, collider);
                        registry.emplace<RigidBody>(entity, body);
                        registry.emplace<VegetationGameplayTag>(entity, tag);
                    });
                if (id.valid()) {
                    ids.push_back(id);
                    ++stats.gameplayEntities;
                }
            }
        }
    }
    void onReady(World& world, const streaming::CellDesc& cell, const std::size_t assetIndex) {
        const VegetationCellAsset* loaded = provider->asset(cell.slot, assetIndex);
        if (loaded == nullptr) {
            failure("vegetation ready callback has no loaded asset");
            return;
        }
        if (prototypeLoader != nullptr) {
            std::string error;
            if (!prototypeLoader->request(loaded->address, loaded->data.asset, 0, &error)) {
                failure(std::move(error));
                return;
            }
            VegetationPrototypeTable prototypes;
            const VegetationPrototypeLoadState state =
                prototypeLoader->poll(loaded->address, prototypes, &error);
            if (state == VegetationPrototypeLoadState::Pending) {
                pendingCells.push_back(PendingCell{cell, assetIndex, loaded->address});
                lastError.clear();
                return;
            }
            if (state == VegetationPrototypeLoadState::Failed) {
                failure(error.empty() ? "vegetation prototypes failed to load" : std::move(error));
                return;
            }
            place(world, cell, assetIndex, prototypes);
            return;
        }

        VegetationPrototypeTable prototypes;
        std::string error;
        if (!buildVegetationPrototypes(*renderAssets, loaded->data.asset, prototypes, &error)) {
            failure(std::move(error));
            return;
        }
        place(world, cell, assetIndex, prototypes);
    }

    void place(World& world, const streaming::CellDesc& cell, const std::size_t assetIndex,
               const VegetationPrototypeTable& prototypes) {
        const VegetationCellAsset* loaded = provider->asset(cell.slot, assetIndex);
        if (loaded == nullptr) {
            failure("vegetation ready callback has no loaded asset");
            return;
        }

        std::string error;

        const Vec3 cellMin = partition->cellMin(cell.coord);
        const Vec3 cellMax = partition->cellMax(cell.coord);
        const float extentX = cellMax.x - cellMin.x;
        const float extentZ = cellMax.z - cellMin.z;
        if (!(extentX > 0.0f) || std::abs(extentX - extentZ) > 0.01f) {
            failure("vegetation cell bounds must be positive and square");
            return;
        }

        VegetationPlacementConfig placement;
        placement.origin = Vec2{cellMin.x, cellMin.z};
        placement.extent = extentX;
        placement.chunkSize = config.chunkSize;
        placement.cellSlot = cell.slot;
        placement.maxInstances = config.maxInstances;
        placement.slopeSampleStep = config.slopeSampleStep;

        std::vector<VegetationChunk> generated;
        if (!generateVegetationPlacement(loaded->data.asset, loaded->data.densityMaps, sampleHeight,
                                         placement, generated, nullptr, &error)) {
            failure(std::move(error));
            return;
        }
        if (generated.size() >
            static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max())) {
            failure("vegetation chunk count overflows the render key");
            return;
        }

        if (assetIndex >= 255) {
            failure("vegetation cell asset count exceeds the stable key namespace");
            return;
        }
        const std::uint64_t namespaceValue =
            (static_cast<std::uint64_t>(cell.slot) + 1ULL) * 256ULL + assetIndex + 1ULL;
        if (namespaceValue >
            static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max())) {
            failure("vegetation render key namespace is exhausted");
            return;
        }
        const std::uint32_t keyNamespace = static_cast<std::uint32_t>(namespaceValue);

        std::string previousAddress;
        const auto previousCell = cells.find(cell.slot);
        if (previousCell != cells.end() && assetIndex < previousCell->second.ready.size() &&
            previousCell->second.ready[assetIndex]) {
            previousAddress = previousCell->second.addresses[assetIndex];
        }

        std::uint32_t layerBase = 0;
        if (!prototypeBase(loaded->address, prototypes, layerBase, &error)) {
            failure(std::move(error));
            return;
        }

        CellChunks& cellChunks = cells[cell.slot];
        const bool hadReady = anyReady(cellChunks.ready);
        const bool wasReady = assetIndex < cellChunks.ready.size() && cellChunks.ready[assetIndex];
        if (cellChunks.keys.size() <= assetIndex) {
            cellChunks.keys.resize(assetIndex + 1);
            cellChunks.addresses.resize(assetIndex + 1);
            cellChunks.gameplay.resize(assetIndex + 1);
            cellChunks.ready.resize(assetIndex + 1, false);
        }
        removeKeys(world, cellChunks.keys[assetIndex]);
        destroyGameplay(world, cellChunks.gameplay[assetIndex]);
        if (wasReady) {
            cellChunks.ready[assetIndex] = false;
            if (stats.assets > 0) {
                --stats.assets;
            }
        }

        std::vector<PersistentId> gameplayIds;
        spawnGameplay(world, cell, assetIndex, generated, gameplayIds);

        std::vector<VegetationChunkKey> newKeys;
        newKeys.reserve(generated.size());
        for (VegetationChunk& chunk : generated) {
            for (VegetationInstance& instance : chunk.instances) {
                if (instance.layer >= kVegetationMaxRenderLayers - layerBase) {
                    failure("vegetation instance layer is out of range");
                    removeKeys(world, newKeys);
                    destroyGameplay(world, gameplayIds);
                    releasePrototypeBase(loaded->address);
                    return;
                }
                instance.layer += layerBase;
            }
            const VegetationChunkKey key{keyNamespace, static_cast<std::uint32_t>(newKeys.size())};
            if (!renderSystem->addChunk(world, std::move(chunk), key, &error)) {
                failure(std::move(error));
                removeKeys(world, newKeys);
                destroyGameplay(world, gameplayIds);
                releasePrototypeBase(loaded->address);
                return;
            }
            newKeys.push_back(key);
            ++stats.chunks;
        }

        cellChunks.keys[assetIndex] = std::move(newKeys);
        cellChunks.addresses[assetIndex] = loaded->address;
        cellChunks.gameplay[assetIndex] = std::move(gameplayIds);
        cellChunks.ready[assetIndex] = true;
        if (!previousAddress.empty()) {
            releasePrototypeBase(previousAddress);
        }
        ++stats.assets;
        if (!hadReady) {
            ++stats.cells;
        }
        lastError.clear();
    }

    void onFailed(const std::string& error) {
        ++stats.failures;
        lastError = error;
    }

    void onDeactivating(World& world, const streaming::CellDesc& cell,
                        const std::size_t assetIndex) {
        pendingCells.erase(std::remove_if(pendingCells.begin(), pendingCells.end(),
                                          [&](const PendingCell& pending) {
                                              return pending.cell.slot == cell.slot &&
                                                     pending.assetIndex == assetIndex;
                                          }),
                           pendingCells.end());
        const auto found = cells.find(cell.slot);
        if (found == cells.end() || assetIndex >= found->second.keys.size() ||
            !found->second.ready[assetIndex]) {
            return;
        }
        CellChunks& cellChunks = found->second;
        removeKeys(world, cellChunks.keys[assetIndex]);
        if (assetIndex < cellChunks.addresses.size()) {
            releasePrototypeBase(cellChunks.addresses[assetIndex]);
            cellChunks.addresses[assetIndex].clear();
        }
        if (assetIndex < cellChunks.gameplay.size()) {
            destroyGameplay(world, cellChunks.gameplay[assetIndex]);
        }
        cellChunks.ready[assetIndex] = false;
        if (stats.assets > 0) {
            --stats.assets;
        }
        if (!anyReady(cellChunks.ready)) {
            cells.erase(found);
            if (stats.cells > 0) {
                --stats.cells;
            }
        }
    }
};

VegetationCellRenderer::VegetationCellRenderer(VegetationCellContentProvider& provider,
                                               VegetationChunkRenderSystem& renderSystem,
                                               asset::RenderAssetRegistry& renderAssets,
                                               const streaming::WorldPartition& partition,
                                               VegetationHeightSampler sampleHeight,
                                               VegetationCellRenderConfig config)
    : impl_(std::make_unique<Impl>()) {
    impl_->provider = &provider;
    impl_->renderSystem = &renderSystem;
    impl_->renderAssets = &renderAssets;
    impl_->partition = &partition;
    impl_->sampleHeight = std::move(sampleHeight);
    impl_->config = config;
}

void VegetationCellRenderer::setPrototypeLoader(VegetationPrototypeLoader* loader) noexcept {
    impl_->prototypeLoader = loader;
}

bool VegetationCellRenderer::update(World& world, std::string* error) {
    if (impl_->prototypeLoader == nullptr || impl_->pendingCells.empty()) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    for (std::size_t index = 0; index < impl_->pendingCells.size();) {
        const auto pending = impl_->pendingCells[index];
        const VegetationCellAsset* loaded =
            impl_->provider->asset(pending.cell.slot, pending.assetIndex);
        if (loaded == nullptr) {
            impl_->pendingCells.erase(impl_->pendingCells.begin() +
                                      static_cast<std::ptrdiff_t>(index));
            continue;
        }
        VegetationPrototypeTable prototypes;
        std::string prototypeError;
        const VegetationPrototypeLoadState state =
            impl_->prototypeLoader->poll(pending.address, prototypes, &prototypeError);
        if (state == VegetationPrototypeLoadState::Pending) {
            ++index;
            continue;
        }
        impl_->pendingCells.erase(impl_->pendingCells.begin() + static_cast<std::ptrdiff_t>(index));
        if (state == VegetationPrototypeLoadState::Failed) {
            impl_->onFailed(prototypeError.empty() ? "vegetation prototypes failed to load"
                                                   : prototypeError);
            continue;
        }
        const std::size_t failures = impl_->stats.failures;
        impl_->place(world, pending.cell, pending.assetIndex, prototypes);
        if (impl_->stats.failures != failures) {
            if (error != nullptr) {
                *error = impl_->lastError;
            }
            return false;
        }
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}
VegetationCellRenderer::~VegetationCellRenderer() { disconnect(); }

bool VegetationCellRenderer::connect(std::string* error) {
    if (impl_->connected) {
        return fail(error, "vegetation cell renderer is already connected");
    }
    if (!impl_->renderSystem->initialized()) {
        return fail(error, "vegetation render system is not initialized");
    }
    if (!(impl_->config.chunkSize > 0.0f) || !(impl_->config.slopeSampleStep > 0.0f) ||
        impl_->config.maxInstances == 0) {
        return fail(error, "vegetation cell render config is invalid");
    }
    if (!impl_->sampleHeight) {
        return fail(error, "vegetation cell renderer requires a height sampler");
    }
    impl_->provider->setReadyCallback(
        [this](World& world, const streaming::CellDesc& cell, const std::size_t assetIndex,
               const VegetationData&) { impl_->onReady(world, cell, assetIndex); });
    impl_->provider->setFailedCallback(
        [this](World&, const streaming::CellDesc&, std::size_t, const std::string& message) {
            impl_->onFailed(message);
        });
    impl_->provider->setDeactivatingCallback(
        [this](World& world, const streaming::CellDesc& cell, CommandBuffer&,
               std::size_t assetIndex,
               const VegetationData&) { impl_->onDeactivating(world, cell, assetIndex); });
    impl_->connected = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void VegetationCellRenderer::disconnect() noexcept {
    if (impl_ == nullptr || !impl_->connected) {
        return;
    }
    impl_->provider->setReadyCallback({});
    impl_->provider->setFailedCallback({});
    impl_->provider->setDeactivatingCallback({});
    impl_->connected = false;
}

void VegetationCellRenderer::shutdown(World& world) {
    for (auto& [slot, cellChunks] : impl_->cells) {
        (void)slot;
        for (std::vector<VegetationChunkKey>& keys : cellChunks.keys) {
            impl_->removeKeys(world, keys);
        }
        for (std::vector<PersistentId>& gameplay : cellChunks.gameplay) {
            impl_->destroyGameplay(world, gameplay);
        }
    }
    impl_->pendingCells.clear();
    impl_->cells.clear();
    for (const auto& [address, allocation] : impl_->layerBases) {
        (void)address;
        impl_->renderSystem->releasePrototypeRange(allocation.base, allocation.layers);
    }
    impl_->layerBases.clear();
    impl_->freeLayerRanges.clear();
    impl_->nextLayerBase = 0;
    impl_->stats = {};
    impl_->lastError.clear();
    disconnect();
}

const VegetationCellRenderStats& VegetationCellRenderer::stats() const noexcept {
    return impl_->stats;
}

const std::string& VegetationCellRenderer::lastError() const noexcept { return impl_->lastError; }

} // namespace hbn::vegetation
