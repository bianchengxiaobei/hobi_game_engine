#include <doctest/doctest.h>

#include <hbn/scene/planar_light_geometry.hpp>

#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace {

float geometryArea(const hbn::scene::PlanarLightGeometry& geometry) {
    float area = 0.0F;
    for (std::size_t index = 0; index + 2 < geometry.indices.size(); index += 3) {
        const hbn::Vec3& a = geometry.vertices[geometry.indices[index]].position;
        const hbn::Vec3& b = geometry.vertices[geometry.indices[index + 1]].position;
        const hbn::Vec3& c = geometry.vertices[geometry.indices[index + 2]].position;
        area += 0.5F * ((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x));
    }
    return std::abs(area);
}

float pathArea(const std::vector<hbn::Vec2>& path) {
    float area = 0.0F;
    for (std::size_t index = 0; index < path.size(); ++index) {
        const hbn::Vec2& current = path[index];
        const hbn::Vec2& next = path[(index + 1) % path.size()];
        area += current.x * next.y - current.y * next.x;
    }
    return 0.5F * area;
}

} // namespace

TEST_CASE("planar point light geometry is a centered quad") {
    const hbn::scene::PlanarLightGeometry geometry =
        hbn::scene::buildPlanarPointLightGeometry(2.0F);
    REQUIRE(geometry.vertices.size() == 4);
    REQUIRE(geometry.indices.size() == 6);
    CHECK(geometry.boundsMin.x == doctest::Approx(-2.0F));
    CHECK(geometry.boundsMin.y == doctest::Approx(-2.0F));
    CHECK(geometry.boundsMax.x == doctest::Approx(2.0F));
    CHECK(geometry.boundsMax.y == doctest::Approx(2.0F));
    CHECK(geometryArea(geometry) == doctest::Approx(16.0F));
    CHECK(geometry.vertices[0].uv.x == doctest::Approx(0.0F));
    CHECK(geometry.vertices[0].uv.y == doctest::Approx(0.0F));
    CHECK(geometry.vertices[2].uv.x == doctest::Approx(1.0F));
    CHECK(geometry.vertices[2].uv.y == doctest::Approx(1.0F));
    CHECK(geometry.vertices[0].color.w == doctest::Approx(1.0F));

    CHECK(hbn::scene::buildPlanarPointLightGeometry(0.0F).empty());
    CHECK(hbn::scene::buildPlanarPointLightGeometry(-1.0F).empty());
}

TEST_CASE("planar sprite light geometry preserves pivot and cookie uv rect") {
    const hbn::scene::PlanarLightGeometry geometry = hbn::scene::buildPlanarSpriteLightGeometry(
        hbn::Vec2{4.0F, 2.0F}, hbn::Vec2{0.5F, 0.5F}, hbn::Vec4{0.25F, 0.1F, 0.75F, 0.9F});
    REQUIRE(geometry.vertices.size() == 4);
    REQUIRE(geometry.indices.size() == 6);
    CHECK(geometry.boundsMin.x == doctest::Approx(-2.0F));
    CHECK(geometry.boundsMin.y == doctest::Approx(-1.0F));
    CHECK(geometry.boundsMax.x == doctest::Approx(2.0F));
    CHECK(geometry.boundsMax.y == doctest::Approx(1.0F));
    CHECK(geometry.vertices[0].uv.x == doctest::Approx(0.25F));
    CHECK(geometry.vertices[0].uv.y == doctest::Approx(0.9F));
    CHECK(geometry.vertices[2].uv.x == doctest::Approx(0.75F));
    CHECK(geometry.vertices[2].uv.y == doctest::Approx(0.1F));
}

TEST_CASE("planar freeform geometry triangulates and orients polygons") {
    const std::vector<hbn::Vec2> clockwise = {
        {-0.5F, -0.5F}, {-0.5F, 0.5F}, {0.5F, 0.5F}, {0.5F, -0.5F}};
    const std::vector<hbn::Vec2> cleaned = hbn::scene::cleanPlanarLightShapePath(clockwise);
    REQUIRE(cleaned.size() == 4);
    CHECK(pathArea(cleaned) == doctest::Approx(1.0F));

    const hbn::scene::PlanarLightGeometry geometry =
        hbn::scene::buildPlanarFreeformLightGeometry(clockwise, 0.0F);
    REQUIRE(geometry.vertices.size() == 4);
    REQUIRE(geometry.indices.size() == 6);
    CHECK(geometryArea(geometry) == doctest::Approx(1.0F));
    CHECK(geometry.boundsMin.x == doctest::Approx(-0.5F));
    CHECK(geometry.boundsMin.y == doctest::Approx(-0.5F));
    CHECK(geometry.boundsMax.x == doctest::Approx(0.5F));
    CHECK(geometry.boundsMax.y == doctest::Approx(0.5F));

    const std::vector<hbn::Vec2> concave = {
        {0.0F, 0.0F}, {2.0F, 0.0F}, {2.0F, 1.0F}, {1.0F, 1.0F}, {1.0F, 2.0F}, {0.0F, 2.0F}};
    const hbn::scene::PlanarLightGeometry concaveGeometry =
        hbn::scene::buildPlanarFreeformLightGeometry(concave, 0.0F);
    REQUIRE(concaveGeometry.vertices.size() == 6);
    REQUIRE(concaveGeometry.indices.size() == 12);
    CHECK(geometryArea(concaveGeometry) == doctest::Approx(3.0F));
}

TEST_CASE("planar freeform falloff ring extends bounds and fades alpha") {
    const std::vector<hbn::Vec2> square = {
        {-0.5F, -0.5F}, {0.5F, -0.5F}, {0.5F, 0.5F}, {-0.5F, 0.5F}};
    const hbn::scene::PlanarLightGeometry geometry =
        hbn::scene::buildPlanarFreeformLightGeometry(square, 0.5F);
    REQUIRE(geometry.vertices.size() == 8);
    REQUIRE(geometry.indices.size() == 30);
    CHECK(geometry.boundsMin.x == doctest::Approx(-1.0F));
    CHECK(geometry.boundsMin.y == doctest::Approx(-1.0F));
    CHECK(geometry.boundsMax.x == doctest::Approx(1.0F));
    CHECK(geometry.boundsMax.y == doctest::Approx(1.0F));
    CHECK(geometryArea(geometry) == doctest::Approx(4.0F));

    for (std::size_t index = 0; index < 4; ++index) {
        CHECK(geometry.vertices[index].color.w == doctest::Approx(1.0F));
        CHECK(geometry.vertices[index + 4].color.w == doctest::Approx(0.0F));
    }
    CHECK(geometry.vertices[0].uv.x == doctest::Approx(0.25F));
    CHECK(geometry.vertices[0].uv.y == doctest::Approx(0.25F));
    CHECK(geometry.vertices[4].uv.x == doctest::Approx(0.0F));
    CHECK(geometry.vertices[4].uv.y == doctest::Approx(0.0F));
}

TEST_CASE("planar light geometry rejects degenerate and oversized paths") {
    CHECK(hbn::scene::buildPlanarFreeformLightGeometry({}, 0.5F).empty());
    CHECK(hbn::scene::buildPlanarFreeformLightGeometry(
              {{0.0F, 0.0F}, {1.0F, 0.0F}, {2.0F, 0.0F}}, 0.5F)
              .empty());
    CHECK(hbn::scene::cleanPlanarLightShapePath(
              {{0.0F, 0.0F}, {0.0F, 0.0F}, {1.0F, 0.0F}, {0.0F, 0.0F}})
              .empty());
    const std::vector<hbn::Vec2> nonFinite = {
        {std::numeric_limits<float>::quiet_NaN(), 0.0F}, {0.0F, 0.0F}, {1.0F, 0.0F}, {0.0F, 1.0F}};
    const std::vector<hbn::Vec2> cleanedNonFinite =
        hbn::scene::cleanPlanarLightShapePath(nonFinite);
    REQUIRE(cleanedNonFinite.size() == 3);
    CHECK_FALSE(hbn::scene::buildPlanarFreeformLightGeometry(nonFinite, 0.0F).empty());

    std::vector<hbn::Vec2> largePath;
    largePath.reserve(300);
    for (int index = 0; index < 300; ++index) {
        const float angle = static_cast<float>(index) * 6.2831853F / 300.0F;
        largePath.push_back(hbn::Vec2{std::cos(angle), std::sin(angle)});
    }
    const std::vector<hbn::Vec2> cleaned = hbn::scene::cleanPlanarLightShapePath(largePath);
    REQUIRE(cleaned.size() == hbn::kMaxPlanarShapePoints);
    const hbn::scene::PlanarLightGeometry geometry =
        hbn::scene::buildPlanarFreeformLightGeometry(largePath, 0.0F);
    CHECK(geometry.vertices.size() == hbn::kMaxPlanarShapePoints);
    CHECK_FALSE(geometry.empty());
    CHECK(geometryArea(geometry) > 3.0F);
}