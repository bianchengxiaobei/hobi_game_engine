#include <hbn/editor/editor_asset_browser.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <set>
#include <system_error>
#include <utility>

namespace hbn::editor {
namespace {

std::string lowerText(std::string_view text) {
    std::string lowered(text);
    std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](const char value) {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(value)));
    });
    return lowered;
}

bool matches(const hbn::asset::AssetInfo& asset, const std::string& filter) {
    if (filter.empty()) {
        return true;
    }
    return lowerText(asset.address).find(filter) != std::string::npos ||
           lowerText(asset.path).find(filter) != std::string::npos ||
           lowerText(asset.type).find(filter) != std::string::npos;
}

bool isTimelineAddress(const std::string_view address) {
    return lowerText(address).ends_with(".timeline.json");
}

std::string SheetAddress(std::string_view address) {
    if (address.empty()) {
        return {};
    }
    const std::size_t hash = address.find('#');
    if (hash != std::string_view::npos && hash > 0) {
        return std::string(address.substr(0, hash));
    }
    if (address.size() > 12 && address.ends_with(".spritesheet")) {
        return std::string(address);
    }
    return {};
}

EditorAssetView view(const hbn::asset::AssetInfo& asset) {
    std::string sheet;
    if (asset.type == "SpriteAsset" || asset.type == "SpriteSheetAsset") {
        sheet = EditorAssetBrowser::sheetAddress(asset.address);
    }
    return EditorAssetView{asset.guid, asset.address, asset.path, asset.type, std::move(sheet)};
}

} // namespace

EditorAssetBrowser::EditorAssetBrowser(EditorConsole& console, hbn::asset::AssetConfig config)
    : console_(&console), config_(std::move(config)) {}

bool EditorAssetBrowser::initialize(std::string* error) {
    shutdown();
    std::string localError;
    if (!service_.initialize(config_, &localError)) {
        error_ = std::move(localError);
        console_->append(EditorLogSeverity::Error,
                         "asset browser initialization failed: " + error_);
        if (error != nullptr) {
            *error = error_;
        }
        return false;
    }
    assets_ = service_.assets();
    promoteTimelineAssets(assets_);
    const auto appendSourceAssets = [this](const std::vector<EditorAssetView>& scanned) {
        for (const EditorAssetView& source : scanned) {
            const bool exists = std::any_of(assets_.begin(), assets_.end(),
                                            [&source](const hbn::asset::AssetInfo& asset) {
                                                return asset.address == source.address;
                                            });
            if (!exists) {
                assets_.push_back(hbn::asset::AssetInfo{
                    source.guid, source.address, source.path, source.type, {}});
            }
        }
    };
    appendSourceAssets(scanPrefabAssets(config_.root));
    appendSourceAssets(scanVfxAssets(config_.root));
    appendSourceAssets(scanVideoAssets(config_.root));
    appendSourceAssets(scanTimelineAssets(config_.root));
    initialized_ = true;
    error_.clear();
    console_->append(EditorLogSeverity::Info,
                     "asset browser loaded " + std::to_string(assets_.size()) + " assets");
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void EditorAssetBrowser::shutdown() {
    service_.shutdown();
    assets_.clear();
    variantCounts_.clear();
    selectedAddress_.clear();
    filter_.clear();
    error_.clear();
    initialized_ = false;
}

void EditorAssetBrowser::update(double budgetMs) {
    if (initialized_) {
        service_.update(budgetMs);
    }
}

void EditorAssetBrowser::setFilter(std::string filter) { filter_ = std::move(filter); }

const std::string& EditorAssetBrowser::filter() const noexcept { return filter_; }

std::vector<EditorAssetView> EditorAssetBrowser::items() const {
    std::vector<EditorAssetView> result = filterItems(assets_, filter_);
    for (EditorAssetView& item : result) {
        const auto found = variantCounts_.find(item.guid.toHex());
        if (found != variantCounts_.end()) {
            item.variantCount = found->second;
        }
    }
    return result;
}

std::vector<hbn::asset::AssetDependency>
EditorAssetBrowser::dependencies(std::string_view address) const {
    if (!initialized_ || address.empty()) {
        return {};
    }
    return service_.dependencies(address);
}

std::vector<EditorDependencyNode> EditorAssetBrowser::dependencyTree(std::string_view address,
                                                                     std::size_t maxDepth) const {
    if (!initialized_ || address.empty()) {
        return {};
    }
    return buildDependencyTree(
        address, [this](std::string_view value) { return service_.dependencies(value); }, maxDepth);
}

std::vector<EditorDependencyNode>
EditorAssetBrowser::buildDependencyTree(std::string_view address, const DependencyLookup& lookup,
                                        std::size_t maxDepth) {
    std::vector<EditorDependencyNode> result;
    if (address.empty() || maxDepth == 0 || !lookup) {
        return result;
    }
    std::set<std::string, std::less<>> visiting;
    visiting.emplace(address);
    std::function<void(std::string_view, std::size_t)> visit = [&](std::string_view current,
                                                                   std::size_t depth) {
        if (depth >= maxDepth) {
            return;
        }
        for (const hbn::asset::AssetDependency& dependency : lookup(current)) {
            if (dependency.address.empty()) {
                continue;
            }
            result.push_back(EditorDependencyNode{dependency.address, dependency.type, depth});
            if (visiting.contains(dependency.address)) {
                continue;
            }
            visiting.emplace(dependency.address);
            visit(dependency.address, depth + 1);
            visiting.erase(dependency.address);
        }
    };
    visit(address, 0);
    return result;
}

std::size_t EditorAssetBrowser::totalCount() const noexcept { return assets_.size(); }

bool EditorAssetBrowser::initialized() const noexcept { return initialized_; }

const std::string& EditorAssetBrowser::error() const noexcept { return error_; }

hbn::asset::AssetService& EditorAssetBrowser::assets() noexcept { return service_; }

const hbn::asset::AssetService& EditorAssetBrowser::assets() const noexcept { return service_; }

bool EditorAssetBrowser::select(std::string_view address) {
    const auto found =
        std::find_if(assets_.begin(), assets_.end(), [address](const hbn::asset::AssetInfo& asset) {
            return asset.address == address;
        });
    if (found == assets_.end()) {
        return false;
    }
    selectedAddress_ = found->address;
    return true;
}

std::optional<EditorAssetView> EditorAssetBrowser::selected() const {
    if (selectedAddress_.empty()) {
        return std::nullopt;
    }
    const auto found =
        std::find_if(assets_.begin(), assets_.end(), [this](const hbn::asset::AssetInfo& asset) {
            return asset.address == selectedAddress_;
        });
    if (found == assets_.end()) {
        return std::nullopt;
    }
    return view(*found);
}

const std::string& EditorAssetBrowser::selectedAddress() const noexcept { return selectedAddress_; }

std::vector<EditorAssetView> EditorAssetBrowser::scanPrefabAssets(std::string_view root) {
    std::vector<EditorAssetView> result;
    if (root.empty()) {
        return result;
    }
    const std::filesystem::path rootPath(root);
    std::error_code fsError;
    if (!std::filesystem::is_directory(rootPath, fsError)) {
        return result;
    }
    std::filesystem::recursive_directory_iterator iterator(
        rootPath, std::filesystem::directory_options::skip_permission_denied, fsError);
    const std::filesystem::recursive_directory_iterator end;
    while (iterator != end && !fsError) {
        const std::filesystem::directory_entry& entry = *iterator;
        if (entry.is_regular_file(fsError) && entry.path().extension() == ".hbnprefab") {
            std::filesystem::path relative =
                std::filesystem::relative(entry.path(), rootPath, fsError);
            if (fsError) {
                fsError.clear();
                relative = entry.path().filename();
            }
            EditorAssetView view;
            view.address = relative.generic_string();
            view.path = entry.path().string();
            view.type = "PrefabAsset";
            result.push_back(std::move(view));
        }
        iterator.increment(fsError);
    }
    std::sort(result.begin(), result.end(),
              [](const EditorAssetView& left, const EditorAssetView& right) {
                  return left.address < right.address;
              });
    return result;
}

std::vector<EditorAssetView> EditorAssetBrowser::scanVfxAssets(std::string_view root) {
    std::vector<EditorAssetView> result;
    if (root.empty()) {
        return result;
    }
    const std::filesystem::path rootPath(root);
    std::error_code fsError;
    if (!std::filesystem::is_directory(rootPath, fsError)) {
        return result;
    }
    std::filesystem::recursive_directory_iterator iterator(
        rootPath, std::filesystem::directory_options::skip_permission_denied, fsError);
    const std::filesystem::recursive_directory_iterator end;
    while (iterator != end && !fsError) {
        const std::filesystem::directory_entry& entry = *iterator;
        const std::string filename = lowerText(entry.path().filename().string());
        if (entry.is_regular_file(fsError) && filename.ends_with(".vfx.json")) {
            std::filesystem::path relative =
                std::filesystem::relative(entry.path(), rootPath, fsError);
            if (fsError) {
                fsError.clear();
                relative = entry.path().filename();
            }
            EditorAssetView view;
            view.address = relative.generic_string();
            view.path = entry.path().string();
            view.type = "VfxEffectAsset";
            result.push_back(std::move(view));
        }
        iterator.increment(fsError);
    }
    std::sort(result.begin(), result.end(),
              [](const EditorAssetView& left, const EditorAssetView& right) {
                  return left.address < right.address;
              });
    return result;
}

std::vector<EditorAssetView> EditorAssetBrowser::scanSpriteSheetAssets(std::string_view root) {
    std::vector<EditorAssetView> result;
    if (root.empty()) {
        return result;
    }
    const std::filesystem::path rootPath(root);
    std::error_code fsError;
    if (!std::filesystem::is_directory(rootPath, fsError)) {
        return result;
    }
    std::filesystem::recursive_directory_iterator iterator(
        rootPath, std::filesystem::directory_options::skip_permission_denied, fsError);
    const std::filesystem::recursive_directory_iterator end;
    while (iterator != end && !fsError) {
        const std::filesystem::directory_entry& entry = *iterator;
        if (entry.is_regular_file(fsError) && entry.path().extension() == ".spritesheet") {
            std::filesystem::path relative =
                std::filesystem::relative(entry.path(), rootPath, fsError);
            if (fsError) {
                fsError.clear();
                relative = entry.path().filename();
            }
            EditorAssetView view;
            view.address = relative.generic_string();
            view.path = entry.path().string();
            view.type = "SpriteSheetAsset";
            view.sheet = view.address;
            result.push_back(std::move(view));
        }
        iterator.increment(fsError);
    }
    std::sort(result.begin(), result.end(),
              [](const EditorAssetView& left, const EditorAssetView& right) {
                  return left.address < right.address;
              });
    return result;
}

std::vector<EditorAssetView> EditorAssetBrowser::scanVideoAssets(std::string_view root) {
    std::vector<EditorAssetView> result;
    if (root.empty()) {
        return result;
    }
    const std::filesystem::path rootPath(root);
    std::error_code fsError;
    if (!std::filesystem::is_directory(rootPath, fsError)) {
        return result;
    }
    std::filesystem::recursive_directory_iterator iterator(
        rootPath, std::filesystem::directory_options::skip_permission_denied, fsError);
    const std::filesystem::recursive_directory_iterator end;
    while (iterator != end && !fsError) {
        const std::filesystem::directory_entry& entry = *iterator;
        const std::string extension = lowerText(entry.path().extension().string());
        if (entry.is_regular_file(fsError) && (extension == ".webm" || extension == ".vtt")) {
            std::filesystem::path relative =
                std::filesystem::relative(entry.path(), rootPath, fsError);
            if (fsError) {
                fsError.clear();
                relative = entry.path().filename();
            }
            EditorAssetView view;
            view.address = relative.generic_string();
            view.path = entry.path().string();
            view.type = extension == ".webm" ? "VideoAsset" : "SubtitleAsset";
            result.push_back(std::move(view));
        }
        iterator.increment(fsError);
    }
    std::sort(result.begin(), result.end(),
              [](const EditorAssetView& left, const EditorAssetView& right) {
                  return left.address < right.address;
              });
    return result;
}

std::vector<EditorAssetView> EditorAssetBrowser::scanTimelineAssets(std::string_view root) {
    std::vector<EditorAssetView> result;
    if (root.empty()) {
        return result;
    }
    const std::filesystem::path rootPath(root);
    std::error_code fsError;
    if (!std::filesystem::is_directory(rootPath, fsError)) {
        return result;
    }
    std::filesystem::recursive_directory_iterator iterator(
        rootPath, std::filesystem::directory_options::skip_permission_denied, fsError);
    const std::filesystem::recursive_directory_iterator end;
    while (iterator != end && !fsError) {
        const std::filesystem::directory_entry& entry = *iterator;
        const std::string filename = lowerText(entry.path().filename().string());
        if (entry.is_regular_file(fsError) && filename.ends_with(".timeline.json")) {
            std::filesystem::path relative =
                std::filesystem::relative(entry.path(), rootPath, fsError);
            if (fsError) {
                fsError.clear();
                relative = entry.path().filename();
            }
            EditorAssetView view;
            view.address = relative.generic_string();
            view.path = entry.path().string();
            view.type = "TimelineAsset";
            result.push_back(std::move(view));
        }
        iterator.increment(fsError);
    }
    std::sort(result.begin(), result.end(),
              [](const EditorAssetView& left, const EditorAssetView& right) {
                  return left.address < right.address;
              });
    return result;
}

void EditorAssetBrowser::promoteTimelineAssets(std::vector<hbn::asset::AssetInfo>& assets) {
    for (hbn::asset::AssetInfo& asset : assets) {
        if (isTimelineAddress(asset.address)) {
            asset.type = "TimelineAsset";
        }
    }
}

void EditorAssetBrowser::addSourceSpriteSheets(std::string_view root) {
    for (EditorAssetView& sheet : scanSpriteSheetAssets(root)) {
        const bool exists = std::any_of(assets_.begin(), assets_.end(),
                                        [&sheet](const hbn::asset::AssetInfo& asset) {
                                            return asset.address == sheet.address;
                                        });
        if (!exists) {
            assets_.push_back(
                hbn::asset::AssetInfo{sheet.guid, sheet.address, sheet.path, sheet.type, {}});
        }
    }
}

void EditorAssetBrowser::setVariantCounts(std::map<std::string, std::size_t> counts) {
    variantCounts_ = std::move(counts);
}

std::vector<EditorAssetView>
EditorAssetBrowser::filterItems(const std::vector<hbn::asset::AssetInfo>& assets,
                                std::string_view filter) {
    const std::string lowered = lowerText(filter);
    std::vector<EditorAssetView> result;
    result.reserve(assets.size());
    for (const hbn::asset::AssetInfo& asset : assets) {
        if (matches(asset, lowered)) {
            result.push_back(view(asset));
        }
    }
    std::sort(result.begin(), result.end(),
              [](const EditorAssetView& left, const EditorAssetView& right) {
                  if (left.sheet != right.sheet) {
                      return left.sheet < right.sheet;
                  }
                  return left.address < right.address;
              });
    return result;
}

std::string EditorAssetBrowser::sheetAddress(std::string_view address) {
    return SheetAddress(address);
}

} // namespace hbn::editor
