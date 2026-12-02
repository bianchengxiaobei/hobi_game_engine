#pragma once

#include <hbn/asset/render_assets.hpp>
#include <hbn/scene/components.hpp>

#include <cstdint>
#include <string>

namespace hbn::scene {

// Builds a planar, double-sided local MeshCollision from the sprite's authored
// physics contour. Jolt has no separate 2D shape, so the contour is triangulated
// in the sprite plane (local XY, z = 0) and consumed through ColliderShape::Mesh.
// An empty physicsShape falls back to the full sprite rectangle; a non-empty
// shape with fewer than three points is rejected.
[[nodiscard]] bool buildSpriteCollisionMesh(const asset::SpriteView& view,
                                            const SpriteRenderer& renderer, std::uint64_t revision,
                                            MeshCollision& collision, std::string* error = nullptr);

} // namespace hbn::scene
