#pragma once

#include <hbn/asset/asset.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace hbn::asset {

enum class TextureUsage : std::uint8_t {
    Generic = 0,
    TerrainAtlas,
    Water,
    Vegetation,
    Ui,
};

struct TextureResidencyDesc {
    AssetGuid guid{};
    TextureUsage usage = TextureUsage::Generic;
    std::optional<std::uint64_t> cell{};
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    // Mip 0 (full resolution) first; each entry is the resident byte size of that level.
    std::vector<std::uint64_t> mipBytes;
    float importance = 1.0f;
    bool allowMipStreaming = true;
};

struct TextureResidencyConfig {
    // Zero disables the corresponding byte cap.
    std::uint64_t uploadBudgetBytes = 2ull * 1024ull * 1024ull;
    double uploadBudgetMs = 0.5;
    double uploadBytesPerMs = 4.0 * 1024.0 * 1024.0;
    std::uint64_t totalBudgetBytes = 512ull * 1024ull * 1024ull;
    std::uint64_t cellBudgetBytes = 64ull * 1024ull * 1024ull;
    std::uint32_t maxUploadsPerFrame = 8;
    bool mipStreamingSupported = true;
};

struct TextureResidencyStats {
    std::size_t registered = 0;
    std::uint64_t residentBytes = 0;
    std::uint64_t uploadBytes = 0;
    double uploadMs = 0.0;
    std::uint64_t evictedBytes = 0;
    std::uint32_t uploads = 0;
    std::uint32_t evictions = 0;
    std::uint32_t deferredUploads = 0;
    std::uint32_t forcedDowngrades = 0;
    std::uint32_t fullMipFallbacks = 0;
};

struct TextureMipUpload {
    AssetGuid guid{};
    std::uint32_t mip = 0;
    std::uint32_t previousMip = 0;
    std::uint64_t bytes = 0;
    bool eviction = false;
};

struct TextureResidencyInfo {
    AssetGuid guid{};
    TextureUsage usage = TextureUsage::Generic;
    std::optional<std::uint64_t> cell{};
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t mipCount = 0;
    std::uint32_t requestedMip = 0;
    std::uint32_t residentMip = 0;
    float importance = 1.0f;
    std::uint64_t residentBytes = 0;
    std::uint64_t lastUsedFrame = 0;
};

class TextureResidencyService {
  public:
    TextureResidencyService();
    ~TextureResidencyService();

    TextureResidencyService(const TextureResidencyService&) = delete;
    TextureResidencyService& operator=(const TextureResidencyService&) = delete;
    TextureResidencyService(TextureResidencyService&&) = delete;
    TextureResidencyService& operator=(TextureResidencyService&&) = delete;

    void configure(TextureResidencyConfig config);
    const TextureResidencyConfig& config() const noexcept;

    bool registerTexture(const TextureResidencyDesc& desc, std::string* error = nullptr);
    bool unregisterTexture(AssetGuid guid) noexcept;
    bool contains(AssetGuid guid) const noexcept;

    bool setCell(AssetGuid guid, std::uint64_t cell) noexcept;
    bool clearCell(AssetGuid guid) noexcept;
    bool setTargetMip(AssetGuid guid, std::uint32_t mip) noexcept;
    bool setTargetMipByDistance(AssetGuid guid, float distance, float fullDetailDistance,
                                float minimumDetailDistance) noexcept;
    bool setTargetMipByCoverage(AssetGuid guid, float coverage) noexcept;

    std::optional<TextureResidencyInfo> info(AssetGuid guid) const noexcept;

    // Applies the byte, per-cell and upload budgets. At most one upload per texture
    // is returned; coarsening uploads are never deferred.
    const std::vector<TextureMipUpload>& update();
    const TextureResidencyStats& stats() const noexcept;
    void clear() noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::asset
