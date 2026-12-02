#pragma once

#include <hbn/core/math.hpp>

namespace hbn {

// Engine-owned world matrix used by the degraded hdrp-bgfx backend, where the
// ecs-graphics LocalToWorld component is unavailable.
struct WorldTransform {
    Mat4 value = Mat4::identity();
};

} // namespace hbn