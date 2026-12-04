#include <hbn/destruction/fracture_asset.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(HBN_DESTRUCTION_HAS_PARCEL)
#include <parcel/assets/json.hpp>
#endif

namespace hbn::destruction {
namespace {

constexpr std::size_t kMaxFractureBytes = 8U * 1024U * 1024U;
constexpr std::size_t kMaxChunks = 64U;
constexpr std::size_t kMaxChunkVertices = 65536U;
constexpr std::size_t kMaxChunkIndices = 196608U;
constexpr std::size_t kMaxHullPoints = 4096U;
constexpr std::size_t kMaxSourceHashBytes = 256U;

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

std::uint64_t fnv1a64(std::string_view text, std::uint64_t hash = 14695981039346656037ULL) {
    for (const char character : text) {
        hash ^= static_cast<std::uint8_t>(character);
        hash *= 1099511628211ULL;
    }
    return hash;
}

#if defined(HBN_DESTRUCTION_HAS_PARCEL)

using JsonValue = parcel::assets::JsonValue;

bool finiteFloat(const double value) noexcept {
    return std::isfinite(value) && std::abs(value) <= 1.0e30;
}

Vec3 subtract3(const Vec3& a, const Vec3& b) noexcept {
    return Vec3{a.x - b.x, a.y - b.y, a.z - b.z};
}

float dot3(const Vec3& a, const Vec3& b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }

Vec3 cross3(const Vec3& a, const Vec3& b) noexcept {
    return Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

int hexDigit(const char value) noexcept {
    if (value >= '0' && value <= '9') {
        return value - '0';
    }
    if (value >= 'a' && value <= 'f') {
        return value - 'a' + 10;
    }
    if (value >= 'A' && value <= 'F') {
        return value - 'A' + 10;
    }
    return -1;
}

bool parseGuid(std::string_view text, asset::AssetGuid& out) {
    asset::AssetGuid result;
    std::size_t nibble = 0;
    for (const char character : text) {
        if (character == '-' || character == '{' || character == '}') {
            continue;
        }
        const int digit = hexDigit(character);
        if (digit < 0 || nibble >= result.bytes.size() * 2U) {
            return false;
        }
        const std::size_t byteIndex = nibble / 2U;
        if ((nibble & 1U) == 0U) {
            result.bytes[byteIndex] = static_cast<std::uint8_t>(digit << 4U);
        } else {
            result.bytes[byteIndex] = static_cast<std::uint8_t>(result.bytes[byteIndex] |
                                                                static_cast<std::uint8_t>(digit));
        }
        ++nibble;
    }
    if (nibble != result.bytes.size() * 2U || !result.valid()) {
        return false;
    }
    out = result;
    return true;
}

bool parseOptionalGuid(const JsonValue* value, asset::AssetGuid& out, const char* name,
                       std::string* error) {
    if (value == nullptr) {
        return true;
    }
    if (!value->IsString() || !parseGuid(value->string_value, out)) {
        return fail(error, std::string("fracture ") + name + " must be a non-zero GUID");
    }
    return true;
}

bool readU32(const JsonValue& value, std::uint32_t& out, const char* name, std::string* error) {
    if (!value.IsNumber() || !finiteFloat(value.number_value) || value.number_value < 0.0 ||
        value.number_value > 4294967295.0 || std::floor(value.number_value) != value.number_value) {
        return fail(error, std::string("fracture ") + name + " must be a valid uint32");
    }
    out = static_cast<std::uint32_t>(value.number_value);
    return true;
}

bool readFloat(const JsonValue& value, float& out, const char* name, std::string* error) {
    if (!value.IsNumber() || !finiteFloat(value.number_value)) {
        return fail(error, std::string("fracture ") + name + " must be a finite number");
    }
    out = static_cast<float>(value.number_value);
    return true;
}

bool parseVec3Array(const JsonValue& value, std::vector<Vec3>& out, const std::size_t limit,
                    const char* name, std::string* error) {
    if (!value.IsArray() || value.array_value.size() % 3U != 0U) {
        return fail(error, std::string("fracture ") + name + " must be a flat xyz array");
    }
    const std::size_t count = value.array_value.size() / 3U;
    if (count == 0U || count > limit) {
        return fail(error, std::string("fracture ") + name + " count is invalid");
    }
    out.resize(count);
    for (std::size_t index = 0; index < count; ++index) {
        Vec3 point;
        const std::size_t offset = index * 3U;
        if (!readFloat(value.array_value[offset], point.x, name, error) ||
            !readFloat(value.array_value[offset + 1U], point.y, name, error) ||
            !readFloat(value.array_value[offset + 2U], point.z, name, error)) {
            return false;
        }
        out[index] = point;
    }
    return true;
}

bool parseUvArray(const JsonValue& value, std::vector<Vec2>& out, const std::size_t limit,
                  const char* name, std::string* error) {
    if (!value.IsArray() || value.array_value.size() % 2U != 0U) {
        return fail(error, std::string("fracture ") + name + " must be a flat uv array");
    }
    const std::size_t count = value.array_value.size() / 2U;
    if (count == 0U || count > limit) {
        return fail(error, std::string("fracture ") + name + " count is invalid");
    }
    out.resize(count);
    for (std::size_t index = 0; index < count; ++index) {
        Vec2 uv;
        const std::size_t offset = index * 2U;
        if (!readFloat(value.array_value[offset], uv.x, name, error) ||
            !readFloat(value.array_value[offset + 1U], uv.y, name, error)) {
            return false;
        }
        out[index] = uv;
    }
    return true;
}

bool parseIndices(const JsonValue& value, std::vector<std::uint32_t>& out,
                  const std::size_t vertexCount, std::string* error) {
    if (!value.IsArray() || value.array_value.empty()) {
        return fail(error, "fracture chunk indices must be a non-empty array");
    }
    if (value.array_value.size() % 3U != 0U || value.array_value.size() > kMaxChunkIndices) {
        return fail(error, "fracture chunk indices must contain complete triangles");
    }
    out.reserve(value.array_value.size());
    for (const JsonValue& indexValue : value.array_value) {
        std::uint32_t index = 0;
        if (!readU32(indexValue, index, "chunk.indices", error)) {
            return false;
        }
        if (index >= vertexCount) {
            return fail(error, "fracture chunk index is outside the vertex range");
        }
        out.push_back(index);
    }
    return true;
}

bool parseTransform(const JsonValue& value, Mat4& out, std::string* error) {
    if (!value.IsArray() || value.array_value.size() != out.values.size()) {
        return fail(error, "fracture chunk localTransform must contain 16 floats");
    }
    for (std::size_t index = 0; index < out.values.size(); ++index) {
        if (!readFloat(value.array_value[index], out.values[index], "chunk.localTransform",
                       error)) {
            return false;
        }
    }
    return true;
}

bool nonCoplanarHull(const std::span<const Vec3> points) noexcept {
    if (points.size() < 4U) {
        return false;
    }
    std::size_t second = 0;
    for (std::size_t index = 1; index < points.size(); ++index) {
        const Vec3 edge = subtract3(points[index], points[0]);
        if (dot3(edge, edge) > 1.0e-12F) {
            second = index;
            break;
        }
    }
    if (second == 0) {
        return false;
    }
    Vec3 normal{};
    for (std::size_t index = second + 1U; index < points.size(); ++index) {
        const Vec3 firstEdge = subtract3(points[second], points[0]);
        const Vec3 secondEdge = subtract3(points[index], points[0]);
        normal = cross3(firstEdge, secondEdge);
        if (dot3(normal, normal) > 1.0e-12F) {
            break;
        }
    }
    if (dot3(normal, normal) <= 1.0e-12F) {
        return false;
    }
    for (std::size_t index = 1; index < points.size(); ++index) {
        if (std::abs(dot3(normal, subtract3(points[index], points[0]))) > 1.0e-6F) {
            return true;
        }
    }
    return false;
}

bool parseChunkGeometry(const JsonValue& object, FractureChunkDesc& chunk, std::string* error) {
    const JsonValue* positions = object.Find("positions");
    const JsonValue* normals = object.Find("normals");
    const JsonValue* uvs = object.Find("uvs");
    const JsonValue* indices = object.Find("indices");
    if (positions == nullptr) {
        if (normals != nullptr || uvs != nullptr || indices != nullptr) {
            return fail(error, "fracture chunk CPU geometry requires positions");
        }
        return true;
    }
    if (!parseVec3Array(*positions, chunk.positions, kMaxChunkVertices, "chunk.positions", error)) {
        return false;
    }
    if (indices == nullptr ||
        !parseIndices(*indices, chunk.indices, chunk.positions.size(), error)) {
        return false;
    }
    if (normals != nullptr) {
        if (!parseVec3Array(*normals, chunk.normals, kMaxChunkVertices, "chunk.normals", error) ||
            chunk.normals.size() != chunk.positions.size()) {
            return fail(error, "fracture chunk normals must match positions");
        }
    }
    if (uvs != nullptr) {
        if (!parseUvArray(*uvs, chunk.uvs, kMaxChunkVertices, "chunk.uvs", error) ||
            chunk.uvs.size() != chunk.positions.size()) {
            return fail(error, "fracture chunk uvs must match positions");
        }
    }
    return true;
}

bool parseChunk(const JsonValue& value, FractureChunkDesc& chunk, std::string* error) {
    if (!value.IsObject()) {
        return fail(error, "fracture chunk must be an object");
    }
    if (!parseOptionalGuid(value.Find("mesh"), chunk.meshAsset, "chunk.mesh", error) ||
        !parseOptionalGuid(value.Find("material"), chunk.material, "chunk.material", error)) {
        return false;
    }
    if (const JsonValue* mass = value.Find("mass")) {
        if (!readFloat(*mass, chunk.mass, "chunk.mass", error) || chunk.mass <= 0.0F) {
            return fail(error, "fracture chunk mass must be positive");
        }
    }
    if (const JsonValue* transform = value.Find("localTransform")) {
        if (!parseTransform(*transform, chunk.localTransform, error)) {
            return false;
        }
    }
    if (const JsonValue* hull = value.Find("convexHull")) {
        if (!parseVec3Array(*hull, chunk.convexHull, kMaxHullPoints, "chunk.convexHull", error)) {
            return false;
        }
        if (!nonCoplanarHull(chunk.convexHull)) {
            return fail(error, "fracture chunk convexHull is degenerate");
        }
    }
    if (!parseChunkGeometry(value, chunk, error)) {
        return false;
    }
    if (!chunk.meshAsset.valid() && chunk.positions.empty()) {
        return fail(error, "fracture chunk requires a mesh or CPU positions");
    }
    return true;
}

bool parseRoot(const JsonValue& root, FractureAsset& asset, std::string* error) {
    if (!root.IsObject()) {
        return fail(error, "fracture asset root must be an object");
    }
    const JsonValue* version = root.Find("version");
    if (version == nullptr || !version->IsNumber() || !finiteFloat(version->number_value) ||
        version->number_value != 1.0) {
        return fail(error, "fracture asset version must be 1");
    }
    asset.version = 1;

    const JsonValue* sourceMesh = root.Find("sourceMesh");
    if (sourceMesh == nullptr || !sourceMesh->IsString() ||
        !parseGuid(sourceMesh->string_value, asset.sourceMesh)) {
        return fail(error, "fracture sourceMesh must be a non-zero GUID");
    }
    const JsonValue* sourceHash = root.Find("sourceHash");
    if (sourceHash == nullptr || !sourceHash->IsString() || sourceHash->string_value.empty() ||
        sourceHash->string_value.size() > kMaxSourceHashBytes) {
        return fail(error, "fracture sourceHash must be a non-empty string");
    }
    asset.sourceHash = sourceHash->string_value;
    if (!parseOptionalGuid(root.Find("intactMesh"), asset.intactMesh, "intactMesh", error)) {
        return false;
    }
    if (const JsonValue* health = root.Find("health")) {
        if (!readFloat(*health, asset.health, "health", error) || asset.health < 0.0F) {
            return fail(error, "fracture health must be non-negative");
        }
    }
    if (const JsonValue* threshold = root.Find("impactThreshold")) {
        if (!readFloat(*threshold, asset.impactThreshold, "impactThreshold", error) ||
            asset.impactThreshold < 0.0F) {
            return fail(error, "fracture impactThreshold must be non-negative");
        }
    }
    if (const JsonValue* lifetime = root.Find("debrisLifetime")) {
        if (!readFloat(*lifetime, asset.debrisLifetime, "debrisLifetime", error) ||
            asset.debrisLifetime < 0.0F) {
            return fail(error, "fracture debrisLifetime must be non-negative");
        }
    }
    if (const JsonValue* maxChunks = root.Find("maxChunks")) {
        if (!readU32(*maxChunks, asset.maxChunks, "maxChunks", error) || asset.maxChunks == 0U ||
            asset.maxChunks > kMaxChunks) {
            return fail(error, "fracture maxChunks is outside the supported range");
        }
    }
    const JsonValue* chunks = root.Find("chunks");
    if (chunks == nullptr || !chunks->IsArray() || chunks->array_value.empty()) {
        return fail(error, "fracture chunks must be a non-empty array");
    }
    if (chunks->array_value.size() > kMaxChunks) {
        return fail(error, "fracture chunks exceeds the hard limit");
    }
    asset.chunks.resize(chunks->array_value.size());
    for (std::size_t index = 0; index < chunks->array_value.size(); ++index) {
        if (!parseChunk(chunks->array_value[index], asset.chunks[index], error)) {
            return false;
        }
    }
    return true;
}

#endif

} // namespace

bool fractureAssetParsingAvailable() noexcept {
#if defined(HBN_DESTRUCTION_HAS_PARCEL)
    return true;
#else
    return false;
#endif
}

bool fractureSourceHashMatches(const FractureAsset& asset,
                               const std::string_view expectedSourceHash) noexcept {
    return !expectedSourceHash.empty() && asset.sourceHash == expectedSourceHash;
}

std::uint64_t hashFractureBytes(const std::string_view text) noexcept { return fnv1a64(text); }

bool parseFractureAsset(const std::string_view text, FractureAsset& out, std::string* error) {
    if (text.size() > kMaxFractureBytes) {
        return fail(error, "fracture asset size is invalid");
    }
#if defined(HBN_DESTRUCTION_HAS_PARCEL)
    const auto parsed = parcel::assets::ParseJson(text);
    if (!parsed) {
        return fail(error, "fracture asset JSON parse failed: " + parsed.GetError().ToString());
    }
    FractureAsset result;
    if (!parseRoot(parsed.Value(), result, error)) {
        return false;
    }
    result.contentHash = hashFractureBytes(text);
    result.topologyHash = fnv1a64(result.sourceHash);
    result.topologyHash ^= static_cast<std::uint64_t>(result.chunks.size());
    out = std::move(result);
    if (error != nullptr) {
        error->clear();
    }
    return true;
#else
    (void)text;
    (void)out;
    return fail(error, "fracture asset JSON parsing is unavailable");
#endif
}

bool loadFractureAsset(asset::AssetService& assets, const std::string_view location,
                       FractureAsset& out, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (location.empty()) {
        return fail(error, "fracture asset location is empty");
    }
    if (!assets.initialized()) {
        return fail(error, "asset service is not initialized");
    }
    std::unique_ptr<asset::RawAssetReader> reader = assets.openRaw(location, error);
    if (reader == nullptr || !reader->valid()) {
        return fail(error, "failed to open fracture asset");
    }
    const std::uint64_t size = reader->size();
    if (size == 0 || size > kMaxFractureBytes) {
        return fail(error, "fracture asset size is invalid");
    }
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    if (!reader->read(0, std::span<std::byte>(bytes.data(), bytes.size()), error)) {
        return false;
    }
    return parseFractureAsset(
        std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), out, error);
}

void FractureAssetCache::clear() noexcept {
    assets_.clear();
    stats_ = {};
}

std::size_t FractureAssetCache::size() const noexcept { return assets_.size(); }

std::shared_ptr<const FractureAsset> FractureAssetCache::find(const std::string_view key) const {
    const auto found = assets_.find(std::string(key));
    return found == assets_.end() ? nullptr : found->second;
}

std::shared_ptr<const FractureAsset> FractureAssetCache::store(std::string key,
                                                               FractureAsset asset) {
    if (key.empty() || !asset.valid()) {
        return nullptr;
    }
    auto stored = std::make_shared<const FractureAsset>(std::move(asset));
    assets_[std::move(key)] = stored;
    stats_.entries = assets_.size();
    return stored;
}

bool FractureAssetCache::load(asset::AssetService& assets, const std::string_view location,
                              std::shared_ptr<const FractureAsset>& out, std::string* error) {
    ++stats_.lookups;
    if (const auto found = find(location); found != nullptr) {
        ++stats_.hits;
        out = found;
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    ++stats_.misses;
    FractureAsset asset;
    if (!loadFractureAsset(assets, location, asset, error)) {
        return false;
    }
    out = store(std::string(location), std::move(asset));
    return out != nullptr;
}

const FractureAssetCacheStats& FractureAssetCache::stats() const noexcept { return stats_; }

PrebakedFractureProvider::PrebakedFractureProvider(asset::AssetService& assets) noexcept
    : assets_(&assets) {}

bool PrebakedFractureProvider::fracture(const FractureRequest& request,
                                        std::vector<FractureChunkDesc>& chunks,
                                        std::string* error) {
    chunks.clear();
    if (assets_ == nullptr || !assets_->initialized()) {
        return fail(error, "fracture asset service is unavailable");
    }
    if (!request.mesh.valid()) {
        return fail(error, "fracture request has no mesh GUID");
    }
    const std::optional<asset::AssetInfo> info = assets_->findByGuid(request.mesh);
    if (!info.has_value()) {
        return fail(error, "fracture asset is not registered");
    }
    std::shared_ptr<const FractureAsset> asset;
    if (!cache_.load(*assets_, info->address, asset, error)) {
        return false;
    }
    if (!asset || !asset->valid()) {
        return fail(error, "fracture asset is invalid");
    }
    chunks = asset->chunks;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace hbn::destruction
