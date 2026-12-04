#include <hbn/asset/render_assets.hpp>
#include <hbn/core/log.hpp>
#include <hbn/core/profile.hpp>

#include <tracy/Tracy.hpp>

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

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
#include <asset/material.h>
#include <asset/mesh.h>
#include <asset/texture_loader.h>
#include <render/scene/render_scene.h>
#endif
#if defined(HBN_HAS_PARCEL) && (defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
#include <parcel/assets/ies_profile_asset.hpp>
#include <parcel/assets/material_asset.hpp>
#include <parcel/assets/mesh_asset.hpp>
#include <parcel/assets/sprite_asset.hpp>
#include <parcel/assets/texture_asset.hpp>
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

#if defined(HBN_HAS_PARCEL) && (defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))

using parcel::assets::IesProfileAsset;
using parcel::assets::MaterialAsset;
using parcel::assets::MeshAsset;
using parcel::assets::SpriteAsset;
using parcel::assets::SpriteSecondaryTexture;
using parcel::assets::TextureAsset;

constexpr std::size_t kMaxMeshMorphTargets = 8;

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

struct MaterializedTextureMip {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> pixels;
};

struct MaterializedTexture {
    hbg::gfx::TextureFormat format = hbg::gfx::TextureFormat::RGBA8;
    std::vector<MaterializedTextureMip> mips;
};

bool materializeTextureMip(const parcel::assets::TextureMip& source,
                           const parcel::assets::TextureFormat format,
                           MaterializedTextureMip& destination, std::string* error) {
    if (source.width == 0 || source.height == 0 ||
        source.width > std::numeric_limits<std::uint16_t>::max() ||
        source.height > std::numeric_limits<std::uint16_t>::max()) {
        return fail(error, "texture dimensions are invalid");
    }

    const std::size_t block = blockBytes(format);
    const std::size_t pixel = bytesPerPixel(format);
    if (block == 0 && pixel == 0) {
        return fail(error, "texture format is not supported");
    }

    const std::size_t rowBytes = block != 0
                                     ? ((static_cast<std::size_t>(source.width) + 3) / 4) * block
                                     : static_cast<std::size_t>(source.width) * pixel;
    const std::size_t rowCount = block != 0 ? (static_cast<std::size_t>(source.height) + 3) / 4
                                            : static_cast<std::size_t>(source.height);
    const std::size_t rowPitch = source.row_pitch == 0 ? rowBytes : source.row_pitch;
    if (rowPitch < rowBytes || rowCount > std::numeric_limits<std::size_t>::max() / rowBytes ||
        source.data.size() < rowPitch * rowCount) {
        return fail(error, "texture mip data is truncated");
    }

    destination.width = source.width;
    destination.height = source.height;
    destination.pixels.resize(rowBytes * rowCount);
    for (std::size_t row = 0; row < rowCount; ++row) {
        std::memcpy(destination.pixels.data() + row * rowBytes, source.data.data() + row * rowPitch,
                    rowBytes);
    }
    return true;
}

bool materializeTexture(const TextureAsset& source, MaterializedTexture& destination,
                        std::string* error) {
    if (source.mips.empty()) {
        return fail(error, "texture has no mip levels");
    }
    if (source.mip_count != 0 && source.mip_count != source.mips.size()) {
        return fail(error, "texture mip count does not match mip array");
    }

    destination.format = toHbg(source.format);
    destination.mips.clear();
    destination.mips.reserve(source.mips.size());
    for (const parcel::assets::TextureMip& mip : source.mips) {
        MaterializedTextureMip materialized;
        if (!materializeTextureMip(mip, source.format, materialized, error)) {
            return false;
        }
        if (!destination.mips.empty() && (materialized.width > destination.mips.back().width ||
                                          materialized.height > destination.mips.back().height)) {
            return fail(error, "texture mip dimensions must not grow");
        }
        destination.mips.push_back(std::move(materialized));
    }
    return true;
}

bool generateRgba8Mips(const std::uint32_t width, const std::uint32_t height,
                       const std::span<const std::uint8_t> pixels,
                       std::vector<MaterializedTextureMip>& mips, std::string* error) {
    const std::size_t expected = static_cast<std::size_t>(width) * height * 4;
    if (width == 0 || height == 0 || pixels.size() != expected) {
        return fail(error, "procedural image mip source is invalid");
    }

    mips.clear();
    MaterializedTextureMip base;
    base.width = width;
    base.height = height;
    base.pixels.assign(pixels.begin(), pixels.end());
    mips.push_back(std::move(base));

    while (mips.back().width > 1 || mips.back().height > 1) {
        const MaterializedTextureMip& source = mips.back();
        MaterializedTextureMip next;
        next.width = std::max(1u, source.width / 2);
        next.height = std::max(1u, source.height / 2);
        next.pixels.resize(static_cast<std::size_t>(next.width) * next.height * 4);

        for (std::uint32_t y = 0; y < next.height; ++y) {
            for (std::uint32_t x = 0; x < next.width; ++x) {
                std::uint32_t sums[4]{};
                std::uint32_t samples = 0;
                for (std::uint32_t dy = 0; dy < 2; ++dy) {
                    const std::uint32_t sourceY = std::min(source.height - 1, y * 2 + dy);
                    for (std::uint32_t dx = 0; dx < 2; ++dx) {
                        const std::uint32_t sourceX = std::min(source.width - 1, x * 2 + dx);
                        const std::size_t offset =
                            (static_cast<std::size_t>(sourceY) * source.width + sourceX) * 4;
                        for (std::size_t channel = 0; channel < 4; ++channel) {
                            sums[channel] += source.pixels[offset + channel];
                        }
                        ++samples;
                    }
                }
                const std::size_t offset = (static_cast<std::size_t>(y) * next.width + x) * 4;
                for (std::size_t channel = 0; channel < 4; ++channel) {
                    next.pixels[offset + channel] =
                        static_cast<std::uint8_t>(sums[channel] / samples);
                }
            }
        }
        mips.push_back(std::move(next));
    }
    return true;
}

hbg::asset::ImageAsset makeImage(std::string_view name, const MaterializedTexture& texture,
                                 const std::uint32_t mip) {
    hbg::asset::ImageAsset image;
    image.name = std::string(name);
    image.format = texture.format;
    if (mip < texture.mips.size()) {
        image.width = texture.mips[mip].width;
        image.height = texture.mips[mip].height;
        image.pixels = texture.mips[mip].pixels;
    }
    return image;
}

void applyImageMip(const MaterializedTexture& texture, const std::uint32_t mip,
                   hbg::asset::ImageAsset& image) {
    if (mip >= texture.mips.size()) {
        return;
    }
    image.width = texture.mips[mip].width;
    image.height = texture.mips[mip].height;
    image.format = texture.format;
    image.pixels = texture.mips[mip].pixels;
}

bool registerTextureResidency(TextureResidencyService& residency, const AssetGuid guid,
                              const TextureUsage usage, const MaterializedTexture& texture,
                              std::string* error) {
    TextureResidencyDesc desc;
    desc.guid = guid;
    desc.usage = usage;
    desc.width = texture.mips.empty() ? 0 : texture.mips.front().width;
    desc.height = texture.mips.empty() ? 0 : texture.mips.front().height;
    desc.mipBytes.reserve(texture.mips.size());
    for (const MaterializedTextureMip& mip : texture.mips) {
        desc.mipBytes.push_back(mip.pixels.size());
    }
    return residency.registerTexture(desc, error);
}

SpriteView makeSpriteView(const SpriteAsset& source, const AssetGuid sprite,
                          const AssetGuid texture, const hbg::asset::ImageAsset& image,
                          const std::uint32_t imageIndex) {
    SpriteView view;
    view.sprite = sprite;
    view.texture = texture;
    view.rect = Vec4{source.rect.x, source.rect.y, source.rect.z, source.rect.w};
    if (view.rect.z <= 0.0f || view.rect.w <= 0.0f) {
        view.rect =
            Vec4{0.0f, 0.0f, static_cast<float>(image.width), static_cast<float>(image.height)};
    }
    view.pivot = Vec2{source.pivot.x, source.pivot.y};
    view.pixelsPerUnit = source.pixels_per_unit;
    view.border = Vec4{source.border.x, source.border.y, source.border.z, source.border.w};
    view.outline.reserve(source.outline.size());
    for (const parcel::Vec2& point : source.outline) {
        view.outline.push_back(Vec2{point.x, point.y});
    }
    view.physicsShape.reserve(source.physics_shape.size());
    for (const parcel::Vec2& point : source.physics_shape) {
        view.physicsShape.push_back(Vec2{point.x, point.y});
    }
    view.physicsShapes.reserve(source.physics_shapes.size());
    for (const std::vector<parcel::Vec2>& sourceShape : source.physics_shapes) {
        std::vector<Vec2> shape;
        shape.reserve(sourceShape.size());
        for (const parcel::Vec2& point : sourceShape) {
            shape.push_back(Vec2{point.x, point.y});
        }
        view.physicsShapes.push_back(std::move(shape));
    }
    view.secondaryTextures.reserve(source.secondary_textures.size());
    for (const SpriteSecondaryTexture& secondarySource : source.secondary_textures) {
        SpriteSecondaryTextureView secondary;
        secondary.name = secondarySource.name;
        secondary.texture = toEngineGuid(secondarySource.texture);
        view.secondaryTextures.push_back(std::move(secondary));
    }
    view.bones.reserve(source.bones.size());
    for (const parcel::assets::SpriteBone& boneSource : source.bones) {
        SpriteBoneView bone;
        bone.id = boneSource.id;
        bone.name = boneSource.name;
        bone.parentId = boneSource.parent;
        bone.position = Vec2{boneSource.position.x, boneSource.position.y};
        bone.rotation = boneSource.rotation;
        bone.length = boneSource.length;
        view.bones.push_back(std::move(bone));
    }
    view.skin.columns = source.skin.columns;
    view.skin.rows = source.skin.rows;
    view.skin.vertices.reserve(source.skin.vertices.size());
    for (const parcel::assets::SpriteSkinVertex& vertexSource : source.skin.vertices) {
        SpriteSkinVertexView vertex;
        vertex.count = std::min<std::uint8_t>(vertexSource.count,
                                              static_cast<std::uint8_t>(kMaxSpriteSkinInfluences));
        for (std::uint8_t index = 0; index < vertex.count; ++index) {
            vertex.influences[index] = SpriteSkinWeightView{vertexSource.influences[index].bone,
                                                            vertexSource.influences[index].weight};
        }
        view.skin.vertices.push_back(vertex);
    }
    view.textureWidth = image.width;
    view.textureHeight = image.height;
    view.imageIndex = imageIndex;
    view.valid = image.width != 0 && image.height != 0;
    return view;
}

bool isAlphaSecondaryTexture(std::string_view name) { return name == "_AlphaTex"; }

std::size_t
resolveSecondaryImages(SpriteView& view,
                       const std::unordered_map<AssetGuid, std::uint32_t, GuidHash>& images,
                       const std::vector<hbg::asset::ImageAsset>& sceneImages) {
    std::stable_sort(
        view.secondaryTextures.begin(), view.secondaryTextures.end(),
        [](const SpriteSecondaryTextureView& lhs, const SpriteSecondaryTextureView& rhs) {
            const bool lhsAlpha = isAlphaSecondaryTexture(lhs.name);
            const bool rhsAlpha = isAlphaSecondaryTexture(rhs.name);
            if (lhsAlpha != rhsAlpha) {
                return lhsAlpha;
            }
            return lhs.name < rhs.name;
        });

    std::uint8_t nextSlot = 1;
    bool alphaSlotUsed = false;
    std::size_t dropped = 0;
    for (SpriteSecondaryTextureView& secondary : view.secondaryTextures) {
        secondary.slot = kNoSpriteSecondarySlot;
        secondary.valid = false;
        const auto found = images.find(secondary.texture);
        if (found == images.end() || found->second >= sceneImages.size()) {
            continue;
        }
        secondary.imageIndex = found->second;
        secondary.valid = true;
        if (isAlphaSecondaryTexture(secondary.name)) {
            if (!alphaSlotUsed) {
                secondary.slot = 0;
                alphaSlotUsed = true;
            } else {
                secondary.valid = false;
                ++dropped;
            }
            continue;
        }
        if (nextSlot < kMaxSpriteSecondarySlots) {
            secondary.slot = nextSlot++;
        } else {
            secondary.valid = false;
            ++dropped;
        }
    }
    return dropped;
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

#if defined(HBN_HAS_HBG)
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
#elif defined(HBN_HAS_HDRP)
    if (!source.skin_vertices.empty()) {
        if (source.skin_vertices.size() != source.vertices.size()) {
            return fail(error, "mesh skin vertex count does not match vertex count");
        }
        destination.skinVertices.resize(source.vertices.size());
        destination.skinInfluences.clear();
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
            const std::uint32_t first =
                static_cast<std::uint32_t>(destination.skinInfluences.size());
            std::uint32_t count = 0;
            for (std::size_t influence = 0; influence < 4; ++influence) {
                const float weight = weights[influence] * inverse;
                if (weight <= 0.0f) {
                    continue;
                }
                if (skin.joints[influence] > std::numeric_limits<std::uint16_t>::max()) {
                    return fail(error, "mesh skin joint index is out of range");
                }
                destination.skinInfluences.push_back(hbg::asset::SkinInfluence{
                    static_cast<std::uint16_t>(skin.joints[influence]), weight});
                ++count;
            }
            destination.skinVertices[index] = {first, count};
        }
    }
#endif

    if (source.morph_targets.size() > kMaxMeshMorphTargets) {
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
#if defined(HBN_HAS_HBG)
            target.tangentDeltas.push_back(hbg::Vec3(delta.x, delta.y, delta.z));
#else
            target.tangentDeltas.push_back(hbg::Vec4(delta.x, delta.y, delta.z, 0.0f));
#endif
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
    TextureResidencyService residency;
    std::function<AssetGuid(AssetGuid)> variantResolver;
    std::uint64_t revision = 1;

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
#if defined(HBN_HAS_PARCEL)
    struct PendingMaterial {
        AssetService* service = nullptr;
        AssetHandle material;
        std::vector<AssetHandle> textures;
    };

    struct PendingSprite {
        AssetService* service = nullptr;
        AssetHandle sprite;
        std::vector<AssetHandle> textures;
    };

    std::unordered_set<AssetGuid, GuidHash> warnedSecondarySprites;
#endif

    hbg::render::RenderScene scene;
    std::unordered_map<AssetGuid, std::uint32_t, GuidHash> meshIndices;
    std::unordered_map<AssetGuid, std::uint32_t, GuidHash> materialIndices;
    std::unordered_map<AssetGuid, std::uint32_t, GuidHash> imageIndices;
    std::unordered_map<AssetGuid, std::uint64_t, GuidHash> meshIds;
    std::unordered_map<AssetGuid, std::uint64_t, GuidHash> materialIds;
    std::unordered_map<AssetGuid, std::uint64_t, GuidHash> imageIds;
#if defined(HBN_HAS_PARCEL)
    std::unordered_map<AssetGuid, MaterializedTexture, GuidHash> textureMips;
    std::unordered_map<AssetGuid, LightIesProfile, GuidHash> iesProfiles;
#endif
    std::map<std::tuple<std::uint32_t, std::uint32_t, std::int32_t>, std::uint32_t> meshViews;
    std::map<std::pair<std::uint32_t, std::vector<std::uint32_t>>, std::uint32_t> submeshMeshViews;
    std::vector<AssetGuid> deferredMeshRemovals;
#if defined(HBN_HAS_PARCEL)
    std::vector<PendingMaterial> pendingMaterials;
    std::vector<PendingSprite> pendingSprites;
    std::unordered_map<AssetGuid, SpriteView, GuidHash> sprites;
#endif
    std::uint64_t nextMeshId = 1;
    std::uint64_t nextMaterialId = 1;
    std::uint64_t nextImageId = 1;
#if defined(HBN_HAS_PARCEL)
    bool placeholders = false;
#endif
#endif
};

RenderAssetRegistry::RenderAssetRegistry() : impl_(std::make_unique<Impl>()) {}

RenderAssetRegistry::~RenderAssetRegistry() = default;

void RenderAssetRegistry::setVariantResolver(std::function<AssetGuid(AssetGuid)> resolver) {
    impl_->variantResolver = std::move(resolver);
}

AssetGuid RenderAssetRegistry::resolveGuid(const AssetGuid logical) const noexcept {
    if (!logical.valid() || !impl_->variantResolver) {
        return logical;
    }
    const AssetGuid resolved = impl_->variantResolver(logical);
    return resolved.valid() ? resolved : logical;
}

void RenderAssetRegistry::bumpRevision() noexcept {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    impl_->scene.assetRevision = ++impl_->revision;
#else
    ++impl_->revision;
#endif
}

bool RenderAssetRegistry::removeMesh(const AssetGuid physical, std::string* error) {
    return removeProceduralMesh(physical, error);
}

#if defined(HBN_HAS_PARCEL) && (defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))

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
            const auto found =
                impl_->materialIndices.find(resolveGuid(submeshMaterials[submesh.materialIndex]));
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

    MaterializedTexture texture;
    if (!materializeTexture(*object, texture, error)) {
        return false;
    }
    if (!registerTextureResidency(impl_->residency, handle.guid, TextureUsage::Generic, texture,
                                  error)) {
        return false;
    }
    hbg::asset::ImageAsset image = makeImage(handle.guid.toHex(), texture, 0);
    impl_->textureMips.emplace(handle.guid, std::move(texture));
    const std::uint32_t index = static_cast<std::uint32_t>(impl_->scene.images.size());
    const std::uint64_t id = impl_->nextImageId++;
    impl_->scene.images.push_back(std::move(image));
    impl_->scene.imageRevisions.push_back(1);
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

bool RenderAssetRegistry::addSpriteAsync(AssetService& service, AssetHandle handle, int priority,
                                         std::string* error) {
    if (!handle.valid() || service.assetKind(handle) != AssetKind::Sprite) {
        return fail(error, "asset handle is not a sprite");
    }
    const auto* object = static_cast<const SpriteAsset*>(service.readyAsset(handle));
    if (object == nullptr) {
        return fail(error, "sprite asset is not ready");
    }
    if (impl_->sprites.contains(handle.guid)) {
        return true;
    }
    for (const Impl::PendingSprite& pending : impl_->pendingSprites) {
        if (pending.sprite.guid == handle.guid) {
            return true;
        }
    }

    const auto warnSecondary = [&](std::string_view reason) {
        if (impl_->warnedSecondarySprites.insert(handle.guid).second) {
            HBN_LOG_WARN("asset") << "sprite " << handle.guid.toHex()
                                  << " secondary texture skipped: " << reason;
        }
    };

    const AssetGuid textureGuid = toEngineGuid(object->texture);
    if (!textureGuid.valid()) {
        return fail(error, "sprite asset has no texture");
    }

    std::vector<AssetHandle> textures;
    textures.reserve(object->secondary_textures.size() + 1U);
    if (!impl_->imageIndices.contains(textureGuid)) {
        const std::optional<AssetInfo> info = service.findByGuid(textureGuid);
        if (!info) {
            return fail(error, "sprite texture is not in the manifest");
        }
        const AssetHandle texture = service.load(info->address, AssetKind::Texture, priority);
        if (!texture.valid()) {
            return fail(error, "sprite texture could not be loaded");
        }
        textures.push_back(texture);
    }

    std::unordered_set<AssetGuid, GuidHash> requestedSecondaries;
    for (const SpriteSecondaryTexture& secondary : object->secondary_textures) {
        const AssetGuid guid = toEngineGuid(secondary.texture);
        if (!guid.valid() || guid == textureGuid) {
            continue;
        }
        if (!requestedSecondaries.insert(guid).second || impl_->imageIndices.contains(guid)) {
            continue;
        }
        const std::optional<AssetInfo> info = service.findByGuid(guid);
        if (!info) {
            warnSecondary("not in the manifest");
            continue;
        }
        const AssetHandle texture = service.load(info->address, AssetKind::Texture, priority);
        if (!texture.valid()) {
            warnSecondary("could not be loaded");
            continue;
        }
        textures.push_back(texture);
    }

    const bool mainImageReady = impl_->imageIndices.contains(textureGuid);
    if (mainImageReady && textures.empty()) {
        const auto image = impl_->imageIndices.find(textureGuid);
        if (image == impl_->imageIndices.end() || image->second >= impl_->scene.images.size()) {
            return fail(error, "sprite texture was not registered");
        }
        SpriteView view = makeSpriteView(*object, handle.guid, textureGuid,
                                         impl_->scene.images[image->second], image->second);
        if (!view.valid) {
            return fail(error, "sprite texture has invalid dimensions");
        }
        const std::size_t dropped =
            resolveSecondaryImages(view, impl_->imageIndices, impl_->scene.images);
        if (dropped != 0U) {
            warnSecondary("too many registered secondary textures");
        }
        impl_->sprites.emplace(handle.guid, std::move(view));
        return true;
    }

    impl_->pendingSprites.push_back(Impl::PendingSprite{&service, handle, std::move(textures)});
    return true;
}

bool RenderAssetRegistry::reloadTexture(AssetService& service, const AssetHandle handle,
                                        std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (!handle.valid() || service.assetKind(handle) != AssetKind::Texture) {
        return fail(error, "asset handle is not a texture");
    }
    const auto* object = static_cast<const TextureAsset*>(service.readyAsset(handle));
    if (object == nullptr) {
        return fail(error, "texture asset is not ready");
    }
    const auto found = impl_->imageIndices.find(handle.guid);
    if (found == impl_->imageIndices.end() || found->second >= impl_->scene.images.size()) {
        return fail(error, "texture is not registered");
    }

    MaterializedTexture texture;
    if (!materializeTexture(*object, texture, error)) {
        return false;
    }
    TextureUsage usage = TextureUsage::Generic;
    if (const auto previous = impl_->residency.info(handle.guid)) {
        usage = previous->usage;
    }
    if (!registerTextureResidency(impl_->residency, handle.guid, usage, texture, error)) {
        return false;
    }

    const auto resident = impl_->residency.info(handle.guid);
    const std::uint32_t mip = resident ? resident->residentMip : 0U;
    hbg::asset::ImageAsset image = makeImage(handle.guid.toHex(), texture, mip);
    impl_->textureMips.insert_or_assign(handle.guid, std::move(texture));
    impl_->scene.images[found->second] = std::move(image);
    impl_->scene.imageRevisions.resize(impl_->scene.images.size(), 1);
    ++impl_->scene.imageRevisions[found->second];
    impl_->scene.assetRevision = ++impl_->revision;
    return true;
}

bool RenderAssetRegistry::reloadMaterial(AssetService& service, const AssetHandle handle,
                                         std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (!handle.valid() || service.assetKind(handle) != AssetKind::Material) {
        return fail(error, "asset handle is not a material");
    }
    const auto* object = static_cast<const MaterialAsset*>(service.readyAsset(handle));
    if (object == nullptr) {
        return fail(error, "material asset is not ready");
    }
    const auto found = impl_->materialIndices.find(handle.guid);
    if (found == impl_->materialIndices.end() || found->second >= impl_->scene.materials.size()) {
        return fail(error, "material is not registered");
    }

    hbg::asset::Material material;
    if (!materializeMaterial(*object, impl_->imageIndices, material, error)) {
        return false;
    }
    impl_->scene.materials[found->second] = std::move(material);
    impl_->scene.assetRevision = ++impl_->revision;
    return true;
}

bool RenderAssetRegistry::reloadSprite(AssetService& service, const AssetHandle handle,
                                       std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (!handle.valid() || service.assetKind(handle) != AssetKind::Sprite) {
        return fail(error, "asset handle is not a sprite");
    }
    const auto* object = static_cast<const SpriteAsset*>(service.readyAsset(handle));
    if (object == nullptr) {
        return fail(error, "sprite asset is not ready");
    }
    const auto found = impl_->sprites.find(handle.guid);
    if (found == impl_->sprites.end()) {
        return fail(error, "sprite is not registered");
    }

    const AssetGuid textureGuid = toEngineGuid(object->texture);
    const auto image = impl_->imageIndices.find(textureGuid);
    if (!textureGuid.valid() || image == impl_->imageIndices.end() ||
        image->second >= impl_->scene.images.size()) {
        return fail(error, "sprite texture is not registered");
    }
    SpriteView view = makeSpriteView(*object, handle.guid, textureGuid,
                                     impl_->scene.images[image->second], image->second);
    if (!view.valid) {
        return fail(error, "sprite texture has invalid dimensions");
    }
    (void)resolveSecondaryImages(view, impl_->imageIndices, impl_->scene.images);
    found->second = std::move(view);
    ++impl_->revision;
    return true;
}

bool RenderAssetRegistry::update(std::string* error) {
    ZoneNamedN(hbnRenderAssetsZone, "RenderAssetRegistry::update", hbn::profile::tracyEnabled());
    processDeferredMeshRemovals();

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

    for (auto pending = impl_->pendingSprites.begin(); pending != impl_->pendingSprites.end();) {
        if (pending->service == nullptr || !pending->sprite.valid()) {
            if (pending->service != nullptr) {
                releaseHandles(*pending->service, pending->textures);
            }
            pending = impl_->pendingSprites.erase(pending);
            success = false;
            if (error != nullptr) {
                *error = "pending sprite is invalid";
            }
            continue;
        }
        AssetService& service = *pending->service;
        const auto* sprite = static_cast<const SpriteAsset*>(service.readyAsset(pending->sprite));
        if (sprite == nullptr) {
            releaseHandles(service, pending->textures);
            pending = impl_->pendingSprites.erase(pending);
            success = false;
            if (error != nullptr) {
                *error = "sprite asset is no longer ready";
            }
            continue;
        }

        const auto warnSecondary = [&](std::string_view reason) {
            if (impl_->warnedSecondarySprites.insert(pending->sprite.guid).second) {
                HBN_LOG_WARN("asset") << "sprite " << pending->sprite.guid.toHex()
                                      << " secondary texture skipped: " << reason;
            }
        };
        const AssetGuid textureGuid = toEngineGuid(sprite->texture);
        bool ready = true;
        bool mainFailed = false;
        for (auto texture = pending->textures.begin(); texture != pending->textures.end();) {
            const AssetState state = service.state(*texture);
            if (state == AssetState::Failed || state == AssetState::Invalid) {
                if (texture->guid == textureGuid) {
                    mainFailed = true;
                } else {
                    warnSecondary("texture failed to load");
                }
                service.release(*texture);
                texture = pending->textures.erase(texture);
                continue;
            }
            ready = ready && state == AssetState::Ready;
            ++texture;
        }
        if (mainFailed) {
            releaseHandles(service, pending->textures);
            pending = impl_->pendingSprites.erase(pending);
            success = false;
            if (error != nullptr) {
                *error = "sprite texture failed to load";
            }
            continue;
        }
        if (!ready) {
            ++pending;
            continue;
        }

        std::string localError;
        bool materialized = true;
        for (auto texture = pending->textures.begin(); texture != pending->textures.end();) {
            if (!addTexture(service, *texture, &localError)) {
                if (texture->guid == textureGuid) {
                    materialized = false;
                    break;
                }
                warnSecondary("texture could not be registered");
                service.release(*texture);
                texture = pending->textures.erase(texture);
                continue;
            }
            ++texture;
        }
        if (materialized) {
            const auto image = impl_->imageIndices.find(textureGuid);
            if (image == impl_->imageIndices.end() || image->second >= impl_->scene.images.size()) {
                materialized = false;
                localError = "sprite texture was not registered";
            } else {
                SpriteView view = makeSpriteView(*sprite, pending->sprite.guid, textureGuid,
                                                 impl_->scene.images[image->second], image->second);
                if (!view.valid) {
                    materialized = false;
                    localError = "sprite texture has invalid dimensions";
                } else {
                    const std::size_t dropped =
                        resolveSecondaryImages(view, impl_->imageIndices, impl_->scene.images);
                    if (dropped != 0U) {
                        warnSecondary("too many registered secondary textures");
                    }
                    impl_->sprites.emplace(pending->sprite.guid, std::move(view));
                }
            }
        }
        releaseHandles(service, pending->textures);
        pending = impl_->pendingSprites.erase(pending);
        if (!materialized) {
            success = false;
            if (error != nullptr) {
                *error = std::move(localError);
            }
        }
    }
    std::string residencyError;
    if (!applyTextureResidency(&residencyError)) {
        success = false;
        if (error != nullptr) {
            *error = std::move(residencyError);
        }
    }
    return success;
}

bool RenderAssetRegistry::applyTextureResidency(std::string* error) {
    bool success = true;
    for (const TextureMipUpload& upload : impl_->residency.update()) {
        const auto texture = impl_->textureMips.find(upload.guid);
        const auto image = impl_->imageIndices.find(upload.guid);
        if (texture == impl_->textureMips.end() || image == impl_->imageIndices.end() ||
            image->second >= impl_->scene.images.size() ||
            upload.mip >= texture->second.mips.size()) {
            success = false;
            if (error != nullptr) {
                *error = "texture residency upload references an unknown image";
            }
            continue;
        }
        applyImageMip(texture->second, upload.mip, impl_->scene.images[image->second]);
        impl_->scene.imageRevisions.resize(impl_->scene.images.size(), 1);
        ++impl_->scene.imageRevisions[image->second];
        impl_->scene.assetRevision = ++impl_->revision;
    }
    if (success && error != nullptr) {
        error->clear();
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
    impl_->scene.imageRevisions.push_back(1);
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
    for (Impl::PendingSprite& pending : impl_->pendingSprites) {
        if (pending.service != nullptr) {
            releaseHandles(*pending.service, pending.textures);
        }
    }
    impl_->pendingSprites.clear();
    impl_->sprites.clear();
    impl_->scene = {};
    impl_->meshIndices.clear();
    impl_->materialIndices.clear();
    impl_->imageIndices.clear();
    impl_->meshIds.clear();
    impl_->materialIds.clear();
    impl_->imageIds.clear();
    impl_->textureMips.clear();
    impl_->residency.clear();
    impl_->iesProfiles.clear();
    impl_->meshViews.clear();
    impl_->submeshMeshViews.clear();
    impl_->deferredMeshRemovals.clear();
    impl_->warnedSecondarySprites.clear();
    impl_->nextMeshId = 1;
    impl_->nextMaterialId = 1;
    impl_->nextImageId = 1;
    impl_->placeholders = false;
    impl_->scene.assetRevision = ++impl_->revision;
}

std::size_t RenderAssetRegistry::pendingCount() const noexcept {
    return impl_->pendingMaterials.size() + impl_->pendingSprites.size();
}

bool RenderAssetRegistry::hasPending(const AssetGuid physical) const noexcept {
    for (const Impl::PendingMaterial& pending : impl_->pendingMaterials) {
        if (pending.material.guid == physical) {
            return true;
        }
    }
    for (const Impl::PendingSprite& pending : impl_->pendingSprites) {
        if (pending.sprite.guid == physical) {
            return true;
        }
    }
    return false;
}

bool RenderAssetRegistry::cancelPending(const AssetGuid physical) {
    for (auto pending = impl_->pendingMaterials.begin(); pending != impl_->pendingMaterials.end();
         ++pending) {
        if (pending->material.guid != physical) {
            continue;
        }
        if (pending->service != nullptr) {
            releaseHandles(*pending->service, pending->textures);
        }
        impl_->pendingMaterials.erase(pending);
        return true;
    }
    for (auto pending = impl_->pendingSprites.begin(); pending != impl_->pendingSprites.end();
         ++pending) {
        if (pending->sprite.guid != physical) {
            continue;
        }
        if (pending->service != nullptr) {
            releaseHandles(*pending->service, pending->textures);
        }
        impl_->pendingSprites.erase(pending);
        return true;
    }
    return false;
}

std::size_t RenderAssetRegistry::meshCount() const noexcept { return impl_->scene.meshes.size(); }

std::size_t RenderAssetRegistry::materialCount() const noexcept {
    return impl_->scene.materials.size();
}

std::size_t RenderAssetRegistry::imageCount() const noexcept { return impl_->scene.images.size(); }

std::uint64_t RenderAssetRegistry::meshId(AssetGuid guid) const noexcept {
    const auto found = impl_->meshIds.find(resolveGuid(guid));
    return found != impl_->meshIds.end() ? found->second : 0;
}

std::uint64_t RenderAssetRegistry::materialId(AssetGuid guid) const noexcept {
    const auto found = impl_->materialIds.find(resolveGuid(guid));
    return found != impl_->materialIds.end() ? found->second : 0;
}

std::uint64_t RenderAssetRegistry::imageId(AssetGuid guid) const noexcept {
    const auto found = impl_->imageIds.find(resolveGuid(guid));
    return found != impl_->imageIds.end() ? found->second : 0;
}

std::vector<AssetGuid> RenderAssetRegistry::materialTextures(const AssetGuid guid) const {
    std::vector<AssetGuid> result;
    const auto found = impl_->materialIndices.find(resolveGuid(guid));
    if (found == impl_->materialIndices.end() || found->second >= impl_->scene.materials.size()) {
        return result;
    }
    const auto add = [&](const hbg::asset::TextureRef& reference) {
        if (reference.imageIndex < 0) {
            return;
        }
        const auto imageIndex = static_cast<std::uint32_t>(reference.imageIndex);
        for (const auto& [imageGuid, index] : impl_->imageIndices) {
            if (index != imageIndex) {
                continue;
            }
            if (std::find(result.begin(), result.end(), imageGuid) == result.end()) {
                result.push_back(imageGuid);
            }
            return;
        }
    };
    const hbg::asset::Material& material = impl_->scene.materials[found->second];
    add(material.baseColorTexture);
    add(material.metallicRoughnessTexture);
    add(material.normalTexture);
    add(material.occlusionTexture);
    add(material.emissiveTexture);
    return result;
}

bool RenderAssetRegistry::setTextureUsage(const AssetGuid guid, const TextureUsage usage,
                                          std::string* error) {
    const AssetGuid physical = resolveGuid(guid);
    const auto texture = impl_->textureMips.find(physical);
    if (texture == impl_->textureMips.end() || texture->second.mips.empty()) {
        return fail(error, "texture is not registered");
    }
    const auto current = impl_->residency.info(physical);
    if (current && current->usage == usage) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    TextureResidencyDesc desc;
    desc.guid = physical;
    desc.usage = usage;
    if (current) {
        desc.cell = current->cell;
        desc.importance = current->importance;
    }
    desc.width = texture->second.mips.front().width;
    desc.height = texture->second.mips.front().height;
    desc.mipBytes.reserve(texture->second.mips.size());
    for (const MaterializedTextureMip& mip : texture->second.mips) {
        desc.mipBytes.push_back(mip.pixels.size());
    }
    return impl_->residency.registerTexture(desc, error);
}

std::optional<std::uint32_t> RenderAssetRegistry::meshIndex(AssetGuid guid) const noexcept {
    const auto found = impl_->meshIndices.find(resolveGuid(guid));
    if (found == impl_->meshIndices.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::optional<std::uint32_t> RenderAssetRegistry::materialIndex(AssetGuid guid) const noexcept {
    const auto found = impl_->materialIndices.find(resolveGuid(guid));
    if (found == impl_->materialIndices.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::optional<std::uint32_t> RenderAssetRegistry::imageIndex(AssetGuid guid) const noexcept {
    const auto found = impl_->imageIndices.find(resolveGuid(guid));
    if (found == impl_->imageIndices.end()) {
        return std::nullopt;
    }
    return found->second;
}

const SpriteView* RenderAssetRegistry::sprite(AssetGuid guid) const noexcept {
    const auto found = impl_->sprites.find(resolveGuid(guid));
    return found != impl_->sprites.end() ? &found->second : nullptr;
}

std::optional<LightCookieImage> RenderAssetRegistry::lightCookie(AssetGuid guid) const noexcept {
    const auto found = impl_->imageIndices.find(resolveGuid(guid));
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
    const auto found = impl_->iesProfiles.find(resolveGuid(guid));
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
#if defined(HBN_HAS_HBG)
    impl_->scene.meshIds.push_back(impl_->nextMeshId++);
#else
    ++impl_->nextMeshId;
#endif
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
#if defined(HBN_HAS_HBG)
    impl_->scene.meshIds.push_back(impl_->nextMeshId++);
#else
    ++impl_->nextMeshId;
#endif
    impl_->submeshMeshViews.emplace(std::move(key), viewIndex);
    impl_->scene.assetRevision = ++impl_->revision;
    return viewIndex;
}

std::uint64_t RenderAssetRegistry::revision() const noexcept { return impl_->revision; }

TextureResidencyService& RenderAssetRegistry::textureResidency() noexcept {
    return impl_->residency;
}

const TextureResidencyService& RenderAssetRegistry::textureResidency() const noexcept {
    return impl_->residency;
}

hbg::render::RenderScene* RenderAssetRegistry::scene() noexcept { return &impl_->scene; }

const hbg::render::RenderScene* RenderAssetRegistry::scene() const noexcept {
    return &impl_->scene;
}

std::size_t RenderAssetRegistry::sceneSpriteCount() const noexcept {
    return impl_->scene.sprites.size();
}

void RenderAssetRegistry::truncateSceneSprites(const std::size_t count) noexcept {
    if (count < impl_->scene.sprites.size()) {
        impl_->scene.sprites.resize(count);
    }
}

bool RenderAssetRegistry::addMeshObject(const AssetGuid guid, std::string* error) {
    if (!guid.valid()) {
        return fail(error, "mesh object requires a valid guid");
    }
    const auto found = impl_->meshIndices.find(resolveGuid(guid));
    if (found == impl_->meshIndices.end()) {
        return fail(error, "mesh object references an unregistered mesh");
    }
    const std::uint32_t meshIndex = found->second;
    if (meshIndex >= impl_->scene.meshes.size()) {
        return fail(error, "mesh object references an unknown mesh");
    }
    const hbg::asset::Mesh& mesh = impl_->scene.meshes[meshIndex];
    hbg::render::RenderObject object;
    object.name = mesh.name;
    object.meshIndex = meshIndex;
    object.world = hbg::Mat4::identity();
    object.prevWorld = object.world;
    object.worldBounds = mesh.bounds;
    object.shadowCastingMode = hbg::render::ShadowCastingMode::Off;
    object.receiveShadows = false;
    object.staticShadowCaster = false;
    impl_->scene.objects.push_back(std::move(object));
    impl_->scene.assetRevision = ++impl_->revision;
    return true;
}

std::size_t RenderAssetRegistry::sceneObjectCount() const noexcept {
    return impl_->scene.objects.size();
}

void RenderAssetRegistry::clearSceneObjects() noexcept {
    impl_->scene.objects.clear();
    impl_->scene.assetRevision = ++impl_->revision;
}

#else

bool RenderAssetRegistry::addMesh(AssetService&, AssetHandle, std::span<const AssetGuid>,
                                  std::string* error) {
    return fail(error, "hbg renderer is unavailable");
}

bool RenderAssetRegistry::addMeshObject(AssetGuid, std::string* error) {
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

bool RenderAssetRegistry::addSpriteAsync(AssetService&, AssetHandle, int, std::string* error) {
    return fail(error, "hbg renderer is unavailable");
}

bool RenderAssetRegistry::reloadTexture(AssetService&, AssetHandle, std::string* error) {
    return fail(error, "hbg renderer is unavailable");
}

bool RenderAssetRegistry::reloadMaterial(AssetService&, AssetHandle, std::string* error) {
    return fail(error, "hbg renderer is unavailable");
}

bool RenderAssetRegistry::reloadSprite(AssetService&, AssetHandle, std::string* error) {
    return fail(error, "hbg renderer is unavailable");
}

bool RenderAssetRegistry::update(std::string*) {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    processDeferredMeshRemovals();
#endif
    return true;
}

bool RenderAssetRegistry::ensurePlaceholders(std::string* error) {
    return fail(error, "hbg renderer is unavailable");
}

void RenderAssetRegistry::clear() { impl_->residency.clear(); }

std::size_t RenderAssetRegistry::pendingCount() const noexcept { return 0; }
bool RenderAssetRegistry::hasPending(AssetGuid) const noexcept { return false; }
bool RenderAssetRegistry::cancelPending(AssetGuid) { return false; }

std::size_t RenderAssetRegistry::meshCount() const noexcept { return 0; }
std::size_t RenderAssetRegistry::materialCount() const noexcept { return 0; }
std::size_t RenderAssetRegistry::imageCount() const noexcept { return 0; }
std::size_t RenderAssetRegistry::sceneObjectCount() const noexcept { return 0; }

void RenderAssetRegistry::clearSceneObjects() noexcept {}
std::uint64_t RenderAssetRegistry::meshId(AssetGuid) const noexcept { return 0; }
std::uint64_t RenderAssetRegistry::materialId(AssetGuid) const noexcept { return 0; }
std::uint64_t RenderAssetRegistry::imageId(AssetGuid) const noexcept { return 0; }
std::vector<AssetGuid> RenderAssetRegistry::materialTextures(AssetGuid) const { return {}; }
bool RenderAssetRegistry::setTextureUsage(AssetGuid, TextureUsage, std::string* error) {
    return fail(error, "hbg renderer is unavailable");
}
std::optional<std::uint32_t> RenderAssetRegistry::meshIndex(AssetGuid) const noexcept {
    return std::nullopt;
}
std::optional<std::uint32_t> RenderAssetRegistry::materialIndex(AssetGuid) const noexcept {
    return std::nullopt;
}
std::optional<std::uint32_t> RenderAssetRegistry::imageIndex(AssetGuid) const noexcept {
    return std::nullopt;
}
const SpriteView* RenderAssetRegistry::sprite(AssetGuid) const noexcept { return nullptr; }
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
TextureResidencyService& RenderAssetRegistry::textureResidency() noexcept {
    return impl_->residency;
}
const TextureResidencyService& RenderAssetRegistry::textureResidency() const noexcept {
    return impl_->residency;
}
bool RenderAssetRegistry::applyTextureResidency(std::string* error) {
    impl_->residency.update();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}
hbg::render::RenderScene* RenderAssetRegistry::scene() noexcept { return nullptr; }
const hbg::render::RenderScene* RenderAssetRegistry::scene() const noexcept { return nullptr; }
std::size_t RenderAssetRegistry::sceneSpriteCount() const noexcept { return 0; }
void RenderAssetRegistry::truncateSceneSprites(std::size_t) noexcept {}

#endif

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)

bool RenderAssetRegistry::addProceduralMaterial(const AssetGuid guid,
                                                const ProceduralMaterialDesc& desc,
                                                std::string* error) {
    if (!guid.valid()) {
        return fail(error, "procedural material requires a valid guid");
    }
    if (impl_->materialIndices.contains(guid)) {
        return true;
    }
    if (!std::isfinite(desc.metallic) || desc.metallic < 0.0f || desc.metallic > 1.0f ||
        !std::isfinite(desc.roughness) || desc.roughness < 0.0f || desc.roughness > 1.0f ||
        !std::isfinite(desc.normalScale) || desc.normalScale < 0.0f) {
        return fail(error, "procedural material scalar is invalid");
    }

    const auto imageRef = [this, error](const AssetGuid image,
                                        hbg::asset::TextureRef& out) -> bool {
        if (!image.valid()) {
            return true;
        }
        const auto found = impl_->imageIndices.find(image);
        if (found == impl_->imageIndices.end() || found->second >= impl_->scene.images.size()) {
            return fail(error, "procedural material references an unknown image");
        }
        out = hbg::asset::TextureRef{static_cast<int>(found->second), 0};
        return true;
    };

    hbg::asset::Material material;
    material.name = desc.name.empty() ? "procedural.material" : desc.name;
    material.type = desc.unlit ? hbg::asset::MaterialType::Unlit : hbg::asset::MaterialType::Lit;
    material.alphaMode =
        desc.transparent ? hbg::asset::AlphaMode::Blend : hbg::asset::AlphaMode::Opaque;
#if defined(HBN_HAS_HBG)
    material.cullMode = desc.doubleSided ? hbg::asset::CullMode::Off : hbg::asset::CullMode::Back;
#endif
    material.doubleSided = desc.doubleSided;
    material.renderQueue =
        desc.transparent ? hbg::asset::kRenderQueueTransparent : hbg::asset::kRenderQueueOpaque;
    material.baseColorFactor =
        hbg::Vec4{desc.baseColor.x, desc.baseColor.y, desc.baseColor.z, desc.baseColor.w};
    material.metallic = desc.metallic;
    material.roughness = desc.roughness;
    material.normalScale = desc.normalScale;
    if (!imageRef(desc.baseColorTexture, material.baseColorTexture) ||
        !imageRef(desc.normalTexture, material.normalTexture)) {
        return false;
    }

    const std::uint32_t index = static_cast<std::uint32_t>(impl_->scene.materials.size());
    const std::uint64_t id = impl_->nextMaterialId++;
    impl_->scene.materials.push_back(std::move(material));
    impl_->scene.materialIds.push_back(id);
    impl_->materialIndices.emplace(guid, index);
    impl_->materialIds.emplace(guid, id);
    impl_->scene.assetRevision = ++impl_->revision;
    return true;
}

bool RenderAssetRegistry::addProceduralImage(const AssetGuid guid, const ProceduralImageDesc& desc,
                                             std::string* error) {
    if (!guid.valid()) {
        return fail(error, "procedural image requires a valid guid");
    }
    if (desc.width == 0 || desc.height == 0) {
        return fail(error, "procedural image requires a non-zero size");
    }
    const std::size_t expected = static_cast<std::size_t>(desc.width) * desc.height * 4u;
    if (desc.pixels.size() != expected) {
        return fail(error, "procedural image requires tightly packed RGBA8 pixels");
    }
    if (impl_->imageIndices.contains(guid)) {
        return true;
    }

    MaterializedTexture texture;
    texture.format = hbg::gfx::TextureFormat::RGBA8;
    if (!generateRgba8Mips(desc.width, desc.height, desc.pixels, texture.mips, error)) {
        return false;
    }
    if (!registerTextureResidency(impl_->residency, guid, desc.usage, texture, error)) {
        return false;
    }

    hbg::asset::ImageAsset image =
        makeImage(desc.name.empty() ? "procedural.image" : desc.name, texture, 0);
    impl_->textureMips.emplace(guid, std::move(texture));

    const std::uint32_t index = static_cast<std::uint32_t>(impl_->scene.images.size());
    const std::uint64_t id = impl_->nextImageId++;
    impl_->scene.images.push_back(std::move(image));
    impl_->scene.imageRevisions.push_back(1);
    impl_->scene.imageIds.push_back(id);
    impl_->imageIndices.emplace(guid, index);
    impl_->imageIds.emplace(guid, id);
    impl_->scene.assetRevision = ++impl_->revision;
    return true;
}

bool RenderAssetRegistry::updateProceduralImage(const AssetGuid guid,
                                                const ProceduralImageDesc& desc,
                                                std::string* error) {
    if (!guid.valid()) {
        return fail(error, "procedural image requires a valid guid");
    }
    if (desc.width == 0 || desc.height == 0 ||
        desc.pixels.size() != static_cast<std::size_t>(desc.width) * desc.height * 4u) {
        return fail(error, "procedural image is invalid");
    }
    const auto found = impl_->imageIndices.find(guid);
    if (found == impl_->imageIndices.end() || found->second >= impl_->scene.images.size()) {
        return fail(error, "procedural image is not registered");
    }
    MaterializedTexture texture;
    texture.format = hbg::gfx::TextureFormat::RGBA8;
    if (!generateRgba8Mips(desc.width, desc.height, desc.pixels, texture.mips, error)) {
        return false;
    }
    if (!registerTextureResidency(impl_->residency, guid, desc.usage, texture, error)) {
        return false;
    }

    hbg::asset::ImageAsset& image = impl_->scene.images[found->second];
    impl_->scene.imageRevisions.resize(impl_->scene.images.size(), 1);
    ++impl_->scene.imageRevisions[found->second];
    image.name = desc.name.empty() ? "procedural.image" : desc.name;
    const auto residency = impl_->residency.info(guid);
    const std::uint32_t residentMip = residency.has_value() ? residency->residentMip : 0;
    applyImageMip(texture, residentMip, image);
    impl_->textureMips[guid] = std::move(texture);
    impl_->scene.assetRevision = ++impl_->revision;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool RenderAssetRegistry::addProceduralMesh(const AssetGuid guid, const ProceduralMeshDesc& desc,
                                            std::string* error) {
    if (!guid.valid()) {
        return fail(error, "procedural mesh requires a valid guid");
    }
    std::erase(impl_->deferredMeshRemovals, guid);
    if (impl_->meshIndices.contains(guid)) {
        return true;
    }
    if (desc.vertices.empty() || desc.indices.empty() || desc.indices.size() % 3 != 0) {
        return fail(error, "procedural mesh requires triangles");
    }
    for (const std::uint32_t index : desc.indices) {
        if (index >= desc.vertices.size()) {
            return fail(error, "procedural mesh index is out of range");
        }
    }

    std::uint32_t materialIndex = 0;
    if (desc.material.valid()) {
        const auto found = impl_->materialIndices.find(desc.material);
        if (found == impl_->materialIndices.end()) {
            return fail(error, "procedural mesh references an unknown material");
        }
        materialIndex = found->second;
    }

    hbg::asset::Mesh mesh;
    mesh.name = desc.name.empty() ? "procedural.mesh" : desc.name;
    mesh.vertices.reserve(desc.vertices.size());
    for (const ProceduralVertex& source : desc.vertices) {
        hbg::asset::MeshVertex vertex;
        vertex.position = hbg::Vec3{source.position.x, source.position.y, source.position.z};
        vertex.normal = hbg::Vec3{source.normal.x, source.normal.y, source.normal.z};
        vertex.texcoord0 = hbg::Vec2{source.uv.x, source.uv.y};
        mesh.vertices.push_back(vertex);
    }
    mesh.indices.assign(desc.indices.begin(), desc.indices.end());
    hbg::asset::SubMesh submesh;
    submesh.indexOffset = 0;
    submesh.indexCount = static_cast<std::uint32_t>(mesh.indices.size());
    submesh.materialIndex = materialIndex;
    mesh.submeshes.push_back(submesh);
    mesh.hasNormals = true;
    mesh.hasUv0 = true;
    mesh.recomputeBounds();
    mesh.submeshes.front().bounds = mesh.bounds;

    const std::uint32_t index = static_cast<std::uint32_t>(impl_->scene.meshes.size());
    const std::uint64_t id = impl_->nextMeshId++;
    impl_->scene.meshes.push_back(std::move(mesh));
    impl_->scene.meshIds.push_back(id);
    impl_->meshIndices.emplace(guid, index);
    impl_->meshIds.emplace(guid, id);
    impl_->scene.assetRevision = ++impl_->revision;
    return true;
}

bool RenderAssetRegistry::copyMesh(const AssetGuid guid, std::vector<ProceduralVertex>& vertices,
                                   std::vector<std::uint32_t>& indices, std::string* error) const {
    const auto found = impl_->meshIndices.find(resolveGuid(guid));
    if (found == impl_->meshIndices.end() || found->second >= impl_->scene.meshes.size()) {
        return fail(error, "mesh GUID is not registered");
    }
    const hbg::asset::Mesh& mesh = impl_->scene.meshes[found->second];
    vertices.clear();
    vertices.reserve(mesh.vertices.size());
    for (const hbg::asset::MeshVertex& source : mesh.vertices) {
        ProceduralVertex vertex;
        vertex.position = Vec3{source.position.x, source.position.y, source.position.z};
        vertex.normal = Vec3{source.normal.x, source.normal.y, source.normal.z};
        vertex.uv = Vec2{source.texcoord0.x, source.texcoord0.y};
        vertices.push_back(vertex);
    }
    indices = mesh.indices;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool RenderAssetRegistry::removeProceduralMesh(const AssetGuid guid, std::string* error) {
    const auto found = impl_->meshIndices.find(guid);
    if (found == impl_->meshIndices.end()) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    const std::uint32_t index = found->second;
    for (const hbg::render::RenderObject& object : impl_->scene.objects) {
        if (object.meshIndex == index) {
            return fail(error, "procedural mesh is referenced by a render object");
        }
    }
    for (const auto& [key, view] : impl_->meshViews) {
        (void)view;
        if (std::get<0>(key) == index) {
            return fail(error, "procedural mesh has a resolved mesh view");
        }
    }
    for (const auto& [key, view] : impl_->submeshMeshViews) {
        (void)view;
        if (key.first == index) {
            return fail(error, "procedural mesh has a resolved submesh view");
        }
    }

    impl_->scene.meshes.erase(impl_->scene.meshes.begin() + index);
    impl_->scene.meshIds.erase(impl_->scene.meshIds.begin() + index);
    impl_->meshIndices.erase(found);
    impl_->meshIds.erase(guid);
    std::erase(impl_->deferredMeshRemovals, guid);
    for (auto& [otherGuid, otherIndex] : impl_->meshIndices) {
        (void)otherGuid;
        if (otherIndex > index) {
            --otherIndex;
        }
    }
    for (hbg::render::RenderObject& object : impl_->scene.objects) {
        if (object.meshIndex > index) {
            --object.meshIndex;
        }
    }

    std::map<std::tuple<std::uint32_t, std::uint32_t, std::int32_t>, std::uint32_t> views;
    for (auto& [key, value] : impl_->meshViews) {
        std::uint32_t meshIndex = std::get<0>(key);
        if (meshIndex > index) {
            --meshIndex;
        }
        if (value > index) {
            --value;
        }
        std::tuple<std::uint32_t, std::uint32_t, std::int32_t> adjusted = key;
        std::get<0>(adjusted) = meshIndex;
        views.emplace(std::move(adjusted), value);
    }
    impl_->meshViews = std::move(views);

    std::map<std::pair<std::uint32_t, std::vector<std::uint32_t>>, std::uint32_t> submeshViews;
    for (auto& [key, value] : impl_->submeshMeshViews) {
        std::uint32_t meshIndex = key.first;
        if (meshIndex > index) {
            --meshIndex;
        }
        if (value > index) {
            --value;
        }
        submeshViews.emplace(std::make_pair(meshIndex, key.second), value);
    }
    impl_->submeshMeshViews = std::move(submeshViews);

    impl_->scene.assetRevision = ++impl_->revision;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool RenderAssetRegistry::removeMaterial(const AssetGuid physical, std::string* error) {
    const auto found = impl_->materialIndices.find(physical);
    if (found == impl_->materialIndices.end()) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    const std::uint32_t index = found->second;
    for (const hbg::asset::Mesh& mesh : impl_->scene.meshes) {
        for (const hbg::asset::SubMesh& submesh : mesh.submeshes) {
            if (submesh.materialIndex == index) {
                return fail(error, "material is referenced by a mesh");
            }
        }
    }
    for (const auto& [key, value] : impl_->meshViews) {
        (void)value;
        if (std::get<1>(key) == index) {
            return fail(error, "material has a resolved mesh view");
        }
    }
    for (const auto& [key, value] : impl_->submeshMeshViews) {
        (void)value;
        if (std::find(key.second.begin(), key.second.end(), index) != key.second.end()) {
            return fail(error, "material has a resolved submesh view");
        }
    }

    impl_->scene.materials.erase(impl_->scene.materials.begin() + index);
    impl_->scene.materialIds.erase(impl_->scene.materialIds.begin() + index);
    impl_->materialIndices.erase(found);
    impl_->materialIds.erase(physical);
    for (auto& [otherGuid, otherIndex] : impl_->materialIndices) {
        (void)otherGuid;
        if (otherIndex > index) {
            --otherIndex;
        }
    }
    for (hbg::asset::Mesh& mesh : impl_->scene.meshes) {
        for (hbg::asset::SubMesh& submesh : mesh.submeshes) {
            if (submesh.materialIndex > index) {
                --submesh.materialIndex;
            }
        }
    }

    std::map<std::tuple<std::uint32_t, std::uint32_t, std::int32_t>, std::uint32_t> views;
    for (auto& [key, value] : impl_->meshViews) {
        std::uint32_t materialIndex = std::get<1>(key);
        if (materialIndex > index) {
            --materialIndex;
        }
        std::tuple<std::uint32_t, std::uint32_t, std::int32_t> adjusted = key;
        std::get<1>(adjusted) = materialIndex;
        views.emplace(std::move(adjusted), value);
    }
    impl_->meshViews = std::move(views);

    std::map<std::pair<std::uint32_t, std::vector<std::uint32_t>>, std::uint32_t> submeshViews;
    for (auto& [key, value] : impl_->submeshMeshViews) {
        std::vector<std::uint32_t> materials = key.second;
        for (std::uint32_t& materialIndex : materials) {
            if (materialIndex > index) {
                --materialIndex;
            }
        }
        submeshViews.emplace(std::make_pair(key.first, std::move(materials)), value);
    }
    impl_->submeshMeshViews = std::move(submeshViews);
    bumpRevision();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool RenderAssetRegistry::removeImage(const AssetGuid physical, std::string* error) {
    const auto found = impl_->imageIndices.find(physical);
    if (found == impl_->imageIndices.end()) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    const std::uint32_t index = found->second;
    for (const hbg::asset::Material& material : impl_->scene.materials) {
        const hbg::asset::TextureRef* refs[] = {
            &material.baseColorTexture, &material.metallicRoughnessTexture, &material.normalTexture,
            &material.occlusionTexture, &material.emissiveTexture,
        };
        for (const hbg::asset::TextureRef* ref : refs) {
            if (ref->imageIndex == static_cast<int>(index)) {
                return fail(error, "image is referenced by a material");
            }
        }
    }
    for (const auto& [guid, view] : impl_->sprites) {
        (void)guid;
        if (view.imageIndex == index) {
            return fail(error, "image is referenced by a sprite");
        }
        for (const SpriteSecondaryTextureView& secondary : view.secondaryTextures) {
            if (secondary.imageIndex == index) {
                return fail(error, "image is referenced by a sprite secondary texture");
            }
        }
    }

    impl_->scene.images.erase(impl_->scene.images.begin() + index);
    impl_->scene.imageRevisions.erase(impl_->scene.imageRevisions.begin() + index);
    impl_->scene.imageIds.erase(impl_->scene.imageIds.begin() + index);
    impl_->imageIndices.erase(found);
    impl_->imageIds.erase(physical);
    impl_->textureMips.erase(physical);
    impl_->residency.unregisterTexture(physical);
    for (auto& [otherGuid, otherIndex] : impl_->imageIndices) {
        (void)otherGuid;
        if (otherIndex > index) {
            --otherIndex;
        }
    }
    for (hbg::asset::Material& material : impl_->scene.materials) {
        hbg::asset::TextureRef* refs[] = {
            &material.baseColorTexture, &material.metallicRoughnessTexture, &material.normalTexture,
            &material.occlusionTexture, &material.emissiveTexture,
        };
        for (hbg::asset::TextureRef* ref : refs) {
            if (ref->imageIndex > static_cast<int>(index)) {
                --ref->imageIndex;
            }
        }
    }
    for (auto& [guid, view] : impl_->sprites) {
        (void)guid;
        if (view.imageIndex > index) {
            --view.imageIndex;
        }
        for (SpriteSecondaryTextureView& secondary : view.secondaryTextures) {
            if (secondary.imageIndex > index) {
                --secondary.imageIndex;
            }
        }
    }
    bumpRevision();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool RenderAssetRegistry::removeSprite(const AssetGuid physical, std::string* error) {
    const auto found = impl_->sprites.find(physical);
    if (found == impl_->sprites.end()) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    impl_->sprites.erase(found);
    bumpRevision();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

std::size_t RenderAssetRegistry::deferredMeshRemovalCount() const noexcept {
    return impl_->deferredMeshRemovals.size();
}

bool RenderAssetRegistry::queueProceduralMeshRemoval(const AssetGuid guid, std::string* error) {
    if (!guid.valid()) {
        return fail(error, "procedural mesh requires a valid guid");
    }
    if (!impl_->meshIndices.contains(guid)) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    if (std::find(impl_->deferredMeshRemovals.begin(), impl_->deferredMeshRemovals.end(), guid) ==
        impl_->deferredMeshRemovals.end()) {
        impl_->deferredMeshRemovals.push_back(guid);
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void RenderAssetRegistry::processDeferredMeshRemovals() {
    if (impl_->deferredMeshRemovals.empty()) {
        return;
    }
    std::vector<AssetGuid> deferred = std::move(impl_->deferredMeshRemovals);
    impl_->deferredMeshRemovals.clear();
    for (const AssetGuid guid : deferred) {
        if (!removeProceduralMesh(guid)) {
            impl_->deferredMeshRemovals.push_back(guid);
        }
    }
}

#else

bool RenderAssetRegistry::addProceduralMaterial(AssetGuid, const ProceduralMaterialDesc&,
                                                std::string* error) {
    return fail(error, "hbg renderer is unavailable");
}

bool RenderAssetRegistry::addProceduralMesh(AssetGuid, const ProceduralMeshDesc&,
                                            std::string* error) {
    return fail(error, "hbg renderer is unavailable");
}

bool RenderAssetRegistry::copyMesh(AssetGuid, std::vector<ProceduralVertex>&,
                                   std::vector<std::uint32_t>&, std::string* error) const {
    return fail(error, "hbg renderer is unavailable");
}

bool RenderAssetRegistry::removeProceduralMesh(AssetGuid, std::string* error) {
    return fail(error, "hbg renderer is unavailable");
}

bool RenderAssetRegistry::removeMaterial(AssetGuid, std::string* error) {
    return fail(error, "hbg renderer is unavailable");
}

bool RenderAssetRegistry::removeImage(AssetGuid, std::string* error) {
    return fail(error, "hbg renderer is unavailable");
}

bool RenderAssetRegistry::removeSprite(AssetGuid, std::string* error) {
    return fail(error, "hbg renderer is unavailable");
}

bool RenderAssetRegistry::queueProceduralMeshRemoval(AssetGuid, std::string* error) {
    return fail(error, "hbg renderer is unavailable");
}

std::size_t RenderAssetRegistry::deferredMeshRemovalCount() const noexcept { return 0; }

bool RenderAssetRegistry::addProceduralImage(AssetGuid, const ProceduralImageDesc&,
                                             std::string* error) {
    return fail(error, "hbg renderer is unavailable");
}

bool RenderAssetRegistry::updateProceduralImage(AssetGuid, const ProceduralImageDesc&,
                                                std::string* error) {
    return fail(error, "hbg renderer is unavailable");
}

#endif

} // namespace hbn::asset
