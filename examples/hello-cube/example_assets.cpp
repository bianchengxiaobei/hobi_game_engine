#include "example_assets.hpp"

#include <hbn/asset/asset.hpp>
#include <hbn/asset/render_assets.hpp>

#include <chrono>
#include <memory>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace hello_cube {
namespace {

struct LoadedAsset {
    hbn::asset::AssetHandle handle{};
    hbn::asset::AssetKind kind = hbn::asset::AssetKind::Raw;
};

bool fail(std::string& error, std::string message) {
    error = std::move(message);
    return false;
}

} // namespace

bool loadExampleAssets(const std::string& root, const std::string& package, ExampleAssetScene& out,
                       std::string& error) {
    hbn::asset::AssetService service;
    hbn::asset::RenderAssetRegistry registry;

    hbn::asset::AssetConfig config;
    config.root = root;
    config.packageName = package;
    config.workerThreads = 1;
    config.frameBudgetMs = 2.0;
    if (!service.initialize(config, &error)) {
        return false;
    }

    const auto readRaw = [&service](const std::string& address, std::vector<std::byte>& bytes,
                                    std::string& error) {
        std::unique_ptr<hbn::asset::RawAssetReader> reader = service.openRaw(address, &error);
        if (!reader) {
            return false;
        }
        bytes.resize(static_cast<std::size_t>(reader->size()));
        return reader->read(0, std::span<std::byte>(bytes.data(), bytes.size()), &error);
    };

    std::vector<LoadedAsset> loaded;
    for (const hbn::asset::AssetInfo& info : service.assets()) {
        hbn::asset::AssetKind kind = hbn::asset::AssetKind::Raw;
        if (info.type == "RawFileAsset") {
            if (info.address.starts_with("audio/")) {
                if (!readRaw(info.address, out.audioWav, error)) {
                    service.shutdown();
                    return false;
                }
                ++out.mediaAssetCount;
            } else if (info.address.starts_with("ui/")) {
                std::vector<std::byte> bytes;
                if (!readRaw(info.address, bytes, error)) {
                    service.shutdown();
                    return false;
                }
                out.hudRml.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
                ++out.mediaAssetCount;
            }
            continue;
        }
        if (info.type == "MaterialAsset") {
            kind = hbn::asset::AssetKind::Material;
        } else if (info.type == "MeshAsset") {
            kind = hbn::asset::AssetKind::Mesh;
        } else {
            continue;
        }
        const hbn::asset::AssetHandle handle = service.load(info.address, kind);
        if (!handle.valid()) {
            service.shutdown();
            return fail(error, "hello-cube asset is missing from the package: " + info.address);
        }
        loaded.push_back(LoadedAsset{handle, kind});
    }
    if (loaded.empty()) {
        service.shutdown();
        return fail(error, "hello-cube package has no mesh or material assets");
    }

    const auto releaseAll = [&service, &loaded]() {
        for (const LoadedAsset& item : loaded) {
            service.release(item.handle);
        }
    };

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    bool ready = false;
    while (!ready && std::chrono::steady_clock::now() < deadline) {
        service.update(2.0);
        ready = true;
        for (const LoadedAsset& item : loaded) {
            const hbn::asset::AssetState state = service.state(item.handle);
            if (state == hbn::asset::AssetState::Failed ||
                state == hbn::asset::AssetState::Invalid) {
                releaseAll();
                service.shutdown();
                return fail(error, "hello-cube asset failed to load");
            }
            ready = ready && state == hbn::asset::AssetState::Ready;
        }
        if (!ready) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    if (!ready) {
        releaseAll();
        service.shutdown();
        return fail(error, "hello-cube asset load timed out");
    }

    for (const LoadedAsset& item : loaded) {
        if (item.kind == hbn::asset::AssetKind::Material &&
            !registry.addMaterial(service, item.handle, &error)) {
            releaseAll();
            service.shutdown();
            return false;
        }
    }
    for (const LoadedAsset& item : loaded) {
        if (item.kind == hbn::asset::AssetKind::Mesh &&
            !registry.addMesh(service, item.handle, {}, &error)) {
            releaseAll();
            service.shutdown();
            return false;
        }
    }

    const hbg::render::RenderScene* source = registry.scene();
    if (source == nullptr) {
        releaseAll();
        service.shutdown();
        return fail(error, "hello-cube render scene is unavailable");
    }
    std::unordered_map<std::string, std::uint32_t> materialIndices;
    for (std::uint32_t index = 0; index < source->materials.size(); ++index) {
        materialIndices.emplace(source->materials[index].name, index);
    }

    std::uint32_t cubeView = UINT32_MAX;
    std::uint32_t groundView = UINT32_MAX;
    for (const LoadedAsset& item : loaded) {
        if (item.kind != hbn::asset::AssetKind::Mesh) {
            continue;
        }
        const auto meshIndex = registry.meshIndex(item.handle.guid);
        if (!meshIndex.has_value() || *meshIndex >= source->meshes.size()) {
            continue;
        }
        const std::string meshName = source->meshes[*meshIndex].name;
        const auto material = materialIndices.find(meshName);
        if (material == materialIndices.end()) {
            releaseAll();
            service.shutdown();
            return fail(error, "hello-cube mesh has no matching material: " + meshName);
        }
        const std::uint32_t materialIndex = material->second;
        const auto view = registry.resolveMeshView(
            *meshIndex, std::span<const std::uint32_t>(&materialIndex, 1), &error);
        if (!view.has_value()) {
            releaseAll();
            service.shutdown();
            return false;
        }
        if (meshName == "cube") {
            cubeView = *view;
        } else if (meshName == "ground") {
            groundView = *view;
        }
    }
    if (cubeView == UINT32_MAX || groundView == UINT32_MAX) {
        releaseAll();
        service.shutdown();
        return fail(error, "hello-cube package must contain cube and ground meshes");
    }

    out.scene = *registry.scene();
    out.cubeMeshIndex = cubeView;
    out.groundMeshIndex = groundView;
    releaseAll();
    service.shutdown();
    return true;
}

} // namespace hello_cube
