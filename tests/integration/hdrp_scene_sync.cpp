#include <hbn/asset/render_assets.hpp>
#include <hbn/render/transform.hpp>
#include <hbn/render/world_transform.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/render_sync.hpp>
#include <hbn/scene/scene_resolve.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#include <render/scene/light.h>
#include <render/scene/render_scene.h>

#include <cmath>
#include <cstdio>
#include <string>

namespace {

bool nearly(const float a, const float b) { return std::fabs(a - b) < 1.0e-4f; }

bool fail(const char* message) {
    std::fprintf(stderr, "hdrp scene sync: %s\n", message);
    return false;
}

bool checkCamera(hbn::World& world) {
    hbn::Camera source;
    source.projection = hbn::CameraProjection::Perspective;
    source.yfov = 0.9f;
    source.aspect = 1.5f;
    source.nearClip = 0.2f;
    source.farClip = 250.0f;
    source.clearColor = hbn::Vec4(0.1f, 0.2f, 0.3f, 1.0f);
    source.cullingMask = 0x00ff00ffU;
    source.priority = 7;

    entt::registry& registry = world.registry();
    const entt::entity entity = registry.create();
    hbn::LocalTransform transform;
    transform.position = hbn::Vec3(1.0f, 2.0f, 3.0f);
    registry.emplace<hbn::LocalTransform>(entity, transform);
    registry.emplace<hbn::Camera>(entity, source);
    registry.emplace<hbn::Name>(entity, hbn::Name{"Main"});

    std::string error;
    if (!hbn::render::updateLocalToWorld(registry, &error)) {
        return fail(error.c_str());
    }
    const hbn::WorldTransform* worldTransform = registry.try_get<hbn::WorldTransform>(entity);
    if (worldTransform == nullptr || !nearly(worldTransform->value.values[12], 1.0f) ||
        !nearly(worldTransform->value.values[13], 2.0f) ||
        !nearly(worldTransform->value.values[14], 3.0f)) {
        return fail("WorldTransform was not written");
    }

    hbg::render::RenderScene scene;
    hbn::scene::CameraSyncSystem sync;
    if (!sync.update(world, scene, &error)) {
        return fail(error.c_str());
    }
    if (scene.cameras.size() != 1 || sync.cameraStates().size() != 1) {
        return fail("camera was not synced");
    }
    const hbg::render::Camera& camera = scene.cameras.front();
    if (camera.name != "Main" || camera.projection != hbg::render::Camera::Projection::Perspective ||
        !nearly(camera.yfov, 0.9f) || !nearly(camera.aspect, 1.5f) ||
        !nearly(camera.nearClip, 0.2f) || !nearly(camera.farClip, 250.0f) ||
        !nearly(camera.world.values[12], 1.0f) || !nearly(camera.world.values[13], 2.0f) ||
        !nearly(camera.world.values[14], 3.0f)) {
        return fail("camera fields were not mapped");
    }
    const hbn::scene::CameraViewState* view = sync.activeCamera();
    if (view == nullptr || view->priority != 7 || view->cullingMask != 0x00ff00ffU ||
        !nearly(view->clearColor.x, 0.1f) || !nearly(view->clearColor.y, 0.2f) ||
        !nearly(view->clearColor.z, 0.3f)) {
        return fail("camera view state was not preserved");
    }
    return true;
}

bool checkLight(hbn::World& world) {
    hbn::Light source;
    source.type = hbn::LightType::Directional;
    source.color = hbn::Vec3(0.9f, 0.8f, 0.7f);
    source.intensity = 2.5f;
    source.castShadows = false;
    source.lightLayerMask = 0x00ffU;

    entt::registry& registry = world.registry();
    const entt::entity entity = registry.create();
    hbn::LocalTransform transform;
    transform.position = hbn::Vec3(4.0f, 5.0f, 6.0f);
    registry.emplace<hbn::LocalTransform>(entity, transform);
    registry.emplace<hbn::Light>(entity, source);
    registry.emplace<hbn::Name>(entity, hbn::Name{"Sun"});

    std::string error;
    if (!hbn::render::updateLocalToWorld(registry, &error)) {
        return fail(error.c_str());
    }

    hbg::render::RenderScene scene;
    hbn::scene::LightSyncSystem sync;
    if (!sync.update(world, scene, &error)) {
        return fail(error.c_str());
    }
    if (scene.lights.size() != 1) {
        return fail("light was not synced");
    }
    const hbg::render::Light& light = scene.lights.front();
    if (light.name != "Sun" || light.type != hbg::render::LightType::Directional ||
        !nearly(light.color.x, 0.9f) || !nearly(light.color.y, 0.8f) ||
        !nearly(light.color.z, 0.7f) || !nearly(light.intensity, 2.5f) ||
        light.castShadows || light.lightLayerMask != 0x00ffU ||
        !nearly(light.world.values[12], 4.0f) || !nearly(light.world.values[13], 5.0f) ||
        !nearly(light.world.values[14], 6.0f)) {
        return fail("light fields were not mapped");
    }
    return true;
}

bool checkRenderFeatures() {
    hbn::asset::RenderAssetRegistry assets;
    if (assets.scene() == nullptr) {
        return true;
    }

    hbn::World world;
    entt::registry& registry = world.registry();

    const entt::entity decalEntity = registry.create();
    hbn::Decal decal;
    decal.position = hbn::Vec3(1.0f, 2.0f, 3.0f);
    decal.rotation = hbn::Vec3(10.0f, 20.0f, 30.0f);
    decal.size = hbn::Vec3(2.0f, 3.0f, 4.0f);
    decal.baseColor = hbn::Vec4(0.1f, 0.2f, 0.3f, 0.4f);
    decal.opacity = 0.6f;
    decal.layerMask = 0x3U;
    decal.channelMask = 0x5U;
    registry.emplace<hbn::Decal>(decalEntity, decal);

    const entt::entity probeEntity = registry.create();
    hbn::ReflectionProbe probe;
    probe.position = hbn::Vec3(4.0f, 5.0f, 6.0f);
    probe.rotation = hbn::Vec3(0.0f, 45.0f, 0.0f);
    probe.boxExtents = hbn::Vec3(7.0f, 8.0f, 9.0f);
    probe.blendDistance = 0.25f;
    probe.intensity = 0.75f;
    registry.emplace<hbn::ReflectionProbe>(probeEntity, probe);

    const entt::entity fogEntity = registry.create();
    hbn::LocalFogVolume fog;
    fog.enabled = false;
    fog.shape = hbn::LocalFogShape::Sphere;
    fog.center = hbn::Vec3(-1.0f, -2.0f, -3.0f);
    fog.rotation = hbn::Vec3(1.0f, 2.0f, 3.0f);
    fog.size = hbn::Vec3(2.0f, 2.0f, 2.0f);
    fog.albedo = hbn::Vec3(0.2f, 0.4f, 0.6f);
    fog.meanFreePath = 12.0f;
    fog.anisotropy = 0.3f;
    fog.positiveFade = hbn::Vec3(0.4f, 0.5f, 0.6f);
    fog.negativeFade = hbn::Vec3(0.7f, 0.8f, 0.9f);
    fog.invertFade = true;
    fog.falloff = hbn::LocalFogFalloff::Exponential;
    fog.maskTiling = hbn::Vec3(2.0f, 3.0f, 4.0f);
    fog.maskScroll = hbn::Vec3(0.1f, 0.2f, 0.3f);
    fog.maskPlane = hbn::LocalFogMaskPlane::XY;
    fog.maskIntensity = 0.55f;
    fog.maskInvert = true;
    registry.emplace<hbn::LocalFogVolume>(fogEntity, fog);

    hbn::scene::SceneResolveSystem resolve;
    std::string error;
    if (!resolve.update(world, assets, &error)) {
        return fail(error.c_str());
    }
    const hbg::render::RenderScene* scene = assets.scene();
    if (scene == nullptr || scene->decals.size() != 1 || scene->probes.size() != 1 ||
        scene->localFogVolumes.size() != 1) {
        return fail("render features were not resolved");
    }

    const hbg::render::Decal& resolvedDecal = scene->decals.front();
    if (resolvedDecal.albedoImage != -1 || resolvedDecal.normalImage != -1 ||
        resolvedDecal.maskImage != -1 || !nearly(resolvedDecal.position.x, 1.0f) ||
        !nearly(resolvedDecal.position.y, 2.0f) || !nearly(resolvedDecal.position.z, 3.0f) ||
        !nearly(resolvedDecal.size.z, 4.0f) || !nearly(resolvedDecal.opacity, 0.6f) ||
        resolvedDecal.layerMask != 0x3U || resolvedDecal.channelMask != 0x5U) {
        return fail("decal fields were not mapped");
    }

    const hbg::render::ReflectionProbe& resolvedProbe = scene->probes.front();
    if (resolvedProbe.image != -1 || !nearly(resolvedProbe.position.x, 4.0f) ||
        !nearly(resolvedProbe.boxExtents.y, 8.0f) || !nearly(resolvedProbe.intensity, 0.75f)) {
        return fail("reflection probe fields were not mapped");
    }

    const hbg::render::LocalFogVolume& resolvedFog = scene->localFogVolumes.front();
    if (resolvedFog.enabled || resolvedFog.shape != hbg::render::LocalFogShape::Sphere ||
        resolvedFog.falloff != hbg::render::LocalFogFalloff::Exponential ||
        resolvedFog.maskPlane != hbg::render::LocalFogMaskPlane::XY ||
        !nearly(resolvedFog.center.x, -1.0f) || !nearly(resolvedFog.meanFreePath, 12.0f) ||
        !nearly(resolvedFog.maskIntensity, 0.55f) || !resolvedFog.invertFade ||
        resolvedFog.maskImage != -1) {
        return fail("local fog fields were not mapped");
    }
    return true;
}

} // namespace

int main() {
    hbn::World world;
    if (!checkCamera(world)) {
        return 1;
    }
    if (!checkLight(world)) {
        return 1;
    }
    if (!checkRenderFeatures()) {
        return 1;
    }
    std::printf("hdrp scene sync: camera+light+features ok\n");
    return 0;
}