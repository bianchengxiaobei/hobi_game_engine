#pragma once

#include <hbn/asset/asset.hpp>
#include <hbn/editor/editor_console.hpp>

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::editor {

struct EditorAssetView {
    hbn::asset::AssetGuid guid{};
    std::string address;
    std::string path;
    std::string type;
    // Source .spritesheet address for a generated sprite sub-asset. Empty for
    // assets that are not part of a sprite sheet.
    std::string sheet;
    std::size_t variantCount = 0;
};

struct EditorDependencyNode {
    std::string address;
    std::string type;
    std::size_t depth = 0;
};

class EditorAssetBrowser {
  public:
    EditorAssetBrowser(EditorConsole& console, hbn::asset::AssetConfig config);

    bool initialize(std::string* error = nullptr);
    void shutdown();
    void update(double budgetMs = 0.0);

    void setFilter(std::string filter);
    [[nodiscard]] const std::string& filter() const noexcept;
    [[nodiscard]] std::vector<EditorAssetView> items() const;
    [[nodiscard]] std::vector<hbn::asset::AssetDependency>
    dependencies(std::string_view address) const;
    [[nodiscard]] std::vector<EditorDependencyNode> dependencyTree(std::string_view address,
                                                                   std::size_t maxDepth = 3) const;
    using DependencyLookup =
        std::function<std::vector<hbn::asset::AssetDependency>(std::string_view)>;
    static std::vector<EditorDependencyNode> buildDependencyTree(std::string_view address,
                                                                 const DependencyLookup& lookup,
                                                                 std::size_t maxDepth = 3);
    [[nodiscard]] std::size_t totalCount() const noexcept;
    [[nodiscard]] bool initialized() const noexcept;
    [[nodiscard]] const std::string& error() const noexcept;
    [[nodiscard]] hbn::asset::AssetService& assets() noexcept;
    [[nodiscard]] const hbn::asset::AssetService& assets() const noexcept;

    bool select(std::string_view address);
    [[nodiscard]] std::optional<EditorAssetView> selected() const;
    [[nodiscard]] const std::string& selectedAddress() const noexcept;

    static std::vector<EditorAssetView>
    filterItems(const std::vector<hbn::asset::AssetInfo>& assets, std::string_view filter);
    static std::vector<EditorAssetView> scanPrefabAssets(std::string_view root);
    static std::vector<EditorAssetView> scanVfxAssets(std::string_view root);
    static std::vector<EditorAssetView> scanSpriteSheetAssets(std::string_view root);
    static std::vector<EditorAssetView> scanVideoAssets(std::string_view root);
    // Scans source `.timeline.json` documents so the asset manifest exposes them
    // to the Timeline editor even when Parcel has not imported them yet.
    static std::vector<EditorAssetView> scanTimelineAssets(std::string_view root);
    // Packaged `.timeline.json` files are imported as TextAsset; promote those
    // manifest entries so the browser displays and opens them as Timelines.
    static void promoteTimelineAssets(std::vector<hbn::asset::AssetInfo>& assets);
    void addSourceSpriteSheets(std::string_view root);
    void setVariantCounts(std::map<std::string, std::size_t> counts);
    [[nodiscard]] static std::string sheetAddress(std::string_view address);

  private:
    EditorConsole* console_ = nullptr;
    hbn::asset::AssetService service_;
    hbn::asset::AssetConfig config_;
    std::vector<hbn::asset::AssetInfo> assets_;
    std::map<std::string, std::size_t> variantCounts_;
    std::string filter_;
    std::string selectedAddress_;
    std::string error_;
    bool initialized_ = false;
};

} // namespace hbn::editor
