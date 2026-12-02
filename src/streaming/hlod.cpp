#include <hbn/streaming/hlod.hpp>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>
#include <utility>

#if defined(HBN_HAS_PARCEL)
#include <parcel/assets/json.hpp>
#endif

namespace hbn::streaming {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

bool finiteVec3(Vec3 value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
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

bool readOptionalString(const Json& object, std::string_view key, std::string& out,
                        std::string_view path, std::string* error) {
    const Json* value = member(object, key);
    return value == nullptr || readString(*value, out, childPath(path, key), error);
}

bool readBounds(const Json& value, HlodBounds& out, std::string_view path, std::string* error) {
    if (!value.IsArray() || value.array_value.size() != 6) {
        return fail(error, std::string(path) + " must be an array of 6 numbers");
    }
    float values[6]{};
    for (std::size_t index = 0; index < 6; ++index) {
        if (!readFloat(value.array_value[index], values[index], path, error)) {
            return false;
        }
    }
    out.min = Vec3{values[0], values[1], values[2]};
    out.max = Vec3{values[3], values[4], values[5]};
    if (out.min.x > out.max.x || out.min.y > out.max.y || out.min.z > out.max.z) {
        return fail(error, std::string(path) + " min must not exceed max");
    }
    return true;
}

bool readLod(const Json& object, std::size_t index, HlodLod& out, std::string_view path,
             std::string* error) {
    const std::string itemPath = std::string(path) + "[" + std::to_string(index) + "]";
    if (!object.IsObject()) {
        return fail(error, itemPath + " must be an object");
    }
    if (!readOptionalString(object, "mesh", out.mesh, itemPath, error) ||
        !readOptionalString(object, "material", out.material, itemPath, error)) {
        return false;
    }
    const Json* distance = member(object, "maxDistance");
    if (distance == nullptr) {
        return fail(error, itemPath + ".maxDistance is required");
    }
    if (!readFloat(*distance, out.maxDistance, itemPath + ".maxDistance", error)) {
        return false;
    }
    if (!(out.maxDistance > 0.0f)) {
        return fail(error, itemPath + ".maxDistance must be positive");
    }
    return true;
}

bool readCluster(const Json& object, std::size_t index, HlodCluster& out, std::string_view path,
                 std::string* error) {
    const std::string itemPath = std::string(path) + "[" + std::to_string(index) + "]";
    if (!object.IsObject()) {
        return fail(error, itemPath + " must be an object");
    }
    const Json* bounds = member(object, "bounds");
    if (bounds == nullptr) {
        return fail(error, itemPath + ".bounds is required");
    }
    if (!readBounds(*bounds, out.bounds, itemPath + ".bounds", error)) {
        return false;
    }
    if (!readOptionalString(object, "proxy", out.proxy, itemPath, error)) {
        return false;
    }
    if (out.proxy != "mesh" && out.proxy != "bounds") {
        return fail(error, itemPath + ".proxy must be 'mesh' or 'bounds'");
    }

    const Json* lods = member(object, "lods");
    if (lods == nullptr || !lods->IsArray()) {
        return fail(error, itemPath + ".lods must be an array");
    }
    out.lods.clear();
    out.lods.reserve(lods->array_value.size());
    for (std::size_t lodIndex = 0; lodIndex < lods->array_value.size(); ++lodIndex) {
        HlodLod lod;
        if (!readLod(lods->array_value[lodIndex], lodIndex, lod, itemPath + ".lods", error)) {
            return false;
        }
        if (!out.lods.empty() && lod.maxDistance < out.lods.back().maxDistance) {
            return fail(error, itemPath + ".lods maxDistance must be non-decreasing");
        }
        if (out.proxy == "mesh" && lod.mesh.empty()) {
            return fail(error, itemPath + ".lods mesh is required for mesh proxies");
        }
        out.lods.push_back(std::move(lod));
    }
    if (out.lods.empty()) {
        return fail(error, itemPath + ".lods must not be empty");
    }
    return true;
}

bool parseRoot(const Json& root, HlodAsset& out, std::string* error) {
    if (!root.IsObject()) {
        return fail(error, "HLOD root must be an object");
    }
    const Json* schema = member(root, "schema");
    if (schema == nullptr || !schema->IsNumber() || !std::isfinite(schema->number_value) ||
        schema->number_value != static_cast<double>(kHlodSchema)) {
        return fail(error, "unsupported HLOD schema");
    }
    out.schema = kHlodSchema;
    if (!readOptionalString(root, "cell", out.cell, "", error)) {
        return false;
    }

    const Json* clusters = member(root, "clusters");
    if (clusters == nullptr || !clusters->IsArray()) {
        return fail(error, "clusters must be an array");
    }
    out.clusters.clear();
    out.clusters.reserve(clusters->array_value.size());
    for (std::size_t index = 0; index < clusters->array_value.size(); ++index) {
        HlodCluster cluster;
        if (!readCluster(clusters->array_value[index], index, cluster, "clusters", error)) {
            return false;
        }
        out.clusters.push_back(std::move(cluster));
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

float distanceToBounds(Vec3 point, const HlodBounds& bounds) noexcept {
    const auto axisDistance = [](float value, float minValue, float maxValue) {
        if (value < minValue) {
            return minValue - value;
        }
        if (value > maxValue) {
            return value - maxValue;
        }
        return 0.0f;
    };
    const float x = axisDistance(point.x, bounds.min.x, bounds.max.x);
    const float y = axisDistance(point.y, bounds.min.y, bounds.max.y);
    const float z = axisDistance(point.z, bounds.min.z, bounds.max.z);
    return std::sqrt(x * x + y * y + z * z);
}

} // namespace

bool parseHlodAsset(std::string_view text, HlodAsset& out, std::string* error) {
#if defined(HBN_HAS_PARCEL)
    auto parsed = parcel::assets::ParseJson(text);
    if (!parsed) {
        return fail(error, parsed.GetError().ToString());
    }
    HlodAsset result;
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
    return fail(error, "HLOD asset parsing requires Parcel");
#endif
}

bool parseHlodAsset(std::span<const std::byte> bytes, HlodAsset& out, std::string* error) {
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    return parseHlodAsset(text, out, error);
}

std::string serializeHlodAsset(const HlodAsset& asset) {
    std::string out;
    out += "{\n  \"schema\": ";
    out += std::to_string(asset.schema);
    out += ",\n";
    if (!asset.cell.empty()) {
        out += "  \"cell\": ";
        appendString(out, asset.cell);
        out += ",\n";
    }
    out += "  \"clusters\": [";
    for (std::size_t clusterIndex = 0; clusterIndex < asset.clusters.size(); ++clusterIndex) {
        const HlodCluster& cluster = asset.clusters[clusterIndex];
        if (clusterIndex != 0) {
            out.push_back(',');
        }
        out += "\n    {\n      \"bounds\": [";
        appendFloat(out, cluster.bounds.min.x);
        out += ", ";
        appendFloat(out, cluster.bounds.min.y);
        out += ", ";
        appendFloat(out, cluster.bounds.min.z);
        out += ", ";
        appendFloat(out, cluster.bounds.max.x);
        out += ", ";
        appendFloat(out, cluster.bounds.max.y);
        out += ", ";
        appendFloat(out, cluster.bounds.max.z);
        out += "],\n      \"proxy\": ";
        appendString(out, cluster.proxy);
        out += ",\n      \"lods\": [";
        for (std::size_t lodIndex = 0; lodIndex < cluster.lods.size(); ++lodIndex) {
            const HlodLod& lod = cluster.lods[lodIndex];
            if (lodIndex != 0) {
                out.push_back(',');
            }
            out += "\n        {";
            bool first = true;
            if (!lod.mesh.empty()) {
                out += "\"mesh\": ";
                appendString(out, lod.mesh);
                first = false;
            }
            if (!lod.material.empty()) {
                if (!first) {
                    out += ", ";
                }
                out += "\"material\": ";
                appendString(out, lod.material);
                first = false;
            }
            if (!first) {
                out += ", ";
            }
            out += "\"maxDistance\": ";
            appendFloat(out, lod.maxDistance);
            out += "}";
        }
        out += "\n      ]\n    }";
    }
    if (!asset.clusters.empty()) {
        out += "\n  ";
    }
    out += "]\n}\n";
    return out;
}

std::vector<HlodProxy> selectHlodProxies(
    const WorldPartition& partition, const std::unordered_map<std::uint16_t, HlodAsset>& assets,
    Vec3 camera, float radius, const HlodCellActiveFn& isCellActive) {
    std::vector<HlodProxy> result;
    if (!finiteVec3(camera) || !(radius > 0.0f) || !std::isfinite(radius) ||
        assets.empty() || partition.empty()) {
        return result;
    }

    for (const CellDesc& cell : partition.cells()) {
        const auto assetIt = assets.find(cell.slot);
        if (assetIt == assets.end()) {
            continue;
        }
        if (isCellActive && isCellActive(cell.slot)) {
            continue;
        }
        const HlodAsset& asset = assetIt->second;
        for (std::size_t clusterIndex = 0; clusterIndex < asset.clusters.size(); ++clusterIndex) {
            const HlodCluster& cluster = asset.clusters[clusterIndex];
            const float distance = distanceToBounds(camera, cluster.bounds);
            if (distance > radius) {
                continue;
            }
            if (cluster.lods.empty()) {
                continue;
            }
            std::size_t lodIndex = cluster.lods.size() - 1;
            for (std::size_t index = 0; index < cluster.lods.size(); ++index) {
                if (distance <= cluster.lods[index].maxDistance) {
                    lodIndex = index;
                    break;
                }
            }
            result.push_back(HlodProxy{cell.slot, static_cast<std::uint16_t>(clusterIndex),
                                        static_cast<std::uint32_t>(lodIndex), distance,
                                        cluster.lods[lodIndex].maxDistance});
        }
    }

    std::sort(result.begin(), result.end(), [](const HlodProxy& left, const HlodProxy& right) {
        if (left.slot != right.slot) {
            return left.slot < right.slot;
        }
        return left.cluster < right.cluster;
    });
    return result;
}

} // namespace hbn::streaming
