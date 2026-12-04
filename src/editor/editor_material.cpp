#include <hbn/editor/editor_material.hpp>

#include <hbn/platform/file_system.hpp>

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)
#include <parcel/assets/json.hpp>
#endif

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <span>
#include <string>
#include <string_view>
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

void addIssue(MaterialValidationReport& report, const MaterialIssueSeverity severity,
              std::string code, std::string message) {
    report.issues.push_back(MaterialValidationIssue{severity, std::move(code), std::move(message)});
}

bool finite(const float value) { return std::isfinite(value); }

bool inRange(const float value, const float minimum, const float maximum) {
    return finite(value) && value >= minimum && value <= maximum;
}

bool validVariantName(const std::string_view name) {
    if (name.empty() || name.size() > 64) {
        return false;
    }
    return std::all_of(name.begin(), name.end(), [](const char value) {
        const unsigned char character = static_cast<unsigned char>(value);
        return std::isalnum(character) != 0 || value == '_' || value == '.' || value == '-';
    });
}

bool validFeatureMask(const MaterialFeatureMask mask) {
    constexpr MaterialFeatureMask all =
        featureMask(MaterialFeature::ClearCoat) | featureMask(MaterialFeature::Transmission) |
        featureMask(MaterialFeature::Ior) | featureMask(MaterialFeature::Iridescence) |
        featureMask(MaterialFeature::Anisotropy) | featureMask(MaterialFeature::EmissiveStrength) |
        featureMask(MaterialFeature::Subsurface);
    return (mask & ~all) == 0;
}

void validateTexture(const std::optional<MaterialTextureSource>& texture, const std::string& path,
                     MaterialValidationReport& report) {
    if (!texture) {
        return;
    }
    if (texture->path.empty()) {
        addIssue(report, MaterialIssueSeverity::Error, "empty-texture-path",
                 path + ".path must not be empty");
    }
    if (texture->uvSet > 15) {
        addIssue(report, MaterialIssueSeverity::Error, "invalid-uv-set",
                 path + ".uvSet must be within [0, 15]");
    }
    if (static_cast<std::uint8_t>(texture->sampler.wrapS) >
            static_cast<std::uint8_t>(MaterialWrapMode::Mirror) ||
        static_cast<std::uint8_t>(texture->sampler.wrapT) >
            static_cast<std::uint8_t>(MaterialWrapMode::Mirror) ||
        static_cast<std::uint8_t>(texture->sampler.minFilter) >
            static_cast<std::uint8_t>(MaterialFilterMode::Nearest) ||
        static_cast<std::uint8_t>(texture->sampler.magFilter) >
            static_cast<std::uint8_t>(MaterialFilterMode::Nearest) ||
        static_cast<std::uint8_t>(texture->sampler.mipFilter) >
            static_cast<std::uint8_t>(MaterialFilterMode::Nearest)) {
        addIssue(report, MaterialIssueSeverity::Error, "invalid-sampler",
                 path + " has an invalid sampler enum");
    }
}

void validateRange(const float value, const float minimum, const float maximum,
                   const std::string& path, MaterialValidationReport& report) {
    if (!inRange(value, minimum, maximum)) {
        addIssue(report, MaterialIssueSeverity::Error, "invalid-range",
                 path + " must be within [" + std::to_string(minimum) + ", " +
                     std::to_string(maximum) + "]");
    }
}

void validateOptionalRange(const std::optional<float>& value, const float minimum,
                           const float maximum, const std::string& path,
                           MaterialValidationReport& report) {
    if (value) {
        validateRange(*value, minimum, maximum, path, report);
    }
}

void validateVariant(const std::string& name, const MaterialVariant& variant,
                     MaterialValidationReport& report) {
    if (!validVariantName(name)) {
        addIssue(report, MaterialIssueSeverity::Error, "invalid-variant-name",
                 "variant name '" + name + "' must match [A-Za-z0-9_.-]{1,64}");
    }
    if (variant.name && variant.name->empty()) {
        addIssue(report, MaterialIssueSeverity::Error, "empty-variant-name",
                 "variants." + name + ".name must not be empty");
    }
    validateOptionalRange(variant.metallic, 0.0f, 1.0f, "variants." + name + ".metallic", report);
    validateOptionalRange(variant.roughness, 0.0f, 1.0f, "variants." + name + ".roughness", report);
    validateOptionalRange(variant.occlusionStrength, 0.0f, 1.0f,
                          "variants." + name + ".occlusionStrength", report);
    validateOptionalRange(variant.alphaCutoff, 0.0f, 1.0f, "variants." + name + ".alphaCutoff",
                          report);
    if (variant.baseColor) {
        const Vec4& value = *variant.baseColor;
        if (!finite(value.x) || !finite(value.y) || !finite(value.z) || !finite(value.w)) {
            addIssue(report, MaterialIssueSeverity::Error, "invalid-number",
                     "variants." + name + ".baseColor must contain finite numbers");
        }
    }
    if (variant.emissive) {
        const Vec3& value = *variant.emissive;
        if (!finite(value.x) || !finite(value.y) || !finite(value.z)) {
            addIssue(report, MaterialIssueSeverity::Error, "invalid-number",
                     "variants." + name + ".emissive must contain finite numbers");
        }
    }
    for (const std::optional<float>& value : {variant.emissiveStrength, variant.normalScale}) {
        if (value && !finite(*value)) {
            addIssue(report, MaterialIssueSeverity::Error, "invalid-number",
                     "variants." + name + " contains a non-finite number");
        }
    }
    for (std::size_t slot = 0; slot < kMaterialTextureSlotCount; ++slot) {
        validateTexture(variant.textures[slot],
                        "variants." + name + ".textures[" + std::to_string(slot) + "]", report);
    }
}

void validateSource(const MaterialSource& source, MaterialValidationReport& report) {
    if (source.name.empty()) {
        addIssue(report, MaterialIssueSeverity::Error, "empty-name",
                 "material name must not be empty");
    }
    if (!finite(source.baseColor.x) || !finite(source.baseColor.y) || !finite(source.baseColor.z) ||
        !finite(source.baseColor.w)) {
        addIssue(report, MaterialIssueSeverity::Error, "invalid-number",
                 "baseColor must contain finite numbers");
    }
    if (!finite(source.emissive.x) || !finite(source.emissive.y) || !finite(source.emissive.z)) {
        addIssue(report, MaterialIssueSeverity::Error, "invalid-number",
                 "emissive must contain finite numbers");
    }
    validateRange(source.metallic, 0.0f, 1.0f, "metallic", report);
    validateRange(source.roughness, 0.0f, 1.0f, "roughness", report);
    validateRange(source.occlusionStrength, 0.0f, 1.0f, "occlusionStrength", report);
    validateRange(source.alphaCutoff, 0.0f, 1.0f, "alphaCutoff", report);
    validateRange(source.clearCoat, 0.0f, 1.0f, "clearCoat", report);
    validateRange(source.clearCoatRoughness, 0.0f, 1.0f, "clearCoatRoughness", report);
    validateRange(source.transmission, 0.0f, 1.0f, "transmission", report);
    validateRange(source.iridescence, 0.0f, 1.0f, "iridescence", report);
    validateRange(source.subsurfaceMask, 0.0f, 1.0f, "subsurfaceMask", report);
    if (!finite(source.ior) || source.ior <= 0.0f) {
        addIssue(report, MaterialIssueSeverity::Error, "invalid-ior", "ior must be greater than 0");
    }
    for (const float value :
         {source.emissiveStrength, source.normalScale, source.clearCoatNormalScale,
          source.thickness, source.iridescenceIor, source.iridescenceThickness, source.anisotropy,
          source.anisotropyRotation}) {
        if (!finite(value)) {
            addIssue(report, MaterialIssueSeverity::Error, "invalid-number",
                     "material contains a non-finite number");
            break;
        }
    }
    if (!validFeatureMask(source.features)) {
        addIssue(report, MaterialIssueSeverity::Error, "invalid-features",
                 "features contains unknown bits");
    }
    for (std::size_t slot = 0; slot < kMaterialTextureSlotCount; ++slot) {
        validateTexture(source.textures[slot], "textures[" + std::to_string(slot) + "]", report);
    }
    std::vector<std::string> variantNames;
    for (const auto& [name, variant] : source.variants) {
        if (std::find(variantNames.begin(), variantNames.end(), name) != variantNames.end()) {
            addIssue(report, MaterialIssueSeverity::Error, "duplicate-variant",
                     "variant '" + name + "' is duplicated");
        } else {
            variantNames.push_back(name);
        }
        validateVariant(name, variant, report);
    }
}

#if defined(HBN_EDITOR_HAS_PARCEL_JSON)

using Json = parcel::assets::JsonValue;

Json makeObject() {
    Json value;
    value.type = parcel::assets::JsonType::Object;
    return value;
}

Json makeArray() {
    Json value;
    value.type = parcel::assets::JsonType::Array;
    return value;
}

Json makeString(std::string value) {
    Json result;
    result.type = parcel::assets::JsonType::String;
    result.string_value = std::move(value);
    return result;
}

Json makeNumber(const double value) {
    Json result;
    result.type = parcel::assets::JsonType::Number;
    result.number_value = value;
    return result;
}

Json makeBool(const bool value) {
    Json result;
    result.type = parcel::assets::JsonType::Bool;
    result.bool_value = value;
    return result;
}

void addMember(Json& object, std::string key, Json value) {
    object.object_value.emplace_back(std::move(key), std::move(value));
}

bool readString(const Json& value, std::string& out, const std::string& path, std::string* error) {
    if (!value.IsString()) {
        setError(error, path + " must be a string");
        return false;
    }
    out = value.string_value;
    return true;
}

bool readBool(const Json& value, bool& out, const std::string& path, std::string* error) {
    if (!value.IsBool()) {
        setError(error, path + " must be a boolean");
        return false;
    }
    out = value.bool_value;
    return true;
}

bool readNumber(const Json& value, double& out, const std::string& path, std::string* error) {
    if (!value.IsNumber() || !std::isfinite(value.number_value)) {
        setError(error, path + " must be a finite number");
        return false;
    }
    out = value.number_value;
    return true;
}

bool readFloat(const Json& value, float& out, const std::string& path, std::string* error) {
    double number = 0.0;
    if (!readNumber(value, number, path, error)) {
        return false;
    }
    if (number < -std::numeric_limits<float>::max() || number > std::numeric_limits<float>::max()) {
        setError(error, path + " is outside the float range");
        return false;
    }
    out = static_cast<float>(number);
    return true;
}

bool readInt32(const Json& value, std::int32_t& out, const std::string& path, std::string* error) {
    double number = 0.0;
    if (!readNumber(value, number, path, error)) {
        return false;
    }
    if (std::floor(number) != number || number < std::numeric_limits<std::int32_t>::min() ||
        number > std::numeric_limits<std::int32_t>::max()) {
        setError(error, path + " must be an int32");
        return false;
    }
    out = static_cast<std::int32_t>(number);
    return true;
}

bool readVec3(const Json& value, Vec3& out, const std::string& path, std::string* error) {
    if (!value.IsArray() || value.array_value.size() != 3) {
        setError(error, path + " must be an array of 3 numbers");
        return false;
    }
    return readFloat(value.array_value[0], out.x, path + "[0]", error) &&
           readFloat(value.array_value[1], out.y, path + "[1]", error) &&
           readFloat(value.array_value[2], out.z, path + "[2]", error);
}

bool readVec4(const Json& value, Vec4& out, const std::string& path, std::string* error) {
    if (!value.IsArray() || value.array_value.size() != 4) {
        setError(error, path + " must be an array of 4 numbers");
        return false;
    }
    return readFloat(value.array_value[0], out.x, path + "[0]", error) &&
           readFloat(value.array_value[1], out.y, path + "[1]", error) &&
           readFloat(value.array_value[2], out.z, path + "[2]", error) &&
           readFloat(value.array_value[3], out.w, path + "[3]", error);
}

bool rejectUnknown(const Json& object, const std::initializer_list<std::string_view> allowed,
                   const std::string& path, std::string* error) {
    for (const auto& [key, ignored] : object.object_value) {
        (void)ignored;
        if (std::find(allowed.begin(), allowed.end(), std::string_view{key}) == allowed.end()) {
            setError(error, path + " contains unknown field '" + key + "'");
            return false;
        }
    }
    return true;
}

bool readType(const Json& value, MaterialSourceType& out, const std::string& path,
              std::string* error) {
    std::string text;
    if (!readString(value, text, path, error)) {
        return false;
    }
    if (text == "lit") {
        out = MaterialSourceType::Lit;
        return true;
    }
    if (text == "unlit") {
        out = MaterialSourceType::Unlit;
        return true;
    }
    setError(error, path + " must be 'lit' or 'unlit'");
    return false;
}

bool readAlphaMode(const Json& value, MaterialAlphaMode& out, const std::string& path,
                   std::string* error) {
    std::string text;
    if (!readString(value, text, path, error)) {
        return false;
    }
    if (text == "opaque") {
        out = MaterialAlphaMode::Opaque;
        return true;
    }
    if (text == "mask") {
        out = MaterialAlphaMode::Mask;
        return true;
    }
    if (text == "blend") {
        out = MaterialAlphaMode::Blend;
        return true;
    }
    setError(error, path + " must be 'opaque', 'mask' or 'blend'");
    return false;
}

bool readWrapMode(const Json& value, MaterialWrapMode& out, const std::string& path,
                  std::string* error) {
    std::string text;
    if (!readString(value, text, path, error)) {
        return false;
    }
    if (text == "clamp") {
        out = MaterialWrapMode::Clamp;
        return true;
    }
    if (text == "repeat") {
        out = MaterialWrapMode::Repeat;
        return true;
    }
    if (text == "mirror") {
        out = MaterialWrapMode::Mirror;
        return true;
    }
    setError(error, path + " must be 'clamp', 'repeat' or 'mirror'");
    return false;
}

bool readFilterMode(const Json& value, MaterialFilterMode& out, const std::string& path,
                    std::string* error) {
    std::string text;
    if (!readString(value, text, path, error)) {
        return false;
    }
    if (text == "linear") {
        out = MaterialFilterMode::Linear;
        return true;
    }
    if (text == "nearest") {
        out = MaterialFilterMode::Nearest;
        return true;
    }
    setError(error, path + " must be 'linear' or 'nearest'");
    return false;
}

std::optional<MaterialFeature> featureFromName(const std::string_view name) {
    if (name == "clearCoat")
        return MaterialFeature::ClearCoat;
    if (name == "transmission")
        return MaterialFeature::Transmission;
    if (name == "ior")
        return MaterialFeature::Ior;
    if (name == "iridescence")
        return MaterialFeature::Iridescence;
    if (name == "anisotropy")
        return MaterialFeature::Anisotropy;
    if (name == "emissiveStrength")
        return MaterialFeature::EmissiveStrength;
    if (name == "subsurface")
        return MaterialFeature::Subsurface;
    return std::nullopt;
}

std::string_view featureName(const MaterialFeature feature) {
    switch (feature) {
    case MaterialFeature::ClearCoat:
        return "clearCoat";
    case MaterialFeature::Transmission:
        return "transmission";
    case MaterialFeature::Ior:
        return "ior";
    case MaterialFeature::Iridescence:
        return "iridescence";
    case MaterialFeature::Anisotropy:
        return "anisotropy";
    case MaterialFeature::EmissiveStrength:
        return "emissiveStrength";
    case MaterialFeature::Subsurface:
        return "subsurface";
    }
    return {};
}

std::optional<MaterialTextureSlot> textureSlotFromName(const std::string_view name) {
    if (name == "baseColor")
        return MaterialTextureSlot::BaseColor;
    if (name == "metallicRoughness")
        return MaterialTextureSlot::MetallicRoughness;
    if (name == "normal")
        return MaterialTextureSlot::Normal;
    if (name == "occlusion")
        return MaterialTextureSlot::Occlusion;
    if (name == "emissive")
        return MaterialTextureSlot::Emissive;
    return std::nullopt;
}

std::string_view textureSlotName(const MaterialTextureSlot slot) {
    switch (slot) {
    case MaterialTextureSlot::BaseColor:
        return "baseColor";
    case MaterialTextureSlot::MetallicRoughness:
        return "metallicRoughness";
    case MaterialTextureSlot::Normal:
        return "normal";
    case MaterialTextureSlot::Occlusion:
        return "occlusion";
    case MaterialTextureSlot::Emissive:
        return "emissive";
    case MaterialTextureSlot::Count:
        break;
    }
    return {};
}

bool readTexture(const Json& value, MaterialTextureSource& out, const std::string& path,
                 std::string* error) {
    if (!value.IsObject()) {
        setError(error, path + " must be an object");
        return false;
    }
    if (!rejectUnknown(
            value,
            {"path", "uvSet", "variant", "wrapS", "wrapT", "minFilter", "magFilter", "mipFilter"},
            path, error)) {
        return false;
    }
    const Json* pathValue = value.Find("path");
    if (pathValue == nullptr) {
        setError(error, path + ".path is required");
        return false;
    }
    if (!readString(*pathValue, out.path, path + ".path", error)) {
        return false;
    }
    if (out.path.empty()) {
        setError(error, path + ".path must not be empty");
        return false;
    }
    if (const Json* uv = value.Find("uvSet")) {
        std::int32_t number = 0;
        if (!readInt32(*uv, number, path + ".uvSet", error)) {
            return false;
        }
        if (number < 0 || number > 15) {
            setError(error, path + ".uvSet must be within [0, 15]");
            return false;
        }
        out.uvSet = static_cast<std::uint32_t>(number);
    }
    if (const Json* variant = value.Find("variant")) {
        if (!readString(*variant, out.variant, path + ".variant", error)) {
            return false;
        }
    }
    if (const Json* wrap = value.Find("wrapS")) {
        if (!readWrapMode(*wrap, out.sampler.wrapS, path + ".wrapS", error)) {
            return false;
        }
    }
    if (const Json* wrap = value.Find("wrapT")) {
        if (!readWrapMode(*wrap, out.sampler.wrapT, path + ".wrapT", error)) {
            return false;
        }
    }
    if (const Json* filter = value.Find("minFilter")) {
        if (!readFilterMode(*filter, out.sampler.minFilter, path + ".minFilter", error)) {
            return false;
        }
    }
    if (const Json* filter = value.Find("magFilter")) {
        if (!readFilterMode(*filter, out.sampler.magFilter, path + ".magFilter", error)) {
            return false;
        }
    }
    if (const Json* filter = value.Find("mipFilter")) {
        if (!readFilterMode(*filter, out.sampler.mipFilter, path + ".mipFilter", error)) {
            return false;
        }
    }
    return true;
}

bool readTextureMap(
    const Json& value,
    std::array<std::optional<MaterialTextureSource>, kMaterialTextureSlotCount>& out,
    const std::string& path, std::string* error) {
    if (!value.IsObject()) {
        setError(error, path + " must be an object");
        return false;
    }
    std::array<bool, kMaterialTextureSlotCount> seen{};
    for (const auto& [key, item] : value.object_value) {
        const std::optional<MaterialTextureSlot> slot = textureSlotFromName(key);
        if (!slot) {
            setError(error, path + " contains unknown texture slot '" + key + "'");
            return false;
        }
        const std::size_t index = static_cast<std::size_t>(*slot);
        if (seen[index]) {
            setError(error, path + " contains duplicate texture slot '" + key + "'");
            return false;
        }
        seen[index] = true;
        MaterialTextureSource texture;
        if (!readTexture(item, texture, path + "." + key, error)) {
            return false;
        }
        out[index] = std::move(texture);
    }
    return true;
}

bool readVariant(const Json& value, MaterialVariant& out, const std::string& path,
                 std::string* error) {
    if (!value.IsObject()) {
        setError(error, path + " must be an object");
        return false;
    }
    if (!rejectUnknown(value,
                       {"name", "type", "alphaMode", "doubleSided", "renderQueue", "baseColor",
                        "metallic", "roughness", "emissive", "emissiveStrength", "normalScale",
                        "occlusionStrength", "alphaCutoff", "textures"},
                       path, error)) {
        return false;
    }
    if (const Json* item = value.Find("name")) {
        std::string text;
        if (!readString(*item, text, path + ".name", error))
            return false;
        out.name = std::move(text);
    }
    if (const Json* item = value.Find("type")) {
        MaterialSourceType type = MaterialSourceType::Lit;
        if (!readType(*item, type, path + ".type", error))
            return false;
        out.type = type;
    }
    if (const Json* item = value.Find("alphaMode")) {
        MaterialAlphaMode mode = MaterialAlphaMode::Opaque;
        if (!readAlphaMode(*item, mode, path + ".alphaMode", error))
            return false;
        out.alphaMode = mode;
    }
    if (const Json* item = value.Find("doubleSided")) {
        bool flag = false;
        if (!readBool(*item, flag, path + ".doubleSided", error))
            return false;
        out.doubleSided = flag;
    }
    if (const Json* item = value.Find("renderQueue")) {
        std::int32_t number = 0;
        if (!readInt32(*item, number, path + ".renderQueue", error))
            return false;
        out.renderQueue = number;
    }
    if (const Json* item = value.Find("baseColor")) {
        Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
        if (!readVec4(*item, color, path + ".baseColor", error))
            return false;
        out.baseColor = color;
    }
    if (const Json* item = value.Find("metallic")) {
        float number = 0.0f;
        if (!readFloat(*item, number, path + ".metallic", error))
            return false;
        out.metallic = number;
    }
    if (const Json* item = value.Find("roughness")) {
        float number = 0.0f;
        if (!readFloat(*item, number, path + ".roughness", error))
            return false;
        out.roughness = number;
    }
    if (const Json* item = value.Find("emissive")) {
        Vec3 color{};
        if (!readVec3(*item, color, path + ".emissive", error))
            return false;
        out.emissive = color;
    }
    if (const Json* item = value.Find("emissiveStrength")) {
        float number = 0.0f;
        if (!readFloat(*item, number, path + ".emissiveStrength", error))
            return false;
        out.emissiveStrength = number;
    }
    if (const Json* item = value.Find("normalScale")) {
        float number = 0.0f;
        if (!readFloat(*item, number, path + ".normalScale", error))
            return false;
        out.normalScale = number;
    }
    if (const Json* item = value.Find("occlusionStrength")) {
        float number = 0.0f;
        if (!readFloat(*item, number, path + ".occlusionStrength", error))
            return false;
        out.occlusionStrength = number;
    }
    if (const Json* item = value.Find("alphaCutoff")) {
        float number = 0.0f;
        if (!readFloat(*item, number, path + ".alphaCutoff", error))
            return false;
        out.alphaCutoff = number;
    }
    if (const Json* item = value.Find("textures")) {
        if (!readTextureMap(*item, out.textures, path + ".textures", error))
            return false;
    }
    return true;
}

Json writeVec3(const Vec3& value) {
    Json array = makeArray();
    array.array_value.push_back(makeNumber(value.x));
    array.array_value.push_back(makeNumber(value.y));
    array.array_value.push_back(makeNumber(value.z));
    return array;
}

Json writeVec4(const Vec4& value) {
    Json array = makeArray();
    array.array_value.push_back(makeNumber(value.x));
    array.array_value.push_back(makeNumber(value.y));
    array.array_value.push_back(makeNumber(value.z));
    array.array_value.push_back(makeNumber(value.w));
    return array;
}

Json writeTexture(const MaterialTextureSource& texture) {
    Json object = makeObject();
    addMember(object, "path", makeString(texture.path));
    if (texture.uvSet != 0) {
        addMember(object, "uvSet", makeNumber(texture.uvSet));
    }
    if (!texture.variant.empty()) {
        addMember(object, "variant", makeString(texture.variant));
    }
    addMember(object, "wrapS",
              makeString(texture.sampler.wrapS == MaterialWrapMode::Repeat   ? "repeat"
                         : texture.sampler.wrapS == MaterialWrapMode::Mirror ? "mirror"
                                                                             : "clamp"));
    addMember(object, "wrapT",
              makeString(texture.sampler.wrapT == MaterialWrapMode::Repeat   ? "repeat"
                         : texture.sampler.wrapT == MaterialWrapMode::Mirror ? "mirror"
                                                                             : "clamp"));
    addMember(object, "minFilter",
              makeString(texture.sampler.minFilter == MaterialFilterMode::Nearest ? "nearest"
                                                                                  : "linear"));
    addMember(object, "magFilter",
              makeString(texture.sampler.magFilter == MaterialFilterMode::Nearest ? "nearest"
                                                                                  : "linear"));
    addMember(object, "mipFilter",
              makeString(texture.sampler.mipFilter == MaterialFilterMode::Nearest ? "nearest"
                                                                                  : "linear"));
    return object;
}

Json writeTextureMap(
    const std::array<std::optional<MaterialTextureSource>, kMaterialTextureSlotCount>& textures) {
    Json object = makeObject();
    for (std::size_t slot = 0; slot < kMaterialTextureSlotCount; ++slot) {
        if (textures[slot]) {
            addMember(object, std::string(textureSlotName(static_cast<MaterialTextureSlot>(slot))),
                      writeTexture(*textures[slot]));
        }
    }
    return object;
}

Json writeFeatures(const MaterialFeatureMask mask) {
    Json array = makeArray();
    constexpr MaterialFeature features[] = {
        MaterialFeature::ClearCoat,  MaterialFeature::Transmission,
        MaterialFeature::Ior,        MaterialFeature::Iridescence,
        MaterialFeature::Anisotropy, MaterialFeature::EmissiveStrength,
        MaterialFeature::Subsurface,
    };
    for (const MaterialFeature feature : features) {
        if ((mask & featureMask(feature)) != 0) {
            array.array_value.push_back(makeString(std::string(featureName(feature))));
        }
    }
    return array;
}

Json writeVariant(const MaterialVariant& variant) {
    Json object = makeObject();
    if (variant.name)
        addMember(object, "name", makeString(*variant.name));
    if (variant.type) {
        addMember(object, "type",
                  makeString(*variant.type == MaterialSourceType::Unlit ? "unlit" : "lit"));
    }
    if (variant.alphaMode) {
        const char* text = *variant.alphaMode == MaterialAlphaMode::Mask    ? "mask"
                           : *variant.alphaMode == MaterialAlphaMode::Blend ? "blend"
                                                                            : "opaque";
        addMember(object, "alphaMode", makeString(text));
    }
    if (variant.doubleSided)
        addMember(object, "doubleSided", makeBool(*variant.doubleSided));
    if (variant.renderQueue)
        addMember(object, "renderQueue", makeNumber(*variant.renderQueue));
    if (variant.baseColor)
        addMember(object, "baseColor", writeVec4(*variant.baseColor));
    if (variant.metallic)
        addMember(object, "metallic", makeNumber(*variant.metallic));
    if (variant.roughness)
        addMember(object, "roughness", makeNumber(*variant.roughness));
    if (variant.emissive)
        addMember(object, "emissive", writeVec3(*variant.emissive));
    if (variant.emissiveStrength) {
        addMember(object, "emissiveStrength", makeNumber(*variant.emissiveStrength));
    }
    if (variant.normalScale)
        addMember(object, "normalScale", makeNumber(*variant.normalScale));
    if (variant.occlusionStrength) {
        addMember(object, "occlusionStrength", makeNumber(*variant.occlusionStrength));
    }
    if (variant.alphaCutoff)
        addMember(object, "alphaCutoff", makeNumber(*variant.alphaCutoff));
    if (std::any_of(variant.textures.begin(), variant.textures.end(),
                    [](const auto& texture) { return texture.has_value(); })) {
        addMember(object, "textures", writeTextureMap(variant.textures));
    }
    return object;
}

bool parseSource(const Json& root, MaterialSource& out, std::string* error) {
    if (!root.IsObject()) {
        setError(error, "material root must be an object");
        return false;
    }
    if (!rejectUnknown(root,
                       {"schema",
                        "name",
                        "parent",
                        "type",
                        "alphaMode",
                        "doubleSided",
                        "renderQueue",
                        "baseColor",
                        "metallic",
                        "roughness",
                        "emissive",
                        "emissiveStrength",
                        "normalScale",
                        "occlusionStrength",
                        "alphaCutoff",
                        "diffusionProfile",
                        "maskMapPacked",
                        "features",
                        "clearCoat",
                        "clearCoatRoughness",
                        "clearCoatNormalScale",
                        "transmission",
                        "thickness",
                        "ior",
                        "iridescence",
                        "iridescenceIor",
                        "iridescenceThickness",
                        "anisotropy",
                        "anisotropyRotation",
                        "subsurfaceMask",
                        "textures",
                        "variants"},
                       "material", error)) {
        return false;
    }
    if (const Json* schema = root.Find("schema")) {
        std::int32_t version = 0;
        if (!readInt32(*schema, version, "schema", error)) {
            return false;
        }
        if (version != 1) {
            setError(error, "schema must be 1");
            return false;
        }
    }
    if (const Json* item = root.Find("name")) {
        if (!readString(*item, out.name, "name", error))
            return false;
    }
    if (const Json* item = root.Find("parent")) {
        if (!readString(*item, out.parent, "parent", error))
            return false;
        if (out.parent.empty()) {
            setError(error, "parent must not be empty");
            return false;
        }
    }
    if (const Json* item = root.Find("type")) {
        if (!readType(*item, out.type, "type", error))
            return false;
    }
    if (const Json* item = root.Find("alphaMode")) {
        if (!readAlphaMode(*item, out.alphaMode, "alphaMode", error))
            return false;
    }
    if (const Json* item = root.Find("doubleSided")) {
        if (!readBool(*item, out.doubleSided, "doubleSided", error))
            return false;
    }
    if (const Json* item = root.Find("renderQueue")) {
        if (!readInt32(*item, out.renderQueue, "renderQueue", error))
            return false;
    }
    if (const Json* item = root.Find("baseColor")) {
        if (!readVec4(*item, out.baseColor, "baseColor", error))
            return false;
    }
    if (const Json* item = root.Find("metallic")) {
        if (!readFloat(*item, out.metallic, "metallic", error))
            return false;
    }
    if (const Json* item = root.Find("roughness")) {
        if (!readFloat(*item, out.roughness, "roughness", error))
            return false;
    }
    if (const Json* item = root.Find("emissive")) {
        if (!readVec3(*item, out.emissive, "emissive", error))
            return false;
    }
    if (const Json* item = root.Find("emissiveStrength")) {
        if (!readFloat(*item, out.emissiveStrength, "emissiveStrength", error))
            return false;
    }
    if (const Json* item = root.Find("normalScale")) {
        if (!readFloat(*item, out.normalScale, "normalScale", error))
            return false;
    }
    if (const Json* item = root.Find("occlusionStrength")) {
        if (!readFloat(*item, out.occlusionStrength, "occlusionStrength", error))
            return false;
    }
    if (const Json* item = root.Find("alphaCutoff")) {
        if (!readFloat(*item, out.alphaCutoff, "alphaCutoff", error))
            return false;
    }
    if (const Json* item = root.Find("diffusionProfile")) {
        if (!readString(*item, out.diffusionProfile, "diffusionProfile", error))
            return false;
    }
    if (const Json* item = root.Find("maskMapPacked")) {
        if (!readBool(*item, out.maskMapPacked, "maskMapPacked", error))
            return false;
    }
    if (const Json* item = root.Find("features")) {
        if (!item->IsArray()) {
            setError(error, "features must be an array");
            return false;
        }
        for (const Json& feature : item->array_value) {
            std::string name;
            if (!readString(feature, name, "features[]", error))
                return false;
            const std::optional<MaterialFeature> parsed = featureFromName(name);
            if (!parsed) {
                setError(error, "features contains unknown feature '" + name + "'");
                return false;
            }
            out.features |= featureMask(*parsed);
        }
    }
    if (const Json* item = root.Find("clearCoat")) {
        if (!readFloat(*item, out.clearCoat, "clearCoat", error))
            return false;
    }
    if (const Json* item = root.Find("clearCoatRoughness")) {
        if (!readFloat(*item, out.clearCoatRoughness, "clearCoatRoughness", error))
            return false;
    }
    if (const Json* item = root.Find("clearCoatNormalScale")) {
        if (!readFloat(*item, out.clearCoatNormalScale, "clearCoatNormalScale", error))
            return false;
    }
    if (const Json* item = root.Find("transmission")) {
        if (!readFloat(*item, out.transmission, "transmission", error))
            return false;
    }
    if (const Json* item = root.Find("thickness")) {
        if (!readFloat(*item, out.thickness, "thickness", error))
            return false;
    }
    if (const Json* item = root.Find("ior")) {
        if (!readFloat(*item, out.ior, "ior", error))
            return false;
    }
    if (const Json* item = root.Find("iridescence")) {
        if (!readFloat(*item, out.iridescence, "iridescence", error))
            return false;
    }
    if (const Json* item = root.Find("iridescenceIor")) {
        if (!readFloat(*item, out.iridescenceIor, "iridescenceIor", error))
            return false;
    }
    if (const Json* item = root.Find("iridescenceThickness")) {
        if (!readFloat(*item, out.iridescenceThickness, "iridescenceThickness", error))
            return false;
    }
    if (const Json* item = root.Find("anisotropy")) {
        if (!readFloat(*item, out.anisotropy, "anisotropy", error))
            return false;
    }
    if (const Json* item = root.Find("anisotropyRotation")) {
        if (!readFloat(*item, out.anisotropyRotation, "anisotropyRotation", error))
            return false;
    }
    if (const Json* item = root.Find("subsurfaceMask")) {
        if (!readFloat(*item, out.subsurfaceMask, "subsurfaceMask", error))
            return false;
    }
    if (const Json* item = root.Find("textures")) {
        if (!readTextureMap(*item, out.textures, "textures", error))
            return false;
    }
    if (const Json* item = root.Find("variants")) {
        if (!item->IsObject()) {
            setError(error, "variants must be an object");
            return false;
        }
        std::vector<std::string> names;
        for (const auto& [key, variantValue] : item->object_value) {
            if (!validVariantName(key)) {
                setError(error, "variant name '" + key + "' must match [A-Za-z0-9_.-]{1,64}");
                return false;
            }
            if (std::find(names.begin(), names.end(), key) != names.end()) {
                setError(error, "variant '" + key + "' is duplicated");
                return false;
            }
            names.push_back(key);
            MaterialVariant variant;
            if (!readVariant(variantValue, variant, "variants." + key, error))
                return false;
            out.variants.emplace_back(key, std::move(variant));
        }
    }
    MaterialValidationReport report;
    validateSource(out, report);
    if (!report.ok()) {
        for (const MaterialValidationIssue& issue : report.issues) {
            if (issue.severity == MaterialIssueSeverity::Error) {
                setError(error, issue.message);
                return false;
            }
        }
    }
    return true;
}

std::string serializeSource(const MaterialSource& source) {
    Json root = makeObject();
    addMember(root, "schema", makeNumber(1));
    addMember(root, "name", makeString(source.name));
    if (!source.parent.empty()) {
        addMember(root, "parent", makeString(source.parent));
    }
    addMember(root, "type", makeString(source.type == MaterialSourceType::Unlit ? "unlit" : "lit"));
    addMember(root, "alphaMode",
              makeString(source.alphaMode == MaterialAlphaMode::Mask    ? "mask"
                         : source.alphaMode == MaterialAlphaMode::Blend ? "blend"
                                                                        : "opaque"));
    addMember(root, "doubleSided", makeBool(source.doubleSided));
    addMember(root, "renderQueue", makeNumber(source.renderQueue));
    addMember(root, "baseColor", writeVec4(source.baseColor));
    addMember(root, "metallic", makeNumber(source.metallic));
    addMember(root, "roughness", makeNumber(source.roughness));
    addMember(root, "emissive", writeVec3(source.emissive));
    addMember(root, "emissiveStrength", makeNumber(source.emissiveStrength));
    addMember(root, "normalScale", makeNumber(source.normalScale));
    addMember(root, "occlusionStrength", makeNumber(source.occlusionStrength));
    addMember(root, "alphaCutoff", makeNumber(source.alphaCutoff));
    if (!source.diffusionProfile.empty()) {
        addMember(root, "diffusionProfile", makeString(source.diffusionProfile));
    }
    addMember(root, "maskMapPacked", makeBool(source.maskMapPacked));
    if (source.features != 0) {
        addMember(root, "features", writeFeatures(source.features));
    }
    addMember(root, "clearCoat", makeNumber(source.clearCoat));
    addMember(root, "clearCoatRoughness", makeNumber(source.clearCoatRoughness));
    addMember(root, "clearCoatNormalScale", makeNumber(source.clearCoatNormalScale));
    addMember(root, "transmission", makeNumber(source.transmission));
    addMember(root, "thickness", makeNumber(source.thickness));
    addMember(root, "ior", makeNumber(source.ior));
    addMember(root, "iridescence", makeNumber(source.iridescence));
    addMember(root, "iridescenceIor", makeNumber(source.iridescenceIor));
    addMember(root, "iridescenceThickness", makeNumber(source.iridescenceThickness));
    addMember(root, "anisotropy", makeNumber(source.anisotropy));
    addMember(root, "anisotropyRotation", makeNumber(source.anisotropyRotation));
    addMember(root, "subsurfaceMask", makeNumber(source.subsurfaceMask));
    if (std::any_of(source.textures.begin(), source.textures.end(),
                    [](const auto& texture) { return texture.has_value(); })) {
        addMember(root, "textures", writeTextureMap(source.textures));
    }
    if (!source.variants.empty()) {
        std::vector<std::pair<std::string, MaterialVariant>> variants = source.variants;
        std::sort(variants.begin(), variants.end(),
                  [](const auto& left, const auto& right) { return left.first < right.first; });
        Json variantObject = makeObject();
        for (const auto& [name, variant] : variants) {
            addMember(variantObject, name, writeVariant(variant));
        }
        addMember(root, "variants", std::move(variantObject));
    }
    return parcel::assets::SerializeJson(root, true);
}

#endif

} // namespace

bool MaterialValidationReport::ok() const noexcept { return errorCount() == 0; }

std::size_t MaterialValidationReport::errorCount() const noexcept {
    return static_cast<std::size_t>(
        std::count_if(issues.begin(), issues.end(), [](const auto& issue) {
            return issue.severity == MaterialIssueSeverity::Error;
        }));
}

std::size_t MaterialValidationReport::warningCount() const noexcept {
    return static_cast<std::size_t>(
        std::count_if(issues.begin(), issues.end(), [](const auto& issue) {
            return issue.severity == MaterialIssueSeverity::Warning;
        }));
}

struct MaterialDocument::Impl {
    struct Snapshot {
        MaterialSource source;
    };

    MaterialSource source;
    std::string path;
    std::size_t undoLimit = 64;
    std::vector<Snapshot> undo;
    std::vector<Snapshot> redo;
    bool open = false;
    bool dirty = false;

    bool beginEdit(std::string* error) {
        if (!open) {
            setError(error, "no material document is open");
            return false;
        }
        if (undoLimit > 0) {
            undo.push_back(Snapshot{source});
            if (undo.size() > undoLimit) {
                undo.erase(undo.begin());
            }
        }
        redo.clear();
        return true;
    }

    bool apply(MaterialSource next, std::string* error) {
        if (!open) {
            setError(error, "no material document is open");
            return false;
        }
        MaterialValidationReport report;
        validateSource(next, report);
        if (!report.ok()) {
            for (const MaterialValidationIssue& issue : report.issues) {
                if (issue.severity == MaterialIssueSeverity::Error) {
                    setError(error, issue.message);
                    return false;
                }
            }
            return false;
        }
        if (next == source) {
            clearError(error);
            return true;
        }
        if (!beginEdit(error)) {
            return false;
        }
        source = std::move(next);
        dirty = true;
        clearError(error);
        return true;
    }
};

MaterialDocument::MaterialDocument(const std::size_t undoLimit) : impl_(std::make_unique<Impl>()) {
    impl_->undoLimit = undoLimit;
}

MaterialDocument::~MaterialDocument() = default;

MaterialDocument::MaterialDocument(MaterialDocument&&) noexcept = default;

MaterialDocument& MaterialDocument::operator=(MaterialDocument&&) noexcept = default;

bool MaterialDocument::createNew(std::string name, std::string* error) {
    if (name.empty()) {
        name = "Material";
    }
    MaterialSource source;
    source.name = std::move(name);
    MaterialValidationReport report;
    validateSource(source, report);
    if (!report.ok()) {
        for (const MaterialValidationIssue& issue : report.issues) {
            if (issue.severity == MaterialIssueSeverity::Error) {
                setError(error, issue.message);
                return false;
            }
        }
    }
    impl_->source = std::move(source);
    impl_->path.clear();
    impl_->undo.clear();
    impl_->redo.clear();
    impl_->open = true;
    impl_->dirty = false;
    clearError(error);
    return true;
}

bool MaterialDocument::loadFromText(const std::string_view text, std::string* error) {
#if !defined(HBN_EDITOR_HAS_PARCEL_JSON)
    (void)text;
    setError(error, "Parcel JSON runtime is unavailable");
    return false;
#else
    auto parsed = parcel::assets::ParseJson(text);
    if (!parsed) {
        setError(error, "material JSON: " + parsed.GetError().ToString());
        return false;
    }
    MaterialSource source;
    if (!parseSource(parsed.Value(), source, error)) {
        return false;
    }
    impl_->source = std::move(source);
    impl_->path.clear();
    impl_->undo.clear();
    impl_->redo.clear();
    impl_->open = true;
    impl_->dirty = false;
    clearError(error);
    return true;
#endif
}

bool MaterialDocument::loadFromFile(const std::string_view path, platform::IFileSystem& files,
                                    std::string* error) {
    if (path.empty()) {
        setError(error, "material path is empty");
        return false;
    }
    const auto bytes = files.readFile(path);
    if (!bytes) {
        setError(error, "failed to read material: " + bytes.error());
        return false;
    }
    const std::string_view text(reinterpret_cast<const char*>(bytes.value().data()),
                                bytes.value().size());
    if (!loadFromText(text, error)) {
        return false;
    }
    impl_->path = std::string(path);
    clearError(error);
    return true;
}

std::string MaterialDocument::toText() const {
#if !defined(HBN_EDITOR_HAS_PARCEL_JSON)
    return {};
#else
    if (!impl_->open) {
        return {};
    }
    return serializeSource(impl_->source);
#endif
}

bool MaterialDocument::saveToFile(const std::string_view path, platform::IFileSystem& files,
                                  std::string* error) const {
    if (!impl_->open) {
        setError(error, "no material document is open");
        return false;
    }
    MaterialValidationReport report;
    validateSource(impl_->source, report);
    if (!report.ok()) {
        for (const MaterialValidationIssue& issue : report.issues) {
            if (issue.severity == MaterialIssueSeverity::Error) {
                setError(error, issue.message);
                return false;
            }
        }
    }
    const std::string text = toText();
    if (text.empty()) {
        setError(error, "material JSON runtime is unavailable");
        return false;
    }
    const std::string target(path);
    const std::string temporary = target + ".tmp";
    const auto bytes =
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(text.data()), text.size());
    if (const auto write = files.writeFile(temporary, bytes); !write) {
        setError(error, "failed to write material: " + write.error());
        return false;
    }
    if (const auto replace = files.replaceFile(temporary, target); !replace) {
        (void)files.removeFile(temporary);
        setError(error, "failed to replace material: " + replace.error());
        return false;
    }
    impl_->path = target;
    impl_->dirty = false;
    clearError(error);
    return true;
}

bool MaterialDocument::isOpen() const noexcept { return impl_ != nullptr && impl_->open; }

bool MaterialDocument::isDirty() const noexcept { return impl_ != nullptr && impl_->dirty; }

const std::string& MaterialDocument::path() const noexcept { return impl_->path; }

const MaterialSource& MaterialDocument::source() const noexcept { return impl_->source; }

bool MaterialDocument::canUndo() const noexcept { return !impl_->undo.empty(); }

bool MaterialDocument::canRedo() const noexcept { return !impl_->redo.empty(); }

bool MaterialDocument::undo() {
    if (impl_->undo.empty()) {
        return false;
    }
    impl_->redo.push_back(Impl::Snapshot{impl_->source});
    impl_->source = std::move(impl_->undo.back().source);
    impl_->undo.pop_back();
    impl_->dirty = true;
    return true;
}

bool MaterialDocument::redo() {
    if (impl_->redo.empty()) {
        return false;
    }
    if (impl_->undoLimit > 0) {
        impl_->undo.push_back(Impl::Snapshot{impl_->source});
        if (impl_->undo.size() > impl_->undoLimit) {
            impl_->undo.erase(impl_->undo.begin());
        }
    }
    impl_->source = std::move(impl_->redo.back().source);
    impl_->redo.pop_back();
    impl_->dirty = true;
    return true;
}

void MaterialDocument::clearEditHistory() {
    impl_->undo.clear();
    impl_->redo.clear();
}

bool MaterialDocument::setSource(MaterialSource source, std::string* error) {
    return impl_->apply(std::move(source), error);
}

bool MaterialDocument::setName(std::string name, std::string* error) {
    MaterialSource next = impl_->source;
    next.name = std::move(name);
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setParent(std::string parent, std::string* error) {
    MaterialSource next = impl_->source;
    next.parent = std::move(parent);
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setType(const MaterialSourceType type, std::string* error) {
    MaterialSource next = impl_->source;
    next.type = type;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setAlphaMode(const MaterialAlphaMode mode, std::string* error) {
    MaterialSource next = impl_->source;
    next.alphaMode = mode;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setDoubleSided(const bool doubleSided, std::string* error) {
    MaterialSource next = impl_->source;
    next.doubleSided = doubleSided;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setRenderQueue(const std::int32_t renderQueue, std::string* error) {
    MaterialSource next = impl_->source;
    next.renderQueue = renderQueue;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setBaseColor(const Vec4 baseColor, std::string* error) {
    MaterialSource next = impl_->source;
    next.baseColor = baseColor;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setMetallic(const float metallic, std::string* error) {
    MaterialSource next = impl_->source;
    next.metallic = metallic;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setRoughness(const float roughness, std::string* error) {
    MaterialSource next = impl_->source;
    next.roughness = roughness;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setEmissive(const Vec3 emissive, std::string* error) {
    MaterialSource next = impl_->source;
    next.emissive = emissive;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setEmissiveStrength(const float strength, std::string* error) {
    MaterialSource next = impl_->source;
    next.emissiveStrength = strength;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setNormalScale(const float scale, std::string* error) {
    MaterialSource next = impl_->source;
    next.normalScale = scale;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setOcclusionStrength(const float strength, std::string* error) {
    MaterialSource next = impl_->source;
    next.occlusionStrength = strength;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setAlphaCutoff(const float cutoff, std::string* error) {
    MaterialSource next = impl_->source;
    next.alphaCutoff = cutoff;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setClearCoat(const float value, std::string* error) {
    MaterialSource next = impl_->source;
    next.clearCoat = value;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setClearCoatRoughness(const float value, std::string* error) {
    MaterialSource next = impl_->source;
    next.clearCoatRoughness = value;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setClearCoatNormalScale(const float value, std::string* error) {
    MaterialSource next = impl_->source;
    next.clearCoatNormalScale = value;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setTransmission(const float value, std::string* error) {
    MaterialSource next = impl_->source;
    next.transmission = value;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setThickness(const float value, std::string* error) {
    MaterialSource next = impl_->source;
    next.thickness = value;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setIor(const float value, std::string* error) {
    MaterialSource next = impl_->source;
    next.ior = value;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setIridescence(const float value, std::string* error) {
    MaterialSource next = impl_->source;
    next.iridescence = value;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setIridescenceIor(const float value, std::string* error) {
    MaterialSource next = impl_->source;
    next.iridescenceIor = value;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setIridescenceThickness(const float value, std::string* error) {
    MaterialSource next = impl_->source;
    next.iridescenceThickness = value;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setAnisotropy(const float value, std::string* error) {
    MaterialSource next = impl_->source;
    next.anisotropy = value;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setAnisotropyRotation(const float value, std::string* error) {
    MaterialSource next = impl_->source;
    next.anisotropyRotation = value;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setSubsurfaceMask(const float value, std::string* error) {
    MaterialSource next = impl_->source;
    next.subsurfaceMask = value;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setDiffusionProfile(std::string profile, std::string* error) {
    MaterialSource next = impl_->source;
    next.diffusionProfile = std::move(profile);
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setMaskMapPacked(const bool packed, std::string* error) {
    MaterialSource next = impl_->source;
    next.maskMapPacked = packed;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setFeatures(const MaterialFeatureMask features, std::string* error) {
    MaterialSource next = impl_->source;
    next.features = features;
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setFeature(const MaterialFeature feature, const bool enabled,
                                  std::string* error) {
    MaterialSource next = impl_->source;
    if (enabled) {
        next.features |= featureMask(feature);
    } else {
        next.features &= ~featureMask(feature);
    }
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setTexture(const MaterialTextureSlot slot,
                                  std::optional<MaterialTextureSource> texture,
                                  std::string* error) {
    if (slot >= MaterialTextureSlot::Count) {
        setError(error, "material texture slot is out of range");
        return false;
    }
    MaterialSource next = impl_->source;
    next.textures[static_cast<std::size_t>(slot)] = std::move(texture);
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::setVariant(std::string name, MaterialVariant variant, std::string* error) {
    MaterialSource next = impl_->source;
    const auto existing = std::find_if(next.variants.begin(), next.variants.end(),
                                       [&name](const auto& item) { return item.first == name; });
    if (existing != next.variants.end()) {
        existing->second = std::move(variant);
    } else {
        next.variants.emplace_back(std::move(name), std::move(variant));
    }
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::removeVariant(const std::string_view name, std::string* error) {
    MaterialSource next = impl_->source;
    const auto existing = std::find_if(next.variants.begin(), next.variants.end(),
                                       [name](const auto& item) { return item.first == name; });
    if (existing == next.variants.end()) {
        setError(error, "variant '" + std::string(name) + "' does not exist");
        return false;
    }
    next.variants.erase(existing);
    return impl_->apply(std::move(next), error);
}

bool MaterialDocument::validate(MaterialValidationReport& report) const {
    report.issues.clear();
    if (!impl_->open) {
        addIssue(report, MaterialIssueSeverity::Error, "no-document",
                 "no material document is open");
        return false;
    }
    validateSource(impl_->source, report);
    return report.ok();
}

} // namespace hbn::editor
