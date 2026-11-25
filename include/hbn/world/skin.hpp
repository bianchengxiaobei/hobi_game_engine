#pragma once

#include <vector>

#include <hbn/core/ids.hpp>
#include <hbn/core/math.hpp>

namespace hbn {

struct SkinBinding {
    std::vector<PersistentId> joints;
    std::vector<Mat4> inverseBindMatrices;
};

} // namespace hbn
