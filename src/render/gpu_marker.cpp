#include "gpu_marker.hpp"

namespace hbn::render {

void GpuMarker::setEnabled(const bool enabled) noexcept { enabled_ = enabled; }

bool GpuMarker::enabled() const noexcept { return enabled_; }

bool GpuMarker::mark(const std::string_view name) noexcept {
    if (!enabled_ || name.empty()) {
        ++stats_.skipped;
        return false;
    }
    stats_.last.assign(name.data(), name.size());
    ++stats_.emitted;
    return true;
}

const GpuMarkerStats& GpuMarker::stats() const noexcept { return stats_; }

void GpuMarker::resetStats() noexcept {
    stats_.emitted = 0;
    stats_.skipped = 0;
    stats_.last.clear();
}

} // namespace hbn::render
