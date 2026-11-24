#include "asset_scene.hpp"

#include <utility>

namespace hbn::game {

using hbn::asset::AssetConfig;
using hbn::asset::AssetInfo;
using hbn::asset::AssetState;

AssetScene::AssetScene() = default;

AssetScene::~AssetScene() { shutdown(); }

bool AssetScene::initialize(const std::string& root, const std::string& package,
                            std::string* error) {
    shutdown();
    const auto failWith = [&](std::string message) {
        if (error != nullptr) {
            *error = message;
        }
        return fail(std::move(message));
    };
    if (root.empty() || package.empty()) {
        return failWith("asset root and package name are required");
    }

    AssetConfig config;
    config.root = root;
    config.packageName = package;
    config.workerThreads = 1;
    config.frameBudgetMs = 2.0;
    std::string localError;
    if (!service_.initialize(config, &localError)) {
        if (error != nullptr) {
            *error = std::move(localError);
        }
        return false;
    }

    for (const AssetInfo& info : service_.assets()) {
        AssetKind kind = AssetKind::Raw;
        if (info.type == "MaterialAsset") {
            kind = AssetKind::Material;
            ++materialAssetCount_;
        } else if (info.type == "MeshAsset") {
            kind = AssetKind::Mesh;
            ++meshAssetCount_;
        } else {
            continue;
        }
        const AssetHandle handle = service_.load(info.address, kind);
        if (!handle.valid()) {
            service_.shutdown();
            return failWith("failed to queue sample asset: " + info.address);
        }
        loaded_.push_back(LoadedAsset{handle, kind, false});
    }

    if (materialAssetCount_ == 0 || meshAssetCount_ == 0) {
        service_.shutdown();
        return failWith("sample package must contain materials and meshes");
    }

    initialized_ = true;
    healthy_ = true;
    ready_ = false;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void AssetScene::update(double budgetMs) {
    if (!initialized_ || !healthy_) {
        return;
    }

    service_.update(budgetMs);
    std::string localError;
    if (!renderAssets_.update(&localError)) {
        (void)fail(std::move(localError));
        return;
    }

    bool materialsComplete = true;
    for (LoadedAsset& asset : loaded_) {
        if (asset.kind != AssetKind::Material) {
            continue;
        }
        if (!asset.submitted) {
            const AssetState state = service_.state(asset.handle);
            if (state == AssetState::Failed || state == AssetState::Invalid) {
                (void)fail("sample material failed to load");
                return;
            }
            if (state == AssetState::Ready) {
                if (!renderAssets_.addMaterialAsync(service_, asset.handle, 0, &localError)) {
                    (void)fail(std::move(localError));
                    return;
                }
                asset.submitted = true;
                materialGuids_.push_back(asset.handle.guid);
            }
        }
        materialsComplete = materialsComplete && asset.submitted;
    }

    if (materialsComplete && renderAssets_.pendingCount() == 0) {
        for (LoadedAsset& asset : loaded_) {
            if (asset.kind != AssetKind::Mesh || asset.submitted) {
                continue;
            }
            const AssetState state = service_.state(asset.handle);
            if (state == AssetState::Failed || state == AssetState::Invalid) {
                (void)fail("sample mesh failed to load");
                return;
            }
            if (state != AssetState::Ready) {
                continue;
            }
            if (!renderAssets_.addMesh(service_, asset.handle, materialGuids_, &localError)) {
                (void)fail(std::move(localError));
                return;
            }
            asset.submitted = true;
        }
    }

    bool meshesComplete = true;
    for (const LoadedAsset& asset : loaded_) {
        if (asset.kind != AssetKind::Mesh) {
            continue;
        }
        meshesComplete = meshesComplete && asset.submitted;
    }
    ready_ = materialsComplete && meshesComplete && renderAssets_.pendingCount() == 0 &&
             renderAssets_.meshCount() > 0 && renderAssets_.materialCount() > 0;
}

void AssetScene::shutdown() {
    if (!initialized_) {
        return;
    }
    releaseAssets();
    renderAssets_.clear();
    service_.shutdown();
    loaded_.clear();
    materialGuids_.clear();
    materialAssetCount_ = 0;
    meshAssetCount_ = 0;
    ready_ = false;
    initialized_ = false;
    healthy_ = true;
    error_.clear();
}

bool AssetScene::initialized() const noexcept { return initialized_; }

bool AssetScene::ready() const noexcept { return ready_ && healthy_; }

bool AssetScene::healthy() const noexcept { return healthy_; }

bool AssetScene::leaks() const { return service_.leaks(); }

const std::string& AssetScene::error() const noexcept { return error_; }

std::size_t AssetScene::meshCount() const noexcept { return renderAssets_.meshCount(); }

std::size_t AssetScene::materialCount() const noexcept { return renderAssets_.materialCount(); }

std::size_t AssetScene::imageCount() const noexcept { return renderAssets_.imageCount(); }

std::size_t AssetScene::pendingCount() const noexcept { return renderAssets_.pendingCount(); }

std::uint64_t AssetScene::revision() const noexcept { return renderAssets_.revision(); }

bool AssetScene::fail(std::string message) {
    healthy_ = false;
    ready_ = false;
    error_ = std::move(message);
    return false;
}

void AssetScene::releaseAssets() noexcept {
    for (const LoadedAsset& asset : loaded_) {
        service_.release(asset.handle);
    }
    loaded_.clear();
}

} // namespace hbn::game
