#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <array>
#include <string>

#include <hbn/render/dynamic_mesh_sink.hpp>
#include <hbn/render/render_device.hpp>

TEST_CASE("dynamic mesh validation accepts a complete triangle") {
    const std::array<hbn::Vec3, 3> positions{
        hbn::Vec3{0.0f, 0.0f, 0.0f},
        hbn::Vec3{1.0f, 0.0f, 0.0f},
        hbn::Vec3{0.0f, 1.0f, 0.0f},
    };
    const std::array<hbn::Vec3, 3> normals{
        hbn::Vec3{0.0f, 0.0f, 1.0f},
        hbn::Vec3{0.0f, 0.0f, 1.0f},
        hbn::Vec3{0.0f, 0.0f, 1.0f},
    };
    const std::array<std::uint32_t, 3> indices{0, 1, 2};

    hbn::render::DynamicMeshDesc desc;
    desc.positions = positions;
    desc.normals = normals;
    desc.indices = indices;
    desc.bounds = hbn::Bounds{hbn::Vec3{0.0f, 0.0f, 0.0f}, hbn::Vec3{1.0f, 1.0f, 0.0f}};

    std::string error;
    CHECK(hbn::render::validateDynamicMeshDesc(desc, &error));
    CHECK(error.empty());

    desc.previousPositions = positions;
    CHECK(hbn::render::validateDynamicMeshDesc(desc, &error));
}

TEST_CASE("dynamic mesh validation rejects malformed geometry") {
    const std::array<hbn::Vec3, 3> positions{
        hbn::Vec3{0.0f, 0.0f, 0.0f},
        hbn::Vec3{1.0f, 0.0f, 0.0f},
        hbn::Vec3{0.0f, 1.0f, 0.0f},
    };
    const std::array<std::uint32_t, 3> triangle{0, 1, 2};
    const std::array<std::uint32_t, 2> incomplete{0, 1};
    const std::array<std::uint32_t, 3> outOfRange{0, 1, 3};
    const std::array<hbn::Vec3, 2> shortNormals{};
    std::string error;

    hbn::render::DynamicMeshDesc desc;
    desc.indices = triangle;
    CHECK_FALSE(hbn::render::validateDynamicMeshDesc(desc, &error));
    CHECK_FALSE(error.empty());

    desc.positions = positions;
    desc.indices = incomplete;
    CHECK_FALSE(hbn::render::validateDynamicMeshDesc(desc, &error));

    desc.indices = outOfRange;
    CHECK_FALSE(hbn::render::validateDynamicMeshDesc(desc, &error));

    desc.indices = triangle;
    desc.normals = shortNormals;
    CHECK_FALSE(hbn::render::validateDynamicMeshDesc(desc, &error));

    desc.normals = {};
    desc.previousPositions = shortNormals;
    CHECK_FALSE(hbn::render::validateDynamicMeshDesc(desc, &error));
}

TEST_CASE("dynamic mesh sink is unavailable before render initialization") {
    hbn::render::RenderDevice device;
    CHECK(hbn::render::dynamicMeshSink(device) == nullptr);

    std::string error;
    CHECK(hbn::render::makeDynamicMeshSink(device, &error) == nullptr);
    CHECK_FALSE(error.empty());
}
