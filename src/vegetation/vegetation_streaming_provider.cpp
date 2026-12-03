#include <hbn/vegetation/vegetation_streaming_provider.hpp>

#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace hbn::vegetation {
namespace {

enum class AssetState : std::uint8_t {
    Pending = 0,
    Ready,
    Failed,
};

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

} // namespace

struct VegetationCellContentProvider::Impl {
    struct AssetRuntime {
        VegetationCellAsset asset;
        VegetationRequestId request = 0;
        AssetState state = AssetState::Pending;
        std::string error;
    };

    struct CellRuntime {
        streaming::CellDesc cell;
        std::vector<AssetRuntime> assets;
    };

    VegetationAsyncLoader* loader = nullptr;
    VegetationCellReadyCallback readyCallback;
    VegetationCellFailedCallback failedCallback;
    VegetationCellDeactivatingCallback deactivatingCallback;
    std::unordered_map<std::uint16_t, CellRuntime> cells;
    VegetationCellProviderStats stats{};

    void releasePending(CellRuntime& cell) noexcept {
        for (AssetRuntime& entry : cell.assets) {
            if (entry.request != 0) {
                loader->release(entry.request);
                entry.request = 0;
                if (stats.pendingAssets > 0) {
                    --stats.pendingAssets;
                }
            }
        }
    }

    void dropCell(CellRuntime& cell) noexcept {
        for (AssetRuntime& entry : cell.assets) {
            if (entry.request != 0) {
                loader->release(entry.request);
                entry.request = 0;
                if (stats.pendingAssets > 0) {
                    --stats.pendingAssets;
                }
            }
            if (entry.state == AssetState::Ready && stats.readyAssets > 0) {
                --stats.readyAssets;
            }
            if (entry.state == AssetState::Failed && stats.failedAssets > 0) {
                --stats.failedAssets;
            }
        }
        cell.assets.clear();
    }
};

VegetationCellContentProvider::VegetationCellContentProvider(VegetationAsyncLoader& loader)
    : impl_(std::make_unique<Impl>()) {
    impl_->loader = &loader;
}

VegetationCellContentProvider::~VegetationCellContentProvider() { shutdown(); }

void VegetationCellContentProvider::setReadyCallback(VegetationCellReadyCallback callback) {
    impl_->readyCallback = std::move(callback);
}

void VegetationCellContentProvider::setFailedCallback(VegetationCellFailedCallback callback) {
    impl_->failedCallback = std::move(callback);
}

void VegetationCellContentProvider::setDeactivatingCallback(
    VegetationCellDeactivatingCallback callback) {
    impl_->deactivatingCallback = std::move(callback);
}

void VegetationCellContentProvider::onCellActivating(World& world, const streaming::CellDesc& cell,
                                                     CommandBuffer& commands) {
    (void)commands;
    if (impl_->loader == nullptr) {
        return;
    }
    if (const auto existing = impl_->cells.find(cell.slot); existing != impl_->cells.end()) {
        impl_->dropCell(existing->second);
        impl_->cells.erase(existing);
    }

    Impl::CellRuntime runtime;
    runtime.cell = cell;
    runtime.assets.reserve(cell.vegetation.size());
    for (const std::string& address : cell.vegetation) {
        Impl::AssetRuntime entry;
        entry.asset.address = address;
        std::string error;
        entry.request = impl_->loader->request(address, &error);
        if (entry.request == 0) {
            entry.state = AssetState::Failed;
            entry.error = error.empty() ? "failed to request vegetation asset" : std::move(error);
            ++impl_->stats.failedAssets;
            if (impl_->failedCallback) {
                impl_->failedCallback(world, runtime.cell, runtime.assets.size(), entry.error);
            }
        } else {
            ++impl_->stats.pendingAssets;
        }
        runtime.assets.push_back(std::move(entry));
    }
    impl_->cells.emplace(cell.slot, std::move(runtime));
    impl_->stats.cells = impl_->cells.size();
}

void VegetationCellContentProvider::onCellActive(World& world, const streaming::CellDesc& cell) {
    (void)world;
    (void)cell;
}

void VegetationCellContentProvider::onCellDeactivating(World& world,
                                                       const streaming::CellDesc& cell,
                                                       CommandBuffer& commands) {
    if (impl_->loader == nullptr) {
        return;
    }
    const auto found = impl_->cells.find(cell.slot);
    if (found == impl_->cells.end()) {
        return;
    }
    Impl::CellRuntime& runtime = found->second;
    for (std::size_t index = 0; index < runtime.assets.size(); ++index) {
        Impl::AssetRuntime& entry = runtime.assets[index];
        if (entry.state == AssetState::Ready && impl_->deactivatingCallback) {
            impl_->deactivatingCallback(world, runtime.cell, commands, index, entry.asset.data);
        }
        if (entry.request != 0) {
            impl_->loader->release(entry.request);
            entry.request = 0;
            if (impl_->stats.pendingAssets > 0) {
                --impl_->stats.pendingAssets;
            }
        }
        if (entry.state == AssetState::Ready && impl_->stats.readyAssets > 0) {
            --impl_->stats.readyAssets;
        }
        if (entry.state == AssetState::Failed && impl_->stats.failedAssets > 0) {
            --impl_->stats.failedAssets;
        }
    }
    runtime.assets.clear();
    impl_->cells.erase(found);
    impl_->stats.cells = impl_->cells.size();
}

bool VegetationCellContentProvider::update(World& world, std::string* error) {
    if (impl_->loader == nullptr) {
        return fail(error, "vegetation cell provider has no async loader");
    }

    bool success = true;
    std::string firstError;
    for (auto& [slot, runtime] : impl_->cells) {
        (void)slot;
        for (std::size_t index = 0; index < runtime.assets.size(); ++index) {
            Impl::AssetRuntime& entry = runtime.assets[index];
            if (entry.state != AssetState::Pending || entry.request == 0) {
                continue;
            }
            VegetationData data;
            std::string pollError;
            const VegetationLoadState state = impl_->loader->poll(entry.request, data, &pollError);
            if (state == VegetationLoadState::Pending) {
                continue;
            }

            impl_->loader->release(entry.request);
            entry.request = 0;
            if (impl_->stats.pendingAssets > 0) {
                --impl_->stats.pendingAssets;
            }

            if (state == VegetationLoadState::Ready) {
                entry.asset.data = std::move(data);
                entry.state = AssetState::Ready;
                ++impl_->stats.readyAssets;
                if (impl_->readyCallback) {
                    impl_->readyCallback(world, runtime.cell, index, entry.asset.data);
                }
            } else {
                entry.state = AssetState::Failed;
                entry.error =
                    state == VegetationLoadState::Unknown
                        ? "vegetation asset request was lost"
                        : (pollError.empty() ? "vegetation asset load failed" : pollError);
                ++impl_->stats.failedAssets;
                success = false;
                if (firstError.empty()) {
                    firstError = entry.error;
                }
                if (impl_->failedCallback) {
                    impl_->failedCallback(world, runtime.cell, index, entry.error);
                }
            }
        }
    }

    if (!success) {
        return fail(error, std::move(firstError));
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void VegetationCellContentProvider::shutdown() noexcept {
    if (impl_ == nullptr) {
        return;
    }
    if (impl_->loader != nullptr) {
        for (auto& [slot, runtime] : impl_->cells) {
            (void)slot;
            impl_->releasePending(runtime);
        }
    }
    impl_->cells.clear();
    impl_->stats = {};
}

const VegetationCellAsset*
VegetationCellContentProvider::asset(const std::uint16_t slot,
                                     const std::size_t index) const noexcept {
    if (impl_ == nullptr) {
        return nullptr;
    }
    const auto found = impl_->cells.find(slot);
    if (found == impl_->cells.end() || index >= found->second.assets.size()) {
        return nullptr;
    }
    const Impl::AssetRuntime& entry = found->second.assets[index];
    if (entry.state != AssetState::Ready) {
        return nullptr;
    }
    return &entry.asset;
}

std::size_t VegetationCellContentProvider::assetCount(const std::uint16_t slot) const noexcept {
    if (impl_ == nullptr) {
        return 0;
    }
    const auto found = impl_->cells.find(slot);
    return found == impl_->cells.end() ? 0 : found->second.assets.size();
}

const VegetationCellProviderStats& VegetationCellContentProvider::stats() const noexcept {
    return impl_->stats;
}

} // namespace hbn::vegetation
