#include <hbn/water/water_cell_provider.hpp>

#include <filesystem>
#include <unordered_map>
#include <utility>

#include <hbn/water/water_loader.hpp>

namespace hbn::water {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

} // namespace

struct WaterCellContentProvider::Impl {
    struct CellRuntime {
        streaming::CellDesc cell;
        std::vector<WaterCellAsset> assets;
    };

    asset::AssetService* assets = nullptr;
    std::string root;
    bool packaged = false;
    WaterSettings defaults{};
    WaterCellReadyCallback readyCallback;
    WaterCellFailedCallback failedCallback;
    WaterCellDeactivatingCallback deactivatingCallback;
    std::unordered_map<std::uint16_t, CellRuntime> cells;
    WaterCellProviderStats stats{};
    std::string lastError;
};

WaterCellContentProvider::WaterCellContentProvider(asset::AssetService* assets, std::string root,
                                                   const bool packaged, WaterSettings defaults)
    : impl_(std::make_unique<Impl>()) {
    impl_->assets = assets;
    impl_->root = std::move(root);
    impl_->packaged = packaged;
    impl_->defaults = std::move(defaults);
}

WaterCellContentProvider::~WaterCellContentProvider() { shutdown(); }

void WaterCellContentProvider::setReadyCallback(WaterCellReadyCallback callback) {
    impl_->readyCallback = std::move(callback);
}

void WaterCellContentProvider::setFailedCallback(WaterCellFailedCallback callback) {
    impl_->failedCallback = std::move(callback);
}

void WaterCellContentProvider::setDeactivatingCallback(WaterCellDeactivatingCallback callback) {
    impl_->deactivatingCallback = std::move(callback);
}

void WaterCellContentProvider::onCellActivating(World& world, const streaming::CellDesc& cell,
                                                CommandBuffer& commands) {
    (void)commands;
    if (const auto existing = impl_->cells.find(cell.slot); existing != impl_->cells.end()) {
        impl_->stats.assets -= existing->second.assets.size();
        impl_->cells.erase(existing);
    }

    Impl::CellRuntime runtime;
    runtime.cell = cell;
    runtime.assets.reserve(cell.water.size());
    for (std::size_t index = 0; index < cell.water.size(); ++index) {
        const std::string& address = cell.water[index];
        WaterCellAsset entry;
        entry.address = address;
        std::string error;
        bool loaded = false;
        if (impl_->packaged) {
            if (impl_->assets == nullptr) {
                error = "packaged water asset requires an AssetService";
            } else {
                loaded =
                    loadWaterAsset(*impl_->assets, address, entry.asset, impl_->defaults, &error);
            }
        } else {
            const std::filesystem::path path =
                std::filesystem::path(impl_->root) / std::filesystem::path(address);
            loaded = loadWaterAsset(path, entry.asset, impl_->defaults, &error);
        }

        if (!loaded) {
            ++impl_->stats.failedAssets;
            if (error.empty()) {
                error = "failed to load water asset";
            }
            if (impl_->lastError.empty()) {
                impl_->lastError = error;
            }
            if (impl_->failedCallback) {
                impl_->failedCallback(world, runtime.cell, index, error);
            }
            continue;
        }
        runtime.assets.push_back(std::move(entry));
        ++impl_->stats.assets;
        if (impl_->readyCallback) {
            impl_->readyCallback(world, runtime.cell, runtime.assets.size() - 1,
                                 runtime.assets.back().asset);
        }
    }
    impl_->cells.emplace(cell.slot, std::move(runtime));
    impl_->stats.cells = impl_->cells.size();
}

void WaterCellContentProvider::onCellActive(World& world, const streaming::CellDesc& cell) {
    (void)world;
    (void)cell;
}

void WaterCellContentProvider::onCellDeactivating(World& world, const streaming::CellDesc& cell,
                                                  CommandBuffer& commands) {
    const auto found = impl_->cells.find(cell.slot);
    if (found == impl_->cells.end()) {
        return;
    }
    Impl::CellRuntime& runtime = found->second;
    for (std::size_t index = 0; index < runtime.assets.size(); ++index) {
        if (impl_->deactivatingCallback) {
            impl_->deactivatingCallback(world, runtime.cell, commands, index,
                                        runtime.assets[index].asset);
        }
    }
    impl_->stats.assets -= runtime.assets.size();
    impl_->cells.erase(found);
    impl_->stats.cells = impl_->cells.size();
}

bool WaterCellContentProvider::update(World& world, std::string* error) {
    (void)world;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void WaterCellContentProvider::shutdown() noexcept {
    impl_->cells.clear();
    impl_->stats = {};
    impl_->lastError.clear();
}

const WaterCellAsset* WaterCellContentProvider::asset(const std::uint16_t slot,
                                                      const std::size_t index) const noexcept {
    const auto found = impl_->cells.find(slot);
    if (found == impl_->cells.end() || index >= found->second.assets.size()) {
        return nullptr;
    }
    return &found->second.assets[index];
}

std::size_t WaterCellContentProvider::assetCount(const std::uint16_t slot) const noexcept {
    const auto found = impl_->cells.find(slot);
    return found == impl_->cells.end() ? 0 : found->second.assets.size();
}

const WaterCellProviderStats& WaterCellContentProvider::stats() const noexcept {
    return impl_->stats;
}

const std::string& WaterCellContentProvider::lastError() const noexcept { return impl_->lastError; }

} // namespace hbn::water
