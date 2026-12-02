#include <hbn/editor/editor_viewport.hpp>

#include <algorithm>
#include <cmath>

namespace hbn::editor {
namespace {

constexpr float kPi = 3.14159265358979323846f;

hbn::Vec3 subtractVector(const hbn::Vec3& a, const hbn::Vec3& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

hbn::Vec3 crossVector(const hbn::Vec3& a, const hbn::Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

hbn::Vec3 normalizeVector(const hbn::Vec3& value) {
    const float length = std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
    if (length <= 1.0e-8f) {
        return {0.0f, 0.0f, -1.0f};
    }
    return {value.x / length, value.y / length, value.z / length};
}

} // namespace

bool groundPlaneHit(const EditorViewportRay& ray, const float planeY, hbn::Vec3& point) {
    if (std::abs(ray.direction.y) < 1.0e-6F) {
        return false;
    }
    const float distance = (planeY - ray.origin.y) / ray.direction.y;
    if (!(distance > 0.0F)) {
        return false;
    }
    point = {ray.origin.x + ray.direction.x * distance, planeY,
             ray.origin.z + ray.direction.z * distance};
    return true;
}

bool rayIntersectsAabb(const EditorViewportRay& ray, const hbn::Vec3& min, const hbn::Vec3& max,
                       float* distance) {
    float tMin = 0.0f;
    float tMax = 1.0e30f;
    const float origin[3] = {ray.origin.x, ray.origin.y, ray.origin.z};
    const float direction[3] = {ray.direction.x, ray.direction.y, ray.direction.z};
    const float boundsMin[3] = {min.x, min.y, min.z};
    const float boundsMax[3] = {max.x, max.y, max.z};
    for (int axis = 0; axis < 3; ++axis) {
        if (std::abs(direction[axis]) < 1.0e-8f) {
            if (origin[axis] < boundsMin[axis] || origin[axis] > boundsMax[axis]) {
                return false;
            }
            continue;
        }
        float near = (boundsMin[axis] - origin[axis]) / direction[axis];
        float far = (boundsMax[axis] - origin[axis]) / direction[axis];
        if (near > far) {
            std::swap(near, far);
        }
        tMin = std::max(tMin, near);
        tMax = std::min(tMax, far);
        if (tMin > tMax) {
            return false;
        }
    }
    if (distance != nullptr) {
        *distance = tMin;
    }
    return true;
}

bool rayIntersectsTriangle(const EditorViewportRay& ray, const hbn::Vec3& a, const hbn::Vec3& b,
                           const hbn::Vec3& c, float* distance) {
    const hbn::Vec3 edge1 = subtractVector(b, a);
    const hbn::Vec3 edge2 = subtractVector(c, a);
    const hbn::Vec3 p = crossVector(ray.direction, edge2);
    const float determinant = edge1.x * p.x + edge1.y * p.y + edge1.z * p.z;
    if (std::abs(determinant) < 1.0e-8F) {
        return false;
    }
    const float inverseDeterminant = 1.0F / determinant;
    const hbn::Vec3 s = subtractVector(ray.origin, a);
    const float u = (s.x * p.x + s.y * p.y + s.z * p.z) * inverseDeterminant;
    if (u < 0.0F || u > 1.0F) {
        return false;
    }
    const hbn::Vec3 q = crossVector(s, edge1);
    const float v = (ray.direction.x * q.x + ray.direction.y * q.y + ray.direction.z * q.z) *
                    inverseDeterminant;
    if (v < 0.0F || u + v > 1.0F) {
        return false;
    }
    const float t = (edge2.x * q.x + edge2.y * q.y + edge2.z * q.z) * inverseDeterminant;
    if (!(t > 1.0e-5F)) {
        return false;
    }
    if (distance != nullptr) {
        *distance = t;
    }
    return true;
}

EditorViewportCamera::EditorViewportCamera() = default;

void EditorViewportCamera::setTarget(const hbn::Vec3& target) { target_ = target; }

void EditorViewportCamera::setView(const hbn::Vec3& position, const hbn::Vec3& target) {
    const hbn::Vec3 delta{position.x - target.x, position.y - target.y, position.z - target.z};
    const float length = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
    if (!std::isfinite(length) || !(length > 1.0e-5F)) {
        return;
    }
    target_ = target;
    distance_ = std::clamp(length, kMinDistance, kMaxDistance);
    yaw_ = std::atan2(delta.x, delta.z);
    pitch_ =
        std::clamp(std::asin(std::clamp(delta.y / length, -1.0F, 1.0F)), -kMaxPitch, kMaxPitch);
}

void EditorViewportCamera::setDistance(const float distance) {
    if (!std::isfinite(distance)) {
        return;
    }
    distance_ = std::clamp(distance, kMinDistance, kMaxDistance);
}

void EditorViewportCamera::orbit(const float yawDelta, const float pitchDelta) {
    if (!std::isfinite(yawDelta) || !std::isfinite(pitchDelta)) {
        return;
    }
    yaw_ = std::remainder(yaw_ + yawDelta, 2.0f * kPi);
    pitch_ = std::clamp(pitch_ + pitchDelta, -kMaxPitch, kMaxPitch);
}

void EditorViewportCamera::zoom(const float factor) {
    if (!std::isfinite(factor) || factor <= 0.0f) {
        return;
    }
    distance_ = std::clamp(distance_ * factor, kMinDistance, kMaxDistance);
}

const hbn::Vec3& EditorViewportCamera::target() const noexcept { return target_; }

hbn::Vec3 EditorViewportCamera::position() const noexcept {
    const float cosPitch = std::cos(pitch_);
    return hbn::Vec3(target_.x + distance_ * cosPitch * std::sin(yaw_),
                     target_.y + distance_ * std::sin(pitch_),
                     target_.z + distance_ * cosPitch * std::cos(yaw_));
}

EditorViewportRay EditorViewportCamera::ray(const float normalizedX, const float normalizedY,
                                            const float aspect,
                                            const float verticalFov) const noexcept {
    EditorViewportRay result;
    result.origin = position();
    const hbn::Vec3 forward = normalizeVector(subtractVector(target_, result.origin));
    const hbn::Vec3 right = normalizeVector(crossVector(forward, {0.0f, 1.0f, 0.0f}));
    const hbn::Vec3 up = crossVector(right, forward);
    const float fov = verticalFov > 0.0f ? verticalFov : 1.0471975512f;
    const float tanHalf = std::tan(fov * 0.5f);
    const float x = (std::clamp(normalizedX, 0.0f, 1.0f) * 2.0f - 1.0f) * tanHalf *
                    (aspect > 0.0f ? aspect : 1.0f);
    const float y = (1.0f - std::clamp(normalizedY, 0.0f, 1.0f) * 2.0f) * tanHalf;
    result.direction =
        normalizeVector({forward.x + right.x * x + up.x * y, forward.y + right.y * x + up.y * y,
                         forward.z + right.z * x + up.z * y});
    return result;
}

float EditorViewportCamera::distance() const noexcept { return distance_; }

float EditorViewportCamera::yaw() const noexcept { return yaw_; }

float EditorViewportCamera::pitch() const noexcept { return pitch_; }

} // namespace hbn::editor
