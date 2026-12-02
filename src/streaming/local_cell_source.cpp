#include <hbn/streaming/local_cell_source.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <hbn/scene/scene_loader.hpp>

namespace hbn::streaming {
namespace {

namespace fs = std::filesystem;

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

bool readBytes(const fs::path& path, std::vector<std::byte>& bytes, std::string* error) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        return fail(error, "could not read cell scene: " + path.string());
    }
    std::vector<char> chars;
    chars.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    bytes.resize(chars.size());
    for (std::size_t index = 0; index < chars.size(); ++index) {
        bytes[index] = static_cast<std::byte>(chars[index]);
    }
    return true;
}

fs::path resolvePath(const std::string& root, fs::path path) {
    if (!path.is_absolute() && !root.empty()) {
        path = fs::path(root) / path;
    }
    return path.lexically_normal();
}

} // namespace

LocalCellSceneSource::LocalCellSceneSource(std::string root) : root_(std::move(root)) {}

LocalCellSceneSource::~LocalCellSceneSource() = default;

bool LocalCellSceneSource::request(const CellDesc& cell, std::string* error) {
    if (cell.scene.empty()) {
        return fail(error, "cell has no scene address");
    }
    fs::path relative(cell.scene);
    if (relative.extension().empty()) {
        relative += ".hbns";
    }
    if (relative.extension() != ".hbns") {
        return fail(error, "local cell source supports unpackaged .hbns scenes; packaged cells "
                           "need AssetCellSceneSource");
    }
    const fs::path scenePath = resolvePath(root_, relative);

    Pending pending;
    if (!readBytes(scenePath, pending.sceneBytes, error)) {
        return false;
    }
    if (!cell.sceneMetadata.empty() &&
        !readBytes(resolvePath(root_, fs::path(cell.sceneMetadata)), pending.metadataBytes,
                   error)) {
        return false;
    }
    pending_.insert_or_assign(cell.slot, std::move(pending));
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

CellSourceState LocalCellSceneSource::poll(const CellDesc& cell, scene::SceneData& out,
                                           std::string* error) {
    const auto it = pending_.find(cell.slot);
    if (it == pending_.end()) {
        if (error != nullptr) {
            *error = "cell scene was not requested";
        }
        return CellSourceState::Failed;
    }
    if (!scene::SceneLoader::decode(it->second.sceneBytes, out, error)) {
        return CellSourceState::Failed;
    }
    if (!it->second.metadataBytes.empty() &&
        !scene::SceneLoader::applyMetadata(it->second.metadataBytes, out, error)) {
        return CellSourceState::Failed;
    }
    return CellSourceState::Ready;
}

void LocalCellSceneSource::release(const CellDesc& cell) noexcept {
    pending_.erase(cell.slot);
}

std::size_t LocalCellSceneSource::loadedBytes(const CellDesc& cell) const noexcept {
    const auto it = pending_.find(cell.slot);
    if (it == pending_.end()) {
        return 0;
    }
    return it->second.sceneBytes.size() + it->second.metadataBytes.size();
}

} // namespace hbn::streaming
