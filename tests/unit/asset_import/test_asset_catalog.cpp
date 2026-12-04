#include <hbn/asset_import/asset_catalog.hpp>

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace {

using hbn::asset_import::AssetCatalog;
using hbn::asset_import::AssetCatalogGroup;
using hbn::asset_import::AssetCatalogMesh;
using hbn::asset_import::AssetCatalogMeshLod;
using hbn::asset_import::AssetCatalogSourceAsset;
using hbn::asset_import::buildDefaultAssetCatalog;
using hbn::asset_import::serializeAssetCatalog;
using hbn::asset_import::writeAssetCatalogFile;

class TempDirectory {
  public:
    TempDirectory() {
        static std::atomic<std::uint64_t> counter{0};
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ =
            std::filesystem::temp_directory_path() / ("hbn_asset_catalog_" + std::to_string(stamp) +
                                                      "_" + std::to_string(counter.fetch_add(1)));
        std::filesystem::create_directories(path_);
    }

    ~TempDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    TempDirectory(const TempDirectory&) = delete;
    TempDirectory& operator=(const TempDirectory&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

  private:
    std::filesystem::path path_;
};

std::string ReadText(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

} // namespace

TEST_CASE("asset catalog defaults are deduplicated and sorted") {
    const std::vector<AssetCatalogSourceAsset> assets{
        {"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", "Assets/B.png", "Assets/B.png"},
        {"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "Assets/A.png", "Assets/A.png#default"},
        {"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "Assets/A.png", "Assets/A.png#duplicate"},
    };
    const AssetCatalog catalog = buildDefaultAssetCatalog(assets);
    REQUIRE(catalog.assets.size() == 2U);
    CHECK(catalog.assets[0].logicalGuid == "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    CHECK(catalog.assets[0].variants.size() == 1U);
    CHECK(catalog.assets[0].variants[0].name == "default");
    CHECK(catalog.assets[0].variants[0].guid == "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    CHECK(catalog.assets[0].variants[0].address == "Assets/A.png#default");

    const std::string text = serializeAssetCatalog(catalog);
    CHECK(text.find("\"schema\": 1") != std::string::npos);
    CHECK(text.find("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa") <
          text.find("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"));
    CHECK(text.find("Assets/A.png#duplicate") == std::string::npos);

    const std::vector<AssetCatalogSourceAsset> reversed{assets[1], assets[0], assets[2]};
    CHECK(serializeAssetCatalog(buildDefaultAssetCatalog(reversed)) == text);
}

TEST_CASE("asset catalog serializes groups and lods in stable order") {
    AssetCatalog catalog;
    catalog.assets.push_back({"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", "Assets/B.png", {}});
    catalog.assets.push_back({"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "Assets/A.png", {}});
    catalog.groups.push_back({"ZGroup", {"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"}});
    catalog.groups.push_back(
        {"AGroup", {"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}});
    catalog.meshLods.push_back({"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", {{2, 50.0}, {1, 25.0}}});
    catalog.meshLods.push_back({"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", {{1, 10.0}}});

    const std::string text = serializeAssetCatalog(catalog);
    CHECK(text.find("\"AGroup\"") < text.find("\"ZGroup\""));
    CHECK(text.find("\"source\": \"Assets/A.png\"") < text.find("\"source\": \"Assets/B.png\""));
    CHECK(text.find("{ \"lod\": 1, \"maxDistance\": 25}") != std::string::npos);
    CHECK(text.find("{ \"lod\": 2, \"maxDistance\": 50}") != std::string::npos);
}

TEST_CASE("asset catalog groups variants under the logical guid") {
    const std::vector<AssetCatalogSourceAsset> assets{
        {"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", "Assets/Hero.png", "Assets/Hero.png",
         "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "low"},
        {"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "Assets/Hero.png", "Assets/Hero.png", "", "default"},
    };
    const AssetCatalog catalog = buildDefaultAssetCatalog(assets);
    REQUIRE(catalog.assets.size() == 1U);
    CHECK(catalog.assets[0].logicalGuid == "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    REQUIRE(catalog.assets[0].variants.size() == 2U);
    CHECK(catalog.assets[0].variants[0].name == "default");
    CHECK(catalog.assets[0].variants[1].name == "low");
    CHECK(catalog.assets[0].variants[1].guid == "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
    CHECK(catalog.assets[0].variants[1].address == "Assets/Hero.png");
}

TEST_CASE("asset catalog writes atomically and reloads identical bytes") {
    TempDirectory temp;
    const std::filesystem::path path = temp.path() / "cooked" / "asset_catalog.json";
    const std::vector<AssetCatalogSourceAsset> assets{
        {"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", "Assets/B.png", "Assets/B.png"},
        {"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "Assets/A.png", "Assets/A.png"},
    };
    const AssetCatalog catalog = buildDefaultAssetCatalog(assets);
    std::string error;
    REQUIRE_MESSAGE(writeAssetCatalogFile(path.string(), catalog, &error), error);
    const std::string first = ReadText(path);
    CHECK(first == serializeAssetCatalog(catalog));

    REQUIRE_MESSAGE(writeAssetCatalogFile(path.string(), catalog, &error), error);
    CHECK(ReadText(path) == first);

    AssetCatalog empty;
    REQUIRE_MESSAGE(writeAssetCatalogFile(path.string(), empty, &error), error);
    const std::string emptyText = ReadText(path);
    CHECK(emptyText == serializeAssetCatalog(empty));
    CHECK(emptyText.find("\"assets\": {}") != std::string::npos);
    CHECK(emptyText.find("\"groups\": []") != std::string::npos);
    CHECK(emptyText.find("\"meshLods\": {}") != std::string::npos);
}
