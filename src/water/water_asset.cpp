#include <hbn/water/water_asset.hpp>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>
#include <utility>

#if defined(HBN_HAS_PARCEL)
#include <parcel/assets/json.hpp>
#endif

namespace hbn::water {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

bool finiteVec2(const Vec2 value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y);
}

bool finiteVec3(const Vec3 value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool finiteColor(const Vec4 value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z) &&
           std::isfinite(value.w);
}

bool colorInRange(const Vec4 value) noexcept {
    return finiteColor(value) && value.x >= 0.0f && value.x <= 1.0f && value.y >= 0.0f &&
           value.y <= 1.0f && value.z >= 0.0f && value.z <= 1.0f && value.w >= 0.0f &&
           value.w <= 1.0f;
}

#if defined(HBN_HAS_PARCEL)

using Json = parcel::assets::JsonValue;

const Json* member(const Json& object, std::string_view key) { return object.Find(key); }

std::string childPath(std::string_view path, std::string_view key) {
    std::string result(path);
    if (!result.empty()) {
        result.push_back('.');
    }
    result.append(key);
    return result;
}

bool readString(const Json& value, std::string& out, std::string_view path, std::string* error) {
    if (!value.IsString()) {
        return fail(error, std::string(path) + " must be a string");
    }
    out = value.string_value;
    return true;
}

bool readBool(const Json& value, bool& out, std::string_view path, std::string* error) {
    if (!value.IsBool()) {
        return fail(error, std::string(path) + " must be a bool");
    }
    out = value.bool_value;
    return true;
}

bool readFloat(const Json& value, float& out, std::string_view path, std::string* error) {
    if (!value.IsNumber() || !std::isfinite(value.number_value)) {
        return fail(error, std::string(path) + " must be a finite number");
    }
    out = static_cast<float>(value.number_value);
    return true;
}

bool readUInt(const Json& value, std::uint32_t& out, std::string_view path, std::string* error) {
    if (!value.IsNumber() || !std::isfinite(value.number_value) || value.number_value < 0.0 ||
        std::floor(value.number_value) != value.number_value ||
        value.number_value > static_cast<double>(std::numeric_limits<std::uint32_t>::max())) {
        return fail(error, std::string(path) + " must be a uint32");
    }
    out = static_cast<std::uint32_t>(value.number_value);
    return true;
}

bool readVec2(const Json& value, Vec2& out, std::string_view path, std::string* error) {
    if (!value.IsArray() || value.array_value.size() != 2) {
        return fail(error, std::string(path) + " must be a two-element array");
    }
    return readFloat(value.array_value[0], out.x, path, error) &&
           readFloat(value.array_value[1], out.y, path, error);
}

bool readVec3(const Json& value, Vec3& out, std::string_view path, std::string* error) {
    if (!value.IsArray() || value.array_value.size() != 3) {
        return fail(error, std::string(path) + " must be a three-element array");
    }
    return readFloat(value.array_value[0], out.x, path, error) &&
           readFloat(value.array_value[1], out.y, path, error) &&
           readFloat(value.array_value[2], out.z, path, error);
}

bool readColor(const Json& value, Vec4& out, std::string_view path, std::string* error) {
    if (!value.IsArray() || value.array_value.size() != 4) {
        return fail(error, std::string(path) + " must be a four-element array");
    }
    if (!readFloat(value.array_value[0], out.x, path, error) ||
        !readFloat(value.array_value[1], out.y, path, error) ||
        !readFloat(value.array_value[2], out.z, path, error) ||
        !readFloat(value.array_value[3], out.w, path, error)) {
        return false;
    }
    if (!colorInRange(out)) {
        return fail(error, std::string(path) + " components must be in [0, 1]");
    }
    return true;
}

bool readSettings(const Json& object, WaterSettings& out, std::string* error) {
    if (!object.IsObject()) {
        return fail(error, "settings must be an object");
    }
    if (const Json* value = member(object, "material")) {
        if (!readString(*value, out.material, "settings.material", error)) {
            return false;
        }
    }
    if (const Json* value = member(object, "reflectionResolution")) {
        if (!readUInt(*value, out.reflectionResolution, "settings.reflectionResolution", error)) {
            return false;
        }
    }
    if (const Json* value = member(object, "flowScale")) {
        if (!readFloat(*value, out.flowScale, "settings.flowScale", error)) {
            return false;
        }
    }
    if (const Json* value = member(object, "foamScale")) {
        if (!readFloat(*value, out.foamScale, "settings.foamScale", error)) {
            return false;
        }
    }
    if (const Json* value = member(object, "defaultDepth")) {
        if (!readFloat(*value, out.defaultDepth, "settings.defaultDepth", error)) {
            return false;
        }
    }
    if (const Json* value = member(object, "shallowColor")) {
        if (!readColor(*value, out.shallowColor, "settings.shallowColor", error)) {
            return false;
        }
    }
    if (const Json* value = member(object, "deepColor")) {
        if (!readColor(*value, out.deepColor, "settings.deepColor", error)) {
            return false;
        }
    }
    if (const Json* value = member(object, "reflections")) {
        if (!readBool(*value, out.reflections, "settings.reflections", error)) {
            return false;
        }
    }
    return true;
}

bool readVolume(const Json& object, const WaterSettings& settings, WaterVolume& out,
                std::string_view path, std::string* error) {
    if (!object.IsObject()) {
        return fail(error, std::string(path) + " must be an object");
    }
    out = {};
    out.shallowColor = settings.shallowColor;
    out.deepColor = settings.deepColor;
    out.depth = settings.defaultDepth;

    if (const Json* value = member(object, "name")) {
        if (!readString(*value, out.name, childPath(path, "name"), error)) {
            return false;
        }
    }

    const Json* bounds = member(object, "bounds");
    const Json* center = member(object, "center");
    const Json* extents = member(object, "extents");
    bool hasSurfaceHeight = false;
    if (bounds != nullptr) {
        if (!bounds->IsArray() || bounds->array_value.size() != 6) {
            return fail(error, childPath(path, "bounds") + " must be a six-element array");
        }
        float values[6] = {};
        for (std::size_t index = 0; index < 6; ++index) {
            if (!readFloat(bounds->array_value[index], values[index], childPath(path, "bounds"),
                           error)) {
                return false;
            }
        }
        const Vec3 minimum{values[0], values[1], values[2]};
        const Vec3 maximum{values[3], values[4], values[5]};
        if (!(maximum.x > minimum.x) || !(maximum.z > minimum.z)) {
            return fail(error, childPath(path, "bounds") + " has an inverted XZ range");
        }
        out.center = Vec3{(minimum.x + maximum.x) * 0.5f, (minimum.y + maximum.y) * 0.5f,
                          (minimum.z + maximum.z) * 0.5f};
        out.extents = Vec3{(maximum.x - minimum.x) * 0.5f, (maximum.y - minimum.y) * 0.5f,
                           (maximum.z - minimum.z) * 0.5f};
        out.surfaceHeight = maximum.y;
    } else {
        if (center == nullptr || extents == nullptr) {
            return fail(error, std::string(path) + " requires center/extents or bounds");
        }
        if (!readVec3(*center, out.center, childPath(path, "center"), error) ||
            !readVec3(*extents, out.extents, childPath(path, "extents"), error)) {
            return false;
        }
    }

    if (const Json* value = member(object, "surfaceHeight")) {
        if (!readFloat(*value, out.surfaceHeight, childPath(path, "surfaceHeight"), error)) {
            return false;
        }
        hasSurfaceHeight = true;
    }
    if (!hasSurfaceHeight && bounds == nullptr) {
        return fail(error, std::string(path) + ".surfaceHeight is required without bounds");
    }
    if (const Json* value = member(object, "depth")) {
        if (!readFloat(*value, out.depth, childPath(path, "depth"), error)) {
            return false;
        }
    }
    if (const Json* value = member(object, "shallowColor")) {
        if (!readColor(*value, out.shallowColor, childPath(path, "shallowColor"), error)) {
            return false;
        }
    }
    if (const Json* value = member(object, "deepColor")) {
        if (!readColor(*value, out.deepColor, childPath(path, "deepColor"), error)) {
            return false;
        }
    }
    if (const Json* value = member(object, "flow")) {
        if (!readVec2(*value, out.flow, childPath(path, "flow"), error)) {
            return false;
        }
    }
    if (const Json* value = member(object, "foam")) {
        if (!readFloat(*value, out.foam, childPath(path, "foam"), error)) {
            return false;
        }
    }
    if (const Json* value = member(object, "reflection")) {
        if (!readBool(*value, out.reflection, childPath(path, "reflection"), error)) {
            return false;
        }
    }
    if (const Json* value = member(object, "refraction")) {
        if (!readBool(*value, out.refraction, childPath(path, "refraction"), error)) {
            return false;
        }
    }
    if (const Json* value = member(object, "renderLayer")) {
        if (!readUInt(*value, out.renderLayer, childPath(path, "renderLayer"), error)) {
            return false;
        }
    }
    return validateWaterVolume(out, error);
}

bool parseRoot(const Json& root, WaterAsset& out, const WaterSettings& defaults,
               std::string* error) {
    if (!root.IsObject()) {
        return fail(error, "water root must be an object");
    }
    const Json* schema = member(root, "schema");
    if (schema == nullptr || !schema->IsNumber() || !std::isfinite(schema->number_value) ||
        schema->number_value != static_cast<double>(kWaterSchema)) {
        return fail(error, "unsupported water schema");
    }
    out.schema = kWaterSchema;
    out.settings = defaults;

    if (const Json* name = member(root, "name")) {
        if (!readString(*name, out.name, "name", error)) {
            return false;
        }
    }
    if (const Json* settings = member(root, "settings")) {
        if (!readSettings(*settings, out.settings, error)) {
            return false;
        }
    }
    if (!validateWaterSettings(out.settings, error)) {
        return false;
    }

    const Json* volumes = member(root, "volumes");
    if (volumes == nullptr || !volumes->IsArray()) {
        return fail(error, "volumes must be an array");
    }
    if (volumes->array_value.size() > kWaterMaxVolumes) {
        return fail(error, "volumes count is out of range");
    }
    out.volumes.clear();
    out.volumes.reserve(volumes->array_value.size());
    for (std::size_t index = 0; index < volumes->array_value.size(); ++index) {
        WaterVolume volume;
        const std::string path = "volumes[" + std::to_string(index) + "]";
        if (!readVolume(volumes->array_value[index], out.settings, volume, path, error)) {
            return false;
        }
        out.volumes.push_back(std::move(volume));
    }
    return true;
}

#endif

void appendFloat(std::string& out, const float value) {
    std::ostringstream stream;
    stream << std::setprecision(9) << value;
    out += stream.str();
}

void appendString(std::string& out, const std::string& value) {
    out.push_back('"');
    for (const char character : value) {
        switch (character) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            out.push_back(character);
            break;
        }
    }
    out.push_back('"');
}

void appendVec2(std::string& out, const Vec2 value) {
    out.push_back('[');
    appendFloat(out, value.x);
    out += ", ";
    appendFloat(out, value.y);
    out.push_back(']');
}

void appendVec3(std::string& out, const Vec3 value) {
    out.push_back('[');
    appendFloat(out, value.x);
    out += ", ";
    appendFloat(out, value.y);
    out += ", ";
    appendFloat(out, value.z);
    out.push_back(']');
}

void appendColor(std::string& out, const Vec4 value) {
    out.push_back('[');
    appendFloat(out, value.x);
    out += ", ";
    appendFloat(out, value.y);
    out += ", ";
    appendFloat(out, value.z);
    out += ", ";
    appendFloat(out, value.w);
    out.push_back(']');
}

} // namespace

bool validateWaterVolume(const WaterVolume& volume, std::string* error) {
    if (!finiteVec3(volume.center) || !finiteVec3(volume.extents) ||
        !std::isfinite(volume.surfaceHeight) || !std::isfinite(volume.depth)) {
        return fail(error, "water volume contains a non-finite value");
    }
    if (!(volume.extents.x > 0.0f) || !(volume.extents.z > 0.0f)) {
        return fail(error, "water volume extents.x and extents.z must be positive");
    }
    if (!(volume.depth > 0.0f)) {
        return fail(error, "water volume depth must be positive");
    }
    if (!colorInRange(volume.shallowColor) || !colorInRange(volume.deepColor)) {
        return fail(error, "water volume colors must be in [0, 1]");
    }
    if (!finiteVec2(volume.flow)) {
        return fail(error, "water volume flow contains a non-finite value");
    }
    if (!std::isfinite(volume.foam) || volume.foam < 0.0f || volume.foam > 1.0f) {
        return fail(error, "water volume foam must be in [0, 1]");
    }
    if (volume.name.size() > 256) {
        return fail(error, "water volume name is too long");
    }
    return true;
}

bool validateWaterSettings(const WaterSettings& settings, std::string* error) {
    if (settings.reflectionResolution < 16 ||
        settings.reflectionResolution > kWaterMaxReflectionResolution) {
        return fail(error, "settings.reflectionResolution is out of range");
    }
    if (!std::isfinite(settings.flowScale) || !(settings.flowScale > 0.0f) ||
        !std::isfinite(settings.foamScale) || settings.foamScale < 0.0f ||
        !std::isfinite(settings.defaultDepth) || !(settings.defaultDepth > 0.0f)) {
        return fail(error, "water settings contain an invalid scalar");
    }
    if (!colorInRange(settings.shallowColor) || !colorInRange(settings.deepColor)) {
        return fail(error, "water settings colors must be in [0, 1]");
    }
    return true;
}

bool parseWaterAsset(const std::string_view text, WaterAsset& out, std::string* error) {
    return parseWaterAsset(text, out, WaterSettings{}, error);
}

bool parseWaterAsset(const std::string_view text, WaterAsset& out, const WaterSettings& defaults,
                     std::string* error) {
#if defined(HBN_HAS_PARCEL)
    auto parsed = parcel::assets::ParseJson(text);
    if (!parsed) {
        return fail(error, "water JSON parse failed: " + parsed.GetError().ToString());
    }
    return parseRoot(parsed.Value(), out, defaults, error);
#else
    (void)text;
    (void)out;
    (void)defaults;
    return fail(error, "Parcel JSON runtime is unavailable");
#endif
}

bool parseWaterAsset(const std::span<const std::byte> bytes, WaterAsset& out, std::string* error) {
    return parseWaterAsset(
        std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), out, error);
}

bool parseWaterAsset(const std::span<const std::byte> bytes, WaterAsset& out,
                     const WaterSettings& defaults, std::string* error) {
    return parseWaterAsset(
        std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), out, defaults,
        error);
}

std::string serializeWaterAsset(const WaterAsset& asset) {
    std::string out = "{\n  \"schema\": ";
    out += std::to_string(asset.schema);
    out += ",\n  \"name\": ";
    appendString(out, asset.name);
    out += ",\n  \"settings\": {\n    \"material\": ";
    appendString(out, asset.settings.material);
    out += ",\n    \"reflectionResolution\": ";
    out += std::to_string(asset.settings.reflectionResolution);
    out += ",\n    \"flowScale\": ";
    appendFloat(out, asset.settings.flowScale);
    out += ",\n    \"foamScale\": ";
    appendFloat(out, asset.settings.foamScale);
    out += ",\n    \"defaultDepth\": ";
    appendFloat(out, asset.settings.defaultDepth);
    out += ",\n    \"shallowColor\": ";
    appendColor(out, asset.settings.shallowColor);
    out += ",\n    \"deepColor\": ";
    appendColor(out, asset.settings.deepColor);
    out += ",\n    \"reflections\": ";
    out += asset.settings.reflections ? "true" : "false";
    out += "\n  },\n  \"volumes\": [";
    for (std::size_t index = 0; index < asset.volumes.size(); ++index) {
        if (index != 0) {
            out += ", ";
        }
        const WaterVolume& volume = asset.volumes[index];
        out += "\n    { \"name\": ";
        appendString(out, volume.name);
        out += ", \"center\": ";
        appendVec3(out, volume.center);
        out += ", \"extents\": ";
        appendVec3(out, volume.extents);
        out += ", \"surfaceHeight\": ";
        appendFloat(out, volume.surfaceHeight);
        out += ", \"depth\": ";
        appendFloat(out, volume.depth);
        out += ", \"shallowColor\": ";
        appendColor(out, volume.shallowColor);
        out += ", \"deepColor\": ";
        appendColor(out, volume.deepColor);
        out += ", \"flow\": ";
        appendVec2(out, volume.flow);
        out += ", \"foam\": ";
        appendFloat(out, volume.foam);
        out += ", \"reflection\": ";
        out += volume.reflection ? "true" : "false";
        out += ", \"refraction\": ";
        out += volume.refraction ? "true" : "false";
        out += ", \"renderLayer\": ";
        out += std::to_string(volume.renderLayer);
        out += " }";
    }
    out += "\n  ]\n}\n";
    return out;
}

} // namespace hbn::water
