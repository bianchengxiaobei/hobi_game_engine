#include "debug_draw_pass.hpp"

#include <hbn/render/debug_draw.hpp>

#include "debug_shaders.hpp"
#include "gpu_marker.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
#include <render/passes/forward_renderer.h>
#endif

namespace hbn::render {
namespace {

bool fail(std::string* error, const char* message) {
    if (error != nullptr) {
        *error = message;
    }
    return false;
}

std::uint8_t colorByte(const float value) noexcept {
    return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
}

std::uint32_t packColor(const Vec4& color) noexcept {
    return static_cast<std::uint32_t>(colorByte(color.x)) |
           (static_cast<std::uint32_t>(colorByte(color.y)) << 8u) |
           (static_cast<std::uint32_t>(colorByte(color.z)) << 16u) |
           (static_cast<std::uint32_t>(colorByte(color.w)) << 24u);
}

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
bool selectShaderBlobs(const std::uint8_t*& vertex, std::uint32_t& vertexSize,
                       const std::uint8_t*& fragment, std::uint32_t& fragmentSize) noexcept {
    switch (bgfx::getRendererType()) {
    case bgfx::RendererType::Direct3D11:
        vertex = shaders::kDebugLineVertexDxbc;
        vertexSize = static_cast<std::uint32_t>(shaders::kDebugLineVertexDxbcSize);
        fragment = shaders::kDebugLineFragmentDxbc;
        fragmentSize = static_cast<std::uint32_t>(shaders::kDebugLineFragmentDxbcSize);
        return true;
    case bgfx::RendererType::Vulkan:
        vertex = shaders::kDebugLineVertexSpirv;
        vertexSize = static_cast<std::uint32_t>(shaders::kDebugLineVertexSpirvSize);
        fragment = shaders::kDebugLineFragmentSpirv;
        fragmentSize = static_cast<std::uint32_t>(shaders::kDebugLineFragmentSpirvSize);
        return true;
    default:
        return false;
    }
}
#endif

} // namespace

DebugDrawPass::DebugDrawPass() = default;

DebugDrawPass::~DebugDrawPass() { shutdown(); }

bool DebugDrawPass::initialize(std::string* error) {
#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    return fail(error, "debug draw requires a GPU renderer");
#else
    shutdown();

    const std::uint8_t* vertexData = nullptr;
    const std::uint8_t* fragmentData = nullptr;
    std::uint32_t vertexSize = 0;
    std::uint32_t fragmentSize = 0;
    if (!selectShaderBlobs(vertexData, vertexSize, fragmentData, fragmentSize)) {
        return fail(error, "debug draw shaders are unavailable for this renderer");
    }

    bgfx::ShaderHandle vertex = bgfx::createShader(bgfx::copy(vertexData, vertexSize));
    bgfx::ShaderHandle fragment = bgfx::createShader(bgfx::copy(fragmentData, fragmentSize));
    if (!bgfx::isValid(vertex) || !bgfx::isValid(fragment)) {
        if (bgfx::isValid(vertex)) {
            bgfx::destroy(vertex);
        }
        if (bgfx::isValid(fragment)) {
            bgfx::destroy(fragment);
        }
        return fail(error, "failed to create debug draw shaders");
    }

    program_ = bgfx::createProgram(vertex, fragment, true);
    if (!bgfx::isValid(program_)) {
        return fail(error, "failed to create debug draw program");
    }
    viewProjection_ = bgfx::createUniform("u_debugViewProj", bgfx::UniformType::Mat4);
    if (!bgfx::isValid(viewProjection_)) {
        shutdown();
        return fail(error, "failed to create debug draw uniform");
    }

    layout_.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
        .end();
    depthVertices_.reserve(4096);
    overlayVertices_.reserve(4096);
    initialized_ = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
#endif
}

void DebugDrawPass::shutdown() noexcept {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    if (bgfx::isValid(program_)) {
        bgfx::destroy(program_);
    }
    if (bgfx::isValid(viewProjection_)) {
        bgfx::destroy(viewProjection_);
    }
    program_ = BGFX_INVALID_HANDLE;
    viewProjection_ = BGFX_INVALID_HANDLE;
    layout_ = {};
#endif
    depthVertices_.clear();
    overlayVertices_.clear();
    lineCount_ = 0;
    drawCalls_ = 0;
    initialized_ = false;
}

void DebugDrawPass::setGpuMarker(GpuMarker* marker) noexcept { gpuMarker_ = marker; }

void DebugDrawPass::prepare(const DebugDraw* draw, const bool enabled) noexcept {
    depthVertices_.clear();
    overlayVertices_.clear();
    lineCount_ = 0;
    drawCalls_ = 0;
    if (!enabled || draw == nullptr) {
        return;
    }

    for (const DebugLine& line : draw->lines()) {
        const Vertex from{line.from.x, line.from.y, line.from.z, packColor(line.color)};
        const Vertex to{line.to.x, line.to.y, line.to.z, packColor(line.color)};
        std::vector<Vertex>& vertices =
            (line.depthTest && draw->depthTestEnabled()) ? depthVertices_ : overlayVertices_;
        vertices.push_back(from);
        vertices.push_back(to);
        ++lineCount_;
    }
}

void DebugDrawPass::render(const hbg::render::ExternalDebugPassContext& context) noexcept {
#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    (void)context;
#else
    if (!initialized_ || lineCount_ == 0) {
        return;
    }
    if (gpuMarker_ != nullptr && gpuMarker_->mark("DebugDraw")) {
        context.encoder.setMarker("DebugDraw");
    }

    if (!depthVertices_.empty()) {
        bgfx::TransientVertexBuffer buffer{};
        bgfx::allocTransientVertexBuffer(&buffer, static_cast<std::uint32_t>(depthVertices_.size()),
                                         layout_);
        if (buffer.data != nullptr) {
            std::memcpy(buffer.data, depthVertices_.data(), depthVertices_.size() * sizeof(Vertex));
            const std::uint64_t state = BGFX_STATE_PT_LINES | BGFX_STATE_WRITE_RGB |
                                        BGFX_STATE_WRITE_A | BGFX_STATE_DEPTH_TEST_LEQUAL |
                                        BGFX_STATE_BLEND_ALPHA;
            bgfx::setState(state);
            bgfx::setUniform(viewProjection_, context.viewProjection.data());
            bgfx::setVertexBuffer(0, &buffer);
            bgfx::submit(context.viewId, program_);
            ++drawCalls_;
        }
    }

    if (!overlayVertices_.empty()) {
        bgfx::TransientVertexBuffer buffer{};
        bgfx::allocTransientVertexBuffer(
            &buffer, static_cast<std::uint32_t>(overlayVertices_.size()), layout_);
        if (buffer.data != nullptr) {
            std::memcpy(buffer.data, overlayVertices_.data(),
                        overlayVertices_.size() * sizeof(Vertex));
            const std::uint64_t state = BGFX_STATE_PT_LINES | BGFX_STATE_WRITE_RGB |
                                        BGFX_STATE_WRITE_A | BGFX_STATE_BLEND_ALPHA;
            bgfx::setState(state);
            bgfx::setUniform(viewProjection_, context.viewProjection.data());
            bgfx::setVertexBuffer(0, &buffer);
            bgfx::submit(context.viewId, program_);
            ++drawCalls_;
        }
    }
#endif
}

bool DebugDrawPass::hasLines() const noexcept { return lineCount_ != 0; }

std::uint32_t DebugDrawPass::lineCount() const noexcept { return lineCount_; }

std::uint32_t DebugDrawPass::drawCalls() const noexcept { return drawCalls_; }

} // namespace hbn::render
