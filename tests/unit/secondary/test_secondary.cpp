#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <hbn/scene/components.hpp>
#include <hbn/secondary/secondary.hpp>

TEST_CASE("module exposes the SEC-010 skeleton contract") {
    static_assert(hbn::secondary::kApiVersion == 1u);

    const hbn::secondary::ModuleInfo info = hbn::secondary::moduleInfo();
    CHECK(info.apiVersion == hbn::secondary::kApiVersion);

    const hbn::secondary::Capabilities caps = hbn::secondary::capabilities();
    CHECK(caps.springBone);
    CHECK(caps.softBody);
    CHECK_FALSE(caps.dynamicMesh);
}

TEST_CASE("spring bone component exposes authoring defaults") {
    const hbn::SpringBone springBone;
    CHECK(springBone.enabled);
    CHECK(springBone.joints.empty());
    CHECK(springBone.settings.empty());
    CHECK(springBone.colliders.empty());
    CHECK(springBone.updateStride == 1);

    const hbn::SpringBoneJointSettings settings;
    CHECK(settings.stiffness == doctest::Approx(0.5F));
    CHECK(settings.drag == doctest::Approx(0.2F));
    CHECK(settings.gravityPower == doctest::Approx(1.0F));
    CHECK(settings.gravityDir.y == doctest::Approx(-1.0F));
    CHECK(settings.radius == doctest::Approx(0.02F));
    CHECK(settings.maxAngleDegrees == doctest::Approx(45.0F));

    const hbn::SpringBoneCollider collider;
    CHECK_FALSE(collider.entity.valid());
    CHECK(collider.radius == doctest::Approx(0.05F));
    CHECK(collider.height == doctest::Approx(0.0F));
}

TEST_CASE("soft body component exposes authoring defaults") {
    const hbn::SoftBody body;
    CHECK_FALSE(body.cloth.valid());
    CHECK(body.enabled);
    CHECK(body.gravityFactor == doctest::Approx(1.0F));
    CHECK(body.pressure == doctest::Approx(0.0F));
    CHECK(body.friction == doctest::Approx(0.2F));
    CHECK(body.iterations == 5U);
    CHECK(body.doubleSided);
    CHECK_FALSE(body.selfCollision);
}
