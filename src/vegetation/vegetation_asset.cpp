#include <hbn/vegetation/vegetation_asset.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <limits>
#include <sstream>
#include <utility>

#if defined(HBN_HAS_PARCEL)
#include <parcel/assets/json.hpp>
#endif

namespace hbn::vegetation {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

bool formatFromText(std::string_view text, VegetationDensityFormat& out) {
    if (text == "r8") {
        out = VegetationDensityFormat::R8;
        return true;
    }
    if (text == "rgba8") {
        out = VegetationDensityFormat::RGBA8;
        return true;
    }
    return false;
}

std::string_view formatText(VegetationDensityFormat format) noexcept {
    return format == VegetationDensityFormat::RGBA8 ? "rgba8" : "r8";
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

bool readRange(const Json& value, Vec2& out, std::string_view path, std::string* error) {
    if (!value.IsArray() || value.array_value.size() != 2) {
        return fail(error, std::string(path) + " must be an array of 2 numbers");
    }
    if (!readFloat(value.array_value[0], out.x, path, error) ||
        !readFloat(value.array_value[1], out.y, path, error)) {
        return false;
    }
    if (out.x > out.y) {
        return fail(error, std::string(path) + " min must not exceed max");
    }
    return true;
}

bool readSpecies(const Json& object, std::size_t index, VegetationSpecies& out,
                 std::string_view path, std::string* error) {
    const std::string itemPath = std::string(path) + "[" + std::to_string(index) + "]";
    if (!object.IsObject()) {
        return fail(error, itemPath + " must be an object");
    }
    const Json* mesh = member(object, "mesh");
    if (mesh == nullptr || !readString(*mesh, out.mesh, itemPath + ".mesh", error)) {
        return false;
    }
    if (out.mesh.empty()) {
        return fail(error, itemPath + ".mesh must not be empty");
    }
    if (const Json* material = member(object, "material")) {
        if (!readString(*material, out.material, itemPath + ".material", error)) {
            return false;
        }
    }
    if (const Json* density = member(object, "densityPerSquareMeter")) {
        if (!readFloat(*density, out.densityPerSquareMeter, itemPath + ".densityPerSquareMeter",
                       error)) {
            return false;
        }
    }
    if (!(out.densityPerSquareMeter > 0.0f)) {
        return fail(error, itemPath + ".densityPerSquareMeter must be positive");
    }
    if (const Json* scale = member(object, "scale")) {
        if (!readRange(*scale, out.scale, itemPath + ".scale", error)) {
            return false;
        }
        if (!(out.scale.x > 0.0f)) {
            return fail(error, itemPath + ".scale must be positive");
        }
    }
    if (const Json* slope = member(object, "maxSlopeDegrees")) {
        if (!readFloat(*slope, out.maxSlopeDegrees, itemPath + ".maxSlopeDegrees", error)) {
            return false;
        }
        if (out.maxSlopeDegrees < 0.0f || out.maxSlopeDegrees > 90.0f) {
            return fail(error, itemPath + ".maxSlopeDegrees must be in [0, 90]");
        }
    }
    if (const Json* heights = member(object, "heightRange")) {
        if (!readRange(*heights, out.heightRange, itemPath + ".heightRange", error)) {
            return false;
        }
    }
    if (const Json* gameplay = member(object, "gameplay")) {
        if (!gameplay->IsObject()) {
            return fail(error, itemPath + ".gameplay must be an object");
        }
        if (const Json* enabled = member(*gameplay, "enabled")) {
            if (!readBool(*enabled, out.gameplay.enabled, itemPath + ".gameplay.enabled", error)) {
                return false;
            }
        }
        if (const Json* radius = member(*gameplay, "colliderRadius")) {
            if (!readFloat(*radius, out.gameplay.colliderRadius,
                           itemPath + ".gameplay.colliderRadius", error)) {
                return false;
            }
        }
        if (const Json* height = member(*gameplay, "colliderHeight")) {
            if (!readFloat(*height, out.gameplay.colliderHeight,
                           itemPath + ".gameplay.colliderHeight", error)) {
                return false;
            }
        }
        if (const Json* friction = member(*gameplay, "friction")) {
            if (!readFloat(*friction, out.gameplay.friction, itemPath + ".gameplay.friction",
                           error)) {
                return false;
            }
        }
        if (!(out.gameplay.colliderRadius > 0.0f) || !(out.gameplay.colliderHeight > 0.0f) ||
            out.gameplay.friction < 0.0f) {
            return fail(error, itemPath + ".gameplay collider values are invalid");
        }
    }
    if (const Json* wind = member(object, "wind")) {
        if (!wind->IsObject()) {
            return fail(error, itemPath + ".wind must be an object");
        }
        if (const Json* strength = member(*wind, "strength")) {
            if (!readFloat(*strength, out.wind.strength, itemPath + ".wind.strength", error)) {
                return false;
            }
        }
        if (const Json* speed = member(*wind, "speed")) {
            if (!readFloat(*speed, out.wind.speed, itemPath + ".wind.speed", error)) {
                return false;
            }
        }
        if (!(out.wind.strength >= 0.0f) || !(out.wind.speed >= 0.0f)) {
            return fail(error, itemPath + ".wind values must be non-negative");
        }
    }
    if (const Json* lods = member(object, "lodDistances")) {
        if (!lods->IsArray() || lods->array_value.empty() ||
            lods->array_value.size() > kVegetationMaxLodDistances) {
            return fail(error, itemPath + ".lodDistances must be a non-empty array");
        }
        out.lodDistances.clear();
        out.lodDistances.reserve(lods->array_value.size());
        for (std::size_t lodIndex = 0; lodIndex < lods->array_value.size(); ++lodIndex) {
            float distance = 0.0f;
            if (!readFloat(lods->array_value[lodIndex], distance, itemPath + ".lodDistances",
                           error)) {
                return false;
            }
            if (!(distance > 0.0f)) {
                return fail(error, itemPath + ".lodDistances must be positive");
            }
            if (!out.lodDistances.empty() && distance < out.lodDistances.back()) {
                return fail(error, itemPath + ".lodDistances must be non-decreasing");
            }
            out.lodDistances.push_back(distance);
        }
    }
    return true;
}

bool readLayer(const Json& object, std::size_t index, VegetationLayer& out, std::string_view path,
               std::string* error) {
    const std::string itemPath = std::string(path) + "[" + std::to_string(index) + "]";
    if (!object.IsObject()) {
        return fail(error, itemPath + " must be an object");
    }
    const Json* density = member(object, "density");
    if (density == nullptr || !density->IsObject()) {
        return fail(error, itemPath + ".density must be an object");
    }
    const Json* address = member(*density, "address");
    if (address == nullptr ||
        !readString(*address, out.density.address, itemPath + ".density.address", error)) {
        return false;
    }
    if (out.density.address.empty()) {
        return fail(error, itemPath + ".density.address must not be empty");
    }
    std::string format;
    const Json* formatValue = member(*density, "format");
    if (formatValue == nullptr ||
        !readString(*formatValue, format, itemPath + ".density.format", error)) {
        return false;
    }
    if (!formatFromText(format, out.density.format)) {
        return fail(error, itemPath + ".density.format must be 'r8' or 'rgba8'");
    }

    const Json* species = member(object, "species");
    if (species == nullptr || !species->IsArray() || species->array_value.empty()) {
        return fail(error, itemPath + ".species must be a non-empty array");
    }
    if (species->array_value.size() > kVegetationMaxSpeciesPerLayer) {
        return fail(error, itemPath + ".species exceeds the per-layer limit");
    }
    out.species.clear();
    out.species.reserve(species->array_value.size());
    for (std::size_t speciesIndex = 0; speciesIndex < species->array_value.size(); ++speciesIndex) {
        VegetationSpecies entry;
        if (!readSpecies(species->array_value[speciesIndex], speciesIndex, entry,
                         itemPath + ".species", error)) {
            return false;
        }
        out.species.push_back(std::move(entry));
    }
    return true;
}

bool parseRoot(const Json& root, VegetationAsset& out, std::string* error) {
    if (!root.IsObject()) {
        return fail(error, "vegetation root must be an object");
    }
    const Json* schema = member(root, "schema");
    if (schema == nullptr || !schema->IsNumber() || !std::isfinite(schema->number_value) ||
        schema->number_value != static_cast<double>(kVegetationSchema)) {
        return fail(error, "unsupported vegetation schema");
    }
    out.schema = kVegetationSchema;

    if (const Json* name = member(root, "name")) {
        if (!readString(*name, out.name, "name", error)) {
            return false;
        }
    }
    if (const Json* cell = member(root, "cell")) {
        if (!readString(*cell, out.cell, "cell", error)) {
            return false;
        }
    }
    const Json* seed = member(root, "seed");
    if (seed == nullptr || !readUInt(*seed, out.seed, "seed", error)) {
        return false;
    }

    const Json* layers = member(root, "layers");
    if (layers == nullptr || !layers->IsArray() || layers->array_value.empty()) {
        return fail(error, "layers must be a non-empty array");
    }
    if (layers->array_value.size() > kVegetationMaxLayers) {
        return fail(error, "layers exceeds the vegetation layer limit");
    }
    out.layers.clear();
    out.layers.reserve(layers->array_value.size());
    for (std::size_t index = 0; index < layers->array_value.size(); ++index) {
        VegetationLayer layer;
        if (!readLayer(layers->array_value[index], index, layer, "layers", error)) {
            return false;
        }
        out.layers.push_back(std::move(layer));
    }
    return true;
}

#endif

void appendFloat(std::string& out, float value) {
    std::ostringstream stream;
    stream << std::setprecision(9) << value;
    out += stream.str();
}

void appendString(std::string& out, std::string_view value) {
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

bool validateDecodeSizes(std::size_t actual, std::size_t expected, std::string* error,
                         std::string_view name) {
    if (actual != expected) {
        return fail(error, std::string(name) + " has an unexpected byte length");
    }
    return true;
}

} // namespace

bool parseVegetationAsset(std::string_view text, VegetationAsset& out, std::string* error) {
#if defined(HBN_HAS_PARCEL)
    auto parsed = parcel::assets::ParseJson(text);
    if (!parsed) {
        return fail(error, "vegetation JSON parse failed: " + parsed.GetError().ToString());
    }
    VegetationAsset result;
    if (!parseRoot(parsed.Value(), result, error)) {
        return false;
    }
    out = std::move(result);
    if (error != nullptr) {
        error->clear();
    }
    return true;
#else
    (void)text;
    (void)out;
    return fail(error, "Parcel JSON runtime is unavailable");
#endif
}

bool parseVegetationAsset(std::span<const std::byte> bytes, VegetationAsset& out,
                          std::string* error) {
    return parseVegetationAsset(
        std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), out, error);
}

std::string serializeVegetationAsset(const VegetationAsset& asset) {
    std::string out = "{\n  \"schema\": ";
    out += std::to_string(asset.schema);
    if (!asset.name.empty()) {
        out += ",\n  \"name\": ";
        appendString(out, asset.name);
    }
    if (!asset.cell.empty()) {
        out += ",\n  \"cell\": ";
        appendString(out, asset.cell);
    }
    out += ",\n  \"seed\": ";
    out += std::to_string(asset.seed);
    out += ",\n  \"layers\": [";
    for (std::size_t layerIndex = 0; layerIndex < asset.layers.size(); ++layerIndex) {
        if (layerIndex != 0) {
            out += ", ";
        }
        const VegetationLayer& layer = asset.layers[layerIndex];
        out += "\n    { \"density\": { \"address\": ";
        appendString(out, layer.density.address);
        out += ", \"format\": ";
        appendString(out, formatText(layer.density.format));
        out += " }, \"species\": [";
        for (std::size_t speciesIndex = 0; speciesIndex < layer.species.size(); ++speciesIndex) {
            if (speciesIndex != 0) {
                out += ", ";
            }
            const VegetationSpecies& species = layer.species[speciesIndex];
            out += "{ \"mesh\": ";
            appendString(out, species.mesh);
            if (!species.material.empty()) {
                out += ", \"material\": ";
                appendString(out, species.material);
            }
            out += ", \"densityPerSquareMeter\": ";
            appendFloat(out, species.densityPerSquareMeter);
            out += ", \"scale\": [";
            appendFloat(out, species.scale.x);
            out += ", ";
            appendFloat(out, species.scale.y);
            out += "], \"maxSlopeDegrees\": ";
            appendFloat(out, species.maxSlopeDegrees);
            out += ", \"heightRange\": [";
            appendFloat(out, species.heightRange.x);
            out += ", ";
            appendFloat(out, species.heightRange.y);
            out += "], \"lodDistances\": [";
            for (std::size_t distanceIndex = 0; distanceIndex < species.lodDistances.size();
                 ++distanceIndex) {
                if (distanceIndex != 0) {
                    out += ", ";
                }
                appendFloat(out, species.lodDistances[distanceIndex]);
            }
            out += "]";
            if (species.wind.strength != 1.0f || species.wind.speed != 1.0f) {
                out += ", \"wind\": { \"strength\": ";
                appendFloat(out, species.wind.strength);
                out += ", \"speed\": ";
                appendFloat(out, species.wind.speed);
                out += " }";
            }
            if (species.gameplay.enabled) {
                out += ", \"gameplay\": { \"enabled\": true, \"colliderRadius\": ";
                appendFloat(out, species.gameplay.colliderRadius);
                out += ", \"colliderHeight\": ";
                appendFloat(out, species.gameplay.colliderHeight);
                out += ", \"friction\": ";
                appendFloat(out, species.gameplay.friction);
                out += " }";
            }
            out += " }";
        }
        out += "] }";
    }
    out += "\n  ]\n}\n";
    return out;
}

float VegetationDensity::sample(const float u, const float v) const noexcept {
    if (width == 0 || height == 0 || texels.empty()) {
        return 0.0f;
    }
    const std::size_t channels = format == VegetationDensityFormat::RGBA8 ? 4 : 1;
    if (texels.size() != static_cast<std::size_t>(width) * height * channels) {
        return 0.0f;
    }
    const float clampedU = std::clamp(u, 0.0f, 1.0f);
    const float clampedV = std::clamp(v, 0.0f, 1.0f);
    const float x = clampedU * static_cast<float>(width - 1);
    const float y = clampedV * static_cast<float>(height - 1);
    const auto x0 = static_cast<std::uint32_t>(x);
    const auto y0 = static_cast<std::uint32_t>(y);
    const std::uint32_t x1 = std::min(x0 + 1, width - 1);
    const std::uint32_t y1 = std::min(y0 + 1, height - 1);
    const float tx = x - static_cast<float>(x0);
    const float ty = y - static_cast<float>(y0);
    const auto at = [this, channels](const std::uint32_t column, const std::uint32_t row) {
        const std::size_t offset = (static_cast<std::size_t>(row) * width + column) * channels;
        const std::size_t channel = channels == 4 ? 3 : 0;
        return static_cast<float>(texels[offset + channel]) / 255.0f;
    };
    const float top = at(x0, y0) + (at(x1, y0) - at(x0, y0)) * tx;
    const float bottom = at(x0, y1) + (at(x1, y1) - at(x0, y1)) * tx;
    return top + (bottom - top) * ty;
}

bool decodeVegetationDensity(std::span<const std::byte> bytes, const std::uint32_t width,
                             const std::uint32_t height, const VegetationDensityFormat format,
                             VegetationDensity& out, std::string* error) {
    if (width == 0 || height == 0 || width > kVegetationMaxDensityResolution ||
        height > kVegetationMaxDensityResolution) {
        return fail(error, "density resolution is out of range");
    }
    const std::size_t channels = format == VegetationDensityFormat::RGBA8 ? 4 : 1;
    const std::size_t expected = static_cast<std::size_t>(width) * height * channels;
    if (!validateDecodeSizes(bytes.size(), expected, error, "density map")) {
        return false;
    }
    VegetationDensity result;
    result.width = width;
    result.height = height;
    result.format = format;
    result.texels.resize(expected);
    std::memcpy(result.texels.data(), bytes.data(), expected);
    out = std::move(result);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace hbn::vegetation
