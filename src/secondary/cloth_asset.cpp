#include <hbn/secondary/cloth_asset.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(HBN_SECONDARY_HAS_PARCEL)
#include <parcel/assets/json.hpp>
#endif

namespace hbn::secondary {
namespace {

constexpr std::size_t kMaxClothBytes = 4U * 1024U * 1024U;
constexpr std::size_t kMaxPinnedVertices = 65536U;
constexpr std::size_t kMaxSkinBindings = 262144U;
constexpr std::size_t kMaxInfluencesPerVertex = 4U;
constexpr std::size_t kMaxBoneNameBytes = 256U;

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

[[maybe_unused]] int hexDigit(const char value) noexcept {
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

[[maybe_unused]] bool parseGuid(std::string_view text, asset::AssetGuid& out) {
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

[[maybe_unused]] bool finiteFloat(const double value) noexcept {
    return std::isfinite(value) && std::abs(value) <= 1.0e30;
}

#if defined(HBN_SECONDARY_HAS_PARCEL)

struct SkinGroup {
    std::uint32_t vertex = 0;
    std::vector<std::pair<std::string, float>> influences;
};

bool parsePinned(const std::vector<parcel::assets::JsonValue>& values,
                 std::vector<std::uint32_t>& out, std::string* error) {
    if (values.size() > kMaxPinnedVertices) {
        return fail(error, "cloth pinnedVertices exceeds the limit");
    }
    std::unordered_set<std::uint32_t> seen;
    seen.reserve(values.size());
    out.reserve(values.size());
    for (const parcel::assets::JsonValue& value : values) {
        if (!value.IsNumber() || !std::isfinite(value.number_value) || value.number_value < 0.0 ||
            value.number_value > 4294967295.0 ||
            std::floor(value.number_value) != value.number_value) {
            return fail(error, "cloth pinned vertex must be a valid uint32");
        }
        const auto index = static_cast<std::uint32_t>(value.number_value);
        if (seen.insert(index).second) {
            out.push_back(index);
        }
    }
    return true;
}

bool parseSkin(const std::vector<parcel::assets::JsonValue>& values,
               std::vector<ClothSkinBinding>& out, std::string* error) {
    if (values.size() > kMaxSkinBindings) {
        return fail(error, "cloth skin exceeds the binding limit");
    }
    std::vector<SkinGroup> groups;
    std::unordered_map<std::uint32_t, std::size_t> groupIndices;
    groups.reserve(values.size());
    groupIndices.reserve(values.size());
    for (const parcel::assets::JsonValue& value : values) {
        if (!value.IsObject()) {
            return fail(error, "cloth skin entry must be an object");
        }
        const parcel::assets::JsonValue* bone = value.Find("bone");
        const parcel::assets::JsonValue* vertex = value.Find("vertex");
        const parcel::assets::JsonValue* weight = value.Find("weight");
        if (bone == nullptr || !bone->IsString() || bone->string_value.empty() ||
            bone->string_value.size() > kMaxBoneNameBytes) {
            return fail(error, "cloth skin bone must be a non-empty string");
        }
        if (vertex == nullptr || !vertex->IsNumber() || !std::isfinite(vertex->number_value) ||
            vertex->number_value < 0.0 || vertex->number_value > 4294967295.0 ||
            std::floor(vertex->number_value) != vertex->number_value) {
            return fail(error, "cloth skin vertex must be a valid uint32");
        }
        if (weight == nullptr || !weight->IsNumber() || !finiteFloat(weight->number_value) ||
            weight->number_value < 0.0 || weight->number_value > 1.0) {
            return fail(error, "cloth skin weight must be in [0, 1]");
        }
        const float sourceWeight = static_cast<float>(weight->number_value);
        if (sourceWeight <= 0.0F) {
            continue;
        }
        const auto vertexIndex = static_cast<std::uint32_t>(vertex->number_value);
        std::size_t groupIndex = 0;
        const auto found = groupIndices.find(vertexIndex);
        if (found != groupIndices.end()) {
            groupIndex = found->second;
        } else {
            groupIndex = groups.size();
            groupIndices.emplace(vertexIndex, groupIndex);
            groups.push_back(SkinGroup{vertexIndex, {}});
        }
        SkinGroup& group = groups[groupIndex];
        const auto boneFound =
            std::find_if(group.influences.begin(), group.influences.end(),
                         [&bone](const std::pair<std::string, float>& influence) {
                             return influence.first == bone->string_value;
                         });
        if (boneFound != group.influences.end()) {
            boneFound->second += sourceWeight;
        } else {
            if (group.influences.size() >= kMaxInfluencesPerVertex) {
                return fail(error, "cloth skin has more than four weights for a vertex");
            }
            group.influences.emplace_back(bone->string_value, sourceWeight);
        }
    }

    out.reserve(groupIndices.size() * kMaxInfluencesPerVertex);
    for (const SkinGroup& group : groups) {
        float sum = 0.0F;
        for (const auto& [bone, weight] : group.influences) {
            (void)bone;
            sum += weight;
        }
        if (!(sum > 0.0F) || !std::isfinite(sum)) {
            continue;
        }
        for (const auto& [bone, weight] : group.influences) {
            out.push_back(ClothSkinBinding{group.vertex, bone, weight / sum});
        }
    }
    return true;
}

using JsonValue = parcel::assets::JsonValue;

bool readU32(const JsonValue& value, std::uint32_t& out, const char* name, std::string* error) {
    if (!value.IsNumber() || !std::isfinite(value.number_value) || value.number_value < 0.0 ||
        value.number_value > 4294967295.0 || std::floor(value.number_value) != value.number_value) {
        return fail(error, std::string("cloth ") + name + " must be a valid uint32");
    }
    out = static_cast<std::uint32_t>(value.number_value);
    return true;
}

bool readFloat(const JsonValue& value, float& out, const char* name, std::string* error) {
    if (!value.IsNumber() || !finiteFloat(value.number_value)) {
        return fail(error, std::string("cloth ") + name + " must be a finite number");
    }
    out = static_cast<float>(value.number_value);
    return true;
}

bool readBool(const JsonValue& value, bool& out, const char* name, std::string* error) {
    if (!value.IsBool()) {
        return fail(error, std::string("cloth ") + name + " must be a boolean");
    }
    out = value.bool_value;
    return true;
}

bool parseRoot(const JsonValue& root, ClothAsset& asset, std::string* error) {
    if (!root.IsObject()) {
        return fail(error, "cloth asset root must be an object");
    }
    const JsonValue* version = root.Find("version");
    if (version == nullptr || !version->IsNumber() || !std::isfinite(version->number_value) ||
        version->number_value < 0.0 || version->number_value > 4294967295.0 ||
        std::floor(version->number_value) != version->number_value) {
        return fail(error, "cloth asset version must be a valid uint32");
    }
    if (version->number_value != 1.0) {
        return fail(error, "cloth asset version is unsupported");
    }
    asset.version = 1;

    const JsonValue* sourceMesh = root.Find("sourceMesh");
    if (sourceMesh == nullptr || !sourceMesh->IsString() ||
        !parseGuid(sourceMesh->string_value, asset.sourceMesh)) {
        return fail(error, "cloth sourceMesh must be a non-zero GUID");
    }
    const JsonValue* sourceHash = root.Find("sourceHash");
    if (sourceHash == nullptr || !sourceHash->IsString() || sourceHash->string_value.empty() ||
        sourceHash->string_value.size() > 256U) {
        return fail(error, "cloth sourceHash must be a non-empty string");
    }
    asset.sourceHash = sourceHash->string_value;
    asset.topologyHash = hashClothBytes(asset.sourceHash);

    if (const JsonValue* pinned = root.Find("pinnedVertices")) {
        if (!pinned->IsArray()) {
            return fail(error, "cloth pinnedVertices must be an array");
        }
        if (!parsePinned(pinned->array_value, asset.pinnedVertices, error)) {
            return false;
        }
    }
    if (const JsonValue* skin = root.Find("skin")) {
        if (!skin->IsArray()) {
            return fail(error, "cloth skin must be an array");
        }
        if (!parseSkin(skin->array_value, asset.skin, error)) {
            return false;
        }
    }

    if (const JsonValue* jolt = root.Find("jolt")) {
        if (!jolt->IsObject()) {
            return fail(error, "cloth jolt must be an object");
        }
        if (const JsonValue* value = jolt->Find("pressure")) {
            if (!readFloat(*value, asset.pressure, "jolt.pressure", error)) {
                return false;
            }
        }
        if (const JsonValue* value = jolt->Find("friction")) {
            if (!readFloat(*value, asset.friction, "jolt.friction", error)) {
                return false;
            }
            if (asset.friction < 0.0F) {
                return fail(error, "cloth jolt.friction must be non-negative");
            }
        }
        if (const JsonValue* value = jolt->Find("restitution")) {
            if (!readFloat(*value, asset.restitution, "jolt.restitution", error)) {
                return false;
            }
            if (asset.restitution < 0.0F || asset.restitution > 1.0F) {
                return fail(error, "cloth jolt.restitution must be in [0, 1]");
            }
        }
        if (const JsonValue* value = jolt->Find("iterations")) {
            if (!readU32(*value, asset.iterations, "jolt.iterations", error)) {
                return false;
            }
            if (asset.iterations == 0U) {
                return fail(error, "cloth jolt.iterations must be positive");
            }
        }
        if (const JsonValue* value = jolt->Find("vertexRadius")) {
            if (!readFloat(*value, asset.vertexRadius, "jolt.vertexRadius", error)) {
                return false;
            }
            if (asset.vertexRadius < 0.0F) {
                return fail(error, "cloth jolt.vertexRadius must be non-negative");
            }
        }
        if (const JsonValue* value = jolt->Find("gravityFactor")) {
            if (!readFloat(*value, asset.gravityFactor, "jolt.gravityFactor", error)) {
                return false;
            }
        }
        if (const JsonValue* value = jolt->Find("doubleSided")) {
            if (!readBool(*value, asset.doubleSided, "jolt.doubleSided", error)) {
                return false;
            }
        }
    }

    if (const JsonValue* collision = root.Find("collision")) {
        if (!collision->IsObject()) {
            return fail(error, "cloth collision must be an object");
        }
        if (const JsonValue* layer = collision->Find("layer")) {
            if (!readU32(*layer, asset.layer, "collision.layer", error)) {
                return false;
            }
        }
        if (const JsonValue* mask = collision->Find("mask")) {
            if (!readU32(*mask, asset.mask, "collision.mask", error)) {
                return false;
            }
        }
    }
    if (const JsonValue* selfCollision = root.Find("selfCollision")) {
        if (!readBool(*selfCollision, asset.selfCollision, "selfCollision", error)) {
            return false;
        }
    }
    return true;
}

#endif

} // namespace

bool clothAssetParsingAvailable() noexcept {
#if defined(HBN_SECONDARY_HAS_PARCEL)
    return true;
#else
    return false;
#endif
}

std::uint64_t hashClothBytes(const std::string_view text) noexcept { return fnv1a64(text); }

bool parseClothAsset(const std::string_view text, ClothAsset& out, std::string* error) {
    if (text.size() > kMaxClothBytes) {
        return fail(error, "cloth asset size is invalid");
    }
#if defined(HBN_SECONDARY_HAS_PARCEL)
    const auto parsed = parcel::assets::ParseJson(text);
    if (!parsed) {
        return fail(error, "cloth asset JSON parse failed: " + parsed.GetError().ToString());
    }
    ClothAsset result;
    if (!parseRoot(parsed.Value(), result, error)) {
        return false;
    }
    result.contentHash = hashClothBytes(text);
    out = std::move(result);
    if (error != nullptr) {
        error->clear();
    }
    return true;
#else
    (void)text;
    (void)out;
    return fail(error, "cloth asset JSON parsing is unavailable");
#endif
}

bool loadClothAsset(asset::AssetService& assets, const std::string_view location, ClothAsset& out,
                    std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (location.empty()) {
        return fail(error, "cloth asset location is empty");
    }
    if (!assets.initialized()) {
        return fail(error, "asset service is not initialized");
    }
    std::unique_ptr<asset::RawAssetReader> reader = assets.openRaw(location, error);
    if (reader == nullptr || !reader->valid()) {
        return fail(error, "failed to open cloth asset");
    }
    const std::uint64_t size = reader->size();
    if (size == 0 || size > kMaxClothBytes) {
        return fail(error, "cloth asset size is invalid");
    }
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    if (!reader->read(0, std::span<std::byte>(bytes.data(), bytes.size()), error)) {
        return false;
    }
    return parseClothAsset(
        std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), out, error);
}

} // namespace hbn::secondary
