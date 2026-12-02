#pragma once

#include <string>
#include <string_view>

#include <hbn/scene/vfx_components.hpp>

namespace hbn::vfx {

struct VfxEffectAssetMetadata {
    // Optional `.vfxb` companion loaded by the GPU backend while the portable
    // effect fields remain the CPU fallback.
    std::string gpuAssetPath;
};

// Parses the portable `.vfx.json` effect description. The optional `gpuAsset`
// (or `gpuAssetPath`) string names a `.vfxb` companion loaded by the GPU
// backend while the remaining fields stay the portable CPU fallback. Relative
// companion names resolve next to the source JSON, then against the asset root.
// Unknown
// object fields are ignored so future authoring data can be added without
// breaking the runtime. Curve arrays must contain at most
// VfxFloatCurve::kMaxKeys keys.
bool parseVfxEffectAsset(std::string_view json, VfxEffectDesc& effect,
                         VfxEffectAssetMetadata& metadata, std::string* error = nullptr);
bool parseVfxEffectAsset(std::string_view json, VfxEffectDesc& effect,
                         std::string* error = nullptr);

// Checks the invariants required by the runtime and the asset format: positive
// lifetime/maxParticles, non-negative rates/distances, and at most
// VfxFloatCurve::kMaxKeys sorted keys in [0, 1] for every curve.
bool validateVfxEffectAsset(const VfxEffectDesc& effect, std::string* error = nullptr);

// Resolves a GPU companion path relative to the source `.vfx.json` directory
// first, then the asset root. Returns true only when the resolved path names an
// existing regular file; `resolvedPath` always receives the best candidate.
bool resolveVfxCompanionPath(std::string_view sourcePath, std::string_view companionPath,
                             std::string_view assetRoot, std::string& resolvedPath);

// Reads and parses a `.vfx.json` file. Errors include the file path when the
// file cannot be opened or the JSON payload is invalid.
bool loadVfxEffectAssetFile(const std::string& path, VfxEffectDesc& effect,
                            VfxEffectAssetMetadata& metadata, std::string* error = nullptr);
bool loadVfxEffectAssetFile(const std::string& path, VfxEffectDesc& effect,
                            std::string* error = nullptr);

// Serializes a portable effect back to `.vfx.json` syntax. The optional GPU
// companion is emitted as `gpuAsset`; all curve fields are written so a
// round-trip preserves the full effect.
std::string serializeVfxEffectAsset(const VfxEffectDesc& effect,
                                    const VfxEffectAssetMetadata& metadata = {},
                                    bool pretty = true);

// Writes a `.vfx.json` effect file. The parent directory must already exist;
// errors include the path when the file cannot be opened or written.
bool saveVfxEffectAssetFile(const std::string& path, const VfxEffectDesc& effect,
                            const VfxEffectAssetMetadata& metadata = {}, bool pretty = true,
                            std::string* error = nullptr);

} // namespace hbn::vfx