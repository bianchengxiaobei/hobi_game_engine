#include <app/window.h>
#include <core/log.h>
#include <core/math.h>
#include <hbn/render/render_device.hpp>
#include <hbn/scene/render_settings.hpp>
#include <render/passes/forward_renderer.h>
#include <render/scene/render_scene.h>

#include <cmath>
#include <cstdio>
#include <string>

namespace {

constexpr std::uint16_t kWidth = 160;
constexpr std::uint16_t kHeight = 90;
constexpr int kDeviceUnavailable = 77;

void buildScene(hbg::render::RenderScene& scene) {
    hbg::render::Camera camera;
    camera.name = "hdrp.settings.camera";
    camera.world = hbg::inverse(hbg::lookAtRH(hbg::Vec3(0.0f, 0.0f, 3.0f),
                                             hbg::Vec3(0.0f, 0.0f, 0.0f),
                                             hbg::Vec3(0.0f, 1.0f, 0.0f)));
    camera.yfov = 1.0471975512f;
    camera.aspect = static_cast<float>(kWidth) / static_cast<float>(kHeight);
    camera.nearClip = 0.1f;
    camera.farClip = 100.0f;
    scene.cameras.push_back(std::move(camera));
    scene.recomputeBounds();
}

bool nearly(const float left, const float right) {
    return std::abs(left - right) < 1.0e-5f;
}

} // namespace

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;

    hbg::log::init();

    hbg::WindowDesc windowDesc;
    windowDesc.width = kWidth;
    windowDesc.height = kHeight;
    windowDesc.title = "hobi_new hdrp settings smoke";
    windowDesc.resizable = false;

    hbg::Window window;
    if (!window.init(windowDesc) || window.nativeHandle() == nullptr) {
        hbg::log::shutdown();
        return kDeviceUnavailable;
    }

    hbg::render::RenderScene scene;
    buildScene(scene);

    hbn::render::RenderDeviceConfig config;
    config.nativeWindow = window.nativeHandle();
    config.width = kWidth;
    config.height = kHeight;
    config.backend = hbn::render::RenderBackend::Direct3D11;
    config.vsync = false;

    hbn::render::RenderDevice device;
    std::string error;
    if (!device.initialize(config, scene, &error)) {
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "hdrp settings smoke: device unavailable (%s)\n", error.c_str());
        return kDeviceUnavailable;
    }

    hbn::scene::SceneSettings settings;
    settings.pipeline.supportSSAO = true;
    settings.pipeline.supportDecals = true;
    settings.pipeline.supportVolumetrics = true;
    settings.pipeline.supportTAA = true;
    settings.pipeline.supportBloom = true;
    settings.pipeline.supportColorGrading = true;
    settings.pipeline.supportDepthOfField = true;
    settings.pipeline.supportFXAA = true;
    settings.pipeline.cookieAtlasSize = 2048;
    settings.pipeline.msaaSampleCount = hbn::scene::MSAASamples::MSAA4X;
    settings.frame.bitData[0] = ~std::uint64_t{0};
    settings.frame.bitData[1] = ~std::uint64_t{0};
    settings.frame.setEnabled(hbn::scene::FrameSettingsField::Decals, true);
    settings.frame.setEnabled(hbn::scene::FrameSettingsField::Volumetrics, true);
    settings.frame.lodBias = 2.0f;
    settings.frame.maximumLODLevel = 3;
    settings.frame.msaaMode = hbn::scene::MSAAMode::MSAA4X;
    settings.frame.materialQuality = hbn::scene::MaterialQuality::Medium;
    settings.postProcess.settings.exposureMode = hbn::scene::ExposureMode::Automatic;
    settings.postProcess.settings.tonemapping = hbn::scene::TonemappingMode::Neutral;
    settings.postProcess.settings.bloom.enabled = true;
    settings.postProcess.settings.bloom.intensity = 1.5f;
    settings.postProcess.settings.bloom.threshold = 0.75f;
    settings.postProcess.settings.colorGrading.enabled = true;
    settings.postProcess.settings.colorGrading.contrast = 0.25f;
    settings.postProcess.settings.taa.enabled = true;
    settings.postProcess.settings.taa.quality = 2;
    settings.postProcess.settings.depthOfField.enabled = true;
    settings.postProcess.settings.depthOfField.focusDistance = 6.0f;
    settings.postProcess.settings.fxaa.enabled = true;
    settings.shadow.maxDistance = 123.0f;
    settings.shadow.cascadeCount = 2;
    settings.shadow.directionalResolution = 2048;
    settings.shadow.atlasSize = 4096;
    settings.shadow.directionalFilter = hbn::scene::ShadowFilter::Evsm;
    settings.shadow.contactShadows.enabled = true;
    settings.volumetricFog.enabled = true;
    settings.volumetricFog.meanFreePath = 77.0f;
    settings.volumetricFog.stepCount = 32;
    settings.volumetricFog.localVolumes = false;

    if (!hbn::scene::applySceneSettings(device, settings, &error)) {
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "hdrp settings smoke: apply failed (%s)\n", error.c_str());
        return 1;
    }

    hbg::render::ForwardRenderer* renderer = device.forwardRenderer();
    if (renderer == nullptr) {
        device.shutdown();
        window.shutdown();
        hbg::log::shutdown();
        std::fprintf(stderr, "hdrp settings smoke: forward renderer unavailable\n");
        return 1;
    }

    const hbg::render::PipelineSettings& pipeline = renderer->pipelineSettings();
    const hbg::render::FrameSettings& frame = renderer->frameSettings();
    const hbg::render::PostProcessSettings& post = renderer->postProcessSettings();
    const hbg::render::ShadowSettings& shadow = renderer->shadowSettings();
    const hbg::render::VolumetricFogSettings& fog = renderer->volumetricFogSettings();
    const bool pipelineOk = pipeline.supportSSAO && pipeline.supportDecals &&
                            pipeline.supportVolumetrics && pipeline.cookieAtlasSize == 2048 &&
                            pipeline.msaaSampleCount == hbg::render::MSAASamples::MSAA4X;
    const bool frameOk = frame.isEnabled(hbg::render::FrameSettingsField::Decals) &&
                         frame.isEnabled(hbg::render::FrameSettingsField::Volumetrics) &&
                         nearly(frame.lodBias, 2.0f) && frame.maximumLODLevel == 3 &&
                         frame.msaaMode == hbg::render::MSAAMode::MSAA4X &&
                         frame.materialQuality == hbg::render::MaterialQuality::Medium;
    const bool postOk = post.exposureMode == hbg::render::ExposureMode::Automatic &&
                        post.tonemapping == hbg::render::TonemappingMode::Neutral &&
                        post.bloom.enabled && post.bloom.intensity > 0.0f &&
                        post.colorGrading.enabled && post.taa.enabled &&
                        post.depthOfField.enabled;
    const bool shadowOk = nearly(shadow.maxDistance, 123.0f) && shadow.cascadeCount == 2 &&
                          shadow.directionalResolution == 2048 && shadow.atlasSize == 4096 &&
                          shadow.directionalFilter == hbg::render::ShadowFilter::Evsm &&
                          shadow.contactShadows.enabled;
    const bool fogOk = fog.enabled && nearly(fog.meanFreePath, 77.0f) && fog.stepCount == 32 &&
                       !fog.localVolumes;
    const bool ok = pipelineOk && frameOk && postOk && shadowOk && fogOk;
    std::printf("hdrp settings smoke: pipeline=%d frame=%d post=%d shadow=%d fog=%d\n",
                pipelineOk ? 1 : 0, frameOk ? 1 : 0, postOk ? 1 : 0, shadowOk ? 1 : 0,
                fogOk ? 1 : 0);

    device.shutdown();
    window.shutdown();
    hbg::log::shutdown();
    if (!ok) {
        std::fprintf(stderr, "hdrp settings smoke: settings were not applied\n");
        return 1;
    }
    std::printf("hdrp settings smoke: pipeline/frame/postprocess/shadow/fog ok\n");
    return 0;
}