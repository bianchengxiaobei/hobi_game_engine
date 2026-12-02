#pragma once

#include <cstdint>

#include <hbn/camera/camera.hpp>
#include <hbn/core/ids.hpp>
#include <hbn/core/math.hpp>

namespace hbn {

class World;

namespace scene {

// Camera occlusion query backed by hbn::Collider components in a World.
// Shapes are treated as world-space AABBs; box colliders use their rotated
// extents, while sphere/capsule/mesh colliders use conservative bounds.
class SceneOcclusionQuery final : public camera::CameraOcclusionQuery {
  public:
    explicit SceneOcclusionQuery(World& world) noexcept;

    bool raycast(Vec3 origin, Vec3 direction, float maxDistance, std::uint32_t layerMask,
                 PersistentId ignore, camera::CameraOcclusionHit* hit) const override;
    bool sphereCast(Vec3 origin, Vec3 direction, float radius, float maxDistance,
                    std::uint32_t layerMask, PersistentId ignore,
                    camera::CameraOcclusionHit* hit) const override;
    bool bounds(PersistentId target, Vec3* min, Vec3* max) const override;

  private:
    World* world_ = nullptr;
};

} // namespace scene
} // namespace hbn
