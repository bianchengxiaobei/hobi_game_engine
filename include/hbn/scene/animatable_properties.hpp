#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <hbn/core/ids.hpp>

namespace hbn {

class World;

// A single animatable float channel exposed to Timeline/Animator track curves.
// `path` names the source component (for example "LocalTransform"), while
// `attribute` names the field ("position.x" or "weights[2]").
struct AnimatableProperty {
    std::string path;
    std::string attribute;
    std::uint32_t hash = 0;
};

// Registry of float-addressable entity properties. Only registered descriptors
// are writable; no runtime reflection or raw memory access is performed.
class AnimatablePropertyRegistry {
  public:
    using PropertyHash = std::uint32_t;
    using Getter = bool (*)(const World& world, PersistentId entity, float& value);
    using Setter = bool (*)(World& world, PersistentId entity, float value);

    AnimatablePropertyRegistry();
    ~AnimatablePropertyRegistry();

    AnimatablePropertyRegistry(const AnimatablePropertyRegistry&) = delete;
    AnimatablePropertyRegistry& operator=(const AnimatablePropertyRegistry&) = delete;

    // Registers all engine built-in component fields. Safe to call repeatedly.
    void registerBuiltins();
    bool builtinsRegistered() const noexcept;

    // Appends a module/plugin property. Returns false on null callbacks or when
    // the same hash is already registered with a different path/attribute.
    bool registerProperty(std::string path, std::string attribute, Getter getter,
                          Setter setter);

    bool setFloat(World& world, PersistentId entity, PropertyHash hash, float value);
    bool getFloat(const World& world, PersistentId entity, PropertyHash hash,
                  float& value) const;

    // Properties available on this entity (component presence is checked).
    std::vector<AnimatableProperty> list(const World& world, PersistentId entity) const;
    // All registered descriptors, regardless of entity contents.
    std::vector<AnimatableProperty> list() const;

    // Matches TimelineCpp combinePropertyHash: FNV-1a(path) ^ (FNV-1a(attribute) *
    // 0x9E3779B97F4A7C15), truncated to 32 bits.
    static PropertyHash hashFor(std::string_view path, std::string_view attribute) noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn
