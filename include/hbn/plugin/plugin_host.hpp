#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <hbn/core/result.hpp>
#include <hbn/plugin/abi.h>
#include <hbn/plugin/foreign_component_store.hpp>

namespace hbn {

class World;

namespace platform {
class IDynamicLibrary;
}

namespace plugin {

class PluginHost {
  public:
    explicit PluginHost(World& world);
    ~PluginHost();

    PluginHost(const PluginHost&) = delete;
    PluginHost& operator=(const PluginHost&) = delete;
    PluginHost(PluginHost&&) = delete;
    PluginHost& operator=(PluginHost&&) = delete;

    Result<void> load(std::string_view path);
    void unload();

    bool loaded() const noexcept;
    const HbnPluginDescV1* descriptor() const noexcept;

    ForeignComponentStore& components() noexcept;
    const ForeignComponentStore& components() const noexcept;

    const std::vector<HbnEntity>& createdEntities() const noexcept;
    std::size_t assetTypeCount() const noexcept;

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

    void cleanupRegistrations();

    World* world_ = nullptr;
    ForeignComponentStore components_;
    std::unique_ptr<platform::IDynamicLibrary> library_;
    const HbnPluginDescV1* desc_ = nullptr;
    HbnHostApiV1 api_{};
    std::vector<std::uint64_t> systems_;
    std::vector<HbnEntity> entities_;
    std::vector<std::uint64_t> componentTypes_;
    std::vector<std::string> assetTypes_;
    std::unordered_map<HbnAsset, std::string> assets_;
    HbnAsset nextAsset_ = 1;
};

} // namespace plugin
} // namespace hbn
