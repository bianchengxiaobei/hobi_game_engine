#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include <hbn/render/render_device.hpp>

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
#include <bgfx/bgfx.h>
#endif

namespace hbg::render {
struct ExternalVideoPassContext;
}

namespace hbn::render {

class VideoOverlay {
  public:
    VideoOverlay();
    ~VideoOverlay();

    VideoOverlay(const VideoOverlay&) = delete;
    VideoOverlay& operator=(const VideoOverlay&) = delete;

    bool initialize(std::string* error = nullptr);
    void shutdown() noexcept;
    bool update(const VideoOverlayFrame& frame, std::string* error = nullptr);
    void setInstances(std::span<const VideoRenderInstance> instances);
    void beginFrame() noexcept;
    void clear() noexcept;
    void render(std::uint16_t width, std::uint16_t height) noexcept;
    void renderSurfaces(const hbg::render::ExternalVideoPassContext& context) noexcept;
    std::uint32_t uploads() const noexcept;
    std::uint32_t surfaces() const noexcept;
    std::uint32_t fullscreen() const noexcept;
    std::uint32_t renderedSurfaces() const noexcept;
    std::uint32_t renderedFullscreen() const noexcept;

  private:
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    struct Source {
        bgfx::TextureHandle textureY{BGFX_INVALID_HANDLE};
        bgfx::TextureHandle textureU{BGFX_INVALID_HANDLE};
        bgfx::TextureHandle textureV{BGFX_INVALID_HANDLE};
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        VideoOverlayFormat format = VideoOverlayFormat::I420;
        VideoOverlayColorSpace colorSpace = VideoOverlayColorSpace::BT601;
        VideoOverlayColorRange colorRange = VideoOverlayColorRange::Limited;
        float contentAspect = 16.0f / 9.0f;
        bool ready = false;
    };

    bool ensureTextures(Source& source, const VideoOverlayFrame& frame, std::string* error);
    bool uploadPlane(bgfx::TextureHandle texture, const std::uint8_t* data, std::uint32_t stride,
                     std::uint32_t width, std::uint32_t height, std::string* error);
    void destroySource(Source& source) noexcept;
    void destroySources() noexcept;
    Source* findSource(std::uint64_t sourceId) noexcept;
    const Source* findSource(std::uint64_t sourceId) const noexcept;
    void bindSource(const Source& source);
    void uploadColorUniforms(const Source& source);
    void drawFullscreen(const VideoRenderInstance& instance, float targetAspect) noexcept;
    void drawSurface(const VideoRenderInstance& instance,
                     const hbg::render::ExternalVideoPassContext& context) noexcept;

    bgfx::ProgramHandle program_{BGFX_INVALID_HANDLE};
    bgfx::ProgramHandle surfaceProgram_{BGFX_INVALID_HANDLE};
    bgfx::VertexBufferHandle vertices_{BGFX_INVALID_HANDLE};
    bgfx::VertexBufferHandle surfaceVertices_{BGFX_INVALID_HANDLE};
    bgfx::UniformHandle samplerY_{BGFX_INVALID_HANDLE};
    bgfx::UniformHandle samplerU_{BGFX_INVALID_HANDLE};
    bgfx::UniformHandle samplerV_{BGFX_INVALID_HANDLE};
    bgfx::UniformHandle uvTransform_{BGFX_INVALID_HANDLE};
    bgfx::UniformHandle yuvParams_{BGFX_INVALID_HANDLE};
    bgfx::UniformHandle yuvFormat_{BGFX_INVALID_HANDLE};
    bgfx::UniformHandle yuvRow0_{BGFX_INVALID_HANDLE};
    bgfx::UniformHandle yuvRow1_{BGFX_INVALID_HANDLE};
    bgfx::UniformHandle yuvRow2_{BGFX_INVALID_HANDLE};
    bgfx::UniformHandle modelViewProj_{BGFX_INVALID_HANDLE};
    bgfx::UniformHandle surfaceSize_{BGFX_INVALID_HANDLE};
    std::unordered_map<std::uint64_t, Source> sources_;
    std::vector<VideoRenderInstance> instances_;
    std::uint32_t uploads_ = 0;
    std::uint32_t renderedSurfaces_ = 0;
    std::uint32_t renderedFullscreen_ = 0;
    bool initialized_ = false;
#else
    std::vector<VideoRenderInstance> instances_;
#endif
};

} // namespace hbn::render