#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include <hbn/secondary/spring_bone.hpp>

namespace {

constexpr float kStep = 1.0F / 60.0F;

hbn::Vec3 vec(const float x, const float y, const float z) { return hbn::Vec3{x, y, z}; }

hbn::Vec3 subtract(const hbn::Vec3 lhs, const hbn::Vec3 rhs) {
    return vec(lhs.x - rhs.x, lhs.y - rhs.y, lhs.z - rhs.z);
}

float dotVec(const hbn::Vec3 lhs, const hbn::Vec3 rhs) {
    return lhs.x * rhs.x + lhs.y * rhs.y + lhs.z * rhs.z;
}

float lengthVec(const hbn::Vec3 value) { return std::sqrt(dotVec(value, value)); }

float angleDegrees(const hbn::Vec3 from, const hbn::Vec3 to) {
    const float denominator = lengthVec(from) * lengthVec(to);
    if (denominator <= 1.0e-8F) {
        return 0.0F;
    }
    const float cosine = std::clamp(dotVec(from, to) / denominator, -1.0F, 1.0F);
    return std::acos(cosine) * (180.0F / 3.14159265358979323846F);
}

hbn::SpringBoneJointSettings settings(const float stiffness, const float drag,
                                      const float gravityPower, const float maxAngleDegrees) {
    hbn::SpringBoneJointSettings result;
    result.stiffness = stiffness;
    result.drag = drag;
    result.gravityPower = gravityPower;
    result.gravityDir = vec(0.0F, -1.0F, 0.0F);
    result.maxAngleDegrees = maxAngleDegrees;
    return result;
}

struct Chain {
    std::vector<hbn::LocalTransform> joints;
    std::vector<hbn::SpringBoneJointSettings> settings;
    std::vector<hbn::secondary::SpringBoneColliderState> colliders;
    hbn::secondary::SpringBoneSolverState state;

    bool step(const hbn::Vec3 parentPosition, const float dt = kStep,
              const hbn::Quat parentRotation = hbn::Quat::identity()) {
        hbn::secondary::SpringBoneSolveInput input;
        input.parentPosition = parentPosition;
        input.parentRotation = parentRotation;
        input.settings = settings;
        input.colliders = colliders;
        input.dt = dt;
        return hbn::secondary::solveSpringBone(input, joints, state, &error);
    }

    std::string error;
};

void solveTimes(Chain& chain, const int count,
                const hbn::Vec3 parentPosition = vec(0.0F, 0.0F, 0.0F)) {
    for (int index = 0; index < count; ++index) {
        REQUIRE_MESSAGE(chain.step(parentPosition), chain.error);
    }
}

} // namespace

TEST_CASE("springbone solver preserves a resting chain") {
    Chain chain;
    chain.joints = {hbn::LocalTransform{{0.0F, 1.0F, 0.0F}},
                    hbn::LocalTransform{{0.0F, 1.0F, 0.0F}},
                    hbn::LocalTransform{{0.0F, 1.0F, 0.0F}}};
    chain.settings = {settings(1.0F, 0.0F, 0.0F, 45.0F)};

    solveTimes(chain, 120);

    for (const hbn::LocalTransform& joint : chain.joints) {
        CHECK(joint.position.x == doctest::Approx(0.0F).epsilon(0.001));
        CHECK(joint.position.y == doctest::Approx(1.0F).epsilon(0.001));
        CHECK(joint.position.z == doctest::Approx(0.0F).epsilon(0.001));
    }
    for (const hbn::Vec3& position : chain.state.currentWorldPositions) {
        CHECK(position.x == doctest::Approx(0.0F).epsilon(0.001));
    }
}

TEST_CASE("springbone subdivides large delta times") {
    Chain single;
    single.joints = {hbn::LocalTransform{{0.0F, 1.0F, 0.0F}},
                     hbn::LocalTransform{{1.0F, 0.0F, 0.0F}}};
    single.settings = {settings(0.0F, 0.0F, 1.0F, 180.0F)};
    Chain split = single;

    REQUIRE_MESSAGE(single.step(vec(0.0F, 0.0F, 0.0F), kStep), single.error);
    REQUIRE_MESSAGE(split.step(vec(0.0F, 0.0F, 0.0F), kStep), split.error);

    REQUIRE_MESSAGE(single.step(vec(0.0F, 0.0F, 0.0F), 2.0F * kStep), single.error);
    REQUIRE_MESSAGE(split.step(vec(0.0F, 0.0F, 0.0F), kStep), split.error);
    REQUIRE_MESSAGE(split.step(vec(0.0F, 0.0F, 0.0F), kStep), split.error);

    for (std::size_t index = 0; index < single.state.currentWorldPositions.size(); ++index) {
        CHECK(single.state.currentWorldPositions[index].x ==
              doctest::Approx(split.state.currentWorldPositions[index].x).epsilon(0.001));
        CHECK(single.state.currentWorldPositions[index].y ==
              doctest::Approx(split.state.currentWorldPositions[index].y).epsilon(0.001));
        CHECK(single.state.currentWorldPositions[index].z ==
              doctest::Approx(split.state.currentWorldPositions[index].z).epsilon(0.001));
    }
}

TEST_CASE("springbone gravity, stiffness and drag shape the response") {
    Chain soft;
    soft.joints = {hbn::LocalTransform{{0.0F, 1.0F, 0.0F}},
                   hbn::LocalTransform{{1.0F, 0.0F, 0.0F}}};
    soft.settings = {settings(0.0F, 0.0F, 1.0F, 180.0F)};

    Chain stiff;
    stiff.joints = soft.joints;
    stiff.settings = {settings(1.0F, 0.0F, 1.0F, 180.0F)};

    solveTimes(soft, 90);
    solveTimes(stiff, 90);

    CHECK(soft.state.currentWorldPositions[1].y < 1.0F);
    CHECK(stiff.state.currentWorldPositions[1].y > soft.state.currentWorldPositions[1].y);

    Chain lowDrag;
    lowDrag.joints = soft.joints;
    lowDrag.settings = {settings(0.0F, 0.0F, 1.0F, 180.0F)};
    Chain highDrag;
    highDrag.joints = soft.joints;
    highDrag.settings = {settings(0.0F, 0.9F, 1.0F, 180.0F)};
    solveTimes(lowDrag, 30);
    solveTimes(highDrag, 30);

    CHECK(lowDrag.state.currentWorldPositions[1].y < highDrag.state.currentWorldPositions[1].y);
}

TEST_CASE("springbone sphere collider pushes joints out") {
    Chain chain;
    chain.joints = {hbn::LocalTransform{{0.0F, 2.0F, 0.0F}},
                    hbn::LocalTransform{{0.0F, -2.0F, 0.0F}}};
    chain.settings = {settings(0.0F, 0.0F, 0.0F, 180.0F)};
    chain.colliders.push_back(hbn::secondary::SpringBoneColliderState{
        vec(0.0F, 0.0F, 0.0F), hbn::Quat::identity(), vec(1.0F, 1.0F, 1.0F), vec(0.0F, 0.0F, 0.0F),
        0.5F, 0.0F});

    solveTimes(chain, 10);

    const hbn::Vec3 tip = chain.state.currentWorldPositions[1];
    CHECK(lengthVec(tip) >= 0.5F + 0.02F - 0.01F);
    CHECK(std::isfinite(tip.x));
    CHECK(std::isfinite(tip.y));
    CHECK(std::isfinite(tip.z));
}

TEST_CASE("springbone capsule collider pushes joints out") {
    Chain chain;
    chain.joints = {hbn::LocalTransform{{0.0F, 2.0F, 0.0F}},
                    hbn::LocalTransform{{0.0F, -2.0F, 0.0F}}};
    chain.settings = {settings(0.0F, 0.0F, 0.0F, 180.0F)};
    chain.colliders.push_back(hbn::secondary::SpringBoneColliderState{
        vec(0.0F, 0.0F, 0.0F), hbn::Quat::identity(), vec(1.0F, 1.0F, 1.0F), vec(0.0F, 0.0F, 0.0F),
        0.3F, 2.0F});

    solveTimes(chain, 10);

    const hbn::Vec3 tip = chain.state.currentWorldPositions[1];
    const hbn::Vec3 closest{0.0F, std::clamp(tip.y, -1.0F, 1.0F), 0.0F};
    CHECK(lengthVec(subtract(tip, closest)) >= 0.3F + 0.02F - 0.01F);
}

TEST_CASE("springbone angle limit constrains chain directions") {
    Chain chain;
    chain.joints = {hbn::LocalTransform{{0.0F, 1.0F, 0.0F}},
                    hbn::LocalTransform{{1.0F, 0.0F, 0.0F}}};
    chain.settings = {settings(0.0F, 0.0F, 1.0F, 20.0F)};

    solveTimes(chain, 120);

    const hbn::Vec3 parentPosition{0.0F, 0.0F, 0.0F};
    const hbn::Vec3 targetChildPosition{1.0F, 1.0F, 0.0F};
    const float rootAngle =
        angleDegrees(subtract(chain.state.currentWorldPositions[0], parentPosition),
                     subtract(chain.state.targetWorldPositions[0], parentPosition));
    const float childAngle = angleDegrees(
        subtract(chain.state.currentWorldPositions[1], chain.state.currentWorldPositions[0]),
        subtract(targetChildPosition, chain.state.targetWorldPositions[0]));
    CHECK(rootAngle <= 20.0F + 0.1F);
    CHECK(childAngle <= 20.0F + 0.1F);
}

TEST_CASE("springbone parent teleport reinitializes state") {
    Chain chain;
    chain.joints = {hbn::LocalTransform{{0.0F, 1.0F, 0.0F}},
                    hbn::LocalTransform{{0.0F, 1.0F, 0.0F}}};
    chain.settings = {settings(0.0F, 0.0F, 1.0F, 180.0F)};
    solveTimes(chain, 30);
    const std::uint32_t resets = chain.state.resetCount;

    REQUIRE_MESSAGE(chain.step(vec(100.0F, 0.0F, 0.0F)), chain.error);

    CHECK(chain.state.resetCount > resets);
    CHECK(chain.state.currentWorldPositions[0].x ==
          doctest::Approx(chain.state.targetWorldPositions[0].x));
    CHECK(std::isfinite(chain.state.currentWorldPositions[1].y));
}

TEST_CASE("springbone solver rejects an empty chain") {
    std::vector<hbn::LocalTransform> joints;
    hbn::secondary::SpringBoneSolverState state;
    hbn::secondary::SpringBoneSolveInput input;
    input.dt = kStep;
    std::string error;

    CHECK_FALSE(hbn::secondary::solveSpringBone(input, joints, state, &error));
    CHECK(error.find("empty") != std::string::npos);
}
