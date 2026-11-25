#include <hbn/asset/render_assets.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(HBN_HAS_PARCEL) && defined(HBN_HAS_HBG)
#include <asset/material.h>
#include <asset/mesh.h>
#include <asset/texture_loader.h>
#include <parcel/assets/ies_profile_asset.hpp>
#include <parcel/assets/material_asset.hpp>
#include <parcel/assets/mesh_asset.hpp>
#include <parcel/assets/texture_asset.hpp>
#include <render/scene/render_scene.h>
#endif

namespace hbn::asset {
namespace {

struct GuidHash {
    std::size_t operator()(const AssetGuid& guid) const noexcept {
        std::size_t hash = 1469598103934665603ull;
        for (const std::uint8_t byte : guid.bytes) {
            hash ^= byte;
            hash *= 1099511628211ull;
        }
        return hash;
    }
};

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

#if defined(HBN_HAS_PARCEL) && defined(HBN_HAS_HBG)

using parcel::assets::IesProfileAsset;
using parcel::assets::MaterialAsset;
using parcel::assets::MeshAsset;
using parcel::assets::TextureAsset;

AssetGuid toEngineGuid(const parcel::core::AssetGuid& guid) {
    AssetGuid result;
    std::copy(guid.bytes.begin(), guid.bytes.end(), result.bytes.begin());
    return result;
}

hbg::Vec2 toHbg(const parcel::Vec2& value) { return hbg::Vec2(value.x, value.y); }

hbg::Vec3 toHbg(const parcel::Vec3& value) { return hbg::Vec3(value.x, value.y, value.z); }

hbg::Vec4 toHbg(const parcel::Vec4& value) { return hbg::Vec4(value.x, value.y, value.z, value.w); }

std::optional<LightCookieFormat> toLightCookieFormat(const hbg::gfx::TextureFormat format) {
    switch (format) {
    case hbg::gfx::TextureFormat::R8:
        return LightCookieFormat::R8;
    case hbg::gfx::TextureFormat::RGBA8:
        return LightCookieFormat::RGBA8;
    case hbg::gfx::TextureFormat::BGRA8:
        return LightCookieFormat::BGRA8;
    case hbg::gfx::TextureFormat::RGBA16F:
        return LightCookieFormat::RGBA16F;
    case hbg::gfx::TextureFormat::RGBA32F:
        return LightCookieFormat::RGBA32F;
    default:
        return std::nullopt;
    }
}

std::size_t lightCookieBytesPerPixel(const LightCookieFormat format) {
    switch (format) {
    case LightCookieFormat::R8:
        return 1;
    case LightCookieFormat::RGBA8:
    case LightCookieFormat::BGRA8:
        return 4;
    case LightCookieFormat::RGBA16F:
        return 8;
    case LightCookieFormat::RGBA32F:
        return 16;
    }
    return 0;
}

void setVec4(hbg::Vec4& value, std::size_t index, float component) {
    switch (index) {
    case 0:
        value.x = component;
        break;
    case 1:
        value.y = component;
        break;
    case 2:
        value.z = component;
        break;
    case 3:
        value.w = component;
        break;
    default:
        break;
    }
}

hbg::Bounds toHbg(const parcel::Bounds& value) {
    hbg::Bounds result;
    result.min = hbg::Vec3(value.center.x - value.extents.x, value.center.y - value.extents.y,
                           value.center.z - value.extents.z);
    result.max = hbg::Vec3(value.center.x + value.extents.x, value.center.y + value.extents.y,
                           value.center.z + value.extents.z);
    return result;
}

std::size_t bytesPerPixel(parcel::assets::TextureFormat format) {
    switch (format) {
    case parcel::assets::TextureFormat::RGBA8:
    case parcel::assets::TextureFormat::BGRA8:
        return 4;
    case parcel::assets::TextureFormat::RGBA16F:
        return 8;
    case parcel::assets::TextureFormat::RGBA32F:
        return 16;
    case parcel::assets::TextureFormat::BC1:
    case parcel::assets::TextureFormat::BC3:
    case parcel::assets::TextureFormat::BC5:
    case parcel::assets::TextureFormat::BC7:
        return 0;
    }
    return 0;
}

std::size_t blockBytes(parcel::assets::TextureFormat format) {
    switch (format) {
    case parcel::assets::TextureFormat::BC1:
        return 8;
    case parcel::assets::TextureFormat::BC3:
    case parcel::assets::TextureFormat::BC5:
    case parcel::assets::TextureFormat::BC7:
        return 16;
    default:
        return 0;
    }
}

hbg::gfx::TextureFormat toHbg(parcel::assets::TextureFormat format) {
    switch (format) {
    case parcel::assets::TextureFormat::RGBA8:
        return hbg::gfx::TextureFormat::RGBA8;
    case parcel::assets::TextureFormat::BGRA8:
        return hbg::gfx::TextureFormat::BGRA8;
    case parcel::assets::TextureFormat::RGBA16F:
        return hbg::gfx::TextureFormat::RGBA16F;
    case parcel::assets::TextureFormat::RGBA32F:
        return hbg::gfx::TextureFormat::RGBA32F;
    case parcel::assets::TextureFormat::BC1:
        return hbg::gfx::TextureFormat::BC1;
    case parcel::assets::TextureFormat::BC3:
        return hbg::gfx::TextureFormat::BC3;
    case parcel::assets::TextureFormat::BC5:
        return hbg::gfx::TextureFormat::BC5;
    case parcel::assets::TextureFormat::BC7:
        return hbg::gfx::TextureFormat::BC7;
    }
    return hbg::gfx::TextureFormat::RGBA8;
}

bool materializeTexture(const TextureAsset& source, std::string_view name,
                        hbg::asset::ImageAsset& destination, std::string* error) {
    if (source.mips.empty()) {
        return fail(error, "texture has no mip levels");
    }
    if (source.mip_count != 0 && source.mip_count != source.mips.size()) {
        return fail(error, "texture mip count does not match mip array");
    }

    const parcel::assets::TextureMip& base = source.mips.front();
    if (base.width == 0 || base.height == 0 ||
        base.width > std::numeric_limits<std::uint16_t>::max() ||
        base.height > std::numeric_limits<std::uint16_t>::max()) {
        return fail(error, "texture dimensions are invalid");
    }

    const std::size_t block = blockBytes(source.format);
    const std::size_t pixel = bytesPerPixel(source.format);
    if (block == 0 && pixel == 0) {
        return fail(error, "texture format is not supported");
    }

    const std::size_t rowBytes = block != 0
                                     ? ((static_cast<std::size_t>(base.width) + 3) / 4) * block
                                     : static_cast<std::size_t>(base.width) * pixel;
    const std::size_t rowCount = block != 0 ? (static_cast<std::size_t>(base.height) + 3) / 4
                                            : static_cast<std::size_t>(base.height);
    const std::size_t rowPitch = base.row_pitch == 0 ? rowBytes : base.row_pitch;
    if (rowPitch < rowBytes || rowCount > std::numeric_limits<std::size_t>::max() / rowBytes ||
        base.data.size() < rowPitch * rowCount) {
        return fail(error, "texture mip data is truncated");
    }

    destination.name = std::string(name);
    destination.width = base.width;
    destination.height = base.height;
    destination.format = toHbg(source.format);
    destination.pixels.resize(rowBytes * rowCount);
    for (std::size_t row = 0; row < rowCount; ++row) {
        std::memcpy(destination.pixels.data() + row * rowBytes, base.data.data() + row * rowPitch,
                    rowBytes);
    }
    return true;
}

hbg::asset::TextureRef
textureRef(const parcel::assets::TextureRef& source,
           const std::unordered_map<AssetGuid, std::uint32_t, GuidHash>& images,
           std::string* error) {
    if (!source.IsValid()) {
        return {};
    }
    const auto found = images.find(toEngineGuid(source.texture));
    if (found == images.end()) {
        (void)fail(error, "material references an unregistered texture");
        return {};
    }
    return hbg::asset::TextureRef{static_cast<int>(found->second), source.uv_set};
}

bool materializeMaterial(const MaterialAsset& source,
                         const std::unordered_map<AssetGuid, std::uint32_t, GuidHash>& images,
                         hbg::asset::Material& destination, std::string* error) {
    destination.name = source.name;
    destination.type = static_cast<hbg::asset::MaterialType>(source.type);
    destination.alphaMode = static_cast<hbg::asset::AlphaMode>(source.alpha_mode);
    destination.doubleSided = source.double_sided;
    destination.features = source.features & 0x3fU;
    destination.renderQueue = source.render_queue;
    destination.baseColorFactor = toHbg(source.base_color_factor);
    destination.metallic = source.metallic;
    destination.roughness = source.roughness;
    destination.emissiveFactor = toHbg(source.emissive_factor);
    destination.emissiveStrength = source.emissive_strength;
    destination.normalScale = source.normal_scale;
    destination.occlusionStrength = source.occlusion_strength;
    destination.alphaCutoff = source.alpha_cutoff;

    auto resolve = [&](const parcel::assets::TextureRef& ref) {
        return textureRef(ref, images, error);
    };
    destination.baseColorTexture = resolve(source.base_color_texture);
    if (destination.baseColorTexture.imageIndex < 0 && source.base_color_texture.IsValid()) {
        return false;
    }
    destination.metallicRoughnessTexture = resolve(source.metallic_roughness_texture);
    if (destination.metallicRoughnessTexture.imageIndex < 0 &&
        source.metallic_roughness_texture.IsValid()) {
        return false;
    }
    destination.normalTexture = resolve(source.normal_texture);
    if (destination.normalTexture.imageIndex < 0 && source.normal_texture.IsValid()) {
        return false;
    }
    destination.occlusionTexture = resolve(source.occlusion_texture);
    if (destination.occlusionTexture.imageIndex < 0 && source.occlusion_texture.IsValid()) {
        return false;
    }
    destination.emissiveTexture = resolve(source.emissive_texture);
    if (destination.emissiveTexture.imageIndex < 0 && source.emissive_texture.IsValid()) {
        return false;
    }

    destination.diffusionProfile = source.diffusion_profile;
    destination.maskMapPacked = source.mask_map_packed;
    return true;
}

bool materializeMesh(const MeshAsset& source, hbg::asset::Mesh& destination, std::string* error) {
    destination.name = source.name;
    destination.vertices.reserve(source.vertices.size());
    for (const parcel::assets::MeshVertex& vertex : source.vertices) {
        hbg::asset::MeshVertex converted;
        converted.position = toHbg(vertex.position);
        converted.normal = toHbg(vertex.normal);
        converted.tangent = toHbg(vertex.tangent);
        converted.texcoord0 = toHbg(vertex.texcoord0);
        converted.texcoord1 = toHbg(vertex.texcoord1);
        converted.color = toHbg(vertex.color);
        destination.vertices.push_back(converted);
    }
    destination.indices = source.indices;

    destination.submeshes.reserve(source.sub_meshes.size());
    for (const parcel::assets::SubMesh& submesh : source.sub_meshes) {
        if (submesh.index_offset > source.indices.size() ||
            submesh.index_count > source.indices.size() - submesh.index_offset) {
            return fail(error, "mesh submesh range is invalid");
        }
        hbg::asset::SubMesh converted;
        converted.indexOffset = submesh.index_offset;
        converted.indexCount = submesh.index_count;
        converted.materialIndex = submesh.material_index;
        converted.bounds = toHbg(submesh.bounds);
        destination.submeshes.push_back(converted);
    }

    if (!source.skin_vertices.empty()) {
        if (source.skin_vertices.size() != source.vertices.size()) {
            return fail(error, "mesh skin vertex count does not match vertex count");
        }
        destination.hasSkin = true;
        destination.boneWeights.resize(source.vertices.size());
        destination.skinInfluenceRanges.resize(source.vertices.size());
        destination.skinInfluences.reserve(source.vertices.size() * 4);
        for (std::size_t index = 0; index < source.skin_vertices.size(); ++index) {
            const parcel::assets::SkinVertex& skin = source.skin_vertices[index];
            float weights[4] = {};
            float sum = 0.0f;
            for (std::size_t influence = 0; influence < 4; ++influence) {
                const float weight = skin.weights[influence];
                if (!std::isfinite(weight) || weight < 0.0f) {
                    return fail(error, "mesh skin weight is invalid");
                }
                weights[influence] = weight;
                sum += weight;
            }
            if (sum <= 1.0e-8f) {
                weights[0] = 1.0f;
                sum = 1.0f;
            }
            const float inverse = 1.0f / sum;
            hbg::asset::BoneWeight& bone = destination.boneWeights[index];
            hbg::asset::MeshVertex& vertex = destination.vertices[index];
            const std::uint32_t first =
                static_cast<std::uint32_t>(destination.skinInfluences.size());
            std::uint32_t count = 0;
            for (std::size_t influence = 0; influence < 4; ++influence) {
                const float weight = weights[influence] * inverse;
                bone.joints[influence] = skin.joints[influence];
                setVec4(bone.weights, influence, weight);
                setVec4(vertex.skinJoints, influence, static_cast<float>(skin.joints[influence]));
                setVec4(vertex.skinWeights, influence, weight);
                if (weight > 0.0f) {
                    destination.skinInfluences.push_back(
                        hbg::asset::SkinInfluence{weight, skin.joints[influence]});
                    ++count;
                }
            }
            destination.skinInfluenceRanges[index] = {first, count};
        }
    }

    if (source.morph_targets.size() > static_cast<std::size_t>(hbg::asset::kMaxMorphTargets)) {
        return fail(error, "mesh has too many morph targets");
    }
    if (!source.morph_weights.empty() &&
        source.morph_weights.size() != source.morph_targets.size()) {
        return fail(error, "mesh morph weight count does not match morph target count");
    }
    destination.morphWeights = source.morph_weights;
    destination.morphTargets.reserve(source.morph_targets.size());
    for (const parcel::assets::MorphTarget& source_target : source.morph_targets) {
        if (source_target.position_deltas.size() != source.vertices.size() ||
            (source_target.has_normals &&
             source_target.normal_deltas.size() != source.vertices.size()) ||
            (source_target.has_tangents &&
             source_target.tangent_deltas.size() != source.vertices.size()) ||
            (!source_target.has_normals && !source_target.normal_deltas.empty()) ||
            (!source_target.has_tangents && !source_target.tangent_deltas.empty())) {
            return fail(error, "mesh morph target delta count does not match vertex count");
        }
        hbg::asset::MorphTarget target;
        target.name = source_target.name;
        for (const parcel::Vec3& delta : source_target.position_deltas) {
            target.positionDeltas.push_back(toHbg(delta));
        }
        for (const parcel::Vec3& delta : source_target.normal_deltas) {
            target.normalDeltas.push_back(toHbg(delta));
        }
        for (const parcel::Vec4& delta : source_target.tangent_deltas) {
            target.tangentDeltas.push_back(hbg::Vec3(delta.x, delta.y, delta.z));
        }
        destination.morphTargets.push_back(std::move(target));
    }

    destination.bounds = toHbg(source.bounds);
    if (!destination.bounds.valid()) {
        destination.recomputeBounds();
    }
    destination.hasNormals = source.has_normals;
    destination.hasTangents = source.has_tangents;
    destination.hasUv0 = source.has_uv0;
    destination.hasUv1 = source.has_uv1;
    destination.hasColors = source.has_colors;
    return true;
}

void appendTextureDependencies(const MaterialAsset& source, std::vector<AssetGuid>& result) {
    const parcel::assets::TextureRef* refs[] = {
        &source.base_color_texture, &source.metallic_roughness_texture, &source.normal_texture,
        &source.occlusion_texture,  &source.emissive_texture,
    };
    for (const parcel::assets::TextureRef* ref : refs) {
        if (ref->IsValid()) {
            result.push_back(toEngineGuid(ref->texture));
        }
    }
}

void releaseHandles(AssetService& service, const std::vector<AssetHandle>& handles) {
    for (const AssetHandle handle : handles) {
        service.release(handle);
    }
}

#endif

} // namespace

struct RenderAssetRegistry::Impl {
#if defined(HBN_HAS_PARCEL) && defined(HBN_HAS_HBG)
    struct PendingMaterial {
        AssetService* service = nullptr;
        AssetHandle material;
        std::vector<AssetHandle> textures;
    };

    hbg::render::RenderScene scene;
    std::unordered_map<AssetGuid, std::uint32_t, GuidHash> meshIndices;
    std::unordered_map<AssetGuid, std::uint32_t, GuidHash> materialIndices;
    std::unordered_map<AssetGuid, std::uint32_t, GuidHash> imageIndices;
    std::unordered_map<AssetGuid, std::uint64_t, GuidHash> meshIds;
    std::unordered_map<AssetGuid, std::uint64_t, GuidHash> materialIds;
    std::unordered_map<AssetGuid, std::uint64_t, GuidHash> imageIds;
    std::unordered_map<AssetGuid, LightIesProfile, GuidHash> iesProfiles;
    std::map<std::tuple<std::uint32_t, std::uint32_t, std::int32_t>, std::uint32_t> meshViews;
    std::map<std::pair<std::uint32_t, std::vector<std::uint32_t>>, std::uint32_t> submeshMeshViews;
    std::vector<PendingMaterial> pendingMaterials;
    std::uint64_t nextMeshId = 1;
    std::uint64_t nextMaterialId = 1;
    std::uint64_t nextImageId = 1;
    std::uint64_t revision = 1;
    bool placeholders = false;
#endif
};

RenderAssetRegistry::RenderAssetRegistry() : impl_(std::make_unique<Impl>()) {}

RenderAssetRegistry::~RenderAssetRegistry() = default;

#if defined(HBN_HAS_PARCEL) && defined(HBN_HAS_HBG)

bool RenderAssetRegistry::addMesh(AssetService& service, AssetHandle handle,
                                  std::span<const AssetGuid> submeshMaterials, std::string* error) {
    if (!handle.valid() || service.assetKind(handle) != AssetKind::Mesh) {
        return fail(error, "asset handle is not a mesh");
    }
    const auto* object = static_cast<const MeshAsset*>(service.readyAsset(handle));
    if (object == nullptr) {
        return fail(error, "mesh asset is not ready");
    }
    if (impl_->meshIndices.contains(handle.guid)) {
        return true;
    }

    hbg::asset::Mesh mesh;
    if (!materializeMesh(*object, mesh, error)) {
        return false;
    }
    if (!submeshMaterials.empty()) {
        for (hbg::asset::SubMesh& submesh : mesh.submeshes) {
            if (submesh.materialIndex >= submeshMaterials.size()) {
                return fail(error, "mesh submesh material index is out of range");
            }
            const auto found = impl_->materialIndices.find(submeshMaterials[submesh.materialIndex]);
            if (found == impl_->materialIndices.end()) {
                return fail(error, "mesh references an unregistered material");
            }
            submesh.materialIndex = found->second;
        }
    }

    const std::uint32_t index = static_cast<std::uint32_t>(impl_->scene.meshes.size());
    const std::uint64_t id = impl_->nextMeshId++;
    impl_->scene.meshes.push_back(std::move(mesh));
    impl_->scene.meshIds.push_back(id);
    impl_->meshIndices.emplace(handle.guid, index);
    impl_->meshIds.emplace(handle.guid, id);
    impl_->scene.assetRevision = ++impl_->revision;
    return true;
}

bool RenderAssetRegistry::addTexture(AssetService& service, AssetHandle handle,
                                     std::string* error) {
    if (!handle.valid() || service.assetKind(handle) != AssetKind::Texture) {
        return fail(error, "asset handle is not a texture");
    }
    const auto* object = static_cast<const TextureAsset*>(service.readyAsset(handle));
    if (object == nullptr) {
        return fail(error, "texture asset is not ready");
    }
    if (impl_->imageIndices.contains(handle.guid)) {
        return true;
    }

    hbg::asset::ImageAsset image;
    if (!materializeTexture(*object, handle.guid.toHex(), image, error)) {
        return false;
    }
    const std::uint32_t index = static_cast<std::uint32_t>(impl_->scene.images.size());
    const std::uint64_t id = impl_->nextImageId++;
    impl_->scene.images.push_back(std::move(image));
    impl_->scene.imageIds.push_back(id);
    impl_->imageIndices.emplace(handle.guid, index);
    impl_->imageIds.emplace(handle.guid, id);
    impl_->scene.assetRevision = ++impl_->revision;
    return true;
}

bool RenderAssetRegistry::addIesProfile(AssetService& service, AssetHandle handle,
                                        std::string* error) {
    if (!handle.valid() || service.assetKind(handle) != AssetKind::IesProfile) {
        return fail(error, "asset handle is not an IES profile");
    }
    const auto* object = static_cast<const IesProfileAsset*>(service.readyAsset(handle));
    if (object == nullptr) {
        return fail(error, "IES profile asset is not ready");
    }
    auto valid = parcel::assets::ValidateIesProfile(*object);
    if (!valid) {
        return fail(error, valid.GetError().ToString());
    }
    if (impl_->iesProfiles.contains(handle.guid)) {
        return true;
    }
    LightIesProfile profile;
    profile.verticalAngles = object->vertical_angles;
    profile.horizontalAngles = object->horizontal_angles;
    profile.values = object->values;
    impl_->iesProfiles.emplace(handle.guid, std::move(profile));
    return true;
}

bool RenderAssetRegistry::addMaterial(AssetService& service, AssetHandle handle,
                                      std::string* error) {
    if (!handle.valid() || service.assetKind(handle) != AssetKind::Material) {
        return fail(error, "asset handle is not a material");
    }
    const auto* object = static_cast<const MaterialAsset*>(service.readyAsset(handle));
    if (object == nullptr) {
        return fail(error, "material asset is not ready");
    }
    if (impl_->materialIndices.contains(handle.guid)) {
        return true;
    }

    hbg::asset::Material material;
    if (!materializeMaterial(*object, impl_->imageIndices, material, error)) {
        return false;
    }
    const std::uint32_t index = static_cast<std::uint32_t>(impl_->scene.materials.size());
    const std::uint64_t id = impl_->nextMaterialId++;
    impl_->scene.materials.push_back(std::move(material));
    impl_->scene.materialIds.push_back(id);
    impl_->materialIndices.emplace(handle.guid, index);
    impl_->materialIds.emplace(handle.guid, id);
    impl_->scene.assetRevision = ++impl_->revision;
    return true;
}

bool RenderAssetRegistry::addMaterialAsync(AssetService& service, AssetHandle handle, int priority,
                                           std::string* error) {
    if (!handle.valid() || service.assetKind(handle) != AssetKind::Material) {
        return fail(error, "asset handle is not a material");
    }
    const auto* object = static_cast<const MaterialAsset*>(service.readyAsset(handle));
    if (object == nullptr) {
        return fail(error, "material asset is not ready");
    }
    if (impl_->materialIndices.contains(handle.guid)) {
        return true;
    }
    for (const Impl::PendingMaterial& pending : impl_->pendingMaterials) {
        if (pending.material.guid == handle.guid) {
            return true;
        }
    }

    std::vector<AssetGuid> dependencies;
    appendTextureDependencies(*object, dependencies);
    std::vector<AssetHandle> textures;
    std::unordered_set<AssetGuid, GuidHash> seen;
    for (const AssetGuid& guid : dependencies) {
        if (impl_->imageIndices.contains(guid) || !seen.insert(guid).second) {
            continue;
        }
        const std::optional<AssetInfo> info = service.findByGuid(guid);
        if (!info) {
            releaseHandles(service, textures);
            return fail(error, "material texture is not in the manifest");
        }
        const AssetHandle texture = service.load(info->address, AssetKind::Texture, priority);
        if (!texture.valid()) {
            releaseHandles(service, textures);
            return fail(error, "material texture could not be loaded");
        }
        textures.push_back(texture);
    }

    if (textures.empty()) {
        return addMaterial(service, handle, error);
    }
    impl_->pendingMaterials.push_back(Impl::PendingMaterial{&service, handle, std::move(textures)});
    return true;
}

bool RenderAssetRegistry::update(std::string* error) {
    bool success = true;
    for (auto pending = impl_->pendingMaterials.begin();
         pending != impl_->pendingMaterials.end();) {
        if (pending->service == nullptr) {
            pending = impl_->pendingMaterials.erase(pending);
            success = false;
            if (error != nullptr) {
                *error = "pending material has no asset service";
            }
            continue;
        }
        AssetService& service = *pending->service;
        bool ready = true;
        bool failed = false;
        for (const AssetHandle texture : pending->textures) {
            const AssetState state = service.state(texture);
            if (state == AssetState::Failed || state == AssetState::Invalid) {
                failed = true;
                break;
            }
            ready = ready && state == AssetState::Ready;
        }
        if (failed) {
            releaseHandles(service, pending->textures);
            pending = impl_->pendingMaterials.erase(pending);
            success = false;
            if (error != nullptr) {
                *error = "material texture failed to load";
            }
            continue;
        }
        if (!ready) {
            ++pending;
            continue;
        }

        std::string localError;
        bool materialized = true;
        for (const AssetHandle texture : pending->textures) {
            if (!addTexture(service, texture, &localError)) {
                materialized = false;
                break;
            }
        }
        if (materialized) {
            materialized = addMaterial(service, pending->material, &localError);
        }
        releaseHandles(service, pending->textures);
        pending = impl_->pendingMaterials.erase(pending);
        if (!materialized) {
            success = false;
            if (error != nullptr) {
                *error = std::move(localError);
            }
        }
    }
    return success;
}

bool RenderAssetRegistry::ensurePlaceholders(std::string* error) {
    if (impl_->placeholders) {
        return true;
    }

    const std::uint32_t imageIndex = static_cast<std::uint32_t>(impl_->scene.images.size());
    hbg::asset::ImageAsset image;
    image.name = "PlaceholderImage";
    image.width = 2;
    image.height = 2;
    image.format = hbg::gfx::TextureFormat::RGBA8;
    image.pixels = {255, 255, 255, 255, 32, 32, 32, 255, 32, 32, 32, 255, 255, 255, 255, 255};
    impl_->scene.images.push_back(std::move(image));
    impl_->scene.imageIds.push_back(impl_->nextImageId++);

    const std::uint32_t materialIndex = static_cast<std::uint32_t>(impl_->scene.materials.size());
    hbg::asset::Material material;
    material.name = "PlaceholderMaterial";
    material.baseColorTexture = hbg::asset::TextureRef{static_cast<int>(imageIndex), 0};
    impl_->scene.materials.push_back(std::move(material));
    impl_->scene.materialIds.push_back(impl_->nextMaterialId++);

    hbg::asset::Mesh mesh;
    mesh.name = "PlaceholderMesh";
    mesh.vertices.resize(3);
    mesh.vertices[0].position = hbg::Vec3(-0.5f, -0.5f, 0.0f);
    mesh.vertices[1].position = hbg::Vec3(0.5f, -0.5f, 0.0f);
    mesh.vertices[2].position = hbg::Vec3(0.0f, 0.5f, 0.0f);
    mesh.indices = {0, 1, 2};
    mesh.submeshes.push_back(hbg::asset::SubMesh{
        0, 3, materialIndex,
        hbg::Bounds{hbg::Vec3(-0.5f, -0.5f, 0.0f), hbg::Vec3(0.5f, 0.5f, 0.0f)}});
    mesh.recomputeBounds();
    impl_->scene.meshes.push_back(std::move(mesh));
    impl_->scene.meshIds.push_back(impl_->nextMeshId++);

    impl_->placeholders = true;
    impl_->scene.assetRevision = ++impl_->revision;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void RenderAssetRegistry::clear() {
    for (Impl::PendingMaterial& pending : impl_->pendingMaterials) {
        if (pending.service != nullptr) {
            releaseHandles(*pending.service, pending.textures);
        }
    }
    impl_->pendingMaterials.clear();
    impl_->scene = {};
    impl_->meshIndices.clear();
    impl_->materialIndices.clear();
    impl_->imageIndices.clear();
    impl_->meshIds.clear();
    impl_->materialIds.clear();
    impl_->imageIds.clear();
    impl_->iesProfiles.clear();
    impl_->meshViews.clear();
    impl_->submeshMeshViews.clear();
    impl_->nextMeshId = 1;
    impl_->nextMaterialId = 1;
    impl_->nextImageId = 1;
    impl_->placeholders = false;
    impl_->scene.assetRevision = ++impl_->revision;
}

std::size_t RenderAssetRegistry::pendingCount() const noexcept {
    return impl_->pendingMaterials.size();
}

std::size_t RenderAssetRegistry::meshCount() const noexcept { return impl_->scene.meshes.size(); }

std::size_t RenderAssetRegistry::materialCount() const noexcept {
    return impl_->scene.materials.size();
}

std::size_t RenderAssetRegistry::imageCount() const noexcept { return impl_->scene.images.size(); }

std::uint64_t RenderAssetRegistry::meshId(AssetGuid guid) const noexcept {
    const auto found = impl_->meshIds.find(guid);
    return found != impl_->meshIds.end() ? found->second : 0;
}

std::uint64_t RenderAssetRegistry::materialId(AssetGuid guid) const noexcept {
    const auto found = impl_->materialIds.find(guid);
    return found != impl_->materialIds.end() ? found->second : 0;
}

std::uint64_t RenderAssetRegistry::imageId(AssetGuid guid) const noexcept {
    const auto found = impl_->imageIds.find(guid);
    return found != impl_->imageIds.end() ? found->second : 0;
}

std::optional<std::uint32_t> RenderAssetRegistry::meshIndex(AssetGuid guid) const noexcept {
    const auto found = impl_->meshIndices.find(guid);
    if (found == impl_->meshIndices.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::optional<std::uint32_t> RenderAssetRegistry::materialIndex(AssetGuid guid) const noexcept {
    const auto found = impl_->materialIndices.find(guid);
    if (found == impl_->materialIndices.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::optional<std::uint32_t> RenderAssetRegistry::imageIndex(AssetGuid guid) const noexcept {
    const auto found = impl_->imageIndices.find(guid);
    if (found == impl_->imageIndices.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::optional<LightCookieImage> RenderAssetRegistry::lightCookie(AssetGuid guid) const noexcept {
    const auto found = impl_->imageIndices.find(guid);
    if (found == impl_->imageIndices.end() || found->second >= impl_->scene.images.size()) {
        return std::nullopt;
    }
    const hbg::asset::ImageAsset& image = impl_->scene.images[found->second];
    const std::optional<LightCookieFormat> format = toLightCookieFormat(image.format);
    if (!format.has_value() || image.width == 0 || image.height == 0) {
        return std::nullopt;
    }
    const std::size_t pixelSize = lightCookieBytesPerPixel(*format);
    const std::uint64_t rowBytes = static_cast<std::uint64_t>(image.width) * pixelSize;
    const std::uint64_t required = rowBytes * image.height;
    if (pixelSize == 0 || rowBytes > UINT32_MAX || required > image.pixels.size()) {
        return std::nullopt;
    }
    LightCookieImage result;
    result.width = image.width;
    result.height = image.height;
    result.rowPitch = static_cast<std::uint32_t>(rowBytes);
    result.format = *format;
    result.pixels = std::span<const std::byte>(
        reinterpret_cast<const std::byte*>(image.pixels.data()), image.pixels.size());
    return result;
}

const LightIesProfile* RenderAssetRegistry::lightIes(AssetGuid guid) const noexcept {
    const auto found = impl_->iesProfiles.find(guid);
    return found != impl_->iesProfiles.end() ? &found->second : nullptr;
}

std::optional<std::uint32_t> RenderAssetRegistry::resolveMeshView(const std::uint32_t meshIndex,
                                                                  const std::uint32_t materialIndex,
                                                                  const std::int32_t submeshIndex,
                                                                  std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (meshIndex >= impl_->scene.meshes.size()) {
        fail(error, "mesh view references an unknown mesh");
        return std::nullopt;
    }
    if (materialIndex >= impl_->scene.materials.size()) {
        fail(error, "mesh view references an unknown material");
        return std::nullopt;
    }
    if (submeshIndex < 0) {
        fail(error, "mesh view submesh index is negative");
        return std::nullopt;
    }

    const hbg::asset::Mesh& source = impl_->scene.meshes[meshIndex];
    const std::uint32_t submesh = static_cast<std::uint32_t>(submeshIndex);
    if (!source.submeshes.empty() && submesh >= source.submeshes.size()) {
        fail(error, "mesh view submesh index is out of range");
        return std::nullopt;
    }
    if (source.indices.empty()) {
        fail(error, "mesh view source has no indices");
        return std::nullopt;
    }
    if (submesh == 0 && !source.submeshes.empty() &&
        source.submeshes.front().materialIndex == static_cast<std::int32_t>(materialIndex)) {
        return meshIndex;
    }

    const auto key = std::make_tuple(meshIndex, materialIndex, submeshIndex);
    const auto existing = impl_->meshViews.find(key);
    if (existing != impl_->meshViews.end()) {
        return existing->second;
    }

    hbg::asset::Mesh view = source;
    view.name = source.name + ".view";
    view.submeshes.clear();
    if (source.submeshes.empty()) {
        hbg::asset::SubMesh selected;
        selected.indexCount = static_cast<std::uint32_t>(source.indices.size());
        selected.materialIndex = static_cast<std::int32_t>(materialIndex);
        selected.bounds = source.bounds;
        view.submeshes.push_back(selected);
    } else {
        hbg::asset::SubMesh selected = source.submeshes[submesh];
        selected.materialIndex = static_cast<std::int32_t>(materialIndex);
        view.submeshes.push_back(selected);
    }

    const std::uint32_t viewIndex = static_cast<std::uint32_t>(impl_->scene.meshes.size());
    impl_->scene.meshes.push_back(std::move(view));
    impl_->scene.meshIds.push_back(impl_->nextMeshId++);
    impl_->meshViews.emplace(key, viewIndex);
    impl_->scene.assetRevision = ++impl_->revision;
    return viewIndex;
}

std::optional<std::uint32_t>
RenderAssetRegistry::resolveMeshView(const std::uint32_t meshIndex,
                                     const std::span<const std::uint32_t> materialIndices,
                                     std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (meshIndex >= impl_->scene.meshes.size()) {
        fail(error, "mesh view references an unknown mesh");
        return std::nullopt;
    }

    const hbg::asset::Mesh& source = impl_->scene.meshes[meshIndex];
    if (source.indices.empty()) {
        fail(error, "mesh view source has no indices");
        return std::nullopt;
    }
    if (source.submeshes.empty() ? materialIndices.size() > 1
                                 : materialIndices.size() > source.submeshes.size()) {
        fail(error, "mesh view has more materials than submeshes");
        return std::nullopt;
    }
    for (const std::uint32_t materialIndex : materialIndices) {
        if (materialIndex >= impl_->scene.materials.size()) {
            fail(error, "mesh view references an unknown material");
            return std::nullopt;
        }
    }

    if (source.submeshes.empty()) {
        if (materialIndices.empty()) {
            fail(error, "mesh view requires a material");
            return std::nullopt;
        }
    } else {
        if (materialIndices.empty()) {
            return meshIndex;
        }
        bool matchesSource = true;
        for (std::size_t index = 0; index < source.submeshes.size(); ++index) {
            const std::uint32_t materialIndex =
                index < materialIndices.size()
                    ? materialIndices[index]
                    : static_cast<std::uint32_t>(source.submeshes[index].materialIndex);
            if (materialIndex !=
                static_cast<std::uint32_t>(source.submeshes[index].materialIndex)) {
                matchesSource = false;
                break;
            }
        }
        if (matchesSource) {
            return meshIndex;
        }
    }

    const auto key = std::make_pair(
        meshIndex, std::vector<std::uint32_t>(materialIndices.begin(), materialIndices.end()));
    const auto existing = impl_->submeshMeshViews.find(key);
    if (existing != impl_->submeshMeshViews.end()) {
        return existing->second;
    }

    hbg::asset::Mesh view = source;
    view.name = source.name + ".submeshes";
    view.submeshes.clear();
    if (source.submeshes.empty()) {
        hbg::asset::SubMesh selected;
        selected.indexCount = static_cast<std::uint32_t>(source.indices.size());
        selected.materialIndex = static_cast<std::int32_t>(materialIndices.front());
        selected.bounds = source.bounds;
        view.submeshes.push_back(selected);
    } else {
        view.submeshes.reserve(source.submeshes.size());
        for (std::size_t index = 0; index < source.submeshes.size(); ++index) {
            hbg::asset::SubMesh selected = source.submeshes[index];
            if (index < materialIndices.size()) {
                selected.materialIndex = static_cast<std::int32_t>(materialIndices[index]);
            }
            view.submeshes.push_back(selected);
        }
    }

    const std::uint32_t viewIndex = static_cast<std::uint32_t>(impl_->scene.meshes.size());
    impl_->scene.meshes.push_back(std::move(view));
    impl_->scene.meshIds.push_back(impl_->nextMeshId++);
    impl_->submeshMeshViews.emplace(std::move(key), viewIndex);
    impl_->scene.assetRevision = ++impl_->revision;
    return viewIndex;
}

std::uint64_t RenderAssetRegistry::revision() const noexcept { return impl_->revision; }

hbg::render::RenderScene* RenderAssetRegistry::scene() noexcept { return &impl_->scene; }

const hbg::render::RenderScene* RenderAssetRegistry::scene() const noexcept {
    return &impl_->scene;
}

#else

bool RenderAssetRegistry::addMesh(AssetService&, AssetHandle, std::span<const AssetGuid>,
                                  std::string* error) {
    return fail(error, "hbg renderer is unavailable");
}

bool RenderAssetRegistry::addTexture(AssetService&, AssetHandle, std::string* error) {
    return fail(error, "hbg renderer is unavailable");
}

bool RenderAssetRegistry::addIesProfile(AssetService&, AssetHandle, std::string* error) {
    return fail(error, "hbg renderer is unavailable");
}

bool RenderAssetRegistry::addMaterial(AssetService&, AssetHandle, std::string* error) {
    return fail(error, "hbg renderer is unavailable");
}

bool RenderAssetRegistry::addMaterialAsync(AssetService&, AssetHandle, int, std::string* error) {
    return fail(error, "hbg renderer is unavailable");
}

bool RenderAssetRegistry::update(std::string*) { return true; }

bool RenderAssetRegistry::ensurePlaceholders(std::string* error) {
    return fail(error, "hbg renderer is unavailable");
}

void RenderAssetRegistry::clear() {}

std::size_t RenderAssetRegistry::pendingCount() const noexcept { return 0; }

std::size_t RenderAssetRegistry::meshCount() const noexcept { return 0; }
std::size_t RenderAssetRegistry::materialCount() const noexcept { return 0; }
std::size_t RenderAssetRegistry::imageCount() const noexcept { return 0; }
std::uint64_t RenderAssetRegistry::meshId(AssetGuid) const noexcept { return 0; }
std::uint64_t RenderAssetRegistry::materialId(AssetGuid) const noexcept { return 0; }
std::uint64_t RenderAssetRegistry::imageId(AssetGuid) const noexcept { return 0; }
std::optional<std::uint32_t> RenderAssetRegistry::meshIndex(AssetGuid) const noexcept {
    return std::nullopt;
}
std::optional<std::uint32_t> RenderAssetRegistry::materialIndex(AssetGuid) const noexcept {
    return std::nullopt;
}
std::optional<std::uint32_t> RenderAssetRegistry::imageIndex(AssetGuid) const noexcept {
    return std::nullopt;
}
std::optional<LightCookieImage> RenderAssetRegistry::lightCookie(AssetGuid) const noexcept {
    return std::nullopt;
}
const LightIesProfile* RenderAssetRegistry::lightIes(AssetGuid) const noexcept { return nullptr; }
std::optional<std::uint32_t> RenderAssetRegistry::resolveMeshView(std::uint32_t, std::uint32_t,
                                                                  std::int32_t, std::string*) {
    return std::nullopt;
}
std::optional<std::uint32_t>
RenderAssetRegistry::resolveMeshView(std::uint32_t, std::span<const std::uint32_t>, std::string*) {
    return std::nullopt;
}
std::uint64_t RenderAssetRegistry::revision() const noexcept { return 0; }
hbg::render::RenderScene* RenderAssetRegistry::scene() noexcept { return nullptr; }
const hbg::render::RenderScene* RenderAssetRegistry::scene() const noexcept { return nullptr; }

#endif

} // namespace hbn::asset
