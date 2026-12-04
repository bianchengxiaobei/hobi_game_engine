#pragma once

#include <hbn/asset/asset.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::asset {

class RenderAssetRegistry;

struct AssetVariantEntry {
    std::string name;
    AssetGuid guid{};
    std::string address;
};

struct AssetVariantSet {
    AssetGuid logical{};
    std::string source;
    std::vector<AssetVariantEntry> variants;
};

class AssetCatalogService {
  public:
    AssetCatalogService();
    ~AssetCatalogService();

    AssetCatalogService(const AssetCatalogService&) = delete;
    AssetCatalogService& operator=(const AssetCatalogService&) = delete;
    AssetCatalogService(AssetCatalogService&&) = delete;
    AssetCatalogService& operator=(AssetCatalogService&&) = delete;

    // Parses schema-1 asset_catalog.json. A failed load keeps the previous
    // catalog; ordinary asset loading is never involved.
    bool load(AssetService& assets, std::string_view catalogPath, std::string* error = nullptr);
    bool reload(std::string* error = nullptr);

    [[nodiscard]] const AssetVariantSet* find(AssetGuid logical) const noexcept;
    [[nodiscard]] std::span<const AssetVariantSet> assets() const noexcept;
    [[nodiscard]] std::vector<std::string> groupNames() const;
    [[nodiscard]] bool hasVariant(AssetGuid logical, std::string_view variant) const noexcept;
    // Returns the requested variant, or the default entry when the variant is
    // absent. Returns nullopt for an unknown logical asset.
    [[nodiscard]] std::optional<AssetVariantEntry> resolve(AssetGuid logical,
                                                           std::string_view variant) const;
    [[nodiscard]] std::vector<std::string> variantNames(AssetGuid logical) const;
    [[nodiscard]] std::span<const std::string> groupAssets(std::string_view group) const;
    [[nodiscard]] std::optional<float> lodDistance(AssetGuid mesh, std::uint32_t lod) const;

  private:
    struct Impl;
    friend bool ParseCatalogJson(const std::string&, std::string_view, Impl&, std::string*);
    std::unique_ptr<Impl> impl_;
    friend class AssetVariantService;
};

enum class VariantLoadState : std::uint8_t { Idle, Loading, Ready, Failed };

struct VariantStatus {
    std::string variant;
    VariantLoadState state = VariantLoadState::Idle;
    std::string error;
};

class AssetVariantService {
  public:
    AssetVariantService();
    ~AssetVariantService();

    AssetVariantService(const AssetVariantService&) = delete;
    AssetVariantService& operator=(const AssetVariantService&) = delete;
    AssetVariantService(AssetVariantService&&) = delete;
    AssetVariantService& operator=(AssetVariantService&&) = delete;

    bool initialize(AssetService& assets, RenderAssetRegistry& registry,
                    AssetCatalogService& catalog, std::string* error = nullptr);
    void update(double budgetMs = 0.0);

    // Starts an asynchronous physical load/register/alias switch. A missing
    // variant falls back to the default entry. The previous alias stays active
    // until the new asset is ready; failures keep it and set Failed state.
    bool setVariant(AssetGuid logical, std::string_view variant, std::string* error = nullptr);
    bool setGroupVariant(std::string_view group, std::string_view variant,
                         std::string* error = nullptr);
    [[nodiscard]] std::string activeVariant(AssetGuid logical) const;
    [[nodiscard]] VariantStatus status(AssetGuid logical) const;

    // Cancels pending loads. Active variant handles stay owned until a switch
    // or shutdown; callers remove old registry assets explicitly when desired.
    void releaseUnused();
    void shutdown();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::asset
