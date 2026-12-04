#include <hbn/scene/sprite_skin.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <utility>

namespace hbn::scene {
namespace {

constexpr float kPi = 3.14159265358979323846F;
constexpr float kEpsilon = 1.0e-6F;

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

Mat4 localPixelMatrix(const asset::SpriteBoneView& bone) {
    const float radians = bone.rotation * kPi / 180.0F;
    const float cosine = std::cos(radians);
    const float sine = std::sin(radians);
    Mat4 matrix = Mat4::identity();
    matrix.values[0] = cosine;
    matrix.values[1] = sine;
    matrix.values[4] = -sine;
    matrix.values[5] = cosine;
    matrix.values[12] = bone.position.x;
    matrix.values[13] = bone.position.y;
    return matrix;
}

Mat4 pixelToLocalMatrix(const Vec4& rect, const Vec2& pivot, const Vec2& targetSize) {
    Mat4 matrix = Mat4::identity();
    matrix.values[0] = targetSize.x / rect.z;
    matrix.values[5] = -targetSize.y / rect.w;
    matrix.values[12] = -pivot.x * targetSize.x;
    matrix.values[13] = (1.0F - pivot.y) * targetSize.y;
    return matrix;
}

bool skinValid(const asset::SpriteView& view, std::string* error) {
    const asset::SpriteSkinView& skin = view.skin;
    if (skin.columns == 0U && skin.rows == 0U && skin.vertices.empty()) {
        return false;
    }
    if (skin.columns < 1U || skin.columns > asset::kMaxSpriteSkinColumns || skin.rows < 1U ||
        skin.rows > asset::kMaxSpriteSkinRows) {
        return fail(error, "sprite skin grid is invalid");
    }
    const std::size_t points = static_cast<std::size_t>(skin.columns + 1U) * (skin.rows + 1U);
    if (skin.vertices.size() != points || view.bones.empty()) {
        return fail(error, "sprite skin point count or bone list is invalid");
    }
    return true;
}

struct SkinSampler {
    const asset::SpriteView* view = nullptr;
    Vec2 targetSize{};
    std::uint32_t columns = 0;
    std::uint32_t rows = 0;
    bool flipX = false;
    bool flipY = false;
    std::vector<Vec3> deformed;

    Vec3 sample(const float localX, const float localY) const {
        float u = localX / targetSize.x + view->pivot.x;
        float v = 1.0F - view->pivot.y - localY / targetSize.y;
        if (flipX) {
            u = 1.0F - u;
        }
        if (flipY) {
            v = 1.0F - v;
        }
        u = std::clamp(u, 0.0F, 1.0F);
        v = std::clamp(v, 0.0F, 1.0F);
        const float scaledX = u * static_cast<float>(columns);
        const float scaledY = v * static_cast<float>(rows);
        const std::uint32_t x0 = std::min(columns, static_cast<std::uint32_t>(scaledX));
        const std::uint32_t y0 = std::min(rows, static_cast<std::uint32_t>(scaledY));
        const std::uint32_t x1 = std::min(columns, x0 + 1U);
        const std::uint32_t y1 = std::min(rows, y0 + 1U);
        const float fx = scaledX - static_cast<float>(x0);
        const float fy = scaledY - static_cast<float>(y0);
        const auto at = [&](const std::uint32_t x, const std::uint32_t y) -> const Vec3& {
            return deformed[static_cast<std::size_t>(y) * (columns + 1U) + x];
        };
        const Vec3 top{at(x0, y0).x + (at(x1, y0).x - at(x0, y0).x) * fx,
                       at(x0, y0).y + (at(x1, y0).y - at(x0, y0).y) * fx,
                       at(x0, y0).z + (at(x1, y0).z - at(x0, y0).z) * fx};
        const Vec3 bottom{at(x0, y1).x + (at(x1, y1).x - at(x0, y1).x) * fx,
                          at(x0, y1).y + (at(x1, y1).y - at(x0, y1).y) * fx,
                          at(x0, y1).z + (at(x1, y1).z - at(x0, y1).z) * fx};
        return Vec3{top.x + (bottom.x - top.x) * fy, top.y + (bottom.y - top.y) * fy,
                    top.z + (bottom.z - top.z) * fy};
    }
};

bool buildSkinSampler(const asset::SpriteView& view, const Vec2& targetSize,
                      const Mat4& spriteWorld, const bool flipX, const bool flipY,
                      const std::span<const Mat4> boneWorldMatrices, SkinSampler& sampler,
                      std::string* error) {
    if (!skinValid(view, error)) {
        if (error != nullptr && error->empty()) {
            *error = "sprite has no skin";
        }
        return false;
    }
    if (targetSize.x <= kEpsilon || targetSize.y <= kEpsilon) {
        return fail(error, "sprite skin geometry is empty");
    }
    if (boneWorldMatrices.size() != view.bones.size()) {
        return fail(error, "sprite skin bone matrix count does not match the skeleton");
    }
    std::vector<Mat4> bindMatrices;
    if (!buildSpriteBoneBindMatrices(view, spriteWorld, targetSize, bindMatrices, error, flipX,
                                     flipY)) {
        return false;
    }
    std::vector<Mat4> skinMatrices(view.bones.size(), Mat4::identity());
    for (std::size_t index = 0; index < view.bones.size(); ++index) {
        skinMatrices[index] = boneWorldMatrices[index] * inverse(bindMatrices[index]);
    }

    sampler.view = &view;
    sampler.targetSize = targetSize;
    sampler.columns = view.skin.columns;
    sampler.rows = view.skin.rows;
    sampler.flipX = flipX;
    sampler.flipY = flipY;
    sampler.deformed.assign(
        static_cast<std::size_t>(sampler.columns + 1U) * (sampler.rows + 1U), Vec3{});
    for (std::uint32_t row = 0; row <= sampler.rows; ++row) {
        for (std::uint32_t column = 0; column <= sampler.columns; ++column) {
            const float u = static_cast<float>(column) / static_cast<float>(sampler.columns);
            const float v = static_cast<float>(row) / static_cast<float>(sampler.rows);
            Vec3 local{(u - view.pivot.x) * targetSize.x,
                       (1.0F - view.pivot.y - v) * targetSize.y, 0.0F};
            if (flipX) {
                local.x = -local.x;
            }
            if (flipY) {
                local.y = -local.y;
            }
            const Vec3 restWorld = transformPoint(spriteWorld, local);
            const asset::SpriteSkinVertexView& vertex =
                view.skin.vertices[static_cast<std::size_t>(row) * (sampler.columns + 1U) + column];
            Vec3 result{};
            float total = 0.0F;
            for (std::uint8_t influence = 0; influence < vertex.count; ++influence) {
                const asset::SpriteSkinWeightView& weight = vertex.influences[influence];
                if (weight.bone >= view.bones.size() || !std::isfinite(weight.weight) ||
                    weight.weight <= 0.0F) {
                    continue;
                }
                const Vec3 transformed = transformPoint(skinMatrices[weight.bone], restWorld);
                result.x += transformed.x * weight.weight;
                result.y += transformed.y * weight.weight;
                result.z += transformed.z * weight.weight;
                total += weight.weight;
            }
            sampler.deformed[static_cast<std::size_t>(row) * (sampler.columns + 1U) + column] =
                total > kEpsilon ? Vec3{result.x / total, result.y / total, result.z / total}
                                 : restWorld;
        }
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace

bool buildSpriteBoneBindMatrices(const asset::SpriteView& view, const Mat4& spriteWorld,
                                 const Vec2& targetSize, std::vector<Mat4>& bindMatrices,
                                 std::string* error, const bool flipX, const bool flipY) {
    bindMatrices.clear();
    if (view.bones.empty()) {
        return fail(error, "sprite has no bones");
    }
    if (view.rect.z <= kEpsilon || view.rect.w <= kEpsilon || targetSize.x <= kEpsilon ||
        targetSize.y <= kEpsilon) {
        return fail(error, "sprite bind size is invalid");
    }
    std::vector<Mat4> pixelMatrices(view.bones.size(), Mat4::identity());
    std::vector<std::uint8_t> state(view.bones.size(), 0U);
    const auto resolve = [&](auto&& self, const std::size_t index) -> bool {
        if (state[index] == 2U) {
            return true;
        }
        if (state[index] == 1U) {
            return fail(error, "sprite bone hierarchy forms a cycle");
        }
        state[index] = 1U;
        Mat4 parent = Mat4::identity();
        if (!view.bones[index].parentId.empty()) {
            const auto found = std::find_if(view.bones.begin(), view.bones.end(),
                                            [&](const asset::SpriteBoneView& bone) {
                                                return bone.id == view.bones[index].parentId;
                                            });
            if (found == view.bones.end()) {
                return fail(error, "sprite bone references a missing parent");
            }
            const std::size_t parentIndex =
                static_cast<std::size_t>(std::distance(view.bones.begin(), found));
            if (!self(self, parentIndex)) {
                return false;
            }
            parent = pixelMatrices[parentIndex];
        }
        pixelMatrices[index] = parent * localPixelMatrix(view.bones[index]);
        state[index] = 2U;
        return true;
    };
    for (std::size_t index = 0; index < view.bones.size(); ++index) {
        if (!resolve(resolve, index)) {
            return false;
        }
    }
    const Mat4 toLocal = pixelToLocalMatrix(view.rect, view.pivot, targetSize);
    Mat4 flipPixels = Mat4::identity();
    if (flipX) {
        flipPixels.values[0] = -1.0F;
        flipPixels.values[12] = view.rect.z;
    }
    if (flipY) {
        flipPixels.values[5] = -1.0F;
        flipPixels.values[13] = view.rect.w;
    }
    bindMatrices.reserve(view.bones.size());
    for (const Mat4& pixelMatrix : pixelMatrices) {
        bindMatrices.push_back(spriteWorld * toLocal * flipPixels * pixelMatrix);
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool buildSpriteSkinGeometry(const asset::SpriteView& view, const SpriteGeometry& geometry,
                             const Mat4& spriteWorld, const bool flipX, const bool flipY,
                             const std::span<const Mat4> boneWorldMatrices,
                             std::vector<SpriteSkinQuad>& out, std::string* error) {
    out.clear();
    if (geometry.quads.empty()) {
        return fail(error, "sprite skin geometry is empty");
    }
    SkinSampler sampler;
    if (!buildSkinSampler(view, geometry.targetSize, spriteWorld, flipX, flipY, boneWorldMatrices,
                          sampler, error)) {
        return false;
    }
    out.reserve(geometry.quads.size());
    for (const SpriteGeometryQuad& quad : geometry.quads) {
        const float x0 = quad.rect.x;
        const float x1 = quad.rect.x + quad.rect.z;
        const float y0 = quad.rect.y;
        const float y1 = quad.rect.y + quad.rect.w;
        out.push_back(SpriteSkinQuad{sampler.sample(x0, y0), sampler.sample(x1, y0),
                                     sampler.sample(x1, y1), sampler.sample(x0, y1)});
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool buildSpriteSkinnedCollisionMesh(
    const asset::SpriteView& view, const SpriteGeometry& geometry, const Mat4& spriteWorld,
    const bool flipX, const bool flipY, const std::span<const Mat4> boneWorldMatrices,
    const MeshCollision& restCollision, MeshCollision& out, std::string* error) {
    if (restCollision.vertices.size() < 3U || restCollision.indices.empty()) {
        return fail(error, "sprite skin collision mesh is empty");
    }
    SkinSampler sampler;
    if (!buildSkinSampler(view, geometry.targetSize, spriteWorld, flipX, flipY, boneWorldMatrices,
                          sampler, error)) {
        return false;
    }
    const Mat4 inverseWorld = inverse(spriteWorld);
    MeshCollision result = restCollision;
    result.vertices.clear();
    result.vertices.reserve(restCollision.vertices.size());
    std::uint64_t revision = restCollision.revision;
    const auto mix = [&](const std::uint64_t value) {
        revision ^= value;
        revision *= 1099511628211ULL;
    };
    for (const Vec3& vertex : restCollision.vertices) {
        const Vec3 skinnedWorld = sampler.sample(vertex.x, vertex.y);
        const Vec3 local = transformPoint(inverseWorld, skinnedWorld);
        if (!std::isfinite(local.x) || !std::isfinite(local.y)) {
            return fail(error, "sprite skin collision produced a non-finite vertex");
        }
        std::uint32_t bits = 0;
        std::memcpy(&bits, &local.x, sizeof(bits));
        mix(bits);
        std::memcpy(&bits, &local.y, sizeof(bits));
        mix(bits);
        result.vertices.push_back(Vec3{local.x, local.y, 0.0F});
    }
    result.revision = revision;
    out = std::move(result);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace hbn::scene
