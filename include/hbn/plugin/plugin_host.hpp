#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

#include <hbn/core/result.hpp>
#include <hbn/plugin/abi.h>
#include <hbn/plugin/foreign_component_store.hpp>
#include <hbn/plugin/plugin_library_cache.hpp>

namespace hbn {

class World;
}

namespace hbn::plugin {

struct PluginInfo {
    std::string name;
    std::string version;
    std::string path;
    std::uint32_t apiVersion = 0;
    std::vector<std::string> dependencies;
};

struct PluginStats {
    std::size_t entities = 0;
    std::size_t componentTypes = 0;
    std::size_t componentBytes = 0;
    std::size_t systems = 0;
    std::size_t assets = 0;
    std::size_t assetTypes = 0;
};

struct PluginLimits {
    std::size_t maxEntities = 65536;
    std::size_t maxComponentTypes = 256;
    std::size_t maxComponentBytes = 64u * 1024u * 1024u;
    std::size_t maxSystems = 256;
    std::size_t maxAssets = 1024;
    double maxSystemUpdateMs = 8.0;
    int maxConsecutiveOverBudget = 3;
};

class PluginHost {
  public:
    using ComponentTypeValidator = std::function<bool(std::uint64_t, std::string_view)>;
    using AssetTypeValidator = std::function<bool(std::string_view)>;

    explicit PluginHost(World& world);
    ~PluginHost();

    PluginHost(const PluginHost&) = delete;
    PluginHost& operator=(const PluginHost&) = delete;
    PluginHost(PluginHost&&) = delete;
    PluginHost& operator=(PluginHost&&) = delete;

    Result<void> load(std::string_view path);
    Result<void> attach(std::shared_ptr<PluginLibrary> library);
    Result<void> suspend();
    Result<void> resume();
    void unload();

    bool loaded() const noexcept;
    const HbnPluginDescV1* descriptor() const noexcept;
    const std::shared_ptr<PluginLibrary>& library() const noexcept;

    ForeignComponentStore& components() noexcept;
    const ForeignComponentStore& components() const noexcept;

    const std::vector<HbnEntity>& createdEntities() const noexcept;
    std::size_t assetTypeCount() const noexcept;
    PluginStats stats() const noexcept;

    std::vector<std::uint64_t> componentTypeIds() const;
    std::vector<std::string> assetTypeNames() const;
    std::vector<ForeignComponentAllocation> componentAllocations() const;

    void setComponentTypeValidator(ComponentTypeValidator validator);
    void setAssetTypeValidator(AssetTypeValidator validator);
    void setLimits(const PluginLimits& limits) noexcept;
    const PluginLimits& limits() const noexcept;

    bool failed() const noexcept;
    std::string lastError() const;
    bool detachFailed() const noexcept;
    void stopSystems() noexcept;

  private:
    static std::uint64_t registerComponentTypeCallback(void* host, const HbnComponentDesc* desc);
    static HbnEntity createEntityCallback(void* host);
    static void destroyEntityCallback(void* host, HbnEntity entity);
    static void* getComponentCallback(void* host, HbnEntity entity, std::uint64_t typeId);
    static std::int32_t addComponentCallback(void* host, HbnEntity entity, std::uint64_t typeId,
                                             const void* data);
    static void removeComponentCallback(void* host, HbnEntity entity, std::uint64_t typeId);
    static void registerSystemCallback(void* host, const HbnSystemDesc* desc);
    static void logCallback(std::int32_t level, const char* category, const char* message);
    static HbnAsset loadAssetCallback(void* host, const char* guid);
    static void releaseAssetCallback(void* host, HbnAsset asset);
    static std::uint64_t registerAssetTypeCallback(void* host, const HbnAssetTypeDesc* desc);

    enum class CallRescue : std::uint8_t { Ok, Exception, Seh };

    static CallRescue callAttach(const HbnPluginDescV1* desc, void* host, const HbnHostApiV1* api,
                                 std::int32_t* result);
    static CallRescue callDetach(const HbnPluginDescV1* desc, void* host);
    static CallRescue callSystem(const HbnSystemUpdateFn update, void* userData, float dt);
    static void invokeSystem(PluginHost* self, HbnSystemUpdateFn update, void* userData, float dt);

    bool checkOwnerThread(std::string_view operation);
    void fail(std::string message);
    void cleanupRegistrations();
    void detach(bool keepLibrary);

    World* world_ = nullptr;
    ForeignComponentStore components_;
    std::shared_ptr<PluginLibrary> library_;
    const HbnPluginDescV1* desc_ = nullptr;
    HbnHostApiV1 api_{};
    std::vector<std::uint64_t> systems_;
    std::vector<HbnEntity> entities_;
    std::vector<std::uint64_t> componentTypes_;
    std::vector<std::string> assetTypes_;
    std::unordered_map<HbnAsset, std::string> assets_;
    HbnAsset nextAsset_ = 1;
    ComponentTypeValidator componentTypeValidator_;
    AssetTypeValidator assetTypeValidator_;
    PluginLimits limits_;
    std::thread::id ownerThread_;
    std::atomic<bool> failed_{false};
    std::atomic<bool> detachFailed_{false};
    mutable std::mutex failureMutex_;
    std::string lastError_;
    int overBudgetCount_ = 0;
};

} // namespace hbn::plugin
