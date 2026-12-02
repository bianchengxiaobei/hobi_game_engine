#include <hbn/streaming/streaming_service.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include <tracy/Tracy.hpp>

#include <hbn/core/cell_id.hpp>
#include <hbn/core/profile.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/world/persistent_id_index.hpp>
#include <hbn/world/world.hpp>

namespace hbn::streaming {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

float cellDistanceSquared(const WorldPartition& partition, const CellDesc& cell,
                          const Vec3 point) noexcept {
    const Vec3 min = partition.cellMin(cell.coord);
    const Vec3 max = partition.cellMax(cell.coord);
    const float dx = point.x < min.x ? min.x - point.x : (point.x > max.x ? point.x - max.x : 0.0f);
    const float dz = point.z < min.z ? min.z - point.z : (point.z > max.z ? point.z - max.z : 0.0f);
    return dx * dx + dz * dz;
}

} // namespace

void StreamingService::promoteCommits(World& world) {
    const std::uint64_t flushCount = world.commands().flushCount();
    for (auto& [slot, runtime] : cells_) {
        if (runtime.state == CellState::Committing && flushCount > runtime.commitFlush) {
            runtime.state = CellState::Active;
            const CellDesc* cell = partition_.findBySlot(slot);
            if (runtime.providersActive && cell != nullptr) {
                notifyProvidersActive(world, *cell);
            }
            world.events().enqueue(
                CellLoaded{slot, cell != nullptr ? cell->coord : CellCoord{}, runtime.entities});
        }
    }
}

bool StreamingService::registerProvider(std::string name, ICellContentProvider* provider) {
    if (name.empty() || provider == nullptr) {
        return false;
    }
    const auto existing = std::find_if(providers_.begin(), providers_.end(),
                                       [&name](const auto& entry) { return entry.first == name; });
    if (existing != providers_.end()) {
        return false;
    }
    providers_.emplace_back(std::move(name), provider);
    return true;
}

bool StreamingService::unregisterProvider(std::string_view name) {
    const auto it = std::find_if(providers_.begin(), providers_.end(),
                                 [name](const auto& entry) { return entry.first == name; });
    if (it == providers_.end()) {
        return false;
    }
    providers_.erase(it);
    return true;
}

void StreamingService::clearProviders() noexcept { providers_.clear(); }

void StreamingService::activateProviders(World& world, const CellDesc& cell) {
    for (const auto& [name, provider] : providers_) {
        (void)name;
        if (provider != nullptr) {
            provider->onCellActivating(world, cell, world.commands());
        }
    }
}

void StreamingService::notifyProvidersActive(World& world, const CellDesc& cell) {
    for (const auto& [name, provider] : providers_) {
        (void)name;
        if (provider != nullptr) {
            provider->onCellActive(world, cell);
        }
    }
}

void StreamingService::deactivateProviders(World& world, const CellDesc& cell) {
    for (const auto& [name, provider] : providers_) {
        (void)name;
        if (provider != nullptr) {
            provider->onCellDeactivating(world, cell, world.commands());
        }
    }
}

void StreamingService::applyCellControls(StreamingPlan& plan) const {
    plan.unload.erase(std::remove_if(plan.unload.begin(), plan.unload.end(),
                                     [this](std::uint16_t slot) {
                                         return pinned_.contains(slot) ||
                                                forcedLoad_.contains(slot);
                                     }),
                      plan.unload.end());
    plan.load.erase(
        std::remove_if(plan.load.begin(), plan.load.end(),
                       [this](std::uint16_t slot) { return forcedUnload_.contains(slot); }),
        plan.load.end());

    const auto addUnique = [](std::vector<std::uint16_t>& slots, std::uint16_t slot) {
        if (slot != 0 && std::find(slots.begin(), slots.end(), slot) == slots.end()) {
            slots.push_back(slot);
        }
    };
    for (const std::uint16_t slot : pinned_) {
        if (!forcedUnload_.contains(slot)) {
            addUnique(plan.load, slot);
        }
    }
    for (const std::uint16_t slot : forcedLoad_) {
        if (!forcedUnload_.contains(slot)) {
            addUnique(plan.load, slot);
        }
    }
    for (const std::uint16_t slot : forcedUnload_) {
        addUnique(plan.unload, slot);
    }
    std::sort(plan.load.begin(), plan.load.end());
    std::sort(plan.unload.begin(), plan.unload.end());
}

void StreamingService::applyActiveCellCap(StreamingPlan& plan, const Vec3 camera) const {
    if (config_.maxActiveCells == 0) {
        return;
    }

    const auto mandatory = [this](const std::uint16_t slot) {
        if (forcedUnload_.contains(slot)) {
            return false;
        }
        if (pinned_.contains(slot) || forcedLoad_.contains(slot)) {
            return true;
        }
        const CellDesc* cell = partition_.findBySlot(slot);
        return cell != nullptr && cell->alwaysLoaded && cell->hasContent();
    };

    std::unordered_set<std::uint16_t> resident;
    resident.reserve(cells_.size());
    for (const auto& [slot, runtime] : cells_) {
        if (runtime.state == CellState::Active || runtime.state == CellState::Loading ||
            runtime.state == CellState::Committing) {
            resident.insert(slot);
        }
    }

    std::unordered_set<std::uint16_t> loadRadius;
    for (const std::uint16_t slot : partition_.slotsWithin(camera, config_.plan.loadRadius)) {
        loadRadius.insert(slot);
    }
    const std::vector<std::uint16_t> unloadRadius =
        partition_.slotsWithin(camera, config_.plan.unloadRadius);

    std::unordered_set<std::uint16_t> keep;
    keep.reserve(std::min<std::size_t>(config_.maxActiveCells, partition_.cellCount()));
    for (const CellDesc& cell : partition_.cells()) {
        if (mandatory(cell.slot)) {
            keep.insert(cell.slot);
        }
    }

    std::vector<const CellDesc*> candidates;
    candidates.reserve(loadRadius.size() + resident.size());
    for (const std::uint16_t slot : loadRadius) {
        if (const CellDesc* cell = partition_.findBySlot(slot)) {
            candidates.push_back(cell);
        }
    }
    for (const std::uint16_t slot : unloadRadius) {
        if (resident.contains(slot) && !loadRadius.contains(slot)) {
            if (const CellDesc* cell = partition_.findBySlot(slot)) {
                candidates.push_back(cell);
            }
        }
    }
    std::sort(candidates.begin(), candidates.end(),
              [this, camera](const CellDesc* lhs, const CellDesc* rhs) {
                  const float left = cellDistanceSquared(partition_, *lhs, camera);
                  const float right = cellDistanceSquared(partition_, *rhs, camera);
                  if (left != right) {
                      return left < right;
                  }
                  return lhs->slot < rhs->slot;
              });
    for (const CellDesc* cell : candidates) {
        if (keep.size() >= config_.maxActiveCells) {
            break;
        }
        keep.insert(cell->slot);
    }

    std::unordered_set<std::uint16_t> unloadSet;
    for (const std::uint16_t slot : resident) {
        if (!keep.contains(slot)) {
            unloadSet.insert(slot);
        }
    }
    for (const std::uint16_t slot : plan.unload) {
        if (!keep.contains(slot)) {
            unloadSet.insert(slot);
        }
    }
    const auto distanceOf = [this, camera](const std::uint16_t slot) {
        const CellDesc* cell = partition_.findBySlot(slot);
        return cell != nullptr ? cellDistanceSquared(partition_, *cell, camera) : 0.0f;
    };
    const auto nearerFirst = [&distanceOf](const std::uint16_t lhs, const std::uint16_t rhs) {
        const float left = distanceOf(lhs);
        const float right = distanceOf(rhs);
        return left != right ? left < right : lhs < rhs;
    };
    const auto fartherFirst = [&distanceOf](const std::uint16_t lhs, const std::uint16_t rhs) {
        const float left = distanceOf(lhs);
        const float right = distanceOf(rhs);
        return left != right ? left > right : lhs < rhs;
    };

    std::vector<std::uint16_t> loads;
    loads.reserve(keep.size());
    for (const std::uint16_t slot : keep) {
        if (!resident.contains(slot)) {
            loads.push_back(slot);
        }
    }
    std::sort(loads.begin(), loads.end(), nearerFirst);

    std::vector<std::uint16_t> unloads(unloadSet.begin(), unloadSet.end());
    std::sort(unloads.begin(), unloads.end(), fartherFirst);

    plan.load = std::move(loads);
    plan.unload = std::move(unloads);
}

bool StreamingService::setPinned(std::uint16_t slot, bool pinned) {
    const CellDesc* cell = partition_.findBySlot(slot);
    if (cell == nullptr || !cell->hasContent()) {
        return false;
    }
    if (pinned) {
        pinned_.insert(slot);
    } else {
        pinned_.erase(slot);
    }
    return true;
}

bool StreamingService::forceLoad(std::uint16_t slot) {
    const CellDesc* cell = partition_.findBySlot(slot);
    if (cell == nullptr || !cell->hasContent()) {
        return false;
    }
    forcedUnload_.erase(slot);
    forcedLoad_.insert(slot);
    return true;
}

bool StreamingService::forceUnload(std::uint16_t slot) {
    if (partition_.findBySlot(slot) == nullptr) {
        return false;
    }
    forcedLoad_.erase(slot);
    forcedUnload_.insert(slot);
    return true;
}

bool StreamingService::configure(WorldPartition partition, const StreamingServiceConfig& config,
                                 std::string* error) {
    if (!validStreamingConfig(config.plan)) {
        return fail(error, "streaming service radii are invalid");
    }
    if (config.maxLoadsPerUpdate == 0 || config.maxUnloadsPerUpdate == 0 ||
        config.maxPollsPerUpdate == 0) {
        return fail(error, "streaming service per-update limits must be positive");
    }
    partition_ = std::move(partition);
    config_ = config;
    cells_.clear();
    pinned_.clear();
    forcedLoad_.clear();
    forcedUnload_.clear();
    lastError_.clear();
    lastCommittedEntities_ = 0;
    lastCommitMs_ = 0.0;
    loadRequests_ = 0;
    unloads_ = 0;
    failures_ = 0;
    deferredCommits_ = 0;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool StreamingService::update(World& world, scene::SceneLoader& loader, Vec3 camera,
                              const CellSceneProvider& provider, std::string* error) {
    ZoneNamedN(hbnStreamingUpdateZone, "streaming/update", hbn::profile::tracyEnabled());
    if (!validStreamingConfig(config_.plan)) {
        return fail(error, "streaming service is not configured");
    }
    promoteCommits(world);

    std::vector<std::uint16_t> active;
    active.reserve(cells_.size());
    for (const auto& [slot, runtime] : cells_) {
        if (runtime.state == CellState::Active) {
            active.push_back(slot);
        }
    }

    StreamingPlan plan = planStreaming(partition_, camera, active, config_.plan);

    std::unordered_set<std::uint16_t> alwaysLoaded;
    for (const CellDesc& cell : partition_.cells()) {
        if (cell.alwaysLoaded && cell.hasContent()) {
            alwaysLoaded.insert(cell.slot);
        }
    }
    plan.unload.erase(
        std::remove_if(plan.unload.begin(), plan.unload.end(),
                       [&alwaysLoaded](std::uint16_t slot) { return alwaysLoaded.contains(slot); }),
        plan.unload.end());
    for (const std::uint16_t slot : alwaysLoaded) {
        if (state(slot) != CellState::Active &&
            std::find(plan.load.begin(), plan.load.end(), slot) == plan.load.end()) {
            plan.load.push_back(slot);
        }
    }
    applyCellControls(plan);
    applyActiveCellCap(plan, camera);

    std::unordered_set<std::uint16_t> evictedThisUpdate;
    std::uint32_t destroyBudget = config_.maxUnloadEntitiesPerUpdate;
    const auto queueDestroySlice = [&world, &destroyBudget](CellRuntime& runtime) {
        const std::size_t remaining = runtime.entities.size() - runtime.nextDestroy;
        const std::size_t count =
            destroyBudget == 0 ? remaining : std::min<std::size_t>(destroyBudget, remaining);
        for (std::size_t index = 0; index < count; ++index) {
            world.commands().destroy(runtime.entities[runtime.nextDestroy++]);
        }
        if (destroyBudget != 0) {
            destroyBudget -= static_cast<std::uint32_t>(count);
        }
        return runtime.nextDestroy >= runtime.entities.size();
    };
    const auto finishEviction = [this, &world](std::uint16_t slot, CellRuntime& runtime) {
        runtime.entities.clear();
        runtime.nextDestroy = 0;
        runtime.pendingCommit.reset();
        runtime.pendingScene.reset();
        runtime.loadedBytes = 0;
        runtime.state = CellState::Unloaded;
        world.events().enqueue(CellUnloaded{slot});
        ++unloads_;
    };

    for (auto& [slot, runtime] : cells_) {
        if (runtime.state != CellState::Evicting) {
            continue;
        }
        evictedThisUpdate.insert(slot);
        if (queueDestroySlice(runtime)) {
            finishEviction(slot, runtime);
        }
    }

    std::uint32_t unloaded = 0;
    for (const std::uint16_t slot : plan.unload) {
        ZoneNamedN(hbnStreamingEvictCellZone, "streaming/evict", hbn::profile::tracyEnabled());
        if (unloaded >= config_.maxUnloadsPerUpdate) {
            break;
        }
        const auto it = cells_.find(slot);
        if (it == cells_.end()) {
            forcedUnload_.erase(slot);
            continue;
        }
        if (it->second.state == CellState::Active || it->second.state == CellState::Committing) {
            const CellDesc* cell = partition_.findBySlot(slot);
            if (it->second.providersActive && cell != nullptr) {
                deactivateProviders(world, *cell);
                it->second.providersActive = false;
            }
            it->second.nextDestroy = 0;
            it->second.state = CellState::Evicting;
            it->second.loadedBytes = 0;
            forcedUnload_.erase(slot);
            evictedThisUpdate.insert(slot);
            ++unloaded;
            if (queueDestroySlice(it->second)) {
                finishEviction(slot, it->second);
            }
        } else if (it->second.state == CellState::Loading) {
            it->second.nextDestroy = 0;
            it->second.state = CellState::Evicting;
            it->second.pendingCommit.reset();
            it->second.pendingScene.reset();
            it->second.loadedBytes = 0;
            forcedUnload_.erase(slot);
            evictedThisUpdate.insert(slot);
            ++unloaded;
            if (queueDestroySlice(it->second)) {
                finishEviction(slot, it->second);
            }
        } else {
            forcedUnload_.erase(slot);
        }
    }

    std::uint32_t loaded = 0;
    for (const std::uint16_t slot : plan.load) {
        ZoneNamedN(hbnStreamingSyncActivateCellZone, "streaming/activate",
                   hbn::profile::tracyEnabled());
        if (loaded >= config_.maxLoadsPerUpdate) {
            break;
        }
        if (evictedThisUpdate.contains(slot)) {
            continue;
        }
        const CellDesc* cell = partition_.findBySlot(slot);
        if (cell == nullptr || !cell->hasContent()) {
            forcedLoad_.erase(slot);
            continue;
        }
        CellRuntime& runtime = cells_[slot];
        if (runtime.state == CellState::Active || runtime.state == CellState::Loading ||
            runtime.state == CellState::Committing || runtime.state == CellState::Evicting) {
            forcedLoad_.erase(slot);
            continue;
        }
        if (!provider) {
            return fail(error, "streaming service has no cell scene provider");
        }

        runtime.state = CellState::Queued;
        runtime.state = CellState::Loading;
        runtime.entities.clear();
        runtime.nextDestroy = 0;
        runtime.loadedBytes = 0;
        world.events().enqueue(CellLoadStarted{slot, cell->coord});
        ++loadRequests_;
        scene::SceneData document;
        std::string providerError;
        if (!provider(*cell, document, &providerError)) {
            runtime.state = CellState::Failed;
            ++failures_;
            lastError_ = providerError;
            world.events().enqueue(CellFailed{slot, providerError});
            return fail(error, "cell scene provider failed: " + std::move(providerError));
        }
        runtime.state = CellState::Ready;
        runtime.state = CellState::Committing;

        scene::SceneLoadOptions options;
        options.cellSlot = slot;
        if (!loader.instantiate(document, world, options, &providerError)) {
            runtime.state = CellState::Failed;
            ++failures_;
            lastError_ = providerError;
            world.events().enqueue(CellFailed{slot, providerError});
            return fail(error, "cell scene instantiation failed: " + std::move(providerError));
        }

        for (const auto [entity, id] : world.registry().view<const PersistentId>().each()) {
            (void)entity;
            if (cellSlotOf(id) == slot) {
                runtime.entities.push_back(id);
            }
        }
        activateProviders(world, *cell);
        runtime.providersActive = true;
        runtime.state = CellState::Active;
        notifyProvidersActive(world, *cell);
        world.events().enqueue(CellLoaded{slot, cell->coord, runtime.entities});
        forcedLoad_.erase(slot);
        ++loaded;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool StreamingService::updateAsync(World& world, scene::SceneLoader& loader, Vec3 camera,
                                   ICellSceneSource& source, std::string* error) {
    ZoneNamedN(hbnStreamingUpdateAsyncZone, "streaming/update_async", hbn::profile::tracyEnabled());
    if (!validStreamingConfig(config_.plan)) {
        return fail(error, "streaming service is not configured");
    }
    promoteCommits(world);

    std::vector<std::uint16_t> active;
    active.reserve(cells_.size());
    for (const auto& [slot, runtime] : cells_) {
        if (runtime.state == CellState::Active || runtime.state == CellState::Loading ||
            runtime.state == CellState::Committing) {
            active.push_back(slot);
        }
    }

    StreamingPlan plan = planStreaming(partition_, camera, active, config_.plan);

    std::unordered_set<std::uint16_t> alwaysLoaded;
    for (const CellDesc& cell : partition_.cells()) {
        if (cell.alwaysLoaded && cell.hasContent()) {
            alwaysLoaded.insert(cell.slot);
        }
    }
    plan.unload.erase(
        std::remove_if(plan.unload.begin(), plan.unload.end(),
                       [&alwaysLoaded](std::uint16_t slot) { return alwaysLoaded.contains(slot); }),
        plan.unload.end());
    for (const std::uint16_t slot : alwaysLoaded) {
        if (state(slot) != CellState::Active &&
            std::find(plan.load.begin(), plan.load.end(), slot) == plan.load.end()) {
            plan.load.push_back(slot);
        }
    }
    applyCellControls(plan);
    applyActiveCellCap(plan, camera);

    std::unordered_set<std::uint16_t> evictedThisUpdate;
    std::uint32_t destroyBudget = config_.maxUnloadEntitiesPerUpdate;
    const auto queueDestroySlice = [&world, &destroyBudget](CellRuntime& runtime) {
        const std::size_t remaining = runtime.entities.size() - runtime.nextDestroy;
        const std::size_t count =
            destroyBudget == 0 ? remaining : std::min<std::size_t>(destroyBudget, remaining);
        for (std::size_t index = 0; index < count; ++index) {
            world.commands().destroy(runtime.entities[runtime.nextDestroy++]);
        }
        if (destroyBudget != 0) {
            destroyBudget -= static_cast<std::uint32_t>(count);
        }
        return runtime.nextDestroy >= runtime.entities.size();
    };
    const auto finishEviction = [this, &world](std::uint16_t slot, CellRuntime& runtime) {
        runtime.entities.clear();
        runtime.nextDestroy = 0;
        runtime.pendingCommit.reset();
        runtime.pendingScene.reset();
        runtime.loadedBytes = 0;
        runtime.state = CellState::Unloaded;
        world.events().enqueue(CellUnloaded{slot});
        ++unloads_;
    };

    for (auto& [slot, runtime] : cells_) {
        if (runtime.state != CellState::Evicting) {
            continue;
        }
        evictedThisUpdate.insert(slot);
        if (queueDestroySlice(runtime)) {
            finishEviction(slot, runtime);
        }
    }

    std::uint32_t unloaded = 0;
    for (const std::uint16_t slot : plan.unload) {
        ZoneNamedN(hbnStreamingEvictCellZone, "streaming/evict", hbn::profile::tracyEnabled());
        if (unloaded >= config_.maxUnloadsPerUpdate) {
            break;
        }
        const auto it = cells_.find(slot);
        if (it == cells_.end()) {
            forcedUnload_.erase(slot);
            continue;
        }
        if (it->second.state == CellState::Active || it->second.state == CellState::Committing) {
            const CellDesc* cell = partition_.findBySlot(slot);
            if (it->second.providersActive && cell != nullptr) {
                deactivateProviders(world, *cell);
                it->second.providersActive = false;
            }
            it->second.nextDestroy = 0;
            it->second.state = CellState::Evicting;
            it->second.loadedBytes = 0;
            if (cell != nullptr) {
                source.release(*cell);
            }
            forcedUnload_.erase(slot);
            evictedThisUpdate.insert(slot);
            ++unloaded;
            if (queueDestroySlice(it->second)) {
                finishEviction(slot, it->second);
            }
        } else if (it->second.state == CellState::Loading) {
            const bool batchPending = it->second.pendingCommit != nullptr;
            it->second.nextDestroy = 0;
            it->second.state = CellState::Evicting;
            it->second.pendingCommit.reset();
            it->second.pendingScene.reset();
            if (!batchPending) {
                if (const CellDesc* cell = partition_.findBySlot(slot); cell != nullptr) {
                    source.release(*cell);
                }
            }
            it->second.loadedBytes = 0;
            forcedUnload_.erase(slot);
            evictedThisUpdate.insert(slot);
            ++unloaded;
            if (queueDestroySlice(it->second)) {
                finishEviction(slot, it->second);
            }
        } else {
            forcedUnload_.erase(slot);
        }
    }

    std::uint32_t requested = 0;
    for (const std::uint16_t slot : plan.load) {
        ZoneNamedN(hbnStreamingAsyncActivateCellZone, "streaming/activate",
                   hbn::profile::tracyEnabled());
        if (requested >= config_.maxLoadsPerUpdate) {
            break;
        }
        if (evictedThisUpdate.contains(slot)) {
            continue;
        }
        const CellDesc* cell = partition_.findBySlot(slot);
        if (cell == nullptr || !cell->hasContent()) {
            forcedLoad_.erase(slot);
            continue;
        }
        CellRuntime& runtime = cells_[slot];
        if (runtime.state == CellState::Active || runtime.state == CellState::Loading ||
            runtime.state == CellState::Committing || runtime.state == CellState::Evicting) {
            forcedLoad_.erase(slot);
            continue;
        }
        runtime.state = CellState::Queued;
        runtime.loadedBytes = 0;
        std::string requestError;
        if (!source.request(*cell, &requestError)) {
            runtime.state = CellState::Failed;
            ++failures_;
            lastError_ = requestError;
            world.events().enqueue(CellFailed{slot, requestError});
            return fail(error, "cell scene request failed: " + std::move(requestError));
        }
        runtime.state = CellState::Loading;
        world.events().enqueue(CellLoadStarted{slot, cell->coord});
        ++loadRequests_;
        forcedLoad_.erase(slot);
        ++requested;
    }

    std::uint32_t polls = 0;
    std::uint32_t committedCells = 0;
    std::size_t committedEntities = 0;
    bool committedSomething = false;
    const std::uint32_t entityBudget = config_.maxCommitEntitiesPerUpdate;
    const double commitBudgetMs = config_.maxCommitMsPerUpdate;
    const bool chunkedCommit = commitBudgetMs > 0.0;
    const auto commitStart = std::chrono::steady_clock::now();
    lastCommittedEntities_ = 0;
    lastCommitMs_ = 0.0;

    const auto elapsedMs = [&commitStart]() {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() -
                                                         commitStart)
            .count();
    };
    const auto destroyPending = [&world](CellRuntime& runtime) {
        for (const PersistentId id : runtime.entities) {
            world.commands().destroy(id);
        }
        runtime.entities.clear();
        runtime.pendingCommit.reset();
        runtime.pendingScene.reset();
        runtime.loadedBytes = 0;
        runtime.providersActive = false;
    };

    for (auto& [slot, runtime] : cells_) {
        if (runtime.state != CellState::Loading) {
            continue;
        }
        if (polls >= config_.maxPollsPerUpdate && runtime.pendingCommit == nullptr) {
            break;
        }
        if (committedSomething && chunkedCommit && elapsedMs() >= commitBudgetMs) {
            break;
        }
        const CellDesc* cell = partition_.findBySlot(slot);
        if (cell == nullptr) {
            destroyPending(runtime);
            runtime.state = CellState::Failed;
            ++failures_;
            lastError_ = "loading cell disappeared from the partition";
            world.events().enqueue(CellFailed{slot, lastError_});
            return fail(error, lastError_);
        }

        if (runtime.pendingCommit == nullptr) {
            scene::SceneData document;
            std::string pollError;
            const CellSourceState result = source.poll(*cell, document, &pollError);
            ++polls;
            if (result == CellSourceState::Pending) {
                continue;
            }
            if (result == CellSourceState::Failed) {
                runtime.state = CellState::Failed;
                ++failures_;
                lastError_ = pollError;
                world.events().enqueue(CellFailed{slot, pollError});
                source.release(*cell);
                return fail(error, "cell scene load failed: " + std::move(pollError));
            }

            runtime.pendingScene = std::make_shared<scene::SceneData>(std::move(document));
            runtime.pendingCommit = std::make_shared<scene::SceneDeferredCommit>();
            scene::SceneLoadOptions options;
            options.cellSlot = slot;
            std::string beginError;
            if (!loader.beginDeferred(*runtime.pendingScene, options, *runtime.pendingCommit,
                                      &beginError)) {
                runtime.pendingCommit.reset();
                runtime.pendingScene.reset();
                runtime.state = CellState::Failed;
                ++failures_;
                lastError_ = beginError;
                world.events().enqueue(CellFailed{slot, beginError});
                source.release(*cell);
                return fail(error, "cell scene instantiation failed: " + std::move(beginError));
            }
            runtime.loadedBytes = source.loadedBytes(*cell);
            source.release(*cell);
            if (entityBudget > 0 && runtime.pendingCommit->entityCount() > entityBudget) {
                ++oversizedCommits_;
            }
        }

        const std::size_t remaining = runtime.pendingCommit->remaining();
        if (remaining == 0) {
            continue;
        }

        std::uint32_t slice = 0;
        if (chunkedCommit) {
            if (entityBudget > 0) {
                if (committedEntities >= entityBudget) {
                    if (committedSomething) {
                        ++deferredCommits_;
                        continue;
                    }
                    slice = 1;
                } else {
                    slice = static_cast<std::uint32_t>(
                        std::min<std::size_t>(entityBudget - committedEntities, remaining));
                }
            }
        } else if (entityBudget > 0 && committedCells > 0 &&
                   committedEntities + runtime.pendingCommit->entityCount() > entityBudget) {
            ++deferredCommits_;
            continue;
        }

        double remainingMs = 0.0;
        if (chunkedCommit) {
            remainingMs = commitBudgetMs - elapsedMs();
            if (remainingMs <= 0.0) {
                if (committedSomething) {
                    ++deferredCommits_;
                    continue;
                }
                slice = 1;
                remainingMs = 0.0;
            }
        }

        std::vector<PersistentId> created;
        std::string commitError;
        if (!runtime.pendingCommit->commit(world, world.commands(), slice, remainingMs, &created,
                                           &commitError)) {
            for (const PersistentId id : created) {
                world.commands().destroy(id);
            }
            destroyPending(runtime);
            runtime.state = CellState::Failed;
            ++failures_;
            lastError_ = commitError;
            world.events().enqueue(CellFailed{slot, commitError});
            return fail(error, "cell scene instantiation failed: " + std::move(commitError));
        }
        for (const PersistentId id : created) {
            if (world.lookup(id) == entt::null) {
                runtime.entities.push_back(id);
            }
        }
        committedEntities += created.size();
        committedSomething = true;

        if (!runtime.pendingCommit->complete()) {
            if ((entityBudget > 0 && committedEntities >= entityBudget) ||
                (chunkedCommit && elapsedMs() >= commitBudgetMs)) {
                ++deferredCommits_;
            }
            continue;
        }

        activateProviders(world, *cell);
        runtime.providersActive = true;
        runtime.commitFlush = world.commands().flushCount();
        runtime.pendingCommit.reset();
        runtime.pendingScene.reset();
        runtime.state = CellState::Committing;
        ++committedCells;
    }

    lastCommittedEntities_ = committedEntities;
    lastCommitMs_ =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - commitStart)
            .count();
    maxCommitMs_ = std::max(maxCommitMs_, lastCommitMs_);
    if (hbn::profile::tracyEnabled()) {
        TracyPlot("Streaming/commit_ms", lastCommitMs_);
        TracyPlot("Streaming/max_commit_ms", maxCommitMs_);
        TracyPlot("Streaming/committed_entities",
                  static_cast<std::int64_t>(lastCommittedEntities_));
        TracyPlot("Streaming/deferred_commits", static_cast<std::int64_t>(deferredCommits_));
        TracyPlot("Streaming/oversized_commits", static_cast<std::int64_t>(oversizedCommits_));
    }

    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool StreamingService::unloadAll(World& world, std::string* error) {
    promoteCommits(world);
    for (auto& [slot, runtime] : cells_) {
        const bool wasLoaded = runtime.state != CellState::Unloaded;
        if (runtime.providersActive) {
            if (const CellDesc* cell = partition_.findBySlot(slot); cell != nullptr) {
                deactivateProviders(world, *cell);
            }
            runtime.providersActive = false;
        }
        for (std::size_t index = runtime.nextDestroy; index < runtime.entities.size(); ++index) {
            world.commands().destroy(runtime.entities[index]);
        }
        runtime.entities.clear();
        runtime.nextDestroy = 0;
        runtime.pendingCommit.reset();
        runtime.pendingScene.reset();
        runtime.loadedBytes = 0;
        runtime.state = CellState::Evicting;
        runtime.state = CellState::Unloaded;
        if (wasLoaded) {
            world.events().enqueue(CellUnloaded{slot});
            ++unloads_;
        }
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

CellState StreamingService::state(std::uint16_t slot) const noexcept {
    const auto it = cells_.find(slot);
    return it == cells_.end() ? CellState::Unloaded : it->second.state;
}

std::size_t StreamingService::activeCellCount() const noexcept {
    std::size_t count = 0;
    for (const auto& [slot, runtime] : cells_) {
        (void)slot;
        if (runtime.state == CellState::Active) {
            ++count;
        }
    }
    return count;
}

StreamingStats StreamingService::stats() const noexcept {
    StreamingStats result;
    for (const auto& [slot, runtime] : cells_) {
        (void)slot;
        result.loadedBytes += runtime.loadedBytes;
        switch (runtime.state) {
        case CellState::Unloaded:
            break;
        case CellState::Queued:
            ++result.queuedCells;
            break;
        case CellState::Loading:
            ++result.loadingCells;
            break;
        case CellState::Ready:
        case CellState::Committing:
            ++result.committingCells;
            break;
        case CellState::Active:
            ++result.activeCells;
            break;
        case CellState::Evicting:
            ++result.evictingCells;
            result.pendingUnloadEntities += runtime.entities.size() - runtime.nextDestroy;
            break;
        case CellState::Failed:
            ++result.failedCells;
            break;
        }
    }
    result.pinnedCells = pinned_.size();
    result.pendingForceLoads = forcedLoad_.size();
    result.pendingForceUnloads = forcedUnload_.size();
    result.lastCommittedEntities = lastCommittedEntities_;
    result.loadRequests = loadRequests_;
    result.unloads = unloads_;
    result.failures = failures_;
    result.deferredCommits = deferredCommits_;
    result.oversizedCommits = oversizedCommits_;
    result.residentCells = result.activeCells + result.loadingCells + result.committingCells;
    result.lastCommitMs = lastCommitMs_;
    result.maxCommitMs = maxCommitMs_;
    return result;
}

void StreamingService::reset() noexcept {
    cells_.clear();
    pinned_.clear();
    forcedLoad_.clear();
    forcedUnload_.clear();
    lastError_.clear();
    lastCommittedEntities_ = 0;
    lastCommitMs_ = 0.0;
    maxCommitMs_ = 0.0;
    loadRequests_ = 0;
    unloads_ = 0;
    failures_ = 0;
    deferredCommits_ = 0;
    oversizedCommits_ = 0;
}

} // namespace hbn::streaming
