#include <hbn/scene/camera_pipeline.hpp>

#include <hbn/world/world.hpp>

namespace hbn::scene {

CameraPipeline::CameraPipeline() : rigs_(service_) {}

CameraPipeline::~CameraPipeline() = default;

bool CameraPipeline::update(World& world, hbg::render::RenderScene& scene, const float dt,
                            std::string* error) {
    std::string cameraError;
    if (!rigs_.update(world, dt, &cameraError)) {
        if (error != nullptr) {
            *error = cameraError;
        }
        sync_.clearCameraFrame();
        return false;
    }
    if (rigs_.frame().hasCamera) {
        sync_.setCameraFrame(rigs_.frame());
    } else {
        sync_.clearCameraFrame();
    }
    return sync_.update(world, scene, error);
}

camera::CameraService& CameraPipeline::cameraService() noexcept { return service_; }

const camera::CameraService& CameraPipeline::cameraService() const noexcept { return service_; }

const camera::CameraFrame& CameraPipeline::frame() const noexcept { return rigs_.frame(); }

const camera::CameraServiceStats& CameraPipeline::rigStats() const noexcept {
    return rigs_.stats();
}

CameraSyncSystem& CameraPipeline::sync() noexcept { return sync_; }

const CameraSyncSystem& CameraPipeline::sync() const noexcept { return sync_; }

void CameraPipeline::reset() noexcept {
    service_.reset();
    sync_.reset();
}

} // namespace hbn::scene
