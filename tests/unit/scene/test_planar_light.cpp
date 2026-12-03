#include <doctest/doctest.h>

#include <hbn/scene/components.hpp>

TEST_CASE("planar light components expose authoring defaults") {
    const hbn::PlanarLight light;
    CHECK(light.shape == hbn::PlanarLightShape::Point);
    CHECK(light.color.x == 1.0F);
    CHECK(light.color.y == 1.0F);
    CHECK(light.color.z == 1.0F);
    CHECK(light.color.w == 1.0F);
    CHECK(light.intensity == 1.0F);
    CHECK(light.falloffIntensity == 0.5F);
    CHECK(light.falloffDistance == doctest::Approx(0.5F));
    CHECK(light.pointInnerRadius == 0.0F);
    CHECK(light.pointOuterRadius == 1.0F);
    CHECK(light.pointInnerAngle == 0.0F);
    CHECK(light.pointOuterAngle == 360.0F);
    CHECK(light.shapePath.empty());
    CHECK_FALSE(light.cookie.valid());
    CHECK(light.blendStyle == 0);
    CHECK(light.lightOrder == 0);
    CHECK(light.overlapOperation == hbn::PlanarLightOverlapOperation::Additive);
    CHECK_FALSE(light.useNormalMap);
    CHECK(light.normalMapDistance == 3.0F);
    CHECK(light.shadowsEnabled);
    CHECK(light.shadowIntensity == 0.75F);
    CHECK(light.shadowSoftness == 0.3F);
    CHECK(light.shadowSoftnessFalloff == 0.5F);
    CHECK_FALSE(light.volumetricEnabled);
    CHECK(light.volumeIntensity == 1.0F);
    CHECK_FALSE(light.volumetricShadows);
    CHECK(light.shadowVolumeIntensity == 0.75F);
    CHECK(light.targetSortingLayers.size() == hbn::kMaxPlanarTargetSortingLayers);
    CHECK(light.targetSortingLayerCount == 0);
    CHECK(light.lightLayerMask == 0xffffU);
    CHECK(light.enabled);
}

TEST_CASE("sprite renderer enables planar lighting by default") {
    const hbn::SpriteRenderer renderer;
    CHECK(renderer.lit);
    CHECK(renderer.normalMapStrength == 1.0F);
}

TEST_CASE("planar shadow caster exposes authoring defaults") {
    const hbn::PlanarShadowCaster caster;
    CHECK_FALSE(caster.sprite.valid());
    CHECK(caster.shapePath.empty());
    CHECK(caster.alphaCutoff == 0.1F);
    CHECK(caster.castsShadows);
    CHECK_FALSE(caster.selfShadows);
    CHECK(caster.targetSortingLayers.size() == hbn::kMaxPlanarTargetSortingLayers);
    CHECK(caster.targetSortingLayerCount == 0);
    CHECK(caster.lightLayerMask == 0xffffU);
    CHECK(caster.enabled);
}

TEST_CASE("planar light settings provide four blend styles") {
    const hbn::PlanarLightSettings settings;
    REQUIRE(settings.styles.size() == hbn::kMaxPlanarLightStyles);
    CHECK(settings.styles[0].enabled);
    CHECK(settings.styles[0].blendMode == hbn::PlanarLightBlendMode::Additive);
    CHECK(settings.styles[0].maskChannel == hbn::PlanarLightMaskChannel::None);
    CHECK(settings.styles[1].enabled);
    CHECK(settings.styles[1].blendMode == hbn::PlanarLightBlendMode::Multiply);
    CHECK(settings.styles[1].maskChannel == hbn::PlanarLightMaskChannel::None);
    CHECK(settings.styles[2].enabled);
    CHECK(settings.styles[2].blendMode == hbn::PlanarLightBlendMode::Subtractive);
    CHECK(settings.styles[2].maskChannel == hbn::PlanarLightMaskChannel::None);
    CHECK(settings.styles[3].enabled);
    CHECK(settings.styles[3].blendMode == hbn::PlanarLightBlendMode::Additive);
    CHECK(settings.styles[3].maskChannel == hbn::PlanarLightMaskChannel::None);
}