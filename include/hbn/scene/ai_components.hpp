#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <hbn/asset/asset.hpp>
#include <hbn/core/ids.hpp>
#include <hbn/core/math.hpp>

namespace hbn {

enum class NavAgentAvoidance : std::uint8_t { None = 0, Steering = 1, Crowd = 2 };

struct NavAgent {
    std::uint32_t agentType = 0;
    float radius = 0.4f;
    float height = 1.8f;
    float speed = 3.5f;
    float acceleration = 8.0f;
    float angularSpeed = 360.0f;
    float stoppingDistance = 0.5f;
    std::uint32_t areaMask = 0xffffffffU;
    NavAgentAvoidance avoidance = NavAgentAvoidance::Steering;
    bool enabled = true;
    Vec3 destination{};
    bool destinationSet = false;
};

enum class NavMeshVolumeSource : std::uint8_t { Render = 0, Collision = 1, Both = 2 };

struct NavMeshVolume {
    Vec3 center{};
    Vec3 extents{8.0f, 4.0f, 8.0f};
    std::uint32_t agentType = 0;
    std::uint8_t area = 0;
    std::uint32_t includeLayers = 0xffffffffU;
    std::uint32_t excludeLayers = 0;
    NavMeshVolumeSource source = NavMeshVolumeSource::Both;
    bool enabled = true;
};

enum class BlackboardValueType : std::uint8_t { Bool = 0, Int, Float, String, Vec3 };

struct BlackboardValue {
    std::string name;
    BlackboardValueType type = BlackboardValueType::Bool;
    bool boolValue = false;
    std::int64_t intValue = 0;
    float floatValue = 0.0f;
    std::string stringValue;
    Vec3 vec3Value{};
};

struct BehaviorTreeAgent {
    asset::AssetGuid asset{};
    float tickInterval = 0.1f;
    bool enabled = true;
    std::vector<BlackboardValue> blackboard;
};

} // namespace hbn
