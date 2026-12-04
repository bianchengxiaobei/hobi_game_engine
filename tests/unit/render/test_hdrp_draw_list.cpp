#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <render/culling/draw_list.h>

#include <render/scene/render_scene.h>

TEST_CASE("HDRP draw list selects per-object material overrides") {
    hbg::render::RenderScene scene;

    hbg::asset::Mesh mesh;
    mesh.name = "override.mesh";
    hbg::asset::SubMesh submesh;
    submesh.indexOffset = 0;
    submesh.indexCount = 3;
    submesh.materialIndex = 0;
    submesh.bounds.min = hbg::Vec3{-1.0f, -1.0f, -1.0f};
    submesh.bounds.max = hbg::Vec3{1.0f, 1.0f, 1.0f};
    mesh.submeshes.push_back(submesh);
    mesh.indices = {0, 1, 2};
    mesh.bounds = submesh.bounds;
    scene.meshes.push_back(std::move(mesh));
    scene.meshIds.push_back(1);

    hbg::asset::Material base;
    base.baseColorFactor = hbg::Vec4{1.0f, 0.0f, 0.0f, 1.0f};
    scene.materials.push_back(base);
    hbg::asset::Material variant = base;
    variant.baseColorFactor = hbg::Vec4{0.0f, 1.0f, 0.0f, 1.0f};
    scene.materials.push_back(variant);
    scene.materialIds.push_back(1);
    scene.materialIds.push_back(2);

    hbg::render::RenderObject plain;
    plain.meshIndex = 0;
    plain.worldBounds = submesh.bounds;
    scene.objects.push_back(plain);

    hbg::render::RenderObject overridden;
    overridden.meshIndex = 0;
    overridden.worldBounds = submesh.bounds;
    overridden.materialOverrides.mask = hbg::render::MaterialPropertyOverrides::BaseColor;
    overridden.materialOverrides.baseColor = hbg::Vec4{0.0f, 1.0f, 0.0f, 1.0f};
    overridden.materialIndices = {1};
    scene.objects.push_back(overridden);

    hbg::render::ViewState view;
    hbg::render::DrawListDesc desc;
    desc.frustumCull = false;
    hbg::render::DrawList list;
    list.build(scene, view, desc);
    REQUIRE(list.items().size() == 2);
    for (const hbg::render::DrawItem& item : list.items()) {
        if (item.objectIndex == 0) {
            CHECK(item.materialIndex == 0);
        } else if (item.objectIndex == 1) {
            CHECK(item.materialIndex == 1);
        } else {
            FAIL("unexpected draw item object index");
        }
    }
}
