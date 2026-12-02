#include "video_overlay.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
#include <render/passes/forward_renderer.h>

#include "video_shaders.hpp"
#endif

namespace hbn::render {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
constexpr bgfx::ViewId kVideoOverlayView = 4094;

struct ShaderBlobs {
    const std::uint8_t* vertex = nullptr;
    std::uint32_t vertexSize = 0;
    const std::uint8_t* fragment = nullptr;
    std::uint32_t fragmentSize = 0;
    const std::uint8_t* surfaceVertex = nullptr;
    std::uint32_t surfaceVertexSize = 0;
};

bool selectShaders(ShaderBlobs& blobs, std::string* error) {
    const bgfx::RendererType::Enum type = bgfx::getRendererType();
    if (type == bgfx::RendererType::Direct3D11 || type == bgfx::RendererType::Direct3D12) {
        blobs.vertex = shaders::kVideoYuvVertexDxbc;
        blobs.vertexSize = static_cast<std::uint32_t>(shaders::kVideoYuvVertexDxbcSize);
        blobs.fragment = shaders::kVideoYuvFragmentDxbc;
        blobs.fragmentSize = static_cast<std::uint32_t>(shaders::kVideoYuvFragmentDxbcSize);
        blobs.surfaceVertex = shaders::kVideoYuvSurfaceVertexDxbc;
        blobs.surfaceVertexSize =
            static_cast<std::uint32_t>(shaders::kVideoYuvSurfaceVertexDxbcSize);
        return true;
    }
    if (type == bgfx::RendererType::Vulkan) {
        blobs.vertex = shaders::kVideoYuvVertexSpirv;
        blobs.vertexSize = static_cast<std::uint32_t>(shaders::kVideoYuvVertexSpirvSize);
        blobs.fragment = shaders::kVideoYuvFragmentSpirv;
        blobs.fragmentSize = static_cast<std::uint32_t>(shaders::kVideoYuvFragmentSpirvSize);
        blobs.surfaceVertex = shaders::kVideoYuvSurfaceVertexSpirv;
        blobs.surfaceVertexSize =
            static_cast<std::uint32_t>(shaders::kVideoYuvSurfaceVertexSpirvSize);
        return true;
    }
    return fail(error, "video YUV shaders are unavailable for this renderer");
}

bool createProgram(const std::uint8_t* vertexData, const std::uint32_t vertexSize,
                   const std::uint8_t* fragmentData, const std::uint32_t fragmentSize,
                   bgfx::ProgramHandle& program, const char* name, std::string* error) {
    bgfx::ShaderHandle vertex = bgfx::createShader(bgfx::copy(vertexData, vertexSize));
    bgfx::ShaderHandle fragment = bgfx::createShader(bgfx::copy(fragmentData, fragmentSize));
    if (!bgfx::isValid(vertex) || !bgfx::isValid(fragment)) {
        if (bgfx::isValid(vertex)) {
            bgfx::destroy(vertex);
        }
        if (bgfx::isValid(fragment)) {
            bgfx::destroy(fragment);
        }
        return fail(error, std::string("failed to create video ") + name + " shader");
    }
    program = bgfx::createProgram(vertex, fragment, true);
    if (!bgfx::isValid(program)) {
        return fail(error, std::string("failed to create video ") + name + " program");
    }
    return true;
}

bgfx::TextureHandle createPlaneTexture(const std::uint32_t width, const std::uint32_t height,
                                       const bgfx::TextureFormat::Enum format) {
    if (width == 0 || height == 0 || width > UINT16_MAX || height > UINT16_MAX) {
        return BGFX_INVALID_HANDLE;
    }
    return bgfx::createTexture2D(static_cast<std::uint16_t>(width),
                                 static_cast<std::uint16_t>(height), false, 1, format,
                                 BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP);
}

bgfx::UniformHandle createOverlayUniform(const char* name, const bgfx::UniformType::Enum type) {
    return bgfx::createUniform(name, type);
}

void computeUvTransform(const float targetAspect, const float contentAspect,
                        const VideoOverlayAspect aspect, float out[4]) {
    float scaleX = 1.0f;
    float scaleY = 1.0f;
    if (aspect != VideoOverlayAspect::Stretch && targetAspect > 0.0f && contentAspect > 0.0f) {
        const bool contentWider = contentAspect > targetAspect;
        if (aspect == VideoOverlayAspect::Fit) {
            if (contentWider) {
                scaleY = targetAspect / contentAspect;
            } else {
                scaleX = contentAspect / targetAspect;
            }
        } else {
            if (contentWider) {
                scaleX = targetAspect / contentAspect;
            } else {
                scaleY = contentAspect / targetAspect;
            }
        }
    }
    out[0] = scaleX;
    out[1] = scaleY;
    out[2] = (1.0f - scaleX) * 0.5f;
    out[3] = (1.0f - scaleY) * 0.5f;
}
#endif

} // namespace

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
VideoOverlay::VideoOverlay() = default;
#endif

VideoOverlay::~VideoOverlay() { shutdown(); }

bool VideoOverlay::initialize(std::string* error) {
#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    return fail(error, "video overlay requires a GPU renderer");
#else
    shutdown();
    ShaderBlobs blobs;
    if (!selectShaders(blobs, error)) {
        return false;
    }
    if (!createProgram(blobs.vertex, blobs.vertexSize, blobs.fragment, blobs.fragmentSize, program_,
                       "fullscreen", error)) {
        return false;
    }
    if (!createProgram(blobs.surfaceVertex, blobs.surfaceVertexSize, blobs.fragment,
                       blobs.fragmentSize, surfaceProgram_, "surface", error)) {
        return false;
    }

    bgfx::VertexLayout layout;
    layout.begin()
        .add(bgfx::Attrib::Position, 2, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .end();
    static constexpr float kFullscreenVertices[] = {
        -1.0f, -1.0f, 0.0f, 1.0f, 1.0f, -1.0f, 1.0f, 1.0f, 1.0f,  1.0f, 1.0f, 0.0f,
        -1.0f, -1.0f, 0.0f, 1.0f, 1.0f, 1.0f,  1.0f, 0.0f, -1.0f, 1.0f, 0.0f, 0.0f,
    };
    static constexpr float kSurfaceVertices[] = {
        -0.5f, -0.5f, 0.0f, 1.0f, 0.5f, -0.5f, 1.0f, 1.0f, 0.5f,  0.5f, 1.0f, 0.0f,
        -0.5f, -0.5f, 0.0f, 1.0f, 0.5f, 0.5f,  1.0f, 0.0f, -0.5f, 0.5f, 0.0f, 0.0f,
    };
    vertices_ = bgfx::createVertexBuffer(
        bgfx::copy(kFullscreenVertices, static_cast<std::uint32_t>(sizeof(kFullscreenVertices))),
        layout);
    surfaceVertices_ = bgfx::createVertexBuffer(
        bgfx::copy(kSurfaceVertices, static_cast<std::uint32_t>(sizeof(kSurfaceVertices))), layout);
    if (!bgfx::isValid(vertices_) || !bgfx::isValid(surfaceVertices_)) {
        return fail(error, "failed to create video YUV quads");
    }

    samplerY_ = createOverlayUniform("s_texY", bgfx::UniformType::Sampler);
    samplerU_ = createOverlayUniform("s_texU", bgfx::UniformType::Sampler);
    samplerV_ = createOverlayUniform("s_texV", bgfx::UniformType::Sampler);
    uvTransform_ = createOverlayUniform("u_uvTransform", bgfx::UniformType::Vec4);
    yuvParams_ = createOverlayUniform("u_yuvParams", bgfx::UniformType::Vec4);
    yuvFormat_ = createOverlayUniform("u_yuvFormat", bgfx::UniformType::Vec4);
    yuvRow0_ = createOverlayUniform("u_yuvRow0", bgfx::UniformType::Vec4);
    yuvRow1_ = createOverlayUniform("u_yuvRow1", bgfx::UniformType::Vec4);
    yuvRow2_ = createOverlayUniform("u_yuvRow2", bgfx::UniformType::Vec4);
    modelViewProj_ = createOverlayUniform("u_videoMvp", bgfx::UniformType::Mat4);
    surfaceSize_ = createOverlayUniform("u_surfaceSize", bgfx::UniformType::Vec4);
    initialized_ = true;
    return true;
#endif
}

void VideoOverlay::shutdown() noexcept {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    destroySources();
    instances_.clear();
    if (bgfx::isValid(vertices_)) {
        bgfx::destroy(vertices_);
        vertices_ = BGFX_INVALID_HANDLE;
    }
    if (bgfx::isValid(surfaceVertices_)) {
        bgfx::destroy(surfaceVertices_);
        surfaceVertices_ = BGFX_INVALID_HANDLE;
    }
    for (bgfx::UniformHandle* uniform :
         {&samplerY_, &samplerU_, &samplerV_, &uvTransform_, &yuvParams_, &yuvFormat_, &yuvRow0_,
          &yuvRow1_, &yuvRow2_, &modelViewProj_, &surfaceSize_}) {
        if (bgfx::isValid(*uniform)) {
            bgfx::destroy(*uniform);
            *uniform = BGFX_INVALID_HANDLE;
        }
    }
    if (bgfx::isValid(program_)) {
        bgfx::destroy(program_);
        program_ = BGFX_INVALID_HANDLE;
    }
    if (bgfx::isValid(surfaceProgram_)) {
        bgfx::destroy(surfaceProgram_);
        surfaceProgram_ = BGFX_INVALID_HANDLE;
    }
    initialized_ = false;
#else
    instances_.clear();
#endif
}

bool VideoOverlay::update(const VideoOverlayFrame& frame, std::string* error) {
#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    (void)frame;
    return fail(error, "video overlay requires a GPU renderer");
#else
    if (!initialized_ || frame.width == 0 || frame.height == 0) {
        return fail(error, "video overlay is not initialized or the frame is empty");
    }
    if (frame.format != VideoOverlayFormat::I420 && frame.format != VideoOverlayFormat::NV12) {
        return fail(error, "video overlay only supports I420 and NV12 frames");
    }
    if (frame.planes[0] == nullptr || frame.strides[0] == 0) {
        return fail(error, "video overlay luma plane is empty");
    }

    Source& source = sources_[frame.sourceId];
    if (!ensureTextures(source, frame, error)) {
        return false;
    }
    if (!uploadPlane(source.textureY, frame.planes[0], frame.strides[0], frame.width, frame.height,
                     error)) {
        return false;
    }
    const std::uint32_t chromaWidth = (frame.width + 1U) / 2U;
    const std::uint32_t chromaHeight = (frame.height + 1U) / 2U;
    if (frame.format == VideoOverlayFormat::NV12) {
        if (frame.planes[1] == nullptr || frame.strides[1] == 0) {
            return fail(error, "video overlay NV12 plane is empty");
        }
        if (!uploadPlane(source.textureU, frame.planes[1], frame.strides[1], chromaWidth,
                         chromaHeight, error)) {
            return false;
        }
    } else {
        if (frame.planes[1] == nullptr || frame.planes[2] == nullptr || frame.strides[1] == 0 ||
            frame.strides[2] == 0) {
            return fail(error, "video overlay I420 chroma planes are empty");
        }
        if (!uploadPlane(source.textureU, frame.planes[1], frame.strides[1], chromaWidth,
                         chromaHeight, error) ||
            !uploadPlane(source.textureV, frame.planes[2], frame.strides[2], chromaWidth,
                         chromaHeight, error)) {
            return false;
        }
    }

    source.format = frame.format;
    source.colorSpace = frame.colorSpace;
    source.colorRange = frame.colorRange;
    source.contentAspect = frame.contentAspect > 0.0f ? frame.contentAspect : 1.0f;
    source.ready = true;
    ++uploads_;
    return true;
#endif
}

void VideoOverlay::setInstances(std::span<const VideoRenderInstance> instances) {
    instances_.assign(instances.begin(), instances.end());
}

void VideoOverlay::beginFrame() noexcept {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    renderedSurfaces_ = 0;
    renderedFullscreen_ = 0;
#endif
}

void VideoOverlay::clear() noexcept { instances_.clear(); }

void VideoOverlay::render(const std::uint16_t width, const std::uint16_t height) noexcept {
#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    (void)width;
    (void)height;
#else
    if (!initialized_ || width == 0 || height == 0) {
        return;
    }
    bool configured = false;
    const float targetAspect = static_cast<float>(width) / static_cast<float>(height);
    for (const VideoRenderInstance& instance : instances_) {
        if (instance.stage != VideoRenderStage::Fullscreen) {
            continue;
        }
        const Source* source = findSource(instance.sourceId);
        if (source == nullptr || !source->ready) {
            continue;
        }
        if (!configured) {
            bgfx::setViewName(kVideoOverlayView, "Video Fullscreen");
            bgfx::setViewRect(kVideoOverlayView, 0, 0, width, height);
            bgfx::setViewClear(kVideoOverlayView, BGFX_CLEAR_NONE);
            bgfx::setViewFrameBuffer(kVideoOverlayView, BGFX_INVALID_HANDLE);
            bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_BLEND_ALPHA);
            configured = true;
        }
        drawFullscreen(instance, targetAspect);
    }
#endif
}

void VideoOverlay::renderSurfaces(const hbg::render::ExternalVideoPassContext& context) noexcept {
#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    (void)context;
#else
    renderedSurfaces_ = 0;
    if (!initialized_ || !bgfx::isValid(surfaceProgram_) || !bgfx::isValid(surfaceVertices_) ||
        context.screenSize.x <= 0.0f || context.screenSize.y <= 0.0f) {
        return;
    }

    std::vector<const VideoRenderInstance*> sorted;
    sorted.reserve(instances_.size());
    for (const VideoRenderInstance& instance : instances_) {
        if (instance.stage != VideoRenderStage::Surface) {
            continue;
        }
        const Source* source = findSource(instance.sourceId);
        if (source != nullptr && source->ready && instance.surfaceSize.x > 0.0f &&
            instance.surfaceSize.y > 0.0f) {
            sorted.push_back(&instance);
        }
    }
    if (sorted.empty()) {
        return;
    }

    const auto distanceSquared = [&context](const VideoRenderInstance& instance) {
        const float dx = instance.world.values[12] - context.cameraPosition.x;
        const float dy = instance.world.values[13] - context.cameraPosition.y;
        const float dz = instance.world.values[14] - context.cameraPosition.z;
        return dx * dx + dy * dy + dz * dz;
    };
    std::stable_sort(
        sorted.begin(), sorted.end(),
        [&distanceSquared](const VideoRenderInstance* lhs, const VideoRenderInstance* rhs) {
            if (lhs->sortingLayer != rhs->sortingLayer) {
                return lhs->sortingLayer < rhs->sortingLayer;
            }
            if (lhs->sortingOrder != rhs->sortingOrder) {
                return lhs->sortingOrder < rhs->sortingOrder;
            }
            if (lhs->rendererPriority != rhs->rendererPriority) {
                return lhs->rendererPriority > rhs->rendererPriority;
            }
            return distanceSquared(*lhs) > distanceSquared(*rhs);
        });

    context.encoder.setViewName(context.viewId, "Video Surface");
    context.encoder.setViewRect(context.viewId, 0, 0,
                                static_cast<std::uint16_t>(context.screenSize.x),
                                static_cast<std::uint16_t>(context.screenSize.y));
    context.encoder.setViewFrameBuffer(context.viewId, context.frameBuffer);
    context.encoder.setStencil(BGFX_STENCIL_NONE);
    for (const VideoRenderInstance* instance : sorted) {
        drawSurface(*instance, context);
    }
#endif
}

std::uint32_t VideoOverlay::uploads() const noexcept {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    return uploads_;
#else
    return 0;
#endif
}

std::uint32_t VideoOverlay::surfaces() const noexcept {
    std::uint32_t count = 0;
    for (const VideoRenderInstance& instance : instances_) {
        if (instance.stage == VideoRenderStage::Surface) {
            ++count;
        }
    }
    return count;
}

std::uint32_t VideoOverlay::renderedSurfaces() const noexcept {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    return renderedSurfaces_;
#else
    return 0;
#endif
}

std::uint32_t VideoOverlay::renderedFullscreen() const noexcept {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    return renderedFullscreen_;
#else
    return 0;
#endif
}

std::uint32_t VideoOverlay::fullscreen() const noexcept {
    std::uint32_t count = 0;
    for (const VideoRenderInstance& instance : instances_) {
        if (instance.stage == VideoRenderStage::Fullscreen) {
            ++count;
        }
    }
    return count;
}

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
bool VideoOverlay::ensureTextures(Source& source, const VideoOverlayFrame& frame,
                                  std::string* error) {
    if (bgfx::isValid(source.textureY) && source.width == frame.width &&
        source.height == frame.height && source.format == frame.format) {
        return true;
    }
    destroySource(source);
    source.textureY = createPlaneTexture(frame.width, frame.height, bgfx::TextureFormat::R8);
    if (frame.format == VideoOverlayFormat::NV12) {
        source.textureU = createPlaneTexture((frame.width + 1U) / 2U, (frame.height + 1U) / 2U,
                                             bgfx::TextureFormat::RG8);
        source.textureV = source.textureU;
    } else {
        source.textureU = createPlaneTexture((frame.width + 1U) / 2U, (frame.height + 1U) / 2U,
                                             bgfx::TextureFormat::R8);
        source.textureV = createPlaneTexture((frame.width + 1U) / 2U, (frame.height + 1U) / 2U,
                                             bgfx::TextureFormat::R8);
    }
    if (!bgfx::isValid(source.textureY) || !bgfx::isValid(source.textureU) ||
        !bgfx::isValid(source.textureV)) {
        destroySource(source);
        return fail(error, "failed to create video YUV textures");
    }
    source.width = frame.width;
    source.height = frame.height;
    source.format = frame.format;
    return true;
}

bool VideoOverlay::uploadPlane(bgfx::TextureHandle texture, const std::uint8_t* data,
                               const std::uint32_t stride, const std::uint32_t width,
                               const std::uint32_t height, std::string* error) {
    if (!bgfx::isValid(texture) || data == nullptr || stride < width || stride > 0xffffu) {
        return fail(error, "invalid video overlay plane");
    }
    const std::uint32_t bytes = stride * height;
    bgfx::updateTexture2D(texture, 0, 0, 0, 0, static_cast<std::uint16_t>(width),
                          static_cast<std::uint16_t>(height), bgfx::copy(data, bytes),
                          static_cast<std::uint16_t>(stride));
    return true;
}

void VideoOverlay::destroySource(Source& source) noexcept {
    const bool sharedUv = source.textureU.idx == source.textureV.idx;
    if (bgfx::isValid(source.textureY)) {
        bgfx::destroy(source.textureY);
    }
    if (bgfx::isValid(source.textureU)) {
        bgfx::destroy(source.textureU);
    }
    if (!sharedUv && bgfx::isValid(source.textureV)) {
        bgfx::destroy(source.textureV);
    }
    source.textureY = BGFX_INVALID_HANDLE;
    source.textureU = BGFX_INVALID_HANDLE;
    source.textureV = BGFX_INVALID_HANDLE;
    source.width = 0;
    source.height = 0;
    source.ready = false;
}

void VideoOverlay::destroySources() noexcept {
    for (auto& entry : sources_) {
        destroySource(entry.second);
    }
    sources_.clear();
}

VideoOverlay::Source* VideoOverlay::findSource(const std::uint64_t sourceId) noexcept {
    const auto found = sources_.find(sourceId);
    return found == sources_.end() ? nullptr : &found->second;
}

const VideoOverlay::Source* VideoOverlay::findSource(const std::uint64_t sourceId) const noexcept {
    const auto found = sources_.find(sourceId);
    return found == sources_.end() ? nullptr : &found->second;
}

void VideoOverlay::bindSource(const Source& source) {
    bgfx::setTexture(0, samplerY_, source.textureY);
    bgfx::setTexture(1, samplerU_, source.textureU);
    bgfx::setTexture(2, samplerV_, source.textureV);
}

void VideoOverlay::uploadColorUniforms(const Source& source) {
    const bool limited = source.colorRange == VideoOverlayColorRange::Limited;
    const float yuvParams[4] = {
        limited ? 255.0f / 219.0f : 1.0f,
        limited ? -16.0f / 219.0f : 0.0f,
        limited ? 255.0f / 224.0f : 255.0f / 255.0f,
        limited ? -128.0f / 224.0f : -128.0f / 255.0f,
    };
    const bool bt709 = source.colorSpace == VideoOverlayColorSpace::BT709;
    const float row0[4] = {1.0f, 0.0f, bt709 ? 1.5748f : 1.402f, 0.0f};
    const float row1[4] = {1.0f, bt709 ? -0.1873f : -0.344136f, bt709 ? -0.4681f : -0.714136f,
                           0.0f};
    const float row2[4] = {1.0f, bt709 ? 1.8556f : 1.772f, 0.0f, 0.0f};
    const float format[4] = {source.format == VideoOverlayFormat::NV12 ? 1.0f : 0.0f, 0.0f, 0.0f,
                             0.0f};
    bgfx::setUniform(yuvParams_, yuvParams);
    bgfx::setUniform(yuvFormat_, format);
    bgfx::setUniform(yuvRow0_, row0);
    bgfx::setUniform(yuvRow1_, row1);
    bgfx::setUniform(yuvRow2_, row2);
}

void VideoOverlay::drawFullscreen(const VideoRenderInstance& instance,
                                  const float targetAspect) noexcept {
    const Source* source = findSource(instance.sourceId);
    if (source == nullptr || !source->ready) {
        return;
    }
    float uvTransform[4]{};
    computeUvTransform(targetAspect, source->contentAspect, instance.aspect, uvTransform);
    bgfx::setUniform(uvTransform_, uvTransform);
    uploadColorUniforms(*source);
    bindSource(*source);
    bgfx::setVertexBuffer(0, vertices_);
    bgfx::submit(kVideoOverlayView, program_);
    ++renderedFullscreen_;
}

void VideoOverlay::drawSurface(const VideoRenderInstance& instance,
                               const hbg::render::ExternalVideoPassContext& context) noexcept {
    const Source* source = findSource(instance.sourceId);
    if (source == nullptr || !source->ready) {
        return;
    }
    const float surfaceAspect = instance.surfaceSize.x / instance.surfaceSize.y;
    float uvTransform[4]{};
    computeUvTransform(surfaceAspect, source->contentAspect, instance.aspect, uvTransform);
    const Mat4 modelViewProjection = context.viewProjection * instance.world;
    const float size[4] = {instance.surfaceSize.x, instance.surfaceSize.y, 0.0f, 0.0f};
    const std::uint64_t state =
        BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_MSAA | BGFX_STATE_DEPTH_TEST_LEQUAL |
        BGFX_STATE_BLEND_FUNC_SEPARATE(BGFX_STATE_BLEND_SRC_ALPHA, BGFX_STATE_BLEND_INV_SRC_ALPHA,
                                       BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_ALPHA) |
        (instance.doubleSided ? 0 : BGFX_STATE_CULL_CW);
    bgfx::setState(state);
    bgfx::setUniform(modelViewProj_, modelViewProjection.data());
    bgfx::setUniform(surfaceSize_, size);
    bgfx::setUniform(uvTransform_, uvTransform);
    uploadColorUniforms(*source);
    bindSource(*source);
    bgfx::setVertexBuffer(0, surfaceVertices_);
    bgfx::submit(context.viewId, surfaceProgram_);
    ++renderedSurfaces_;
}
#endif

} // namespace hbn::render