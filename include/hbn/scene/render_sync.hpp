#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <hbn/camera/camera.hpp>
#include <hbn/core/math.hpp>

namespace hbg::render {
struct RenderScene;
}

namespace hbn {

class World;

namespace asset {
class RenderAssetRegistry;
}

namespace scene {

struct CameraViewState {
    Vec4 clearColor{0.0f, 0.0f, 0.0f, 1.0f};
    std::uint32_t cullingMask = 0xffffffffU;
    std::int32_t priority = 0;
};

struct CameraSyncStats {
    std::size_t cameras = 0;
    std::size_t synced = 0;
    std::size_t skipped = 0;
    std::size_t overrides = 0;
};

class CameraSyncSystem {
  public:
    CameraSyncSystem() = default;
    ~CameraSyncSystem() = default;

    CameraSyncSystem(const CameraSyncSystem&) = delete;
    CameraSyncSystem& operator=(const CameraSyncSystem&) = delete;
    CameraSyncSystem(CameraSyncSystem&&) = delete;
    CameraSyncSystem& operator=(CameraSyncSystem&&) = delete;

    void setCameraFrame(const camera::CameraFrame& frame) noexcept;
    void clearCameraFrame() noexcept;
    bool update(World& world, hbg::render::RenderScene& scene, std::string* error = nullptr);

    const std::vector<CameraViewState>& cameraStates() const noexcept;
    const CameraViewState* activeCamera() const noexcept;
    const CameraSyncStats& stats() const noexcept;
    void reset() noexcept;

  private:
    std::vector<CameraViewState> cameraStates_;
    CameraSyncStats stats_;
    camera::CameraFrame cameraFrame_{};
};

struct LightSyncStats {
    std::size_t lights = 0;
    std::size_t synced = 0;
    std::size_t skipped = 0;
    std::size_t cookies = 0;
    std::size_t ies = 0;
    std::size_t missingAssets = 0;
};

class LightSyncSystem {
  public:
    LightSyncSystem() = default;
    ~LightSyncSystem() = default;

    LightSyncSystem(const LightSyncSystem&) = delete;
    LightSyncSystem& operator=(const LightSyncSystem&) = delete;
    LightSyncSystem(LightSyncSystem&&) = delete;
    LightSyncSystem& operator=(LightSyncSystem&&) = delete;

    void setAssetRegistry(const asset::RenderAssetRegistry* assets) noexcept;
    bool update(World& world, hbg::render::RenderScene& scene, std::string* error = nullptr);

    const LightSyncStats& stats() const noexcept;
    void reset() noexcept;

  private:
    const asset::RenderAssetRegistry* assets_ = nullptr;
    LightSyncStats stats_;
};

} // namespace scene
} // namespace hbn
