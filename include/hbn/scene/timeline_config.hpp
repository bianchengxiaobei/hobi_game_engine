#pragma once

#include <vector>

#include <hbn/asset/asset.hpp>
#include <hbn/core/ids.hpp>

namespace hbn {

// Persisted Timeline playback configuration. A scene entity carrying this POD
// is synchronized by TimelineService, which creates or updates the runtime
// TimelinePlayer. The config is pure engine data: hbn_scene must not depend on
// hbn_timeline. Bindings are stored in Timeline binding-slot order.
struct TimelinePlayerConfig {
    asset::AssetGuid asset{};
    bool loop = false;
    float speed = 1.0f;
    std::vector<PersistentId> bindings;
    double startTime = 0.0;
};

} // namespace hbn
