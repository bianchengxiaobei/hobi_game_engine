#include <hbn/vegetation/vegetation_prototype_loader.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <hbn/asset/asset.hpp>
#include <hbn/asset/render_assets.hpp>

namespace hbn::vegetation {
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
    asset::AssetGuid result;
    for (std::size_t index = 0; index < 16; ++index) {
        result.bytes[index] = bytes[index];
    }
    if (!result.valid()) {
        return false;
    }
    out = result;
    return true;
}

} // namespace

struct VegetationPrototypeLoader::Impl {
    struct SpeciesEntry {
        asset::AssetGuid mesh{};
        asset::AssetGuid material{};
        asset::AssetHandle meshHandle{};
        asset::AssetHandle materialHandle{};
        bool meshReady = false;
        bool materialReady = false;
        bool materialSubmitted = false;
        int priority = 0;
        bool failed = false;
        std::string error;
    };

    struct Entry {
        VegetationAsset asset;
        std::vector<std::vector<SpeciesEntry>> species;
        VegetationPrototypeTable prototypes;
        VegetationPrototypeLoadState state = VegetationPrototypeLoadState::Pending;
        int priority = 0;
    };

    asset::AssetService* assets = nullptr;
    asset::RenderAssetRegistry* renderAssets = nullptr;
    std::unordered_map<std::string, Entry> entries;
    VegetationPrototypeLoadStats stats{};

    void releaseHandle(asset::AssetHandle& handle) noexcept {
        if (assets != nullptr && handle.valid()) {
            assets->release(handle);
        }
        handle = {};
    }

    void releaseEntry(Entry& entry) noexcept {
        for (std::vector<SpeciesEntry>& layer : entry.species) {
            for (SpeciesEntry& species : layer) {
                releaseHandle(species.meshHandle);
                releaseHandle(species.materialHandle);
            }
        }
        entry.species.clear();
        entry.prototypes.clear();
    }

    bool request(const std::string& key, const VegetationAsset& asset, const int priority,
                 std::string* error) {
        if (entries.contains(key)) {
            return true;
        }
        Entry entry;
        entry.asset = asset;
        entry.priority = priority;
        const auto reject = [&](std::string message) {
            releaseEntry(entry);
            return fail(error, std::move(message));
        };
        entry.species.resize(asset.layers.size());
        for (std::size_t layerIndex = 0; layerIndex < asset.layers.size(); ++layerIndex) {
            const VegetationLayer& layer = asset.layers[layerIndex];
            entry.species[layerIndex].resize(layer.species.size());
            for (std::size_t speciesIndex = 0; speciesIndex < layer.species.size();
                 ++speciesIndex) {
                SpeciesEntry& target = entry.species[layerIndex][speciesIndex];
                target.priority = priority;
                const VegetationSpecies& source = layer.species[speciesIndex];
                const std::string path = "layers[" + std::to_string(layerIndex) + "].species[" +
                                         std::to_string(speciesIndex) + "]";
                if (!parseGuid(source.mesh, target.mesh)) {
                    return reject("vegetation species mesh must be a valid GUID at " + path);
                }
                if (!source.material.empty() && !parseGuid(source.material, target.material)) {
                    return reject("vegetation species material must be a valid GUID at " + path);
                }

                if (renderAssets->meshIndex(target.mesh).has_value()) {
                    target.meshReady = true;
                } else {
                    const std::optional<asset::AssetInfo> info = assets->findByGuid(target.mesh);
                    if (!info) {
                        return reject("vegetation species mesh is not in the manifest at " + path);
                    }
                    target.meshHandle =
                        assets->loadAsync(info->address, asset::AssetKind::Mesh, priority);
                    if (!target.meshHandle.valid()) {
                        return reject("failed to request vegetation species mesh at " + path);
                    }
                    ++stats.loadRequests;
                }

                if (!target.material.valid() ||
                    renderAssets->materialIndex(target.material).has_value()) {
                    target.materialReady = true;
                } else {
                    const std::optional<asset::AssetInfo> info =
                        assets->findByGuid(target.material);
                    if (!info) {
                        return reject("vegetation species material is not in the manifest at " +
                                      path);
                    }
                    target.materialHandle =
                        assets->loadAsync(info->address, asset::AssetKind::Material, priority);
                    if (!target.materialHandle.valid()) {
                        return reject("failed to request vegetation species material at " + path);
                    }
                    ++stats.loadRequests;
                }
            }
        }
        entries.emplace(key, std::move(entry));
        return true;
    }

    bool pollSpecies(SpeciesEntry& species, std::string* error) {
        if (species.failed) {
            return fail(error, species.error);
        }
        if (!species.meshReady) {
            const asset::AssetState state = assets->state(species.meshHandle);
            if (state == asset::AssetState::Failed || state == asset::AssetState::Invalid) {
                species.failed = true;
                species.error = "vegetation species mesh failed to load";
                releaseHandle(species.meshHandle);
                return fail(error, species.error);
            }
            if (state != asset::AssetState::Ready) {
                return true;
            }
            if (!renderAssets->addMesh(*assets, species.meshHandle, {}, &species.error)) {
                species.failed = true;
                releaseHandle(species.meshHandle);
                return fail(error, species.error);
            }
            releaseHandle(species.meshHandle);
            species.meshReady = true;
        }

        if (!species.materialReady) {
            if (renderAssets->materialIndex(species.material).has_value()) {
                species.materialReady = true;
                releaseHandle(species.materialHandle);
            } else if (!species.materialSubmitted) {
                const asset::AssetState state = assets->state(species.materialHandle);
                if (state == asset::AssetState::Failed || state == asset::AssetState::Invalid) {
                    species.failed = true;
                    species.error = "vegetation species material failed to load";
                    releaseHandle(species.materialHandle);
                    return fail(error, species.error);
                }
                if (state == asset::AssetState::Ready) {
                    if (!renderAssets->addMaterialAsync(*assets, species.materialHandle,
                                                        species.priority, &species.error)) {
                        species.failed = true;
                        releaseHandle(species.materialHandle);
                        return fail(error, species.error);
                    }
                    species.materialSubmitted = true;
                }
            }
        }
        return true;
    }

    VegetationPrototypeTable buildPrototypes(const Entry& entry) const {
        VegetationPrototypeTable result;
        result.resize(entry.asset.layers.size());
        for (std::size_t layer = 0; layer < entry.asset.layers.size(); ++layer) {
            result[layer].resize(entry.asset.layers[layer].species.size());
            for (std::size_t index = 0; index < entry.asset.layers[layer].species.size(); ++index) {
                const SpeciesEntry& species = entry.species[layer][index];
                VegetationPrototype prototype;
                (void)renderAssets->copyMesh(species.mesh, prototype.vertices, prototype.indices,
                                             nullptr);
                prototype.material = species.material;
                prototype.lodDistances = entry.asset.layers[layer].species[index].lodDistances;
                prototype.windStrengthScale =
                    entry.asset.layers[layer].species[index].wind.strength;
                prototype.windSpeedScale = entry.asset.layers[layer].species[index].wind.speed;
                result[layer][index] = std::move(prototype);
            }
        }
        return result;
    }
};

VegetationPrototypeLoader::VegetationPrototypeLoader(asset::AssetService& assets,
                                                     asset::RenderAssetRegistry& renderAssets)
    : impl_(std::make_unique<Impl>()) {
    impl_->assets = &assets;
    impl_->renderAssets = &renderAssets;
}

VegetationPrototypeLoader::~VegetationPrototypeLoader() { shutdown(); }

bool VegetationPrototypeLoader::request(const std::string_view key, const VegetationAsset& asset,
                                        const int priority, std::string* error) {
    if (impl_->assets == nullptr || impl_->renderAssets == nullptr) {
        return fail(error, "vegetation prototype loader is not initialized");
    }
    if (key.empty()) {
        return fail(error, "vegetation prototype key is empty");
    }
    if (impl_->entries.contains(std::string(key))) {
        return true;
    }
    if (!impl_->request(std::string(key), asset, priority, error)) {
        return false;
    }
    ++impl_->stats.assets;
    for (const VegetationLayer& layer : asset.layers) {
        impl_->stats.species += layer.species.size();
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

VegetationPrototypeLoadState VegetationPrototypeLoader::poll(const std::string_view key,
                                                             VegetationPrototypeTable& out,
                                                             std::string* error) {
    const auto found = impl_->entries.find(std::string(key));
    if (found == impl_->entries.end()) {
        fail(error, "unknown vegetation prototype request");
        return VegetationPrototypeLoadState::Failed;
    }
    Impl::Entry& entry = found->second;
    if (entry.state == VegetationPrototypeLoadState::Ready) {
        out = entry.prototypes;
        if (error != nullptr) {
            error->clear();
        }
        return entry.state;
    }
    if (entry.state == VegetationPrototypeLoadState::Failed) {
        fail(error, "vegetation prototypes failed to load");
        return entry.state;
    }

    bool pending = false;
    bool failed = false;
    for (std::vector<Impl::SpeciesEntry>& layer : entry.species) {
        for (Impl::SpeciesEntry& species : layer) {
            std::string speciesError;
            (void)impl_->pollSpecies(species, &speciesError);
            if (species.failed) {
                failed = true;
                if (!speciesError.empty()) {
                    entry.prototypes.clear();
                    entry.state = VegetationPrototypeLoadState::Failed;
                    fail(error, speciesError);
                    return entry.state;
                }
            } else if (!species.meshReady || (!species.materialReady && species.material.valid())) {
                pending = true;
            }
        }
    }
    if (failed) {
        entry.state = VegetationPrototypeLoadState::Failed;
        fail(error, "vegetation species failed to load");
        return entry.state;
    }
    if (pending) {
        if (error != nullptr) {
            error->clear();
        }
        return VegetationPrototypeLoadState::Pending;
    }

    entry.prototypes = impl_->buildPrototypes(entry);
    for (const std::vector<VegetationPrototype>& layer : entry.prototypes) {
        for (const VegetationPrototype& prototype : layer) {
            if (prototype.vertices.empty() || prototype.indices.empty()) {
                entry.state = VegetationPrototypeLoadState::Failed;
                fail(error, "vegetation species mesh has no geometry");
                return entry.state;
            }
        }
    }
    entry.state = VegetationPrototypeLoadState::Ready;
    out = entry.prototypes;
    if (error != nullptr) {
        error->clear();
    }
    return entry.state;
}

void VegetationPrototypeLoader::release(const std::string_view key) noexcept {
    const auto found = impl_->entries.find(std::string(key));
    if (found == impl_->entries.end()) {
        return;
    }
    impl_->releaseEntry(found->second);
    impl_->entries.erase(found);
}

void VegetationPrototypeLoader::shutdown() noexcept {
    if (impl_ == nullptr) {
        return;
    }
    for (auto& [key, entry] : impl_->entries) {
        (void)key;
        impl_->releaseEntry(entry);
    }
    impl_->entries.clear();
    impl_->stats = {};
    impl_->assets = nullptr;
    impl_->renderAssets = nullptr;
}

VegetationPrototypeLoadStats VegetationPrototypeLoader::stats() const noexcept {
    VegetationPrototypeLoadStats result =
        impl_ != nullptr ? impl_->stats : VegetationPrototypeLoadStats{};
    if (impl_ == nullptr) {
        return result;
    }
    result.readySpecies = 0;
    result.pendingSpecies = 0;
    result.failedSpecies = 0;
    for (const auto& [key, entry] : impl_->entries) {
        (void)key;
        for (const std::vector<Impl::SpeciesEntry>& layer : entry.species) {
            for (const Impl::SpeciesEntry& species : layer) {
                if (species.failed) {
                    ++result.failedSpecies;
                } else if (species.meshReady &&
                           (species.materialReady || !species.material.valid())) {
                    ++result.readySpecies;
                } else {
                    ++result.pendingSpecies;
                }
            }
        }
    }
    return result;
}

} // namespace hbn::vegetation
