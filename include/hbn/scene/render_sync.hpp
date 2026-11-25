#pragma once

#include <cstddef>
#include <string>

namespace hbg::render {
struct RenderScene;
}

namespace hbn {

class World;

namespace asset {
class RenderAssetRegistry;
}

namespace scene {

struct CameraSyncStats {
    std::size_t cameras = 0;
    std::size_t synced = 0;
    std::size_t skipped = 0;
};

class CameraSyncSystem {
  public:
    CameraSyncSystem() = default;
    ~CameraSyncSystem() = default;

    CameraSyncSystem(const CameraSyncSystem&) = delete;
    CameraSyncSystem& operator=(const CameraSyncSystem&) = delete;
    CameraSyncSystem(CameraSyncSystem&&) = delete;
    CameraSyncSystem& operator=(CameraSyncSystem&&) = delete;

    bool update(World& world, hbg::render::RenderScene& scene, std::string* error = nullptr);

    const CameraSyncStats& stats() const noexcept;
    void reset() noexcept;

  private:
    CameraSyncStats stats_;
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
