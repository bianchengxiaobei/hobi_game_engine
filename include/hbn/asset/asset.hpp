#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hbn {
namespace scene {
class SceneLoader;
class SceneSettingsLoader;
} // namespace scene
} // namespace hbn

namespace hbn::asset {

class RenderAssetRegistry;

enum class AssetKind : std::uint8_t {
    Raw = 0,
    Mesh,
    Texture,
    Material,
    Scene,
    PipelineSettings,
    FrameSettings,
    PostProcessProfile,
    ShadowSettings,
    VolumetricFogProfile,
    IesProfile,
};

struct AssetGuid {
    std::array<std::uint8_t, 16> bytes{};

    bool valid() const noexcept;
    std::string toHex() const;

    friend bool operator==(const AssetGuid&, const AssetGuid&) = default;
};

struct AssetHandle {
    AssetGuid guid{};
    std::uint32_t generation = 0;
    std::uint32_t packageSlot = 0;

    bool valid() const noexcept { return generation != 0 && packageSlot != 0; }
};

enum class AssetState : std::uint8_t {
    Invalid = 0,
    Loading,
    Ready,
    Failed,
};

struct AssetInfo {
    AssetGuid guid{};
    std::string address;
    std::string path;
    std::string type;
    std::vector<std::string> tags;
};

struct AssetConfig {
    std::string packageName = "game";
    std::string root;
    std::uint32_t workerThreads = 0;
    double frameBudgetMs = 4.0;
    bool verifyBundleOnLoad = true;
};

class AssetService {
  public:
    AssetService();
    ~AssetService();

    AssetService(const AssetService&) = delete;
    AssetService& operator=(const AssetService&) = delete;
    AssetService(AssetService&&) = delete;
    AssetService& operator=(AssetService&&) = delete;

    bool initialize(const AssetConfig& config, std::string* error = nullptr);
    void shutdown();
    bool initialized() const noexcept;

    void update(double budgetMs = -1.0);

    AssetHandle load(std::string_view location, int priority = 0);
    AssetHandle load(std::string_view location, AssetKind kind, int priority = 0);
    AssetHandle loadAsync(std::string_view location, int priority = 0);
    AssetHandle loadAsync(std::string_view location, AssetKind kind, int priority = 0);
    AssetState state(AssetHandle handle) const noexcept;
    bool ready(AssetHandle handle) const noexcept;
    std::span<const std::byte> bytes(AssetHandle handle) const noexcept;
    void release(AssetHandle handle) noexcept;

    std::vector<AssetInfo> assets() const;
    std::optional<AssetInfo> find(std::string_view location) const;
    std::optional<AssetInfo> findByGuid(AssetGuid guid) const;

    std::size_t handleCount() const noexcept;
    bool leaks() const;
    std::string leakReport() const;

  private:
    friend class RenderAssetRegistry;
    friend class hbn::scene::SceneLoader;
    friend class hbn::scene::SceneSettingsLoader;

    const void* readyAsset(AssetHandle handle) const noexcept;
    AssetKind assetKind(AssetHandle handle) const noexcept;

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::asset
