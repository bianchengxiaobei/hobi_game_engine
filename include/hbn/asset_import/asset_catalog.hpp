#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::asset_import {

inline constexpr std::uint32_t kAssetCatalogSchema = 1;
inline constexpr std::string_view kAssetCatalogFileName = "asset_catalog.json";

struct AssetCatalogVariant {
    std::string name;
    std::string guid;
    std::string address;
};

struct AssetCatalogAsset {
    std::string logicalGuid;
    std::string source;
    std::vector<AssetCatalogVariant> variants;
};

struct AssetCatalogGroup {
    std::string name;
    std::vector<std::string> assets;
};

struct AssetCatalogMeshLod {
    std::uint32_t lod = 0;
    double maxDistance = 0.0;
};

struct AssetCatalogMesh {
    std::string guid;
    std::vector<AssetCatalogMeshLod> lods;
};

struct AssetCatalog {
    std::uint32_t schema = kAssetCatalogSchema;
    std::vector<AssetCatalogAsset> assets;
    std::vector<AssetCatalogGroup> groups;
    std::vector<AssetCatalogMesh> meshLods;
};

struct AssetCatalogSourceAsset {
    std::string guid;
    std::string source;
    std::string address;
    std::string logicalGuid;
    std::string variant;
};

// Builds the schema-1 catalog grouped by logical/default GUID. Missing logical
// GUIDs and variant names fall back to guid/default; serialization sorts all
// collections and drops duplicate logical/variant pairs.
[[nodiscard]] AssetCatalog
buildDefaultAssetCatalog(std::span<const AssetCatalogSourceAsset> assets);

// Stable schema-1 JSON: assets by logical GUID, variants with default first, then groups
// and meshLods by name/GUID. Identical input produces identical bytes across runs.
[[nodiscard]] std::string serializeAssetCatalog(const AssetCatalog& catalog);

// Writes `serializeAssetCatalog(catalog)` through a sibling temporary file.
[[nodiscard]] bool writeAssetCatalogFile(std::string_view path, const AssetCatalog& catalog,
                                         std::string* error = nullptr);

} // namespace hbn::asset_import
