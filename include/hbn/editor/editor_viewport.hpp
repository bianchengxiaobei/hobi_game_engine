#pragma once

#include <hbn/core/math.hpp>

namespace hbn::editor {

struct EditorViewportRay {
    hbn::Vec3 origin{};
    hbn::Vec3 direction{0.0f, 0.0f, -1.0f};
};

bool rayIntersectsAabb(const EditorViewportRay& ray, const hbn::Vec3& min, const hbn::Vec3& max,
                       float* distance = nullptr);

bool rayIntersectsTriangle(const EditorViewportRay& ray, const hbn::Vec3& a, const hbn::Vec3& b,
                           const hbn::Vec3& c, float* distance = nullptr);

bool groundPlaneHit(const EditorViewportRay& ray, float planeY, hbn::Vec3& point);

class EditorViewportCamera {
  public:
    EditorViewportCamera();

    void setTarget(const hbn::Vec3& target);
    void setDistance(float distance);
    void setView(const hbn::Vec3& position, const hbn::Vec3& target);
    void orbit(float yawDelta, float pitchDelta);
    void zoom(float factor);

    const hbn::Vec3& target() const noexcept;
    hbn::Vec3 position() const noexcept;
    EditorViewportRay ray(float normalizedX, float normalizedY, float aspect,
                          float verticalFov) const noexcept;
    float distance() const noexcept;
    float yaw() const noexcept;
    float pitch() const noexcept;

    static constexpr float kMinDistance = 0.25f;
    static constexpr float kMaxDistance = 100.0f;
    static constexpr float kMaxPitch = 1.5f;

  private:
    hbn::Vec3 target_{};
    float yaw_ = 0.0f;
    float pitch_ = 0.35f;
    float distance_ = 3.0f;
};

} // namespace hbn::editor
