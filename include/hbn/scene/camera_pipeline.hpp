#pragma once

#include <memory>
#include <string>

#include <hbn/camera/camera.hpp>
#include <hbn/scene/render_sync.hpp>

namespace hbg::render {
struct RenderScene;
}

namespace hbn {

class World;

namespace scene {

class SceneOcclusionQuery;

class CameraPipeline {
  public:
    CameraPipeline();
    ~CameraPipeline();

    CameraPipeline(const CameraPipeline&) = delete;
    CameraPipeline& operator=(const CameraPipeline&) = delete;
    CameraPipeline(CameraPipeline&&) = delete;
    CameraPipeline& operator=(CameraPipeline&&) = delete;

    bool update(World& world, hbg::render::RenderScene& scene, float dt,
                std::string* error = nullptr);

    camera::CameraService& cameraService() noexcept;
    const camera::CameraService& cameraService() const noexcept;
    const camera::CameraFrame& frame() const noexcept;
    const camera::CameraServiceStats& rigStats() const noexcept;

    CameraSyncSystem& sync() noexcept;
    const CameraSyncSystem& sync() const noexcept;

    void reset() noexcept;

  private:
    camera::CameraService service_;
    camera::CameraRigSystem rigs_;
    CameraSyncSystem sync_;
    std::shared_ptr<SceneOcclusionQuery> occlusion_;
    World* occlusionWorld_ = nullptr;
};

} // namespace scene
} // namespace hbn
