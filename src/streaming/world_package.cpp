#include <hbn/streaming/world_package.hpp>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string_view>
#include <utility>
#include <vector>

#include <hbn/scene/scene_loader.hpp>
#include <hbn/streaming/world_manifest.hpp>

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
        return fail(error, "could not read world file: " + path.string());
    }
    std::vector<char> chars;
    chars.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    bytes.resize(chars.size());
    for (std::size_t index = 0; index < chars.size(); ++index) {
        bytes[index] = static_cast<std::byte>(chars[index]);
    }
    return true;
}

fs::path resolveManifest(const fs::path& path, std::string* error) {
    std::error_code fsError;
    if (fs::is_regular_file(path, fsError)) {
        return path;
    }
    if (!fs::is_directory(path, fsError)) {
        fail(error, "world path does not exist: " + path.string());
        return {};
    }

    fs::path binary;
    for (fs::directory_iterator iterator(path, fsError), end; iterator != end;
         iterator.increment(fsError)) {
        if (fsError) {
            fail(error, "failed to read world directory: " + fsError.message());
            return {};
        }
        if (!iterator->is_regular_file()) {
            continue;
        }
        if (iterator->path().extension() == ".hbnworld") {
            return iterator->path();
        }
        if (binary.empty() && iterator->path().extension() == ".hbnworldc") {
            binary = iterator->path();
        }
    }
    if (!binary.empty()) {
        return binary;
    }
    fail(error, "world directory contains no .hbnworld or .hbnworldc: " + path.string());
    return {};
}

bool referenceExists(const fs::path& root, std::string_view reference) {
    if (reference.empty()) {
        return true;
    }
    const fs::path relative(reference);
    std::error_code fsError;
    if (fs::is_regular_file(root / relative, fsError)) {
        return true;
    }
    fsError.clear();
    return fs::is_regular_file(root / "cooked" / relative, fsError);
}

bool localSceneExists(const fs::path& root, std::string_view reference, fs::path& scenePath) {
    fs::path relative(reference);
    if (relative.extension().empty()) {
        relative += ".hbns";
    }
    scenePath = root / relative;
    std::error_code fsError;
    return fs::is_regular_file(scenePath, fsError);
}

} // namespace

bool validateWorldPackage(const fs::path& path, WorldPackageInfo* info, std::string* error) {
    const fs::path manifestPath = resolveManifest(path, error);
    if (manifestPath.empty()) {
        return false;
    }

    std::vector<std::byte> manifestBytes;
    if (!readBytes(manifestPath, manifestBytes, error)) {
        return false;
    }

    WorldManifest manifest;
    if (!parseWorldManifestAny(manifestBytes, manifest, error)) {
        return false;
    }

    WorldPartition partition;
    if (!buildWorldPartition(manifest, partition, error)) {
        return false;
    }

    const fs::path root = manifestPath.parent_path();
    for (const WorldCellDesc& cell : manifest.cells) {
        if (cell.scene.empty()) {
            return fail(error, "cell slot " + std::to_string(cell.slot) + " has no scene");
        }

        const fs::path scenePath(cell.scene);
        if (scenePath.extension() == ".hbns" || scenePath.extension().empty()) {
            fs::path localScene;
            if (!localSceneExists(root, cell.scene, localScene)) {
                return fail(error, "cell slot " + std::to_string(cell.slot) +
                                       " scene is missing: " + localScene.string());
            }
            std::vector<std::byte> sceneBytes;
            if (!readBytes(localScene, sceneBytes, error)) {
                return false;
            }
            scene::SceneData document;
            if (!scene::SceneLoader::decode(sceneBytes, document, error)) {
                return false;
            }
        } else if (!referenceExists(root, cell.scene)) {
            return fail(error, "cell slot " + std::to_string(cell.slot) +
                                   " scene is missing: " + cell.scene);
        }

        if (!cell.sceneMetadata.empty() && !referenceExists(root, cell.sceneMetadata)) {
            return fail(error, "cell slot " + std::to_string(cell.slot) +
                                   " metadata is missing: " + cell.sceneMetadata);
        }
        if (!cell.terrain.empty() && !referenceExists(root, cell.terrain)) {
            return fail(error, "cell slot " + std::to_string(cell.slot) +
                                   " terrain is missing: " + cell.terrain);
        }
        for (const std::string& vegetation : cell.vegetation) {
            if (!referenceExists(root, vegetation)) {
                return fail(error, "cell slot " + std::to_string(cell.slot) +
                                       " vegetation is missing: " + vegetation);
            }
        }
        for (const std::string& water : cell.water) {
            if (!referenceExists(root, water)) {
                return fail(error, "cell slot " + std::to_string(cell.slot) +
                                       " water is missing: " + water);
            }
        }
        if (!cell.hlod.empty() && !referenceExists(root, cell.hlod)) {
            return fail(error, "cell slot " + std::to_string(cell.slot) +
                                   " hlod is missing: " + cell.hlod);
        }
    }

    if (info != nullptr) {
        info->manifest = manifestPath;
        info->root = root;
        info->cells = manifest.cells.size();
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace hbn::streaming
