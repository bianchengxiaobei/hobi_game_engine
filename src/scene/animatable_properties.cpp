#include <hbn/scene/animatable_properties.hpp>

#include <algorithm>
#include <cstddef>
#include <functional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <hbn/scene/components.hpp>
#include <hbn/scene/vfx_components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

namespace hbn {
namespace {

constexpr std::uint64_t fnv1a64(const std::string_view text) noexcept {
    std::uint64_t hash = 14695981039346656037ull;
    for (const char character : text) {
        hash ^= static_cast<std::uint64_t>(static_cast<unsigned char>(character));
        hash *= 1099511628211ull;
    }
    return hash;
}

constexpr std::uint32_t combineHashes(const std::string_view path,
                                      const std::string_view attribute) noexcept {
    return static_cast<std::uint32_t>(fnv1a64(path) ^
                                      (fnv1a64(attribute) * 0x9E3779B97F4A7C15ull));
}

template <typename T> T* componentFor(World& world, const PersistentId id) {
    const entt::entity entity = world.lookup(id);
    return entity != entt::null ? world.registry().try_get<T>(entity) : nullptr;
}

template <typename T> const T* componentFor(const World& world, const PersistentId id) {
    const entt::entity entity = world.lookup(id);
    return entity != entt::null ? world.registry().try_get<T>(entity) : nullptr;
}

template <typename T, float T::*Member>
bool getFloatMember(const World& world, const PersistentId entity, float& value) {
    const T* component = componentFor<T>(world, entity);
    if (component == nullptr) {
        return false;
    }
    value = component->*Member;
    return true;
}

template <typename T, float T::*Member>
bool setFloatMember(World& world, const PersistentId entity, const float value) {
    T* component = componentFor<T>(world, entity);
    if (component == nullptr) {
        return false;
    }
    component->*Member = value;
    return true;
}

template <typename T, std::int32_t T::*Member>
bool getIntMember(const World& world, const PersistentId entity, float& value) {
    const T* component = componentFor<T>(world, entity);
    if (component == nullptr) {
        return false;
    }
    value = static_cast<float>(component->*Member);
    return true;
}

template <typename T, std::int32_t T::*Member>
bool setIntMember(World& world, const PersistentId entity, const float value) {
    T* component = componentFor<T>(world, entity);
    if (component == nullptr) {
        return false;
    }
    component->*Member = static_cast<std::int32_t>(value);
    return true;
}

template <typename T, Vec3 T::*Member, std::size_t Index>
bool getVec3Member(const World& world, const PersistentId entity, float& value) {
    const T* component = componentFor<T>(world, entity);
    if (component == nullptr) {
        return false;
    }
    const Vec3& vector = component->*Member;
    value = Index == 0 ? vector.x : (Index == 1 ? vector.y : vector.z);
    return true;
}

template <typename T, Vec3 T::*Member, std::size_t Index>
bool setVec3Member(World& world, const PersistentId entity, const float value) {
    T* component = componentFor<T>(world, entity);
    if (component == nullptr) {
        return false;
    }
    Vec3& vector = component->*Member;
    (Index == 0 ? vector.x : (Index == 1 ? vector.y : vector.z)) = value;
    return true;
}

template <std::size_t Index> bool getRotation(const World& world, const PersistentId entity,
                                              float& value) {
    const LocalTransform* transform = componentFor<LocalTransform>(world, entity);
    if (transform == nullptr) {
        return false;
    }
    value = Index == 0 ? transform->rotation.x
                       : (Index == 1 ? transform->rotation.y
                                     : (Index == 2 ? transform->rotation.z
                                                   : transform->rotation.w));
    return true;
}

template <std::size_t Index> bool setRotation(World& world, const PersistentId entity,
                                              const float value) {
    LocalTransform* transform = componentFor<LocalTransform>(world, entity);
    if (transform == nullptr) {
        return false;
    }
    (Index == 0 ? transform->rotation.x
                : (Index == 1 ? transform->rotation.y
                              : (Index == 2 ? transform->rotation.z : transform->rotation.w))) =
        value;
    return true;
}

template <std::size_t Index> bool getMorphWeight(const World& world, const PersistentId entity,
                                                 float& value) {
    const MorphWeights* weights = componentFor<MorphWeights>(world, entity);
    if (weights == nullptr || Index >= weights->weights.size()) {
        return false;
    }
    value = weights->weights[Index];
    return true;
}

template <std::size_t Index> bool setMorphWeight(World& world, const PersistentId entity,
                                                 const float value) {
    MorphWeights* weights = componentFor<MorphWeights>(world, entity);
    if (weights == nullptr || Index >= weights->weights.size()) {
        return false;
    }
    weights->weights[Index] = value;
    return true;
}

const ScriptProperty* findScriptProperty(const Script& script, const std::string_view name) {
    for (const ScriptProperty& property : script.properties) {
        if (property.name == name) {
            return &property;
        }
    }
    return nullptr;
}

ScriptProperty* findScriptProperty(Script& script, const std::string_view name) {
    for (ScriptProperty& property : script.properties) {
        if (property.name == name) {
            return &property;
        }
    }
    return nullptr;
}

} // namespace

struct AnimatablePropertyRegistry::Impl {
    struct Entry {
        std::string path;
        std::string attribute;
        std::function<bool(const World&, PersistentId, float&)> get;
        std::function<bool(World&, PersistentId, float)> set;
    };

    std::unordered_map<PropertyHash, Entry> entries;
    bool builtins = false;

    bool add(std::string path, std::string attribute,
             std::function<bool(const World&, PersistentId, float&)> get,
             std::function<bool(World&, PersistentId, float)> set) {
        if (!get || !set) {
            return false;
        }
        const PropertyHash hash = combineHashes(path, attribute);
        const auto found = entries.find(hash);
        if (found != entries.end()) {
            return found->second.path == path && found->second.attribute == attribute;
        }
        Entry entry;
        entry.path = std::move(path);
        entry.attribute = std::move(attribute);
        entry.get = std::move(get);
        entry.set = std::move(set);
        entries.emplace(hash, std::move(entry));
        return true;
    }

    void addScriptProperty(const std::string& name, const ScriptPropertyType type) {
        if (type == ScriptPropertyType::Float) {
            add("Script", name,
                [name](const World& world, const PersistentId entity, float& value) {
                    const Script* script = componentFor<Script>(world, entity);
                    const ScriptProperty* property =
                        script != nullptr ? findScriptProperty(*script, name) : nullptr;
                    if (property == nullptr || property->type != ScriptPropertyType::Float) {
                        return false;
                    }
                    value = property->floatValue;
                    return true;
                },
                [name](World& world, const PersistentId entity, const float value) {
                    Script* script = componentFor<Script>(world, entity);
                    ScriptProperty* property =
                        script != nullptr ? findScriptProperty(*script, name) : nullptr;
                    if (property == nullptr || property->type != ScriptPropertyType::Float) {
                        return false;
                    }
                    property->floatValue = value;
                    return true;
                });
            return;
        }
        if (type == ScriptPropertyType::Int) {
            add("Script", name,
                [name](const World& world, const PersistentId entity, float& value) {
                    const Script* script = componentFor<Script>(world, entity);
                    const ScriptProperty* property =
                        script != nullptr ? findScriptProperty(*script, name) : nullptr;
                    if (property == nullptr || property->type != ScriptPropertyType::Int) {
                        return false;
                    }
                    value = static_cast<float>(property->intValue);
                    return true;
                },
                [name](World& world, const PersistentId entity, const float value) {
                    Script* script = componentFor<Script>(world, entity);
                    ScriptProperty* property =
                        script != nullptr ? findScriptProperty(*script, name) : nullptr;
                    if (property == nullptr || property->type != ScriptPropertyType::Int) {
                        return false;
                    }
                    property->intValue = static_cast<std::int64_t>(value);
                    return true;
                });
            return;
        }
        if (type == ScriptPropertyType::Bool) {
            add("Script", name,
                [name](const World& world, const PersistentId entity, float& value) {
                    const Script* script = componentFor<Script>(world, entity);
                    const ScriptProperty* property =
                        script != nullptr ? findScriptProperty(*script, name) : nullptr;
                    if (property == nullptr || property->type != ScriptPropertyType::Bool) {
                        return false;
                    }
                    value = property->boolValue ? 1.0f : 0.0f;
                    return true;
                },
                [name](World& world, const PersistentId entity, const float value) {
                    Script* script = componentFor<Script>(world, entity);
                    ScriptProperty* property =
                        script != nullptr ? findScriptProperty(*script, name) : nullptr;
                    if (property == nullptr || property->type != ScriptPropertyType::Bool) {
                        return false;
                    }
                    property->boolValue = value != 0.0f;
                    return true;
                });
            return;
        }
        const auto addComponent = [this, &name, type](const std::string& suffix,
                                                      const int index) {
            add("Script", name + suffix,
                [name, type, index](const World& world, const PersistentId entity, float& value) {
                    const Script* script = componentFor<Script>(world, entity);
                    const ScriptProperty* property =
                        script != nullptr ? findScriptProperty(*script, name) : nullptr;
                    if (property == nullptr || property->type != type) {
                        return false;
                    }
                    if (type == ScriptPropertyType::Vec2) {
                        const Vec2& vector = property->vec2Value;
                        value = index == 0 ? vector.x : vector.y;
                    } else if (type == ScriptPropertyType::Vec3) {
                        const Vec3& vector = property->vec3Value;
                        value = index == 0 ? vector.x : (index == 1 ? vector.y : vector.z);
                    } else {
                        const Vec4& vector = property->vec4Value;
                        value = index == 0 ? vector.x
                                           : (index == 1 ? vector.y
                                                         : (index == 2 ? vector.z : vector.w));
                    }
                    return true;
                },
                [name, type, index](World& world, const PersistentId entity, const float value) {
                    Script* script = componentFor<Script>(world, entity);
                    ScriptProperty* property =
                        script != nullptr ? findScriptProperty(*script, name) : nullptr;
                    if (property == nullptr || property->type != type) {
                        return false;
                    }
                    if (type == ScriptPropertyType::Vec2) {
                        (index == 0 ? property->vec2Value.x : property->vec2Value.y) = value;
                    } else if (type == ScriptPropertyType::Vec3) {
                        (index == 0 ? property->vec3Value.x
                                    : (index == 1 ? property->vec3Value.y
                                                  : property->vec3Value.z)) = value;
                    } else {
                        (index == 0 ? property->vec4Value.x
                                    : (index == 1 ? property->vec4Value.y
                                                  : (index == 2 ? property->vec4Value.z
                                                                : property->vec4Value.w))) = value;
                    }
                    return true;
                });
        };
        if (type == ScriptPropertyType::Vec2) {
            addComponent(".x", 0);
            addComponent(".y", 1);
        } else if (type == ScriptPropertyType::Vec3) {
            addComponent(".x", 0);
            addComponent(".y", 1);
            addComponent(".z", 2);
        } else if (type == ScriptPropertyType::Vec4) {
            addComponent(".x", 0);
            addComponent(".y", 1);
            addComponent(".z", 2);
            addComponent(".w", 3);
        }
    }

    void ensureScriptProperties(const World& world, const PersistentId entity) {
        const Script* script = componentFor<Script>(world, entity);
        if (script == nullptr) {
            return;
        }
        for (const ScriptProperty& property : script->properties) {
            addScriptProperty(property.name, property.type);
        }
    }
};

AnimatablePropertyRegistry::AnimatablePropertyRegistry() : impl_(std::make_unique<Impl>()) {}
AnimatablePropertyRegistry::~AnimatablePropertyRegistry() = default;

bool AnimatablePropertyRegistry::builtinsRegistered() const noexcept {
    return impl_->builtins;
}

AnimatablePropertyRegistry::PropertyHash
AnimatablePropertyRegistry::hashFor(const std::string_view path,
                                    const std::string_view attribute) noexcept {
    return combineHashes(path, attribute);
}

bool AnimatablePropertyRegistry::registerProperty(std::string path, std::string attribute,
                                                  const Getter getter, const Setter setter) {
    if (getter == nullptr || setter == nullptr) {
        return false;
    }
    return impl_->add(std::move(path), std::move(attribute),
                      [getter](const World& world, const PersistentId entity, float& value) {
                          return getter(world, entity, value);
                      },
                      [setter](World& world, const PersistentId entity, const float value) {
                          return setter(world, entity, value);
                      });
}

void AnimatablePropertyRegistry::registerBuiltins() {
    if (impl_->builtins) {
        return;
    }
    impl_->builtins = true;

    const auto addVec3 = [this](const std::string& path, const char* prefix, auto getX, auto setX,
                                auto getY, auto setY, auto getZ, auto setZ) {
        impl_->add(path, std::string(prefix) + ".x", getX, setX);
        impl_->add(path, std::string(prefix) + ".y", getY, setY);
        impl_->add(path, std::string(prefix) + ".z", getZ, setZ);
    };
    addVec3("LocalTransform", "position", &getVec3Member<LocalTransform, &LocalTransform::position, 0>,
            &setVec3Member<LocalTransform, &LocalTransform::position, 0>,
            &getVec3Member<LocalTransform, &LocalTransform::position, 1>,
            &setVec3Member<LocalTransform, &LocalTransform::position, 1>,
            &getVec3Member<LocalTransform, &LocalTransform::position, 2>,
            &setVec3Member<LocalTransform, &LocalTransform::position, 2>);
    addVec3("LocalTransform", "scale", &getVec3Member<LocalTransform, &LocalTransform::scale, 0>,
            &setVec3Member<LocalTransform, &LocalTransform::scale, 0>,
            &getVec3Member<LocalTransform, &LocalTransform::scale, 1>,
            &setVec3Member<LocalTransform, &LocalTransform::scale, 1>,
            &getVec3Member<LocalTransform, &LocalTransform::scale, 2>,
            &setVec3Member<LocalTransform, &LocalTransform::scale, 2>);
    impl_->add("LocalTransform", "rotation.x", &getRotation<0>, &setRotation<0>);
    impl_->add("LocalTransform", "rotation.y", &getRotation<1>, &setRotation<1>);
    impl_->add("LocalTransform", "rotation.z", &getRotation<2>, &setRotation<2>);
    impl_->add("LocalTransform", "rotation.w", &getRotation<3>, &setRotation<3>);

    const auto addMorphWeights = [this]<std::size_t... Index>(std::index_sequence<Index...>) {
        (impl_->add("MorphWeights", "weights[" + std::to_string(Index) + "]",
                    &getMorphWeight<Index>, &setMorphWeight<Index>),
         ...);
    };
    addMorphWeights(std::make_index_sequence<64>{});

    impl_->add("AnimationPlayer", "speed", &getFloatMember<AnimationPlayer, &AnimationPlayer::speed>,
               &setFloatMember<AnimationPlayer, &AnimationPlayer::speed>);
    impl_->add("AnimationPlayer", "time", &getFloatMember<AnimationPlayer, &AnimationPlayer::time>,
               &setFloatMember<AnimationPlayer, &AnimationPlayer::time>);
    impl_->add("AnimationPlayer", "clipIndex",
               &getIntMember<AnimationPlayer, &AnimationPlayer::clipIndex>,
               &setIntMember<AnimationPlayer, &AnimationPlayer::clipIndex>);

    impl_->add("Camera", "yfov", &getFloatMember<Camera, &Camera::yfov>,
               &setFloatMember<Camera, &Camera::yfov>);
    impl_->add("Camera", "nearClip", &getFloatMember<Camera, &Camera::nearClip>,
               &setFloatMember<Camera, &Camera::nearClip>);
    impl_->add("Camera", "farClip", &getFloatMember<Camera, &Camera::farClip>,
               &setFloatMember<Camera, &Camera::farClip>);
    impl_->add("Camera", "priority", &getIntMember<Camera, &Camera::priority>,
               &setIntMember<Camera, &Camera::priority>);

    impl_->add("Light", "intensity", &getFloatMember<Light, &Light::intensity>,
               &setFloatMember<Light, &Light::intensity>);
    impl_->add("Light", "range", &getFloatMember<Light, &Light::range>,
               &setFloatMember<Light, &Light::range>);
    impl_->add("Light", "innerConeAngle", &getFloatMember<Light, &Light::innerConeAngle>,
               &setFloatMember<Light, &Light::innerConeAngle>);
    impl_->add("Light", "outerConeAngle", &getFloatMember<Light, &Light::outerConeAngle>,
               &setFloatMember<Light, &Light::outerConeAngle>);

    impl_->add("AudioSource", "volume", &getFloatMember<AudioSource, &AudioSource::volume>,
               &setFloatMember<AudioSource, &AudioSource::volume>);
    impl_->add("AudioSource", "pitch", &getFloatMember<AudioSource, &AudioSource::pitch>,
               &setFloatMember<AudioSource, &AudioSource::pitch>);
    impl_->add("AudioSource", "minDistance", &getFloatMember<AudioSource, &AudioSource::minDistance>,
               &setFloatMember<AudioSource, &AudioSource::minDistance>);
    impl_->add("AudioSource", "maxDistance", &getFloatMember<AudioSource, &AudioSource::maxDistance>,
               &setFloatMember<AudioSource, &AudioSource::maxDistance>);

    impl_->add("SpriteRenderer", "alphaCutoff",
               &getFloatMember<SpriteRenderer, &SpriteRenderer::alphaCutoff>,
               &setFloatMember<SpriteRenderer, &SpriteRenderer::alphaCutoff>);
    impl_->add("SpriteRenderer", "normalMapStrength",
               &getFloatMember<SpriteRenderer, &SpriteRenderer::normalMapStrength>,
               &setFloatMember<SpriteRenderer, &SpriteRenderer::normalMapStrength>);
    impl_->add("MeshRenderer", "sortingOrder",
               &getIntMember<MeshRenderer, &MeshRenderer::sortingOrder>,
               &setIntMember<MeshRenderer, &MeshRenderer::sortingOrder>);
    impl_->add("VfxEmitter", "playRate", &getFloatMember<vfx::VfxEmitter, &vfx::VfxEmitter::playRate>,
               &setFloatMember<vfx::VfxEmitter, &vfx::VfxEmitter::playRate>);
}

bool AnimatablePropertyRegistry::setFloat(World& world, const PersistentId entity,
                                          const PropertyHash hash, const float value) {
    impl_->ensureScriptProperties(world, entity);
    const auto found = impl_->entries.find(hash);
    if (found == impl_->entries.end() || !found->second.set) {
        return false;
    }
    return found->second.set(world, entity, value);
}

bool AnimatablePropertyRegistry::getFloat(const World& world, const PersistentId entity,
                                          const PropertyHash hash, float& value) const {
    impl_->ensureScriptProperties(world, entity);
    const auto found = impl_->entries.find(hash);
    if (found == impl_->entries.end() || !found->second.get) {
        return false;
    }
    return found->second.get(world, entity, value);
}

std::vector<AnimatableProperty>
AnimatablePropertyRegistry::list(const World& world, const PersistentId entity) const {
    impl_->ensureScriptProperties(world, entity);
    std::vector<AnimatableProperty> result;
    result.reserve(impl_->entries.size());
    for (const auto& [hash, entry] : impl_->entries) {
        float ignored = 0.0F;
        if (entry.get && entry.get(world, entity, ignored)) {
            result.push_back(AnimatableProperty{entry.path, entry.attribute, hash});
        }
    }
    std::sort(result.begin(), result.end(),
              [](const AnimatableProperty& left, const AnimatableProperty& right) {
                  return left.path != right.path ? left.path < right.path
                                                 : left.attribute < right.attribute;
              });
    return result;
}

std::vector<AnimatableProperty> AnimatablePropertyRegistry::list() const {
    std::vector<AnimatableProperty> result;
    result.reserve(impl_->entries.size());
    for (const auto& [hash, entry] : impl_->entries) {
        result.push_back(AnimatableProperty{entry.path, entry.attribute, hash});
    }
    std::sort(result.begin(), result.end(),
              [](const AnimatableProperty& left, const AnimatableProperty& right) {
                  return left.path != right.path ? left.path < right.path
                                                 : left.attribute < right.attribute;
              });
    return result;
}

} // namespace hbn
