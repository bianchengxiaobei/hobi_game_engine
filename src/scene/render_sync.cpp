#include <hbn/scene/render_sync.hpp>

#include <hbn/scene/components.hpp>
#include <hbn/world/world.hpp>

#if defined(HBN_HAS_HBG)
#include <hbn/components/render.hpp>
#include <render/scene/light.h>
#include <render/scene/render_scene.h>

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>
#endif

namespace hbn::scene {
namespace {

bool fail(std::string* error, const char* message) {
    if (error != nullptr) {
        *error = message;
    }
    return false;
}

#if defined(HBN_HAS_HBG)

hbg::render::Camera::Projection toRenderProjection(const CameraProjection projection) {
    return projection == CameraProjection::Orthographic
               ? hbg::render::Camera::Projection::Orthographic
               : hbg::render::Camera::Projection::Perspective;
}

hbg::render::LightType toRenderLightType(const LightType type) {
    switch (type) {
    case LightType::Directional:
        return hbg::render::LightType::Directional;
    case LightType::Point:
        return hbg::render::LightType::Point;
    case LightType::Spot:
        return hbg::render::LightType::Spot;
    case LightType::Area:
        return hbg::render::LightType::Area;
    }
    return hbg::render::LightType::Point;
}

hbg::render::LightAreaShape toRenderAreaShape(const LightAreaShape shape) {
    switch (shape) {
    case LightAreaShape::Rectangle:
        return hbg::render::LightAreaShape::Rectangle;
    case LightAreaShape::Tube:
        return hbg::render::LightAreaShape::Tube;
    case LightAreaShape::Disc:
        return hbg::render::LightAreaShape::Disc;
    }
    return hbg::render::LightAreaShape::Rectangle;
}

hbg::render::ShadowUpdateMode toRenderShadowUpdate(const ShadowUpdateMode mode) {
    switch (mode) {
    case ShadowUpdateMode::EveryFrame:
        return hbg::render::ShadowUpdateMode::EveryFrame;
    case ShadowUpdateMode::OnEnable:
        return hbg::render::ShadowUpdateMode::OnEnable;
    case ShadowUpdateMode::OnDemand:
        return hbg::render::ShadowUpdateMode::OnDemand;
    }
    return hbg::render::ShadowUpdateMode::EveryFrame;
}

#endif

} // namespace

bool CameraSyncSystem::update(World& world, hbg::render::RenderScene& scene, std::string* error) {
#if !defined(HBN_HAS_HBG)
    (void)world;
    (void)scene;
    stats_ = {};
    return fail(error, "hbg renderer is unavailable");
#else
    if (error != nullptr) {
        error->clear();
    }
    stats_ = {};

    struct SyncedCamera {
        std::int32_t priority = 0;
        hbg::render::Camera camera;
    };

    entt::registry& registry = world.registry();
    const auto view = registry.view<Camera>();
    std::vector<SyncedCamera> cameras;
    cameras.reserve(view.size());
    for (const entt::entity entity : view) {
        ++stats_.cameras;
        const components::LocalToWorld* transform =
            registry.try_get<components::LocalToWorld>(entity);
        if (transform == nullptr) {
            ++stats_.skipped;
            continue;
        }

        const Camera& source = registry.get<Camera>(entity);
        SyncedCamera synced;
        synced.priority = source.priority;
        synced.camera.projection = toRenderProjection(source.projection);
        synced.camera.yfov = source.yfov;
        synced.camera.aspect = source.aspect;
        synced.camera.nearClip = source.nearClip;
        synced.camera.farClip = source.farClip;
        synced.camera.xmag = source.xmag;
        synced.camera.ymag = source.ymag;
        synced.camera.world = transform->value;
        if (const Name* name = registry.try_get<Name>(entity)) {
            synced.camera.name = name->value;
        }
        cameras.push_back(std::move(synced));
    }

    std::stable_sort(cameras.begin(), cameras.end(),
                     [](const SyncedCamera& lhs, const SyncedCamera& rhs) {
                         return lhs.priority > rhs.priority;
                     });

    scene.cameras.clear();
    scene.cameras.reserve(cameras.size());
    for (SyncedCamera& synced : cameras) {
        scene.cameras.push_back(std::move(synced.camera));
    }
    stats_.synced = scene.cameras.size();
    return true;
#endif
}

const CameraSyncStats& CameraSyncSystem::stats() const noexcept { return stats_; }

void CameraSyncSystem::reset() noexcept { stats_ = {}; }

bool LightSyncSystem::update(World& world, hbg::render::RenderScene& scene, std::string* error) {
#if !defined(HBN_HAS_HBG)
    (void)world;
    (void)scene;
    stats_ = {};
    return fail(error, "hbg renderer is unavailable");
#else
    if (error != nullptr) {
        error->clear();
    }
    stats_ = {};

    entt::registry& registry = world.registry();
    const auto view = registry.view<Light>();
    scene.lights.clear();
    scene.lights.reserve(view.size());
    for (const entt::entity entity : view) {
        ++stats_.lights;
        const components::LocalToWorld* transform =
            registry.try_get<components::LocalToWorld>(entity);
        if (transform == nullptr) {
            ++stats_.skipped;
            continue;
        }

        const Light& source = registry.get<Light>(entity);
        hbg::render::Light target;
        target.type = toRenderLightType(source.type);
        target.color = source.color;
        target.intensity = source.intensity;
        target.range = source.range;
        target.innerConeAngle = source.innerConeAngle;
        target.outerConeAngle = source.outerConeAngle;
        target.areaShape = toRenderAreaShape(source.areaShape);
        target.areaWidth = source.areaWidth;
        target.areaHeight = source.areaHeight;
        target.areaShadowCone = source.areaShadowCone;
        target.world = transform->value;
        target.castShadows = source.castShadows;
        target.shadowConfigured = source.shadowConfigured;
        target.lightLayerMask = source.lightLayerMask;
        target.shadow.dimmer = source.shadow.dimmer;
        target.shadow.fadeDistance = source.shadow.fadeDistance;
        target.shadow.nearPlane = source.shadow.nearPlane;
        target.shadow.resolution = source.shadow.resolution;
        target.shadow.tint = source.shadow.tint;
        target.shadow.penumbraTint = source.shadow.penumbraTint;
        target.shadow.updateMode = toRenderShadowUpdate(source.shadow.updateMode);
        target.shadow.contactShadows = source.shadow.contactShadows;
        target.shadow.softness = source.shadow.softness;
        target.shadow.blockerSamples = source.shadow.blockerSamples;
        target.shadow.filterSamples = source.shadow.filterSamples;
        if (const Name* name = registry.try_get<Name>(entity)) {
            target.name = name->value;
        }
        scene.lights.push_back(std::move(target));
    }
    stats_.synced = scene.lights.size();
    return true;
#endif
}

const LightSyncStats& LightSyncSystem::stats() const noexcept { return stats_; }

void LightSyncSystem::reset() noexcept { stats_ = {}; }

} // namespace hbn::scene
