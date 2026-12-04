#pragma once

#include <cstdint>
#include <string>
#include <vector>

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
#include <bgfx/bgfx.h>
#endif

namespace hbg::render {
struct ExternalDebugPassContext;
}

namespace hbn::render {

class DebugDraw;
class GpuMarker;

class DebugDrawPass {
  public:
    DebugDrawPass();
    ~DebugDrawPass();

    DebugDrawPass(const DebugDrawPass&) = delete;
    DebugDrawPass& operator=(const DebugDrawPass&) = delete;

    bool initialize(std::string* error = nullptr);
    void shutdown() noexcept;
    void setGpuMarker(GpuMarker* marker) noexcept;
    void prepare(const DebugDraw* draw, bool enabled) noexcept;
    void render(const hbg::render::ExternalDebugPassContext& context) noexcept;

    bool hasLines() const noexcept;
    std::uint32_t lineCount() const noexcept;
    std::uint32_t drawCalls() const noexcept;

  private:
    struct Vertex {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        std::uint32_t color = 0xffffffffu;
    };

    std::vector<Vertex> depthVertices_;
    std::vector<Vertex> overlayVertices_;
    std::uint32_t lineCount_ = 0;
    std::uint32_t drawCalls_ = 0;
    bool initialized_ = false;
    GpuMarker* gpuMarker_ = nullptr;

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    bgfx::ProgramHandle program_{BGFX_INVALID_HANDLE};
    bgfx::UniformHandle viewProjection_{BGFX_INVALID_HANDLE};
    bgfx::VertexLayout layout_{};
#endif
};

} // namespace hbn::render
