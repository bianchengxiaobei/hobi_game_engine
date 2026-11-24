#pragma once

#include <array>
#include <cstdint>
#include <string>

#include <hbn/asset/asset.hpp>
#include <hbn/core/math.hpp>

namespace hbn::scene {

enum class SupportedLitShaderMode : std::uint8_t {
    ForwardOnly = 1U << 0,
    DeferredOnly = 1U << 1,
    Both = (1U << 0) | (1U << 1),
};

enum class ColorBufferFormat : std::uint8_t { R11G11B10F, R16G16B16A16F };
enum class DepthBufferFormat : std::uint8_t { Auto, D24S8, D32F, D16 };
enum class MSAASamples : std::uint8_t { None = 1, MSAA2X = 2, MSAA4X = 4, MSAA8X = 8 };

struct PipelineSettings {
    SupportedLitShaderMode supportedLitShaderMode = SupportedLitShaderMode::ForwardOnly;
    ColorBufferFormat colorBufferFormat = ColorBufferFormat::R11G11B10F;
    DepthBufferFormat depthBufferFormat = DepthBufferFormat::Auto;
    MSAASamples msaaSampleCount = MSAASamples::None;

    bool supportShadows = true;
    bool supportShadowMask = false;
    bool supportGpuLightList = true;
    bool supportGpuLightListBuffers = true;
    bool supportGpuLightListIndirect = false;
    bool supportLightListFeatureFlags = true;
    bool supportLitVariants = false;
    bool supportLitVariantTiles = false;
    bool supportCookieAtlas = true;
    std::uint32_t cookieAtlasSize = 1024;
    std::uint32_t lightListCapacity = 64;
    bool supportGpuShadowCulling = false;
    bool supportGpuShadowIndirect = false;
    bool supportAsyncGpuLightList = false;
    bool supportContactShadows = false;
    bool supportScreenSpaceShadows = false;
    bool supportSSR = false;
    bool supportSSRTransparent = false;
    bool supportSSAO = false;
    bool supportSSGI = false;
    bool supportSubsurfaceScattering = false;
    bool supportVolumetrics = false;
    bool supportVolumetricClouds = false;
    bool supportMotionVectors = true;
    bool supportTAA = false;
    bool supportBloom = false;
    bool supportColorGrading = false;
    bool supportDepthOfField = false;
    bool supportMotionBlur = false;
    bool supportFXAA = false;
    bool supportExposureHistogram = false;
    bool supportTransparentDepthPrepass = false;
    bool supportTransparentDepthPostpass = false;
    bool supportLowResTransparent = false;
    bool supportDecals = false;
    bool supportDecalLayers = false;
    bool supportDistortion = false;
    bool supportLightLayers = false;
    bool supportWater = false;
    bool supportWaterDecals = false;
    bool supportWaterExclusion = false;
    bool supportRayTracing = false;
    bool supportScreenSpaceLensFlare = false;
    bool supportDataDrivenLensFlare = false;
    bool supportCustomPass = false;
    bool supportVariableRateShading = false;
    bool supportVirtualTexturing = false;
    bool supportProbeVolume = false;
    bool supportHighQualityLineRendering = false;
    bool supportComputeThickness = false;
    bool supportAsyncCompute = false;
    bool renderingLayerMaskBuffer = false;
};

enum class LitShaderMode : std::uint8_t { Forward, Deferred };
enum class LODBiasMode : std::uint8_t {
    FromQualitySettings,
    ScaleQualitySettings,
    OverrideQualitySettings,
};
enum class MaximumLODLevelMode : std::uint8_t {
    FromQualitySettings,
    OffsetQualitySettings,
    OverrideQualitySettings,
};
enum class SssQualityMode : std::uint8_t { FromQualitySettings, OverrideQualitySettings };
enum class MSAAMode : std::uint8_t {
    FromHDRPAsset = 0,
    None = 1,
    MSAA2X = 2,
    MSAA4X = 4,
    MSAA8X = 8,
};
enum class MaterialQuality : std::uint8_t { Low = 1U << 0, Medium = 1U << 1, High = 1U << 2 };

enum class FrameSettingsField : std::int16_t {
    None = -1,
    LitShaderMode = 0,
    OpaqueObjects = 2,
    TransparentObjects = 3,
    MSAAMode = 4,
    Decals = 12,
    Postprocess = 15,
    MotionVectors = 10,
    ShadowMaps = 20,
    ContactShadows = 21,
    SSR = 23,
    SSAO = 24,
    AtmosphericScattering = 27,
    Volumetrics = 28,
    ReprojectionForVolumetrics = 29,
    LightLayers = 30,
    ExposureControl = 32,
    ReflectionProbe = 33,
    ScreenSpaceShadows = 34,
    SubsurfaceScattering = 46,
    LODBias = 61,
    MaximumLODLevel = 63,
    MaterialQualityLevel = 66,
    VirtualTexturing = 68,
    VolumetricClouds = 79,
    DepthOfField = 81,
    MotionBlur = 82,
    Bloom = 84,
    Vignette = 87,
    ColorGrading = 88,
    Antialiasing = 91,
    Tonemapping = 93,
    TransparentSSR = 94,
    SSGI = 95,
    DecalLayers = 96,
    Water = 99,
};

struct FrameSettings {
    std::array<std::uint64_t, 2> bitData{};

    float lodBias = 1.0f;
    LODBiasMode lodBiasMode = LODBiasMode::FromQualitySettings;
    std::int32_t lodBiasQualityLevel = 0;
    std::int32_t maximumLODLevel = 0;
    MaximumLODLevelMode maximumLODLevelMode = MaximumLODLevelMode::FromQualitySettings;
    std::int32_t maximumLODLevelQualityLevel = 0;
    SssQualityMode sssQualityMode = SssQualityMode::FromQualitySettings;
    std::int32_t sssQualityLevel = 0;
    std::int32_t sssCustomSampleBudget = 0;
    std::int32_t sssCustomDownsampleSteps = 0;
    MSAAMode msaaMode = MSAAMode::None;
    MaterialQuality materialQuality = MaterialQuality::High;

    bool enabled(FrameSettingsField field) const noexcept {
        const auto index = static_cast<std::int16_t>(field);
        if (index < 0 || index >= 128) {
            return false;
        }
        const std::size_t word = static_cast<std::size_t>(index) / 64U;
        const std::size_t bit = static_cast<std::size_t>(index) % 64U;
        return (bitData[word] & (std::uint64_t{1} << bit)) != 0;
    }

    void setEnabled(FrameSettingsField field, bool value = true) noexcept {
        const auto index = static_cast<std::int16_t>(field);
        if (index < 0 || index >= 128) {
            return;
        }
        const std::size_t word = static_cast<std::size_t>(index) / 64U;
        const std::size_t bit = static_cast<std::size_t>(index) % 64U;
        if (value) {
            bitData[word] |= std::uint64_t{1} << bit;
        } else {
            bitData[word] &= ~(std::uint64_t{1} << bit);
        }
    }
};

enum class ExposureMode : std::uint8_t { Fixed, Automatic, Histogram };
enum class TonemappingMode : std::uint8_t { None, Neutral, ACES };
enum class MeteringMode : std::uint8_t { Average, CenterWeighted };
enum class AntialiasingMode : std::uint8_t { None, Taa, Fxaa };

struct BloomSettings {
    bool enabled = false;
    float threshold = 0.0f;
    float intensity = 0.0f;
    float scatter = 0.7f;
    Vec3 tint{1.0f, 1.0f, 1.0f};
    bool highQualityPrefiltering = false;
    bool highQualityFiltering = true;
    std::uint32_t resolution = 2;
};

struct ColorGradingSettings {
    bool enabled = false;
    float postExposure = 0.0f;
    float contrast = 0.0f;
    Vec3 colorFilter{1.0f, 1.0f, 1.0f};
    float hueShift = 0.0f;
    float saturation = 0.0f;
    float temperature = 0.0f;
    float tint = 0.0f;
    Vec3 channelMixerRed{1.0f, 0.0f, 0.0f};
    Vec3 channelMixerGreen{0.0f, 1.0f, 0.0f};
    Vec3 channelMixerBlue{0.0f, 0.0f, 1.0f};
    Vec3 lift{};
    Vec3 gamma{1.0f, 1.0f, 1.0f};
    Vec3 gain{1.0f, 1.0f, 1.0f};
    Vec3 shadows{1.0f, 1.0f, 1.0f};
    Vec3 midtones{1.0f, 1.0f, 1.0f};
    Vec3 highlights{1.0f, 1.0f, 1.0f};
    Vec4 shadowsMidtonesHighlightsLimits{0.0f, 0.5f, 0.5f, 1.0f};
    Vec3 splitShadows{0.5f, 0.5f, 0.5f};
    Vec3 splitHighlights{0.5f, 0.5f, 0.5f};
    float splitBalance = 0.0f;
};

struct VignetteSettings {
    Vec2 center{0.5f, 0.5f};
    float intensity = 0.0f;
    float smoothness = 0.2f;
    float roundness = 1.0f;
    bool rounded = false;
    Vec3 color{};
    float opacity = 1.0f;
};

struct TaaSettings {
    bool enabled = false;
    std::uint32_t quality = 3;
    float motionVectorRejection = 0.1f;
    float sharpening = 0.0f;
    float jitterScale = 1.0f;
};

struct DepthOfFieldSettings {
    bool enabled = false;
    float focusDistance = 10.0f;
    float nearFocusStart = 0.0f;
    float nearFocusEnd = 4.0f;
    float farFocusStart = 10.0f;
    float farFocusEnd = 20.0f;
    float nearMaxBlur = 4.0f;
    float farMaxBlur = 8.0f;
    std::uint32_t resolution = 2;
    bool highQuality = false;
};

struct MotionBlurSettings {
    bool enabled = false;
    float intensity = 0.5f;
    float maximumVelocity = 200.0f;
    float minimumVelocity = 2.0f;
    bool cameraMotionBlur = true;
    std::uint32_t sampleCount = 8;
    float depthComparisonExtent = 1.0f;
};

struct FxaaSettings {
    bool enabled = false;
};

struct PostProcessSettings {
    ExposureMode exposureMode = ExposureMode::Fixed;
    float fixedEv100 = -1.2630344f;
    float compensation = 0.0f;
    float limitMin = -1.0f;
    float limitMax = 14.0f;
    float debugExposure = 0.0f;
    TonemappingMode tonemapping = TonemappingMode::ACES;
    MeteringMode metering = MeteringMode::CenterWeighted;
    float adaptationSpeedDarkToLight = 1.0f;
    float adaptationSpeedLightToDark = 1.0f;
    float histogramMinPercentile = 0.40f;
    float histogramMaxPercentile = 0.90f;
    Vec3 proceduralCenter{0.5f, 0.5f, 0.0f};
    Vec3 proceduralRadii{0.5f, 0.5f, 0.0f};
    float proceduralSoftness = 0.5f;
    BloomSettings bloom;
    ColorGradingSettings colorGrading;
    VignetteSettings vignette;
    TaaSettings taa;
    DepthOfFieldSettings depthOfField;
    MotionBlurSettings motionBlur;
    FxaaSettings fxaa;
};

struct PostProcessProfile {
    std::string name = "baseline";
    PostProcessSettings settings;
};

enum class ShadowFilter : std::uint8_t {
    Off,
    Pcf3x3,
    Pcf5x5,
    Pcf7x7,
    Pcss,
    Evsm,
    Vsm,
    Msm,
    Ims,
};

struct ContactShadowSettings {
    bool enabled = false;
    bool directionalOnly = false;
    bool halfResolution = false;
    float length = 0.15f;
    float opacity = 1.0f;
    float distanceScaleFactor = 0.5f;
    float minDistance = 0.0f;
    float maxDistance = 50.0f;
    float fadeDistance = 5.0f;
    float fadeInDistance = 0.0f;
    float rayBias = 0.2f;
    float thicknessScale = 0.15f;
    std::uint32_t sampleCount = 10;
};

struct ShadowSettings {
    float maxDistance = 200.0f;
    std::uint32_t cascadeCount = 4;
    std::array<float, 4> cascadeSplits{0.10f, 0.25f, 0.50f, 1.0f};
    float cascadeFade = 0.10f;
    ShadowFilter directionalFilter = ShadowFilter::Pcf7x7;
    ShadowFilter punctualFilter = ShadowFilter::Pcf5x5;
    ShadowFilter areaFilter = ShadowFilter::Pcss;
    std::uint32_t directionalResolution = 1024;
    std::uint32_t pointResolution = 256;
    std::uint32_t spotResolution = 512;
    std::uint32_t areaResolution = 512;
    std::uint32_t atlasSize = 2048;
    std::uint32_t areaAtlasSize = 1024;
    std::uint32_t maxRequests = 64;
    float normalBias = 0.2f;
    float slopeBias = 0.5f;
    float shadowNearPlane = 0.1f;
    float directionalLightAngle = 1.0f;
    float directionalMaxDepthBias = 0.001f;
    std::uint32_t imsKernelSize = 5;
    float softness = 0.5f;
    std::uint32_t blockerSamples = 16;
    std::uint32_t filterSamples = 24;
    float minFilterSize = 0.01f;
    bool microShadows = false;
    float microShadowOpacity = 1.0f;
    ContactShadowSettings contactShadows;
    bool cachedDirectionalShadows = false;
    bool cachedPunctualShadows = false;
    bool cachedAreaShadows = false;
    float shadowDimmer = 1.0f;
    float shadowFadeDistance = 10000.0f;
    Vec3 shadowTint{};
};

struct VolumetricFogSettings {
    bool enabled = false;
    float meanFreePath = 400.0f;
    Vec3 albedo{1.0f, 1.0f, 1.0f};
    float baseHeight = 0.0f;
    float maximumHeight = 50.0f;
    float anisotropy = 0.0f;
    float depthExtent = 64.0f;
    std::uint32_t stepCount = 16;
    bool directionalShadows = true;
    float globalLightProbeDimmer = 1.0f;
    float resolutionScale = 0.5f;
    bool temporal = true;
    float temporalHistoryWeight = 0.85f;
    bool temporalJitter = true;
    bool punctualLights = true;
    bool punctualShadows = true;
    std::uint32_t maxPunctualLights = 8;
    bool localVolumes = true;
};

struct SceneSettingsReferences {
    asset::AssetGuid pipelineSettings{};
    asset::AssetGuid frameSettings{};
    asset::AssetGuid postProcessProfile{};
    asset::AssetGuid shadowSettings{};
    asset::AssetGuid volumetricFogProfile{};

    bool empty() const noexcept;
};

struct SceneSettings {
    PipelineSettings pipeline;
    FrameSettings frame;
    PostProcessProfile postProcess;
    ShadowSettings shadow;
    VolumetricFogSettings volumetricFog;
};

enum class SceneSettingsState : std::uint8_t { Idle, Loading, Ready, Failed };

class SceneSettingsRequest {
  public:
    SceneSettingsState state() const noexcept { return state_; }

  private:
    friend class SceneSettingsLoader;

    std::array<asset::AssetHandle, 5> handles_{};
    SceneSettingsState state_ = SceneSettingsState::Idle;
};

class SceneSettingsLoader {
  public:
    bool request(asset::AssetService& assets, const SceneSettingsReferences& references,
                 SceneSettingsRequest& out, std::string* error = nullptr) const;
    static bool poll(const asset::AssetService& assets, SceneSettingsRequest& request,
                     SceneSettings& out, std::string* error = nullptr);
    static void release(asset::AssetService& assets, SceneSettingsRequest& request) noexcept;
};

} // namespace hbn::scene
