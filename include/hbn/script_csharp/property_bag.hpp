#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <hbn/core/ids.hpp>

namespace hbn::script {

enum class PropertyType : std::uint8_t {
    Int,
    Float,
    Bool,
    String,
    Vec3,
    Entity,
    Asset,
    Vec2,
    Vec4,
};

struct PropertyVec2 {
    float x = 0.0F;
    float y = 0.0F;
};

struct PropertyVec3 {
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;
};

struct PropertyVec4 {
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;
    float w = 0.0F;
};

struct PropertyValue {
    using Storage = std::variant<std::int64_t, double, bool, std::string, PropertyVec3,
                                 PropertyVec2, PropertyVec4, PersistentId>;

    PropertyType type = PropertyType::Int;
    Storage value = std::int64_t{0};

    static PropertyValue integer(std::int64_t number);
    static PropertyValue floating(double number);
    static PropertyValue boolean(bool flag);
    static PropertyValue string(std::string text);
    static PropertyValue vector(PropertyVec3 vector);
    static PropertyValue vector2(PropertyVec2 vector);
    static PropertyValue vector4(PropertyVec4 vector);
    static PropertyValue entity(PersistentId id);
    static PropertyValue asset(std::string guid);
};

class PropertyBag {
  public:
    using Map = std::map<std::string, PropertyValue, std::less<>>;

    void clear();
    [[nodiscard]] bool empty() const noexcept;
    [[nodiscard]] std::size_t size() const noexcept;

    void set(std::string name, PropertyValue value);
    void setInt(std::string name, std::int64_t value);
    void setFloat(std::string name, double value);
    void setBool(std::string name, bool value);
    void setString(std::string name, std::string value);
    void setVec2(std::string name, PropertyVec2 value);
    void setVec3(std::string name, PropertyVec3 value);
    void setVec4(std::string name, PropertyVec4 value);
    void setEntity(std::string name, PersistentId value);
    void setAsset(std::string name, std::string guid);

    [[nodiscard]] const PropertyValue* find(std::string_view name) const noexcept;
    [[nodiscard]] bool getInt(std::string_view name, std::int64_t& value) const noexcept;
    [[nodiscard]] bool getFloat(std::string_view name, double& value) const noexcept;
    [[nodiscard]] bool getBool(std::string_view name, bool& value) const noexcept;
    [[nodiscard]] bool getString(std::string_view name, std::string& value) const;
    [[nodiscard]] bool getVec2(std::string_view name, PropertyVec2& value) const noexcept;
    [[nodiscard]] bool getVec3(std::string_view name, PropertyVec3& value) const noexcept;
    [[nodiscard]] bool getVec4(std::string_view name, PropertyVec4& value) const noexcept;
    [[nodiscard]] bool getEntity(std::string_view name, PersistentId& value) const noexcept;
    [[nodiscard]] bool getAsset(std::string_view name, std::string& value) const;

    [[nodiscard]] const Map& entries() const noexcept;
    [[nodiscard]] std::vector<std::byte> serialize() const;
    static std::optional<PropertyBag> deserialize(std::span<const std::byte> bytes);

  private:
    Map values_;
};

} // namespace hbn::script
