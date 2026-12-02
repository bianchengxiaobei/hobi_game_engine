#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#include <entt/entt.hpp>

#include <hbn/scene/components.hpp>

namespace hbn::scene::detail {

inline constexpr std::string_view kAudioMetadataClassName = "HBN.AudioMetadata";
inline constexpr std::string_view kAudioMetadataPrefix = "HBN.Audio.";
inline constexpr std::string_view kZoneEnabled = "HBN.Audio.Zone.Enabled";
inline constexpr std::string_view kZoneHalfExtents = "HBN.Audio.Zone.HalfExtents";
inline constexpr std::string_view kZonePreset = "HBN.Audio.Zone.Preset";
inline constexpr std::string_view kZonePriority = "HBN.Audio.Zone.Priority";
inline constexpr std::string_view kZoneTransition = "HBN.Audio.Zone.TransitionSeconds";
inline constexpr std::string_view kSourceBus = "HBN.Audio.Source.Bus";
inline constexpr std::string_view kSourcePriority = "HBN.Audio.Source.Priority";
inline constexpr std::string_view kOcclusionEnabled = "HBN.Audio.Occlusion.Enabled";
inline constexpr std::string_view kOcclusionGain = "HBN.Audio.Occlusion.Gain";
inline constexpr std::string_view kOcclusionLowPassGain = "HBN.Audio.Occlusion.LowPassGain";
inline constexpr std::string_view kOcclusionLowPassGainHighFrequency =
    "HBN.Audio.Occlusion.LowPassGainHighFrequency";

inline const ScriptProperty* findProperty(const Script& script,
                                          const std::string_view name) noexcept {
    const auto found =
        std::find_if(script.properties.begin(), script.properties.end(),
                     [name](const ScriptProperty& property) { return property.name == name; });
    return found != script.properties.end() ? &*found : nullptr;
}

inline void setProperty(Script& script, ScriptProperty property) {
    std::erase_if(script.properties, [&property](const ScriptProperty& existing) {
        return existing.name == property.name;
    });
    script.properties.push_back(std::move(property));
}

inline ScriptProperty makeBoolProperty(const std::string_view name, const bool value) {
    ScriptProperty property;
    property.name = std::string(name);
    property.type = ScriptPropertyType::Bool;
    property.boolValue = value;
    return property;
}

inline ScriptProperty makeIntProperty(const std::string_view name, const std::int64_t value) {
    ScriptProperty property;
    property.name = std::string(name);
    property.type = ScriptPropertyType::Int;
    property.intValue = value;
    return property;
}

inline ScriptProperty makeFloatProperty(const std::string_view name, const float value) {
    ScriptProperty property;
    property.name = std::string(name);
    property.type = ScriptPropertyType::Float;
    property.floatValue = value;
    return property;
}

inline ScriptProperty makeVec3Property(const std::string_view name, const Vec3 value) {
    ScriptProperty property;
    property.name = std::string(name);
    property.type = ScriptPropertyType::Vec3;
    property.vec3Value = value;
    return property;
}

inline bool boolProperty(const Script& script, const std::string_view name,
                         const bool fallback) noexcept {
    const ScriptProperty* property = findProperty(script, name);
    return property != nullptr && property->type == ScriptPropertyType::Bool ? property->boolValue
                                                                             : fallback;
}

inline float floatProperty(const Script& script, const std::string_view name,
                           const float fallback) noexcept {
    const ScriptProperty* property = findProperty(script, name);
    return property != nullptr && property->type == ScriptPropertyType::Float ? property->floatValue
                                                                              : fallback;
}

inline std::int32_t intProperty(const Script& script, const std::string_view name,
                                const std::int32_t fallback) noexcept {
    const ScriptProperty* property = findProperty(script, name);
    return property != nullptr && property->type == ScriptPropertyType::Int
               ? static_cast<std::int32_t>(property->intValue)
               : fallback;
}

inline Vec3 vec3Property(const Script& script, const std::string_view name,
                         const Vec3 fallback) noexcept {
    const ScriptProperty* property = findProperty(script, name);
    return property != nullptr && property->type == ScriptPropertyType::Vec3 ? property->vec3Value
                                                                             : fallback;
}

inline bool hasAudioMetadata(const Script& script) noexcept {
    return std::any_of(script.properties.begin(), script.properties.end(),
                       [](const ScriptProperty& property) {
                           return property.name.rfind(std::string(kAudioMetadataPrefix), 0) == 0;
                       });
}

inline bool hasSourceMetadata(const AudioSource& source) noexcept {
    return source.bus != AudioBus::Sfx || source.priority != 0 || source.occlusionEnabled ||
           source.occlusionGain != 0.4f || source.occlusionLowPassGain != 1.0f ||
           source.occlusionLowPassGainHighFrequency != 0.25f;
}

inline bool augmentAudioMetadata(Script& script, const AudioSource* source,
                                 const AudioReverbZone* zone) {
    std::erase_if(script.properties, [](const ScriptProperty& property) {
        return property.name.rfind(std::string(kAudioMetadataPrefix), 0) == 0;
    });

    if (zone != nullptr) {
        setProperty(script, makeBoolProperty(kZoneEnabled, zone->enabled));
        setProperty(script, makeVec3Property(kZoneHalfExtents, zone->halfExtents));
        setProperty(script, makeIntProperty(kZonePreset, static_cast<std::int64_t>(zone->preset)));
        setProperty(script, makeIntProperty(kZonePriority, zone->priority));
        setProperty(script, makeFloatProperty(kZoneTransition, zone->transitionSeconds));
    }
    if (source != nullptr && hasSourceMetadata(*source)) {
        setProperty(script, makeIntProperty(kSourceBus, static_cast<std::int64_t>(source->bus)));
        setProperty(script, makeIntProperty(kSourcePriority, source->priority));
        setProperty(script, makeBoolProperty(kOcclusionEnabled, source->occlusionEnabled));
        setProperty(script, makeFloatProperty(kOcclusionGain, source->occlusionGain));
        setProperty(script, makeFloatProperty(kOcclusionLowPassGain, source->occlusionLowPassGain));
        setProperty(script, makeFloatProperty(kOcclusionLowPassGainHighFrequency,
                                              source->occlusionLowPassGainHighFrequency));
    }
    return hasAudioMetadata(script);
}

inline void applyAudioMetadata(entt::registry& registry,
                               const std::unordered_set<entt::entity>& nativeAudioSources = {},
                               const std::unordered_set<entt::entity>& nativeAudioZones = {}) {
    for (const auto [entity, script] : registry.view<const Script>().each()) {
        if (!nativeAudioZones.contains(entity) &&
            (findProperty(script, kZoneEnabled) != nullptr ||
             findProperty(script, kZoneHalfExtents) != nullptr)) {
            AudioReverbZone& zone = registry.get_or_emplace<AudioReverbZone>(entity);
            zone.enabled = boolProperty(script, kZoneEnabled, zone.enabled);
            zone.halfExtents = vec3Property(script, kZoneHalfExtents, zone.halfExtents);
            const std::int32_t preset =
                intProperty(script, kZonePreset, static_cast<std::int32_t>(zone.preset));
            zone.preset = static_cast<AudioReverbPreset>(
                std::clamp(preset, 0, static_cast<std::int32_t>(AudioReverbPreset::Outdoor)));
            zone.priority = intProperty(script, kZonePriority, zone.priority);
            zone.transitionSeconds = floatProperty(script, kZoneTransition, zone.transitionSeconds);
        }
        AudioSource* source = registry.try_get<AudioSource>(entity);
        if (source == nullptr || nativeAudioSources.contains(entity) ||
            (findProperty(script, kSourceBus) == nullptr &&
             findProperty(script, kSourcePriority) == nullptr &&
             findProperty(script, kOcclusionEnabled) == nullptr)) {
            continue;
        }
        const std::int32_t bus =
            intProperty(script, kSourceBus, static_cast<std::int32_t>(source->bus));
        source->bus =
            static_cast<AudioBus>(std::clamp(bus, 0, static_cast<std::int32_t>(AudioBus::Voice)));
        source->priority = intProperty(script, kSourcePriority, source->priority);
        source->occlusionEnabled = boolProperty(script, kOcclusionEnabled, false);
        source->occlusionGain = floatProperty(script, kOcclusionGain, source->occlusionGain);
        source->occlusionLowPassGain =
            floatProperty(script, kOcclusionLowPassGain, source->occlusionLowPassGain);
        source->occlusionLowPassGainHighFrequency = floatProperty(
            script, kOcclusionLowPassGainHighFrequency, source->occlusionLowPassGainHighFrequency);
    }
}

} // namespace hbn::scene::detail
