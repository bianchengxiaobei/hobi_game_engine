#include <hbn/scene/render_settings.hpp>

#include <hbn/render/render_device.hpp>

#if defined(HBN_HAS_HDRP) && !defined(HBN_HAS_HBG)
#include <render/atmosphere/volumetric_fog_settings.h>
#include <render/passes/forward_renderer.h>
#include <render/pipeline/frame_settings.h>
#include <render/pipeline/pipeline_settings.h>
#include <render/postprocess/post_process_settings.h>
#include <render/shadows/shadow_settings.h>
#endif

namespace hbn::scene {
namespace {

bool fail(std::string* error, const char* message) {
    if (error != nullptr) {
        *error = message;
    }
    return false;
}

} // namespace

bool applySceneSettings(hbn::render::RenderDevice& device, const SceneSettings& settings,
                        std::string* error) {
#if defined(HBN_HAS_HDRP) && !defined(HBN_HAS_HBG)
    hbg::render::ForwardRenderer* renderer = device.forwardRenderer();
    if (renderer == nullptr) {
        return fail(error, "forward renderer is unavailable");
    }

    hbg::render::PipelineSettings pipeline = hbg::render::PipelineSettings::defaults();
    pipeline.supportedLitShaderMode =
        static_cast<hbg::render::SupportedLitShaderMode>(settings.pipeline.supportedLitShaderMode);
    pipeline.colorBufferFormat =
        static_cast<hbg::render::ColorBufferFormat>(settings.pipeline.colorBufferFormat);
    pipeline.depthBufferFormat =
        static_cast<hbg::render::DepthBufferFormat>(settings.pipeline.depthBufferFormat);
    pipeline.msaaSampleCount =
        static_cast<hbg::render::MSAASamples>(settings.pipeline.msaaSampleCount);
    pipeline.supportShadows = settings.pipeline.supportShadows;
    pipeline.supportShadowMask = settings.pipeline.supportShadowMask;
    pipeline.supportGpuLightList = settings.pipeline.supportGpuLightList;
    pipeline.supportGpuLightListBuffers = settings.pipeline.supportGpuLightListBuffers;
    pipeline.supportGpuLightListIndirect = settings.pipeline.supportGpuLightListIndirect;
    pipeline.supportLightListFeatureFlags = settings.pipeline.supportLightListFeatureFlags;
    pipeline.supportLitVariants = settings.pipeline.supportLitVariants;
    pipeline.supportLitVariantTiles = settings.pipeline.supportLitVariantTiles;
    pipeline.supportCookieAtlas = settings.pipeline.supportCookieAtlas;
    pipeline.cookieAtlasSize = settings.pipeline.cookieAtlasSize;
    pipeline.lightListCapacity = settings.pipeline.lightListCapacity;
    pipeline.supportGpuShadowCulling = settings.pipeline.supportGpuShadowCulling;
    pipeline.supportGpuShadowIndirect = settings.pipeline.supportGpuShadowIndirect;
    pipeline.supportAsyncGpuLightList = settings.pipeline.supportAsyncGpuLightList;
    pipeline.supportContactShadows = settings.pipeline.supportContactShadows;
    pipeline.supportScreenSpaceShadows = settings.pipeline.supportScreenSpaceShadows;
    pipeline.supportSSR = settings.pipeline.supportSSR;
    pipeline.supportSSRTransparent = settings.pipeline.supportSSRTransparent;
    pipeline.supportSSAO = settings.pipeline.supportSSAO;
    pipeline.supportSSGI = settings.pipeline.supportSSGI;
    pipeline.supportSubsurfaceScattering = settings.pipeline.supportSubsurfaceScattering;
    pipeline.supportVolumetrics = settings.pipeline.supportVolumetrics;
    pipeline.supportVolumetricClouds = settings.pipeline.supportVolumetricClouds;
    pipeline.supportMotionVectors = settings.pipeline.supportMotionVectors;
    pipeline.supportTAA = settings.pipeline.supportTAA;
    pipeline.supportBloom = settings.pipeline.supportBloom;
    pipeline.supportColorGrading = settings.pipeline.supportColorGrading;
    pipeline.supportDepthOfField = settings.pipeline.supportDepthOfField;
    pipeline.supportMotionBlur = settings.pipeline.supportMotionBlur;
    pipeline.supportFXAA = settings.pipeline.supportFXAA;
    pipeline.supportExposureHistogram = settings.pipeline.supportExposureHistogram;
    pipeline.supportTransparentDepthPrepass = settings.pipeline.supportTransparentDepthPrepass;
    pipeline.supportTransparentDepthPostpass = settings.pipeline.supportTransparentDepthPostpass;
    pipeline.supportLowResTransparent = settings.pipeline.supportLowResTransparent;
    pipeline.supportDecals = settings.pipeline.supportDecals;
    pipeline.supportDecalLayers = settings.pipeline.supportDecalLayers;
    pipeline.supportDistortion = settings.pipeline.supportDistortion;
    pipeline.supportLightLayers = settings.pipeline.supportLightLayers;
    pipeline.supportWater = settings.pipeline.supportWater;
    pipeline.supportWaterDecals = settings.pipeline.supportWaterDecals;
    pipeline.supportWaterExclusion = settings.pipeline.supportWaterExclusion;
    pipeline.supportRayTracing = settings.pipeline.supportRayTracing;
    pipeline.supportScreenSpaceLensFlare = settings.pipeline.supportScreenSpaceLensFlare;
    pipeline.supportDataDrivenLensFlare = settings.pipeline.supportDataDrivenLensFlare;
    pipeline.supportCustomPass = settings.pipeline.supportCustomPass;
    pipeline.supportVariableRateShading = settings.pipeline.supportVariableRateShading;
    pipeline.supportVirtualTexturing = settings.pipeline.supportVirtualTexturing;
    pipeline.supportProbeVolume = settings.pipeline.supportProbeVolume;
    pipeline.supportHighQualityLineRendering = settings.pipeline.supportHighQualityLineRendering;
    pipeline.supportComputeThickness = settings.pipeline.supportComputeThickness;
    pipeline.supportAsyncCompute = settings.pipeline.supportAsyncCompute;
    pipeline.renderingLayerMaskBuffer = settings.pipeline.renderingLayerMaskBuffer;
    pipeline.supportVFX = true;
    pipeline.supportVFXInstancing = true;
    pipeline.supportVFXTransparentSort = true;
    pipeline.vfxInstanceBatchSize = 64;

    hbg::render::FrameSettings frame =
        hbg::render::FrameSettings::defaults(hbg::render::FrameSettingsRenderType::Camera);
    if (settings.frame.bitData[0] != 0 || settings.frame.bitData[1] != 0) {
        frame.bitDatas = hbg::BitSet128{settings.frame.bitData[0], settings.frame.bitData[1]};
    }
    frame.lodBias = settings.frame.lodBias;
    frame.lodBiasMode =
        static_cast<hbg::render::LODBiasMode>(settings.frame.lodBiasMode);
    frame.lodBiasQualityLevel = settings.frame.lodBiasQualityLevel;
    frame.maximumLODLevel = settings.frame.maximumLODLevel;
    frame.maximumLODLevelMode =
        static_cast<hbg::render::MaximumLODLevelMode>(settings.frame.maximumLODLevelMode);
    frame.maximumLODLevelQualityLevel = settings.frame.maximumLODLevelQualityLevel;
    frame.sssQualityMode =
        static_cast<hbg::render::SssQualityMode>(settings.frame.sssQualityMode);
    frame.sssQualityLevel = settings.frame.sssQualityLevel;
    frame.sssCustomSampleBudget = settings.frame.sssCustomSampleBudget;
    frame.sssCustomDownsampleSteps = settings.frame.sssCustomDownsampleSteps;
    frame.msaaMode = static_cast<hbg::render::MSAAMode>(settings.frame.msaaMode);
    frame.materialQuality =
        static_cast<hbg::render::MaterialQuality>(settings.frame.materialQuality);
    renderer->setSettings(pipeline, frame);

    hbg::render::PostProcessSettings postProcess{};
    postProcess.exposureMode =
        static_cast<hbg::render::ExposureMode>(settings.postProcess.settings.exposureMode);
    postProcess.fixedEv100 = settings.postProcess.settings.fixedEv100;
    postProcess.compensation = settings.postProcess.settings.compensation;
    postProcess.limitMin = settings.postProcess.settings.limitMin;
    postProcess.limitMax = settings.postProcess.settings.limitMax;
    postProcess.debugExposure = settings.postProcess.settings.debugExposure;
    postProcess.tonemapping =
        static_cast<hbg::render::TonemappingMode>(settings.postProcess.settings.tonemapping);
    postProcess.metering =
        static_cast<hbg::render::MeteringMode>(settings.postProcess.settings.metering);
    postProcess.adaptationSpeedDarkToLight =
        settings.postProcess.settings.adaptationSpeedDarkToLight;
    postProcess.adaptationSpeedLightToDark =
        settings.postProcess.settings.adaptationSpeedLightToDark;
    postProcess.histogramMinPercentile =
        settings.postProcess.settings.histogramMinPercentile;
    postProcess.histogramMaxPercentile =
        settings.postProcess.settings.histogramMaxPercentile;
    postProcess.proceduralCenter = settings.postProcess.settings.proceduralCenter;
    postProcess.proceduralRadii = settings.postProcess.settings.proceduralRadii;
    postProcess.proceduralSoftness = settings.postProcess.settings.proceduralSoftness;

    postProcess.bloom.enabled = settings.postProcess.settings.bloom.enabled;
    postProcess.bloom.threshold = settings.postProcess.settings.bloom.threshold;
    postProcess.bloom.intensity = settings.postProcess.settings.bloom.intensity;
    postProcess.bloom.scatter = settings.postProcess.settings.bloom.scatter;
    postProcess.bloom.tint = settings.postProcess.settings.bloom.tint;
    postProcess.bloom.highQualityPrefiltering =
        settings.postProcess.settings.bloom.highQualityPrefiltering;
    postProcess.bloom.highQualityFiltering =
        settings.postProcess.settings.bloom.highQualityFiltering;
    postProcess.bloom.resolution = settings.postProcess.settings.bloom.resolution;

    postProcess.colorGrading.enabled = settings.postProcess.settings.colorGrading.enabled;
    postProcess.colorGrading.postExposure =
        settings.postProcess.settings.colorGrading.postExposure;
    postProcess.colorGrading.contrast = settings.postProcess.settings.colorGrading.contrast;
    postProcess.colorGrading.colorFilter =
        settings.postProcess.settings.colorGrading.colorFilter;
    postProcess.colorGrading.hueShift = settings.postProcess.settings.colorGrading.hueShift;
    postProcess.colorGrading.saturation =
        settings.postProcess.settings.colorGrading.saturation;
    postProcess.colorGrading.temperature =
        settings.postProcess.settings.colorGrading.temperature;
    postProcess.colorGrading.tint = settings.postProcess.settings.colorGrading.tint;
    postProcess.colorGrading.channelMixerRed =
        settings.postProcess.settings.colorGrading.channelMixerRed;
    postProcess.colorGrading.channelMixerGreen =
        settings.postProcess.settings.colorGrading.channelMixerGreen;
    postProcess.colorGrading.channelMixerBlue =
        settings.postProcess.settings.colorGrading.channelMixerBlue;
    postProcess.colorGrading.lift = settings.postProcess.settings.colorGrading.lift;
    postProcess.colorGrading.gamma = settings.postProcess.settings.colorGrading.gamma;
    postProcess.colorGrading.gain = settings.postProcess.settings.colorGrading.gain;
    postProcess.colorGrading.shadows = settings.postProcess.settings.colorGrading.shadows;
    postProcess.colorGrading.midtones = settings.postProcess.settings.colorGrading.midtones;
    postProcess.colorGrading.highlights =
        settings.postProcess.settings.colorGrading.highlights;
    postProcess.colorGrading.shadowsMidtonesHighlightsLimits =
        settings.postProcess.settings.colorGrading.shadowsMidtonesHighlightsLimits;
    postProcess.colorGrading.splitShadows =
        settings.postProcess.settings.colorGrading.splitShadows;
    postProcess.colorGrading.splitHighlights =
        settings.postProcess.settings.colorGrading.splitHighlights;
    postProcess.colorGrading.splitBalance =
        settings.postProcess.settings.colorGrading.splitBalance;

    postProcess.vignette.center = settings.postProcess.settings.vignette.center;
    postProcess.vignette.intensity = settings.postProcess.settings.vignette.intensity;
    postProcess.vignette.smoothness = settings.postProcess.settings.vignette.smoothness;
    postProcess.vignette.roundness = settings.postProcess.settings.vignette.roundness;
    postProcess.vignette.rounded = settings.postProcess.settings.vignette.rounded;
    postProcess.vignette.color = settings.postProcess.settings.vignette.color;
    postProcess.vignette.opacity = settings.postProcess.settings.vignette.opacity;

    postProcess.taa.enabled = settings.postProcess.settings.taa.enabled;
    postProcess.taa.quality = settings.postProcess.settings.taa.quality;
    postProcess.taa.motionVectorRejection =
        settings.postProcess.settings.taa.motionVectorRejection;
    postProcess.taa.sharpening = settings.postProcess.settings.taa.sharpening;
    postProcess.taa.jitterScale = settings.postProcess.settings.taa.jitterScale;

    postProcess.depthOfField.enabled = settings.postProcess.settings.depthOfField.enabled;
    postProcess.depthOfField.focusDistance =
        settings.postProcess.settings.depthOfField.focusDistance;
    postProcess.depthOfField.nearFocusStart =
        settings.postProcess.settings.depthOfField.nearFocusStart;
    postProcess.depthOfField.nearFocusEnd =
        settings.postProcess.settings.depthOfField.nearFocusEnd;
    postProcess.depthOfField.farFocusStart =
        settings.postProcess.settings.depthOfField.farFocusStart;
    postProcess.depthOfField.farFocusEnd =
        settings.postProcess.settings.depthOfField.farFocusEnd;
    postProcess.depthOfField.nearMaxBlur =
        settings.postProcess.settings.depthOfField.nearMaxBlur;
    postProcess.depthOfField.farMaxBlur =
        settings.postProcess.settings.depthOfField.farMaxBlur;
    postProcess.depthOfField.resolution =
        settings.postProcess.settings.depthOfField.resolution;
    postProcess.depthOfField.highQuality =
        settings.postProcess.settings.depthOfField.highQuality;

    postProcess.motionBlur.enabled = settings.postProcess.settings.motionBlur.enabled;
    postProcess.motionBlur.intensity = settings.postProcess.settings.motionBlur.intensity;
    postProcess.motionBlur.maximumVelocity =
        settings.postProcess.settings.motionBlur.maximumVelocity;
    postProcess.motionBlur.minimumVelocity =
        settings.postProcess.settings.motionBlur.minimumVelocity;
    postProcess.motionBlur.cameraMotionBlur =
        settings.postProcess.settings.motionBlur.cameraMotionBlur;
    postProcess.motionBlur.sampleCount =
        settings.postProcess.settings.motionBlur.sampleCount;
    postProcess.motionBlur.depthComparisonExtent =
        settings.postProcess.settings.motionBlur.depthComparisonExtent;
    postProcess.fxaa.enabled = settings.postProcess.settings.fxaa.enabled;
    renderer->setPostProcessSettings(postProcess);

    hbg::render::ShadowSettings shadow{};
    shadow.maxDistance = settings.shadow.maxDistance;
    shadow.cascadeCount = settings.shadow.cascadeCount;
    shadow.cascadeSplits = settings.shadow.cascadeSplits;
    shadow.cascadeFade = settings.shadow.cascadeFade;
    shadow.directionalFilter =
        static_cast<hbg::render::ShadowFilter>(settings.shadow.directionalFilter);
    shadow.punctualFilter =
        static_cast<hbg::render::ShadowFilter>(settings.shadow.punctualFilter);
    shadow.areaFilter = static_cast<hbg::render::ShadowFilter>(settings.shadow.areaFilter);
    shadow.directionalResolution = settings.shadow.directionalResolution;
    shadow.pointResolution = settings.shadow.pointResolution;
    shadow.spotResolution = settings.shadow.spotResolution;
    shadow.areaResolution = settings.shadow.areaResolution;
    shadow.atlasSize = settings.shadow.atlasSize;
    shadow.areaAtlasSize = settings.shadow.areaAtlasSize;
    shadow.maxRequests = settings.shadow.maxRequests;
    shadow.normalBias = settings.shadow.normalBias;
    shadow.slopeBias = settings.shadow.slopeBias;
    shadow.shadowNearPlane = settings.shadow.shadowNearPlane;
    shadow.directionalLightAngle = settings.shadow.directionalLightAngle;
    shadow.directionalMaxDepthBias = settings.shadow.directionalMaxDepthBias;
    shadow.imsKernelSize = settings.shadow.imsKernelSize;
    shadow.softness = settings.shadow.softness;
    shadow.blockerSamples = settings.shadow.blockerSamples;
    shadow.filterSamples = settings.shadow.filterSamples;
    shadow.minFilterSize = settings.shadow.minFilterSize;
    shadow.microShadows = settings.shadow.microShadows;
    shadow.microShadowOpacity = settings.shadow.microShadowOpacity;
    shadow.contactShadows.enabled = settings.shadow.contactShadows.enabled;
    shadow.contactShadows.directionalOnly = settings.shadow.contactShadows.directionalOnly;
    shadow.contactShadows.halfResolution = settings.shadow.contactShadows.halfResolution;
    shadow.contactShadows.length = settings.shadow.contactShadows.length;
    shadow.contactShadows.opacity = settings.shadow.contactShadows.opacity;
    shadow.contactShadows.distanceScaleFactor =
        settings.shadow.contactShadows.distanceScaleFactor;
    shadow.contactShadows.minDistance = settings.shadow.contactShadows.minDistance;
    shadow.contactShadows.maxDistance = settings.shadow.contactShadows.maxDistance;
    shadow.contactShadows.fadeDistance = settings.shadow.contactShadows.fadeDistance;
    shadow.contactShadows.fadeInDistance = settings.shadow.contactShadows.fadeInDistance;
    shadow.contactShadows.rayBias = settings.shadow.contactShadows.rayBias;
    shadow.contactShadows.thicknessScale = settings.shadow.contactShadows.thicknessScale;
    shadow.contactShadows.sampleCount = settings.shadow.contactShadows.sampleCount;
    shadow.cachedDirectionalShadows = settings.shadow.cachedDirectionalShadows;
    shadow.cachedPunctualShadows = settings.shadow.cachedPunctualShadows;
    shadow.cachedAreaShadows = settings.shadow.cachedAreaShadows;
    shadow.shadowDimmer = settings.shadow.shadowDimmer;
    shadow.shadowFadeDistance = settings.shadow.shadowFadeDistance;
    shadow.shadowTint = settings.shadow.shadowTint;
    if (!renderer->setShadowSettings(shadow)) {
        return fail(error, "shadow settings were rejected");
    }

    hbg::render::VolumetricFogSettings fog{};
    fog.enabled = settings.volumetricFog.enabled;
    fog.meanFreePath = settings.volumetricFog.meanFreePath;
    fog.albedo = settings.volumetricFog.albedo;
    fog.baseHeight = settings.volumetricFog.baseHeight;
    fog.maximumHeight = settings.volumetricFog.maximumHeight;
    fog.anisotropy = settings.volumetricFog.anisotropy;
    fog.depthExtent = settings.volumetricFog.depthExtent;
    fog.stepCount = settings.volumetricFog.stepCount;
    fog.directionalShadows = settings.volumetricFog.directionalShadows;
    fog.globalLightProbeDimmer = settings.volumetricFog.globalLightProbeDimmer;
    fog.resolutionScale = settings.volumetricFog.resolutionScale;
    fog.temporal = settings.volumetricFog.temporal;
    fog.temporalHistoryWeight = settings.volumetricFog.temporalHistoryWeight;
    fog.temporalJitter = settings.volumetricFog.temporalJitter;
    fog.punctualLights = settings.volumetricFog.punctualLights;
    fog.punctualShadows = settings.volumetricFog.punctualShadows;
    fog.maxPunctualLights = settings.volumetricFog.maxPunctualLights;
    fog.localVolumes = settings.volumetricFog.localVolumes;
    renderer->setVolumetricFogSettings(fog);

    if (error != nullptr) {
        error->clear();
    }
    return true;
#else
    (void)device;
    (void)settings;
    return fail(error, "scene render settings require the hdrp backend");
#endif
}

} // namespace hbn::scene