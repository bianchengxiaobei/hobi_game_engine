#include <hbn/asset_import/asset_catalog.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <locale>
#include <map>
#include <set>
#include <sstream>
#include <system_error>
#include <utility>

namespace hbn::asset_import {
namespace {

bool SetError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

void AppendQuoted(std::string& output, std::string_view value) {
    output.push_back('"');
    for (const unsigned char character : value) {
        switch (character) {
        case '"':
            output.append("\\\"");
            break;
        case '\\':
            output.append("\\\\");
            break;
        case '\b':
            output.append("\\b");
            break;
        case '\f':
            output.append("\\f");
            break;
        case '\n':
            output.append("\\n");
            break;
        case '\r':
            output.append("\\r");
            break;
        case '\t':
            output.append("\\t");
            break;
        default:
            if (character < 0x20U) {
                constexpr char kHex[] = "0123456789abcdef";
                output.append("\\u00");
                output.push_back(kHex[(character >> 4U) & 0x0FU]);
                output.push_back(kHex[character & 0x0FU]);
            } else {
                output.push_back(static_cast<char>(character));
            }
            break;
        }
    }
    output.push_back('"');
}

std::string FormatNumber(const double value) {
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::setprecision(17) << value;
    return stream.str();
}

bool VariantLess(const AssetCatalogVariant& left, const AssetCatalogVariant& right) {
    const bool leftDefault = left.name == "default";
    const bool rightDefault = right.name == "default";
    if (leftDefault != rightDefault) {
        return leftDefault;
    }
    if (left.name != right.name) {
        return left.name < right.name;
    }
    if (left.guid != right.guid) {
        return left.guid < right.guid;
    }
    return left.address < right.address;
}

AssetCatalog Normalize(const AssetCatalog& catalog) {
    AssetCatalog result;
    result.schema = catalog.schema;
    result.assets = catalog.assets;
    std::sort(result.assets.begin(), result.assets.end(),
              [](const AssetCatalogAsset& left, const AssetCatalogAsset& right) {
                  return left.logicalGuid < right.logicalGuid;
              });
    result.assets.erase(
        std::unique(result.assets.begin(), result.assets.end(),
                    [](const AssetCatalogAsset& left, const AssetCatalogAsset& right) {
                        return left.logicalGuid == right.logicalGuid;
                    }),
        result.assets.end());
    for (AssetCatalogAsset& asset : result.assets) {
        std::sort(asset.variants.begin(), asset.variants.end(), VariantLess);
    }

    result.groups = catalog.groups;
    std::sort(result.groups.begin(), result.groups.end(),
              [](const AssetCatalogGroup& left, const AssetCatalogGroup& right) {
                  return left.name < right.name;
              });
    result.groups.erase(
        std::unique(result.groups.begin(), result.groups.end(),
                    [](const AssetCatalogGroup& left, const AssetCatalogGroup& right) {
                        return left.name == right.name;
                    }),
        result.groups.end());
    for (AssetCatalogGroup& group : result.groups) {
        std::sort(group.assets.begin(), group.assets.end());
        group.assets.erase(std::unique(group.assets.begin(), group.assets.end()),
                           group.assets.end());
    }

    result.meshLods = catalog.meshLods;
    std::sort(result.meshLods.begin(), result.meshLods.end(),
              [](const AssetCatalogMesh& left, const AssetCatalogMesh& right) {
                  return left.guid < right.guid;
              });
    result.meshLods.erase(
        std::unique(result.meshLods.begin(), result.meshLods.end(),
                    [](const AssetCatalogMesh& left, const AssetCatalogMesh& right) {
                        return left.guid == right.guid;
                    }),
        result.meshLods.end());
    for (AssetCatalogMesh& mesh : result.meshLods) {
        std::sort(mesh.lods.begin(), mesh.lods.end(),
                  [](const AssetCatalogMeshLod& left, const AssetCatalogMeshLod& right) {
                      if (left.lod != right.lod) {
                          return left.lod < right.lod;
                      }
                      return left.maxDistance < right.maxDistance;
                  });
    }
    return result;
}

} // namespace
AssetCatalog buildDefaultAssetCatalog(const std::span<const AssetCatalogSourceAsset> assets) {
    AssetCatalog catalog;
    std::map<std::string, std::size_t> index;
    std::set<std::pair<std::string, std::string>> seen;
    for (const AssetCatalogSourceAsset& asset : assets) {
        if (asset.guid.empty()) {
            continue;
        }
        const std::string logical = asset.logicalGuid.empty() ? asset.guid : asset.logicalGuid;
        const std::string variant = asset.variant.empty() ? "default" : asset.variant;
        if (!seen.insert({logical, variant}).second) {
            continue;
        }
        const std::string address = asset.address.empty() ? asset.source : asset.address;
        const auto [found, inserted] = index.emplace(logical, catalog.assets.size());
        if (inserted) {
            catalog.assets.push_back(AssetCatalogAsset{logical, asset.source, {}});
        }
        catalog.assets[found->second].variants.push_back(
            AssetCatalogVariant{variant, asset.guid, address});
    }
    return Normalize(catalog);
}
std::string serializeAssetCatalog(const AssetCatalog& catalog) {
    const AssetCatalog sorted = Normalize(catalog);
    std::string output;
    output.append("{\n  \"schema\": ");
    output.append(std::to_string(sorted.schema));
    output.append(",\n  \"assets\": ");

    if (sorted.assets.empty()) {
        output.append("{}");
    } else {
        output.append("{\n");
        for (std::size_t assetIndex = 0; assetIndex < sorted.assets.size(); ++assetIndex) {
            const AssetCatalogAsset& asset = sorted.assets[assetIndex];
            output.append("    ");
            AppendQuoted(output, asset.logicalGuid);
            output.append(": {\n      \"source\": ");
            AppendQuoted(output, asset.source);
            output.append(",\n      \"variants\": ");
            if (asset.variants.empty()) {
                output.append("[]");
            } else {
                output.append("[\n");
                for (std::size_t variantIndex = 0; variantIndex < asset.variants.size();
                     ++variantIndex) {
                    const AssetCatalogVariant& variant = asset.variants[variantIndex];
                    output.append("        { \"name\": ");
                    AppendQuoted(output, variant.name);
                    output.append(", \"guid\": ");
                    AppendQuoted(output, variant.guid);
                    output.append(", \"address\": ");
                    AppendQuoted(output, variant.address);
                    output.push_back('}');
                    if (variantIndex + 1U != asset.variants.size()) {
                        output.push_back(',');
                    }
                    output.push_back('\n');
                }
                output.append("      ]");
            }
            output.append("\n    }");
            if (assetIndex + 1U != sorted.assets.size()) {
                output.push_back(',');
            }
            output.push_back('\n');
        }
        output.append("  }");
    }

    output.append(",\n  \"groups\": ");
    if (sorted.groups.empty()) {
        output.append("[]");
    } else {
        output.append("[\n");
        for (std::size_t index = 0; index < sorted.groups.size(); ++index) {
            const AssetCatalogGroup& group = sorted.groups[index];
            output.append("    { \"name\": ");
            AppendQuoted(output, group.name);
            output.append(", \"assets\": [");
            for (std::size_t assetIndex = 0; assetIndex < group.assets.size(); ++assetIndex) {
                if (assetIndex != 0U) {
                    output.append(", ");
                }
                AppendQuoted(output, group.assets[assetIndex]);
            }
            output.append("] }");
            if (index + 1U != sorted.groups.size()) {
                output.push_back(',');
            }
            output.push_back('\n');
        }
        output.append("  ]");
    }

    output.append(",\n  \"meshLods\": ");
    if (sorted.meshLods.empty()) {
        output.append("{}");
    } else {
        output.append("{\n");
        for (std::size_t index = 0; index < sorted.meshLods.size(); ++index) {
            const AssetCatalogMesh& mesh = sorted.meshLods[index];
            output.append("    ");
            AppendQuoted(output, mesh.guid);
            output.append(": [");
            for (std::size_t lodIndex = 0; lodIndex < mesh.lods.size(); ++lodIndex) {
                if (lodIndex != 0U) {
                    output.append(", ");
                }
                const AssetCatalogMeshLod& lod = mesh.lods[lodIndex];
                output.append("{ \"lod\": ");
                output.append(std::to_string(lod.lod));
                output.append(", \"maxDistance\": ");
                output.append(FormatNumber(lod.maxDistance));
                output.push_back('}');
            }
            output.append("]");
            if (index + 1U != sorted.meshLods.size()) {
                output.push_back(',');
            }
            output.push_back('\n');
        }
        output.append("  }");
    }
    output.append("\n}\n");
    return output;
}

bool writeAssetCatalogFile(const std::string_view path, const AssetCatalog& catalog,
                           std::string* error) {
    if (path.empty()) {
        return SetError(error, "asset catalog path is empty");
    }
    const std::filesystem::path target(
        std::u8string(reinterpret_cast<const char8_t*>(path.data()), path.size()));
    std::error_code fileError;
    if (target.has_parent_path()) {
        std::filesystem::create_directories(target.parent_path(), fileError);
        if (fileError) {
            return SetError(error, "cannot create asset catalog directory: " + fileError.message());
        }
    }

    std::filesystem::path temporary = target;
    temporary +=
        ".tmp." + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) {
            return SetError(error, "cannot create asset catalog temporary file");
        }
        const std::string text = serializeAssetCatalog(catalog);
        output.write(text.data(), static_cast<std::streamsize>(text.size()));
        if (!output) {
            std::filesystem::remove(temporary, fileError);
            return SetError(error, "cannot write asset catalog temporary file");
        }
    }

    if (std::filesystem::exists(target, fileError)) {
        std::filesystem::remove(target, fileError);
        if (fileError) {
            std::filesystem::remove(temporary, fileError);
            return SetError(error, "cannot replace asset catalog: " + fileError.message());
        }
    }
    std::filesystem::rename(temporary, target, fileError);
    if (fileError) {
        std::filesystem::remove(temporary, fileError);
        return SetError(error, "cannot commit asset catalog: " + fileError.message());
    }
    return true;
}

} // namespace hbn::asset_import
