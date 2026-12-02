#include <hbn/terrain/terrain_asset.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <limits>
#include <sstream>
#include <utility>

#if defined(HBN_HAS_PARCEL)
#include <parcel/assets/json.hpp>
#endif

namespace hbn::terrain {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

bool formatFromText(std::string_view text, TerrainHeightFormat& out) {
    if (text == "r16") {
        out = TerrainHeightFormat::R16;
        return true;
    }
    if (text == "r32") {
        out = TerrainHeightFormat::R32;
        return true;
    }
    return false;
}

std::string_view formatText(TerrainHeightFormat format) noexcept {
    return format == TerrainHeightFormat::R32 ? "r32" : "r16";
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

bool readLayer(const Json& object, std::size_t index, TerrainLayer& out, std::string_view path,
               std::string* error) {
    const std::string itemPath = std::string(path) + "[" + std::to_string(index) + "]";
    if (!object.IsObject()) {
        return fail(error, itemPath + " must be an object");
    }
    const Json* material = member(object, "material");
    if (material == nullptr || !readString(*material, out.material, itemPath + ".material", error)) {
        return false;
    }
    if (out.material.empty()) {
        return fail(error, itemPath + ".material must not be empty");
    }
    if (const Json* tiling = member(object, "tiling")) {
        if (!readFloat(*tiling, out.tiling, itemPath + ".tiling", error)) {
            return false;
        }
    }
    if (!(out.tiling > 0.0f)) {
        return fail(error, itemPath + ".tiling must be positive");
    }
    return true;
}

bool readCollision(const Json& object, TerrainAsset& out, std::string_view path,
                   std::string* error) {
    if (!object.IsObject()) {
        return fail(error, std::string(path) + " must be an object");
    }
    if (const Json* layer = member(object, "layer")) {
        if (!readUInt(*layer, out.collisionLayer, childPath(path, "layer"), error)) {
            return false;
        }
    }
    if (const Json* mask = member(object, "mask")) {
        if (!readUInt(*mask, out.collisionMask, childPath(path, "mask"), error)) {
            return false;
        }
    }
    return true;
}

bool parseRoot(const Json& root, TerrainAsset& out, std::string* error) {
    if (!root.IsObject()) {
        return fail(error, "terrain root must be an object");
    }
    const Json* schema = member(root, "schema");
    if (schema == nullptr || !schema->IsNumber() || !std::isfinite(schema->number_value) ||
        schema->number_value != static_cast<double>(kTerrainSchema)) {
        return fail(error, "unsupported terrain schema");
    }
    out.schema = kTerrainSchema;

    if (const Json* name = member(root, "name")) {
        if (!readString(*name, out.name, "name", error)) {
            return false;
        }
    }
    const Json* chunkSize = member(root, "chunkSize");
    if (chunkSize == nullptr || !readFloat(*chunkSize, out.chunkSize, "chunkSize", error)) {
        return false;
    }
    if (!(out.chunkSize > 0.0f)) {
        return fail(error, "chunkSize must be positive");
    }
    const Json* resolution = member(root, "resolution");
    if (resolution == nullptr || !readUInt(*resolution, out.resolution, "resolution", error)) {
        return false;
    }
    if (out.resolution < 2 || out.resolution > kTerrainMaxResolution) {
        return fail(error, "resolution is out of range");
    }
    const Json* heightScale = member(root, "heightScale");
    if (heightScale == nullptr ||
        !readFloat(*heightScale, out.heightScale, "heightScale", error)) {
        return false;
    }
    if (!(out.heightScale > 0.0f)) {
        return fail(error, "heightScale must be positive");
    }

    const Json* heightmap = member(root, "heightmap");
    if (heightmap == nullptr || !heightmap->IsObject()) {
        return fail(error, "heightmap must be an object");
    }
    const Json* heightAddress = member(*heightmap, "address");
    const Json* heightFormat = member(*heightmap, "format");
    if (heightAddress == nullptr ||
        !readString(*heightAddress, out.heightmapAddress, "heightmap.address", error)) {
        return false;
    }
    if (out.heightmapAddress.empty()) {
        return fail(error, "heightmap.address must not be empty");
    }
    std::string format;
    if (heightFormat == nullptr ||
        !readString(*heightFormat, format, "heightmap.format", error)) {
        return false;
    }
    if (!formatFromText(format, out.heightmapFormat)) {
        return fail(error, "heightmap.format must be 'r16' or 'r32'");
    }

    const Json* splat = member(root, "splat");
    if (splat == nullptr || !splat->IsObject()) {
        return fail(error, "splat must be an object");
    }
    const Json* splatAddress = member(*splat, "address");
    const Json* splatFormat = member(*splat, "format");
    if (splatAddress == nullptr ||
        !readString(*splatAddress, out.splatAddress, "splat.address", error)) {
        return false;
    }
    if (out.splatAddress.empty()) {
        return fail(error, "splat.address must not be empty");
    }
    if (splatFormat == nullptr || !readString(*splatFormat, format, "splat.format", error)) {
        return false;
    }
    if (format != "rgba8") {
        return fail(error, "splat.format must be 'rgba8'");
    }

    const Json* lodLevels = member(root, "lodLevels");
    if (lodLevels != nullptr && !readUInt(*lodLevels, out.lodLevels, "lodLevels", error)) {
        return false;
    }
    if (out.lodLevels == 0 || out.lodLevels > 8) {
        return fail(error, "lodLevels must be in [1, 8]");
    }

    if (const Json* collision = member(root, "collision")) {
        if (!readCollision(*collision, out, "collision", error)) {
            return false;
        }
    }

    const Json* layers = member(root, "layers");
    if (layers == nullptr || !layers->IsArray()) {
        return fail(error, "layers must be an array");
    }
    if (layers->array_value.size() > kTerrainMaxLayers) {
        return fail(error, "layers exceeds 4 entries");
    }
    out.layers.clear();
    out.layers.reserve(layers->array_value.size());
    for (std::size_t index = 0; index < layers->array_value.size(); ++index) {
        TerrainLayer layer;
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
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default: out.push_back(character); break;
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

bool parseTerrainAsset(std::string_view text, TerrainAsset& out, std::string* error) {
#if defined(HBN_HAS_PARCEL)
    auto parsed = parcel::assets::ParseJson(text);
    if (!parsed) {
        return fail(error, "terrain JSON parse failed: " + parsed.GetError().ToString());
    }
    return parseRoot(parsed.Value(), out, error);
#else
    (void)text;
    (void)out;
    return fail(error, "Parcel JSON runtime is unavailable");
#endif
}

bool parseTerrainAsset(std::span<const std::byte> bytes, TerrainAsset& out, std::string* error) {
    return parseTerrainAsset(
        std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), out, error);
}

std::string serializeTerrainAsset(const TerrainAsset& asset) {
    std::string out = "{\n  \"schema\": ";
    out += std::to_string(asset.schema);
    out += ",\n  \"name\": ";
    appendString(out, asset.name);
    out += ",\n  \"chunkSize\": ";
    appendFloat(out, asset.chunkSize);
    out += ",\n  \"resolution\": ";
    out += std::to_string(asset.resolution);
    out += ",\n  \"heightScale\": ";
    appendFloat(out, asset.heightScale);
    out += ",\n  \"heightmap\": { \"address\": ";
    appendString(out, asset.heightmapAddress);
    out += ", \"format\": ";
    appendString(out, formatText(asset.heightmapFormat));
    out += " },\n  \"splat\": { \"address\": ";
    appendString(out, asset.splatAddress);
    out += ", \"format\": \"rgba8\" },\n  \"layers\": [";
    for (std::size_t index = 0; index < asset.layers.size(); ++index) {
        if (index != 0) {
            out += ", ";
        }
        out += "{ \"material\": ";
        appendString(out, asset.layers[index].material);
        out += ", \"tiling\": ";
        appendFloat(out, asset.layers[index].tiling);
        out += " }";
    }
    out += "],\n  \"lodLevels\": ";
    out += std::to_string(asset.lodLevels);
    out += ",\n  \"collision\": { \"layer\": ";
    out += std::to_string(asset.collisionLayer);
    out += ", \"mask\": ";
    out += std::to_string(asset.collisionMask);
    out += " }\n}\n";
    return out;
}

float TerrainHeightfield::sample(const float u, const float v) const noexcept {
    if (resolution < 2 || heights.size() != static_cast<std::size_t>(resolution) * resolution) {
        return heights.empty() ? 0.0f : heights.front();
    }
    const float clampedU = std::clamp(u, 0.0f, 1.0f);
    const float clampedV = std::clamp(v, 0.0f, 1.0f);
    const float x = clampedU * static_cast<float>(resolution - 1);
    const float y = clampedV * static_cast<float>(resolution - 1);
    const auto x0 = static_cast<std::uint32_t>(x);
    const auto y0 = static_cast<std::uint32_t>(y);
    const std::uint32_t x1 = std::min(x0 + 1, resolution - 1);
    const std::uint32_t y1 = std::min(y0 + 1, resolution - 1);
    const float tx = x - static_cast<float>(x0);
    const float ty = y - static_cast<float>(y0);
    const auto at = [this](const std::uint32_t column, const std::uint32_t row) {
        return heights[static_cast<std::size_t>(row) * resolution + column];
    };
    const float top = at(x0, y0) + (at(x1, y0) - at(x0, y0)) * tx;
    const float bottom = at(x0, y1) + (at(x1, y1) - at(x0, y1)) * tx;
    return top + (bottom - top) * ty;
}

bool decodeTerrainHeightfield(std::span<const std::byte> bytes, const TerrainHeightFormat format,
                              const std::uint32_t resolution, TerrainHeightfield& out,
                              std::string* error) {
    if (resolution < 2 || resolution > kTerrainMaxResolution) {
        return fail(error, "heightfield resolution is out of range");
    }
    const std::size_t texels = static_cast<std::size_t>(resolution) * resolution;
    if (format == TerrainHeightFormat::R16) {
        if (!validateDecodeSizes(bytes.size(), texels * sizeof(std::uint16_t), error,
                                 "heightmap")) {
            return false;
        }
    } else if (!validateDecodeSizes(bytes.size(), texels * sizeof(float), error, "heightmap")) {
        return false;
    }

    TerrainHeightfield result;
    result.resolution = resolution;
    result.heights.resize(texels);
    if (format == TerrainHeightFormat::R16) {
        for (std::size_t index = 0; index < texels; ++index) {
            const auto* source = bytes.data() + index * 2;
            const std::uint16_t value = static_cast<std::uint16_t>(
                static_cast<std::uint8_t>(source[0]) |
                (static_cast<std::uint16_t>(static_cast<std::uint8_t>(source[1])) << 8));
            result.heights[index] = static_cast<float>(value) / 65535.0f;
        }
    } else {
        for (std::size_t index = 0; index < texels; ++index) {
            std::uint32_t bits = 0;
            std::memcpy(&bits, bytes.data() + index * 4, sizeof(bits));
            const float value = std::bit_cast<float>(bits);
            if (!std::isfinite(value)) {
                return fail(error, "heightmap contains a non-finite value");
            }
            result.heights[index] = value;
        }
    }
    out = std::move(result);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool decodeTerrainSplatMap(std::span<const std::byte> bytes, const std::uint32_t resolution,
                           TerrainSplatMap& out, std::string* error) {
    if (resolution < 2 || resolution > kTerrainMaxResolution) {
        return fail(error, "splat resolution is out of range");
    }
    const std::size_t expected = static_cast<std::size_t>(resolution) * resolution * 4;
    if (!validateDecodeSizes(bytes.size(), expected, error, "splat")) {
        return false;
    }
    TerrainSplatMap result;
    result.resolution = resolution;
    result.weights.resize(expected);
    std::memcpy(result.weights.data(), bytes.data(), expected);
    out = std::move(result);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace hbn::terrain
