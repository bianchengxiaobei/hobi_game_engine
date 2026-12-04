#include <hbn/editor/editor_water_panel.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <utility>

#include <hbn/water/water_loader.hpp>

namespace hbn::editor {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

} // namespace

EditorWaterPanel::EditorWaterPanel() = default;
EditorWaterPanel::~EditorWaterPanel() = default;

bool EditorWaterPanel::create(std::string name) {
    asset_ = {};
    asset_.name = std::move(name);
    path_.clear();
    selected_ = 0;
    dirty_ = true;
    hbn::water::WaterVolume volume;
    volume.name = "Water";
    volume.center = Vec3{};
    volume.extents = Vec3{10.0f, 0.0f, 10.0f};
    volume.surfaceHeight = 0.0f;
    volume.depth = asset_.settings.defaultDepth;
    volume.shallowColor = asset_.settings.shallowColor;
    volume.deepColor = asset_.settings.deepColor;
    if (hbn::water::validateWaterVolume(volume)) {
        asset_.volumes.push_back(std::move(volume));
    }
    return true;
}

bool EditorWaterPanel::load(const std::string& path, std::string* error) {
    hbn::water::WaterAsset asset;
    if (!hbn::water::loadWaterAsset(std::filesystem::path(path), asset, error)) {
        return false;
    }
    asset_ = std::move(asset);
    path_ = path;
    selected_ = 0;
    dirty_ = false;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorWaterPanel::save(const std::string& path, std::string* error) {
    if (path.empty()) {
        return fail(error, "water save path is empty");
    }
    if (asset_.volumes.empty()) {
        return fail(error, "water asset requires at least one volume");
    }
    for (const hbn::water::WaterVolume& volume : asset_.volumes) {
        if (!hbn::water::validateWaterVolume(volume, error)) {
            return false;
        }
    }
    if (!hbn::water::validateWaterSettings(asset_.settings, error)) {
        return false;
    }
    if (!std::filesystem::path(path).parent_path().empty()) {
        std::error_code fsError;
        std::filesystem::create_directories(std::filesystem::path(path).parent_path(), fsError);
        if (fsError) {
            return fail(error, "failed to create water output directory: " + fsError.message());
        }
    }
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) {
        return fail(error, "failed to open water asset for writing: " + path);
    }
    output << hbn::water::serializeWaterAsset(asset_);
    if (!output) {
        return fail(error, "failed to write water asset: " + path);
    }
    path_ = path;
    dirty_ = false;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorWaterPanel::save(std::string* error) {
    if (path_.empty()) {
        return fail(error, "water asset has no source path");
    }
    return save(path_, error);
}

bool EditorWaterPanel::addVolume(const std::string& name, const Vec3 center, const Vec3 extents,
                                 const float surfaceHeight, std::string* error) {
    if (asset_.volumes.size() >= hbn::water::kWaterMaxVolumes) {
        return fail(error, "water asset has too many volumes");
    }
    hbn::water::WaterVolume volume;
    volume.name = name;
    volume.center = center;
    volume.extents = extents;
    volume.surfaceHeight = surfaceHeight;
    volume.depth = asset_.settings.defaultDepth;
    volume.shallowColor = asset_.settings.shallowColor;
    volume.deepColor = asset_.settings.deepColor;
    if (!hbn::water::validateWaterVolume(volume, error)) {
        return false;
    }
    asset_.volumes.push_back(std::move(volume));
    selected_ = asset_.volumes.size() - 1;
    dirty_ = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorWaterPanel::removeSelected() {
    if (selected_ >= asset_.volumes.size()) {
        return false;
    }
    asset_.volumes.erase(asset_.volumes.begin() + static_cast<std::ptrdiff_t>(selected_));
    if (!asset_.volumes.empty() && selected_ >= asset_.volumes.size()) {
        selected_ = asset_.volumes.size() - 1;
    }
    dirty_ = true;
    return true;
}

bool EditorWaterPanel::select(const std::size_t index) {
    if (index >= asset_.volumes.size()) {
        return false;
    }
    selected_ = index;
    return true;
}

const hbn::water::WaterAsset& EditorWaterPanel::asset() const noexcept { return asset_; }

const hbn::water::WaterVolume* EditorWaterPanel::selectedVolume() const noexcept {
    return selected_ < asset_.volumes.size() ? &asset_.volumes[selected_] : nullptr;
}

bool EditorWaterPanel::replaceSelected(const hbn::water::WaterVolume& volume, std::string* error) {
    if (selected_ >= asset_.volumes.size()) {
        return fail(error, "no water volume is selected");
    }
    if (!hbn::water::validateWaterVolume(volume, error)) {
        return false;
    }
    asset_.volumes[selected_] = volume;
    dirty_ = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

std::size_t EditorWaterPanel::selected() const noexcept { return selected_; }

std::size_t EditorWaterPanel::volumeCount() const noexcept { return asset_.volumes.size(); }

bool EditorWaterPanel::dirty() const noexcept { return dirty_; }

const std::string& EditorWaterPanel::path() const noexcept { return path_; }

} // namespace hbn::editor
