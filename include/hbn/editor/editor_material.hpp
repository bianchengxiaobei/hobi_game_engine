#pragma once

#include <hbn/core/math.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hbn::platform {
class IFileSystem;
}

namespace hbn::editor {

enum class MaterialSourceType : std::uint8_t {
    Lit,
    Unlit,
};

enum class MaterialAlphaMode : std::uint8_t {
    Opaque,
    Mask,
    Blend,
};

enum class MaterialWrapMode : std::uint8_t {
    Clamp,
    Repeat,
    Mirror,
};

enum class MaterialFilterMode : std::uint8_t {
    Linear,
    Nearest,
};

enum class MaterialTextureSlot : std::uint8_t {
    BaseColor = 0,
    MetallicRoughness,
    Normal,
    Occlusion,
    Emissive,
    Count,
};

inline constexpr std::size_t kMaterialTextureSlotCount =
    static_cast<std::size_t>(MaterialTextureSlot::Count);

enum class MaterialFeature : std::uint32_t {
    ClearCoat = 1U << 0,
    Transmission = 1U << 1,
    Ior = 1U << 2,
    Iridescence = 1U << 3,
    Anisotropy = 1U << 4,
    EmissiveStrength = 1U << 5,
    Subsurface = 1U << 6,
};

using MaterialFeatureMask = std::uint32_t;

[[nodiscard]] constexpr MaterialFeatureMask featureMask(const MaterialFeature feature) noexcept {
    return static_cast<MaterialFeatureMask>(feature);
}

struct MaterialSampler {
    MaterialWrapMode wrapS = MaterialWrapMode::Clamp;
    MaterialWrapMode wrapT = MaterialWrapMode::Clamp;
    MaterialFilterMode minFilter = MaterialFilterMode::Linear;
    MaterialFilterMode magFilter = MaterialFilterMode::Linear;
    MaterialFilterMode mipFilter = MaterialFilterMode::Linear;

    friend bool operator==(const MaterialSampler&, const MaterialSampler&) = default;
};

struct MaterialTextureSource {
    std::string path;
    std::uint32_t uvSet = 0;
    std::string variant;
    MaterialSampler sampler;

    friend bool operator==(const MaterialTextureSource&, const MaterialTextureSource&) = default;
};

// A named variant only stores overrides; unset fields inherit the base material.
struct MaterialVariant {
    std::optional<std::string> name;
    std::optional<MaterialSourceType> type;
    std::optional<MaterialAlphaMode> alphaMode;
    std::optional<bool> doubleSided;
    std::optional<std::int32_t> renderQueue;
    std::optional<Vec4> baseColor;
    std::optional<float> metallic;
    std::optional<float> roughness;
    std::optional<Vec3> emissive;
    std::optional<float> emissiveStrength;
    std::optional<float> normalScale;
    std::optional<float> occlusionStrength;
    std::optional<float> alphaCutoff;
    std::array<std::optional<MaterialTextureSource>, kMaterialTextureSlotCount> textures;

    friend bool operator==(const MaterialVariant&, const MaterialVariant&) = default;
};

// Editable `.hbnmaterial` source. The Parcel material importer flattens this
// document, including parent/variant overrides, into a runtime MaterialAsset.
struct MaterialSource {
    std::string name = "Material";
    std::string parent;
    MaterialSourceType type = MaterialSourceType::Lit;
    MaterialAlphaMode alphaMode = MaterialAlphaMode::Opaque;
    bool doubleSided = false;
    std::int32_t renderQueue = 2000;

    Vec4 baseColor{1.0f, 1.0f, 1.0f, 1.0f};
    float metallic = 1.0f;
    float roughness = 1.0f;
    Vec3 emissive{};
    float emissiveStrength = 1.0f;
    float normalScale = 1.0f;
    float occlusionStrength = 1.0f;
    float alphaCutoff = 0.5f;

    std::string diffusionProfile;
    bool maskMapPacked = true;
    MaterialFeatureMask features = 0;

    float clearCoat = 0.0f;
    float clearCoatRoughness = 0.03f;
    float clearCoatNormalScale = 1.0f;
    float transmission = 0.0f;
    float thickness = 0.0f;
    float ior = 1.5f;
    float iridescence = 0.0f;
    float iridescenceIor = 1.3f;
    float iridescenceThickness = 0.0f;
    float anisotropy = 0.0f;
    float anisotropyRotation = 0.0f;
    float subsurfaceMask = 0.0f;

    std::array<std::optional<MaterialTextureSource>, kMaterialTextureSlotCount> textures;
    // Serialized in key order. The key is the variant name.
    std::vector<std::pair<std::string, MaterialVariant>> variants;

    friend bool operator==(const MaterialSource&, const MaterialSource&) = default;
};

enum class MaterialIssueSeverity : std::uint8_t {
    Warning,
    Error,
};

struct MaterialValidationIssue {
    MaterialIssueSeverity severity = MaterialIssueSeverity::Error;
    std::string code;
    std::string message;
};

struct MaterialValidationReport {
    std::vector<MaterialValidationIssue> issues;

    [[nodiscard]] bool ok() const noexcept;
    [[nodiscard]] std::size_t errorCount() const noexcept;
    [[nodiscard]] std::size_t warningCount() const noexcept;
};

// Headless material source document used by the material editor. It owns one
// MaterialSource and supports full-step undo/redo plus `.hbnmaterial` load/save.
class MaterialDocument {
  public:
    explicit MaterialDocument(std::size_t undoLimit = 64);
    ~MaterialDocument();

    MaterialDocument(const MaterialDocument&) = delete;
    MaterialDocument& operator=(const MaterialDocument&) = delete;
    MaterialDocument(MaterialDocument&&) noexcept;
    MaterialDocument& operator=(MaterialDocument&&) noexcept;

    bool createNew(std::string name = "Material", std::string* error = nullptr);

    bool loadFromText(std::string_view text, std::string* error = nullptr);
    bool loadFromFile(std::string_view path, platform::IFileSystem& files,
                      std::string* error = nullptr);
    [[nodiscard]] std::string toText() const;
    bool saveToFile(std::string_view path, platform::IFileSystem& files,
                    std::string* error = nullptr) const;

    [[nodiscard]] bool isOpen() const noexcept;
    [[nodiscard]] bool isDirty() const noexcept;
    [[nodiscard]] const std::string& path() const noexcept;
    [[nodiscard]] const MaterialSource& source() const noexcept;

    [[nodiscard]] bool canUndo() const noexcept;
    [[nodiscard]] bool canRedo() const noexcept;
    bool undo();
    bool redo();
    void clearEditHistory();

    // Replaces all fields as one undo step. This is also the entry point for
    // compound edits such as the material editor's Apply button.
    bool setSource(MaterialSource source, std::string* error = nullptr);

    bool setName(std::string name, std::string* error = nullptr);
    bool setParent(std::string parent, std::string* error = nullptr);
    bool setType(MaterialSourceType type, std::string* error = nullptr);
    bool setAlphaMode(MaterialAlphaMode mode, std::string* error = nullptr);
    bool setDoubleSided(bool doubleSided, std::string* error = nullptr);
    bool setRenderQueue(std::int32_t renderQueue, std::string* error = nullptr);
    bool setBaseColor(Vec4 baseColor, std::string* error = nullptr);
    bool setMetallic(float metallic, std::string* error = nullptr);
    bool setRoughness(float roughness, std::string* error = nullptr);
    bool setEmissive(Vec3 emissive, std::string* error = nullptr);
    bool setEmissiveStrength(float strength, std::string* error = nullptr);
    bool setNormalScale(float scale, std::string* error = nullptr);
    bool setOcclusionStrength(float strength, std::string* error = nullptr);
    bool setAlphaCutoff(float cutoff, std::string* error = nullptr);
    bool setClearCoat(float value, std::string* error = nullptr);
    bool setClearCoatRoughness(float value, std::string* error = nullptr);
    bool setClearCoatNormalScale(float value, std::string* error = nullptr);
    bool setTransmission(float value, std::string* error = nullptr);
    bool setThickness(float value, std::string* error = nullptr);
    bool setIor(float value, std::string* error = nullptr);
    bool setIridescence(float value, std::string* error = nullptr);
    bool setIridescenceIor(float value, std::string* error = nullptr);
    bool setIridescenceThickness(float value, std::string* error = nullptr);
    bool setAnisotropy(float value, std::string* error = nullptr);
    bool setAnisotropyRotation(float value, std::string* error = nullptr);
    bool setSubsurfaceMask(float value, std::string* error = nullptr);
    bool setDiffusionProfile(std::string profile, std::string* error = nullptr);
    bool setMaskMapPacked(bool packed, std::string* error = nullptr);
    bool setFeatures(MaterialFeatureMask features, std::string* error = nullptr);
    bool setFeature(MaterialFeature feature, bool enabled, std::string* error = nullptr);
    bool setTexture(MaterialTextureSlot slot, std::optional<MaterialTextureSource> texture,
                    std::string* error = nullptr);
    bool setVariant(std::string name, MaterialVariant variant, std::string* error = nullptr);
    bool removeVariant(std::string_view name, std::string* error = nullptr);

    // Validates names, ranges, sampler enums, texture paths, feature bits and
    // variant keys. Errors block save; warnings do not.
    bool validate(MaterialValidationReport& report) const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::editor
