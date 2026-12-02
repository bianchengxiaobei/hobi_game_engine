#include "asset_scene.hpp"
#include <hbn/core/profile.hpp>
#include <hbn/render/transform.hpp>
#include <hbn/scene/camera_pipeline.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_resolve.hpp>
#include <hbn/scene/vfx_components.hpp>
#include <hbn/vfx/vfx.hpp>
#include <hbn/world/world.hpp>

#include <tracy/Tracy.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <utility>
#include <vector>

namespace hbn::game {

using hbn::asset::AssetConfig;
using hbn::asset::AssetInfo;
using hbn::asset::AssetState;

namespace {

bool isGpuVfxAsset(const std::string& path) {
    return path.size() >= 5 && path.compare(path.size() - 5, 5, ".vfxb") == 0;
}

class UpdateTimer {
  public:
    UpdateTimer(double& lastMs, double& maxMs) : lastMs_(lastMs), maxMs_(maxMs) {}

    ~UpdateTimer() {
        const double elapsedMs =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start_)
                .count();
        lastMs_ = elapsedMs;
        maxMs_ = std::max(maxMs_, elapsedMs);
    }

  private:
    std::chrono::steady_clock::time_point start_ = std::chrono::steady_clock::now();
    double& lastMs_;
    double& maxMs_;
};

} // namespace

struct AssetScene::VfxRuntime {
    hbn::World world;
    hbn::vfx::VfxSystem system;
    hbn::scene::CameraPipeline cameraPipeline;
    hbn::scene::SceneResolveSystem sceneResolve;
    std::size_t spriteBase = 0;
    bool sceneDriven = false;
};

AssetScene::AssetScene() = default;

AssetScene::~AssetScene() { shutdown(); }

bool AssetScene::initialize(const std::string& root, const std::string& package,
                            std::string* error, const bool requireSampleAssets) {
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

    if (requireSampleAssets && (materialAssetCount_ == 0 || meshAssetCount_ == 0)) {
        service_.shutdown();
        return failWith("sample package must contain materials and meshes");
    }

    root_ = root;
    initialized_ = true;
    healthy_ = true;
    ready_ = false;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void AssetScene::update(double budgetMs) {
    ZoneNamedN(hbnAssetSceneZone, "AssetScene::update", hbn::profile::tracyEnabled());
    if (!initialized_ || !healthy_) {
        return;
    }
    UpdateTimer timer(lastUpdateMs_, maxUpdateMs_);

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
            meshGuids_.push_back(asset.handle.guid);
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
    if (ready_ && !meshObjectAdded_ && !meshGuids_.empty()) {
        if (!renderAssets_.addMeshObject(meshGuids_.front(), &localError)) {
            (void)fail(std::move(localError));
            return;
        }
        meshObjectAdded_ = true;
    }
}

bool AssetScene::initializeVfx(const std::string& effectAsset, std::string* error) {
    if (!initialized_ || !ready_) {
        if (error != nullptr) {
            *error = "asset scene must be ready before initializing vfx";
        }
        return false;
    }
    if (effectAsset.empty()) {
        if (error != nullptr) {
            *error = "vfx effect asset path is required";
        }
        return false;
    }

    vfx_ = std::make_unique<VfxRuntime>();
    vfx_->spriteBase = renderAssets_.sceneSpriteCount();
    vfx_->system.setAssetRoot(root_);
    vfx_->sceneDriven = false;
    gpuVfx_ = isGpuVfxAsset(effectAsset);
    hbn::World& vfxWorld = vfx_->world;
    const hbn::PersistentId cameraId =
        vfxWorld.commands().create({}, [&vfxWorld](const entt::entity entity) {
            hbn::Camera camera;
            camera.aspect = 16.0F / 9.0F;
            camera.clearColor = hbn::Vec4{0.02F, 0.02F, 0.08F, 1.0F};
            vfxWorld.registry().emplace<hbn::Camera>(entity, camera);
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{0.0F, 0.0F, 3.0F};
            vfxWorld.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    hbn::vfx::VfxEmitter emitter;
    emitter.effect.name = effectAsset;
    emitter.assetPath = effectAsset;
    emitter.effect.emissionRate = 0.0F;
    emitter.effect.maxParticles = 1;
    const hbn::PersistentId id =
        vfxWorld.commands().create({}, [&emitter, &vfxWorld](const entt::entity entity) {
            hbn::LocalTransform transform;
            vfxWorld.registry().emplace<hbn::LocalTransform>(entity, transform);
            vfxWorld.registry().emplace<hbn::vfx::VfxEmitter>(entity, emitter);
        });
    vfxWorld.endFrame(0.0F);
    if (!id.valid() || !cameraId.valid()) {
        vfx_.reset();
        if (error != nullptr) {
            *error = "failed to create vfx emitter";
        }
        return false;
    }
    if (isGpuVfxAsset(effectAsset) && renderDevice_ == nullptr) {
        return syncVfxScene(0.0F, error);
    }
    return updateVfx(0.0F, error);
}

bool AssetScene::initializeScene(const std::string& scenePath, std::string* error) {
    if (!initialized_ || !ready_) {
        if (error != nullptr) {
            *error = "asset scene must be ready before initializing scene";
        }
        return false;
    }
    if (scenePath.empty()) {
        if (error != nullptr) {
            *error = "scene path is required";
        }
        return false;
    }

    std::filesystem::path path(scenePath);
    if (path.is_relative()) {
        path = std::filesystem::path(root_) / path;
    }
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        if (error != nullptr) {
            *error = "failed to open scene: " + path.string();
        }
        return false;
    }
    const std::streamoff size = file.tellg();
    if (size <= 0) {
        if (error != nullptr) {
            *error = "scene file is empty: " + path.string();
        }
        return false;
    }
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    file.seekg(0, std::ios::beg);
    file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!file) {
        if (error != nullptr) {
            *error = "failed to read scene: " + path.string();
        }
        return false;
    }

    hbn::scene::SceneData sceneData;
    if (!hbn::scene::SceneLoader::decode(bytes, sceneData, error)) {
        return false;
    }

    vfx_ = std::make_unique<VfxRuntime>();
    vfx_->spriteBase = renderAssets_.sceneSpriteCount();
    vfx_->system.setAssetRoot(root_);
    vfx_->sceneDriven = true;
    hbn::scene::SceneLoader loader;
    hbn::scene::SceneLoadStats stats;
    if (!loader.instantiate(sceneData, vfx_->world, error, &stats)) {
        vfx_.reset();
        return false;
    }
    vfx_->world.endFrame(0.0F);
    sceneVfxEmitterCount_ = sceneData.vfxEmitters().size();

    bool sceneGpuVfx = false;
    for (const hbn::scene::SceneVfxEmitterRecord& record : sceneData.vfxEmitters()) {
        sceneGpuVfx = sceneGpuVfx || isGpuVfxAsset(record.emitter.assetPath);
    }
    gpuVfx_ = sceneGpuVfx;

    if (vfx_->world.registry().view<hbn::Camera>().empty()) {
        vfx_->world.commands().create({}, [&vfx = vfx_](const entt::entity entity) {
            hbn::Camera camera;
            camera.aspect = 16.0F / 9.0F;
            camera.clearColor = hbn::Vec4{0.02F, 0.02F, 0.08F, 1.0F};
            vfx->world.registry().emplace<hbn::Camera>(entity, camera);
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{0.0F, 0.0F, 3.0F};
            vfx->world.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
        vfx_->world.endFrame(0.0F);
    }
    if (sceneGpuVfx && renderDevice_ == nullptr) {
        return syncVfxScene(0.0F, error);
    }
    return updateVfx(0.0F, error);
}

bool AssetScene::syncVfxScene(const float deltaSeconds, std::string* error) {
    if (vfx_ == nullptr) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    if (!hbn::render::updateLocalToWorld(vfx_->world.registry(), error)) {
        return false;
    }
    if (vfx_->sceneDriven &&
        !vfx_->sceneResolve.update(vfx_->world, renderAssets_, error)) {
        return false;
    }
    if (auto* scene = renderAssets_.scene()) {
        if (!vfx_->cameraPipeline.update(vfx_->world, *scene, deltaSeconds, error)) {
            return false;
        }
        if (vfx_->cameraPipeline.sync().stats().synced == 0) {
            if (error != nullptr) {
                *error = "camera pipeline produced no synced camera";
            }
            return false;
        }
    }
    renderAssets_.truncateSceneSprites(vfx_->spriteBase);
    return true;
}

bool AssetScene::updateVfx(const float deltaSeconds, std::string* error) {
    if (!syncVfxScene(deltaSeconds, error)) {
        return false;
    }
    if (vfx_ == nullptr) {
        return true;
    }
    if (!vfx_->system.update(vfx_->world, renderAssets_, renderDevice_, deltaSeconds, error)) {
        return false;
    }
    if (vfx_->system.activeGpuInstances() > 0U) {
        gpuVfx_ = true;
    }
    return true;
}

void AssetScene::setRenderDevice(render::RenderDevice* device) noexcept { renderDevice_ = device; }

void AssetScene::shutdownVfx() noexcept {
    if (vfx_ != nullptr) {
        vfx_->system.reset();
        vfx_.reset();
    }
    sceneVfxEmitterCount_ = 0;
    gpuVfx_ = false;
}


std::uint32_t AssetScene::activeVfxParticles() const noexcept {
    return vfx_ != nullptr ? vfx_->system.activeParticles() : 0U;
}

std::uint32_t AssetScene::activeVfxGpuInstances() const noexcept {
    return vfx_ != nullptr ? vfx_->system.activeGpuInstances() : 0U;
}

bool AssetScene::usesGpuVfx() const noexcept { return gpuVfx_; }

hbg::render::RenderScene* AssetScene::renderScene() noexcept { return renderAssets_.scene(); }

const hbg::render::RenderScene* AssetScene::renderScene() const noexcept {
    return renderAssets_.scene();
}

void AssetScene::shutdown() {
    if (!initialized_) {
        return;
    }
    shutdownVfx();
    renderDevice_ = nullptr;
    releaseAssets();
    renderAssets_.clear();
    service_.shutdown();
    loaded_.clear();
    materialGuids_.clear();
    meshGuids_.clear();
    meshObjectAdded_ = false;
    gpuVfx_ = false;
    materialAssetCount_ = 0;
    meshAssetCount_ = 0;
    sceneVfxEmitterCount_ = 0;
    ready_ = false;
    initialized_ = false;
    healthy_ = true;
    lastUpdateMs_ = 0.0;
    maxUpdateMs_ = 0.0;
    error_.clear();
    root_.clear();
}

bool AssetScene::initialized() const noexcept { return initialized_; }

bool AssetScene::ready() const noexcept { return ready_ && healthy_; }

bool AssetScene::healthy() const noexcept { return healthy_; }

bool AssetScene::leaks() const { return service_.leaks(); }

const std::string& AssetScene::error() const noexcept { return error_; }

AssetService& AssetScene::assets() noexcept { return service_; }

const AssetService& AssetScene::assets() const noexcept { return service_; }

std::size_t AssetScene::meshCount() const noexcept { return renderAssets_.meshCount(); }

std::size_t AssetScene::materialCount() const noexcept { return renderAssets_.materialCount(); }

std::size_t AssetScene::imageCount() const noexcept { return renderAssets_.imageCount(); }

std::size_t AssetScene::renderObjectCount() const noexcept {
    return renderAssets_.sceneObjectCount();
}

std::size_t AssetScene::sceneVfxEmitterCount() const noexcept { return sceneVfxEmitterCount_; }

std::size_t AssetScene::pendingCount() const noexcept { return renderAssets_.pendingCount(); }

std::uint64_t AssetScene::revision() const noexcept { return renderAssets_.revision(); }

double AssetScene::lastUpdateMs() const noexcept { return lastUpdateMs_; }

double AssetScene::maxUpdateMs() const noexcept { return maxUpdateMs_; }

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
