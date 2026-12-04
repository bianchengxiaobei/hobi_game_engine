#include <hbn/scene/avatar_asset.hpp>

#if defined(HBN_HAS_PARCEL)
#include <parcel/assets/json.hpp>
#endif

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

namespace hbn::scene {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

#if defined(HBN_HAS_PARCEL)
using Json = parcel::assets::JsonValue;

std::string childPath(std::string_view path, std::string_view key) {
    std::string result(path);
    if (!result.empty()) {
        result.push_back('.');
    }
    result.append(key);
    return result;
}

std::string indexPath(std::string_view path, std::size_t index) {
    return std::string(path) + "[" + std::to_string(index) + "]";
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

bool readInt(const Json& value, std::int32_t& out, std::string_view path, std::string* error) {
    if (!value.IsNumber() || !std::isfinite(value.number_value) ||
        std::floor(value.number_value) != value.number_value ||
        value.number_value < static_cast<double>(std::numeric_limits<std::int32_t>::min()) ||
        value.number_value > static_cast<double>(std::numeric_limits<std::int32_t>::max())) {
        return fail(error, std::string(path) + " must be an int32");
    }
    out = static_cast<std::int32_t>(value.number_value);
    return true;
}

bool parseRoot(const Json& root, animation::HumanoidAvatarDesc& out, std::string* error) {
    if (!root.IsObject()) {
        return fail(error, "humanoid avatar root must be an object");
    }
    if (const Json* version = root.Find("version")) {
        std::int32_t value = 0;
        if (!readInt(*version, value, "version", error) || value != 1) {
            return fail(error, "humanoid avatar version must be 1");
        }
    }
    out.version = 1;
    if (const Json* skeleton = root.Find("skeleton");
        skeleton != nullptr && !readString(*skeleton, out.skeleton, "skeleton", error)) {
        return false;
    }
    if (const Json* hipsHeight = root.Find("hipsHeight");
        hipsHeight != nullptr && !readFloat(*hipsHeight, out.hipsHeight, "hipsHeight", error)) {
        return false;
    }
    if (!std::isfinite(out.hipsHeight) || out.hipsHeight < 0.0f) {
        return fail(error, "hipsHeight must be finite and non-negative");
    }
    const Json* bones = root.Find("bones");
    if (bones == nullptr || !bones->IsArray() || bones->array_value.empty()) {
        return fail(error, "bones must be a non-empty array");
    }
    out.bones.reserve(bones->array_value.size());
    for (std::size_t index = 0; index < bones->array_value.size(); ++index) {
        const Json& object = bones->array_value[index];
        const std::string path = indexPath("bones", index);
        if (!object.IsObject()) {
            return fail(error, path + " must be an object");
        }
        animation::HumanoidAvatarBinding binding;
        const Json* role = object.Find("role");
        const Json* bone = object.Find("bone");
        if (role == nullptr ||
            !readString(*role, binding.role, childPath(path, "role"), error) ||
            binding.role.empty()) {
            return fail(error, childPath(path, "role") + " must be non-empty");
        }
        if (bone == nullptr ||
            !readString(*bone, binding.bone, childPath(path, "bone"), error) ||
            binding.bone.empty()) {
            return fail(error, childPath(path, "bone") + " must be non-empty");
        }
        out.bones.push_back(std::move(binding));
    }
    return true;
}
#endif

} // namespace

bool parseHumanoidAvatar(std::string_view json, animation::HumanoidAvatarDesc& out,
                         std::string* error) {
#if defined(HBN_HAS_PARCEL)
    auto parsed = parcel::assets::ParseJson(json);
    if (!parsed) {
        return fail(error, "humanoid avatar JSON parse failed: " + parsed.GetError().ToString());
    }
    animation::HumanoidAvatarDesc result;
    if (!parseRoot(parsed.Value(), result, error)) {
        return false;
    }
    out = std::move(result);
    return true;
#else
    (void)json;
    (void)out;
    return fail(error, "Parcel JSON runtime is unavailable");
#endif
}

} // namespace hbn::scene
