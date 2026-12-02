#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>

#include <doctest/doctest.h>

#include <hbn/camera/camera.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

namespace {

class MockOcclusionQuery final : public hbn::camera::CameraOcclusionQuery {
  public:
    bool raycast(hbn::Vec3, hbn::Vec3, float, std::uint32_t, hbn::PersistentId,
                 hbn::camera::CameraOcclusionHit*) const override {
        return false;
    }

    bool sphereCast(hbn::Vec3, hbn::Vec3, float, float, std::uint32_t, hbn::PersistentId,
                    hbn::camera::CameraOcclusionHit* hit) const override {
        ++sphereCastCalls;
        if (hit != nullptr) {
            hit->point = hbn::Vec3{0.0f, 0.0f, 5.0f};
            hit->normal = hbn::Vec3{0.0f, 0.0f, -1.0f};
            hit->distance = 5.0f;
        }
        return true;
    }

    mutable std::size_t sphereCastCalls = 0;
};

struct CameraFixture {
    hbn::World world;
    hbn::camera::CameraService service;

    hbn::PersistentId addRig(const float x, const std::int32_t priority,
                             const bool enabled = true) {
        return world.commands().create({}, [this, x, priority, enabled](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{x, 0.0f, 0.0f};
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::camera::CameraRig rig;
            rig.priority = priority;
            rig.enabled = enabled;
            world.registry().emplace<hbn::camera::CameraRig>(entity, rig);
        });
    }

    hbn::PersistentId addPoint(const hbn::Vec3 position) {
        return world.commands().create({}, [this, position](const entt::entity entity) {
            hbn::LocalTransform transform;
            transform.position = position;
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    }

    void flush() { world.commands().flush(world.registry()); }

    void setEnabled(const hbn::PersistentId id, const bool enabled) {
        hbn::camera::CameraRig& rig =
            world.registry().get<hbn::camera::CameraRig>(world.lookup(id));
        rig.enabled = enabled;
    }

    void step(const float dt) {
        std::string error;
        CHECK(service.update(world, dt, &error));
        CHECK(error.empty());
    }
};

} // namespace

TEST_CASE("camera service selects the enabled highest-priority rig") {
    CameraFixture fixture;
    const hbn::PersistentId low = fixture.addRig(0.0f, 10);
    const hbn::PersistentId high = fixture.addRig(10.0f, 20, false);
    fixture.flush();
    fixture.service.setDefaultBlend(0.0f, hbn::camera::CameraBlendStyle::Cut);

    fixture.step(0.0f);
    REQUIRE(fixture.service.cameraCount() == 2);
    CHECK(fixture.service.frame().hasCamera);
    CHECK(fixture.service.frame().camera == low);
    CHECK(fixture.service.frame().position.x == doctest::Approx(0.0f));

    fixture.setEnabled(high, true);
    fixture.step(0.0f);
    CHECK(fixture.service.frame().camera == high);
    CHECK(fixture.service.frame().position.x == doctest::Approx(10.0f));
    CHECK_FALSE(fixture.service.isBlending());
}

TEST_CASE("camera service blends a priority switch over the configured time") {
    if (!hbn::camera::cinematicBlendingAvailable()) {
        return;
    }

    CameraFixture fixture;
    const hbn::PersistentId low = fixture.addRig(0.0f, 10);
    const hbn::PersistentId high = fixture.addRig(10.0f, 20, false);
    fixture.flush();
    fixture.service.setDefaultBlend(2.0f, hbn::camera::CameraBlendStyle::EaseInOut);

    fixture.step(0.0f);
    REQUIRE(fixture.service.frame().camera == low);

    fixture.setEnabled(high, true);
    fixture.step(0.5f);
    CHECK(fixture.service.frame().camera == high);
    CHECK(fixture.service.isBlending());
    CHECK(fixture.service.frame().position.x > 0.0f);
    CHECK(fixture.service.frame().position.x < 10.0f);

    fixture.step(2.0f);
    CHECK_FALSE(fixture.service.isBlending());
    CHECK(fixture.service.frame().position.x == doctest::Approx(10.0f));
}

TEST_CASE("camera service exposes the active rig lens and view state") {
    CameraFixture fixture;
    const hbn::PersistentId camera = fixture.addRig(4.0f, 10);
    fixture.flush();
    hbn::camera::CameraRig& rig =
        fixture.world.registry().get<hbn::camera::CameraRig>(fixture.world.lookup(camera));
    rig.fieldOfView = 1.0f;
    rig.nearClip = 0.2f;
    rig.farClip = 200.0f;
    rig.orthographic = true;
    rig.orthographicSize = 7.0f;
    rig.dutchDegrees = 15.0f;
    rig.cullingMask = 0x1234U;
    rig.clearColor = hbn::Vec4{0.1f, 0.2f, 0.3f, 1.0f};
    fixture.service.setAspect(2.0f);

    fixture.step(0.0f);
    const hbn::camera::CameraFrame& frame = fixture.service.frame();
    CHECK(frame.hasCamera);
    CHECK(frame.camera == camera);
    CHECK(frame.priority == 10);
    CHECK(frame.position.x == doctest::Approx(4.0f));
    CHECK(frame.fieldOfView == doctest::Approx(1.0f));
    CHECK(frame.nearClip == doctest::Approx(0.2f));
    CHECK(frame.farClip == doctest::Approx(200.0f));
    CHECK(frame.orthographic);
    CHECK(frame.orthographicSize == doctest::Approx(7.0f));
    CHECK(frame.dutchDegrees == doctest::Approx(15.0f));
    const float halfDutch = 15.0f * (3.14159265358979323846f / 180.0f) * 0.5f;
    CHECK(std::abs(frame.rotation.z) == doctest::Approx(std::sin(halfDutch)));
    CHECK(std::abs(frame.rotation.w) == doctest::Approx(std::cos(halfDutch)));
    CHECK(frame.aspect == doctest::Approx(2.0f));
    CHECK(frame.cullingMask == 0x1234U);
    CHECK(frame.clearColor.x == doctest::Approx(0.1f));
}

TEST_CASE("camera service follows and looks at target entities") {
    CameraFixture fixture;
    const hbn::PersistentId target = fixture.addPoint(hbn::Vec3{2.0f, 0.0f, 0.0f});
    const hbn::PersistentId camera = fixture.addRig(0.0f, 10);
    fixture.flush();
    hbn::camera::CameraRig& rig =
        fixture.world.registry().get<hbn::camera::CameraRig>(fixture.world.lookup(camera));
    rig.followTarget = target;
    rig.lookAtTarget = target;
    rig.followOffset = hbn::Vec3{0.0f, 0.0f, 10.0f};
    rig.lookAtOffset = hbn::Vec3{0.0f, 3.0f, 0.0f};
    rig.followDamping = 0.0f;
    fixture.service.setDefaultBlend(0.0f, hbn::camera::CameraBlendStyle::Cut);

    fixture.step(0.0f);
    CHECK(fixture.service.frame().hasCamera);
    CHECK(fixture.service.frame().camera == camera);
    CHECK(fixture.service.frame().position.x == doctest::Approx(2.0f));
    CHECK(fixture.service.frame().position.z == doctest::Approx(10.0f));
    CHECK(std::abs(fixture.service.frame().rotation.x) > 1.0e-3f);
    CHECK(std::abs(fixture.service.frame().rotation.z) < 1.0e-3f);

    hbn::LocalTransform& targetTransform =
        fixture.world.registry().get<hbn::LocalTransform>(fixture.world.lookup(target));
    targetTransform.position = hbn::Vec3{4.0f, 0.0f, 0.0f};
    fixture.step(0.0f);
    CHECK(fixture.service.frame().position.x == doctest::Approx(4.0f));

    fixture.world.commands().destroy(target);
    fixture.world.commands().flush(fixture.world.registry());
    fixture.step(0.0f);
    CHECK(fixture.service.frame().hasCamera);
    CHECK(fixture.service.frame().camera == camera);
    if (!hbn::camera::cinematicBlendingAvailable()) {
        CHECK(fixture.service.frame().position.x == doctest::Approx(0.0f));
    }
}

TEST_CASE("camera service follows a target group") {
    if (!hbn::camera::cinematicBlendingAvailable()) {
        return;
    }

    CameraFixture fixture;
    const hbn::PersistentId left = fixture.addPoint(hbn::Vec3{2.0f, 0.0f, 0.0f});
    const hbn::PersistentId right = fixture.addPoint(hbn::Vec3{4.0f, 0.0f, 0.0f});
    const hbn::PersistentId group =
        fixture.world.commands().create({}, [&fixture, left, right](const entt::entity entity) {
            hbn::camera::CameraTargetGroup targetGroup;
            targetGroup.positionMode = hbn::camera::CameraTargetGroupPositionMode::Average;
            targetGroup.members.push_back(hbn::camera::CameraTargetGroupMember{left, 1.0f, 0.5f});
            targetGroup.members.push_back(hbn::camera::CameraTargetGroupMember{right, 1.0f, 0.5f});
            fixture.world.registry().emplace<hbn::camera::CameraTargetGroup>(entity, targetGroup);
        });
    const hbn::PersistentId camera = fixture.addRig(0.0f, 10);
    fixture.flush();
    hbn::camera::CameraRig& rig =
        fixture.world.registry().get<hbn::camera::CameraRig>(fixture.world.lookup(camera));
    rig.followTarget = group;
    rig.lookAtTarget = group;
    rig.followOffset = hbn::Vec3{0.0f, 0.0f, 10.0f};
    rig.followDamping = 0.0f;
    fixture.service.setDefaultBlend(0.0f, hbn::camera::CameraBlendStyle::Cut);

    fixture.step(0.0f);
    CHECK(fixture.service.stats().targetGroups == 1);
    CHECK(fixture.service.frame().hasCamera);
    CHECK(fixture.service.frame().position.x == doctest::Approx(3.0f));
    CHECK(fixture.service.frame().position.z == doctest::Approx(10.0f));

    hbn::LocalTransform& rightTransform =
        fixture.world.registry().get<hbn::LocalTransform>(fixture.world.lookup(right));
    rightTransform.position = hbn::Vec3{6.0f, 0.0f, 0.0f};
    fixture.step(0.0f);
    CHECK(fixture.service.frame().position.x == doctest::Approx(4.0f));

    fixture.world.commands().destroy(group);
    fixture.world.commands().flush(fixture.world.registry());
    fixture.step(0.0f);
    CHECK(fixture.service.stats().targetGroups == 0);
    CHECK(fixture.service.frame().hasCamera);
}

TEST_CASE("camera service drives a third-person body and procedural aim") {
    CameraFixture fixture;
    const hbn::PersistentId target = fixture.addPoint(hbn::Vec3{2.0f, 0.0f, 0.0f});
    const hbn::PersistentId camera = fixture.addRig(0.0f, 10);
    fixture.flush();
    hbn::camera::CameraRig& rig =
        fixture.world.registry().get<hbn::camera::CameraRig>(fixture.world.lookup(camera));
    rig.followTarget = target;
    rig.bodyMode = hbn::camera::CameraBodyMode::ThirdPersonFollow;
    rig.aimMode = hbn::camera::CameraAimMode::ThirdPersonAim;
    rig.thirdPersonShoulderOffset = hbn::Vec3{};
    rig.thirdPersonDamping = hbn::Vec3{};
    rig.thirdPersonVerticalArmLength = 0.0f;
    rig.thirdPersonCameraSide = 1.0f;
    rig.thirdPersonCameraDistance = 3.0f;
    fixture.service.setDefaultBlend(0.0f, hbn::camera::CameraBlendStyle::Cut);

    fixture.step(0.0f);
    CHECK(fixture.service.frame().hasCamera);
    CHECK(fixture.service.frame().camera == camera);
    CHECK(fixture.service.frame().position.x == doctest::Approx(2.0f));
    CHECK(fixture.service.frame().position.y == doctest::Approx(0.0f));
    CHECK(fixture.service.frame().position.z == doctest::Approx(3.0f));
    CHECK(std::abs(fixture.service.frame().rotation.x) < 1.0e-3f);
    CHECK(std::abs(fixture.service.frame().rotation.y) < 1.0e-3f);
    CHECK(std::abs(fixture.service.frame().rotation.z) < 1.0e-3f);
    CHECK(std::abs(fixture.service.frame().rotation.w) > 0.999f);

    rig.bodyMode = hbn::camera::CameraBodyMode::Follow;
    rig.aimMode = hbn::camera::CameraAimMode::HardLookAt;
    rig.followOffset = hbn::Vec3{0.0f, 0.0f, 10.0f};
    rig.followDamping = 0.0f;
    fixture.step(0.0f);
    CHECK(fixture.service.frame().position.x == doctest::Approx(2.0f));
    CHECK(fixture.service.frame().position.z == doctest::Approx(10.0f));
}

TEST_CASE("camera service deoccludes the view through its occlusion query") {
    if (!hbn::camera::cinematicBlendingAvailable()) {
        return;
    }

    CameraFixture fixture;
    const hbn::PersistentId target = fixture.addPoint(hbn::Vec3{0.0f, 0.0f, 0.0f});
    const hbn::PersistentId camera = fixture.addRig(0.0f, 10);
    fixture.flush();
    hbn::LocalTransform& cameraTransform =
        fixture.world.registry().get<hbn::LocalTransform>(fixture.world.lookup(camera));
    cameraTransform.position = hbn::Vec3{0.0f, 0.0f, 10.0f};
    hbn::camera::CameraRig& rig =
        fixture.world.registry().get<hbn::camera::CameraRig>(fixture.world.lookup(camera));
    rig.lookAtTarget = target;
    rig.occlusionEnabled = true;
    rig.occlusionDamping = 0.0f;
    rig.occlusionDampingWhenOccluded = 0.0f;
    auto query = std::make_shared<MockOcclusionQuery>();
    fixture.service.setOcclusionQuery(query);
    fixture.service.setDefaultBlend(0.0f, hbn::camera::CameraBlendStyle::Cut);

    fixture.step(0.1f);
    fixture.step(0.1f);
    CHECK(query->sphereCastCalls > 0);
    CHECK(fixture.service.frame().hasCamera);
    CHECK(fixture.service.frame().camera == camera);
    CHECK(fixture.service.frame().position.z < 9.0f);
    CHECK(fixture.service.frame().position.z > 0.0f);
}

TEST_CASE("camera service removes destroyed rigs and resets") {
    CameraFixture fixture;
    const hbn::PersistentId low = fixture.addRig(0.0f, 10);
    const hbn::PersistentId high = fixture.addRig(10.0f, 20);
    fixture.flush();
    fixture.service.setDefaultBlend(0.0f, hbn::camera::CameraBlendStyle::Cut);

    fixture.step(0.0f);
    REQUIRE(fixture.service.frame().camera == high);

    fixture.world.commands().destroy(high);
    fixture.world.commands().flush(fixture.world.registry());
    fixture.step(0.0f);
    CHECK(fixture.service.cameraCount() == 1);
    CHECK(fixture.service.frame().camera == low);

    fixture.service.reset();
    CHECK(fixture.service.cameraCount() == 0);
    CHECK_FALSE(fixture.service.frame().hasCamera);
}
