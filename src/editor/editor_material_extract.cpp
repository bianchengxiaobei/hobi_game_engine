#include <hbn/editor/editor_material_extract.hpp>

#include <hbn/platform/file_system.hpp>
#include <hbn/platform/platform.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/prefab.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)
#include <parcel/assets/asset_codec.hpp>
#include <parcel/assets/material_asset.hpp>
#include <parcel/assets/serializers.hpp>
#endif

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace hbn::editor {
namespace {

void setError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

void clearError(std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
}

std::string lowerAscii(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](const unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });
    return value;
}

bool replaceInWorld(World& world, const asset::AssetGuid oldGuid, const asset::AssetGuid newGuid,
                    std::size_t& references) {
    auto view = world.registry().view<MeshRenderer>();
    for (const entt::entity entity : view) {
        MeshRenderer& renderer = view.get<MeshRenderer>(entity);
        for (asset::AssetGuid& material : renderer.materials) {
            if (material == oldGuid) {
                material = newGuid;
                ++references;
            }
        }
    }
    return references != 0;
}

bool patchScene(std::span<const std::byte> bytes, const asset::AssetGuid oldGuid,
                const asset::AssetGuid newGuid, std::vector<std::byte>& out,
                std::size_t& references, std::string* error) {
    scene::SceneData decoded;
    if (!scene::SceneLoader::decode(bytes, decoded, error)) {
        return false;
    }
    World world;
    scene::SceneLoader loader;
    if (!loader.instantiate(decoded, world, error)) {
        return false;
    }
    if (!replaceInWorld(world, oldGuid, newGuid, references)) {
        out.assign(bytes.begin(), bytes.end());
        return true;
    }
    scene::SceneData updated;
    if (!scene::SceneWriter::write(world, decoded.settings(), updated, error)) {
        return false;
    }
    return scene::SceneWriter::encode(updated, out, error);
}

bool patchPrefab(std::span<const std::byte> bytes, const asset::AssetGuid oldGuid,
                 const asset::AssetGuid newGuid, std::vector<std::byte>& out,
                 std::size_t& references, std::string* error) {
    scene::Prefab prefab;
    if (!scene::Prefab::decode(bytes, prefab, error)) {
        return false;
    }
    World* world = prefab.world();
    if (world == nullptr) {
        setError(error, "prefab has no staging world");
        return false;
    }
    if (!replaceInWorld(*world, oldGuid, newGuid, references)) {
        out.assign(bytes.begin(), bytes.end());
        return true;
    }
    return prefab.encode(out, error);
}

struct PendingFile {
    std::string path;
    std::vector<std::byte> original;
    std::vector<std::byte> patched;
    bool prefab = false;
};

bool restoreFile(platform::IFileSystem& files, const PendingFile& file, std::string* error) {
    const std::string temporary = file.path + ".hbn_replace_restore.tmp";
    const std::span<const std::byte> original(file.original.data(), file.original.size());
    if (const auto written = files.writeFile(temporary, original); !written) {
        setError(error, "failed to stage rollback: " + written.error());
        return false;
    }
    if (const auto replaced = files.replaceFile(temporary, file.path); !replaced) {
        (void)files.removeFile(temporary);
        setError(error, "failed to restore " + file.path + ": " + replaced.error());
        return false;
    }
    return true;
}

bool rollback(platform::IFileSystem& files, const std::vector<PendingFile*>& written,
              std::string* error) {
    bool ok = true;
    for (auto iterator = written.rbegin(); iterator != written.rend(); ++iterator) {
        if (!restoreFile(files, **iterator, error)) {
            ok = false;
        }
    }
    return ok;
}

} // namespace

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)

namespace {

MaterialWrapMode toWrap(const parcel::assets::TextureWrap value) {
    switch (value) {
    case parcel::assets::TextureWrap::Repeat:
        return MaterialWrapMode::Repeat;
    case parcel::assets::TextureWrap::Mirror:
        return MaterialWrapMode::Mirror;
    case parcel::assets::TextureWrap::Clamp:
        return MaterialWrapMode::Clamp;
    }
    return MaterialWrapMode::Clamp;
}

MaterialFilterMode toFilter(const parcel::assets::TextureFilter value) {
    return value == parcel::assets::TextureFilter::Nearest ? MaterialFilterMode::Nearest
                                                           : MaterialFilterMode::Linear;
}

MaterialFilterMode toMipFilter(const parcel::assets::TextureMipFilter value) {
    return value == parcel::assets::TextureMipFilter::Nearest ? MaterialFilterMode::Nearest
                                                              : MaterialFilterMode::Linear;
}

void assignTexture(MaterialExtractionResult& out, const MaterialTextureSlot slot,
                   const parcel::assets::TextureRef& reference,
                   const MaterialTexturePathResolver& resolver) {
    if (!reference.IsValid()) {
        return;
    }
    asset::AssetGuid guid;
    std::copy(reference.texture.bytes.begin(), reference.texture.bytes.end(), guid.bytes.begin());
    std::string path;
    if (!resolver || !resolver(guid, path) || path.empty()) {
        if (std::find(out.unresolvedTextures.begin(), out.unresolvedTextures.end(), guid) ==
            out.unresolvedTextures.end()) {
            out.unresolvedTextures.push_back(guid);
        }
        return;
    }
    MaterialTextureSource texture;
    texture.path = std::move(path);
    texture.uvSet = static_cast<std::uint32_t>(reference.uv_set < 0 ? 0 : reference.uv_set);
    texture.sampler.wrapS = toWrap(reference.sampler.wrap_s);
    texture.sampler.wrapT = toWrap(reference.sampler.wrap_t);
    texture.sampler.minFilter = toFilter(reference.sampler.min_filter);
    texture.sampler.magFilter = toFilter(reference.sampler.mag_filter);
    texture.sampler.mipFilter = toMipFilter(reference.sampler.mip_filter);
    out.source.textures[static_cast<std::size_t>(slot)] = std::move(texture);
}

} // namespace

bool extractMaterialSourceFromBytes(const std::span<const std::byte> bytes,
                                    MaterialExtractionResult& out,
                                    const MaterialTexturePathResolver& resolver,
                                    std::string* error) {
    parcel::assets::TypeRegistry registry;
    const auto registered = parcel::assets::RegisterStandardAssetSerializers(registry);
    if (!registered) {
        setError(error,
                 "failed to register asset serializers: " + registered.GetError().ToString());
        return false;
    }
    auto decoded = parcel::assets::DecodeAssetBytes(bytes, registry);
    if (!decoded) {
        setError(error, "failed to decode material asset: " + decoded.GetError().ToString());
        return false;
    }
    if (decoded.Value()->Type() != parcel::assets::kMaterialAssetType) {
        setError(error, "asset is not a MaterialAsset");
        return false;
    }
    const auto* material = static_cast<const parcel::assets::MaterialAsset*>(decoded.Value().get());
    out = {};
    out.source.name = material->name.empty() ? "Material" : material->name;
    out.source.type = material->type == parcel::assets::MaterialType::Unlit
                          ? MaterialSourceType::Unlit
                          : MaterialSourceType::Lit;
    switch (material->alpha_mode) {
    case parcel::assets::AlphaMode::Mask:
        out.source.alphaMode = MaterialAlphaMode::Mask;
        break;
    case parcel::assets::AlphaMode::Blend:
        out.source.alphaMode = MaterialAlphaMode::Blend;
        break;
    case parcel::assets::AlphaMode::Opaque:
        out.source.alphaMode = MaterialAlphaMode::Opaque;
        break;
    }
    out.source.doubleSided = material->double_sided;
    out.source.renderQueue = material->render_queue;
    out.source.baseColor = Vec4{material->base_color_factor.x, material->base_color_factor.y,
                                material->base_color_factor.z, material->base_color_factor.w};
    out.source.metallic = material->metallic;
    out.source.roughness = material->roughness;
    out.source.emissive =
        Vec3{material->emissive_factor.x, material->emissive_factor.y, material->emissive_factor.z};
    out.source.emissiveStrength = material->emissive_strength;
    out.source.normalScale = material->normal_scale;
    out.source.occlusionStrength = material->occlusion_strength;
    out.source.alphaCutoff = material->alpha_cutoff;
    out.source.diffusionProfile = material->diffusion_profile;
    out.source.maskMapPacked = material->mask_map_packed;
    out.source.features = material->features;
    out.source.clearCoat = material->clear_coat;
    out.source.clearCoatRoughness = material->clear_coat_roughness;
    out.source.clearCoatNormalScale = material->clear_coat_normal_scale;
    out.source.transmission = material->transmission;
    out.source.thickness = material->thickness;
    out.source.ior = material->ior;
    out.source.iridescence = material->iridescence;
    out.source.iridescenceIor = material->iridescence_ior;
    out.source.iridescenceThickness = material->iridescence_thickness;
    out.source.anisotropy = material->anisotropy;
    out.source.anisotropyRotation = material->anisotropy_rotation;
    out.source.subsurfaceMask = material->subsurface_mask;
    assignTexture(out, MaterialTextureSlot::BaseColor, material->base_color_texture, resolver);
    assignTexture(out, MaterialTextureSlot::MetallicRoughness, material->metallic_roughness_texture,
                  resolver);
    assignTexture(out, MaterialTextureSlot::Normal, material->normal_texture, resolver);
    assignTexture(out, MaterialTextureSlot::Occlusion, material->occlusion_texture, resolver);
    assignTexture(out, MaterialTextureSlot::Emissive, material->emissive_texture, resolver);
    clearError(error);
    return true;
}

#else

bool extractMaterialSourceFromBytes(std::span<const std::byte>, MaterialExtractionResult&,
                                    const MaterialTexturePathResolver&, std::string* error) {
    setError(error, "Parcel asset runtime is unavailable");
    return false;
}

#endif

bool extractMaterialSource(const asset::AssetService& assets, const asset::AssetHandle material,
                           MaterialExtractionResult& out,
                           const MaterialTexturePathResolver& resolver, std::string* error) {
    if (!material.valid()) {
        setError(error, "material handle is invalid");
        return false;
    }
    const std::span<const std::byte> bytes = assets.bytes(material);
    if (bytes.empty()) {
        setError(error, "material asset is not ready");
        return false;
    }
    return extractMaterialSourceFromBytes(bytes, out, resolver, error);
}

bool writeMaterialSourceFile(const std::string_view path, const MaterialSource& source,
                             platform::IFileSystem& files, std::string* error) {
    MaterialDocument document;
    if (!document.createNew(source.name, error)) {
        return false;
    }
    if (!document.setSource(source, error)) {
        return false;
    }
    return document.saveToFile(path, files, error);
}

bool replaceMaterialReferencesInProject(const std::string_view projectRoot,
                                        const asset::AssetGuid oldGuid,
                                        const asset::AssetGuid newGuid,
                                        MaterialReferenceReplacementResult* result,
                                        std::string* error) {
    if (projectRoot.empty()) {
        setError(error, "project root is empty");
        return false;
    }
    if (!oldGuid.valid() || !newGuid.valid()) {
        setError(error, "material GUID is invalid");
        return false;
    }
    if (result != nullptr) {
        *result = {};
    }
    if (oldGuid == newGuid) {
        clearError(error);
        return true;
    }

    const std::filesystem::path root{std::string(projectRoot)};
    std::error_code code;
    if (!std::filesystem::is_directory(root, code) || code) {
        setError(error, "project root is not a directory: " + std::string(projectRoot));
        return false;
    }

    std::vector<std::string> files;
    std::filesystem::recursive_directory_iterator iterator(
        root, std::filesystem::directory_options::skip_permission_denied, code);
    if (code) {
        setError(error, "failed to scan project: " + code.message());
        return false;
    }
    const std::filesystem::recursive_directory_iterator end;
    while (iterator != end) {
        std::error_code entryError;
        const std::filesystem::directory_entry entry = *iterator;
        if (entry.is_regular_file(entryError) && !entryError) {
            const std::string extension = lowerAscii(entry.path().extension().string());
            if (extension == ".hbnscene" || extension == ".hbnprefab") {
                files.push_back(entry.path().string());
            }
        }
        iterator.increment(code);
        if (code) {
            setError(error, "failed to scan project: " + code.message());
            return false;
        }
    }
    std::sort(files.begin(), files.end());

    const auto platformFiles = platform::createFileSystem();
    if (!platformFiles) {
        setError(error, "file system is unavailable");
        return false;
    }

    std::vector<PendingFile> pending;
    std::size_t references = 0;
    for (const std::string& path : files) {
        const auto bytes = platformFiles->readFile(path);
        if (!bytes) {
            setError(error, "failed to read " + path + ": " + bytes.error());
            return false;
        }
        const std::string extension = lowerAscii(std::filesystem::path(path).extension().string());
        const bool prefab = extension == ".hbnprefab";
        std::vector<std::byte> patched;
        std::size_t fileReferences = 0;
        const std::span<const std::byte> original(bytes.value().data(), bytes.value().size());
        const bool patchedOk =
            prefab ? patchPrefab(original, oldGuid, newGuid, patched, fileReferences, error)
                   : patchScene(original, oldGuid, newGuid, patched, fileReferences, error);
        if (!patchedOk) {
            return false;
        }
        if (fileReferences == 0) {
            continue;
        }
        pending.push_back(PendingFile{path, bytes.value(), std::move(patched), prefab});
        references += fileReferences;
    }

    std::vector<PendingFile*> written;
    written.reserve(pending.size());
    for (PendingFile& file : pending) {
        const std::string temporary = file.path + ".hbn_replace.tmp";
        const std::span<const std::byte> patched(file.patched.data(), file.patched.size());
        if (const auto staged = platformFiles->writeFile(temporary, patched); !staged) {
            (void)platformFiles->removeFile(temporary);
            (void)rollback(*platformFiles, written, nullptr);
            setError(error, "failed to stage " + file.path + ": " + staged.error());
            return false;
        }
        if (const auto replaced = platformFiles->replaceFile(temporary, file.path); !replaced) {
            (void)platformFiles->removeFile(temporary);
            std::string rollbackError;
            (void)rollback(*platformFiles, written, &rollbackError);
            setError(error, "failed to replace " + file.path + ": " + replaced.error() +
                                (rollbackError.empty() ? "" : " (" + rollbackError + ")"));
            return false;
        }
        written.push_back(&file);
    }

    if (result != nullptr) {
        for (const PendingFile& file : pending) {
            if (file.prefab) {
                ++result->prefabs;
            } else {
                ++result->scenes;
            }
        }
        result->references = references;
    }
    clearError(error);
    return true;
}

} // namespace hbn::editor
