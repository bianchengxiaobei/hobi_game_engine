#include <hbn/streaming/asset_cell_source.hpp>

#include <utility>
#include <vector>

#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_writer.hpp>

namespace hbn::streaming {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

} // namespace

AssetCellSceneSource::AssetCellSceneSource(asset::AssetService& assets) noexcept
    : assets_(assets) {}

AssetCellSceneSource::~AssetCellSceneSource() { releaseAll(); }

bool AssetCellSceneSource::request(const CellDesc& cell, std::string* error) {
    if (cell.scene.empty()) {
        return fail(error, "cell has no scene address");
    }
    release(cell);
    Pending pending;
    pending.scene = assets_.loadAsync(cell.scene, asset::AssetKind::Scene);
    if (!pending.scene.valid()) {
        return fail(error, "failed to request cell scene: " + cell.scene);
    }
    if (!cell.sceneMetadata.empty()) {
        pending.metadata = assets_.loadAsync(cell.sceneMetadata, asset::AssetKind::Raw);
        if (!pending.metadata.valid()) {
            assets_.release(pending.scene);
            return fail(error, "failed to request cell scene metadata: " +
                                   cell.sceneMetadata);
        }
        pending.hasMetadata = true;
    }
    pending_.emplace(cell.slot, pending);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

CellSourceState AssetCellSceneSource::poll(const CellDesc& cell, scene::SceneData& out,
                                           std::string* error) {
    const auto it = pending_.find(cell.slot);
    if (it == pending_.end()) {
        if (error != nullptr) {
            *error = "cell scene was not requested";
        }
        return CellSourceState::Failed;
    }

    Pending& pending = it->second;
    const asset::AssetState sceneState = assets_.state(pending.scene);
    if (sceneState == asset::AssetState::Loading) {
        return CellSourceState::Pending;
    }
    if (sceneState == asset::AssetState::Invalid || sceneState == asset::AssetState::Failed) {
        if (error != nullptr) {
            *error = "cell scene asset failed: " + cell.scene;
        }
        return CellSourceState::Failed;
    }

    if (pending.hasMetadata) {
        const asset::AssetState metadataState = assets_.state(pending.metadata);
        if (metadataState == asset::AssetState::Loading) {
            return CellSourceState::Pending;
        }
        if (metadataState == asset::AssetState::Invalid ||
            metadataState == asset::AssetState::Failed) {
            if (error != nullptr) {
                *error = "cell scene metadata failed: " + cell.sceneMetadata;
            }
            return CellSourceState::Failed;
        }
    }

    if (!scene::SceneLoader::load(assets_, pending.scene, out, error)) {
        return CellSourceState::Failed;
    }
    if (pending.hasMetadata &&
        !scene::SceneLoader::applyMetadata(assets_.bytes(pending.metadata), out, error)) {
        return CellSourceState::Failed;
    }
    if (pending.payloadBytes == 0) {
        std::vector<std::byte> encoded;
        if (scene::SceneWriter::encode(out, encoded, nullptr)) {
            pending.payloadBytes = encoded.size();
        }
    }
    return CellSourceState::Ready;
}

void AssetCellSceneSource::release(const CellDesc& cell) noexcept {
    const auto it = pending_.find(cell.slot);
    if (it == pending_.end()) {
        return;
    }
    assets_.release(it->second.scene);
    if (it->second.hasMetadata) {
        assets_.release(it->second.metadata);
    }
    pending_.erase(it);
}

std::size_t AssetCellSceneSource::loadedBytes(const CellDesc& cell) const noexcept {
    const auto it = pending_.find(cell.slot);
    if (it == pending_.end()) {
        return 0;
    }
    std::size_t bytes = it->second.payloadBytes;
    if (bytes == 0) {
        bytes = assets_.bytes(it->second.scene).size();
    }
    if (it->second.hasMetadata) {
        bytes += assets_.bytes(it->second.metadata).size();
    }
    return bytes;
}

void AssetCellSceneSource::releaseAll() noexcept {
    for (const auto& [slot, pending] : pending_) {
        (void)slot;
        assets_.release(pending.scene);
        if (pending.hasMetadata) {
            assets_.release(pending.metadata);
        }
    }
    pending_.clear();
}

} // namespace hbn::streaming
