#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace hbn::render {

struct GpuMarkerStats {
    std::uint32_t emitted = 0;
    std::uint32_t skipped = 0;
    std::string last;
};

class GpuMarker {
  public:
    GpuMarker() = default;

    void setEnabled(bool enabled) noexcept;
    bool enabled() const noexcept;

    // Returns true when the caller should issue the backend annotation.
    bool mark(std::string_view name) noexcept;

    const GpuMarkerStats& stats() const noexcept;
    void resetStats() noexcept;

  private:
    GpuMarkerStats stats_;
    bool enabled_ = true;
};

} // namespace hbn::render
