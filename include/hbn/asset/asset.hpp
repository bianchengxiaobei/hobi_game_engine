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
    Sprite,
    AnimationClip,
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

struct AssetDependency {
    AssetGuid guid{};
    std::string address;
    std::string type;
};

// Engine-neutral mirror of a Parcel AnimationClipAsset channel. Targets are
// Parcel scene entity ids; callers map them to their own skeleton.
enum class AnimationChannelPath : std::uint8_t {
    Translation = 0,
    Rotation,
    Scale,
    Weights,
};

struct AnimationChannelData {
    std::uint64_t target = 0;
    AnimationChannelPath path = AnimationChannelPath::Translation;
    bool step = false;
    bool cubic = false;
    std::vector<float> times;
    std::vector<std::array<float, 4>> values;
    std::vector<std::array<float, 4>> inTangents;
    std::vector<std::array<float, 4>> outTangents;
};

struct AnimationClipData {
    std::string name;
    float duration = 0.0F;
    std::vector<AnimationChannelData> channels;
};

enum class AssetPlayMode : std::uint8_t {
    Package = 0,
    EditorSimulate,
};

struct AssetConfig {
    std::string packageName = "game";
    std::string root;
    AssetPlayMode playMode = AssetPlayMode::Package;
    std::string simulateRoot;     // Required for EditorSimulate; loose cooked root.
    std::string simulateManifest; // Optional; defaults to simulateRoot/manifest.bytes.
    std::uint32_t workerThreads = 0;
    double frameBudgetMs = 4.0;
    bool verifyBundleOnLoad = true;
};

// Mounted language package. `root` is the Parcel builtin root (the directory
// containing manifest.bytes); `name` must be unique within this AssetService.
struct LanguagePackMount {
    std::string name;
    std::string root;
    std::string locale;
};

struct AssetUpdateStats {
    double lastUpdateMs = 0.0;
    double maxUpdateMs = 0.0;
    std::uint64_t updateCount = 0;
};

// Synchronous range reader for a raw asset. The reader keeps the package and
// bundle alive for its lifetime; reads are not valid after AssetService::shutdown.
class RawAssetReader {
  public:
    ~RawAssetReader();

    RawAssetReader(const RawAssetReader&) = delete;
    RawAssetReader& operator=(const RawAssetReader&) = delete;

    bool valid() const noexcept;
    std::uint64_t size() const noexcept;
    bool read(std::uint64_t offset, std::span<std::byte> out, std::string* error = nullptr) const;

  private:
    friend class AssetService;

    struct Impl;
    explicit RawAssetReader(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl_;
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
    AssetPlayMode playMode() const noexcept;
    // Reloads the package manifest. In EditorSimulate mode this also rescans
    // the loose cooked root so newly added GUID files can be loaded.
    bool reloadManifest(std::string* error = nullptr);

    void update(double budgetMs = -1.0);
    const AssetUpdateStats& updateStats() const noexcept;

    AssetHandle load(std::string_view location, int priority = 0);
    AssetHandle load(std::string_view location, AssetKind kind, int priority = 0);
    AssetHandle loadAsync(std::string_view location, int priority = 0);
    AssetHandle loadAsync(std::string_view location, AssetKind kind, int priority = 0);
    // Opens a raw asset for synchronous range reads. Archive raw assets read
    // directly from bundle blocks; non-archive raw assets fall back to one
    // materialized copy. The reader keeps the package bundle alive.
    std::unique_ptr<RawAssetReader> openRaw(std::string_view location,
                                            std::string* error = nullptr);
    AssetState state(AssetHandle handle) const noexcept;
    bool ready(AssetHandle handle) const noexcept;
    std::span<const std::byte> bytes(AssetHandle handle) const noexcept;
    // Copies an AnimationClipAsset into an engine-neutral keyframe view. The
    // handle must be ready and loaded with AssetKind::AnimationClip.
    bool readAnimationClip(AssetHandle handle, AnimationClipData& out,
                           std::string* error = nullptr) const;
    void release(AssetHandle handle) noexcept;

    // Returns base-package assets with active language-pack overrides merged by
    // address; extra language-pack assets are appended.
    std::vector<AssetInfo> assets() const;
    std::vector<AssetDependency> dependencies(std::string_view location) const;
    std::optional<AssetInfo> find(std::string_view location) const;
    std::optional<AssetInfo> findByGuid(AssetGuid guid) const;

    // Mounts a language package. It stays inactive until setActiveLanguagePack.
    // The active package overrides base-package assets by address/GUID; missing
    // assets fall back to the base package. Returns false for invalid or
    // duplicate mounts.
    bool mountLanguagePack(const LanguagePackMount& mount, std::string* error = nullptr);
    // Destroys a mounted package. Fails while it still has active AssetHandles or
    // RawAssetReaders; callers must release those first.
    bool unmountLanguagePack(std::string_view locale, std::string* error = nullptr);
    // Selects a mounted language package by locale. An empty tag selects the base
    // package. Returns false for an unmounted locale and leaves the previous pack.
    bool setActiveLanguagePack(std::string_view locale);
    // Empty when the base package is active.
    std::string_view activeLanguagePack() const noexcept;
    std::vector<LanguagePackMount> mountedLanguagePacks() const;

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
