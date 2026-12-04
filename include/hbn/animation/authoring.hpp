#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace hbn::animation {

enum class AuthoringWrapMode : std::uint8_t {
    Default,
    Once,
    Loop,
    PingPong,
    ClampForever,
};

struct AuthoringKeyframe {
    float time = 0.0f;
    float value = 0.0f;
    float inSlope = 0.0f;
    float outSlope = 0.0f;
    float inWeight = 1.0f / 3.0f;
    float outWeight = 1.0f / 3.0f;
    std::uint8_t tangentMode = 0;
    std::uint8_t weightedMode = 0;
    bool constant = false;
};

struct AuthoringCurve {
    AuthoringWrapMode preWrap = AuthoringWrapMode::ClampForever;
    AuthoringWrapMode postWrap = AuthoringWrapMode::ClampForever;
    std::vector<AuthoringKeyframe> keys;
};

struct AuthoringBoneChannel {
    std::int32_t boneIndex = -1;
    bool hasPosition = false;
    bool hasRotation = false;
    bool hasScale = false;
    AuthoringCurve position[3];
    AuthoringCurve rotation[4];
    AuthoringCurve scale[3];
};

struct AuthoringPropertyChannel {
    std::uint64_t path = 0;
    std::uint64_t attribute = 0;
    AuthoringCurve curve;
};

struct AuthoringMorphChannel {
    std::uint32_t morphIndex = 0;
    AuthoringCurve curve;
};

struct AuthoringEvent {
    float normalizedTime = 0.0f;
    std::uint64_t nameHash = 0;
};

struct AuthoringHumanoid {
    std::vector<AuthoringCurve> muscles;
    AuthoringCurve rootT[3];
    AuthoringCurve rootQ[4];
    AuthoringCurve leftFootT[3];
    AuthoringCurve rightFootT[3];
    AuthoringCurve leftFootQ[4];
    AuthoringCurve rightFootQ[4];
    AuthoringCurve leftHandT[3];
    AuthoringCurve rightHandT[3];
    AuthoringCurve leftHandQ[4];
    AuthoringCurve rightHandQ[4];
    bool hasRootT = false;
    bool hasRootQ = false;
    bool hasFootT = false;
    bool hasFootQ = false;
    bool hasHandT = false;
    bool hasHandQ = false;
};

struct AuthoringClip {
    bool humanoid = false;
    float length = 0.0f;
    bool looping = false;
    float averageSpeed = 0.0f;
    std::vector<AuthoringBoneChannel> bones;
    std::vector<AuthoringPropertyChannel> properties;
    std::vector<AuthoringMorphChannel> morphs;
    std::vector<AuthoringEvent> events;
    AuthoringHumanoid humanoidData;
};

bool decodeAuthoringClip(std::span<const std::byte> bytes, AuthoringClip& out,
                         bool* wasCompressed = nullptr, std::string* error = nullptr);
bool encodeAuthoringClip(const AuthoringClip& clip, bool compressed, std::vector<std::byte>& out,
                         std::string* error = nullptr);

} // namespace hbn::animation
