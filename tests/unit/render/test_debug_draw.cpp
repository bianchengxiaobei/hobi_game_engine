#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <limits>

#include <hbn/render/debug_draw.hpp>
#include <hbn/world/world.hpp>

namespace {

using hbn::Mat4;
using hbn::Vec3;
using hbn::Vec4;
using hbn::render::DebugDraw;
using hbn::render::DebugLine;

float distanceTo(const Vec3& point, const Vec3& origin) {
    const float dx = point.x - origin.x;
    const float dy = point.y - origin.y;
    const float dz = point.z - origin.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

} // namespace

TEST_CASE("debug_draw_geometry") {
    DebugDraw draw;
    const Vec4 red{1.0f, 0.0f, 0.0f, 1.0f};
    const DebugDraw::Clock::time_point now{};
    draw.beginFrame(now);

    draw.line(Vec3{0.0f, 0.0f, 0.0f}, Vec3{1.0f, 2.0f, 3.0f}, red);
    REQUIRE(draw.lineCount() == 1);
    CHECK(draw.lines()[0].from.x == doctest::Approx(0.0f));
    CHECK(draw.lines()[0].to.y == doctest::Approx(2.0f));
    CHECK(draw.lines()[0].color.x == doctest::Approx(1.0f));
    CHECK(draw.lines()[0].depthTest);

    draw.setDepthTestEnabled(false);
    draw.line(Vec3{0.0f, 0.0f, 0.0f}, Vec3{1.0f, 0.0f, 0.0f}, red);
    CHECK_FALSE(draw.lines()[1].depthTest);
    CHECK_FALSE(draw.depthTestEnabled());
    draw.setDepthTestEnabled(true);

    draw.clear();
    draw.ray(Vec3{1.0f, 2.0f, 3.0f}, Vec3{0.0f, 0.0f, 2.0f}, 4.0f, red, 0.0f, false);
    REQUIRE(draw.lineCount() == 1);
    CHECK(draw.lines()[0].to.x == doctest::Approx(1.0f));
    CHECK(draw.lines()[0].to.y == doctest::Approx(2.0f));
    CHECK(draw.lines()[0].to.z == doctest::Approx(7.0f));
    CHECK_FALSE(draw.lines()[0].depthTest);

    draw.clear();
    draw.box(Mat4::identity(), Vec3{1.0f, 2.0f, 3.0f}, red);
    REQUIRE(draw.lineCount() == 12);
    float minimumX = std::numeric_limits<float>::max();
    float maximumX = std::numeric_limits<float>::lowest();
    float minimumY = std::numeric_limits<float>::max();
    float maximumY = std::numeric_limits<float>::lowest();
    float minimumZ = std::numeric_limits<float>::max();
    float maximumZ = std::numeric_limits<float>::lowest();
    for (const DebugLine& line : draw.lines()) {
        minimumX = std::min({minimumX, line.from.x, line.to.x});
        maximumX = std::max({maximumX, line.from.x, line.to.x});
        minimumY = std::min({minimumY, line.from.y, line.to.y});
        maximumY = std::max({maximumY, line.from.y, line.to.y});
        minimumZ = std::min({minimumZ, line.from.z, line.to.z});
        maximumZ = std::max({maximumZ, line.from.z, line.to.z});
    }
    CHECK(minimumX == doctest::Approx(-1.0f));
    CHECK(maximumX == doctest::Approx(1.0f));
    CHECK(minimumY == doctest::Approx(-2.0f));
    CHECK(maximumY == doctest::Approx(2.0f));
    CHECK(minimumZ == doctest::Approx(-3.0f));
    CHECK(maximumZ == doctest::Approx(3.0f));

    draw.clear();
    draw.sphere(Vec3{1.0f, 2.0f, 3.0f}, 2.0f, red, 8);
    REQUIRE(draw.lineCount() == 24);
    for (const DebugLine& line : draw.lines()) {
        CHECK(distanceTo(line.from, Vec3{1.0f, 2.0f, 3.0f}) == doctest::Approx(2.0f));
        CHECK(distanceTo(line.to, Vec3{1.0f, 2.0f, 3.0f}) == doctest::Approx(2.0f));
    }
}

TEST_CASE("debug_draw_lifetime_and_capacity") {
    DebugDraw draw;
    const DebugDraw::Clock::time_point start{};
    draw.beginFrame(start);
    draw.line(Vec3{}, Vec3{1.0f, 0.0f, 0.0f}, Vec4{1.0f, 1.0f, 1.0f, 1.0f});
    draw.line(Vec3{}, Vec3{0.0f, 1.0f, 0.0f}, Vec4{1.0f, 1.0f, 1.0f, 1.0f}, 2.0f);
    REQUIRE(draw.lineCount() == 2);

    draw.beginFrame(start + std::chrono::milliseconds(500));
    REQUIRE(draw.lineCount() == 1);
    CHECK(draw.lines()[0].to.y == doctest::Approx(1.0f));

    draw.beginFrame(start + std::chrono::milliseconds(2000));
    CHECK(draw.lineCount() == 0);

    draw.beginFrame(start);
    for (std::size_t index = 0; index < DebugDraw::kMaxLineCount; ++index) {
        draw.line(Vec3{}, Vec3{1.0f, 0.0f, 0.0f}, Vec4{1.0f, 1.0f, 1.0f, 1.0f});
    }
    CHECK(draw.lineCount() == DebugDraw::kMaxLineCount);
    CHECK(draw.droppedLineCount() == 0);

    draw.line(Vec3{}, Vec3{1.0f, 0.0f, 0.0f}, Vec4{1.0f, 1.0f, 1.0f, 1.0f});
    CHECK(draw.lineCount() == DebugDraw::kMaxLineCount);
    CHECK(draw.droppedLineCount() == 1);

    draw.clear();
    CHECK(draw.lineCount() == 0);
    CHECK(draw.droppedLineCount() == 0);
}

TEST_CASE("debug_draw_world_installation") {
    hbn::World world;
    CHECK(hbn::render::debugDraw(world) == nullptr);

    hbn::render::installDebugDraw(world);
    DebugDraw* draw = hbn::render::debugDraw(world);
    REQUIRE(draw != nullptr);

    draw->beginFrame(DebugDraw::Clock::time_point{});
    draw->line(Vec3{}, Vec3{1.0f, 0.0f, 0.0f}, Vec4{1.0f, 1.0f, 1.0f, 1.0f});
    hbn::render::installDebugDraw(world);
    CHECK(hbn::render::debugDraw(world) == draw);
    CHECK(draw->lineCount() == 1);

    hbn::World other;
    CHECK(hbn::render::debugDraw(other) == nullptr);
}
