#include <hbn/vegetation/vegetation_runtime.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>

#include <hbn/asset/asset.hpp>
#include <hbn/asset/render_assets.hpp>
#include <hbn/streaming/streaming_service.hpp>
#include <hbn/vegetation/vegetation_cell_renderer.hpp>
#include <hbn/vegetation/vegetation_loader.hpp>
#include <hbn/vegetation/vegetation_prototype_loader.hpp>
#include <hbn/vegetation/vegetation_streaming_provider.hpp>
#include <hbn/world/world.hpp>

namespace hbn::vegetation {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

asset::AssetGuid fallbackBaseGuid() noexcept {
    asset::AssetGuid guid{};
    guid.bytes = {0x48, 0x42, 0x4e, 0x56, 0x45, 0x47, 0x42, 0x41,
                  0x53, 0x45, 0x30, 0x30, 0x30, 0x30, 0x30, 0x31};
    return guid;
}

asset::AssetGuid fallbackMaterialGuid() noexcept {
    asset::AssetGuid guid{};
    guid.bytes = {0x48, 0x42, 0x4e, 0x56, 0x45, 0x47, 0x4d, 0x41,
                  0x54, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x32};
    return guid;
}

} // namespace

struct VegetationRuntime::Impl {
    asset::AssetService* assets = nullptr;
    asset::RenderAssetRegistry* renderAssets = nullptr;
    streaming::StreamingService* streaming = nullptr;
    std::unique_ptr<VegetationAsyncLoader> loader;
    std::unique_ptr<VegetationPrototypeLoader> prototypeLoader;
    std::unique_ptr<VegetationCellContentProvider> provider;
    std::unique_ptr<VegetationChunkRenderSystem> renderSystem;
    std::unique_ptr<VegetationCellRenderer> renderer;
    VegetationRuntimeConfig config;
    VegetationRuntimeStats stats{};
    std::string lastError;
    bool initialized = false;
    bool registered = false;
};

VegetationRuntime::VegetationRuntime() : impl_(std::make_unique<Impl>()) {}
VegetationRuntime::~VegetationRuntime() = default;

bool VegetationRuntime::initialize(World& world, asset::AssetService& assets,
                                   asset::RenderAssetRegistry& renderAssets,
                                   streaming::StreamingService& streaming,
                                   VegetationHeightSampler sampleHeight,
                                   VegetationRuntimeConfig config, std::string* error) {
    if (impl_->initialized) {
        return fail(error, "vegetation runtime is already initialized");
    }
    if (!sampleHeight) {
        return fail(error, "vegetation runtime requires a height sampler");
    }
    if (renderAssets.scene() == nullptr) {
        return fail(error, "vegetation runtime requires a render asset scene");
    }

    impl_->assets = &assets;
    impl_->renderAssets = &renderAssets;
    impl_->streaming = &streaming;
    impl_->config = std::move(config);

    asset::AssetGuid baseGuid = impl_->config.baseGuid;
    if (!baseGuid.valid()) {
        baseGuid = fallbackBaseGuid();
    }
    asset::AssetGuid materialGuid = impl_->config.materialGuid;
    if (!materialGuid.valid()) {
        materialGuid = fallbackMaterialGuid();
    }
    if (!renderAssets.materialIndex(materialGuid).has_value()) {
        if (!impl_->config.createFallbackMaterial) {
            return fail(error, "vegetation material is not registered");
        }
        asset::ProceduralMaterialDesc material;
        material.name = "vegetation.fallback";
        material.baseColor = Vec4{0.22f, 0.48f, 0.16f, 1.0f};
        material.roughness = 0.85f;
        material.unlit = false;
        material.doubleSided = true;
        if (!renderAssets.addProceduralMaterial(materialGuid, material, error)) {
            return false;
        }
        impl_->config.materialGuid = materialGuid;
    }

    impl_->loader = std::make_unique<VegetationAsyncLoader>();
    if (!impl_->loader->initialize(assets, impl_->config.densityWidth, impl_->config.densityHeight,
                                   error)) {
        impl_->loader.reset();
        return false;
    }

    impl_->prototypeLoader = std::make_unique<VegetationPrototypeLoader>(assets, renderAssets);
    impl_->provider = std::make_unique<VegetationCellContentProvider>(*impl_->loader);
    impl_->renderSystem = std::make_unique<VegetationChunkRenderSystem>();
    if (!impl_->renderSystem->initialize(renderAssets, baseGuid, materialGuid, impl_->config.render,
                                         error)) {
        impl_->renderSystem.reset();
        impl_->provider.reset();
        impl_->prototypeLoader.reset();
        impl_->loader->shutdown();
        impl_->loader.reset();
        return false;
    }
    impl_->renderer = std::make_unique<VegetationCellRenderer>(
        *impl_->provider, *impl_->renderSystem, renderAssets, streaming.partition(),
        std::move(sampleHeight), impl_->config.cell);
    impl_->renderer->setPrototypeLoader(impl_->prototypeLoader.get());
    if (!impl_->renderer->connect(error)) {
        impl_->renderer.reset();
        impl_->renderSystem->shutdown(world);
        impl_->renderSystem.reset();
        impl_->provider.reset();
        impl_->prototypeLoader.reset();
        impl_->loader->shutdown();
        impl_->loader.reset();
        return false;
    }
    if (!streaming.registerProvider("vegetation", impl_->provider.get())) {
        impl_->renderer->shutdown(world);
        impl_->renderer.reset();
        impl_->renderSystem->shutdown(world);
        impl_->renderSystem.reset();
        impl_->provider.reset();
        impl_->prototypeLoader.reset();
        impl_->loader->shutdown();
        impl_->loader.reset();
        return fail(error, "failed to register vegetation streaming provider");
    }
    impl_->registered = true;
    impl_->initialized = true;
    impl_->stats.initialized = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool VegetationRuntime::update(World& world, const Vec3 camera, std::string* error) {
    return update(world, camera, 0.0f, error);
}

bool VegetationRuntime::update(World& world, const Vec3 camera, const float deltaSeconds,
                               std::string* error) {
    if (!impl_->initialized || impl_->provider == nullptr || impl_->renderer == nullptr ||
        impl_->renderSystem == nullptr) {
        return fail(error, "vegetation runtime is not initialized");
    }

    std::string localError;
    bool success = impl_->provider->update(world, &localError);
    if (!localError.empty()) {
        impl_->lastError = localError;
    }
    localError.clear();
    if (!impl_->renderer->update(world, &localError)) {
        success = false;
        if (!localError.empty()) {
            impl_->lastError = localError;
        }
    }
    localError.clear();
    if (!impl_->renderSystem->update(world, camera, deltaSeconds, &localError)) {
        success = false;
        if (!localError.empty()) {
            impl_->lastError = localError;
        }
    }
    impl_->stats.assets = impl_->loader->stats();
    impl_->stats.cells = impl_->provider->stats();
    impl_->stats.rendered = impl_->renderer->stats();
    impl_->stats.prototypes = impl_->prototypeLoader->stats();
    impl_->stats.chunks = impl_->renderSystem->stats();
    if (!success) {
        if (error != nullptr) {
            *error = impl_->lastError;
        }
        return false;
    }
    if (error != nullptr) {
        *error = impl_->lastError;
    }
    return true;
}

void VegetationRuntime::shutdown(World& world) {
    if (impl_ == nullptr || !impl_->initialized) {
        return;
    }
    if (impl_->renderer != nullptr) {
        impl_->renderer->shutdown(world);
        impl_->renderer.reset();
    }
    if (impl_->provider != nullptr) {
        impl_->provider->shutdown();
    }
    if (impl_->streaming != nullptr && impl_->registered) {
        (void)impl_->streaming->unregisterProvider("vegetation");
    }
    if (impl_->renderSystem != nullptr) {
        impl_->renderSystem->shutdown(world);
        impl_->renderSystem.reset();
    }
    if (impl_->prototypeLoader != nullptr) {
        impl_->prototypeLoader->shutdown();
        impl_->prototypeLoader.reset();
    }
    if (impl_->loader != nullptr) {
        impl_->loader->shutdown();
        impl_->loader.reset();
    }
    impl_->provider.reset();
    impl_->stats = {};
    impl_->initialized = false;
    impl_->registered = false;
    impl_->lastError.clear();
}

bool VegetationRuntime::initialized() const noexcept {
    return impl_ != nullptr && impl_->initialized;
}

VegetationRuntimeStats VegetationRuntime::stats() const noexcept {
    return impl_ != nullptr ? impl_->stats : VegetationRuntimeStats{};
}

VegetationChunkRenderSystem* VegetationRuntime::renderSystem() noexcept {
    return impl_ != nullptr ? impl_->renderSystem.get() : nullptr;
}

const VegetationChunkRenderSystem* VegetationRuntime::renderSystem() const noexcept {
    return impl_ != nullptr ? impl_->renderSystem.get() : nullptr;
}

const std::string& VegetationRuntime::lastError() const noexcept { return impl_->lastError; }

} // namespace hbn::vegetation
