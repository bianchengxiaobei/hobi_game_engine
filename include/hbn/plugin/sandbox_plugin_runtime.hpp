#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <hbn/core/result.hpp>
#include <hbn/platform/process.hpp>
#include <hbn/platform/shared_memory.hpp>
#include <hbn/plugin/sandbox_asset_bridge.hpp>
#include <hbn/plugin/sandbox_event_wire.hpp>
#include <hbn/plugin/sandbox_host_controller.hpp>
#include <hbn/plugin/sandbox_snapshot.hpp>
#include <hbn/plugin/sandbox_world_applier.hpp>

namespace hbn {

class World;
}

namespace hbn::plugin::sandbox {

struct SandboxPluginRuntimeConfig {
    std::string hostExecutable;
    std::string pluginPath;
    std::string expectedPluginSha256;
    std::vector<std::string> allowedPluginRoots;
    std::string workingDirectory;
    std::string appContainerName;
    platform::ChildProcessSecurity security = platform::ChildProcessSecurity::RestrictedToken;
    std::vector<platform::ChildProcessNetworkCapability> networkCapabilities;
    std::size_t snapshotSlotBytes = 256u * 1024u;
    std::uint32_t attachTimeoutMs = 5000;
    std::uint32_t frameTimeoutMs = 100;
    std::uint32_t stopTimeoutMs = 5000;
    std::uint32_t autoRestartAttempts = 0;
    std::function<void(const SandboxLogEvent&)> logSink;
    std::vector<SandboxComponentBinding> componentBindings;
    SandboxAssetBridgeConfig assetBridge;
};

class SandboxPluginRuntime {
  public:
    SandboxPluginRuntime();
    ~SandboxPluginRuntime();

    SandboxPluginRuntime(const SandboxPluginRuntime&) = delete;
    SandboxPluginRuntime& operator=(const SandboxPluginRuntime&) = delete;
    SandboxPluginRuntime(SandboxPluginRuntime&&) = delete;
    SandboxPluginRuntime& operator=(SandboxPluginRuntime&&) = delete;

    Result<void> start(World& world, SandboxPluginRuntimeConfig config);
    Result<void> restart();
    Result<void> beginFrame(float dt);
    Result<void> endFrame();
    Result<void> stop();
    void terminate() noexcept;

    bool ready() const noexcept { return ready_; }
    bool running() const noexcept;
    bool ownsEntity(std::uint64_t handle) const noexcept;
    std::uint32_t processId() const noexcept;
    SandboxHostState state() const noexcept;
    const std::string& pluginPath() const noexcept { return config_.pluginPath; }
    const std::string& pluginName() const noexcept { return pluginName_; }
    const std::string& lastError() const noexcept { return lastError_; }
    std::uint32_t restartCount() const noexcept { return restartCount_; }
    std::size_t assetCount() const noexcept;

  private:
    Result<void> pumpUntilReady();
    Result<void> pumpUntilHeartbeat();
    Result<SandboxCommandOutcome> handleCommand(const SandboxReceivedCommand& command);
    Result<void> readResultSnapshot();
    Result<void> recoverFromCrash(std::string error);
    void releaseOwnedEntities() noexcept;
    void fail(std::string message);
    void resetTransport();

    World* world_ = nullptr;
    SandboxPluginRuntimeConfig config_;
    std::string pluginName_;
    std::unique_ptr<SandboxHostController> controller_;
    std::unique_ptr<SandboxWorldApplier> applier_;
    std::unique_ptr<SandboxAssetBridge> assetBridge_;
    std::unique_ptr<platform::ISharedMemory> inputMemory_;
    std::unique_ptr<platform::ISharedMemory> resultMemory_;
    std::unique_ptr<SandboxSnapshotWriter> inputWriter_;
    std::unique_ptr<SandboxSnapshotReader> resultReader_;
    std::size_t snapshotSlotBytes_ = 0;
    std::uint32_t restartCount_ = 0;
    bool ready_ = false;
    std::string lastError_;
};

} // namespace hbn::plugin::sandbox
