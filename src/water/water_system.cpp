#include <hbn/water/water_system.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>
#include <vector>

#include <hbn/asset/render_assets.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

namespace hbn::water {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

std::uint64_t splitmix64(std::uint64_t value) noexcept {
    value += 0x9e3779b97f4a7c15ULL;
    value = (value ^ (value >> 30U)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27U)) * 0x94d049bb133111ebULL;
    return value ^ (value >> 31U);
}

void hashFloat(std::uint64_t& state, const float value) noexcept {
    state = splitmix64(state ^ std::bit_cast<std::uint32_t>(value));
}

std::uint64_t volumeHash(const WaterVolume& volume) noexcept {
    std::uint64_t state = 1469598103934665603ULL;
    for (const char character : volume.name) {
        state = (state ^ static_cast<std::uint8_t>(character)) * 1099511628211ULL;
    }
    hashFloat(state, volume.center.x);
    hashFloat(state, volume.center.y);
    hashFloat(state, volume.center.z);
    hashFloat(state, volume.extents.x);
    hashFloat(state, volume.extents.y);
    hashFloat(state, volume.extents.z);
    hashFloat(state, volume.surfaceHeight);
    hashFloat(state, volume.depth);
    hashFloat(state, volume.shallowColor.x);
    hashFloat(state, volume.shallowColor.y);
    hashFloat(state, volume.shallowColor.z);
    hashFloat(state, volume.shallowColor.w);
    hashFloat(state, volume.deepColor.x);
    hashFloat(state, volume.deepColor.y);
    hashFloat(state, volume.deepColor.z);
    hashFloat(state, volume.deepColor.w);
    hashFloat(state, volume.flow.x);
    hashFloat(state, volume.flow.y);
    hashFloat(state, volume.foam);
    state = splitmix64(state ^ static_cast<std::uint64_t>(volume.reflection ? 1 : 0));
    state = splitmix64(state ^ static_cast<std::uint64_t>(volume.refraction ? 2 : 0));
    state = splitmix64(state ^ static_cast<std::uint64_t>(volume.renderLayer));
    return state;
}

asset::AssetGuid deriveGuid(const asset::AssetGuid& base, const std::uint64_t tag,
                            const std::uint64_t hash) noexcept {
    asset::AssetGuid result = base;
    std::uint64_t state = splitmix64(tag ^ hash);
    for (std::size_t index = 0; index < result.bytes.size(); ++index) {
        result.bytes[index] ^= static_cast<std::uint8_t>(state >> ((index % 8U) * 8U));
        if (index == 7U) {
            state = splitmix64(state);
        }
    }
    if (!result.valid()) {
        result.bytes[15] = 1;
    }
    return result;
}

} // namespace

struct WaterSystem::Impl {
    struct Entry {
        std::uint64_t handle = kInvalidWaterVolume;
        PersistentId id{};
        asset::AssetGuid mesh{};
        asset::AssetGuid material{};
        asset::AssetGuid image{};
        Vec3 center{};
        float radius = 0.0f;
        std::uint64_t cell = 0;
    };

    asset::RenderAssetRegistry* assets = nullptr;
    WaterSystemConfig config{};
    std::vector<Entry> entries;
    WaterSystemStats stats{};
    std::uint64_t nextHandle = 1;
};

WaterSystem::WaterSystem() : impl_(std::make_unique<Impl>()) {}
WaterSystem::~WaterSystem() = default;

bool WaterSystem::initialize(asset::RenderAssetRegistry& assets, WaterSystemConfig config,
                             std::string* error) {
    if (impl_->assets != nullptr) {
        return fail(error, "water system is already initialized");
    }
    if (!config.surface.resolution || config.surface.resolution > 1024 ||
        !config.surface.textureResolution || config.surface.textureResolution > 2048) {
        return fail(error, "water system surface configuration is out of range");
    }
    if (!std::isfinite(config.fullDetailDistance) || config.fullDetailDistance < 0.0f ||
        !std::isfinite(config.minimumDetailDistance) ||
        !(config.minimumDetailDistance > config.fullDetailDistance)) {
        return fail(error, "water system residency distances are invalid");
    }
    impl_->assets = &assets;
    impl_->config = std::move(config);
    impl_->entries.clear();
    impl_->stats = {};
    impl_->nextHandle = 1;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool WaterSystem::addVolume(World& world, const WaterVolume& volume,
                            const WaterHeightSampler& sampleHeight, std::uint64_t* handle,
                            std::string* error) {
    if (impl_->assets == nullptr) {
        return fail(error, "water system is not initialized");
    }
    if (handle != nullptr) {
        *handle = kInvalidWaterVolume;
    }
    if (!validateWaterVolume(volume, error)) {
        return false;
    }

    WaterSurfaceMesh mesh;
    if (!buildWaterSurfaceMesh(volume, sampleHeight, impl_->config.surface, mesh, error)) {
        return false;
    }
    if (mesh.vertices.empty() || mesh.indices.empty()) {
        ++impl_->stats.dryVolumes;
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }

    asset::AssetGuid usedMaterial = impl_->config.material;
    asset::AssetGuid imageGuid{};
    if (usedMaterial.valid() && impl_->assets->materialIndex(usedMaterial).has_value()) {
    } else if (!impl_->config.createFallbackMaterial) {
        return fail(error, "water material is not registered");
    } else {
        usedMaterial = {};
    }

    const std::uint64_t meshHash = volumeHash(volume);
    const asset::AssetGuid meshGuid = deriveGuid(impl_->config.baseGuid, 0x5741544dULL, meshHash);
    if (!impl_->assets->meshIndex(meshGuid).has_value()) {
        std::vector<asset::ProceduralVertex> vertices(mesh.vertices.size());
        for (std::size_t index = 0; index < mesh.vertices.size(); ++index) {
            asset::ProceduralVertex& target = vertices[index];
            const WaterVertex& source = mesh.vertices[index];
            target.position = source.position;
            target.normal = source.normal;
            target.uv = source.uv;
        }
        asset::ProceduralMeshDesc desc;
        desc.name = volume.name.empty() ? "water.surface" : volume.name + ".surface";
        desc.vertices = vertices;
        desc.indices = mesh.indices;
        if (usedMaterial.valid()) {
            desc.material = usedMaterial;
        }
        if (!impl_->assets->addProceduralMesh(meshGuid, desc, error)) {
            return false;
        }
    }

    if (!usedMaterial.valid()) {
        imageGuid = deriveGuid(impl_->config.baseGuid, 0x57415449ULL, meshHash);
        if (!impl_->assets->imageIndex(imageGuid).has_value()) {
            std::vector<std::uint8_t> pixels;
            if (!buildWaterSurfaceTexture(volume, sampleHeight,
                                          impl_->config.surface.textureResolution,
                                          impl_->config.surface.textureResolution, pixels, error)) {
                return false;
            }
            asset::ProceduralImageDesc desc;
            desc.name = volume.name.empty() ? "water.texture" : volume.name + ".texture";
            desc.usage = asset::TextureUsage::Water;
            desc.width = impl_->config.surface.textureResolution;
            desc.height = impl_->config.surface.textureResolution;
            desc.pixels = pixels;
            if (!impl_->assets->addProceduralImage(imageGuid, desc, error)) {
                return false;
            }
        }

        usedMaterial = deriveGuid(impl_->config.baseGuid, 0x57415452ULL, meshHash);
        if (!impl_->assets->materialIndex(usedMaterial).has_value()) {
            asset::ProceduralMaterialDesc desc;
            desc.name = volume.name.empty() ? "water.material" : volume.name + ".material";
            desc.baseColor = Vec4{1.0f, 1.0f, 1.0f, 1.0f};
            desc.baseColorTexture = imageGuid;
            desc.metallic = 0.0f;
            desc.roughness = 0.08f;
            desc.unlit = false;
            desc.transparent = true;
            desc.doubleSided = true;
            if (!impl_->assets->addProceduralMaterial(usedMaterial, desc, error)) {
                return false;
            }
        }
    }

    MeshRenderer renderer;
    renderer.mesh = meshGuid;
    renderer.materials = {usedMaterial};
    renderer.castShadows = false;
    renderer.receiveShadows = false;
    renderer.sortingLayer = static_cast<std::int32_t>(volume.renderLayer);

    Impl::Entry entry;
    entry.handle = impl_->nextHandle++;
    entry.mesh = meshGuid;
    entry.material = usedMaterial;
    entry.image = imageGuid;
    entry.center = volume.center;
    entry.radius =
        std::sqrt(volume.extents.x * volume.extents.x + volume.extents.z * volume.extents.z);
    entry.id = world.commands().create({}, [&world, renderer](const entt::entity entity) {
        world.registry().emplace<LocalTransform>(entity, LocalTransform{});
        world.registry().emplace<MeshRenderer>(entity, renderer);
    });
    if (!entry.id.valid()) {
        bool shared = false;
        for (const Impl::Entry& existing : impl_->entries) {
            shared = shared || existing.mesh == meshGuid;
        }
        if (!shared) {
            (void)impl_->assets->queueProceduralMeshRemoval(meshGuid);
        }
        return fail(error, "water surface entity could not be created");
    }

    impl_->entries.push_back(entry);
    impl_->stats.volumes = impl_->entries.size();
    ++impl_->stats.entities;
    ++impl_->stats.meshes;
    if (handle != nullptr) {
        *handle = entry.handle;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool WaterSystem::setCell(const std::uint64_t handle, const std::uint64_t cell) noexcept {
    if (impl_->assets == nullptr || cell == 0) {
        return false;
    }
    for (Impl::Entry& entry : impl_->entries) {
        if (entry.handle != handle) {
            continue;
        }
        entry.cell = cell;
        if (entry.image.valid()) {
            return impl_->assets->textureResidency().setCell(entry.image, cell);
        }
        return true;
    }
    return false;
}

bool WaterSystem::update(const Vec3 camera, std::string* error) {
    if (impl_->assets == nullptr) {
        return fail(error, "water system is not initialized");
    }
    if (!std::isfinite(camera.x) || !std::isfinite(camera.z)) {
        return fail(error, "water system camera position is invalid");
    }
    auto& residency = impl_->assets->textureResidency();
    for (Impl::Entry& entry : impl_->entries) {
        if (!entry.image.valid()) {
            continue;
        }
        if (entry.cell != 0) {
            (void)residency.setCell(entry.image, entry.cell);
        }
        const float deltaX = camera.x - entry.center.x;
        const float deltaZ = camera.z - entry.center.z;
        const float distance =
            std::max(0.0f, std::sqrt(deltaX * deltaX + deltaZ * deltaZ) - entry.radius);
        (void)residency.setTargetMipByDistance(entry.image, distance,
                                               impl_->config.fullDetailDistance,
                                               impl_->config.minimumDetailDistance);
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool WaterSystem::removeVolume(World& world, const std::uint64_t handle) {
    if (impl_->assets == nullptr || handle == kInvalidWaterVolume) {
        return false;
    }
    for (auto it = impl_->entries.begin(); it != impl_->entries.end(); ++it) {
        if (it->handle != handle) {
            continue;
        }
        if (it->id.valid()) {
            world.commands().destroy(it->id);
        }
        bool shared = false;
        for (const Impl::Entry& existing : impl_->entries) {
            if (&existing != &*it && existing.mesh == it->mesh) {
                shared = true;
                break;
            }
        }
        if (!shared) {
            (void)impl_->assets->queueProceduralMeshRemoval(it->mesh);
        }
        if (it->image.valid()) {
            (void)impl_->assets->textureResidency().clearCell(it->image);
        }
        impl_->entries.erase(it);
        impl_->stats.volumes = impl_->entries.size();
        impl_->stats.entities = impl_->entries.size();
        impl_->stats.meshes = impl_->entries.size();
        return true;
    }
    return false;
}

void WaterSystem::clear(World& world) {
    if (impl_->assets == nullptr) {
        impl_->entries.clear();
        impl_->stats = {};
        return;
    }
    for (const Impl::Entry& entry : impl_->entries) {
        if (entry.id.valid()) {
            world.commands().destroy(entry.id);
        }
        bool shared = false;
        for (const Impl::Entry& other : impl_->entries) {
            if (&other != &entry && other.mesh == entry.mesh) {
                shared = true;
                break;
            }
        }
        if (!shared) {
            (void)impl_->assets->queueProceduralMeshRemoval(entry.mesh);
        }
        if (entry.image.valid()) {
            (void)impl_->assets->textureResidency().clearCell(entry.image);
        }
    }
    impl_->entries.clear();
    impl_->stats = {};
}

void WaterSystem::shutdown() {
    impl_->assets = nullptr;
    impl_->entries.clear();
    impl_->stats = {};
    impl_->config = {};
    impl_->nextHandle = 1;
}

bool WaterSystem::initialized() const noexcept { return impl_->assets != nullptr; }

std::size_t WaterSystem::volumeCount() const noexcept { return impl_->entries.size(); }

const WaterSystemStats& WaterSystem::stats() const noexcept { return impl_->stats; }

std::optional<asset::AssetGuid> WaterSystem::image(const std::uint64_t handle) const noexcept {
    for (const Impl::Entry& entry : impl_->entries) {
        if (entry.handle == handle) {
            if (entry.image.valid()) {
                return entry.image;
            }
            return std::nullopt;
        }
    }
    return std::nullopt;
}

} // namespace hbn::water
