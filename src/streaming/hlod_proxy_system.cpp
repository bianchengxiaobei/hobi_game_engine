#include <hbn/streaming/hlod_proxy_system.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include <hbn/asset/asset.hpp>
#include <hbn/asset/render_assets.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/scene_resolve.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_HAS_PARCEL)
#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/mesh_asset.hpp>
#include <parcel/assets/serializers.hpp>
#endif

namespace hbn::streaming {
namespace {

constexpr std::uint64_t proxyKey(std::uint16_t slot, std::uint16_t cluster) noexcept {
    return (static_cast<std::uint64_t>(slot) << 32) | static_cast<std::uint64_t>(cluster);
}

bool parseGuid(std::string_view text, asset::AssetGuid& out) noexcept {
    if (text.size() != 32) {
        return false;
    }
    out = asset::AssetGuid{};
    for (std::size_t index = 0; index < 16; ++index) {
        const auto hex = [](char value) -> int {
            if (value >= '0' && value <= '9') {
                return value - '0';
            }
            if (value >= 'a' && value <= 'f') {
                return value - 'a' + 10;
            }
            if (value >= 'A' && value <= 'F') {
                return value - 'A' + 10;
            }
            return -1;
        };
        const int high = hex(text[index * 2]);
        const int low = hex(text[index * 2 + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        out.bytes[index] = static_cast<std::uint8_t>((high << 4) | low);
    }
    return true;
}

void appendFace(std::vector<asset::ProceduralVertex>& vertices,
                std::vector<std::uint32_t>& indices, Vec3 a, Vec3 b, Vec3 c, Vec3 d,
                Vec3 normal) {
    const std::uint32_t base = static_cast<std::uint32_t>(vertices.size());
    vertices.push_back(asset::ProceduralVertex{a, normal, Vec2{0.0f, 0.0f}});
    vertices.push_back(asset::ProceduralVertex{b, normal, Vec2{1.0f, 0.0f}});
    vertices.push_back(asset::ProceduralVertex{c, normal, Vec2{1.0f, 1.0f}});
    vertices.push_back(asset::ProceduralVertex{d, normal, Vec2{0.0f, 1.0f}});
    indices.push_back(base + 0);
    indices.push_back(base + 1);
    indices.push_back(base + 2);
    indices.push_back(base + 0);
    indices.push_back(base + 2);
    indices.push_back(base + 3);
}

std::vector<asset::ProceduralVertex> cubeVertices() {
    std::vector<asset::ProceduralVertex> vertices;
    std::vector<std::uint32_t> indices;
    vertices.reserve(24);
    indices.reserve(36);
    appendFace(vertices, indices, {-0.5f, -0.5f, 0.5f}, {0.5f, -0.5f, 0.5f},
               {0.5f, 0.5f, 0.5f}, {-0.5f, 0.5f, 0.5f}, {0.0f, 0.0f, 1.0f});
    appendFace(vertices, indices, {0.5f, -0.5f, -0.5f}, {-0.5f, -0.5f, -0.5f},
               {-0.5f, 0.5f, -0.5f}, {0.5f, 0.5f, -0.5f}, {0.0f, 0.0f, -1.0f});
    appendFace(vertices, indices, {-0.5f, 0.5f, 0.5f}, {0.5f, 0.5f, 0.5f},
               {0.5f, 0.5f, -0.5f}, {-0.5f, 0.5f, -0.5f}, {0.0f, 1.0f, 0.0f});
    appendFace(vertices, indices, {-0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, -0.5f},
               {0.5f, -0.5f, 0.5f}, {-0.5f, -0.5f, 0.5f}, {0.0f, -1.0f, 0.0f});
    appendFace(vertices, indices, {0.5f, -0.5f, 0.5f}, {0.5f, -0.5f, -0.5f},
               {0.5f, 0.5f, -0.5f}, {0.5f, 0.5f, 0.5f}, {1.0f, 0.0f, 0.0f});
    appendFace(vertices, indices, {-0.5f, -0.5f, -0.5f}, {-0.5f, -0.5f, 0.5f},
               {-0.5f, 0.5f, 0.5f}, {-0.5f, 0.5f, -0.5f}, {-1.0f, 0.0f, 0.0f});
    return vertices;
}

} // namespace

HlodProxySystem::HlodProxySystem() = default;
HlodProxySystem::~HlodProxySystem() = default;

bool HlodProxySystem::initialize(asset::RenderAssetRegistry& assets, std::string* error) {
    if (initialized_) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }

    cubeMaterial_.bytes.fill(0x48);
    cubeMesh_.bytes.fill(0x49);
    asset::ProceduralMaterialDesc material;
    material.name = "hbn.hlod.proxy";
    material.baseColor = Vec4{0.45f, 0.5f, 0.55f, 1.0f};
    material.unlit = false;
    material.doubleSided = false;
    if (!assets.addProceduralMaterial(cubeMaterial_, material, error)) {
        return false;
    }

    const std::vector<asset::ProceduralVertex> vertices = cubeVertices();
    const std::array<std::uint32_t, 36> indices = {
        0,  1,  2,  0,  2,  3,  4,  5,  6,  4,  6,  7,  8,  9,  10, 8,  10, 11,
        12, 13, 14, 12, 14, 15, 16, 17, 18, 16, 18, 19, 20, 21, 22, 20, 22, 23};
    asset::ProceduralMeshDesc mesh;
    mesh.name = "hbn.hlod.proxy";
    mesh.vertices = vertices;
    mesh.indices = indices;
    mesh.material = cubeMaterial_;
    if (!assets.addProceduralMesh(cubeMesh_, mesh, error)) {
        return false;
    }

    assets_ = &assets;
    assetService_ = nullptr;
    initialized_ = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool HlodProxySystem::initialize(asset::RenderAssetRegistry& assets,
                                 asset::AssetService& assetService, std::string* error) {
    if (initialized_) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    if (!initialize(assets, error)) {
        return false;
    }
    assetService_ = &assetService;
    return true;
}

void HlodProxySystem::requestAsset(const asset::AssetGuid& guid, const asset::AssetKind kind,
                                   const asset::AssetGuid& material) {
    if (assetService_ == nullptr || !guid.valid()) {
        return;
    }
    const std::string key = guid.toHex() + (kind == asset::AssetKind::Mesh ? ":mesh" : ":material");
    if (std::find(requestedAssets_.begin(), requestedAssets_.end(), key) !=
        requestedAssets_.end()) {
        return;
    }
    requestedAssets_.push_back(key);
    const std::optional<asset::AssetInfo> info = assetService_->findByGuid(guid);
    if (!info) {
        return;
    }
    const asset::AssetHandle handle = assetService_->load(info->address, kind);
    if (!handle.valid()) {
        return;
    }
    pendingAssets_.push_back(PendingAsset{handle, kind, guid, material});
}

void HlodProxySystem::setLocalAssetRoot(std::string root) {
    localAssetRoot_ = std::move(root);
}

bool HlodProxySystem::tryLoadLocalMesh(const asset::AssetGuid& guid) {
    if (localAssetRoot_.empty() || assets_ == nullptr || !guid.valid()) {
        return false;
    }
    const std::string hex = guid.toHex();
    const std::string key = hex + ":local";
    if (std::find(requestedAssets_.begin(), requestedAssets_.end(), key) !=
        requestedAssets_.end()) {
        return false;
    }
    requestedAssets_.push_back(key);
#if defined(HBN_HAS_PARCEL)
    namespace fs = std::filesystem;
    const fs::path root(localAssetRoot_);
    const std::array<fs::path, 3> candidates{
        root / "cooked" / "meshes" / (hex + ".prca"), root / "meshes" / (hex + ".prca"),
        root / (hex + ".prca")};
    for (const fs::path& path : candidates) {
        std::ifstream input(path, std::ios::binary);
        if (!input) {
            continue;
        }
        std::vector<char> chars;
        chars.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
        std::vector<std::byte> bytes(chars.size());
        for (std::size_t index = 0; index < chars.size(); ++index) {
            bytes[index] = static_cast<std::byte>(chars[index]);
        }
        parcel::assets::TypeRegistry registry;
        const auto registered = parcel::assets::RegisterStandardAssetSerializers(registry);
        if (!registered) {
            return false;
        }
        auto decoded = parcel::assets::DecodeAssetBytes(bytes, registry);
        if (!decoded || decoded.Value()->Type() != parcel::assets::kMeshAssetType) {
            continue;
        }
        const auto mesh = std::static_pointer_cast<parcel::assets::MeshAsset>(decoded.Value());
        std::vector<asset::ProceduralVertex> vertices;
        vertices.reserve(mesh->vertices.size());
        for (const parcel::assets::MeshVertex& source : mesh->vertices) {
            asset::ProceduralVertex vertex;
            vertex.position = Vec3{source.position.x, source.position.y, source.position.z};
            vertex.normal = Vec3{source.normal.x, source.normal.y, source.normal.z};
            vertex.uv = Vec2{source.texcoord0.x, source.texcoord0.y};
            vertices.push_back(vertex);
        }
        asset::ProceduralMeshDesc desc;
        desc.name = mesh->name;
        desc.vertices = vertices;
        desc.indices = mesh->indices;
        desc.material = cubeMaterial_;
        return assets_->addProceduralMesh(guid, desc, nullptr);
    }
#endif
    return false;
}

void HlodProxySystem::processPendingAssets(asset::RenderAssetRegistry& assets) {
    if (assetService_ == nullptr) {
        return;
    }
    for (auto pending = pendingAssets_.begin(); pending != pendingAssets_.end();) {
        const asset::AssetState state = assetService_->state(pending->handle);
        if (state == asset::AssetState::Failed || state == asset::AssetState::Invalid) {
            assetService_->release(pending->handle);
            pending = pendingAssets_.erase(pending);
            continue;
        }
        if (state != asset::AssetState::Ready) {
            ++pending;
            continue;
        }
        if (pending->kind == asset::AssetKind::Material) {
            if (assets.materialIndex(pending->guid)) {
                assetService_->release(pending->handle);
                pending = pendingAssets_.erase(pending);
                continue;
            }
            if (!assets.addMaterialAsync(*assetService_, pending->handle, 0, nullptr)) {
                assetService_->release(pending->handle);
                pending = pendingAssets_.erase(pending);
                continue;
            }
            ++pending;
            continue;
        }
        if (pending->kind != asset::AssetKind::Mesh) {
            assetService_->release(pending->handle);
            pending = pendingAssets_.erase(pending);
            continue;
        }
        if (assets.meshIndex(pending->guid)) {
            assetService_->release(pending->handle);
            pending = pendingAssets_.erase(pending);
            continue;
        }
        bool materialPending = false;
        if (pending->material.valid() && !assets.materialIndex(pending->material)) {
            materialPending =
                std::any_of(pendingAssets_.begin(), pendingAssets_.end(),
                            [&pending](const PendingAsset& other) {
                                return other.kind == asset::AssetKind::Material &&
                                       other.guid == pending->material;
                            });
        }
        if (materialPending) {
            ++pending;
            continue;
        }
        const asset::AssetGuid material = pending->material.valid() &&
                                                  assets.materialIndex(pending->material)
                                              ? pending->material
                                              : cubeMaterial_;
        const std::array<asset::AssetGuid, 1> materials{material};
        (void)assets.addMesh(*assetService_, pending->handle, materials, nullptr);
        assetService_->release(pending->handle);
        pending = pendingAssets_.erase(pending);
    }
}

void HlodProxySystem::ensureProxy(World& world, const HlodAsset& asset,
                                  const HlodProxy& selected) {
    if (selected.cluster >= asset.clusters.size()) {
        ++stats_.skipped;
        return;
    }
    const HlodCluster& cluster = asset.clusters[selected.cluster];
    if (selected.lod >= cluster.lods.size()) {
        ++stats_.skipped;
        return;
    }
    const HlodLod& lod = cluster.lods[selected.lod];

    bool boundsProxy = cluster.proxy == "bounds" || lod.mesh.empty();
    asset::AssetGuid mesh = cubeMesh_;
    asset::AssetGuid materialGuid{};
    asset::AssetGuid actualMaterial = cubeMaterial_;
    if (!boundsProxy) {
        if (!parseGuid(lod.mesh, mesh)) {
            ++stats_.skipped;
            return;
        }
        if (!lod.material.empty() && !parseGuid(lod.material, materialGuid)) {
            ++stats_.skipped;
            return;
        }
        if (materialGuid.valid()) {
            requestAsset(materialGuid, asset::AssetKind::Material);
        }
        bool meshLoaded = assets_ != nullptr && assets_->meshIndex(mesh).has_value();
        if (!meshLoaded) {
            meshLoaded = tryLoadLocalMesh(mesh);
        }
        if (!meshLoaded) {
            requestAsset(mesh, asset::AssetKind::Mesh, materialGuid);
            boundsProxy = true;
            mesh = cubeMesh_;
        } else if (materialGuid.valid() && assets_ != nullptr &&
                   assets_->materialIndex(materialGuid).has_value()) {
            actualMaterial = materialGuid;
        }
    }
    std::vector<asset::AssetGuid> materials{actualMaterial};

    const Vec3 center{(cluster.bounds.min.x + cluster.bounds.max.x) * 0.5f,
                      (cluster.bounds.min.y + cluster.bounds.max.y) * 0.5f,
                      (cluster.bounds.min.z + cluster.bounds.max.z) * 0.5f};
    const Vec3 size{cluster.bounds.max.x - cluster.bounds.min.x,
                    cluster.bounds.max.y - cluster.bounds.min.y,
                    cluster.bounds.max.z - cluster.bounds.min.z};
    if (boundsProxy && (!(size.x > 0.0f) || !(size.y > 0.0f) || !(size.z > 0.0f))) {
        ++stats_.skipped;
        return;
    }

    LocalTransform transform;
    transform.position = center;
    if (boundsProxy) {
        transform.scale = size;
    }
    MeshRenderer renderer;
    renderer.mesh = mesh;
    renderer.materials = materials;
    renderer.castShadows = false;
    renderer.receiveShadows = true;

    const std::uint64_t key = proxyKey(selected.slot, selected.cluster);
    const auto existing = proxies_.find(key);
    if (existing != proxies_.end()) {
        if (existing->second.lod == selected.lod &&
            existing->second.boundsProxy == boundsProxy && existing->second.mesh == mesh &&
            existing->second.material == actualMaterial) {
            return;
        }
        const entt::entity entity = world.lookup(existing->second.id);
        if (entity == entt::null) {
            return;
        }
        world.commands().addComponent<LocalTransform>(entity, transform);
        world.commands().addComponent<MeshRenderer>(entity, renderer);
        existing->second.lod = selected.lod;
        existing->second.boundsProxy = boundsProxy;
        existing->second.mesh = mesh;
        existing->second.material = actualMaterial;
        return;
    }

    const PersistentId id = world.commands().create(
        {}, [&world, transform, renderer](const entt::entity entity) {
            world.registry().emplace<LocalTransform>(entity, transform);
            world.registry().emplace<MeshRenderer>(entity, renderer);
        });
    if (!id.valid()) {
        ++stats_.skipped;
        return;
    }
    proxies_.emplace(key,
                     ProxyState{id, true, selected.lod, boundsProxy, mesh, actualMaterial});
    ++stats_.created;
}

void HlodProxySystem::setVisible(World& world, ProxyState& proxy, const bool visible) {
    if (proxy.visible == visible) {
        return;
    }
    const entt::entity entity = world.lookup(proxy.id);
    if (entity != entt::null) {
        if (visible) {
            world.commands().removeComponent<Disabled>(entity);
        } else {
            world.commands().addComponent<Disabled>(entity, Disabled{1});
        }
    }
    proxy.visible = visible;
}

bool HlodProxySystem::update(World& world, const WorldPartition& partition,
                             const std::unordered_map<std::uint16_t, HlodAsset>& assets,
                             Vec3 camera, const float radius, const HlodCellActiveFn& isCellActive,
                             std::string* error) {
    if (!initialized_) {
        if (error != nullptr) {
            *error = "HLOD proxy system is not initialized";
        }
        return false;
    }

    processPendingAssets(*assets_);
    const std::vector<HlodProxy> selected =
        selectHlodProxies(partition, assets, camera, radius, isCellActive);
    std::unordered_set<std::uint64_t> visibleKeys;
    visibleKeys.reserve(selected.size());
    stats_.visible = 0;
    stats_.skipped = 0;
    for (const HlodProxy& proxy : selected) {
        const auto asset = assets.find(proxy.slot);
        if (asset == assets.end() || proxy.cluster >= asset->second.clusters.size()) {
            ++stats_.skipped;
            continue;
        }
        ensureProxy(world, asset->second, proxy);
        const std::uint64_t key = proxyKey(proxy.slot, proxy.cluster);
        const auto existing = proxies_.find(key);
        if (existing == proxies_.end()) {
            continue;
        }
        visibleKeys.insert(key);
        setVisible(world, existing->second, true);
        ++stats_.visible;
    }

    for (auto& [key, proxy] : proxies_) {
        if (!visibleKeys.contains(key)) {
            setVisible(world, proxy, false);
        }
    }
    stats_.resident = proxies_.size();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool HlodProxySystem::resolve(World& world, asset::RenderAssetRegistry& assets,
                              std::string* error) {
    if (!initialized_) {
        if (error != nullptr) {
            *error = "HLOD proxy system is not initialized";
        }
        return false;
    }
    scene::SceneResolveSystem resolver;
    return resolver.update(world, assets, error);
}

void HlodProxySystem::shutdown(World& world) {
    for (auto& [key, proxy] : proxies_) {
        (void)key;
        if (proxy.id.valid()) {
            world.commands().destroy(proxy.id);
        }
    }
    proxies_.clear();
    if (assetService_ != nullptr) {
        for (const PendingAsset& pending : pendingAssets_) {
            assetService_->release(pending.handle);
        }
    }
    pendingAssets_.clear();
    requestedAssets_.clear();
    localAssetRoot_.clear();
    stats_ = {};
    assets_ = nullptr;
    assetService_ = nullptr;
    initialized_ = false;
    cubeMesh_ = {};
    cubeMaterial_ = {};
}

} // namespace hbn::streaming
