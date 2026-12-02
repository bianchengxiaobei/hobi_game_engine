#include <hbn/script_csharp/property_bag.hpp>

#include "script_property_bag_generated.h"

#include <flatbuffers/flatbuffers.h>

#include <cstring>
#include <utility>

namespace hbn::script {
namespace {

namespace schema = hbn::script::schema;

schema::PropertyKind toSchemaKind(const PropertyType type) noexcept {
    switch (type) {
    case PropertyType::Int:
        return schema::PropertyKind_Int;
    case PropertyType::Float:
        return schema::PropertyKind_Float;
    case PropertyType::Bool:
        return schema::PropertyKind_Bool;
    case PropertyType::String:
        return schema::PropertyKind_String;
    case PropertyType::Vec3:
        return schema::PropertyKind_Vec3;
    case PropertyType::Entity:
        return schema::PropertyKind_Entity;
    case PropertyType::Asset:
        return schema::PropertyKind_Asset;
    case PropertyType::Vec2:
        return schema::PropertyKind_Vec2;
    case PropertyType::Vec4:
        return schema::PropertyKind_Vec4;
    }
    return schema::PropertyKind_Int;
}

} // namespace

PropertyValue PropertyValue::integer(const std::int64_t number) {
    return PropertyValue{PropertyType::Int, number};
}

PropertyValue PropertyValue::floating(const double number) {
    return PropertyValue{PropertyType::Float, number};
}

PropertyValue PropertyValue::boolean(const bool flag) {
    return PropertyValue{PropertyType::Bool, flag};
}

PropertyValue PropertyValue::string(std::string text) {
    return PropertyValue{PropertyType::String, std::move(text)};
}

PropertyValue PropertyValue::vector(const PropertyVec3 vector) {
    return PropertyValue{PropertyType::Vec3, vector};
}

PropertyValue PropertyValue::vector2(const PropertyVec2 vector) {
    return PropertyValue{PropertyType::Vec2, vector};
}

PropertyValue PropertyValue::vector4(const PropertyVec4 vector) {
    return PropertyValue{PropertyType::Vec4, vector};
}

PropertyValue PropertyValue::entity(const PersistentId id) {
    return PropertyValue{PropertyType::Entity, id};
}

PropertyValue PropertyValue::asset(std::string guid) {
    return PropertyValue{PropertyType::Asset, std::move(guid)};
}

void PropertyBag::clear() { values_.clear(); }

bool PropertyBag::empty() const noexcept { return values_.empty(); }

std::size_t PropertyBag::size() const noexcept { return values_.size(); }

void PropertyBag::set(std::string name, PropertyValue value) {
    values_.insert_or_assign(std::move(name), std::move(value));
}

void PropertyBag::setInt(std::string name, const std::int64_t value) {
    set(std::move(name), PropertyValue::integer(value));
}

void PropertyBag::setFloat(std::string name, const double value) {
    set(std::move(name), PropertyValue::floating(value));
}

void PropertyBag::setBool(std::string name, const bool value) {
    set(std::move(name), PropertyValue::boolean(value));
}

void PropertyBag::setString(std::string name, std::string value) {
    set(std::move(name), PropertyValue::string(std::move(value)));
}

void PropertyBag::setVec2(std::string name, const PropertyVec2 value) {
    set(std::move(name), PropertyValue::vector2(value));
}

void PropertyBag::setVec3(std::string name, const PropertyVec3 value) {
    set(std::move(name), PropertyValue::vector(value));
}

void PropertyBag::setVec4(std::string name, const PropertyVec4 value) {
    set(std::move(name), PropertyValue::vector4(value));
}

void PropertyBag::setEntity(std::string name, const PersistentId value) {
    set(std::move(name), PropertyValue::entity(value));
}

void PropertyBag::setAsset(std::string name, std::string guid) {
    set(std::move(name), PropertyValue::asset(std::move(guid)));
}

const PropertyValue* PropertyBag::find(const std::string_view name) const noexcept {
    const auto it = values_.find(name);
    return it != values_.end() ? &it->second : nullptr;
}

bool PropertyBag::getInt(const std::string_view name, std::int64_t& value) const noexcept {
    const PropertyValue* entry = find(name);
    if (entry == nullptr || entry->type != PropertyType::Int) {
        return false;
    }
    const auto* number = std::get_if<std::int64_t>(&entry->value);
    if (number == nullptr) {
        return false;
    }
    value = *number;
    return true;
}

bool PropertyBag::getFloat(const std::string_view name, double& value) const noexcept {
    const PropertyValue* entry = find(name);
    if (entry == nullptr || entry->type != PropertyType::Float) {
        return false;
    }
    const auto* number = std::get_if<double>(&entry->value);
    if (number == nullptr) {
        return false;
    }
    value = *number;
    return true;
}

bool PropertyBag::getBool(const std::string_view name, bool& value) const noexcept {
    const PropertyValue* entry = find(name);
    if (entry == nullptr || entry->type != PropertyType::Bool) {
        return false;
    }
    const auto* flag = std::get_if<bool>(&entry->value);
    if (flag == nullptr) {
        return false;
    }
    value = *flag;
    return true;
}

bool PropertyBag::getString(const std::string_view name, std::string& value) const {
    const PropertyValue* entry = find(name);
    if (entry == nullptr || entry->type != PropertyType::String) {
        return false;
    }
    const auto* text = std::get_if<std::string>(&entry->value);
    if (text == nullptr) {
        return false;
    }
    value = *text;
    return true;
}

bool PropertyBag::getVec3(const std::string_view name, PropertyVec3& value) const noexcept {
    const PropertyValue* entry = find(name);
    if (entry == nullptr || entry->type != PropertyType::Vec3) {
        return false;
    }
    const auto* vector = std::get_if<PropertyVec3>(&entry->value);
    if (vector == nullptr) {
        return false;
    }
    value = *vector;
    return true;
}

bool PropertyBag::getVec2(const std::string_view name, PropertyVec2& value) const noexcept {
    const PropertyValue* entry = find(name);
    if (entry == nullptr || entry->type != PropertyType::Vec2) {
        return false;
    }
    const auto* vector = std::get_if<PropertyVec2>(&entry->value);
    if (vector == nullptr) {
        return false;
    }
    value = *vector;
    return true;
}

bool PropertyBag::getVec4(const std::string_view name, PropertyVec4& value) const noexcept {
    const PropertyValue* entry = find(name);
    if (entry == nullptr || entry->type != PropertyType::Vec4) {
        return false;
    }
    const auto* vector = std::get_if<PropertyVec4>(&entry->value);
    if (vector == nullptr) {
        return false;
    }
    value = *vector;
    return true;
}
bool PropertyBag::getEntity(const std::string_view name, PersistentId& value) const noexcept {
    const PropertyValue* entry = find(name);
    if (entry == nullptr || entry->type != PropertyType::Entity) {
        return false;
    }
    const auto* id = std::get_if<PersistentId>(&entry->value);
    if (id == nullptr) {
        return false;
    }
    value = *id;
    return true;
}

bool PropertyBag::getAsset(const std::string_view name, std::string& value) const {
    const PropertyValue* entry = find(name);
    if (entry == nullptr || entry->type != PropertyType::Asset) {
        return false;
    }
    const auto* guid = std::get_if<std::string>(&entry->value);
    if (guid == nullptr) {
        return false;
    }
    value = *guid;
    return true;
}

const PropertyBag::Map& PropertyBag::entries() const noexcept { return values_; }

std::vector<std::byte> PropertyBag::serialize() const {
    flatbuffers::FlatBufferBuilder builder(1024);
    std::vector<flatbuffers::Offset<schema::PropertyEntry>> entries;
    entries.reserve(values_.size());

    for (const auto& [name, value] : values_) {
        const auto nameOffset = builder.CreateString(name);
        std::int64_t intValue = 0;
        double floatValue = 0.0;
        bool boolValue = false;
        flatbuffers::Offset<flatbuffers::String> stringValue;
        schema::Vec2 vec2Value;
        schema::Vec3 vec3Value;
        schema::Vec4 vec4Value;
        std::uint64_t refValue = 0;

        switch (value.type) {
        case PropertyType::Int:
            if (const auto* number = std::get_if<std::int64_t>(&value.value)) {
                intValue = *number;
            }
            break;
        case PropertyType::Float:
            if (const auto* number = std::get_if<double>(&value.value)) {
                floatValue = *number;
            }
            break;
        case PropertyType::Bool:
            if (const auto* flag = std::get_if<bool>(&value.value)) {
                boolValue = *flag;
            }
            break;
        case PropertyType::String:
        case PropertyType::Asset:
            if (const auto* text = std::get_if<std::string>(&value.value)) {
                stringValue = builder.CreateString(*text);
            }
            break;
        case PropertyType::Vec2:
            if (const auto* vector = std::get_if<PropertyVec2>(&value.value)) {
                vec2Value = schema::Vec2(vector->x, vector->y);
            }
            break;
        case PropertyType::Vec3:
            if (const auto* vector = std::get_if<PropertyVec3>(&value.value)) {
                vec3Value = schema::Vec3(vector->x, vector->y, vector->z);
            }
            break;
        case PropertyType::Vec4:
            if (const auto* vector = std::get_if<PropertyVec4>(&value.value)) {
                vec4Value = schema::Vec4(vector->x, vector->y, vector->z, vector->w);
            }
            break;
        case PropertyType::Entity:
            if (const auto* id = std::get_if<PersistentId>(&value.value)) {
                refValue = id->value;
            }
            break;
        }

        entries.push_back(schema::CreatePropertyEntry(
            builder, nameOffset, toSchemaKind(value.type), intValue, floatValue, boolValue,
            stringValue, &vec3Value, refValue, &vec2Value, &vec4Value));
    }

    const auto root = schema::CreatePropertyBag(builder, builder.CreateVector(entries));
    builder.Finish(root);

    std::vector<std::byte> bytes(static_cast<std::size_t>(builder.GetSize()));
    std::memcpy(bytes.data(), builder.GetBufferPointer(), builder.GetSize());
    return bytes;
}

std::optional<PropertyBag> PropertyBag::deserialize(const std::span<const std::byte> bytes) {
    if (bytes.empty() || bytes.size() > 64U * 1024U * 1024U) {
        return std::nullopt;
    }

    const auto* data = reinterpret_cast<const std::uint8_t*>(bytes.data());
    flatbuffers::Verifier verifier(data, bytes.size());
    if (!schema::VerifyPropertyBagBuffer(verifier)) {
        return std::nullopt;
    }

    const schema::PropertyBag* root = schema::GetPropertyBag(data);
    if (root == nullptr) {
        return std::nullopt;
    }

    PropertyBag result;
    const auto* entries = root->entries();
    if (entries == nullptr) {
        return result;
    }

    for (const schema::PropertyEntry* entry : *entries) {
        if (entry == nullptr || entry->name() == nullptr) {
            continue;
        }
        std::string name = entry->name()->str();
        switch (entry->kind()) {
        case schema::PropertyKind_Int:
            result.setInt(std::move(name), entry->int_value());
            break;
        case schema::PropertyKind_Float:
            result.setFloat(std::move(name), entry->float_value());
            break;
        case schema::PropertyKind_Bool:
            result.setBool(std::move(name), entry->bool_value());
            break;
        case schema::PropertyKind_String:
            result.setString(std::move(name),
                             entry->string_value() != nullptr ? entry->string_value()->str() : "");
            break;
        case schema::PropertyKind_Vec3: {
            const schema::Vec3* vector = entry->vec3_value();
            const PropertyVec3 value = vector != nullptr
                                           ? PropertyVec3{vector->x(), vector->y(), vector->z()}
                                           : PropertyVec3{};
            result.setVec3(std::move(name), value);
            break;
        }
        case schema::PropertyKind_Vec2: {
            const schema::Vec2* vector = entry->vec2_value();
            const PropertyVec2 value =
                vector != nullptr ? PropertyVec2{vector->x(), vector->y()} : PropertyVec2{};
            result.setVec2(std::move(name), value);
            break;
        }
        case schema::PropertyKind_Vec4: {
            const schema::Vec4* vector = entry->vec4_value();
            const PropertyVec4 value =
                vector != nullptr ? PropertyVec4{vector->x(), vector->y(), vector->z(), vector->w()}
                                  : PropertyVec4{};
            result.setVec4(std::move(name), value);
            break;
        }
        case schema::PropertyKind_Entity:
            result.setEntity(std::move(name), PersistentId(entry->ref_value()));
            break;
        case schema::PropertyKind_Asset:
            result.setAsset(std::move(name),
                            entry->string_value() != nullptr ? entry->string_value()->str() : "");
            break;
        }
    }
    return result;
}

} // namespace hbn::script
