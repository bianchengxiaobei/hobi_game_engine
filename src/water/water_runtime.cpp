#include <hbn/water/water_runtime.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <utility>

#include <hbn/asset/render_assets.hpp>
#include <hbn/streaming/streaming_service.hpp>
#include <hbn/water/water_loader.hpp>
#include <hbn/world/world.hpp>

namespace hbn::water {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

int hexValue(const char character) noexcept {
    if (character >= '0' && character <= '9') {
        return character - '0';
    }
    if (character >= 'a' && character <= 'f') {
        return character - 'a' + 10;
    }
    if (character >= 'A' && character <= 'F') {
        return character - 'A' + 10;
    }
    return -1;
}

bool parseGuid(std::string_view text, asset::AssetGuid& out) noexcept {
    std::uint8_t bytes[16]{};
    std::size_t byteIndex = 0;
    int high = -1;
    for (const char character : text) {
        if (character == '-') {
            continue;
        }
        const int value = hexValue(character);
        if (value < 0 || byteIndex >= 16) {
            return false;
        }
        if (high < 0) {
            high = value;
        } else {
            bytes[byteIndex++] = static_cast<std::uint8_t>((high << 4) | value);
            high = -1;
        }
    }
    if (byteIndex != 16 || high >= 0) {
        return false;
    }
    for (std::size_t index = 0; index < out.bytes.size(); ++index) {
        out.bytes[index] = bytes[index];
    }
    return true;
}

} // namespace

struct WaterRuntime::Impl {
    WaterSystem system;
    std::unique_ptr<WaterCellContentProvider> provider;
    streaming::StreamingService* streaming = nullptr;
    WaterHeightSampler sampleHeight;
    std::unordered_map<std::uint16_t, std::vector<std::uint64_t>> handles;
    WaterSettings settings{};
    std::string lastError;
    bool initialized = false;
};

WaterRuntime::WaterRuntime() : impl_(std::make_unique<Impl>()) {}
WaterRuntime::~WaterRuntime() = default;

bool WaterRuntime::initialize(World& world, asset::AssetService* assets,
                              asset::RenderAssetRegistry& renderAssets,
                              streaming::StreamingService& streaming,
                              WaterHeightSampler sampleHeight, WaterRuntimeConfig config,
                              std::string* error) {
    (void)world;
    if (impl_->initialized) {
        return fail(error, "water runtime is already initialized");
    }
    if (config.packaged && assets == nullptr) {
        return fail(error, "packaged water runtime requires an AssetService");
    }
    WaterSettings settings = config.settings;
    if (!config.settingsAddress.empty()) {
        WaterAsset settingsAsset;
        std::string settingsError;
        bool loaded = false;
        if (config.packaged) {
            loaded = loadWaterAsset(*assets, config.settingsAddress, settingsAsset, config.settings,
                                    &settingsError);
        } else {
            const std::filesystem::path path =
                std::filesystem::path(config.root) / std::filesystem::path(config.settingsAddress);
            loaded = loadWaterAsset(path, settingsAsset, config.settings, &settingsError);
        }
        if (!loaded) {
            return fail(error, settingsError.empty()
                                   ? "failed to load world water settings"
                                   : "failed to load world water settings: " + settingsError);
        }
        settings = settingsAsset.settings;
    }
    if (!validateWaterSettings(settings, error)) {
        return false;
    }
    if (!settings.material.empty()) {
        asset::AssetGuid materialGuid;
        if (parseGuid(settings.material, materialGuid)) {
            config.system.material = materialGuid;
        }
    }
    impl_->settings = settings;
    if (!impl_->system.initialize(renderAssets, std::move(config.system), error)) {
        return false;
    }

    impl_->sampleHeight = std::move(sampleHeight);
    impl_->streaming = &streaming;
    impl_->provider = std::make_unique<WaterCellContentProvider>(assets, std::move(config.root),
                                                                 config.packaged, settings);
    impl_->provider->setReadyCallback([this](World& target, const streaming::CellDesc& cell,
                                             const std::size_t index, const WaterAsset& asset) {
        (void)index;
        for (const WaterVolume& source : asset.volumes) {
            WaterVolume volume = source;
            if (!asset.settings.reflections) {
                volume.reflection = false;
            }
            volume.flow.x *= asset.settings.flowScale;
            volume.flow.y *= asset.settings.flowScale;
            volume.foam = std::clamp(volume.foam * asset.settings.foamScale, 0.0f, 1.0f);
            std::uint64_t handle = kInvalidWaterVolume;
            std::string volumeError;
            if (!impl_->system.addVolume(target, volume, impl_->sampleHeight, &handle,
                                         &volumeError)) {
                if (impl_->lastError.empty()) {
                    impl_->lastError = volumeError;
                }
                continue;
            }
            if (handle != kInvalidWaterVolume) {
                impl_->handles[cell.slot].push_back(handle);
                (void)impl_->system.setCell(handle, cell.slot);
            }
        }
    });
    impl_->provider->setFailedCallback([this](World&, const streaming::CellDesc& cell,
                                              const std::size_t index, const std::string& message) {
        (void)index;
        if (impl_->lastError.empty()) {
            impl_->lastError = "water cell " + cell.id + ": " + message;
        }
    });
    impl_->provider->setDeactivatingCallback([this](World& target, const streaming::CellDesc& cell,
                                                    CommandBuffer&, const std::size_t,
                                                    const WaterAsset&) {
        const auto found = impl_->handles.find(cell.slot);
        if (found == impl_->handles.end()) {
            return;
        }
        for (const std::uint64_t handle : found->second) {
            (void)impl_->system.removeVolume(target, handle);
        }
        impl_->handles.erase(found);
    });

    if (!streaming.registerProvider("hbn.water", impl_->provider.get())) {
        impl_->provider.reset();
        impl_->system.shutdown();
        return fail(error, "water content provider is already registered");
    }
    impl_->initialized = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool WaterRuntime::update(World& world, std::string* error) { return update(world, Vec3{}, error); }

bool WaterRuntime::update(World& world, const Vec3 camera, std::string* error) {
    if (!impl_->initialized || impl_->provider == nullptr) {
        return fail(error, "water runtime is not initialized");
    }
    std::string providerError;
    if (!impl_->provider->update(world, &providerError)) {
        return fail(error, providerError);
    }
    if (!impl_->system.update(camera, error)) {
        return false;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void WaterRuntime::shutdown(World& world) {
    if (impl_->streaming != nullptr) {
        (void)impl_->streaming->unregisterProvider("hbn.water");
        impl_->streaming = nullptr;
    }
    impl_->provider.reset();
    impl_->handles.clear();
    impl_->system.clear(world);
    impl_->system.shutdown();
    impl_->sampleHeight = {};
    impl_->settings = {};
    impl_->lastError.clear();
    impl_->initialized = false;
}

bool WaterRuntime::initialized() const noexcept { return impl_->initialized; }

WaterRuntimeStats WaterRuntime::stats() const noexcept {
    WaterRuntimeStats result;
    result.initialized = impl_->initialized;
    if (impl_->provider != nullptr) {
        result.cells = impl_->provider->stats();
    }
    result.rendered = impl_->system.stats();
    return result;
}

const std::string& WaterRuntime::lastError() const noexcept { return impl_->lastError; }

WaterSystem& WaterRuntime::system() noexcept { return impl_->system; }

const WaterSystem& WaterRuntime::system() const noexcept { return impl_->system; }

WaterCellContentProvider& WaterRuntime::provider() noexcept { return *impl_->provider; }

const WaterCellContentProvider& WaterRuntime::provider() const noexcept { return *impl_->provider; }

const WaterSettings& WaterRuntime::worldSettings() const noexcept { return impl_->settings; }

} // namespace hbn::water
