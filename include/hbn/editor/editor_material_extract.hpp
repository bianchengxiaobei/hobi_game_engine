#pragma once

#include <hbn/asset/asset.hpp>
#include <hbn/editor/editor_material.hpp>

#include <cstddef>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::platform {
class IFileSystem;
}

namespace hbn::editor {

struct MaterialExtractionResult {
    MaterialSource source;
    std::vector<asset::AssetGuid> unresolvedTextures;
};

// Maps a cooked texture GUID to a project-relative source path. Returning false
// leaves the slot empty and records the GUID in unresolvedTextures.
using MaterialTexturePathResolver = std::function<bool(asset::AssetGuid, std::string&)>;

// Decodes a cooked Parcel MaterialAsset (e.g. a DCC-embedded material) into an
// editable `.hbnmaterial` source. Texture references are resolved through the
// callback; unresolved slots are reported but do not fail extraction.
bool extractMaterialSourceFromBytes(std::span<const std::byte> bytes, MaterialExtractionResult& out,
                                    const MaterialTexturePathResolver& resolver = {},
                                    std::string* error = nullptr);

bool extractMaterialSource(const asset::AssetService& assets, asset::AssetHandle material,
                           MaterialExtractionResult& out,
                           const MaterialTexturePathResolver& resolver = {},
                           std::string* error = nullptr);

bool writeMaterialSourceFile(std::string_view path, const MaterialSource& source,
                             platform::IFileSystem& files, std::string* error = nullptr);

struct MaterialReferenceReplacementResult {
    std::size_t scenes = 0;
    std::size_t prefabs = 0;
    std::size_t references = 0;
};

// Transactionally replaces one material GUID in every `.hbnscene` and
// `.hbnprefab` under projectRoot, including prefabs nested by reference. All
// files are decoded and patched before the first write; any failure leaves
// every file byte-identical to its original content.
bool replaceMaterialReferencesInProject(std::string_view projectRoot, asset::AssetGuid oldGuid,
                                        asset::AssetGuid newGuid,
                                        MaterialReferenceReplacementResult* result = nullptr,
                                        std::string* error = nullptr);

} // namespace hbn::editor
