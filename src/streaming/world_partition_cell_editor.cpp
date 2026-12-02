#include <hbn/streaming/world_partition_cell_editor.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include <hbn/core/cell_id.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/streaming/asset_cell_source.hpp>
#include <hbn/world/world.hpp>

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

bool writeBytes(const fs::path& path, std::span<const std::byte> bytes, std::string* error) {
    if (bytes.empty()) {
        return fail(error, "encoded cell scene is empty");
    }
    std::error_code fsError;
    if (!path.parent_path().empty()) {
        fs::create_directories(path.parent_path(), fsError);
        if (fsError) {
            return fail(error, "failed to create cell directory: " + fsError.message());
        }
    }
    const fs::path temporary = path.string() + ".tmp";
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) {
            return fail(error, "could not write cell scene: " + path.string());
        }
        output.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
        if (!output) {
            return fail(error, "failed to write cell scene");
        }
    }
    fs::remove(path, fsError);
    fsError.clear();
    fs::rename(temporary, path, fsError);
    if (fsError) {
        return fail(error, "failed to finalize cell scene: " + fsError.message());
    }
    return true;
}

} // namespace

bool WorldPartitionCellEditor::open(const WorldPartitionPanel& panel, std::uint16_t slot,
                                    std::string_view worldDirectory, std::string* error,
                                    asset::AssetService* assets) {
    if (editing_) {
        return fail(error, "close the current cell before opening another");
    }
    if (!panel.loaded()) {
        return fail(error, "no world manifest is loaded");
    }
    if (slot == 0) {
        return fail(error, "select a cell to edit");
    }

    const auto row = std::find_if(panel.rows().begin(), panel.rows().end(),
                                  [slot](const WorldPartitionPanelRow& candidate) {
                                      return candidate.slot == slot;
                                  });
    if (row == panel.rows().end()) {
        return fail(error, "cell slot is not present in the world manifest");
    }

    fs::path scenePath(row->scene);
    if (scenePath.extension().empty()) {
        scenePath += ".hbns";
    }
    if (!scenePath.is_absolute() && !worldDirectory.empty()) {
        scenePath = fs::path(worldDirectory) / scenePath;
    }
    scenePath = scenePath.lexically_normal();
    scenePath.make_preferred();

    if (scenePath.extension() == ".hbns") {
        std::vector<std::byte> bytes;
        if (!readBytes(scenePath, bytes, error)) {
            return false;
        }
        return openBytes(bytes, slot, scenePath.string(), error);
    }
    if (scenePath.extension() != ".prca") {
        return fail(error, "cell scene must be .hbns or .prca: " + row->scene);
    }

    fs::path sourcePath = scenePath;
    sourcePath.replace_extension(".hbns");
    if (fs::is_regular_file(sourcePath)) {
        std::vector<std::byte> bytes;
        if (!readBytes(sourcePath, bytes, error)) {
            return false;
        }
        return openBytes(bytes, slot, sourcePath.string(), error);
    }
    if (assets == nullptr) {
        return fail(error, "packaged cell has no .hbns source; pass --assets-root to read " +
                               row->scene);
    }

    CellDesc cell;
    cell.slot = slot;
    cell.scene = row->scene;
    for (const WorldCellDesc& candidate : panel.manifest().cells) {
        if (candidate.slot == slot) {
            cell.sceneMetadata = candidate.sceneMetadata;
            break;
        }
    }

    AssetCellSceneSource source(*assets);
    if (!source.request(cell, error)) {
        return false;
    }
    scene::SceneData document;
    bool ready = false;
    for (int attempt = 0; attempt < 5000; ++attempt) {
        const CellSourceState state = source.poll(cell, document, error);
        if (state == CellSourceState::Ready) {
            ready = true;
            break;
        }
        if (state == CellSourceState::Failed) {
            source.release(cell);
            return false;
        }
        assets->update(1.0);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    source.release(cell);
    if (!ready) {
        return fail(error, "timed out loading packaged cell: " + row->scene);
    }
    return openDocument(document, slot, sourcePath.string(), true, error);
}

bool WorldPartitionCellEditor::openBytes(std::span<const std::byte> bytes, std::uint16_t slot,
                                         std::string path, std::string* error) {
    scene::SceneData document;
    if (!scene::SceneLoader::decode(bytes, document, error)) {
        return false;
    }
    return openDocument(document, slot, std::move(path), false, error);
}

bool WorldPartitionCellEditor::openDocument(const scene::SceneData& document, std::uint16_t slot,
                                            std::string path, bool packaged, std::string* error) {
    if (editing_) {
        return fail(error, "close the current cell before opening another");
    }
    if (slot == 0) {
        return fail(error, "cell slot must not be zero");
    }

    auto world = std::make_unique<World>();
    scene::SceneLoader loader;
    scene::SceneLoadOptions options;
    options.cellSlot = slot;
    if (!loader.instantiateDeferred(document, *world, world->commands(), options, error)) {
        return false;
    }
    world->endFrame();

    const PersistentId sceneRoot = document.rootEntity();
    world_ = std::move(world);
    settings_ = document.settings();
    root_ = sceneRoot.valid() ? makeCellEntityId(slot, sceneRoot.value) : PersistentId{};
    path_ = std::move(path);
    slot_ = slot;
    editing_ = true;
    packaged_ = packaged;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool WorldPartitionCellEditor::save(std::string* error) {
    if (!editing_ || world_ == nullptr) {
        return fail(error, "no cell is open");
    }
    if (path_.empty()) {
        return fail(error, "cell scene path is empty");
    }

    scene::SceneData document;
    if (!scene::SceneWriter::writeCell(*world_, slot_, settings_, document, error, nullptr,
                                       true)) {
        return false;
    }
    std::vector<std::byte> bytes;
    if (!scene::SceneWriter::encode(document, bytes, error)) {
        return false;
    }
    if (!writeBytes(path_, bytes, error)) {
        return false;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void WorldPartitionCellEditor::close() noexcept {
    editing_ = false;
    world_.reset();
    settings_ = {};
    root_ = {};
    path_.clear();
    slot_ = 0;
    packaged_ = false;
}

World* WorldPartitionCellEditor::world() noexcept { return editing_ ? world_.get() : nullptr; }

const World* WorldPartitionCellEditor::world() const noexcept {
    return editing_ ? world_.get() : nullptr;
}

} // namespace hbn::streaming
