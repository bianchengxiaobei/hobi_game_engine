#include <hbn/scene/scene_settings.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <utility>

#if defined(HBN_HAS_PARCEL)
#include <parcel/assets/settings_assets.hpp>
#endif

namespace hbn::scene {

bool SceneSettingsReferences::empty() const noexcept {
    return !pipelineSettings.valid() && !frameSettings.valid() && !postProcessProfile.valid() &&
           !shadowSettings.valid() && !volumetricFogProfile.valid();
}

#if defined(HBN_HAS_PARCEL)

namespace {

constexpr std::array<asset::AssetKind, 5> kSettingKinds{
    asset::AssetKind::PipelineSettings,     asset::AssetKind::FrameSettings,
    asset::AssetKind::PostProcessProfile,   asset::AssetKind::ShadowSettings,
    asset::AssetKind::VolumetricFogProfile,
};

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

template <typename T> bool finite(const T& value) { return std::isfinite(value); }

bool finite3(const Vec3& value) { return finite(value.x) && finite(value.y) && finite(value.z); }

bool finite4(const Vec4& value) {
    return finite(value.x) && finite(value.y) && finite(value.z) && finite(value.w);
}

Vec2 toEngine(const parcel::Vec2& value) { return Vec2{value.x, value.y}; }
Vec3 toEngine(const parcel::Vec3& value) { return Vec3{value.x, value.y, value.z}; }
Vec4 toEngine(const parcel::Vec4& value) { return Vec4{value.x, value.y, value.z, value.w}; }

void releaseHandles(asset::AssetService& assets,
                    std::array<asset::AssetHandle, 5>& handles) noexcept {
    for (asset::AssetHandle& handle : handles) {
        if (handle.valid()) {
            assets.release(handle);
            handle = {};
        }
    }
}

bool mapPipeline(const parcel::assets::PipelineSettings& source, PipelineSettings& target,
                 std::string& error) {
    if (source.cookie_atlas_size == 0 || source.cookie_atlas_size > 16384 ||
        source.light_list_capacity == 0 || source.light_list_capacity > 65536) {
        error = "pipeline settings capacity is invalid";
        return false;
    }

    target.supportedLitShaderMode =
        static_cast<SupportedLitShaderMode>(source.supported_lit_shader_mode);
    target.colorBufferFormat = static_cast<ColorBufferFormat>(source.color_buffer_format);
    target.depthBufferFormat = static_cast<DepthBufferFormat>(source.depth_buffer_format);
    target.msaaSampleCount = static_cast<MSAASamples>(source.msaa_sample_count);
    target.supportShadows = source.support_shadows;
    target.supportShadowMask = source.support_shadow_mask;
    target.supportGpuLightList = source.support_gpu_light_list;
    target.supportGpuLightListBuffers = source.support_gpu_light_list_buffers;
    target.supportGpuLightListIndirect = source.support_gpu_light_list_indirect;
    target.supportLightListFeatureFlags = source.support_light_list_feature_flags;
    target.supportLitVariants = source.support_lit_variants;
    target.supportLitVariantTiles = source.support_lit_variant_tiles;
    target.supportCookieAtlas = source.support_cookie_atlas;
    target.cookieAtlasSize = source.cookie_atlas_size;
    target.lightListCapacity = source.light_list_capacity;
    target.supportGpuShadowCulling = source.support_gpu_shadow_culling;
    target.supportGpuShadowIndirect = source.support_gpu_shadow_indirect;
    target.supportAsyncGpuLightList = source.support_async_gpu_light_list;
    target.supportContactShadows = source.support_contact_shadows;
    target.supportScreenSpaceShadows = source.support_screen_space_shadows;
    target.supportSSR = source.support_ssr;
    target.supportSSRTransparent = source.support_ssr_transparent;
    target.supportSSAO = source.support_ssao;
    target.supportSSGI = source.support_ssgi;
    target.supportSubsurfaceScattering = source.support_subsurface_scattering;
    target.supportVolumetrics = source.support_volumetrics;
    target.supportVolumetricClouds = source.support_volumetric_clouds;
    target.supportMotionVectors = source.support_motion_vectors;
    target.supportTAA = source.support_taa;
    target.supportBloom = source.support_bloom;
    target.supportColorGrading = source.support_color_grading;
    target.supportDepthOfField = source.support_depth_of_field;
    target.supportMotionBlur = source.support_motion_blur;
    target.supportFXAA = source.support_fxaa;
    target.supportExposureHistogram = source.support_exposure_histogram;
    target.supportTransparentDepthPrepass = source.support_transparent_depth_prepass;
    target.supportTransparentDepthPostpass = source.support_transparent_depth_postpass;
    target.supportLowResTransparent = source.support_low_res_transparent;
    target.supportDecals = source.support_decals;
    target.supportDecalLayers = source.support_decal_layers;
    target.supportDistortion = source.support_distortion;
    target.supportLightLayers = source.support_light_layers;
    target.supportWater = source.support_water;
    target.supportWaterDecals = source.support_water_decals;
    target.supportWaterExclusion = source.support_water_exclusion;
    target.supportRayTracing = source.support_ray_tracing;
    target.supportScreenSpaceLensFlare = source.support_screen_space_lens_flare;
    target.supportDataDrivenLensFlare = source.support_data_driven_lens_flare;
    target.supportCustomPass = source.support_custom_pass;
    target.supportVariableRateShading = source.support_variable_rate_shading;
    target.supportVirtualTexturing = source.support_virtual_texturing;
    target.supportProbeVolume = source.support_probe_volume;
    target.supportHighQualityLineRendering = source.support_high_quality_line_rendering;
    target.supportComputeThickness = source.support_compute_thickness;
    target.supportAsyncCompute = source.support_async_compute;
    target.renderingLayerMaskBuffer = source.rendering_layer_mask_buffer;
    return true;
}

void mapFrame(const parcel::assets::FrameSettings& source, FrameSettings& target) {
    target.bitData = {source.bit_data[0], source.bit_data[1]};
    target.lodBias = source.lod_bias;
    target.lodBiasMode = static_cast<LODBiasMode>(source.lod_bias_mode);
    target.lodBiasQualityLevel = source.lod_bias_quality_level;
    target.maximumLODLevel = source.maximum_lod_level;
    target.maximumLODLevelMode = static_cast<MaximumLODLevelMode>(source.maximum_lod_level_mode);
    target.maximumLODLevelQualityLevel = source.maximum_lod_level_quality_level;
    target.sssQualityMode = static_cast<SssQualityMode>(source.sss_quality_mode);
    target.sssQualityLevel = source.sss_quality_level;
    target.sssCustomSampleBudget = source.sss_custom_sample_budget;
    target.sssCustomDownsampleSteps = source.sss_custom_downsample_steps;
    target.msaaMode = static_cast<MSAAMode>(source.msaa_mode);
    target.materialQuality = static_cast<MaterialQuality>(source.material_quality);
}

bool mapPostProcess(const parcel::assets::PostProcessSettings& source, PostProcessSettings& target,
                    std::string& error) {
    if (!finite(source.limit_min) || !finite(source.limit_max) ||
        source.limit_max <= source.limit_min || source.histogram_min_percentile < 0.0f ||
        source.histogram_min_percentile > 1.0f || source.histogram_max_percentile < 0.0f ||
        source.histogram_max_percentile > 1.0f || source.bloom.resolution > 8 ||
        source.bloom.resolution == 0 || !finite3(toEngine(source.color_grading.color_filter)) ||
        !finite4(toEngine(source.color_grading.shadows_midtones_highlights_limits))) {
        error = "post process settings are invalid";
        return false;
    }

    target.exposureMode = static_cast<ExposureMode>(source.exposure_mode);
    target.fixedEv100 = source.fixed_ev100;
    target.compensation = source.compensation;
    target.limitMin = source.limit_min;
    target.limitMax = source.limit_max;
    target.debugExposure = source.debug_exposure;
    target.tonemapping = static_cast<TonemappingMode>(source.tonemapping);
    target.metering = static_cast<MeteringMode>(source.metering);
    target.adaptationSpeedDarkToLight = source.adaptation_speed_dark_to_light;
    target.adaptationSpeedLightToDark = source.adaptation_speed_light_to_dark;
    target.histogramMinPercentile = source.histogram_min_percentile;
    target.histogramMaxPercentile = source.histogram_max_percentile;
    target.proceduralCenter = toEngine(source.procedural_center);
    target.proceduralRadii = toEngine(source.procedural_radii);
    target.proceduralSoftness = source.procedural_softness;

    target.bloom.enabled = source.bloom.enabled;
    target.bloom.threshold = source.bloom.threshold;
    target.bloom.intensity = source.bloom.intensity;
    target.bloom.scatter = source.bloom.scatter;
    target.bloom.tint = toEngine(source.bloom.tint);
    target.bloom.highQualityPrefiltering = source.bloom.high_quality_prefiltering;
    target.bloom.highQualityFiltering = source.bloom.high_quality_filtering;
    target.bloom.resolution = source.bloom.resolution;

    target.colorGrading.enabled = source.color_grading.enabled;
    target.colorGrading.postExposure = source.color_grading.post_exposure;
    target.colorGrading.contrast = source.color_grading.contrast;
    target.colorGrading.colorFilter = toEngine(source.color_grading.color_filter);
    target.colorGrading.hueShift = source.color_grading.hue_shift;
    target.colorGrading.saturation = source.color_grading.saturation;
    target.colorGrading.temperature = source.color_grading.temperature;
    target.colorGrading.tint = source.color_grading.tint;
    target.colorGrading.channelMixerRed = toEngine(source.color_grading.channel_mixer_red);
    target.colorGrading.channelMixerGreen = toEngine(source.color_grading.channel_mixer_green);
    target.colorGrading.channelMixerBlue = toEngine(source.color_grading.channel_mixer_blue);
    target.colorGrading.lift = toEngine(source.color_grading.lift);
    target.colorGrading.gamma = toEngine(source.color_grading.gamma);
    target.colorGrading.gain = toEngine(source.color_grading.gain);
    target.colorGrading.shadows = toEngine(source.color_grading.shadows);
    target.colorGrading.midtones = toEngine(source.color_grading.midtones);
    target.colorGrading.highlights = toEngine(source.color_grading.highlights);
    target.colorGrading.shadowsMidtonesHighlightsLimits =
        toEngine(source.color_grading.shadows_midtones_highlights_limits);
    target.colorGrading.splitShadows = toEngine(source.color_grading.split_shadows);
    target.colorGrading.splitHighlights = toEngine(source.color_grading.split_highlights);
    target.colorGrading.splitBalance = source.color_grading.split_balance;

    target.vignette.center = toEngine(source.vignette.center);
    target.vignette.intensity = source.vignette.intensity;
    target.vignette.smoothness = source.vignette.smoothness;
    target.vignette.roundness = source.vignette.roundness;
    target.vignette.rounded = source.vignette.rounded;
    target.vignette.color = toEngine(source.vignette.color);
    target.vignette.opacity = source.vignette.opacity;

    target.taa.enabled = source.taa.enabled;
    target.taa.quality = source.taa.quality;
    target.taa.motionVectorRejection = source.taa.motion_vector_rejection;
    target.taa.sharpening = source.taa.sharpening;
    target.taa.jitterScale = source.taa.jitter_scale;

    target.depthOfField.enabled = source.depth_of_field.enabled;
    target.depthOfField.focusDistance = source.depth_of_field.focus_distance;
    target.depthOfField.nearFocusStart = source.depth_of_field.near_focus_start;
    target.depthOfField.nearFocusEnd = source.depth_of_field.near_focus_end;
    target.depthOfField.farFocusStart = source.depth_of_field.far_focus_start;
    target.depthOfField.farFocusEnd = source.depth_of_field.far_focus_end;
    target.depthOfField.nearMaxBlur = source.depth_of_field.near_max_blur;
    target.depthOfField.farMaxBlur = source.depth_of_field.far_max_blur;
    target.depthOfField.resolution = source.depth_of_field.resolution;
    target.depthOfField.highQuality = source.depth_of_field.high_quality;

    target.motionBlur.enabled = source.motion_blur.enabled;
    target.motionBlur.intensity = source.motion_blur.intensity;
    target.motionBlur.maximumVelocity = source.motion_blur.maximum_velocity;
    target.motionBlur.minimumVelocity = source.motion_blur.minimum_velocity;
    target.motionBlur.cameraMotionBlur = source.motion_blur.camera_motion_blur;
    target.motionBlur.sampleCount = source.motion_blur.sample_count;
    target.motionBlur.depthComparisonExtent = source.motion_blur.depth_comparison_extent;

    target.fxaa.enabled = source.fxaa.enabled;
    return true;
}

bool mapShadows(const parcel::assets::ShadowSettings& source, ShadowSettings& target,
                std::string& error) {
    if (source.cascade_count == 0 || source.cascade_count > 4 || source.atlas_size == 0 ||
        source.atlas_size > 16384 || source.area_atlas_size == 0 ||
        source.area_atlas_size > 16384 || source.max_requests == 0 || source.max_requests > 128 ||
        source.directional_resolution == 0 || source.point_resolution == 0 ||
        source.spot_resolution == 0 || source.area_resolution == 0) {
        error = "shadow settings are invalid";
        return false;
    }

    target.maxDistance = source.max_distance;
    target.cascadeCount = source.cascade_count;
    target.cascadeSplits = source.cascade_splits;
    target.cascadeFade = source.cascade_fade;
    target.directionalFilter = static_cast<ShadowFilter>(source.directional_filter);
    target.punctualFilter = static_cast<ShadowFilter>(source.punctual_filter);
    target.areaFilter = static_cast<ShadowFilter>(source.area_filter);
    target.directionalResolution = source.directional_resolution;
    target.pointResolution = source.point_resolution;
    target.spotResolution = source.spot_resolution;
    target.areaResolution = source.area_resolution;
    target.atlasSize = source.atlas_size;
    target.areaAtlasSize = source.area_atlas_size;
    target.maxRequests = source.max_requests;
    target.normalBias = source.normal_bias;
    target.slopeBias = source.slope_bias;
    target.shadowNearPlane = source.shadow_near_plane;
    target.directionalLightAngle = source.directional_light_angle;
    target.directionalMaxDepthBias = source.directional_max_depth_bias;
    target.imsKernelSize = source.ims_kernel_size;
    target.softness = source.softness;
    target.blockerSamples = source.blocker_samples;
    target.filterSamples = source.filter_samples;
    target.minFilterSize = source.min_filter_size;
    target.microShadows = source.micro_shadows;
    target.microShadowOpacity = source.micro_shadow_opacity;

    target.contactShadows.enabled = source.contact_shadows.enabled;
    target.contactShadows.directionalOnly = source.contact_shadows.directional_only;
    target.contactShadows.halfResolution = source.contact_shadows.half_resolution;
    target.contactShadows.length = source.contact_shadows.length;
    target.contactShadows.opacity = source.contact_shadows.opacity;
    target.contactShadows.distanceScaleFactor = source.contact_shadows.distance_scale_factor;
    target.contactShadows.minDistance = source.contact_shadows.min_distance;
    target.contactShadows.maxDistance = source.contact_shadows.max_distance;
    target.contactShadows.fadeDistance = source.contact_shadows.fade_distance;
    target.contactShadows.fadeInDistance = source.contact_shadows.fade_in_distance;
    target.contactShadows.rayBias = source.contact_shadows.ray_bias;
    target.contactShadows.thicknessScale = source.contact_shadows.thickness_scale;
    target.contactShadows.sampleCount = source.contact_shadows.sample_count;

    target.cachedDirectionalShadows = source.cached_directional_shadows;
    target.cachedPunctualShadows = source.cached_punctual_shadows;
    target.cachedAreaShadows = source.cached_area_shadows;
    target.shadowDimmer = source.shadow_dimmer;
    target.shadowFadeDistance = source.shadow_fade_distance;
    target.shadowTint = toEngine(source.shadow_tint);
    return true;
}

bool mapVolumetricFog(const parcel::assets::VolumetricFogSettings& source,
                      VolumetricFogSettings& target, std::string& error) {
    if (source.step_count == 0 || source.step_count > 256 || source.mean_free_path <= 0.0f ||
        source.maximum_height < source.base_height || !finite3(toEngine(source.albedo))) {
        error = "volumetric fog settings are invalid";
        return false;
    }

    target.enabled = source.enabled;
    target.meanFreePath = source.mean_free_path;
    target.albedo = toEngine(source.albedo);
    target.baseHeight = source.base_height;
    target.maximumHeight = source.maximum_height;
    target.anisotropy = source.anisotropy;
    target.depthExtent = source.depth_extent;
    target.stepCount = source.step_count;
    target.directionalShadows = source.directional_shadows;
    target.globalLightProbeDimmer = source.global_light_probe_dimmer;
    target.resolutionScale = source.resolution_scale;
    target.temporal = source.temporal;
    target.temporalHistoryWeight = source.temporal_history_weight;
    target.temporalJitter = source.temporal_jitter;
    target.punctualLights = source.punctual_lights;
    target.punctualShadows = source.punctual_shadows;
    target.maxPunctualLights = source.max_punctual_lights;
    target.localVolumes = source.local_volumes;
    return true;
}

bool mappingError(std::string* error, std::string message) {
    return fail(error, std::move(message));
}

} // namespace

bool SceneSettingsLoader::request(asset::AssetService& assets,
                                  const SceneSettingsReferences& references,
                                  SceneSettingsRequest& out, std::string* error) const {
    if (out.state_ == SceneSettingsState::Loading &&
        std::any_of(out.handles_.begin(), out.handles_.end(),
                    [](const asset::AssetHandle& handle) { return handle.valid(); })) {
        return fail(error, "settings request is already loading");
    }
    releaseHandles(assets, out.handles_);
    out.state_ = SceneSettingsState::Idle;

    const std::array<asset::AssetGuid, 5> guids{
        references.pipelineSettings, references.frameSettings, references.postProcessProfile,
        references.shadowSettings, references.volumetricFogProfile};
    for (std::size_t index = 0; index < guids.size(); ++index) {
        if (!guids[index].valid()) {
            continue;
        }
        const auto info = assets.findByGuid(guids[index]);
        if (!info) {
            releaseHandles(assets, out.handles_);
            out.state_ = SceneSettingsState::Failed;
            return fail(error, "settings asset is missing: " + guids[index].toHex());
        }
        out.handles_[index] = assets.load(info->address, kSettingKinds[index]);
        if (!out.handles_[index].valid()) {
            releaseHandles(assets, out.handles_);
            out.state_ = SceneSettingsState::Failed;
            return fail(error, "settings asset failed to load: " + guids[index].toHex());
        }
    }

    out.state_ = SceneSettingsState::Loading;
    return true;
}

bool SceneSettingsLoader::poll(const asset::AssetService& assets, SceneSettingsRequest& request,
                               SceneSettings& out, std::string* error) {
    if (request.state_ == SceneSettingsState::Failed) {
        return fail(error, "settings request has failed");
    }
    if (request.state_ == SceneSettingsState::Idle) {
        return fail(error, "settings request has not been started");
    }
    if (request.state_ == SceneSettingsState::Ready) {
        return true;
    }

    for (asset::AssetHandle handle : request.handles_) {
        if (!handle.valid()) {
            continue;
        }
        const asset::AssetState state = assets.state(handle);
        if (state == asset::AssetState::Failed || state == asset::AssetState::Invalid) {
            request.state_ = SceneSettingsState::Failed;
            return fail(error, "settings asset failed to load");
        }
        if (state == asset::AssetState::Loading) {
            return false;
        }
    }

    SceneSettings settings;
    std::string mappingFailure;
    for (std::size_t index = 0; index < request.handles_.size(); ++index) {
        const asset::AssetHandle handle = request.handles_[index];
        if (!handle.valid()) {
            continue;
        }
        if (assets.assetKind(handle) != kSettingKinds[index]) {
            request.state_ = SceneSettingsState::Failed;
            return fail(error, "settings asset type does not match the scene reference");
        }
        const void* object = assets.readyAsset(handle);
        if (object == nullptr) {
            request.state_ = SceneSettingsState::Failed;
            return fail(error, "settings asset is not ready");
        }

        bool mappedOk = true;
        switch (kSettingKinds[index]) {
        case asset::AssetKind::PipelineSettings:
            mappedOk = mapPipeline(
                static_cast<const parcel::assets::PipelineSettingsAsset*>(object)->settings,
                settings.pipeline, mappingFailure);
            break;
        case asset::AssetKind::FrameSettings:
            mapFrame(static_cast<const parcel::assets::FrameSettingsAsset*>(object)->settings,
                     settings.frame);
            break;
        case asset::AssetKind::PostProcessProfile:
            mappedOk =
                mapPostProcess(static_cast<const parcel::assets::PostProcessProfileAsset*>(object)
                                   ->profile.settings,
                               settings.postProcess.settings, mappingFailure);
            if (mappedOk) {
                settings.postProcess.name =
                    static_cast<const parcel::assets::PostProcessProfileAsset*>(object)
                        ->profile.name;
            }
            break;
        case asset::AssetKind::ShadowSettings:
            mappedOk = mapShadows(
                static_cast<const parcel::assets::ShadowSettingsAsset*>(object)->settings,
                settings.shadow, mappingFailure);
            break;
        case asset::AssetKind::VolumetricFogProfile:
            mappedOk = mapVolumetricFog(
                static_cast<const parcel::assets::VolumetricFogProfileAsset*>(object)->settings,
                settings.volumetricFog, mappingFailure);
            break;
        default:
            mappedOk = false;
            mappingFailure = "settings asset kind is not mapped";
            break;
        }
        if (!mappedOk) {
            request.state_ = SceneSettingsState::Failed;
            return mappingError(error, std::move(mappingFailure));
        }
    }

    out = std::move(settings);
    request.state_ = SceneSettingsState::Ready;
    return true;
}

void SceneSettingsLoader::release(asset::AssetService& assets,
                                  SceneSettingsRequest& request) noexcept {
    releaseHandles(assets, request.handles_);
    request.state_ = SceneSettingsState::Idle;
}

#else

namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

} // namespace

bool SceneSettingsLoader::request(asset::AssetService&, const SceneSettingsReferences&,
                                  SceneSettingsRequest& out, std::string* error) const {
    out.state_ = SceneSettingsState::Failed;
    return fail(error, "Parcel settings runtime is unavailable");
}

bool SceneSettingsLoader::poll(const asset::AssetService&, SceneSettingsRequest& request,
                               SceneSettings&, std::string* error) {
    request.state_ = SceneSettingsState::Failed;
    return fail(error, "Parcel settings runtime is unavailable");
}

void SceneSettingsLoader::release(asset::AssetService&, SceneSettingsRequest& request) noexcept {
    request.handles_.fill({});
    request.state_ = SceneSettingsState::Idle;
}

#endif

} // namespace hbn::scene
