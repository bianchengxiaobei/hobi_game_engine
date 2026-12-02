#include <hbn/streaming/streaming_plan.hpp>

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace hbn::streaming {

bool validStreamingConfig(const StreamingConfig& config) noexcept {
    return config.loadRadius > 0.0f && std::isfinite(config.loadRadius) &&
           config.unloadRadius >= config.loadRadius && std::isfinite(config.unloadRadius);
}

StreamingPlan planStreaming(const WorldPartition& partition, Vec3 camera,
                            std::span<const std::uint16_t> active,
                            const StreamingConfig& config) {
    StreamingPlan plan;
    if (!validStreamingConfig(config)) {
        return plan;
    }

    std::unordered_set<std::uint16_t> activeSet;
    activeSet.reserve(active.size());
    for (const std::uint16_t slot : active) {
        if (slot != 0) {
            activeSet.insert(slot);
        }
    }

    const std::vector<std::uint16_t> desired = partition.slotsWithin(camera, config.loadRadius);
    plan.load.reserve(desired.size());
    for (const std::uint16_t slot : desired) {
        if (!activeSet.contains(slot)) {
            plan.load.push_back(slot);
        }
    }

    const std::vector<std::uint16_t> keep = partition.slotsWithin(camera, config.unloadRadius);
    const std::unordered_set<std::uint16_t> keepSet(keep.begin(), keep.end());
    plan.unload.reserve(activeSet.size());
    for (const std::uint16_t slot : activeSet) {
        if (!keepSet.contains(slot) || partition.findBySlot(slot) == nullptr) {
            plan.unload.push_back(slot);
        }
    }

    std::sort(plan.load.begin(), plan.load.end());
    std::sort(plan.unload.begin(), plan.unload.end());
    return plan;
}

} // namespace hbn::streaming
