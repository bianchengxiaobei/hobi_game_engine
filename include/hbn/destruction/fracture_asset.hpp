#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <hbn/asset/asset.hpp>
#include <hbn/destruction/destruction.hpp>

namespace hbn::destruction {

struct FractureAsset {
    std::uint32_t version = 0;
    asset::AssetGuid sourceMesh{};
    std::string sourceHash;
    asset::AssetGuid intactMesh{};
    float health = 100.0F;
    float impactThreshold = 10.0F;
    float debrisLifetime = 5.0F;
    std::uint32_t maxChunks = 32;
    std::vector<FractureChunkDesc> chunks;
    std::uint64_t contentHash = 0;
    std::uint64_t topologyHash = 0;

    [[nodiscard]] bool valid() const noexcept {
        return version == 1 && sourceMesh.valid() && !sourceHash.empty() && maxChunks > 0 &&
               maxChunks <= 64 && !chunks.empty();
    }
};

struct FractureAssetCacheStats {
    std::uint64_t lookups = 0;
    std::uint64_t hits = 0;
    std::uint64_t misses = 0;
    std::size_t entries = 0;
};

[[nodiscard]] bool fractureAssetParsingAvailable() noexcept;
[[nodiscard]] bool fractureSourceHashMatches(const FractureAsset& asset,
                                             std::string_view expectedSourceHash) noexcept;
[[nodiscard]] std::uint64_t hashFractureBytes(std::string_view text) noexcept;
bool parseFractureAsset(std::string_view text, FractureAsset& out, std::string* error = nullptr);
bool loadFractureAsset(asset::AssetService& assets, std::string_view location, FractureAsset& out,
                       std::string* error = nullptr);

class FractureAssetCache {
  public:
    void clear() noexcept;
    [[nodiscard]] std::size_t size() const noexcept;
    [[nodiscard]] std::shared_ptr<const FractureAsset> find(std::string_view key) const;

    std::shared_ptr<const FractureAsset> store(std::string key, FractureAsset asset);
    bool load(asset::AssetService& assets, std::string_view location,
              std::shared_ptr<const FractureAsset>& out, std::string* error = nullptr);

    [[nodiscard]] const FractureAssetCacheStats& stats() const noexcept;

  private:
    std::unordered_map<std::string, std::shared_ptr<const FractureAsset>> assets_;
    FractureAssetCacheStats stats_;
};

// Reads prebaked `.hbnfracture` RawFiles by the GUID stored on Destructible.
// The provider owns a cache; a missing/invalid asset returns false so
// DestructionSystem can report the provider failure without crashing.
class PrebakedFractureProvider final : public FractureProvider {
  public:
    explicit PrebakedFractureProvider(asset::AssetService& assets) noexcept;

    bool fracture(const FractureRequest& request, std::vector<FractureChunkDesc>& chunks,
                  std::string* error = nullptr) override;

    [[nodiscard]] const FractureAssetCache& cache() const noexcept { return cache_; }

  private:
    asset::AssetService* assets_ = nullptr;
    FractureAssetCache cache_;
};

} // namespace hbn::destruction
