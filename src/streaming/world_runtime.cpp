#include <hbn/streaming/world_runtime.hpp>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <span>
#include <utility>
#include <vector>

#include <hbn/scene/scene_loader.hpp>
#include <hbn/streaming/asset_cell_source.hpp>
#include <hbn/streaming/local_cell_source.hpp>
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

bool readPackagedAsset(asset::AssetService& assets, std::string_view address,
                       std::vector<std::byte>& bytes, std::string* error) {
    auto reader = assets.openRaw(address, error);
    if (!reader || !reader->valid()) {
        if (error != nullptr && error->empty()) {
            *error = "could not open packaged asset: " + std::string(address);
        }
        return false;
    }
    bytes.resize(static_cast<std::size_t>(reader->size()));
    if (!bytes.empty() &&
        !reader->read(0, std::span<std::byte>(bytes.data(), bytes.size()), error)) {
        return false;
    }
    return true;
}

} // namespace

WorldRuntime::WorldRuntime() = default;
WorldRuntime::~WorldRuntime() = default;

bool WorldRuntime::initialize(const fs::path& manifestPath, asset::AssetService* assets,
                              std::string* error) {
    if (initialized_) {
        return fail(error, "world runtime is already initialized");
    }

    std::vector<std::byte> bytes;
    if (!readBytes(manifestPath, bytes, error)) {
        return false;
    }
    WorldManifest manifest;
    if (!parseWorldManifestAny(bytes, manifest, error)) {
        return false;
    }

    WorldPartition partition;
    if (!buildWorldPartition(manifest, partition, error)) {
        return false;
    }

    bool packaged = false;
    bool local = false;
    for (const WorldCellDesc& cell : manifest.cells) {
        const fs::path scene(cell.scene);
        if (scene.extension() == ".prca") {
            packaged = true;
        } else {
            local = true;
        }
    }
    if (packaged && local) {
        return fail(error, "world mixes local .hbns and packaged .prca cells");
    }
    if (packaged && assets == nullptr) {
        return fail(error, "packaged world requires an initialized AssetService");
    }

    const std::string root =
        manifestPath.has_parent_path() ? manifestPath.parent_path().string() : ".";
    std::unique_ptr<ICellSceneSource> source;
    if (packaged) {
        source = std::make_unique<AssetCellSceneSource>(*assets);
    } else {
        source = std::make_unique<LocalCellSceneSource>(root);
    }

    std::unordered_map<std::uint16_t, HlodAsset> hlodAssets;
    for (const WorldCellDesc& cell : manifest.cells) {
        if (cell.hlod.empty()) {
            continue;
        }
        std::vector<std::byte> hlodBytes;
        if (packaged) {
            if (!readPackagedAsset(*assets, cell.hlod, hlodBytes, error)) {
                return false;
            }
        } else if (!readBytes(fs::path(root) / fs::path(cell.hlod), hlodBytes, error)) {
            return false;
        }
        HlodAsset hlod;
        std::string hlodError;
        if (!parseHlodAsset(hlodBytes, hlod, &hlodError)) {
            return fail(error, "cell slot " + std::to_string(cell.slot) +
                                   " HLOD parse failed: " + hlodError);
        }
        hlodAssets.emplace(cell.slot, std::move(hlod));
    }

    StreamingServiceConfig config;
    const auto& settings = manifest.streaming;
    const int loadCells = std::max(0, settings.loadRadius);
    const int unloadCells = std::max(loadCells + 1, settings.unloadRadius);
    config.plan.loadRadius = static_cast<float>(loadCells) * manifest.cellSize;
    config.plan.unloadRadius = static_cast<float>(unloadCells) * manifest.cellSize;
    config.maxLoadsPerUpdate = std::max(1U, settings.maxRequestsPerFrame);
    config.maxUnloadsPerUpdate = std::max(1U, settings.maxRequestsPerFrame);
    config.maxPollsPerUpdate = 8;
    config.maxCommitEntitiesPerUpdate = settings.maxInstancesPerFrame;
    config.maxCommitMsPerUpdate = static_cast<double>(settings.budgetMs);
    config.maxUnloadEntitiesPerUpdate = settings.maxUnloadEntitiesPerUpdate;
    config.maxActiveCells = settings.maxActiveCells;

    StreamingService service;
    if (!service.configure(partition, config, error)) {
        return false;
    }

    manifest_ = std::move(manifest);
    service_ = std::move(service);
    source_ = std::move(source);
    loader_ = std::make_unique<scene::SceneLoader>();
    hlodAssets_ = std::move(hlodAssets);
    hlodProxies_.clear();
    manifestPath_ = manifestPath.string();
    root_ = root;
    packaged_ = packaged;
    initialized_ = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool WorldRuntime::update(World& world, Vec3 position, std::string* error) {
    if (!initialized_ || source_ == nullptr || loader_ == nullptr) {
        return fail(error, "world runtime is not initialized");
    }
    if (!service_.updateAsync(world, *loader_, position, *source_, error)) {
        hlodProxies_.clear();
        return false;
    }
    const float hlodRadius =
        static_cast<float>(std::max(0, manifest_.streaming.hlodRadius)) * manifest_.cellSize;
    hlodProxies_ = selectHlodProxies(
        service_.partition(), hlodAssets_, position, hlodRadius,
        [this](const std::uint16_t slot) { return service_.state(slot) == CellState::Active; });
    return true;
}

bool WorldRuntime::shutdown(World& world, std::string* error) {
    if (!initialized_) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    const bool unloaded = service_.unloadAll(world, error);
    source_.reset();
    loader_.reset();
    service_.reset();
    hlodAssets_.clear();
    hlodProxies_.clear();
    initialized_ = false;
    packaged_ = false;
    return unloaded;
}

} // namespace hbn::streaming
