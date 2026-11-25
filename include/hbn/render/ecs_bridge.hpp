#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace hbg::gfx {
class ResourceManager;
}

namespace hbg::render {
struct RenderScene;
class EcsDrawSource;
} // namespace hbg::render

namespace hbn {

class World;

namespace render {

struct EcsBridgeConfig {
    std::uint32_t maxEntitiesPerBatch = 0;
    std::uint64_t allocatorBytes = 1ull << 30;
    std::uint64_t initialInstanceBytes = 32ull << 20;
    std::uint64_t maxInstanceBytes = 1023ull << 20;
    std::uint32_t copyChunkBytes = 4u << 20;
};

struct EcsBridgeStats {
    std::size_t liveEntities = 0;
    std::size_t batches = 0;
    std::size_t slotsWritten = 0;
    std::size_t bytesWritten = 0;
};

class EcsBridge {
  public:
    EcsBridge();
    ~EcsBridge();

    EcsBridge(const EcsBridge&) = delete;
    EcsBridge& operator=(const EcsBridge&) = delete;
    EcsBridge(EcsBridge&&) = delete;
    EcsBridge& operator=(EcsBridge&&) = delete;

    bool initialize(const EcsBridgeConfig& config = {}, std::string* error = nullptr);
    bool initializeWithResources(hbg::gfx::ResourceManager* resources,
                                 const EcsBridgeConfig& config = {}, std::string* error = nullptr);
    void shutdown();

    bool initialized() const noexcept;
    bool update(World& world, std::string* error = nullptr);
    void setRenderScene(const hbg::render::RenderScene* scene) noexcept;
    void setCameraCullingMask(std::uint32_t mask) noexcept;
    const hbg::render::EcsDrawSource* drawSource() const noexcept;
    EcsBridgeStats stats() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace render
} // namespace hbn
