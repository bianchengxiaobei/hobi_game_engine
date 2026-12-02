#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <hbn/core/result.hpp>
#include <hbn/plugin/plugin_host.hpp>

namespace hbn {

class World;
}

namespace hbn::plugin {

enum class PluginState : std::uint8_t {
    Unloaded,
    Loading,
    Active,
    Suspended,
    Quiescing,
    Failed,
};

struct PluginStatus {
    PluginInfo info;
    PluginState state = PluginState::Unloaded;
    bool enabled = true;
    std::string lastError;
    PluginStats stats;
    PluginStats leakedAfterUnload;
    std::vector<ForeignComponentAllocation> componentAllocations;
    std::vector<ForeignComponentAllocation> leakedAllocations;
    PluginLimits limits;
    bool quarantined = false;
    std::size_t hostRefs = 0;
    bool sticky = false;
    bool libraryLoaded = false;
};

// Owns plugin instances for one World. The manager must be destroyed (or shut
// down) before the referenced World is destroyed.
class PluginManager {
  public:
    explicit PluginManager(World& world);
    ~PluginManager();

    PluginManager(const PluginManager&) = delete;
    PluginManager& operator=(const PluginManager&) = delete;
    PluginManager(PluginManager&&) = delete;
    PluginManager& operator=(PluginManager&&) = delete;

    Result<void> discover(std::string_view manifestPath);
    Result<void> load(std::string_view path);
    Result<void> loadEnabled();

    bool requestLoad(std::string_view path);
    bool requestUnload(std::string_view name);
    bool requestReload(std::string_view name);
    bool requestSetEnabled(std::string_view name, bool enabled);

    void beginFrame();
    void endFrame();

    void suspendAll();
    void resumeAll();
    void shutdown(bool keepLibraries = false);

    void setLimits(const PluginLimits& limits);
    const PluginLimits& limits() const noexcept;

    std::vector<PluginStatus> statuses() const;
    std::vector<std::string> enabledPaths() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::plugin
