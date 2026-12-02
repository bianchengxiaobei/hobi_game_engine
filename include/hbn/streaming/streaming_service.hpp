#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <hbn/core/ids.hpp>
#include <hbn/core/math.hpp>
#include <hbn/streaming/cell_state.hpp>
#include <hbn/streaming/events.hpp>
#include <hbn/streaming/streaming_plan.hpp>
#include <hbn/streaming/world_partition.hpp>

namespace hbn {

class CommandBuffer;
class World;

namespace scene {
class SceneData;
class SceneDeferredCommit;
class SceneLoader;
} // namespace scene

namespace streaming {

// Synchronous cell scene provider used by offline tools and tests. Runtime
// streaming uses ICellSceneSource below.
using CellSceneProvider = std::function<bool(const CellDesc&, scene::SceneData&, std::string*)>;

enum class CellSourceState : std::uint8_t {
    Pending = 0,
    Ready,
    Failed,
};

class ICellSceneSource {
  public:
    virtual ~ICellSceneSource() = default;

    virtual bool request(const CellDesc& cell, std::string* error) = 0;
    virtual CellSourceState poll(const CellDesc& cell, scene::SceneData& out,
                                 std::string* error) = 0;
    virtual void release(const CellDesc& cell) noexcept = 0;
    // Bytes held for a ready cell; used only for diagnostics.
    virtual std::size_t loadedBytes(const CellDesc&) const noexcept { return 0; }
};

// Optional per-cell content hook. Providers must outlive the StreamingService
// that references them. Activating/deactivating hooks may queue structural
// changes on the supplied command buffer.
class ICellContentProvider {
  public:
    virtual ~ICellContentProvider() = default;

    virtual void onCellActivating(World&, const CellDesc&, CommandBuffer&) {}
    virtual void onCellActive(World&, const CellDesc&) {}
    virtual void onCellDeactivating(World&, const CellDesc&, CommandBuffer&) {}
};

struct StreamingServiceConfig {
    StreamingConfig plan;
    std::uint32_t maxLoadsPerUpdate = 1;
    std::uint32_t maxUnloadsPerUpdate = 1;
    // Entity budget for destroying evicted cell entities in one updateAsync
    // call. 0 queues the whole cell immediately (legacy behavior). When set,
    // the cell stays Evicting until all of its entities have been queued, so a
    // large cell does not create a multi-millisecond EndFrame destroy spike.
    std::uint32_t maxUnloadEntitiesPerUpdate = 0;
    std::uint32_t maxPollsPerUpdate = 8;
    // Entity budget for one updateAsync call. 0 disables it. With a time
    // budget it also caps each per-cell slice; without one, a ready cell is
    // deferred when the whole cell would exceed it (the first cell is still
    // allowed so a single oversized cell cannot starve). This is also the
    // practical bound on per-flush component transfer: EndFrame flush time is
    // not part of maxCommitMsPerUpdate, so large values can create commit-frame
    // spikes even when decode stays under the time budget.
    std::uint32_t maxCommitEntitiesPerUpdate = 0;
    // Wall-clock budget for streaming service work in one updateAsync call, in
    // milliseconds. 0 disables it. When set, a single cell is sliced across
    // updates (at least one entity per slice). Source poll, beginDeferred /
    // staging prepare, decode and command queueing are checked against this
    // budget; a single poll/prepare/queue call is not preemptible, so the first
    // slice can still overshoot. The EndFrame command flush is not included.
    double maxCommitMsPerUpdate = 0.0;
    // Maximum number of simultaneously resident cells (Active/Loading/
    // Committing); 0 disables the cap. Cells are ranked by XZ distance from the
    // camera to their bounds, nearest first. Cells outside the capped set are
    // unloaded even inside unloadRadius, so a moving camera cannot starve new
    // cells behind old residents. alwaysLoaded, pinned and forced-load cells
    // are mandatory and may exceed the cap.
    std::uint32_t maxActiveCells = 0;
};

struct StreamingStats {
    std::uint32_t activeCells = 0;
    std::uint32_t queuedCells = 0;
    std::uint32_t loadingCells = 0;
    std::uint32_t committingCells = 0;
    std::uint32_t failedCells = 0;
    std::uint32_t evictingCells = 0;
    // Entities still waiting for destroy queueing across Evicting cells.
    std::size_t pendingUnloadEntities = 0;
    std::size_t pinnedCells = 0;
    std::size_t pendingForceLoads = 0;
    std::size_t pendingForceUnloads = 0;
    std::size_t lastCommittedEntities = 0;
    std::uint64_t loadRequests = 0;
    std::uint64_t unloads = 0;
    std::uint64_t failures = 0;
    std::uint64_t deferredCommits = 0;
    std::uint64_t oversizedCommits = 0;
    std::uint64_t loadedBytes = 0;
    std::size_t residentCells = 0;
    double lastCommitMs = 0.0;
    double maxCommitMs = 0.0;
};

class StreamingService {
  public:
    StreamingService() = default;
    ~StreamingService() = default;

    StreamingService(const StreamingService&) = delete;
    StreamingService& operator=(const StreamingService&) = delete;
    StreamingService(StreamingService&&) noexcept = default;
    StreamingService& operator=(StreamingService&&) noexcept = default;

    bool configure(WorldPartition partition, const StreamingServiceConfig& config,
                   std::string* error = nullptr);

    bool registerProvider(std::string name, ICellContentProvider* provider);
    bool unregisterProvider(std::string_view name);
    void clearProviders() noexcept;

    // Synchronous load/unload at most the configured number of cells. Loads
    // are instantiated immediately; destroys are queued on the world command
    // buffer and take effect at EndFrame.
    bool update(World& world, scene::SceneLoader& loader, Vec3 camera,
                const CellSceneProvider& provider, std::string* error = nullptr);

    // Async request/poll variant. Requests are issued up to
    // maxLoadsPerUpdate and polled up to maxPollsPerUpdate per call. Ready
    // documents are queued with SceneLoader::instantiateDeferred; cells become
    // Active on the first update after the world command buffer flushes.
    bool updateAsync(World& world, scene::SceneLoader& loader, Vec3 camera,
                     ICellSceneSource& source, std::string* error = nullptr);

    // Queues destruction of every tracked cell entity, including cells whose
    // deferred commit has not flushed yet.
    bool unloadAll(World& world, std::string* error = nullptr);

    CellState state(std::uint16_t slot) const noexcept;
    std::size_t activeCellCount() const noexcept;
    std::size_t pinnedCellCount() const noexcept { return pinned_.size(); }
    StreamingStats stats() const noexcept;
    const std::string& lastError() const noexcept { return lastError_; }
    const StreamingServiceConfig& config() const noexcept { return config_; }
    const WorldPartition& partition() const noexcept { return partition_; }

    // Pinned cells stay resident regardless of camera distance and bypass the
    // unload budget. Returns false for empty/unknown slots.
    bool setPinned(std::uint16_t slot, bool pinned);
    bool isPinned(std::uint16_t slot) const noexcept { return pinned_.contains(slot); }

    // One-shot overrides for the next update. forceLoad also bypasses camera
    // distance; forceUnload wins over pin/forceLoad for that update. Both are
    // consumed once the request/unload is issued or the cell is already in the
    // target state.
    bool forceLoad(std::uint16_t slot);
    bool forceUnload(std::uint16_t slot);

    void reset() noexcept;

  private:
    struct CellRuntime {
        CellState state = CellState::Unloaded;
        std::vector<PersistentId> entities;
        std::size_t nextDestroy = 0;
        std::uint64_t commitFlush = 0;
        std::size_t loadedBytes = 0;
        bool providersActive = false;
        std::shared_ptr<scene::SceneData> pendingScene;
        std::shared_ptr<scene::SceneDeferredCommit> pendingCommit;
    };

    void promoteCommits(World& world);
    void activateProviders(World& world, const CellDesc& cell);
    void notifyProvidersActive(World& world, const CellDesc& cell);
    void deactivateProviders(World& world, const CellDesc& cell);
    void applyCellControls(StreamingPlan& plan) const;
    void applyActiveCellCap(StreamingPlan& plan, Vec3 camera) const;

    WorldPartition partition_;
    StreamingServiceConfig config_;
    std::unordered_map<std::uint16_t, CellRuntime> cells_;
    std::vector<std::pair<std::string, ICellContentProvider*>> providers_;
    std::unordered_set<std::uint16_t> pinned_;
    std::unordered_set<std::uint16_t> forcedLoad_;
    std::unordered_set<std::uint16_t> forcedUnload_;
    std::string lastError_;
    std::size_t lastCommittedEntities_ = 0;
    std::uint64_t loadRequests_ = 0;
    std::uint64_t unloads_ = 0;
    std::uint64_t failures_ = 0;
    std::uint64_t deferredCommits_ = 0;
    std::uint64_t oversizedCommits_ = 0;
    double lastCommitMs_ = 0.0;
    double maxCommitMs_ = 0.0;
};

} // namespace streaming
} // namespace hbn
