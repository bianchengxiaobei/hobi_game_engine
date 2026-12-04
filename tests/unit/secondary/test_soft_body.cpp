#include <doctest/doctest.h>

#include <hbn/secondary/soft_body.hpp>

#include <vector>

TEST_CASE("soft body state interpolation blends fixed steps") {
    hbn::SoftBodyState state;
    state.valid = true;
    state.positions = {{1.0F, 0.0F, 0.0F}, {3.0F, 2.0F, 0.0F}};
    state.previousPositions = {{0.0F, 0.0F, 0.0F}, {1.0F, 2.0F, 0.0F}};
    state.normals = {{0.0F, 0.0F, 2.0F}, {0.0F, 0.0F, 4.0F}};

    std::vector<hbn::Vec3> positions;
    std::vector<hbn::Vec3> normals;
    REQUIRE(hbn::interpolateSoftBodyState(state, 0.5F, positions, normals));
    REQUIRE(positions.size() == 2);
    REQUIRE(normals.size() == 2);
    CHECK(positions[0].x == doctest::Approx(0.5F));
    CHECK(positions[1].x == doctest::Approx(2.0F));
    CHECK(positions[1].y == doctest::Approx(2.0F));
    CHECK(normals[0].z == doctest::Approx(1.0F));
    CHECK(normals[1].z == doctest::Approx(1.0F));

    REQUIRE(hbn::interpolateSoftBodyState(state, 1.0F, positions, normals));
    CHECK(positions[0].x == doctest::Approx(1.0F));
    CHECK(positions[1].x == doctest::Approx(3.0F));

    state.valid = false;
    CHECK_FALSE(hbn::interpolateSoftBodyState(state, 0.5F, positions, normals));
}
