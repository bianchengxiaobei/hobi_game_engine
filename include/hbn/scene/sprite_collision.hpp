#pragma once

#include <hbn/asset/render_assets.hpp>
#include <hbn/scene/components.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace hbn::scene {

inline constexpr std::size_t kMaxSpritePhysicsShapePoints = 4096;
inline constexpr std::size_t kMaxSpritePhysicsShapes = 64;
inline constexpr std::size_t kRecommendedSpritePhysicsShapePoints = 256;

struct SpritePhysicsShapeInfo {
    std::size_t pointCount = 0;
    std::size_t triangleCount = 0;
    std::size_t convexPartCount = 0;
    bool convex = false;
    bool fallback = false;
    std::string warning;
};

// Validates a normalized sprite physics contour and reports the runtime
// triangulation budget. Empty points are valid and use the full sprite rect.
[[nodiscard]] bool inspectSpritePhysicsShape(const std::vector<Vec2>& points,
                                             SpritePhysicsShapeInfo& info,
                                             std::string* error = nullptr);

// Builds a planar, double-sided local MeshCollision from the sprite's authored
// physics contour(s). Jolt has no separate 2D shape, so contours are triangulated
// in the sprite plane (local XY, z = 0) and consumed through ColliderShape::Mesh.
// physicsShapes takes precedence over physicsShape; otherwise an empty shape
// falls back to the full sprite rectangle. Each authored contour must have at
// least three points.
[[nodiscard]] bool buildSpriteCollisionMesh(const asset::SpriteView& view,
                                            const SpriteRenderer& renderer, std::uint64_t revision,
                                            MeshCollision& collision, std::string* error = nullptr);

} // namespace hbn::scene
