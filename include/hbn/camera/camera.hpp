#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <hbn/core/ids.hpp>
#include <hbn/core/math.hpp>

namespace hbn {

class World;

namespace camera {

enum class CameraBlendStyle : std::uint8_t {
    Cut,
    Linear,
    EaseInOut,
};

enum class CameraBodyMode : std::uint8_t { Follow, ThirdPersonFollow };
enum class CameraAimMode : std::uint8_t { HardLookAt, ThirdPersonAim };

struct CameraRig {
    bool enabled = true;
    std::int32_t priority = 0;
    float fieldOfView = 1.0471975512f;
    float nearClip = 0.1f;
    float farClip = 1000.0f;
    bool orthographic = false;
    float orthographicSize = 5.0f;
    float dutchDegrees = 0.0f;
    std::uint32_t cullingMask = 0xffffffffU;
    Vec4 clearColor{0.0f, 0.0f, 0.0f, 1.0f};
    // follow/lookAt 目标可为带 CameraTargetGroup 的实体或普通实体；普通实体需有
    // LocalTransform。CineRig 路径按 bodyMode/aimMode 选择 Follow/HardLookAt 或
    // ThirdPersonFollow/ThirdPersonAim；无 CineRig 的 fallback 也近似支持
    // third-person body/aim，但不做 damping、碰撞与目标组求解。
    PersistentId followTarget{};
    PersistentId lookAtTarget{};
    Vec3 followOffset{0.0f, 0.0f, -10.0f};
    Vec3 lookAtOffset{};
    float followDamping = 0.0f;
    CameraBodyMode bodyMode = CameraBodyMode::Follow;
    CameraAimMode aimMode = CameraAimMode::HardLookAt;
    Vec3 thirdPersonShoulderOffset{0.5f, -0.4f, 0.0f};
    Vec3 thirdPersonDamping{0.1f, 0.5f, 0.3f};
    float thirdPersonVerticalArmLength = 0.4f;
    float thirdPersonCameraSide = 1.0f;
    float thirdPersonCameraDistance = 2.0f;
    float thirdPersonAimDistance = 200.0f;
    bool thirdPersonNoiseCancellation = true;
    bool occlusionEnabled = false;
    std::uint32_t occlusionMask = 1U;
    float occlusionRadius = 0.4f;
    float occlusionDamping = 0.4f;
    float occlusionDampingWhenOccluded = 0.2f;
    float occlusionMinimumDistance = 0.3f;
};

struct CameraOcclusionHit {
    PersistentId target{};
    Vec3 point{};
    Vec3 normal{};
    float distance = 0.0f;
};

class CameraOcclusionQuery {
  public:
    virtual ~CameraOcclusionQuery() = default;

    virtual bool raycast(Vec3 origin, Vec3 direction, float maxDistance, std::uint32_t layerMask,
                         PersistentId ignore, CameraOcclusionHit* hit) const = 0;
    virtual bool sphereCast(Vec3 origin, Vec3 direction, float radius, float maxDistance,
                            std::uint32_t layerMask, PersistentId ignore,
                            CameraOcclusionHit* hit) const = 0;
    virtual bool bounds(PersistentId, Vec3*, Vec3*) const { return false; }
};

enum class CameraTargetGroupPositionMode : std::uint8_t { Center, Average };
enum class CameraTargetGroupRotationMode : std::uint8_t { Manual, Average };

struct CameraTargetGroupMember {
    PersistentId target{};
    float weight = 1.0f;
    float radius = 0.5f;
};

// CineRig 目标组：成员需有 LocalTransform；无 CineRig 时该组件不参与求解。
struct CameraTargetGroup {
    CameraTargetGroupPositionMode positionMode = CameraTargetGroupPositionMode::Center;
    CameraTargetGroupRotationMode rotationMode = CameraTargetGroupRotationMode::Manual;
    std::vector<CameraTargetGroupMember> members;
};

struct CameraFrame {
    bool hasCamera = false;
    PersistentId camera{};
    std::int32_t priority = 0;
    Vec3 position{};
    Quat rotation{};
    float fieldOfView = 1.0471975512f;
    float nearClip = 0.1f;
    float farClip = 1000.0f;
    bool orthographic = false;
    float orthographicSize = 5.0f;
    float dutchDegrees = 0.0f;
    float aspect = 1.7777778f;
    std::uint32_t cullingMask = 0xffffffffU;
    Vec4 clearColor{0.0f, 0.0f, 0.0f, 1.0f};
};

struct CameraServiceStats {
    std::size_t rigs = 0;
    std::size_t targetGroups = 0;
    std::size_t active = 0;
    std::size_t created = 0;
    std::size_t destroyed = 0;
    bool blending = false;
};

class CameraService {
  public:
    CameraService();
    ~CameraService();

    CameraService(const CameraService&) = delete;
    CameraService& operator=(const CameraService&) = delete;
    CameraService(CameraService&&) = delete;
    CameraService& operator=(CameraService&&) = delete;

    bool update(World& world, float dt, std::string* error = nullptr);

    void setDefaultBlend(float seconds, CameraBlendStyle style = CameraBlendStyle::EaseInOut);
    void setAspect(float aspect) noexcept;
    void setViewportSize(float width, float height) noexcept;
    void setWorldUp(Vec3 up) noexcept;
    void setOcclusionQuery(std::shared_ptr<CameraOcclusionQuery> query);

    const CameraFrame& frame() const noexcept;
    const CameraServiceStats& stats() const noexcept;
    std::size_t cameraCount() const noexcept;
    bool isBlending() const noexcept;

    void reset() noexcept;

  private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

bool cinematicBlendingAvailable() noexcept;

class CameraRigSystem {
  public:
    explicit CameraRigSystem(CameraService& service) noexcept;

    bool update(World& world, float dt, std::string* error = nullptr);
    const CameraFrame& frame() const noexcept;
    const CameraServiceStats& stats() const noexcept;

  private:
    CameraService* service_ = nullptr;
};

} // namespace camera
} // namespace hbn
